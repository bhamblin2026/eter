<?php
// The chat: visitors choose a name and talk; a logged-in administrator joins automatically and can moderate.
//
// How it works: there are no websockets. The chat block asks the site every few seconds (Chat_Api, POST eter/v1/chat/…)
// for new messages and for who is online; that same call tells the site that the visitor is still there.
//
// Who is who: a visitor gets a secret token in the browser when they join (only its hash is stored). An administrator
// (capability manage_options) is recognised by the WordPress login cookie plus the REST nonce, and needs no name. A
// visitor's identity for bans is the token hash and, optionally, a salted hash of the IP address (never the address).
//
// Tables: sessions (who is in the chat), messages, bans. Everything else is in the option eter_radio_chat.

namespace Eter\Radio;

if (!defined('ABSPATH')) {
    exit;
}

class Chat
{
    const OPTION = 'eter_radio_chat';
    const DB_OPTION = 'eter_radio_chat_db';
    const DB_VERSION = 1;
    const ONLINE_WINDOW = 30;       // seconds since the last poll after which someone counts as gone
    const HISTORY = 50;             // messages a new arrival gets to see
    const MODES = ['on', 'off', 'schedule'];
    const IP_SOURCES = ['remote_addr', 'cloudflare', 'forwarded'];
    const RESERVED = ['admin', 'administrator', 'moderator', 'mod', 'staff', 'owner', 'system', 'dj', 'host'];

    // A short starter list of common swear words (English, Dutch, Hungarian). Edit it in Settings → Éter Chat.
    const STARTER_WORDS = "fuck\nfucking\nshit\nbitch\nasshole\nbastard\ncunt\ndick\npiss\nkut\nklootzak\ntering\nkanker\ngodverdomme\nlul\nhoer\neikel\ntyfus\nkurva\npicsa\ngeci\nfasz\nszar\nbazmeg\nköcsög";

    // ---- Settings -----------------------------------------------------------------------------------------------------

    public static function defaults()
    {
        $schedule = [];
        for ($d = 1; $d <= 7; $d++) {
            $schedule[$d] = ['on' => 1, 'from' => '08:00', 'to' => '22:00'];
        }
        return [
            'mode' => 'on',                       // on | off | schedule
            'schedule' => $schedule,              // 1 = Monday … 7 = Sunday, in the site's time zone
            'max_length' => 200,                  // characters per message
            'min_interval' => 2,                  // seconds between two messages of one person
            'poll' => 4,                          // seconds between two refreshes in the browser
            'show_online' => 1,                   // visitors see who is online (an administrator always does)
            'block_links' => 1,
            'retention_days' => 7,
            'silence_minutes' => 10,              // 0 = until an administrator lifts it
            'ban_hours' => 24,                    // 0 = until an administrator lifts it
            'kick_seconds' => 60,                 // how long a kicked visitor has to wait before coming back
            'ban_by_ip' => 1,
            'ip_source' => 'remote_addr',
            'badwords' => self::STARTER_WORDS,
            'badwords_inside' => 0,
        ];
    }

    // The message for a closed chat is not a setting: it is translated (languages/), so it follows the language chosen in
    // Settings → Éter Radio.
    public static function closed_message()
    {
        return __('The chat is closed right now.', 'eter-radio');
    }

    public static function settings()
    {
        $s = get_option(self::OPTION, []);
        return self::normalize(is_array($s) ? $s : []);
    }

    private static function clock($v, $default)
    {
        if (is_string($v) && preg_match('/^([01]?\d|2[0-3]):([0-5]\d)$/', trim($v), $m)) {
            return sprintf('%02d:%02d', (int) $m[1], (int) $m[2]);
        }
        return $default;
    }

    // Cleans a settings array (stored, or built from the form) and fills what is missing.
    public static function normalize(array $in)
    {
        $d = self::defaults();
        $o = $d;
        $has = function ($k) use ($in) {
            return array_key_exists($k, $in);
        };
        $num = function ($k, $min, $max) use ($in, $d, $has) {
            return max($min, min($max, (int) ($has($k) ? $in[$k] : $d[$k])));
        };
        $bool = function ($k) use ($in, $d, $has) {
            return $has($k) ? (empty($in[$k]) ? 0 : 1) : $d[$k];
        };
        $mode = $has('mode') ? (string) $in['mode'] : $d['mode'];
        $o['mode'] = in_array($mode, self::MODES, true) ? $mode : 'on';
        for ($day = 1; $day <= 7; $day++) {
            $row = isset($in['schedule'][$day]) && is_array($in['schedule'][$day]) ? $in['schedule'][$day] : $d['schedule'][$day];
            $o['schedule'][$day] = [
                'on' => empty($row['on']) ? 0 : 1,
                'from' => self::clock(isset($row['from']) ? $row['from'] : '', '08:00'),
                'to' => self::clock(isset($row['to']) ? $row['to'] : '', '22:00'),
            ];
        }
        $o['max_length'] = $num('max_length', 20, 500);
        $o['min_interval'] = $num('min_interval', 1, 30);
        $o['poll'] = $num('poll', 2, 30);
        $o['retention_days'] = $num('retention_days', 1, 365);
        $o['silence_minutes'] = $num('silence_minutes', 0, 10080);
        $o['ban_hours'] = $num('ban_hours', 0, 87600);
        $o['kick_seconds'] = $num('kick_seconds', 0, 3600);
        foreach (['show_online', 'block_links', 'ban_by_ip', 'badwords_inside'] as $k) {
            $o[$k] = $bool($k);
        }
        $src = $has('ip_source') ? (string) $in['ip_source'] : $d['ip_source'];
        $o['ip_source'] = in_array($src, self::IP_SOURCES, true) ? $src : 'remote_addr';
        $o['badwords'] = $has('badwords') ? mb_substr(sanitize_textarea_field((string) $in['badwords']), 0, 20000) : $d['badwords'];
        return $o;
    }

