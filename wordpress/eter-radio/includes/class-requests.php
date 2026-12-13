<?php
// The song requests visitors placed, in a table of their own (the same table as plugin 1.x).

namespace Eter\Radio;

if (!defined('ABSPATH')) {
    exit;
}

class Requests
{
    const DB_VERSION = 2;

    // Statuses. new: waiting for Éter to collect it; pending: Éter has it, waiting for approval in the studio;
    // queued: in the playlist; played: has been on air; rejected: turned down in the studio; invalid: the track is
    // no longer available; removed: taken out of the playlist before it played.
    const STATUSES = ['new', 'pending', 'queued', 'played', 'rejected', 'invalid', 'removed'];

    // These count as "requested" in the Most requested list; rejected, unavailable and removed requests do not.
    const COUNTED = ['new', 'pending', 'queued', 'played'];
    // The periods of the Most requested list, in days (0 = all time).
    const PERIOD_DAYS = ['day' => 1, 'week' => 7, 'month' => 30, 'all' => 0];
    const CACHE = 'eter_radio_requested';

    public static function table()
    {
        global $wpdb;
        return $wpdb->prefix . 'eter_requests';
    }

    public static function maybe_upgrade()
    {
        if ((int) get_option('eter_radio_db_version', 0) < self::DB_VERSION) {
            self::create_table();
        }
    }

    public static function create_table()
    {
        global $wpdb;
        require_once ABSPATH . 'wp-admin/includes/upgrade.php';
        $charset = $wpdb->get_charset_collate();
        $table = self::table();
        dbDelta("CREATE TABLE $table (
            id bigint(20) unsigned NOT NULL AUTO_INCREMENT,
            item_id bigint(20) unsigned NOT NULL,
            title varchar(255) NOT NULL DEFAULT '',
            artist varchar(255) NOT NULL DEFAULT '',
            status varchar(16) NOT NULL DEFAULT 'new',
            created_at datetime NOT NULL,
            updated_at datetime NOT NULL,
            PRIMARY KEY  (id),
            KEY status (status),
            KEY created_at (created_at)
        ) $charset;");
        update_option('eter_radio_db_version', self::DB_VERSION, false);
    }

    // ---- Throttle ---------------------------------------------------------------------------------------------------

    // The visitor's address. Behind a proxy or CDN (a setting) it comes from the header the proxy adds, otherwise from
    // the connection itself, because a header sent by the visitor can be faked. An IPv6 address counts by its /64
    // network, so a visitor cannot get around the wait by changing the last part of the address.
    public static function client_ip()
    {
        $ip = isset($_SERVER['REMOTE_ADDR']) ? (string) $_SERVER['REMOTE_ADDR'] : '';
        if (Settings::all()['behind_proxy']) {
            foreach (['HTTP_CF_CONNECTING_IP', 'HTTP_X_FORWARDED_FOR'] as $h) {
                if (empty($_SERVER[$h])) {
                    continue;
                }
                $parts = explode(',', (string) $_SERVER[$h]);
                $v = trim($parts[0]);
                if (filter_var($v, FILTER_VALIDATE_IP)) {
                    $ip = $v;
                    break;
                }
            }
        }
        $bin = @inet_pton($ip);
        if ($bin !== false && strlen($bin) === 16) {
            $ip = bin2hex(substr($bin, 0, 8));
        }
        return $ip;
    }

    private static function throttle_key()
    {
        return 'eter_rw_' . md5(self::client_ip() . wp_salt());
    }

    // Seconds the visitor still has to wait for the next request (0: can request now).
    public static function wait_left()
    {
        if (Settings::all()['request_wait'] <= 0) {
            return 0;
        }
        $until = (int) get_transient(self::throttle_key());
        return $until > time() ? $until - time() : 0;
    }

    public static function mark_requested()
    {
        $wait = Settings::all()['request_wait'];
        if ($wait > 0) {
            set_transient(self::throttle_key(), time() + $wait, $wait);
        }
    }

    public static function add(array $item)
    {
        global $wpdb;
        $now = current_time('mysql', true);
        $wpdb->insert(self::table(), [
            'item_id' => (int) $item['id'],
            'title' => mb_substr((string) $item['title'], 0, 255),
            'artist' => mb_substr((string) $item['artist'], 0, 255),
            'status' => 'new',
            'created_at' => $now,
            'updated_at' => $now,
        ]);
        self::flush_cache();
        return (int) $wpdb->insert_id;
    }

