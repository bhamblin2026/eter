<?php
// Stream info: how many people listen to the stream right now (and the bitrate and the peak), listener statistics (the
// peak of today, the last week, month and year, from a log written every 5 minutes), and quick links that open the stream
// in a media player (Winamp, VLC, Windows Media Player).
//
//   [eter_streaminfo]  bitrate="yes|no"  peak="yes|no"  stats="yes|no"  players="yes|no"  heading="…"  header="no"
//
// It is also a block (Stream info) and a widget (Éter: Stream info). The Icecast server (status-json.xsl) is set once in
// Settings → Éter Stream Player. It is never taken from the request, so a visitor cannot make the site fetch another address.

namespace Eter\Radio;

if (!defined('ABSPATH')) {
    exit;
}

class Stream_Info
{
    const OPTION = 'eter_radio_streaminfo';
    const DB_OPTION = 'eter_radio_streaminfo_db';
    const DB_VERSION = 1;
    const CRON_LOG = 'eter_streaminfo_log';
    const CRON_PRUNE = 'eter_streaminfo_prune';
    const LABELS = ['label_single', 'label_plural', 'label_now', 'label_peak', 'label_since', 'label_today', 'label_week', 'label_month', 'label_year', 'label_other'];

    private static $enqueued = false;

    // ---- Settings -----------------------------------------------------------------------------------------------------

    public static function defaults()
    {
        $d = ['server_url' => '', 'mount' => '', 'cache_secs' => 30, 'refresh_secs' => 60];
        foreach (self::LABELS as $k) {
            $d[$k] = '';                 // empty: the translated default
        }
        return $d;
    }

    public static function normalize(array $in)
    {
        $d = self::defaults();
        $get = function ($k) use ($in, $d) {
            return array_key_exists($k, $in) && $in[$k] !== null ? $in[$k] : $d[$k];
        };
        $o = $d;
        $o['server_url'] = esc_url_raw(trim((string) $get('server_url')));
        $o['mount'] = sanitize_text_field((string) $get('mount'));
        $o['cache_secs'] = max(5, min(3600, (int) $get('cache_secs')));
        $o['refresh_secs'] = max(5, min(3600, (int) $get('refresh_secs')));
        foreach (self::LABELS as $k) {
            $o[$k] = mb_substr(sanitize_text_field((string) $get($k)), 0, 40);
        }
        return $o;
    }

    public static function settings()
    {
        $s = get_option(self::OPTION, []);
        return self::normalize(is_array($s) ? $s : []);
    }

    public static function save_settings(array $in)
    {
        update_option(self::OPTION, self::normalize($in), false);
    }

    // A label from the settings, or its translated default.
    public static function label($key)
    {
        $v = self::settings()[$key];
        return $v !== '' ? $v : self::default_label($key);
    }

    public static function default_label($key)
    {
        $defaults = [
            'label_single' => __('listener', 'eter-radio'), 'label_plural' => __('listeners', 'eter-radio'),
            'label_now' => __('Now:', 'eter-radio'), 'label_peak' => __('Peak:', 'eter-radio'), 'label_since' => __('since', 'eter-radio'),
            'label_today' => __('Today', 'eter-radio'), 'label_week' => __('Last week', 'eter-radio'),
            'label_month' => __('Last month', 'eter-radio'), 'label_year' => __('Last year', 'eter-radio'), 'label_other' => __('Other', 'eter-radio'),
        ];
        return $defaults[$key];
    }

    // The key under which the log stores the counts of one stream.
    public static function source_key(array $s)
    {
        return md5(trailingslashit($s['server_url']) . '|' . $s['mount']);
    }

    // ---- Database and cron --------------------------------------------------------------------------------------------

    public static function table()
    {
        global $wpdb;
        return $wpdb->prefix . 'eter_listener_log';
    }

    public static function maybe_upgrade()
    {
        if ((int) get_option(self::DB_OPTION, 0) < self::DB_VERSION) {
            self::create_table();
        }
    }

    public static function create_table()
    {
        global $wpdb;
        require_once ABSPATH . 'wp-admin/includes/upgrade.php';
        $t = self::table();
        $charset = $wpdb->get_charset_collate();
        dbDelta("CREATE TABLE $t (
            id bigint(20) unsigned NOT NULL AUTO_INCREMENT,
            source_key varchar(32) NOT NULL,
            listener_count int(10) unsigned NOT NULL DEFAULT 0,
            logged_at datetime NOT NULL,
            PRIMARY KEY  (id),
            KEY source_key (source_key),
            KEY logged_at (logged_at)
        ) $charset;");
        update_option(self::DB_OPTION, self::DB_VERSION, false);
    }