    public static function save_settings(array $in)
    {
        update_option(self::OPTION, self::normalize($in), false);
    }

    // ---- Time and opening hours ---------------------------------------------------------------------------------------

    public static function now()
    {
        return (int) apply_filters('eter_radio_now', time());
    }

    private static function sql_time($ts)
    {
        return gmdate('Y-m-d H:i:s', $ts);
    }

    private static function minutes($clock)
    {
        $p = explode(':', $clock);
        return (int) $p[0] * 60 + (int) $p[1];
    }

    // Is a window "from–to" (minutes of the day) open at minute $min? $yesterday: the window started yesterday. A window
    // whose end is earlier than its start runs past midnight; with start = end it is open all day.
    private static function window_has($from, $to, $min, $yesterday)
    {
        if ($from === $to) {
            return !$yesterday;
        }
        if ($from < $to) {
            return !$yesterday && $min >= $from && $min < $to;
        }
        return $yesterday ? $min < $to : $min >= $from;
    }

    public static function in_schedule(array $schedule, $ts)
    {
        $dt = (new \DateTime('@' . (int) $ts))->setTimezone(wp_timezone());
        $dow = (int) $dt->format('N');
        $min = (int) $dt->format('G') * 60 + (int) $dt->format('i');
        $today = $schedule[$dow];
        if ($today['on'] && self::window_has(self::minutes($today['from']), self::minutes($today['to']), $min, false)) {
            return true;
        }
        $prev = $schedule[$dow === 1 ? 7 : $dow - 1];
        return $prev['on'] && self::window_has(self::minutes($prev['from']), self::minutes($prev['to']), $min, true);
    }

    // The first moment after $ts at which a window of the schedule starts, as a Unix time, or null when no day is on.
    public static function next_open(array $schedule, $ts)
    {
        $tz = wp_timezone();
        $base = (new \DateTime('@' . (int) $ts))->setTimezone($tz);
        for ($i = 0; $i <= 7; $i++) {
            $day = (clone $base)->setTime(0, 0)->modify('+' . $i . ' day');
            $row = $schedule[(int) $day->format('N')];
            if (!$row['on']) {
                continue;
            }
            $from = $row['from'] === $row['to'] ? 0 : self::minutes($row['from']);       // all day: from midnight
            $start = (clone $day)->setTime((int) floor($from / 60), $from % 60)->getTimestamp();
            if ($start > $ts) {
                return $start;
            }
        }
        return null;
    }

    // What a visitor sees while a scheduled chat is closed: when it opens again and the opening hours per day, all in
    // the language of the site. null when the chat is not scheduled (then only the closed message is shown).
    public static function schedule_info($ts)
    {
        global $wp_locale;
        $s = self::settings();
        if ($s['mode'] !== 'schedule') {
            return null;
        }
        $tz = wp_timezone();
        $now = (new \DateTime('@' . (int) $ts))->setTimezone($tz);
        $today = (int) $now->format('N');
        $hours = [];
        for ($d = 1; $d <= 7; $d++) {
            $row = $s['schedule'][$d];
            if (!$row['on']) {
                $text = __('closed', 'eter-radio');
            } elseif ($row['from'] === $row['to']) {
                $text = __('open all day', 'eter-radio');
            } else {
                $text = $row['from'] . ' – ' . $row['to'];
            }
            $hours[] = ['day' => $wp_locale->get_weekday($d % 7), 'hours' => $text, 'today' => $d === $today];
        }
        $label = '';
        $next = self::next_open($s['schedule'], $ts);
        if ($next !== null) {
            $at = (new \DateTime('@' . $next))->setTimezone($tz);
            $diff = (int) (new \DateTime($now->format('Y-m-d')))->diff(new \DateTime($at->format('Y-m-d')))->format('%a');
            $word = $diff === 0 ? __('today', 'eter-radio') : ($diff === 1 ? __('tomorrow', 'eter-radio') : $wp_locale->get_weekday((int) $at->format('w')));
            /* translators: 1: today, tomorrow or the name of a day, 2: time, for example 18:00 */
            $label = sprintf(__('The chat opens again %1$s at %2$s.', 'eter-radio'), $word, $at->format('H:i'));
        }
        return ['next' => $label, 'hours' => $hours];
    }

