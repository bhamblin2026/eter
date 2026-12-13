<?php
// The blocks (Now playing, Up next, Recently played, Most played, Most requested, Song request, Chat) and the same as
// shortcodes for classic themes and page builders: [eter_now_playing], [eter_up_next count="5"], [eter_recently_played
// count="5"], [eter_most_played period="week"], [eter_most_requested period="month"], [eter_request].
// The server renders the current state, the script in the page keeps it up to date.

namespace Eter\Radio;

if (!defined('ABSPATH')) {
    exit;
}

class Blocks
{
    // The handle of the last stylesheet (base, or the chosen preset): the block asks for it and it pulls in the others.
    private static $style = 'eter-radio';

    public static function register()
    {
        $url = plugins_url('assets/', ETER_RADIO_FILE);
        $settings = Settings::all();

        // @import (for example a Google Font) only works at the very start of a stylesheet, so those lines are moved
        // to the front of the inline CSS, before the one rule the plugin adds itself.
        list($imports, $custom) = self::split_imports($settings['custom_css']);

        // The stylesheets: the base one (plain default look), then the chosen preset (one or two small files that only
        // change variables), then your own CSS. "none": no stylesheet at all, only the one rule the script needs
        // ([hidden] must hide). Presets are linked files so that the pictures in them (../images/) resolve.
        $base = '.eter-block [hidden]{display:none !important}';
        $preset = $settings['preset'];
        if ($preset === Presets::NONE) {
            wp_register_style('eter-radio', false, [], ETER_RADIO_VERSION);
            $inline = $imports . $base . "\n" . $custom;
        } else {
            wp_register_style('eter-radio', $url . 'eter-radio.css', [], ETER_RADIO_VERSION);
            self::$style = 'eter-radio';
            foreach (Presets::chain($preset) as $slug) {
                $handle = 'eter-radio-preset-' . $slug;
                wp_register_style($handle, plugins_url('presets/' . $slug . '.css', ETER_RADIO_FILE), [self::$style], ETER_RADIO_VERSION);
                self::$style = $handle;
            }
            $inline = $imports . $custom;
        }
        if (trim($inline) !== '') {
            wp_add_inline_style(self::$style, $inline);      // after the stylesheets above: it wins
        }

        wp_register_script('eter-radio', $url . 'eter-radio.js', [], ETER_RADIO_VERSION, true);
        wp_register_script('eter-radio-editor', $url . 'editor.js',
            ['wp-blocks', 'wp-element', 'wp-components', 'wp-block-editor', 'wp-server-side-render', 'wp-i18n'],
            ETER_RADIO_VERSION, true);
        wp_set_script_translations('eter-radio-editor', 'eter-radio', ETER_RADIO_DIR . 'languages');
        wp_localize_script('eter-radio-editor', 'eterRadioEditor', [
            'now' => __('Now playing', 'eter-radio'),
            'nowDesc' => __('The track on air, updated live by Éter.', 'eter-radio'),
            'next' => __('Up next', 'eter-radio'),
            'nextDesc' => __('The next tracks in the playlist.', 'eter-radio'),
            'request' => __('Song request', 'eter-radio'),
            'requestDesc' => __('Visitors search the library and request a track, while requests are open.', 'eter-radio'),
            'heading' => __('Heading', 'eter-radio'),
            'showHeading' => __('Show the heading', 'eter-radio'),
            'count' => __('Number of tracks', 'eter-radio'),
            'showTimes' => __('Show start times', 'eter-radio'),
            'showProgress' => __('Show progress bar', 'eter-radio'),
            'top' => __('Most played', 'eter-radio'),
            'topDesc' => __('The most played songs of the last day, week or month.', 'eter-radio'),
            'period' => __('Period', 'eter-radio'),
            'day' => __('Last 24 hours', 'eter-radio'),
            'week' => __('Last 7 days', 'eter-radio'),
            'month' => __('Last 30 days', 'eter-radio'),
            'showPlays' => __('Show the number of plays', 'eter-radio'),
            'streamInfo' => __('Stream info', 'eter-radio'),
            'streamInfoDesc' => __('Live number of listeners of your stream, with statistics and links to open it in a media player.', 'eter-radio'),
            'showBitrate' => __('Show the bitrate', 'eter-radio'),
            'showPeak' => __('Show the peak', 'eter-radio'),
            'showStats' => __('Show the listener statistics', 'eter-radio'),
            'showPlayers' => __('Show the “listen in” links', 'eter-radio'),
            'chat' => __('Chat', 'eter-radio'),
            'chatDesc' => __('A live chat: visitors choose a name and talk, moderators can silence, kick and ban.', 'eter-radio'),
            'height' => __('Height of the messages (pixels, 0 = default)', 'eter-radio'),
            'recent' => __('Recently played', 'eter-radio'),
            'recentDesc' => __('The tracks that were on air just before the current one, newest first.', 'eter-radio'),
            'requested' => __('Most requested', 'eter-radio'),
            'requestedDesc' => __('The most requested songs, with how many times each was requested.', 'eter-radio'),
            'allTime' => __('All time', 'eter-radio'),
            'showCounts' => __('Show how many times it was requested', 'eter-radio'),
        ]);

        $heading = ['heading' => ['type' => 'string', 'default' => ''], 'showHeading' => ['type' => 'boolean', 'default' => true]];
        $common = ['editor_script' => 'eter-radio-editor', 'style' => self::$style];
        register_block_type('eter/now-playing', $common + [
            'attributes' => $heading + ['showProgress' => ['type' => 'boolean', 'default' => true]],
            'render_callback' => [__CLASS__, 'render_now'],
        ]);
        register_block_type('eter/up-next', $common + [
            'attributes' => $heading + [
                'count' => ['type' => 'number', 'default' => 5],
                'showTimes' => ['type' => 'boolean', 'default' => true],
            ],
            'render_callback' => [__CLASS__, 'render_next'],
        ]);
        register_block_type('eter/stream-info', $common + [
            'attributes' => $heading + [
                'showBitrate' => ['type' => 'boolean', 'default' => false],
                'showPeak' => ['type' => 'boolean', 'default' => false],
                'showStats' => ['type' => 'boolean', 'default' => false],
                'showPlayers' => ['type' => 'boolean', 'default' => false],
            ],
            'render_callback' => [__CLASS__, 'render_streaminfo'],
        ]);
        register_block_type('eter/chat', $common + [
            'attributes' => $heading + ['height' => ['type' => 'number', 'default' => 0]],
            'render_callback' => [__CLASS__, 'render_chat'],
        ]);
        register_block_type('eter/recently-played', $common + [
            'attributes' => $heading + [
                'count' => ['type' => 'number', 'default' => 5],
                'showTimes' => ['type' => 'boolean', 'default' => true],
            ],
            'render_callback' => [__CLASS__, 'render_recent'],
        ]);
        register_block_type('eter/most-played', $common + [
            'attributes' => $heading + [
                'period' => ['type' => 'string', 'default' => 'week'],
                'count' => ['type' => 'number', 'default' => 10],
                'showPlays' => ['type' => 'boolean', 'default' => true],
            ],
            'render_callback' => [__CLASS__, 'render_top'],
        ]);
        register_block_type('eter/most-requested', $common + [
            'attributes' => $heading + [
                'period' => ['type' => 'string', 'default' => 'month'],
                'count' => ['type' => 'number', 'default' => 10],
                'showCounts' => ['type' => 'boolean', 'default' => true],
            ],
            'render_callback' => [__CLASS__, 'render_requested'],
        ]);
        register_block_type('eter/request', $common + [
            'attributes' => $heading,
            'render_callback' => [__CLASS__, 'render_request'],
        ]);

        // Shortcodes: header="no" hides the heading; heading="…" sets its text.
        add_shortcode('eter_now_playing', function ($a) {
            $a = shortcode_atts(['heading' => '', 'header' => 'yes', 'progress' => 'yes'], $a);
            return self::render_now(['heading' => $a['heading'], 'showHeading' => $a['header'] !== 'no',
                                     'showProgress' => $a['progress'] !== 'no']);
        });
        add_shortcode('eter_up_next', function ($a) {
            $a = shortcode_atts(['heading' => '', 'header' => 'yes', 'count' => 5, 'times' => 'yes'], $a);
            return self::render_next(['heading' => $a['heading'], 'showHeading' => $a['header'] !== 'no',
                                      'count' => (int) $a['count'], 'showTimes' => $a['times'] !== 'no']);
        });
        add_shortcode('eter_streaminfo', function ($a) {
            $a = shortcode_atts(['heading' => '', 'header' => 'yes', 'bitrate' => 'no', 'peak' => 'no', 'stats' => 'no', 'players' => 'no'], $a);
            return self::render_streaminfo(['heading' => $a['heading'], 'showHeading' => $a['header'] !== 'no', 'showBitrate' => $a['bitrate'] === 'yes',
                                            'showPeak' => $a['peak'] === 'yes', 'showStats' => $a['stats'] === 'yes', 'showPlayers' => $a['players'] === 'yes']);
        });
        add_shortcode('eter_chat', function ($a) {
            $a = shortcode_atts(['heading' => '', 'header' => 'yes', 'height' => 0], $a);
            return self::render_chat(['heading' => $a['heading'], 'showHeading' => $a['header'] !== 'no', 'height' => (int) $a['height']]);
        });
        add_shortcode('eter_recently_played', function ($a) {
            $a = shortcode_atts(['heading' => '', 'header' => 'yes', 'count' => 5, 'times' => 'yes'], $a);
            return self::render_recent(['heading' => $a['heading'], 'showHeading' => $a['header'] !== 'no',
                                        'count' => (int) $a['count'], 'showTimes' => $a['times'] !== 'no']);
        });
        add_shortcode('eter_most_played', function ($a) {
            $a = shortcode_atts(['heading' => '', 'header' => 'yes', 'period' => 'week', 'count' => 10, 'plays' => 'yes'], $a);
            return self::render_top(['heading' => $a['heading'], 'showHeading' => $a['header'] !== 'no',
                                     'period' => $a['period'], 'count' => (int) $a['count'], 'showPlays' => $a['plays'] !== 'no']);
        });
        add_shortcode('eter_most_requested', function ($a) {
            $a = shortcode_atts(['heading' => '', 'header' => 'yes', 'period' => 'month', 'count' => 10, 'counts' => 'yes'], $a);
            return self::render_requested(['heading' => $a['heading'], 'showHeading' => $a['header'] !== 'no',
                                           'period' => $a['period'], 'count' => (int) $a['count'], 'showCounts' => $a['counts'] !== 'no']);
        });
        add_shortcode('eter_request', function ($a) {
            $a = shortcode_atts(['heading' => '', 'header' => 'yes'], $a);
            return self::render_request(['heading' => $a['heading'], 'showHeading' => $a['header'] !== 'no']);
        });
    }

