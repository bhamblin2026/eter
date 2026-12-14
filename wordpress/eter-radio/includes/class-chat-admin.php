<?php
// Settings → Éter Chat: on / off / scheduled, opening hours, the bad-word list, limits, what the moderation buttons do,
// and the list of bans. The moderation itself (silence, kick, ban) is done in the chat block by a logged-in administrator.

namespace Eter\Radio;

if (!defined('ABSPATH')) {
    exit;
}

class Chat_Admin
{
    const SLUG = 'eter-radio-chat';

    public static function init()
    {
        add_action('admin_menu', function () {
            add_options_page(__('Éter Chat', 'eter-radio'), __('Éter Chat', 'eter-radio'), Chat::cap(), self::SLUG, [__CLASS__, 'page']);
        });
        add_action('admin_post_eter_chat_save', [__CLASS__, 'save']);
        add_action('admin_post_eter_chat_unban', [__CLASS__, 'unban']);
        add_action('admin_post_eter_chat_clear', [__CLASS__, 'clear']);
    }

    public static function url($msg = '')
    {
        return admin_url('options-general.php?page=' . self::SLUG . ($msg !== '' ? '&eter_msg=' . $msg : ''));
    }

    private static function check($nonce)
    {
        if (!current_user_can(Chat::cap())) {
            wp_die(esc_html__('You are not allowed to do this.', 'eter-radio'));
        }
        check_admin_referer($nonce);
    }

    // The settings form: checkboxes that are not ticked are not sent, so every switch is named here.
    public static function save()
    {
        self::check('eter_chat_save');
        $p = wp_unslash($_POST);
        $in = [];
        foreach (['mode', 'closed_message', 'ip_source', 'badwords'] as $k) {
            $in[$k] = isset($p[$k]) ? $p[$k] : '';
        }
        foreach (['max_length', 'min_interval', 'poll', 'retention_days', 'silence_minutes', 'ban_hours', 'kick_seconds'] as $k) {
            $in[$k] = isset($p[$k]) ? (int) $p[$k] : 0;
        }
        foreach (['show_online', 'block_links', 'ban_by_ip', 'badwords_inside'] as $k) {
            $in[$k] = empty($p[$k]) ? 0 : 1;
        }
        $in['schedule'] = [];
        for ($d = 1; $d <= 7; $d++) {
            $row = isset($p['schedule'][$d]) && is_array($p['schedule'][$d]) ? $p['schedule'][$d] : [];
            $in['schedule'][$d] = ['on' => empty($row['on']) ? 0 : 1, 'from' => isset($row['from']) ? $row['from'] : '', 'to' => isset($row['to']) ? $row['to'] : ''];
        }
        Chat::save_settings($in);
        wp_safe_redirect(self::url('saved'));
        exit;
    }

    public static function unban()
    {
        self::check('eter_chat_unban');
        Chat::unban(isset($_POST['ban']) ? (int) $_POST['ban'] : 0);
        wp_safe_redirect(self::url('unbanned'));
        exit;
    }

    public static function clear()
    {
        self::check('eter_chat_clear');
        Chat::clear_messages();
        wp_safe_redirect(self::url('cleared'));
        exit;
    }

    private static function form($action, $nonce = null)
    {
        echo '<form method="post" action="' . esc_url(admin_url('admin-post.php')) . '">';
        wp_nonce_field($nonce ? $nonce : $action);
        echo '<input type="hidden" name="action" value="' . esc_attr($action) . '">';
    }

    private static function number($name, $label, $value, $min, $max, $suffix, $help = '')
    {
        echo '<tr><th scope="row"><label for="eter-chat-' . esc_attr($name) . '">' . esc_html($label) . '</label></th><td>';
        echo '<input type="number" class="small-text" id="eter-chat-' . esc_attr($name) . '" name="' . esc_attr($name) . '" min="' . (int) $min
            . '" max="' . (int) $max . '" value="' . (int) $value . '"> ' . esc_html($suffix);
        if ($help !== '') {
            echo '<p class="description">' . esc_html($help) . '</p>';
        }
        echo '</td></tr>';
    }