    // Is the chat open for visitors right now?
    public static function is_open($ts = null)
    {
        $s = self::settings();
        if ($s['mode'] === 'on') {
            return true;
        }
        if ($s['mode'] === 'off') {
            return false;
        }
        return self::in_schedule($s['schedule'], $ts === null ? self::now() : $ts);
    }

    // ---- Database -----------------------------------------------------------------------------------------------------

    public static function table($name)
    {
        global $wpdb;
        return $wpdb->prefix . 'eter_chat_' . $name;
    }

    public static function maybe_upgrade()
    {
        if ((int) get_option(self::DB_OPTION, 0) < self::DB_VERSION) {
            self::create_tables();
        }
    }

    public static function create_tables()
    {
        global $wpdb;
        require_once ABSPATH . 'wp-admin/includes/upgrade.php';
        $charset = $wpdb->get_charset_collate();
        $s = self::table('sessions');
        $m = self::table('messages');
        $b = self::table('bans');
        dbDelta("CREATE TABLE $s (
            id bigint(20) unsigned NOT NULL AUTO_INCREMENT,
            token_hash char(64) NOT NULL DEFAULT '',
            user_id bigint(20) unsigned NOT NULL DEFAULT 0,
            name varchar(60) NOT NULL DEFAULT '',
            hue smallint(5) unsigned NOT NULL DEFAULT 0,
            ip_hash char(64) NOT NULL DEFAULT '',
            status varchar(10) NOT NULL DEFAULT 'active',
            created_at datetime NOT NULL,
            last_seen datetime NOT NULL,
            muted_until datetime DEFAULT NULL,
            PRIMARY KEY  (id),
            KEY token_hash (token_hash),
            KEY user_id (user_id),
            KEY last_seen (last_seen)
        ) $charset;");
        dbDelta("CREATE TABLE $m (
            id bigint(20) unsigned NOT NULL AUTO_INCREMENT,
            session_id bigint(20) unsigned NOT NULL DEFAULT 0,
            name varchar(60) NOT NULL DEFAULT '',
            hue smallint(5) unsigned NOT NULL DEFAULT 0,
            is_admin tinyint(1) NOT NULL DEFAULT 0,
            message text NOT NULL,
            created_at datetime NOT NULL,
            deleted tinyint(1) NOT NULL DEFAULT 0,
            deleted_at datetime DEFAULT NULL,
            PRIMARY KEY  (id),
            KEY session_id (session_id),
            KEY created_at (created_at),
            KEY deleted_at (deleted_at)
        ) $charset;");
        dbDelta("CREATE TABLE $b (
            id bigint(20) unsigned NOT NULL AUTO_INCREMENT,
            token_hash char(64) NOT NULL DEFAULT '',
            ip_hash char(64) NOT NULL DEFAULT '',
            name varchar(60) NOT NULL DEFAULT '',
            reason varchar(10) NOT NULL DEFAULT 'ban',
            until datetime DEFAULT NULL,
            created_at datetime NOT NULL,
            PRIMARY KEY  (id),
            KEY token_hash (token_hash),
            KEY ip_hash (ip_hash)
        ) $charset;");
        update_option(self::DB_OPTION, self::DB_VERSION, false);
    }

    public static function drop_tables()
    {
        global $wpdb;
        foreach (['sessions', 'messages', 'bans'] as $t) {
            $wpdb->query('DROP TABLE IF EXISTS ' . self::table($t));
        }
        delete_option(self::DB_OPTION);
    }

    // ---- Who is asking ------------------------------------------------------------------------------------------------

    public static function cap()
    {
        return apply_filters('eter_chat_moderator_capability', 'manage_options');
    }

    // The logged-in moderator behind a REST request, or null. The nonce is checked here on purpose: the REST API drops
    // the login for a request without a valid nonce, but Rest::allow_through_blockers() lets Éter's routes through such
    // errors, so without this check another website could make an administrator's browser moderate the chat.
    public static function admin_user($request)
    {
        if (!is_user_logged_in() || !current_user_can(self::cap())) {
            return null;
        }
        $nonce = $request->get_header('x_wp_nonce');
        if (!$nonce) {
            $nonce = $request->get_param('_wpnonce');
        }
        return wp_verify_nonce((string) $nonce, 'wp_rest') ? wp_get_current_user() : null;
    }