    public static function schedule()
    {
        if (!wp_next_scheduled(self::CRON_LOG)) {
            wp_schedule_event(time(), 'eter_five_minutes', self::CRON_LOG);
        }
        if (!wp_next_scheduled(self::CRON_PRUNE)) {
            wp_schedule_event(time(), 'daily', self::CRON_PRUNE);
        }
    }

    public static function unschedule()
    {
        wp_clear_scheduled_hook(self::CRON_LOG);
        wp_clear_scheduled_hook(self::CRON_PRUNE);
    }

    public static function drop_table()
    {
        global $wpdb;
        $wpdb->query('DROP TABLE IF EXISTS ' . self::table());
        delete_option(self::DB_OPTION);
    }

    // Early (plugin load): the cron schedule, the cron actions and the widget must be known on every request.
    public static function hooks()
    {
        add_filter('cron_schedules', function ($schedules) {
            $schedules['eter_five_minutes'] = ['interval' => 300, 'display' => __('Every 5 minutes', 'eter-radio')];
            return $schedules;
        });
        add_action(self::CRON_LOG, [__CLASS__, 'log_cron']);
        add_action(self::CRON_PRUNE, [__CLASS__, 'prune_log']);
        add_action('widgets_init', function () {
            register_widget('Eter\\Radio\\Stream_Info_Widget');
        });
    }

    // The log keeps local site time, so "today" means today on the site.
    private static function local($ts)
    {
        return wp_date('Y-m-d H:i:s', $ts);
    }

    // Cron, every 5 minutes: store the number of listeners.
    public static function log_cron()
    {
        global $wpdb;
        $s = self::settings();
        if ($s['server_url'] === '') {
            return;
        }
        $info = self::fetch($s, 0);
        if ($info === false) {
            return;
        }
        $wpdb->insert(self::table(), ['source_key' => self::source_key($s), 'listener_count' => (int) $info['listeners'], 'logged_at' => self::local(time())]);
    }

    // Cron, daily: keep about 13 months.
    public static function prune_log()
    {
        global $wpdb;
        $wpdb->query($wpdb->prepare('DELETE FROM ' . self::table() . ' WHERE logged_at < %s', self::local(time() - 395 * 86400)));
    }

    // The highest number of listeners today, in the last 7, 30 and 365 days: ['today' => n, 'week' => n, 'month' => n, 'year' => n].
    public static function peaks()
    {
        global $wpdb;
        $s = self::settings();
        $key = self::source_key($s);
        $cache = 'eter_si_peaks_' . $key;
        $cached = get_transient($cache);
        if (is_array($cached)) {
            return $cached;
        }
        $now = time();
        $row = $wpdb->get_row($wpdb->prepare(
            'SELECT MAX(CASE WHEN logged_at >= %s THEN listener_count END) AS today, MAX(CASE WHEN logged_at >= %s THEN listener_count END) AS week,
                    MAX(CASE WHEN logged_at >= %s THEN listener_count END) AS month, MAX(listener_count) AS year
             FROM ' . self::table() . ' WHERE source_key = %s AND logged_at >= %s',
            wp_date('Y-m-d 00:00:00', $now), self::local($now - 7 * 86400), self::local($now - 30 * 86400), $key, self::local($now - 365 * 86400)
        ), ARRAY_A);
        $out = [];
        foreach (['today', 'week', 'month', 'year'] as $k) {
            $out[$k] = $row && $row[$k] !== null ? (int) $row[$k] : 0;
        }
        set_transient($cache, $out, 60);
        return $out;
    }

    // ---- Reading the Icecast server -----------------------------------------------------------------------------------

    // ['listeners' => n, 'bitrate' => n|null, 'peak' => n|null, 'peak_since' => iso date|null], or false. Kept for
    // $cache_secs seconds, so many visitors do not all ask the Icecast server.
    public static function fetch(array $s, $cache_secs)
    {
        if ($s['server_url'] === '') {
            return false;
        }
        $key = 'eter_si_info_' . self::source_key($s);
        if ($cache_secs > 0) {
            $cached = get_transient($key);
            if (is_array($cached)) {
                return $cached;
            }
        }
        $response = wp_remote_get(add_query_arg('t', time(), trailingslashit($s['server_url']) . 'status-json.xsl'), ['timeout' => 5]);
        if (is_wp_error($response) || (int) wp_remote_retrieve_response_code($response) !== 200) {
            return false;
        }
        $info = self::parse(wp_remote_retrieve_body($response), $s['mount']);
        if ($info !== false && $cache_secs > 0) {
            set_transient($key, $info, max(5, $cache_secs));
        }
        return $info;
    }

