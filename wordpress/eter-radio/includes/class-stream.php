<?php
// The stream player: a play / stop button, volume, the artist and title that are on air, and a live audio spectrum with
// two speaker cabinets whose cones and rings move with the music.
//
//   [eter_streamplayer]    speakers="yes|no"  visualizer="yes|no"  popout="yes|no"
//
// Settings: Settings → Éter Stream Player. Where the artist and title come from: Éter itself (the default: the site already
// knows what is on air, so there is no request to the stream server), or an Icecast / Shoutcast status page.

namespace Eter\Radio;

if (!defined('ABSPATH')) {
    exit;
}

class Stream
{
    const OPTION = 'eter_radio_stream';
    const TYPES = ['eter', 'icecast', 'shoutcast2', 'shoutcast1', 'none'];
    const FIXES = ['none', 'double-utf8', 'windows-1252'];

    private static $instances = 0;
    private static $enqueued = false;

    // ---- Settings -----------------------------------------------------------------------------------------------------

    public static function defaults()
    {
        return [
            'stream_url' => '',
            'metadata_type' => 'eter',            // eter | icecast | shoutcast2 | shoutcast1 | none
            'metadata_url' => '',
            'mount_point' => '',
            'charset_fix' => 'none',              // none | double-utf8 | windows-1252
            'station_name' => '',                 // empty: "Live Radio"
            'offline_text' => '',                 // empty: "Stream is currently offline"
            'poll_interval' => 15,
            'color_bg' => '#12141c',
            'color_primary' => '#00e5ff',
            'color_accent' => '#ff2fb0',
            'color_text' => '#eaf6ff',
        ];
    }