    public static function token_hash($token)
    {
        return hash('sha256', (string) $token . wp_salt('auth'));
    }

    private static function public_ip($ip)
    {
        return filter_var($ip, FILTER_VALIDATE_IP, FILTER_FLAG_NO_PRIV_RANGE | FILTER_FLAG_NO_RES_RANGE) !== false;
    }

    // The visitor's address as the settings say to read it (behind a proxy REMOTE_ADDR is the proxy's address).
    public static function client_ip()
    {
        $src = self::settings()['ip_source'];
        $ip = '';
        if ($src === 'cloudflare' && !empty($_SERVER['HTTP_CF_CONNECTING_IP'])) {
            $ip = (string) $_SERVER['HTTP_CF_CONNECTING_IP'];
        } elseif ($src === 'forwarded' && !empty($_SERVER['HTTP_X_FORWARDED_FOR'])) {
            $ip = trim(explode(',', (string) $_SERVER['HTTP_X_FORWARDED_FOR'])[0]);
        }
        if ($ip === '' && !empty($_SERVER['REMOTE_ADDR'])) {
            $ip = (string) $_SERVER['REMOTE_ADDR'];
        }
        return filter_var($ip, FILTER_VALIDATE_IP) !== false ? $ip : '';
    }

    // A salted hash of the address, or '' when there is none or it is a private / reserved one (then it is probably a
    // proxy's, and banning it would ban everybody behind it).
    public static function ip_hash()
    {
        $ip = self::client_ip();
        return ($ip !== '' && self::public_ip($ip)) ? hash('sha256', $ip . wp_salt('auth')) : '';
    }

    // ---- Sessions -----------------------------------------------------------------------------------------------------

    public static function get_session($id)
    {
        global $wpdb;
        $t = self::table('sessions');
        return $wpdb->get_row($wpdb->prepare("SELECT * FROM $t WHERE id = %d", (int) $id), ARRAY_A);
    }

    // The session of a visitor, by the token from the browser.
    public static function visitor_session($token)
    {
        global $wpdb;
        $token = (string) $token;
        if (!preg_match('/^[a-f0-9]{48}$/', $token)) {
            return null;
        }
        $t = self::table('sessions');
        $row = $wpdb->get_row($wpdb->prepare("SELECT * FROM $t WHERE token_hash = %s AND user_id = 0 LIMIT 1", self::token_hash($token)), ARRAY_A);
        return $row ? $row : null;
    }

    // The session of a moderator: made on the first call, it only carries the WordPress user's name.
    public static function admin_session($user)
    {
        global $wpdb;
        $t = self::table('sessions');
        $name = trim((string) $user->display_name) !== '' ? $user->display_name : $user->user_login;
        $name = mb_substr(sanitize_text_field($name), 0, 40);
        $row = $wpdb->get_row($wpdb->prepare("SELECT * FROM $t WHERE user_id = %d LIMIT 1", (int) $user->ID), ARRAY_A);
        if ($row) {
            if ($row['name'] !== $name) {
                $wpdb->update($t, ['name' => $name], ['id' => (int) $row['id']]);
                $row['name'] = $name;
            }
            return $row;
        }
        $now = self::sql_time(self::now());
        $wpdb->insert($t, ['token_hash' => '', 'user_id' => (int) $user->ID, 'name' => $name, 'hue' => 45, 'ip_hash' => '',
                           'status' => 'active', 'created_at' => $now, 'last_seen' => $now]);
        delete_transient('eter_chat_online');                  // show the moderator in the list at once
        return self::get_session((int) $wpdb->insert_id);
    }

    private static function touch($row)
    {
        global $wpdb;
        $t = self::table('sessions');
        $seen = strtotime($row['last_seen'] . ' UTC');
        if (self::now() - $seen >= 5) {
            $wpdb->update($t, ['last_seen' => self::sql_time(self::now())], ['id' => (int) $row['id']]);
            delete_transient('eter_chat_online');
        }
    }

    // The next colour: the golden angle spreads the hues evenly however many people come.
    private static function next_hue()
    {
        $n = (int) get_option('eter_chat_hue_counter', 0) + 1;
        update_option('eter_chat_hue_counter', $n, false);
        return (int) fmod($n * 137.508, 360);
    }

    private static function fold_name($name)
    {
        $n = remove_accents((string) $name);
        return function_exists('mb_strtolower') ? mb_strtolower($n, 'UTF-8') : strtolower($n);
    }