    // With a mount point: that one; without: all mounts together.
    public static function parse($body, $mount)
    {
        $data = json_decode($body, true);
        if (!is_array($data) || empty($data['icestats']['source'])) {
            return false;
        }
        $sources = $data['icestats']['source'];
        if (isset($sources['listenurl'])) {
            $sources = [$sources];
        }
        if ($mount !== '') {
            foreach ($sources as $source) {
                if (isset($source['listenurl']) && strpos($source['listenurl'], $mount) !== false) {
                    return [
                        'listeners' => isset($source['listeners']) ? (int) $source['listeners'] : 0,
                        'bitrate' => isset($source['bitrate']) ? (int) $source['bitrate'] : null,
                        'peak' => isset($source['listener_peak']) ? (int) $source['listener_peak'] : null,
                        'peak_since' => isset($source['stream_start_iso8601']) ? $source['stream_start_iso8601'] : null,
                    ];
                }
            }
            return false;
        }
        $count = 0;
        $peak = 0;
        $bitrates = [];
        $earliest = null;
        foreach ($sources as $source) {
            $count += isset($source['listeners']) ? (int) $source['listeners'] : 0;
            $peak += isset($source['listener_peak']) ? (int) $source['listener_peak'] : 0;
            if (isset($source['bitrate'])) {
                $bitrates[] = (int) $source['bitrate'];
            }
            if (isset($source['stream_start_iso8601'])) {
                $ts = strtotime($source['stream_start_iso8601']);
                if ($ts !== false && ($earliest === null || $ts < $earliest)) {
                    $earliest = $ts;
                }
            }
        }
        $unique = array_values(array_unique($bitrates));
        return [
            'listeners' => $count,
            'bitrate' => count($unique) === 1 ? $unique[0] : null,
            'peak' => $peak,
            'peak_since' => $earliest !== null ? gmdate('c', $earliest) : null,
        ];
    }

    // What the blocks show (and what the REST route answers): texts and numbers, ready to put on the page.
    public static function view($info)
    {
        $v = ['online' => $info !== false, 'now' => self::label('label_now'), 'count' => '', 'label' => self::label('label_plural'),
              'bitrate' => null, 'peak' => null, 'peak_label' => self::label('label_peak'), 'since' => '', 'error' => __('Stream status unavailable', 'eter-radio')];
        if ($info === false) {
            return $v;
        }
        $v['count'] = number_format_i18n($info['listeners']);
        $v['label'] = (int) $info['listeners'] === 1 ? self::label('label_single') : self::label('label_plural');
        $v['bitrate'] = !empty($info['bitrate']) ? (int) $info['bitrate'] : null;
        if (isset($info['peak']) && $info['peak'] !== null) {
            $v['peak'] = number_format_i18n($info['peak']);
            $ts = !empty($info['peak_since']) ? strtotime($info['peak_since']) : false;
            $v['since'] = $ts !== false && $ts ? self::label('label_since') . ' ' . date_i18n('d/m/y', $ts) : '';
        }
        return $v;
    }

    public static function current_view()
    {
        $s = self::settings();
        return self::view(self::fetch($s, $s['cache_secs']));
    }

    // ---- REST ---------------------------------------------------------------------------------------------------------

    public static function register_rest()
    {
        register_rest_route(Rest::NS, '/streaminfo', [
            'methods' => 'GET',
            'callback' => [__CLASS__, 'rest_info'],
            'permission_callback' => '__return_true',
        ]);
    }

    public static function rest_info()
    {
        $res = new \WP_REST_Response(self::current_view());
        $res->header('Cache-Control', 'no-store, max-age=0');
        return $res;
    }

    // ---- Markup -------------------------------------------------------------------------------------------------------

    // The line with the number of listeners (assets/eter-streaminfo.js builds the same).
    public static function count_html(array $v, array $flags)
    {
        if (!$v['online']) {
            return '<span class="eter-si-error">' . esc_html($v['error']) . '</span>';
        }
        $h = '<span class="eter-si-now">' . esc_html($v['now']) . '</span> <span class="eter-si-number">' . esc_html($v['count'])
            . '</span> <span class="eter-si-label">' . esc_html($v['label']) . '</span>';
        if (!empty($flags['bitrate']) && $v['bitrate']) {
            $h .= ' <span class="eter-si-bitrate">&middot; <span class="eter-si-bitrate-val">' . (int) $v['bitrate'] . '</span> kbps</span>';
        }
        if (!empty($flags['peak']) && $v['peak'] !== null) {
            $h .= ' <span class="eter-si-peak">&middot; ' . esc_html($v['peak_label']) . ' <span class="eter-si-peak-val">' . esc_html($v['peak']) . '</span>'
                . ($v['since'] !== '' ? ' ' . esc_html($v['since']) : '') . '</span>';
        }
        return $h;
    }

