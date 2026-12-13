<?php
// Wires the plugin into WordPress.

namespace Eter\Radio;

if (!defined('ABSPATH')) {
    exit;
}

class Plugin
{
    public static function boot()
    {
        add_action('init', [__CLASS__, 'init']);
        add_action('rest_api_init', ['Eter\\Radio\\Rest', 'register']);
        I18n::hooks();
        Stream_Info::hooks();
        Rest::allow_through_blockers();
        if (is_admin()) {
            Admin::init();
        }
    }

    public static function init()
    {
        I18n::load();
        Requests::maybe_upgrade();
        Chat::maybe_upgrade();
        Settings::ensure_key();
        Blocks::register();
        Stream::init();
        Stream_Info::maybe_upgrade();
        Stream_Info::schedule();
    }

    public static function activate()
    {
        Requests::create_table();
        Chat::create_tables();
        Stream_Info::create_table();
        Stream_Info::schedule();
        Settings::ensure_key();
    }

    public static function deactivate()
    {
        Stream_Info::unschedule();
    }
}