    // A cleaned name, or a WP_Error saying why it cannot be used.
    public static function clean_name($name)
    {
        $s = self::settings();
        $name = trim(preg_replace('/\s+/u', ' ', wp_strip_all_tags((string) $name)));
        $len = mb_strlen($name);
        if ($len < 2 || $len > 20 || !preg_match('/^[\p{L}\p{N}][\p{L}\p{N} _.\-]*$/u', $name)) {
            return new \WP_Error('name', __('Choose a name of 2 to 20 letters, digits, spaces, dots, dashes or underscores.', 'eter-radio'), ['status' => 400]);
        }
        $folded = self::fold_name($name);
        $reserved = self::RESERVED;
        foreach (get_users(['role' => 'administrator', 'fields' => ['display_name', 'user_login']]) as $u) {
            $reserved[] = $u->display_name;
            $reserved[] = $u->user_login;
        }
        foreach ($reserved as $r) {
            if (self::fold_name($r) === $folded) {
                return new \WP_Error('name', __('This name is not available.', 'eter-radio'), ['status' => 400]);
            }
        }
        if (Chat_Filter::contains($name, Chat_Filter::words($s['badwords']), true)) {
            return new \WP_Error('name', __('This name is not allowed.', 'eter-radio'), ['status' => 400]);
        }
        return $name;
    }

    // Is someone in the chat (recently) using this name?
    private static function name_taken($name)
    {
        global $wpdb;
        $t = self::table('sessions');
        $rows = $wpdb->get_col($wpdb->prepare("SELECT name FROM $t WHERE last_seen >= %s AND status = 'active'", self::sql_time(self::now() - 600)));
        $folded = self::fold_name($name);
        foreach ($rows ? $rows : [] as $n) {
            if (self::fold_name($n) === $folded) {
                return true;
            }
        }
        return false;
    }

    // ---- Bans ---------------------------------------------------------------------------------------------------------

    // false when nothing stops these identities from being in the chat; otherwise the end of the ban as a Unix time, or
    // 0 when it has no end.
    public static function banned_until($token_hash, $ip_hash)
    {
        global $wpdb;
        $t = self::table('bans');
        $conds = [];
        $args = [];
        if ($token_hash !== '') {
            $conds[] = 'token_hash = %s';
            $args[] = $token_hash;
        }
        if ($ip_hash !== '' && self::settings()['ban_by_ip']) {
            $conds[] = 'ip_hash = %s';
            $args[] = $ip_hash;
        }
        if (!$conds) {
            return false;
        }
        $args[] = self::sql_time(self::now());
        $rows = $wpdb->get_results($wpdb->prepare(
            "SELECT until FROM $t WHERE (" . implode(' OR ', $conds) . ') AND (until IS NULL OR until > %s)',
            $args
        ), ARRAY_A);
        if (!$rows) {
            return false;
        }
        $latest = 0;
        foreach ($rows as $r) {
            if ($r['until'] === null) {
                return 0;
            }
            $latest = max($latest, (int) strtotime($r['until'] . ' UTC'));
        }
        return $latest;
    }

    private static function add_ban($row, $reason, $seconds)
    {
        global $wpdb;
        $t = self::table('bans');
        $now = self::now();
        $wpdb->insert($t, [
            'token_hash' => (string) $row['token_hash'],
            'ip_hash' => (string) $row['ip_hash'],
            'name' => (string) $row['name'],
            'reason' => $reason,
            'until' => $seconds > 0 ? self::sql_time($now + $seconds) : null,
            'created_at' => self::sql_time($now),
        ]);
        if ($seconds <= 0) {
            $wpdb->query($wpdb->prepare("UPDATE $t SET until = NULL WHERE id = %d", (int) $wpdb->insert_id));
        }
    }

    public static function bans()
    {
        global $wpdb;
        $t = self::table('bans');
        $rows = $wpdb->get_results($wpdb->prepare(
            "SELECT id, name, until, created_at FROM $t WHERE reason = 'ban' AND (until IS NULL OR until > %s) ORDER BY id DESC",
            self::sql_time(self::now())
        ), ARRAY_A);
        return $rows ? $rows : [];
    }

    public static function unban($id)
    {
        global $wpdb;
        $t = self::table('bans');
        $s = self::table('sessions');
        $ban = $wpdb->get_row($wpdb->prepare("SELECT * FROM $t WHERE id = %d", (int) $id), ARRAY_A);
        if (!$ban) {
            return;
        }
        $wpdb->delete($t, ['id' => (int) $id]);
        if ($ban['token_hash'] !== '') {
            $wpdb->query($wpdb->prepare("UPDATE $s SET status = 'active' WHERE token_hash = %s AND status = 'banned'", $ban['token_hash']));
        }
        if ($ban['ip_hash'] !== '') {
            $wpdb->query($wpdb->prepare("UPDATE $s SET status = 'active' WHERE ip_hash = %s AND status = 'banned'", $ban['ip_hash']));
        }
    }

    // ---- Joining ------------------------------------------------------------------------------------------------------

