<?php
// Settings → Éter Stream Player: where the stream is, where the artist and title come from, texts and colours.

namespace Eter\Radio;

if (!defined('ABSPATH')) {
    exit;
}

class Stream_Admin
{
    const SLUG = 'eter-radio-stream';

    public static function init()
    {
        add_action('admin_menu', function () {
            $hook = add_options_page(__('Éter Stream Player', 'eter-radio'), __('Éter Stream Player', 'eter-radio'), Chat::cap(), self::SLUG, [__CLASS__, 'page']);
            add_action('load-' . $hook, function () {
                add_action('admin_enqueue_scripts', [__CLASS__, 'assets']);
            });
        });
        add_action('admin_post_eter_stream_save', [__CLASS__, 'save']);
    }

    public static function url()
    {
        return admin_url('options-general.php?page=' . self::SLUG);
    }

    // The colour pickers, and the player itself for the preview at the top of the page.
    public static function assets()
    {
        wp_enqueue_style('wp-color-picker');
        wp_enqueue_script('wp-color-picker');
        wp_add_inline_script('wp-color-picker', 'jQuery(function($){$(".eter-color-field").wpColorPicker();});');
        if (Stream::settings()['stream_url'] !== '') {
            Stream::enqueue();
        }
    }

    public static function save()
    {
        if (!current_user_can(Chat::cap())) {
            wp_die(esc_html__('You are not allowed to do this.', 'eter-radio'));
        }
        check_admin_referer('eter_stream_save');
        $post = wp_unslash($_POST);
        Stream::save_settings($post);
        Stream_Info::save_settings($post);
        wp_safe_redirect(self::url() . '&eter_msg=saved');
        exit;
    }

    private static function text_row($name, $label, $value, $placeholder = '', $descriptions = [], $type = 'text', $class = 'regular-text')
    {
        echo '<tr><th scope="row"><label for="eter_stream_' . esc_attr($name) . '">' . esc_html($label) . '</label></th><td>';
        echo '<input type="' . esc_attr($type) . '" class="' . esc_attr($class) . '" id="eter_stream_' . esc_attr($name) . '" name="' . esc_attr($name)
            . '" value="' . esc_attr($value) . '" placeholder="' . esc_attr($placeholder) . '">';
        foreach ($descriptions as $d) {
            echo '<p class="description">' . esc_html($d) . '</p>';
        }
        echo '</td></tr>';
    }

    private static function select_row($name, $label, $value, array $options, $description)
    {
        echo '<tr><th scope="row"><label for="eter_stream_' . esc_attr($name) . '">' . esc_html($label) . '</label></th><td>';
        echo '<select id="eter_stream_' . esc_attr($name) . '" name="' . esc_attr($name) . '">';
        foreach ($options as $k => $text) {
            echo '<option value="' . esc_attr($k) . '"' . selected($value, $k, false) . '>' . esc_html($text) . '</option>';
        }
        echo '</select><p class="description">' . esc_html($description) . '</p></td></tr>';
    }