    // Cleans a settings array (stored, imported, or from the form) and fills what is missing.
    public static function normalize(array $in)
    {
        $d = self::defaults();
        $o = $d;
        $get = function ($k) use ($in, $d) {
            return array_key_exists($k, $in) && $in[$k] !== null ? $in[$k] : $d[$k];
        };
        $o['stream_url'] = esc_url_raw(trim((string) $get('stream_url')));
        $type = (string) $get('metadata_type');
        $o['metadata_type'] = in_array($type, self::TYPES, true) ? $type : 'eter';
        $o['metadata_url'] = esc_url_raw(trim((string) $get('metadata_url')));
        $o['mount_point'] = sanitize_text_field((string) $get('mount_point'));
        $fix = (string) $get('charset_fix');
        $o['charset_fix'] = in_array($fix, self::FIXES, true) ? $fix : 'none';
        $o['station_name'] = mb_substr(sanitize_text_field((string) $get('station_name')), 0, 100);
        $o['offline_text'] = mb_substr(sanitize_text_field((string) $get('offline_text')), 0, 100);
        $o['poll_interval'] = max(5, min(300, (int) $get('poll_interval')));     // not faster than every 5 s
        foreach (['color_bg', 'color_primary', 'color_accent', 'color_text'] as $k) {
            $c = sanitize_hex_color((string) $get($k));
            $o[$k] = $c ? $c : $d[$k];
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

    public static function station_name()
    {
        $n = self::settings()['station_name'];
        return $n !== '' ? $n : __('Live Radio', 'eter-radio');
    }

    public static function offline_text()
    {
        $t = self::settings()['offline_text'];
        return $t !== '' ? $t : __('Stream is currently offline', 'eter-radio');
    }

    // ---- Hooks --------------------------------------------------------------------------------------------------------

    public static function init()
    {
        add_shortcode('eter_streamplayer', [__CLASS__, 'shortcode']);
        add_action('template_redirect', [__CLASS__, 'maybe_render_popout']);
    }

    public static function register_rest()
    {
        register_rest_route(Rest::NS, '/stream', [
            'methods' => 'GET',
            'callback' => [__CLASS__, 'rest_now'],
            'permission_callback' => '__return_true',
        ]);
    }

    public static function rest_now()
    {
        $res = new \WP_REST_Response(self::now_playing());
        $res->header('Cache-Control', 'no-store, max-age=0');
        return $res;
    }

    // ---- Assets -------------------------------------------------------------------------------------------------------

    // The colours from the settings are CSS variables, written before "Your CSS" so that your own CSS can still change them.
    public static function enqueue()
    {
        if (self::$enqueued) {
            return;
        }
        self::$enqueued = true;
        $s = self::settings();
        $url = plugins_url('assets/', ETER_RADIO_FILE);
        wp_register_style('eter-stream', $url . 'eter-stream.css', [], ETER_RADIO_VERSION);
        wp_register_script('eter-stream', $url . 'eter-stream.js', [], ETER_RADIO_VERSION, true);
        list($imports, $custom) = Blocks::split_imports(Settings::all()['custom_css']);
        $vars = sprintf('.eter-sp-stage{--eter-sp-color-bg:%s;--eter-sp-color-primary:%s;--eter-sp-color-accent:%s;--eter-sp-color-text:%s}',
            $s['color_bg'], $s['color_primary'], $s['color_accent'], $s['color_text']);
        wp_add_inline_style('eter-stream', $imports . $vars . ($custom !== '' ? "\n" . $custom : ''));
        wp_localize_script('eter-stream', 'eterStream', [
            'rest' => esc_url_raw(rest_url('eter/v1/')),
            'streamUrl' => $s['stream_url'],
            'pollInterval' => $s['poll_interval'] * 1000,
            'stationName' => self::station_name(),
            'offlineText' => self::offline_text(),
            'popoutUrl' => add_query_arg('eter_player_popout', '1', home_url('/')),
            'i18n' => [
                'play' => __('Play', 'eter-radio'),
                'stop' => __('Stop', 'eter-radio'),
                'live' => __('Live', 'eter-radio'),
                'offline' => __('Offline', 'eter-radio'),
                'connecting' => __('Connecting…', 'eter-radio'),
                'volume' => __('Volume', 'eter-radio'),
                'error' => __('Playback error, please try again', 'eter-radio'),
                'popout' => __('Open player in new window', 'eter-radio'),
            ],
        ]);
        wp_enqueue_style('eter-stream');
        wp_enqueue_script('eter-stream');
    }

    // ---- The pop-out window -------------------------------------------------------------------------------------------

    // A bare page with only the player (no theme around it) for the pop-out button.
    public static function maybe_render_popout()
    {
        if (!isset($_GET['eter_player_popout']) || self::settings()['stream_url'] === '') {
            return;
        }
        self::enqueue();
        $bg = self::settings()['color_bg'];
        nocache_headers();
        header('Content-Type: text/html; charset=' . get_bloginfo('charset'));
        ?>
<!DOCTYPE html>
<html <?php language_attributes(); ?>>
<head>
    <meta charset="<?php bloginfo('charset'); ?>">
    <meta name="viewport" content="width=device-width, initial-scale=1">
    <meta name="robots" content="noindex">
    <title><?php echo esc_html(self::station_name()); ?></title>
    <?php wp_print_styles(['eter-stream']); ?>
    <style>
        html, body { margin: 0; padding: 16px; min-height: 100%; box-sizing: border-box; background: <?php echo esc_html($bg); ?>; display: flex; align-items: center; justify-content: center; }
        .eter-sp-stage { max-width: none; }
    </style>
</head>
<body>
    <?php
    echo self::shortcode(['popout' => 'no']);
    wp_print_scripts(['eter-stream']);
    ?>
</body>
</html>
        <?php
        exit;
    }

    // ---- The shortcode ------------------------------------------------------------------------------------------------

    public static function shortcode($atts)
    {
        $a = shortcode_atts(['speakers' => 'yes', 'visualizer' => 'yes', 'popout' => 'yes'], is_array($atts) ? $atts : [], 'eter_streamplayer');
        $s = self::settings();
        if ($s['stream_url'] === '') {
            if (current_user_can(Chat::cap())) {      // only an administrator is told what is missing
                return '<div class="eter-sp-player eter-sp-unconfigured"><p>' . esc_html__('Éter stream player: no stream address set yet.', 'eter-radio')
                    . ' <a href="' . esc_url(Stream_Admin::url()) . '">' . esc_html__('Add one in Settings', 'eter-radio') . '</a></p></div>';
            }
            return '';
        }
        self::enqueue();
        self::$instances++;
        $id = 'eter-sp-' . self::$instances;
        $speakers = $a['speakers'] !== 'no';
        $visualizer = $a['visualizer'] !== 'no';
        $popout = $a['popout'] !== 'no';
        $play = esc_attr__('Play', 'eter-radio');
        ob_start();
        ?>
        <div class="eter-sp-stage<?php echo $speakers ? '' : ' eter-sp-no-speakers'; ?>" id="<?php echo esc_attr($id); ?>-stage">
            <?php if ($speakers) : ?><div class="eter-sp-speaker eter-sp-speaker--left" aria-hidden="true"><?php echo self::speaker_svg($id . '-l'); ?></div><?php endif; ?>
            <div class="eter-sp-player" id="<?php echo esc_attr($id); ?>">
                <?php if ($visualizer) : ?><canvas class="eter-sp-visualizer" aria-hidden="true"></canvas><?php endif; ?>
                <?php if ($popout) : ?>
                <button type="button" class="eter-sp-popout-btn" title="<?php esc_attr_e('Open player in new window', 'eter-radio'); ?>" aria-label="<?php esc_attr_e('Open player in new window', 'eter-radio'); ?>">
                    <svg viewBox="0 0 24 24" aria-hidden="true"><path d="M19 19H5V5h7V3H5c-1.1 0-2 .9-2 2v14c0 1.1.9 2 2 2h14c1.1 0 2-.9 2-2v-7h-2v7zM14 3v2h3.59l-9.83 9.83 1.41 1.41L19 6.41V10h2V3h-7z"/></svg>
                </button>
                <?php endif; ?>
                <div class="eter-sp-controls">
                    <button type="button" class="eter-sp-play-btn" aria-label="<?php echo $play; ?>">
                        <svg class="eter-sp-icon-play" viewBox="0 0 24 24" aria-hidden="true"><path d="M8 5v14l11-7z"/></svg>
                        <svg class="eter-sp-icon-stop" viewBox="0 0 24 24" aria-hidden="true" hidden><path d="M6 6h12v12H6z"/></svg>
                    </button>
                    <div class="eter-sp-track-info">
                        <div class="eter-sp-status">
                            <span class="eter-sp-status-dot" data-state="offline"></span>
                            <span class="eter-sp-status-label"><?php esc_html_e('Connecting…', 'eter-radio'); ?></span>
                        </div>
                        <div class="eter-sp-track-text">
                            <span class="eter-sp-artist"></span>
                            <span class="eter-sp-title"><?php echo esc_html(self::station_name()); ?></span>
                        </div>
                    </div>
                    <div class="eter-sp-volume">
                        <svg class="eter-sp-icon-volume" viewBox="0 0 24 24" aria-hidden="true"><path d="M3 10v4h4l5 5V5L7 10H3zm13.5 2A4.5 4.5 0 0 0 14 7.97v8.05c1.48-.73 2.5-2.25 2.5-4.02zM14 3.23v2.06c2.89.86 5 3.54 5 6.71s-2.11 5.85-5 6.71v2.06c4.01-.91 7-4.49 7-8.77s-2.99-7.86-7-8.77z"/></svg>
                        <input type="range" class="eter-sp-volume-slider" min="0" max="100" value="80" aria-label="<?php esc_attr_e('Volume', 'eter-radio'); ?>">
                    </div>
                </div>
            </div>
            <?php if ($speakers) : ?><div class="eter-sp-speaker eter-sp-speaker--right" aria-hidden="true"><?php echo self::speaker_svg($id . '-r'); ?></div><?php endif; ?>
        </div>
        <?php
        return ob_get_clean();
    }

    // The 3-way speaker cabinet (tweeter, midrange, woofer, bass port) on both sides of the player.
    private static function speaker_svg($suffix)
    {
        $suffix = sanitize_html_class($suffix);
        return <<<SVG
<svg class="eter-sp-speaker-svg" width="240" height="480" viewBox="0 0 240 480" xmlns="http://www.w3.org/2000/svg">
    <defs>
        <linearGradient id="eter-sp-cab-grad-{$suffix}" x1="0" y1="0" x2="1" y2="0">
            <stop offset="0%" stop-color="#767f90"/>
            <stop offset="12%" stop-color="#525a69"/>
            <stop offset="50%" stop-color="#626b7c"/>
            <stop offset="88%" stop-color="#454c59"/>
            <stop offset="100%" stop-color="#626b7c"/>
        </linearGradient>
        <radialGradient id="eter-sp-cone-grad-{$suffix}" cx="35%" cy="32%" r="75%">
            <stop offset="0%" stop-color="#a7afbd"/>
            <stop offset="55%" stop-color="#4b5261"/>
            <stop offset="100%" stop-color="#20242c"/>
        </radialGradient>
        <radialGradient id="eter-sp-cap-grad-{$suffix}" cx="35%" cy="32%" r="75%">
            <stop offset="0%" stop-color="#d7dce4"/>
            <stop offset="100%" stop-color="#7a8493"/>
        </radialGradient>
    </defs>
    <rect x="4" y="4" width="232" height="472" rx="16" fill="url(#eter-sp-cab-grad-{$suffix})" stroke="#22252d" stroke-width="2"/>
    <rect x="11" y="11" width="218" height="458" rx="11" fill="none" stroke="rgba(255,255,255,0.10)" stroke-width="2"/>
    <ellipse cx="120" cy="412" rx="22" ry="13" fill="#0c0e13"/>
    <ellipse cx="120" cy="412" rx="22" ry="13" fill="none" stroke="rgba(255,255,255,0.14)" stroke-width="2"/>
    <rect x="92" y="446" width="56" height="9" rx="2.5" fill="rgba(255,255,255,0.09)"/>
    <circle cx="120" cy="450.5" r="1.6" fill="rgba(255,255,255,0.35)"/>
    <g transform="translate(120,306)">
        <g class="eter-sp-driver eter-sp-driver--woofer">
            <circle class="eter-sp-ring eter-sp-ring--bass" r="78" fill="none" stroke-width="3"/>
            <circle r="74" fill="#22252d"/>
            <circle r="74" fill="none" stroke="rgba(255,255,255,0.12)" stroke-width="2"/>
            <circle r="62" fill="url(#eter-sp-cone-grad-{$suffix})"/>
            <circle r="62" fill="none" stroke="#101318" stroke-width="3"/>
            <circle r="49" fill="none" stroke="rgba(255,255,255,0.07)" stroke-width="1"/>
            <circle r="21" fill="url(#eter-sp-cap-grad-{$suffix})"/>
            <circle r="21" fill="none" stroke="#101318" stroke-width="1.5"/>
            <circle cx="-6" cy="-8" r="4" fill="rgba(255,255,255,0.4)"/>
            <circle cx="0" cy="-70" r="3.2" fill="#0c0e13"/>
            <circle cx="0" cy="70" r="3.2" fill="#0c0e13"/>
            <circle cx="-70" cy="0" r="3.2" fill="#0c0e13"/>
            <circle cx="70" cy="0" r="3.2" fill="#0c0e13"/>
            <circle cx="-49" cy="-49" r="3.2" fill="#0c0e13"/>
            <circle cx="49" cy="-49" r="3.2" fill="#0c0e13"/>
            <circle cx="-49" cy="49" r="3.2" fill="#0c0e13"/>
            <circle cx="49" cy="49" r="3.2" fill="#0c0e13"/>
        </g>
    </g>
    <g transform="translate(120,157)">
        <g class="eter-sp-driver eter-sp-driver--mid">
            <circle class="eter-sp-ring eter-sp-ring--mid" r="51" fill="none" stroke-width="2.5"/>
            <circle r="47" fill="#22252d"/>
            <circle r="47" fill="none" stroke="rgba(255,255,255,0.12)" stroke-width="2"/>
            <circle r="39" fill="url(#eter-sp-cone-grad-{$suffix})"/>
            <circle r="39" fill="none" stroke="#101318" stroke-width="2"/>
            <circle r="14" fill="url(#eter-sp-cap-grad-{$suffix})"/>
            <circle r="14" fill="none" stroke="#101318" stroke-width="1"/>
            <circle cx="-4" cy="-5" r="2.6" fill="rgba(255,255,255,0.4)"/>
            <circle cx="0" cy="-45" r="2.6" fill="#0c0e13"/>
            <circle cx="0" cy="45" r="2.6" fill="#0c0e13"/>
            <circle cx="-45" cy="0" r="2.6" fill="#0c0e13"/>
            <circle cx="45" cy="0" r="2.6" fill="#0c0e13"/>
        </g>
    </g>
    <g transform="translate(120,56)">
        <g class="eter-sp-driver eter-sp-driver--tweeter">
            <circle class="eter-sp-ring eter-sp-ring--treble" r="30" fill="none" stroke-width="2"/>
            <circle r="27" fill="#22252d"/>
            <circle r="27" fill="none" stroke="rgba(255,255,255,0.12)" stroke-width="1.5"/>
            <circle r="19" fill="url(#eter-sp-cone-grad-{$suffix})"/>
            <circle r="9.5" fill="url(#eter-sp-cap-grad-{$suffix})"/>
            <circle cx="-3.5" cy="-4.5" r="2.6" fill="rgba(255,255,255,0.45)"/>
            <circle cx="0" cy="-25" r="2.2" fill="#0c0e13"/>
            <circle cx="0" cy="25" r="2.2" fill="#0c0e13"/>
            <circle cx="-25" cy="0" r="2.2" fill="#0c0e13"/>
            <circle cx="25" cy="0" r="2.2" fill="#0c0e13"/>
        </g>
    </g>
</svg>
SVG;
    }

    // ---- What is on air -----------------------------------------------------------------------------------------------

    // ['online' => bool, 'artist' => string, 'title' => string]. From Éter itself, or from the stream server's status page
    // (kept for a few seconds, so many visitors do not all ask the stream server).
    public static function now_playing()
    {
        $s = self::settings();
        $none = ['online' => false, 'artist' => '', 'title' => ''];
        if ($s['metadata_type'] === 'eter') {
            $state = State::get();
            $online = State::online($state);
            $now = $online && !empty($state['now']) ? $state['now'] : null;
            return ['online' => $online, 'artist' => $now ? (string) $now['artist'] : '', 'title' => $now ? (string) $now['title'] : ''];
        }
        $key = 'eter_stream_now_' . md5($s['metadata_type'] . $s['metadata_url'] . $s['stream_url']);
        $cached = get_transient($key);
        if (is_array($cached)) {
            return $cached;
        }
        $result = self::fetch($s);
        set_transient($key, $result, max(5, $s['poll_interval'] - 2));
        return is_array($result) ? $result : $none;
    }

    private static function fetch(array $s)
    {
        $none = ['online' => false, 'artist' => '', 'title' => ''];
        if ($s['metadata_type'] === 'none') {
            return self::reachable($s);
        }
        if ($s['metadata_url'] === '') {
            return $none;
        }
        $response = wp_remote_get($s['metadata_url'], ['timeout' => 6]);
        if (is_wp_error($response) || (int) wp_remote_retrieve_response_code($response) !== 200) {
            return $none;
        }
        $body = wp_remote_retrieve_body($response);
        switch ($s['metadata_type']) {
            case 'icecast':
                return self::parse_icecast($body, $s);
            case 'shoutcast2':
                return self::parse_shoutcast2($body, $s);
            case 'shoutcast1':
                return self::parse_shoutcast1($body, $s);
        }
        return $none;
    }

    // Without metadata: is the stream itself there?
    private static function reachable(array $s)
    {
        if ($s['stream_url'] === '') {
            return ['online' => false, 'artist' => '', 'title' => ''];
        }
        $response = wp_remote_head($s['stream_url'], ['timeout' => 5]);
        return ['online' => !is_wp_error($response) && (int) wp_remote_retrieve_response_code($response) < 400, 'artist' => '', 'title' => ''];
    }

    // Repairs the usual character-set mix-ups in metadata from a stream server.
    public static function fix_encoding($text, $mode)
    {
        if ($text === '' || !function_exists('mb_convert_encoding')) {
            return $text;
        }
        switch ($mode) {
            case 'double-utf8':
                $fixed = @mb_convert_encoding($text, 'ISO-8859-1', 'UTF-8');
                return ($fixed !== false && $fixed !== '') ? $fixed : $text;
            case 'windows-1252':
                if (function_exists('mb_check_encoding') && mb_check_encoding($text, 'UTF-8') && mb_detect_encoding($text, ['ASCII', 'UTF-8'], true)) {
                    return $text;
                }
                $fixed = @mb_convert_encoding($text, 'UTF-8', 'Windows-1252');
                return $fixed !== false ? $fixed : $text;
        }
        return $text;
    }

    // "Artist - Title" (the ICY way) into its two parts.
    public static function split_artist_title($combined, $mode)
    {
        $combined = self::fix_encoding((string) $combined, $mode);
        $combined = trim(html_entity_decode(wp_strip_all_tags($combined), ENT_QUOTES));
        if ($combined === '') {
            return ['', ''];
        }
        if (strpos($combined, ' - ') !== false) {
            $p = explode(' - ', $combined, 2);
            return [trim($p[0]), trim($p[1])];
        }
        return ['', $combined];
    }

    public static function parse_icecast($body, array $s)
    {
        $none = ['online' => false, 'artist' => '', 'title' => ''];
        $data = json_decode($body, true);
        if (!is_array($data) || empty($data['icestats']['source'])) {
            return $none;
        }
        $sources = $data['icestats']['source'];
        if (isset($sources['listenurl'])) {
            $sources = [$sources];
        }
        $mount = trim($s['mount_point']);
        $source = $sources[0];
        if ($mount !== '') {
            foreach ($sources as $candidate) {
                if (!empty($candidate['listenurl']) && strpos($candidate['listenurl'], $mount) !== false) {
                    $source = $candidate;
                    break;
                }
            }
        }
        $raw = isset($source['title']) ? $source['title'] : (isset($source['yp_currently_playing']) ? $source['yp_currently_playing'] : '');
        list($artist, $title) = self::split_artist_title($raw, $s['charset_fix']);
        return ['online' => true, 'artist' => $artist, 'title' => $title];
    }

    public static function parse_shoutcast2($body, array $s)
    {
        $data = json_decode($body, true);
        if (!is_array($data)) {
            return ['online' => false, 'artist' => '', 'title' => ''];
        }
        $online = !empty($data['streamstatus']) && (int) $data['streamstatus'] === 1;
        list($artist, $title) = self::split_artist_title(isset($data['songtitle']) ? $data['songtitle'] : '', $s['charset_fix']);
        if ($artist === '' && isset($data['artist'])) {
            $artist = sanitize_text_field(self::fix_encoding((string) $data['artist'], $s['charset_fix']));
        }
        return ['online' => $online, 'artist' => $artist, 'title' => $title];
    }

    // The classic 7.html: <body>listeners,status,peak,max,unique,bitrate,songtitle</body>
    public static function parse_shoutcast1($body, array $s)
    {
        $parts = explode(',', wp_strip_all_tags($body), 7);
        if (count($parts) < 7) {
            return ['online' => false, 'artist' => '', 'title' => ''];
        }
        list($artist, $title) = self::split_artist_title($parts[6], $s['charset_fix']);
        return ['online' => (int) trim($parts[1]) > 0, 'artist' => $artist, 'title' => $title];
    }
}
