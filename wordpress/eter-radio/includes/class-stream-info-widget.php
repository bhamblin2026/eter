<?php
// The Stream info as a classic widget (for sidebars). The server and the texts are set once in Settings → Éter Stream
// Player; the widget only has a title and what to show.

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
        $title = isset($instance['title']) ? apply_filters('widget_title', $instance['title'], $instance, $this->id_base) : '';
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
        $title = isset($instance['title']) ? $instance['title'] : __('Listeners', 'eter-radio');
        $labels = [
            'show_bitrate' => __('Show the bitrate', 'eter-radio'), 'show_peak' => __('Show the peak', 'eter-radio'),
            'show_stats' => __('Show the listener statistics', 'eter-radio'), 'show_players' => __('Show the “listen in” links', 'eter-radio'),
        ];
        ?>
        <p>
            <label for="<?php echo esc_attr($this->get_field_id('title')); ?>"><?php esc_html_e('Title:', 'eter-radio'); ?></label>
            <input class="widefat" id="<?php echo esc_attr($this->get_field_id('title')); ?>" name="<?php echo esc_attr($this->get_field_name('title')); ?>" type="text" value="<?php echo esc_attr($title); ?>">
        </p>
        <?php foreach ($labels as $key => $label) : ?>
            <p>
                <input type="checkbox" id="<?php echo esc_attr($this->get_field_id($key)); ?>" name="<?php echo esc_attr($this->get_field_name($key)); ?>" value="1"<?php checked(!empty($instance[$key])); ?>>
                <label for="<?php echo esc_attr($this->get_field_id($key)); ?>"><?php echo esc_html($label); ?></label>
            </p>
        <?php endforeach; ?>
        <p class="description"><?php esc_html_e('The server and the texts are set in Settings → Éter Stream Player.', 'eter-radio'); ?></p>
        <?php
    }

    public function update($new, $old)
    {
        $out = ['title' => sanitize_text_field(isset($new['title']) ? $new['title'] : '')];
        foreach (['show_bitrate', 'show_peak', 'show_stats', 'show_players'] as $k) {
            $out[$k] = empty($new[$k]) ? 0 : 1;
        }
        return $out;
    }
}