    // A visitor chooses a name. Returns ['token' => …, 'me' => […]] or a WP_Error. $old_token: the token the browser had
    // before (if any), so a kicked or banned visitor cannot simply come back under a new name.
    public static function join($name, $old_token)
    {
        global $wpdb;
        $s = self::settings();
        if (!self::is_open()) {
            return new \WP_Error('closed', self::closed_message(), ['status' => 403]);
        }
        $ip = self::ip_hash();
        $old = preg_match('/^[a-f0-9]{48}$/', (string) $old_token) ? self::token_hash($old_token) : '';
        $until = self::banned_until($old, $ip);
        if ($until !== false) {
            return new \WP_Error('banned', $until === 0 ? __('You are banned from the chat.', 'eter-radio')
                : __('You are not allowed in the chat right now. Try again later.', 'eter-radio'), ['status' => 403]);
        }
        $key = 'eter_chat_join_' . ($ip !== '' ? substr($ip, 0, 16) : 'x');
        $tries = (int) get_transient($key);
        if ($tries >= 10) {
            return new \WP_Error('rate', __('Too many visitors joined from your connection. Please wait a while.', 'eter-radio'), ['status' => 429]);
        }
        $clean = self::clean_name($name);
        if (is_wp_error($clean)) {
            return $clean;
        }
        if (self::name_taken($clean)) {
            return new \WP_Error('taken', __('Somebody in the chat already uses this name.', 'eter-radio'), ['status' => 409]);
        }
        set_transient($key, $tries + 1, 3600);                 // only the visitors that really get in count
        $token = bin2hex(random_bytes(24));
        $now = self::sql_time(self::now());
        $wpdb->insert(self::table('sessions'), [
            'token_hash' => self::token_hash($token), 'user_id' => 0, 'name' => $clean, 'hue' => self::next_hue(),
            'ip_hash' => $ip, 'status' => 'active', 'created_at' => $now, 'last_seen' => $now,
        ]);
        delete_transient('eter_chat_online');
        return ['token' => $token, 'me' => self::me(self::get_session((int) $wpdb->insert_id))];
    }

    private static function me($row)
    {
        $muted = $row['muted_until'] ? max(0, (int) strtotime($row['muted_until'] . ' UTC') - self::now()) : 0;
        return ['id' => (int) $row['id'], 'name' => $row['name'], 'hue' => (int) $row['hue'], 'admin' => (int) $row['user_id'] > 0, 'muted' => $muted];
    }

    // ---- Messages -----------------------------------------------------------------------------------------------------

    // Plain text: no tags, no control characters, one space between words, cut to the maximum length.
    public static function clean_text($text, $max)
    {
        $text = wp_strip_all_tags((string) $text);
        $text = preg_replace('/[\x00-\x1F\x7F]+/u', ' ', $text);
        $text = trim(preg_replace('/\s+/u', ' ', $text));
        return mb_substr($text, 0, $max);
    }

    private static function has_link($text)
    {
        return (bool) preg_match('~(?:https?://|www\.|\b[a-z0-9-]+\.(?:com|net|org|nl|hu|io|info|me|ly|co|ru|xyz|tk|ml|ga|cf|gq|biz|online|site|top)\b)~i', $text);
    }

    // Posts a message. $row is the poster's session. Returns ['id' => n] or a WP_Error.
    public static function send($row, $text)
    {
        global $wpdb;
        $s = self::settings();
        $is_admin = (int) $row['user_id'] > 0;
        if ($row['status'] !== 'active') {
            return new \WP_Error('removed', __('You are not in the chat any more.', 'eter-radio'), ['status' => 403]);
        }
        if (!$is_admin && !self::is_open()) {
            return new \WP_Error('closed', self::closed_message(), ['status' => 403]);
        }
        $now = self::now();
        if (!$is_admin && $row['muted_until'] && strtotime($row['muted_until'] . ' UTC') > $now) {
            return new \WP_Error('muted', __('You have been silenced by a moderator.', 'eter-radio'), ['status' => 403]);
        }
        $text = self::clean_text($text, $s['max_length']);
        if ($text === '') {
            return new \WP_Error('empty', __('Write a message first.', 'eter-radio'), ['status' => 400]);
        }
        if (!$is_admin) {
            if ($s['block_links'] && self::has_link($text)) {
                return new \WP_Error('links', __('Links are not allowed in the chat.', 'eter-radio'), ['status' => 400]);
            }
            $m = self::table('messages');
            $recent = $wpdb->get_results($wpdb->prepare("SELECT message, created_at FROM $m WHERE session_id = %d ORDER BY id DESC LIMIT 5", (int) $row['id']), ARRAY_A);
            if ($recent) {
                $last = strtotime($recent[0]['created_at'] . ' UTC');
                $fifth = strtotime($recent[count($recent) - 1]['created_at'] . ' UTC');
                if ($now - $last < $s['min_interval'] || (count($recent) >= 5 && $now - $fifth < 15)) {
                    return new \WP_Error('rate', __('You are sending messages too fast. Slow down a little.', 'eter-radio'), ['status' => 429]);
                }
                if ($recent[0]['message'] === $text && $now - $last < 30) {
                    return new \WP_Error('duplicate', __('You just said that.', 'eter-radio'), ['status' => 400]);
                }
            }
            $text = Chat_Filter::mask($text, Chat_Filter::words($s['badwords']), (bool) $s['badwords_inside'])[0];
        }
        if (!$wpdb->has_cap('utf8mb4')) {
            $text = preg_replace('/[\x{10000}-\x{10FFFF}]/u', '', $text);     // a 3-byte database cannot store emoji
        }
        $ok = $wpdb->insert(self::table('messages'), [
            'session_id' => (int) $row['id'], 'name' => $row['name'], 'hue' => (int) $row['hue'], 'is_admin' => $is_admin ? 1 : 0,
            'message' => $text, 'created_at' => self::sql_time($now),
        ]);
        if (!$ok) {
            return new \WP_Error('db', __('The message could not be saved.', 'eter-radio'), ['status' => 500]);
        }
        $wpdb->update(self::table('sessions'), ['last_seen' => self::sql_time($now)], ['id' => (int) $row['id']]);
        delete_transient('eter_chat_online');
        return ['id' => (int) $wpdb->insert_id];
    }

