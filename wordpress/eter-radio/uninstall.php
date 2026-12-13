<?php
// Runs when the plugin is deleted in the WordPress admin: removes its options and the requests table.

if (!defined('WP_UNINSTALL_PLUGIN')) {
    exit;
}

global $wpdb;
foreach (['eter_radio_settings', 'eter_radio_key', 'eter_radio_state', 'eter_radio_top', 'eter_radio_instances',
          'eter_radio_owner', 'eter_radio_recent', 'eter_radio_stream', 'eter_radio_stream_imported', 'eter_radio_catalog', 'eter_radio_catalog_rev', 'eter_radio_db_version'] as $option) {
    delete_option($option);
}
$wpdb->query('DROP TABLE IF EXISTS ' . $wpdb->prefix . 'eter_requests');
$wpdb->query('DROP TABLE IF EXISTS ' . $wpdb->prefix . 'eter_listener_log');
wp_clear_scheduled_hook('eter_streaminfo_log');
wp_clear_scheduled_hook('eter_streaminfo_prune');
foreach (['eter_radio_streaminfo', 'eter_radio_streaminfo_db', 'eter_radio_migrated', 'widget_eter_streaminfo'] as $option) {
    delete_option($option);
}
foreach (['sessions', 'messages', 'bans'] as $table) {
    $wpdb->query('DROP TABLE IF EXISTS ' . $wpdb->prefix . 'eter_chat_' . $table);
}
foreach (['eter_radio_chat', 'eter_radio_chat_db', 'eter_chat_hue_counter'] as $option) {
    delete_option($option);
}