    // Splits "@import …;" statements off the custom CSS. Returns [imports, rest]. The address may contain a ; itself
    // (Google Fonts: wght@400;700), so it is matched as a whole: url(…), "…" or '…'.
    public static function split_imports($css)
    {
        $imports = '';
        if (preg_match_all('/@import\s+(?:url\(\s*[^)]*\)|"[^"]*"|\'[^\']*\')[^;]*;/i', $css, $m)) {
            $imports = implode("\n", $m[0]) . "\n";
            $css = str_replace($m[0], '', $css);
        }
        return [$imports, trim($css)];
    }

    // The front-end script and its texts, once per page.
    private static function enqueue()
    {
        static $done = false;
        wp_enqueue_style(self::$style);
        if ($done) {
            return;
        }
        $done = true;
        wp_enqueue_script('eter-radio');
        wp_localize_script('eter-radio', 'eterRadio', [
            'rest' => esc_url_raw(rest_url('eter/v1/')),
            'refresh' => Settings::all()['refresh'],
            'state' => State::public_state(),
            't' => [
                'offline' => __('The station is offline right now.', 'eter-radio'),
                'nothing' => __('Nothing is playing right now.', 'eter-radio'),
                'empty' => __('No upcoming tracks yet.', 'eter-radio'),
                'request' => __('Request', 'eter-radio'),
                'requested' => __('Request', 'eter-radio') . ' ✓',
                'closed' => __('Requests are closed right now.', 'eter-radio'),
                'search' => __('Search for an artist or title…', 'eter-radio'),
                'noResults' => __('No matching tracks.', 'eter-radio'),
                'sending' => __('Sending…', 'eter-radio'),
                'error' => __('Something went wrong, please try again.', 'eter-radio'),
                'yourRequest' => __('Your request: %s', 'eter-radio'),
                'requestBadge' => __('request', 'eter-radio'),
                'noRecent' => __('Nothing has been played yet.', 'eter-radio'),
                'noTop' => __('No plays in this period yet.', 'eter-radio'),
                'noRequested' => __('No requests in this period yet.', 'eter-radio'),
                /* translators: %d: number of requests */
                'requests' => __('%d requests', 'eter-radio'),
                'request1' => __('1 request', 'eter-radio'),
                'showMore' => __('Show more', 'eter-radio'),
                /* translators: 1: number of tracks shown, 2: number of tracks found */
                'resultsInfo' => __('Showing %1$d of %2$d tracks. Refine your search or show more.', 'eter-radio'),
                /* translators: %d: number of plays */
                'plays' => __('%d plays', 'eter-radio'),
                'play1' => __('1 play', 'eter-radio'),
                'status' => [
                    'new' => __('received, waiting for the studio', 'eter-radio'),
                    'pending' => __('waiting for approval in the studio', 'eter-radio'),
                    'queued' => __('in the playlist, coming up soon', 'eter-radio'),
                    'played' => __('played – thank you!', 'eter-radio'),
                    'rejected' => __('not accepted this time', 'eter-radio'),
                    'invalid' => __('this track is not available now', 'eter-radio'),
                    'removed' => __('could not be played this time', 'eter-radio'),
                ],
            ],
        ]);
    }