    // ---- Polling ------------------------------------------------------------------------------------------------------

    // Who is online, kept for 3 seconds so many visitors do not mean many queries.
    private static function online_rows()
    {
        global $wpdb;
        $cached = get_transient('eter_chat_online');
        if (is_array($cached)) {
            return $cached;
        }
        $t = self::table('sessions');
        $rows = $wpdb->get_results($wpdb->prepare(
            "SELECT id, name, hue, user_id, muted_until FROM $t WHERE last_seen >= %s AND status = 'active' ORDER BY user_id DESC, name ASC",
            self::sql_time(self::now() - self::ONLINE_WINDOW)
        ), ARRAY_A);
        $rows = $rows ? $rows : [];
        set_transient('eter_chat_online', $rows, 3);
        return $rows;
    }

    // The answer to a poll. $row: the caller's session or null; $since: the id of the last message the browser has.
    public static function poll($row, $since)
    {
        global $wpdb;
        $s = self::settings();
        $now = self::now();
        $admin = $row && (int) $row['user_id'] > 0;
        $out = [
            'open' => self::is_open(), 'closed_message' => self::closed_message(), 'mode' => $s['mode'],
            'joined' => false, 'me' => null, 'messages' => [], 'removed' => [], 'online' => null, 'online_count' => 0,
            'max_length' => (int) $s['max_length'], 'kicked' => false, 'banned' => false, 'banned_until' => 0,
            'can_moderate' => $admin, 'server_time' => $now * 1000,
            'schedule' => null,
        ];
        if (!$out['open']) {
            $out['schedule'] = self::schedule_info($now);    // only a scheduled chat says when it opens again
        }
        self::maybe_cleanup();
        if (!$row) {
            return $out;
        }
        if ($row['status'] === 'kicked') {
            $wpdb->delete(self::table('sessions'), ['id' => (int) $row['id']]);
            $out['kicked'] = true;
            return $out;
        }
        if ($row['status'] === 'banned') {
            $until = self::banned_until((string) $row['token_hash'], (string) $row['ip_hash']);
            if ($until !== false) {
                $out['banned'] = true;
                $out['banned_until'] = $until ? $until * 1000 : 0;
                return $out;
            }
            // the ban has run out: the visitor is back
            $wpdb->update(self::table('sessions'), ['status' => 'active'], ['id' => (int) $row['id']]);
            $row['status'] = 'active';
        }
        self::touch($row);
        $out['joined'] = true;
        $out['me'] = self::me($row);
        if (!$out['open'] && !$admin) {
            return $out;                                   // closed: no messages, no list
        }
        $m = self::table('messages');
        $cols = 'id, session_id, name, hue, is_admin, message, created_at';
        $since = max(0, (int) $since);
        if ($since > 0) {
            $rows = $wpdb->get_results($wpdb->prepare("SELECT $cols FROM $m WHERE id > %d AND deleted = 0 ORDER BY id ASC LIMIT 100", $since), ARRAY_A);
            $gone = $wpdb->get_col($wpdb->prepare("SELECT id FROM $m WHERE deleted = 1 AND deleted_at >= %s", self::sql_time($now - 120)));
            $out['removed'] = array_map('intval', $gone ? $gone : []);
        } else {
            $rows = $wpdb->get_results($wpdb->prepare("SELECT $cols FROM $m WHERE deleted = 0 ORDER BY id DESC LIMIT %d", self::HISTORY), ARRAY_A);
            $rows = array_reverse($rows ? $rows : []);
        }
        foreach ($rows ? $rows : [] as $r) {
            $msg = ['id' => (int) $r['id'], 'name' => $r['name'], 'hue' => (int) $r['hue'], 'admin' => (bool) $r['is_admin'],
                    'text' => $r['message'], 't' => (int) strtotime($r['created_at'] . ' UTC'), 'mine' => (int) $r['session_id'] === (int) $row['id']];
            $out['messages'][] = $msg;
        }
        $online = self::online_rows();
        $out['online_count'] = count($online);
        if ($admin || $s['show_online']) {
            $list = [];
            foreach ($online as $o) {
                $muted = $o['muted_until'] && strtotime($o['muted_until'] . ' UTC') > $now;
                $item = ['name' => $o['name'], 'hue' => (int) $o['hue'], 'admin' => (int) $o['user_id'] > 0, 'muted' => (bool) $muted,
                         'me' => (int) $o['id'] === (int) $row['id']];
                if ($admin) {
                    $item['id'] = (int) $o['id'];
                }
                $list[] = $item;
            }
            $out['online'] = $list;
        }
        return $out;
    }