    public static function page()
    {
        if (!current_user_can(Chat::cap())) {
            return;
        }
        $s = Stream::settings();
        $saved = isset($_GET['eter_msg']) && sanitize_key($_GET['eter_msg']) === 'saved';
        ?>
        <div class="wrap">
            <h1><?php esc_html_e('Éter Stream Player', 'eter-radio'); ?></h1>
            <?php if ($saved) : ?>
                <div class="notice notice-success"><p><?php esc_html_e('Settings saved.', 'eter-radio'); ?></p></div>
            <?php endif; ?>
            <p><?php esc_html_e('A radio player with a play button, volume, the artist and title that are on air, and a live audio spectrum between two speakers. Put it in a page with the shortcode below.', 'eter-radio'); ?></p>
            <p><code>[eter_streamplayer]</code></p>
            <table class="widefat striped" style="max-width:760px">
                <tbody>
                    <tr><td><code>speakers</code></td><td><?php esc_html_e('yes (default) or no: the two speaker cabinets.', 'eter-radio'); ?></td></tr>
                    <tr><td><code>visualizer</code></td><td><?php esc_html_e('yes (default) or no: the moving spectrum behind the player.', 'eter-radio'); ?></td></tr>
                    <tr><td><code>popout</code></td><td><?php esc_html_e('yes (default) or no: the button that opens the player in a small window.', 'eter-radio'); ?></td></tr>
                </tbody>
            </table>
            <p class="description"><?php esc_html_e('All parts of the player can be restyled with CSS (see Settings → Éter Radio → Your CSS: the classes start with eter-sp-).', 'eter-radio'); ?></p>

            <?php if ($s['stream_url'] !== '') : ?>
                <h2><?php esc_html_e('Preview', 'eter-radio'); ?></h2>
                <div style="max-width:900px"><?php echo Stream::shortcode(['popout' => 'no']); ?></div>
            <?php endif; ?>

            <form method="post" action="<?php echo esc_url(admin_url('admin-post.php')); ?>">
                <?php wp_nonce_field('eter_stream_save'); ?>
                <input type="hidden" name="action" value="eter_stream_save">
                <h2><?php esc_html_e('Stream', 'eter-radio'); ?></h2>
                <table class="form-table" role="presentation">
                    <?php
                    self::text_row('stream_url', __('Stream URL', 'eter-radio'), $s['stream_url'], 'https://your-site.com/radioplayer', [
                        __('The direct audio stream URL (the same one you would put in a media player).', 'eter-radio'),
                        __('Tip: if your streaming server only serves plain HTTP on a separate port (e.g. host:8000/mount), set up an SSL reverse proxy in Apache/Nginx to the same domain as this site rather than using the raw port. This avoids mixed-content warnings on an HTTPS site, and since the stream is then served from the same origin as your site, the spectrum visualizer can analyze the real audio without needing any CORS configuration on the streaming server.', 'eter-radio'),
                    ], 'url', 'regular-text ltr');
                    self::select_row('metadata_type', __('Metadata Source', 'eter-radio'), $s['metadata_type'], [
                        'eter' => __('Éter (what the playout says is on air)', 'eter-radio'),
                        'icecast' => __('Icecast (status-json.xsl)', 'eter-radio'),
                        'shoutcast2' => __('Shoutcast v2 (stats?json=1)', 'eter-radio'),
                        'shoutcast1' => __('Shoutcast v1 (7.html)', 'eter-radio'),
                        'none' => __('None (show station name only)', 'eter-radio'),
                    ], __('Where the artist and title come from. With Éter the site already knows them (no request to the stream server); the other sources read the status page of your streaming server.', 'eter-radio'));
                    self::text_row('metadata_url', __('Metadata URL', 'eter-radio'), $s['metadata_url'], 'http://your-site.com:8000/status-json.xsl', [
                        __('Full URL to the metadata endpoint. Not needed when the source is Éter or None.', 'eter-radio'),
                        __("This request is made from your WordPress server, not the visitor's browser, so it's fine to point this at the streaming server's direct host:port address even if the Stream URL above goes through an SSL proxy.", 'eter-radio'),
                    ], 'url', 'regular-text ltr');
                    self::text_row('mount_point', __('Mount Point', 'eter-radio'), $s['mount_point'], '/mount', [
                        __('Only needed for Icecast servers with more than one mount point, to pick out the right one (e.g. "/mount"). Leave empty if your server only has one.', 'eter-radio'),
                    ], 'text', 'regular-text ltr');
                    self::select_row('charset_fix', __('Fix Garbled Characters', 'eter-radio'), $s['charset_fix'], [
                        'double-utf8' => __('Fix double UTF-8 encoding (accented letters show as extra symbols, e.g. "Â»")', 'eter-radio'),
                        'windows-1252' => __('Convert from Windows-1252 (older broadcasting software)', 'eter-radio'),
                        'none' => __('No fix needed (already correct)', 'eter-radio'),
                    ], __('If artist/title with accented letters look garbled here but display correctly elsewhere on your site, your streaming server is very likely sending metadata in a different character encoding than your site. Try the options above and see which one fixes it.', 'eter-radio'));
                    self::text_row('poll_interval', __('Update Interval (seconds)', 'eter-radio'), $s['poll_interval'], '', [
                        __('How often the player checks for a new artist/title and live status.', 'eter-radio'),
                    ], 'number', 'small-text');
                    ?>
                </table>
                <h2><?php esc_html_e('Texts', 'eter-radio'); ?></h2>
                <table class="form-table" role="presentation">
                    <?php
                    self::text_row('station_name', __('Station Name', 'eter-radio'), $s['station_name'], __('Live Radio', 'eter-radio'), [
                        __('Shown above the artist/title, and used on its own when no track is available.', 'eter-radio'),
                    ]);
                    self::text_row('offline_text', __('Offline Message', 'eter-radio'), $s['offline_text'], __('Stream is currently offline', 'eter-radio'));
                    ?>
                </table>
                <h2><?php esc_html_e('Colors', 'eter-radio'); ?></h2>
                <p class="description"><?php esc_html_e("Set these to match your site's style. They control the player background, the play button and spectrum visualizer colors, and the text color.", 'eter-radio'); ?></p>
                <table class="form-table" role="presentation">
                    <?php
                    $colors = [
                        'color_bg' => __('Background', 'eter-radio'),
                        'color_primary' => __('Primary (play button, spectrum)', 'eter-radio'),
                        'color_accent' => __('Accent (spectrum gradient, live dot)', 'eter-radio'),
                        'color_text' => __('Text', 'eter-radio'),
                    ];
                    foreach ($colors as $k => $label) {
                        echo '<tr><th scope="row"><label for="eter_stream_' . esc_attr($k) . '">' . esc_html($label) . '</label></th><td>'
                            . '<input type="text" class="eter-color-field" id="eter_stream_' . esc_attr($k) . '" name="' . esc_attr($k) . '" value="' . esc_attr($s[$k]) . '"></td></tr>';
                    }
                    ?>
                </table>
                <h2><?php esc_html_e('Stream info', 'eter-radio'); ?></h2>
                <p><?php esc_html_e('The number of listeners of your stream, with statistics and links to open it in a media player. Add it with the Stream info block, the shortcode below or the widget “Éter: Stream info”.', 'eter-radio'); ?></p>
                <p><code>[eter_streaminfo]</code></p>
                <table class="widefat striped" style="max-width:760px">
                    <tbody>
                        <tr><td><code>bitrate</code></td><td><?php esc_html_e('yes or no (default no): the bitrate of the stream.', 'eter-radio'); ?></td></tr>
                        <tr><td><code>peak</code></td><td><?php esc_html_e('yes or no (default no): the highest number of listeners since the stream started.', 'eter-radio'); ?></td></tr>
                        <tr><td><code>stats</code></td><td><?php esc_html_e('yes or no (default no): the highest number of listeners today, last week, month and year.', 'eter-radio'); ?></td></tr>
                        <tr><td><code>players</code></td><td><?php esc_html_e('yes or no (default no): links that open the stream in Winamp, VLC or Windows Media Player.', 'eter-radio'); ?></td></tr>
                    </tbody>
                </table>
                <?php $si = Stream_Info::settings(); ?>
                <table class="form-table" role="presentation">
                    <?php
                    self::text_row('server_url', __('Icecast server URL', 'eter-radio'), $si['server_url'], 'http://your-site.com:8000', [
                        __('The address of your Icecast server including the port. The site reads the status from status-json.xsl on that server (your WordPress server asks, not the visitor’s browser). Leave empty to switch Stream info off.', 'eter-radio'),
                    ], 'url', 'regular-text ltr');
                    self::text_row('mount', __('Mount point (optional)', 'eter-radio'), $si['mount'], '/mount', [
                        __('Only count this mount point. Leave empty to add up all mount points of the server.', 'eter-radio'),
                    ], 'text', 'regular-text ltr');
                    self::text_row('cache_secs', __('Cache time (seconds)', 'eter-radio'), $si['cache_secs'], '', [
                        __('How long the numbers are kept before the Icecast server is asked again, so many visitors do not all ask it.', 'eter-radio'),
                    ], 'number', 'small-text');
                    self::text_row('refresh_secs', __('Refresh in the browser every (seconds)', 'eter-radio'), $si['refresh_secs'], '', [
                        __('How often the number on the page is updated. The “listen in” links use the stream URL of the player above.', 'eter-radio'),
                    ], 'number', 'small-text');
                    ?>
                </table>
                <h3><?php esc_html_e('Texts for Stream info', 'eter-radio'); ?></h3>
                <p class="description"><?php esc_html_e('Leave a text empty to use the default (in the language of the site).', 'eter-radio'); ?></p>
                <table class="form-table" role="presentation">
                    <?php
                    $texts = [
                        'label_now' => __('Before the number', 'eter-radio'), 'label_single' => __('One listener', 'eter-radio'), 'label_plural' => __('More listeners', 'eter-radio'),
                        'label_peak' => __('Peak', 'eter-radio'), 'label_since' => __('Since', 'eter-radio'), 'label_today' => __('Today', 'eter-radio'),
                        'label_week' => __('Last week', 'eter-radio'), 'label_month' => __('Last month', 'eter-radio'), 'label_year' => __('Last year', 'eter-radio'),
                        'label_other' => __('Other player', 'eter-radio'),
                    ];
                    foreach ($texts as $k => $label) {
                        self::text_row($k, $label, $si[$k], Stream_Info::default_label($k), [], 'text', 'regular-text');
                    }
                    ?>
                </table>
                <?php submit_button(); ?>
            </form>
        </div>
        <?php
    }
}