    public static function render_now($a)
    {
        self::enqueue();
        return Render::now(self::defaults($a));
    }

    public static function render_next($a)
    {
        self::enqueue();
        return Render::next(self::defaults($a));
    }

    // Public: the widget uses it too.
    public static function render_streaminfo($a)
    {
        wp_enqueue_style(self::$style);
        Stream_Info::enqueue();
        return Render::streaminfo(self::defaults($a));
    }

    // The chat has its own script and texts, loaded only on a page that has the chat.
    public static function render_chat($a)
    {
        wp_enqueue_style(self::$style);
        static $done = false;
        if (!$done) {
            $done = true;
            $admin = is_user_logged_in() && current_user_can(Chat::cap());
            wp_enqueue_script('eter-radio-chat', plugins_url('assets/eter-chat.js', ETER_RADIO_FILE), [], ETER_RADIO_VERSION, true);
            wp_localize_script('eter-radio-chat', 'eterChat', [
                'rest' => esc_url_raw(rest_url('eter/v1/chat/')),
                'interval' => Chat::settings()['poll'],
                'admin' => $admin,
                'nonce' => $admin ? wp_create_nonce('wp_rest') : '',
                't' => [
                    'online' => __('Online (%d)', 'eter-radio'),
                    'adminBadge' => __('admin', 'eter-radio'),
                    'you' => __('(you)', 'eter-radio'),
                    'silence' => __('Silence', 'eter-radio'),
                    'unsilence' => __('Unsilence', 'eter-radio'),
                    'kick' => __('Kick', 'eter-radio'),
                    'ban' => __('Ban', 'eter-radio'),
                    'silenced' => __('silenced', 'eter-radio'),
                    'deleteMessage' => __('Delete this message', 'eter-radio'),
                    'confirmKick' => __('Remove %s from the chat? They can come back after a short wait.', 'eter-radio'),
                    'confirmBan' => __('Ban %s? Their messages are deleted too.', 'eter-radio'),
                    'closeChat' => __('Close the chat', 'eter-radio'),
                    'openChat' => __('Open the chat', 'eter-radio'),
                    'stateOpen' => __('The chat is open.', 'eter-radio'),
                    'stateClosed' => __('The chat is closed for visitors. You can still talk.', 'eter-radio'),
                    'kicked' => __('A moderator removed you from the chat. You can join again in a moment.', 'eter-radio'),
                    'banned' => __('You are banned from the chat.', 'eter-radio'),
                    'bannedUntil' => __('You are banned from the chat until %s.', 'eter-radio'),
                    'silencedFor' => __('A moderator silenced you. You can write again in %d min.', 'eter-radio'),
                    'silencedNow' => __('A moderator silenced you.', 'eter-radio'),
                    'error' => __('Something went wrong, please try again.', 'eter-radio'),
                    'offline' => __('No connection. Trying again…', 'eter-radio'),
                ],
            ]);
        }
        return Render::chat(self::defaults($a));
    }

    public static function render_recent($a)
    {
        self::enqueue();
        return Render::recent(self::defaults($a));
    }

    public static function render_top($a)
    {
        self::enqueue();
        return Render::top(self::defaults($a));
    }

    public static function render_requested($a)
    {
        self::enqueue();
        return Render::requested(self::defaults($a));
    }

    public static function render_request($a)
    {
        self::enqueue();
        return Render::request(self::defaults($a));
    }

    // A block saved before the heading switch existed has no showHeading: it shows its heading.
    private static function defaults($a)
    {
        $a = is_array($a) ? $a : [];
        if (!array_key_exists('showHeading', $a)) {
            $a['showHeading'] = true;
        }
        return $a;
    }
}