    // ---- Moderation ---------------------------------------------------------------------------------------------------

    // An administrator acts on a visitor / a message / the chat. Returns an array (what changed) or a WP_Error.
    public static function moderate($action, $session_id, $message_id)
    {
        global $wpdb;
        $s = self::settings();
        $now = self::now();
        $st = self::table('sessions');
        $mt = self::table('messages');
        if ($action === 'toggle') {
            $open = self::is_open();
            $s['mode'] = $open ? 'off' : 'on';
            self::save_settings($s);
            return ['mode' => $s['mode'], 'open' => !$open];
        }
        if ($action === 'delete') {
            $wpdb->query($wpdb->prepare("UPDATE $mt SET deleted = 1, deleted_at = %s WHERE id = %d", self::sql_time($now), (int) $message_id));
            return ['deleted' => (int) $message_id];
        }
        $target = self::get_session($session_id);
        if (!$target || (int) $target['user_id'] > 0) {
            return new \WP_Error('target', __('This visitor is not in the chat.', 'eter-radio'), ['status' => 404]);
        }
        delete_transient('eter_chat_online');
        switch ($action) {
            case 'silence':
                $secs = $s['silence_minutes'] > 0 ? $s['silence_minutes'] * 60 : 10 * 365 * 86400;
                $wpdb->update($st, ['muted_until' => self::sql_time($now + $secs)], ['id' => (int) $target['id']]);
                return ['silenced' => (int) $target['id']];
            case 'unsilence':
                $wpdb->query($wpdb->prepare("UPDATE $st SET muted_until = NULL WHERE id = %d", (int) $target['id']));
                return ['unsilenced' => (int) $target['id']];
            case 'kick':
                if ($s['kick_seconds'] > 0) {
                    self::add_ban($target, 'kick', $s['kick_seconds']);
                }
                $wpdb->update($st, ['status' => 'kicked'], ['id' => (int) $target['id']]);
                return ['kicked' => (int) $target['id']];
            case 'ban':
                self::add_ban($target, 'ban', $s['ban_hours'] * 3600);
                $wpdb->update($st, ['status' => 'banned'], ['id' => (int) $target['id']]);
                // what a banned person wrote goes with them
                $wpdb->query($wpdb->prepare("UPDATE $mt SET deleted = 1, deleted_at = %s WHERE session_id = %d AND deleted = 0", self::sql_time($now), (int) $target['id']));
                return ['banned' => (int) $target['id']];
        }
        return new \WP_Error('action', 'Unknown action.', ['status' => 400]);
    }

    public static function clear_messages()
    {
        global $wpdb;
        $wpdb->query('DELETE FROM ' . self::table('messages'));
    }

    // ---- Housekeeping -------------------------------------------------------------------------------------------------

    // Once an hour (while somebody polls): old messages, forgotten sessions and ended bans go.
    public static function maybe_cleanup()
    {
        global $wpdb;
        if (get_transient('eter_chat_cleanup')) {
            return;
        }
        set_transient('eter_chat_cleanup', 1, 3600);
        $now = self::now();
        $s = self::settings();
        $wpdb->query($wpdb->prepare('DELETE FROM ' . self::table('messages') . ' WHERE created_at < %s', self::sql_time($now - $s['retention_days'] * 86400)));
        $wpdb->query($wpdb->prepare('DELETE FROM ' . self::table('messages') . ' WHERE deleted = 1 AND deleted_at < %s', self::sql_time($now - 3600)));
        $wpdb->query($wpdb->prepare('DELETE FROM ' . self::table('sessions') . ' WHERE user_id = 0 AND last_seen < %s', self::sql_time($now - 2 * 86400)));
        $wpdb->query($wpdb->prepare('DELETE FROM ' . self::table('bans') . ' WHERE until IS NOT NULL AND until < %s', self::sql_time($now - 86400)));
    }
}