    // The requests Éter has not collected yet.
    public static function fresh($limit = 50)
    {
        global $wpdb;
        $table = self::table();
        $rows = $wpdb->get_results($wpdb->prepare(
            "SELECT id, item_id, created_at FROM $table WHERE status = 'new' ORDER BY id ASC LIMIT %d",
            $limit
        ), ARRAY_A);
        $out = [];
        foreach ($rows ? $rows : [] as $r) {
            $out[] = [
                'id' => (int) $r['id'],
                'item' => (int) $r['item_id'],
                'time' => (int) strtotime($r['created_at'] . ' UTC'),
            ];
        }
        return $out;
    }

    public static function set_status($id, $status)
    {
        global $wpdb;
        if (!in_array($status, self::STATUSES, true)) {
            return;
        }
        $wpdb->update(self::table(), ['status' => $status, 'updated_at' => current_time('mysql', true)], ['id' => (int) $id]);
        self::flush_cache();
    }

    public static function status($id)
    {
        global $wpdb;
        $table = self::table();
        return $wpdb->get_var($wpdb->prepare("SELECT status FROM $table WHERE id = %d", (int) $id));
    }

    public static function recent($limit = 50)
    {
        global $wpdb;
        $table = self::table();
        $rows = $wpdb->get_results($wpdb->prepare(
            "SELECT id, title, artist, status, created_at FROM $table ORDER BY id DESC LIMIT %d",
            $limit
        ), ARRAY_A);
        return $rows ? $rows : [];
    }

    // Removes the requests that do not count in the Most requested list anyway (rejected, unavailable, removed). The
    // others stay: they are what the counters are made of.
    public static function clear_rejected()
    {
        global $wpdb;
        $table = self::table();
        $wpdb->query("DELETE FROM $table WHERE status IN ('rejected', 'invalid', 'removed')");
        self::flush_cache();
    }

    // Removes every request, which also resets the counters.
    public static function delete_all()
    {
        global $wpdb;
        $table = self::table();
        $wpdb->query("DELETE FROM $table");
        self::flush_cache();
    }

    // ---- Most requested ---------------------------------------------------------------------------------------------

    // The most requested tracks in a period: [['title', 'artist', 'count'], …], most requested first (the one requested
    // most recently first among equals). Tracks are told apart by their id in Éter's library.
    public static function top($period, $limit = 20)
    {
        global $wpdb;
        $table = self::table();
        $days = isset(self::PERIOD_DAYS[$period]) ? self::PERIOD_DAYS[$period] : 0;
        $where = "status IN ('" . implode("', '", self::COUNTED) . "')";
        $args = [];
        if ($days > 0) {
            $where .= ' AND created_at >= %s';
            $args[] = gmdate('Y-m-d H:i:s', time() - $days * 86400);
        }
        $args[] = (int) $limit;
        $rows = $wpdb->get_results($wpdb->prepare(
            "SELECT item_id, COUNT(*) AS n, MAX(id) AS last_id, MAX(title) AS title, MAX(artist) AS artist
             FROM $table WHERE $where GROUP BY item_id ORDER BY n DESC, last_id DESC LIMIT %d",
            $args
        ), ARRAY_A);
        $out = [];
        foreach ($rows ? $rows : [] as $r) {
            $out[] = ['title' => (string) $r['title'], 'artist' => (string) $r['artist'], 'count' => (int) $r['n']];
        }
        return $out;
    }

    // All periods, for the status the blocks poll. Kept for 30 seconds and thrown away whenever a request changes, so
    // many visitors do not mean many queries.
    public static function top_all()
    {
        $cached = get_transient(self::CACHE);
        if (is_array($cached)) {
            return $cached;
        }
        $all = [];
        foreach (array_keys(self::PERIOD_DAYS) as $period) {
            $all[$period] = self::top($period);
        }
        set_transient(self::CACHE, $all, 30);
        return $all;
    }

    public static function flush_cache()
    {
        delete_transient(self::CACHE);
    }

    public static function status_labels()
    {
        return [
            'new' => __('new', 'eter-radio'),
            'pending' => __('awaiting approval', 'eter-radio'),
            'queued' => __('in the playlist', 'eter-radio'),
            'played' => __('played', 'eter-radio'),
            'rejected' => __('rejected', 'eter-radio'),
            'invalid' => __('not available', 'eter-radio'),
            'removed' => __('removed from the playlist', 'eter-radio'),
        ];
    }
}
