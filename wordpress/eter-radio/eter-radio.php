<?php
/**
 * Plugin Name:       Éter Radio
 * Description:       Your radio station on your website, live from the Éter playout: now playing, song requests, top lists, chat, a stream player and listener stats. Restyle everything with CSS.
 * Version:           2.6.1
 * Requires at least: 5.8
 * Requires PHP:      7.3
 * Author:            Éter, Danny Terweij
 * License:           GPL-3.0-or-later
 * License URI:       https://www.gnu.org/licenses/gpl-3.0.html
 * Text Domain:       eter-radio
 * Domain Path:       /languages
 *
 * How it works: the Éter playout sends what is on air and what comes next to this site every few seconds (signed with
 * the shared key), and on the same call collects the visitors' song requests. The studio computer never has to be
 * reachable from the internet. The blocks on the site read the state through the public REST endpoints.
 *
 * 2.0 is a drop-in replacement for 1.x: same REST namespace (eter/v1), same options and same requests table, so the
 * key and the connection with Éter keep working.
 */

if (!defined('ABSPATH')) {
    exit;
}

define('ETER_RADIO_VERSION', '2.6.1');
define('ETER_RADIO_FILE', __FILE__);
define('ETER_RADIO_DIR', plugin_dir_path(__FILE__));

if (version_compare(PHP_VERSION, '7.3', '<')) {
    add_action('admin_notices', function () {
        echo '<div class="notice notice-error"><p>Éter Radio needs PHP 7.3 or newer (this site runs PHP '
            . esc_html(PHP_VERSION) . ').</p></div>';
    });
    return;
}

// Eter\Radio\Foo_Bar  ->  includes/class-foo-bar.php
spl_autoload_register(function ($class) {
    $prefix = 'Eter\\Radio\\';
    if (strpos($class, $prefix) !== 0) {
        return;
    }
    $name = strtolower(str_replace('_', '-', substr($class, strlen($prefix))));
    $file = ETER_RADIO_DIR . 'includes/class-' . $name . '.php';
    if (is_readable($file)) {
        require_once $file;
    }
});

register_activation_hook(__FILE__, ['Eter\\Radio\\Plugin', 'activate']);
register_deactivation_hook(__FILE__, ['Eter\\Radio\\Plugin', 'deactivate']);
Eter\Radio\Plugin::boot();
