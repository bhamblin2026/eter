<?php
// The plugin's settings and the shared key.

namespace Eter\Radio;

if (!defined('ABSPATH')) {
    exit;
}

class Settings
{
    const OPTION = 'eter_radio_settings';
    const KEY_OPTION = 'eter_radio_key';
    const LANGUAGES = ['en_US', 'nl_NL', 'hu_HU', 'auto'];

    public static function all()
    {
        $s = get_option(self::OPTION, []);
        if (!is_array($s)) {
            $s = [];
        }
        $lang = isset($s['language']) ? (string) $s['language'] : 'en_US';
        if (isset($s['preset'])) {
            $preset = (string) $s['preset'];
        } elseif (isset($s['style'])) {
            // Saved by 2.0 / 2.1, where "default" was the dark radio look: keep that look (now called Editor's Pick).
            $preset = $s['style'] === 'none' ? Presets::NONE : 'editors-pick';
        } else {
            $preset = Presets::DEFAULT_PRESET;
        }
        return [
            'language' => in_array($lang, self::LANGUAGES, true) ? $lang : 'en_US',
            'refresh' => max(5, min(120, (int) (isset($s['refresh']) ? $s['refresh'] : 10))),
            'offline_after' => max(30, min(3600, (int) (isset($s['offline_after']) ? $s['offline_after'] : 90))),
            'request_wait' => max(0, min(3600, (int) (isset($s['request_wait']) ? $s['request_wait'] : 60))),
            'behind_proxy' => !empty($s['behind_proxy']),
            'preset' => Presets::is_valid($preset) ? $preset : Presets::DEFAULT_PRESET,
            'custom_css' => isset($s['custom_css']) ? (string) $s['custom_css'] : '',
        ];
    }

    // Cleans what the settings form sends.
    public static function sanitize(array $in)
    {
        $lang = isset($in['language']) ? (string) $in['language'] : 'en_US';
        $preset = isset($in['preset']) ? (string) $in['preset'] : Presets::DEFAULT_PRESET;
        return [
            'refresh' => max(5, min(120, (int) (isset($in['refresh']) ? $in['refresh'] : 10))),
            'offline_after' => max(30, min(3600, (int) (isset($in['offline_after']) ? $in['offline_after'] : 90))),
            'request_wait' => max(0, min(3600, (int) (isset($in['request_wait']) ? $in['request_wait'] : 60))),
            'behind_proxy' => !empty($in['behind_proxy']),
            'language' => in_array($lang, self::LANGUAGES, true) ? $lang : 'en_US',
            'preset' => Presets::is_valid($preset) ? $preset : Presets::DEFAULT_PRESET,
            'custom_css' => self::clean_css(isset($in['custom_css']) ? (string) wp_unslash($in['custom_css']) : ''),
        ];
    }

    // Only the administrator can save this, but it is still printed inside a <style> element: no tags, no closing tag.
    public static function clean_css($css)
    {
        $css = wp_strip_all_tags($css);
        $css = str_ireplace('</style', '', $css);
        return trim(substr($css, 0, 100000));
    }

    public static function save(array $in)
    {
        update_option(self::OPTION, self::sanitize($in), false);
    }

    public static function key()
    {
        return (string) get_option(self::KEY_OPTION, '');
    }

    public static function new_key()
    {
        return wp_generate_password(40, false, false);
    }

    public static function ensure_key()
    {
        if (self::key() === '') {
            update_option(self::KEY_OPTION, self::new_key(), false);
        }
    }

    public static function reset_key()
    {
        update_option(self::KEY_OPTION, self::new_key(), false);
    }
}
