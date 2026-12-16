<?php
// The Stream info as a classic widget (for sidebars). The server is set once in Settings → Éter Stream Player and
// the texts (also the title) follow the language chosen in Settings → Éter Radio; the widget only has what to show.

namespace Eter\Radio;

if (!defined('ABSPATH')) {
    exit;
}

class Stream_Info_Widget extends \WP_Widget
{
    public function __construct()
    {
        parent::__construct('eter_streaminfo', __('Éter: Stream info', 'eter-radio'), [
            'description' => __('Number of listeners of your stream, with statistics and links to open it in a media player.', 'eter-radio'),
        ]);
    }

    public function widget($args, $instance)
    {
        $title = apply_filters('widget_title', __('Listeners', 'eter-radio'), $instance, $this->id_base);
        echo $args['before_widget'];
        if ($title !== '') {
            echo $args['before_title'] . esc_html($title) . $args['after_title'];
        }
        echo Blocks::render_streaminfo([
            'showHeading' => false,
            'showBitrate' => !empty($instance['show_bitrate']), 'showPeak' => !empty($instance['show_peak']),
            'showStats' => !empty($instance['show_stats']), 'showPlayers' => !empty($instance['show_players']),
        ]);
        echo $args['after_widget'];
    }

    public function form($instance)
    {
        $labels = [
            'show_bitrate' => __('Show the bitrate', 'eter-radio'), 'show_peak' => __('Show the peak', 'eter-radio'),
            'show_stats' => __('Show the listener statistics', 'eter-radio'), 'show_players' => __('Show the “listen in” links', 'eter-radio'),
        ];
        ?>
        <?php foreach ($labels as $key => $label) : ?>
            <p>
                <input type="checkbox" id="<?php echo esc_attr($this->get_field_id($key)); ?>" name="<?php echo esc_attr($this->get_field_name($key)); ?>" value="1"<?php checked(!empty($instance[$key])); ?>>
                <label for="<?php echo esc_attr($this->get_field_id($key)); ?>"><?php echo esc_html($label); ?></label>
            </p>
        <?php endforeach; ?>
        <p class="description"><?php esc_html_e('The server is set in Settings → Éter Stream Player.', 'eter-radio'); ?> <?php esc_html_e('All texts follow the language chosen in Settings → Éter Radio.', 'eter-radio'); ?></p>
        <?php
    }

    public function update($new, $old)
    {
        $out = [];
        foreach (['show_bitrate', 'show_peak', 'show_stats', 'show_players'] as $k) {
            $out[$k] = empty($new[$k]) ? 0 : 1;
        }
        return $out;
    }
}