    private static function check_row($name, $label, $checked, $help = '')
    {
        echo '<tr><th scope="row">' . esc_html($label) . '</th><td><label><input type="checkbox" name="' . esc_attr($name) . '" value="1"' . checked($checked, 1, false) . '> '
            . esc_html__('Yes', 'eter-radio') . '</label>';
        if ($help !== '') {
            echo '<p class="description">' . esc_html($help) . '</p>';
        }
        echo '</td></tr>';
    }

    public static function page()
    {
        if (!current_user_can(Chat::cap())) {
            return;
        }
        global $wp_locale;
        $s = Chat::settings();
        $msg = isset($_GET['eter_msg']) ? sanitize_key($_GET['eter_msg']) : '';
        $notices = [
            'saved' => __('Settings saved.', 'eter-radio'),
            'unbanned' => __('The ban was lifted.', 'eter-radio'),
            'cleared' => __('All chat messages were deleted.', 'eter-radio'),
        ];
        $ip = Chat::client_ip();
        ?>
        <div class="wrap">
            <h1><?php esc_html_e('Éter Chat', 'eter-radio'); ?></h1>
            <?php if (isset($notices[$msg])) : ?>
                <div class="notice notice-success"><p><?php echo esc_html($notices[$msg]); ?></p></div>
            <?php endif; ?>
            <p><?php esc_html_e('Visitors choose a name and talk; every visitor gets a colour of their own. An administrator who is logged in joins automatically (no name needed), sees who is online and gets buttons to silence, kick or ban a visitor, and a ✕ to delete a message. Add the chat with the Chat block or the shortcode [eter_chat].', 'eter-radio'); ?></p>
            <p><strong><?php echo Chat::is_open() ? esc_html__('The chat is open for visitors right now.', 'eter-radio') : esc_html__('The chat is closed for visitors right now.', 'eter-radio'); ?></strong></p>

            <?php self::form('eter_chat_save'); ?>
            <h2><?php esc_html_e('Open or closed', 'eter-radio'); ?></h2>
            <table class="form-table" role="presentation">
                <tr>
                    <th scope="row"><?php esc_html_e('Chat', 'eter-radio'); ?></th>
                    <td>
                        <?php
                        $modes = ['on' => __('On: always open', 'eter-radio'), 'off' => __('Off: closed', 'eter-radio'), 'schedule' => __('Scheduled: open at the times below', 'eter-radio')];
                        foreach ($modes as $k => $label) {
                            echo '<label style="display:block;margin-bottom:4px"><input type="radio" name="mode" value="' . esc_attr($k) . '"' . checked($s['mode'], $k, false) . '> ' . esc_html($label) . '</label>';
                        }
                        ?>
                        <p class="description"><?php esc_html_e('Administrators can always read and write. In the chat block they also have a button to open or close it quickly (that switches this to On or Off).', 'eter-radio'); ?></p>
                    </td>
                </tr>
                <tr>
                    <th scope="row"><label for="eter-chat-closed"><?php esc_html_e('Message when closed', 'eter-radio'); ?></label></th>
                    <td><input type="text" class="large-text" id="eter-chat-closed" name="closed_message" maxlength="300" value="<?php echo esc_attr($s['closed_message']); ?>"></td>
                </tr>
            </table>

            <h2><?php esc_html_e('Opening hours', 'eter-radio'); ?></h2>
            <p class="description"><?php
                /* translators: %s: time zone */
                printf(esc_html__('Used when the chat is Scheduled. Times are in the time zone of this site (%s). If the closing time is earlier than the opening time, the chat stays open past midnight; if both are the same it is open all day.', 'eter-radio'), esc_html(wp_timezone_string()));
            ?></p>
            <table class="widefat striped" style="max-width:520px">
                <thead><tr><th><?php esc_html_e('Day', 'eter-radio'); ?></th><th><?php esc_html_e('Open', 'eter-radio'); ?></th><th><?php esc_html_e('From', 'eter-radio'); ?></th><th><?php esc_html_e('Until', 'eter-radio'); ?></th></tr></thead>
                <tbody>
                <?php for ($d = 1; $d <= 7; $d++) : $row = $s['schedule'][$d]; ?>
                    <tr>
                        <td><?php echo esc_html($wp_locale->get_weekday($d % 7)); ?></td>
                        <td><input type="checkbox" name="schedule[<?php echo (int) $d; ?>][on]" value="1"<?php checked($row['on'], 1); ?>></td>
                        <td><input type="time" name="schedule[<?php echo (int) $d; ?>][from]" value="<?php echo esc_attr($row['from']); ?>"></td>
                        <td><input type="time" name="schedule[<?php echo (int) $d; ?>][to]" value="<?php echo esc_attr($row['to']); ?>"></td>
                    </tr>
                <?php endfor; ?>
                </tbody>
            </table>

            <h2><?php esc_html_e('Messages', 'eter-radio'); ?></h2>
            <table class="form-table" role="presentation">
                <?php
                self::number('max_length', __('Longest message', 'eter-radio'), $s['max_length'], 20, 500, __('characters', 'eter-radio'));
                self::number('min_interval', __('Time between two messages of one person', 'eter-radio'), $s['min_interval'], 1, 30, __('seconds', 'eter-radio'), __('Also at most 5 messages in 15 seconds, and the same message twice in a row is refused.', 'eter-radio'));
                self::number('poll', __('Refresh the chat every', 'eter-radio'), $s['poll'], 2, 30, __('seconds', 'eter-radio'), __('Every person in the chat asks the site this often. A busy chat on a small hosting plan is gentler with a higher number (the chat slows down to 15 seconds in a background tab).', 'eter-radio'));
                self::number('retention_days', __('Keep messages for', 'eter-radio'), $s['retention_days'], 1, 365, __('days', 'eter-radio'), __('Older messages are deleted automatically.', 'eter-radio'));
                self::check_row('show_online', __('Show who is online to visitors', 'eter-radio'), $s['show_online'], __('An administrator always sees the list.', 'eter-radio'));
                self::check_row('block_links', __('Do not allow links', 'eter-radio'), $s['block_links'], __('A message with a web address is refused. Administrators may post links.', 'eter-radio'));
                ?>
            </table>

            <h2><?php esc_html_e('Bad words', 'eter-radio'); ?></h2>
            <table class="form-table" role="presentation">
                <tr>
                    <th scope="row"><label for="eter-chat-badwords"><?php esc_html_e('Words that cannot be said', 'eter-radio'); ?></label></th>
                    <td>
                        <textarea id="eter-chat-badwords" name="badwords" rows="8" class="large-text code"><?php echo esc_textarea($s['badwords']); ?></textarea>
                        <p class="description"><?php esc_html_e('One word per line. These words are replaced by stars in a message (*****). Capitals and accents are ignored. A name that contains one of them is refused. Administrators are not filtered. The list is a starter: add and remove words as you like. No filter catches every way of writing a word.', 'eter-radio'); ?></p>
                    </td>
                </tr>
                <?php self::check_row('badwords_inside', __('Also inside other words', 'eter-radio'), $s['badwords_inside'], __('Off (recommended): only whole words are starred. On: “class” would also be starred if “ass” is in the list.', 'eter-radio')); ?>
            </table>

            <h2><?php esc_html_e('Moderation', 'eter-radio'); ?></h2>
            <table class="form-table" role="presentation">
                <?php
                self::number('silence_minutes', __('Silence lasts', 'eter-radio'), $s['silence_minutes'], 0, 10080, __('minutes', 'eter-radio'), __('A silenced visitor stays in the chat but cannot write. 0 = until you lift it.', 'eter-radio'));
                self::number('kick_seconds', __('A kicked visitor can come back after', 'eter-radio'), $s['kick_seconds'], 0, 3600, __('seconds', 'eter-radio'), __('Kick removes someone from the chat right away.', 'eter-radio'));
                self::number('ban_hours', __('A ban lasts', 'eter-radio'), $s['ban_hours'], 0, 87600, __('hours', 'eter-radio'), __('0 = until you lift it. A ban also deletes the messages of that person.', 'eter-radio'));
                self::check_row('ban_by_ip', __('Also ban by internet address', 'eter-radio'), $s['ban_by_ip'], __('Without this a banned person only has to clear their browser data. The plugin stores a scrambled (hashed) form of the address, never the address itself, and ignores private addresses.', 'eter-radio'));
                ?>
                <tr>
                    <th scope="row"><label for="eter-chat-ip"><?php esc_html_e('Where to read the address', 'eter-radio'); ?></label></th>
                    <td>
                        <select id="eter-chat-ip" name="ip_source">
                            <?php
                            $sources = ['remote_addr' => __('Directly from the connection (default)', 'eter-radio'), 'cloudflare' => __('Cloudflare header', 'eter-radio'), 'forwarded' => __('X-Forwarded-For header (reverse proxy)', 'eter-radio')];
                            foreach ($sources as $k => $label) {
                                printf('<option value="%s"%s>%s</option>', esc_attr($k), selected($s['ip_source'], $k, false), esc_html($label));
                            }
                            ?>
                        </select>
                        <p class="description"><?php
                            if ($ip === '') {
                                esc_html_e('The plugin cannot read your address right now.', 'eter-radio');
                            } elseif (filter_var($ip, FILTER_VALIDATE_IP, FILTER_FLAG_NO_PRIV_RANGE | FILTER_FLAG_NO_RES_RANGE) === false) {
                                /* translators: %s: IP address */
                                printf(esc_html__('Your address as the plugin sees it: %s. That is a private address, so this site is probably behind a proxy: bans by address are switched off until you choose the right header here.', 'eter-radio'), '<code>' . esc_html($ip) . '</code>');
                            } else {
                                /* translators: %s: IP address */
                                printf(esc_html__('Your address as the plugin sees it: %s. If that is not your address, choose another source.', 'eter-radio'), '<code>' . esc_html($ip) . '</code>');
                            }
                        ?></p>
                    </td>
                </tr>
            </table>
            <?php submit_button(); ?>
            </form>

            <h2><?php esc_html_e('Bans', 'eter-radio'); ?></h2>
            <?php $bans = Chat::bans(); ?>
            <?php if (!$bans) : ?>
                <p><?php esc_html_e('Nobody is banned.', 'eter-radio'); ?></p>
            <?php else : ?>
                <table class="widefat striped" style="max-width:700px">
                    <thead><tr><th><?php esc_html_e('Name', 'eter-radio'); ?></th><th><?php esc_html_e('Banned on', 'eter-radio'); ?></th><th><?php esc_html_e('Until', 'eter-radio'); ?></th><th></th></tr></thead>
                    <tbody>
                    <?php foreach ($bans as $b) : ?>
                        <tr>
                            <td><?php echo esc_html($b['name']); ?></td>
                            <td><?php echo esc_html(get_date_from_gmt($b['created_at'], get_option('date_format') . ' H:i')); ?></td>
                            <td><?php echo $b['until'] === null ? esc_html__('until lifted', 'eter-radio') : esc_html(get_date_from_gmt($b['until'], get_option('date_format') . ' H:i')); ?></td>
                            <td>
                                <?php self::form('eter_chat_unban'); ?>
                                    <input type="hidden" name="ban" value="<?php echo (int) $b['id']; ?>">
                                    <?php submit_button(__('Lift the ban', 'eter-radio'), 'secondary small', 'submit', false); ?>
                                </form>
                            </td>
                        </tr>
                    <?php endforeach; ?>
                    </tbody>
                </table>
            <?php endif; ?>

            <h2><?php esc_html_e('Messages', 'eter-radio'); ?></h2>
            <?php self::form('eter_chat_clear'); ?>
                <?php submit_button(__('Delete all chat messages', 'eter-radio'), 'secondary', 'submit', false,
                    ['onclick' => "return confirm('" . esc_js(__('Delete all chat messages?', 'eter-radio')) . "');"]); ?>
            </form>
            <p class="description"><?php esc_html_e('Privacy: the chat stores names, messages, a hashed token and (optionally) a hashed internet address of visitors, and keeps a token in the visitor’s browser so they stay in the chat. Mention this in your privacy statement.', 'eter-radio'); ?></p>
        </div>
        <?php
    }
}