    public static function stats_html()
    {
        $peaks = self::peaks();
        $rows = ['today' => 'label_today', 'week' => 'label_week', 'month' => 'label_month', 'year' => 'label_year'];
        $h = '<ul class="eter-si-stats">';
        foreach ($rows as $k => $label) {
            $h .= '<li class="eter-si-stat"><span class="eter-si-stat-value">' . esc_html(number_format_i18n($peaks[$k]))
                . '</span><span class="eter-si-stat-sep">&ndash;</span><span class="eter-si-stat-label">' . esc_html(self::label($label)) . '</span></li>';
        }
        return $h . '</ul>';
    }

    // The address people open in a media player: the stream address of the player, else the Icecast server and mount.
    public static function listen_url()
    {
        $player = Stream::settings()['stream_url'];
        if ($player !== '') {
            return $player;
        }
        $s = self::settings();
        return $s['server_url'] === '' ? '' : trailingslashit($s['server_url']) . ltrim($s['mount'], '/');
    }

    // Quick-launch links: a small playlist file (.pls / .m3u / .asx) that a media player opens.
    public static function players_html()
    {
        $url = self::listen_url();
        if ($url === '') {
            return '';
        }
        $title = Stream::station_name();
        $slug = sanitize_title($title);
        $pls = "[playlist]\nFile1={$url}\nTitle1={$title}\nLength1=-1\nNumberOfEntries=1\nVersion=2\n";
        $m3u = "#EXTM3U\n#EXTINF:-1,{$title}\n{$url}\n";
        $asx = "<asx version=\"3.0\">\n<entry>\n<title>" . esc_html($title) . "</title>\n<ref href=\"" . esc_attr($url) . "\"/>\n</entry>\n</asx>\n";
        $href = function ($mime, $body) {
            return 'data:' . $mime . ';base64,' . base64_encode($body);
        };
        $icon = '<svg viewBox="0 0 24 24" width="20" height="20" fill="none" stroke="currentColor" stroke-width="2" aria-hidden="true"><path d="M3 14v-2a9 9 0 0 1 18 0v2"/><rect x="1" y="14" width="6" height="8" rx="2"/><rect x="17" y="14" width="6" height="8" rx="2"/></svg>';
        $links = [
            [$href('audio/x-scpls', $pls), $slug . '.pls', __('Winamp / foobar2000 (.pls)', 'eter-radio'), 'Winamp'],
            [$href('audio/x-mpegurl', $m3u), $slug . '.m3u', __('VLC (.m3u)', 'eter-radio'), 'VLC'],
            [$href('video/x-ms-asx', $asx), $slug . '.asx', __('Windows Media Player (.asx)', 'eter-radio'), 'WMP'],
            [$href('audio/x-mpegurl', $m3u), $slug . '.m3u', self::label('label_other') . ' (.m3u)', self::label('label_other')],
        ];
        $h = '<div class="eter-si-players">';
        foreach ($links as $l) {
            $h .= '<a class="eter-si-player" href="' . esc_attr($l[0]) . '" download="' . esc_attr($l[1]) . '" title="' . esc_attr($l[2]) . '">' . $icon . '<span>' . esc_html($l[3]) . '</span></a>';
        }
        return $h . '</div>';
    }

    // ---- Assets -------------------------------------------------------------------------------------------------------

    public static function enqueue()
    {
        if (self::$enqueued) {
            return;
        }
        self::$enqueued = true;
        $url = plugins_url('assets/', ETER_RADIO_FILE);
        wp_enqueue_style('eter-streaminfo', $url . 'eter-streaminfo.css', [], ETER_RADIO_VERSION);
        wp_enqueue_script('eter-streaminfo', $url . 'eter-streaminfo.js', [], ETER_RADIO_VERSION, true);
        wp_localize_script('eter-streaminfo', 'eterStreamInfo', [
            'rest' => esc_url_raw(rest_url('eter/v1/')),
            'refresh' => self::settings()['refresh_secs'] * 1000,
        ]);
    }
}
