<?php
// REST endpoints. The calls from Éter (sync, catalog) are signed with the shared key; the rest are public and read
// only what the blocks show, apart from placing a request. Same routes as plugin 1.x, so Éter needs no change.
//
//   POST eter/v1/sync      Éter → site: on air, up next, whether requests are open, request status updates.
//                          Answer: the new requests, and whether the catalogue should be sent again.
//   POST eter/v1/catalog   Éter → site: the requestable tracks [[id, title, artist], …] and their revision.
//   GET  eter/v1/status    the blocks: on air, up next, requests open, most played and most requested lists.
//   GET  eter/v1/search    the request block: tracks matching ?q=, 50 per page (?page=N), only while requests are open.
//   POST eter/v1/request   the request block: {item: id}.
//   GET  eter/v1/request/N the request block: the status of a request it placed.

namespace Eter\Radio;

if (!defined('ABSPATH')) {
    exit;
}

class Rest
{
    const NS = 'eter/v1';

    // Security plugins (or custom code) often block the REST API for visitors who are not logged in
    // (rest_authentication_errors, rest_pre_dispatch). The Éter routes stay reachable anyway: sync and catalogue are
    // signed (useless without the shared key) and the others are public on purpose (the blocks read from them).
    // Other routes are not touched.
    public static function allow_through_blockers()
    {
        add_filter('rest_authentication_errors', function ($result) {
            return is_wp_error($result) && self::is_eter_request() ? null : $result;
        }, PHP_INT_MAX);
        add_filter('rest_pre_dispatch', function ($result, $server, $request) {
            if (is_wp_error($result) && $request instanceof \WP_REST_Request && self::is_eter_route($request->get_route())) {
                return null;
            }
            return $result;
        }, PHP_INT_MAX, 3);
    }

    private static function is_eter_route($route)
    {
        $route = '/' . ltrim((string) $route, '/');
        return $route === '/' . self::NS || strpos($route, '/' . self::NS . '/') === 0;
    }

    // The route of the REST request being served: ?rest_route=… or /wp-json/… form.
    private static function is_eter_request()
    {
        global $wp;
        $route = '';
        if (isset($wp) && is_object($wp) && !empty($wp->query_vars['rest_route'])) {
            $route = $wp->query_vars['rest_route'];
        } elseif (isset($_GET['rest_route'])) {
            $route = wp_unslash($_GET['rest_route']);
        } else {
            $uri = isset($_SERVER['REQUEST_URI']) ? $_SERVER['REQUEST_URI'] : '';
            $path = (string) parse_url((string) $uri, PHP_URL_PATH);
            $prefix = '/' . trim(rest_get_url_prefix(), '/') . '/';
            $at = strpos($path, $prefix);
            if ($at !== false) {
                $route = substr($path, $at + strlen($prefix) - 1);
            }
        }
        return self::is_eter_route($route);
    }

    public static function register()
    {
        register_rest_route(self::NS, '/sync', [
            'methods' => 'POST',
            'callback' => [__CLASS__, 'sync'],
            'permission_callback' => [__CLASS__, 'signed'],
        ]);
        register_rest_route(self::NS, '/catalog', [
            'methods' => 'POST',
            'callback' => [__CLASS__, 'catalog'],
            'permission_callback' => [__CLASS__, 'signed'],
        ]);
        register_rest_route(self::NS, '/status', [
            'methods' => 'GET',
            'callback' => [__CLASS__, 'status'],
            'permission_callback' => '__return_true',
        ]);
        register_rest_route(self::NS, '/search', [
            'methods' => 'GET',
            'callback' => [__CLASS__, 'search'],
            'permission_callback' => '__return_true',
            'args' => ['q' => ['type' => 'string', 'required' => true]],
        ]);
        register_rest_route(self::NS, '/request', [
            'methods' => 'POST',
            'callback' => [__CLASS__, 'request'],
            'permission_callback' => '__return_true',
        ]);
        register_rest_route(self::NS, '/request/(?P<id>\d+)', [
            'methods' => 'GET',
            'callback' => [__CLASS__, 'request_status'],
            'permission_callback' => '__return_true',
        ]);
        Chat_Api::register();
        Stream::register_rest();
        Stream_Info::register_rest();
    }

    // X-Eter-Time: unix seconds; X-Eter-Signature: hex HMAC-SHA256 of "<time>\n<body>" with the shared key. Éter sends
    // them as headers and also as the eter_time / eter_sig query parameters, because some hosts strip custom headers.
    // Each refusal says exactly why, and Éter shows that message.
    public static function signed(\WP_REST_Request $r)
    {
        $key = Settings::key();
        $time = (int) ($r->get_header('x_eter_time') ?: $r->get_param('eter_time'));
        $sig = strtolower((string) ($r->get_header('x_eter_signature') ?: $r->get_param('eter_sig')));
        $now = time();
        if ($key === '') {
            return new \WP_Error('eter_auth', 'No key is set on the site (Settings → Éter Radio).', ['status' => 401]);
        }
        if ($sig === '' || $time === 0) {
            return new \WP_Error('eter_auth', 'The signature did not arrive (the server removed it). Update Éter.', ['status' => 401]);
        }
        if (abs($now - $time) > 300) {
            return new \WP_Error('eter_auth', sprintf('Clock mismatch: the site says %d, Éter sent %d (%+d s). Check the date, time and time zone of both computers.',
                $now, $time, $now - $time), ['status' => 401, 'server_time' => $now]);
        }
        $expect = hash_hmac('sha256', $time . "\n" . $r->get_body(), $key);
        if (!hash_equals($expect, $sig)) {
            return new \WP_Error('eter_auth', sprintf('The key does not match (copy it again from Settings → Éter Radio; %d bytes received).',
                strlen($r->get_body())), ['status' => 401]);
        }
        return true;
    }

    private static function no_cache(\WP_REST_Response $res)
    {
        $res->header('Cache-Control', 'no-store, max-age=0');
        return $res;
    }

    private static function track($t)
    {
        if (!is_array($t)) {
            return null;
        }
        return [
            'title' => sanitize_text_field((string) (isset($t['title']) ? $t['title'] : '')),
            'artist' => sanitize_text_field((string) (isset($t['artist']) ? $t['artist'] : '')),
            'start' => (int) (isset($t['start']) ? $t['start'] : 0),                  // unix ms
            'duration' => max(0, (int) (isset($t['duration']) ? $t['duration'] : 0)),  // ms
            'request' => !empty($t['request']),
        ];
    }

    public static function sync(\WP_REST_Request $r)
    {
        $in = json_decode($r->get_body(), true);
        if (!is_array($in)) {
            return new \WP_Error('eter_body', 'Invalid JSON.', ['status' => 400]);
        }
        if (isset($in['acks']) && is_array($in['acks'])) {
            foreach ($in['acks'] as $a) {
                if (is_array($a) && isset($a['id'], $a['status'])) {
                    Requests::set_status((int) $a['id'], (string) $a['status']);
                }
            }
        }
        // Several Éter installations: only the owner updates the site and gets the requests (Éter 0.36+ sends an
        // instance; older versions count as one unnamed instance).
        $inst = isset($in['instance']) && is_array($in['instance']) ? $in['instance'] : [];
        $inst_id = substr(preg_replace('/[^A-Za-z0-9_-]/', '', (string) (isset($inst['id']) ? $inst['id'] : '')), 0, 64);
        if ($inst_id === '') {
            $inst_id = 'legacy';
        }
        $version = sanitize_text_field((string) (isset($in['version']) ? $in['version'] : ''));
        list($is_owner, $owner, $others) = State::claim(
            $inst_id,
            sanitize_text_field((string) (isset($inst['name']) ? $inst['name'] : '')),
            $version,
            !empty($inst['on_air'])
        );
        if (!$is_owner) {
            return self::no_cache(new \WP_REST_Response([
                'ok' => true,
                'secondary' => true,
                'owner' => [
                    'name' => (string) (isset($owner['name']) ? $owner['name'] : ''),
                    'on_air' => !empty($owner['on_air']),
                ],
                'requests' => [],
                'need_catalog' => false,
                'others' => $others,
            ]));
        }
        $now = self::track(isset($in['now']) ? $in['now'] : null);
        State::note_played(isset(State::get()['now']) ? State::get()['now'] : null, $now);
        $next = [];
        $next_in = isset($in['next']) ? (array) $in['next'] : [];
        foreach (array_slice($next_in, 0, 20) as $t) {
            $tt = self::track($t);
            if ($tt) {
                $next[] = $tt;
            }
        }
        $req = isset($in['requests']) && is_array($in['requests']) ? $in['requests'] : [];
        State::save([
            'synced_at' => time(),
            'clock' => (int) (isset($in['time']) ? $in['time'] : 0),
            'version' => $version,
            'now' => $now,
            'next' => $next,
            'requests' => [
                'enabled' => !empty($req['enabled']),
                'open' => !empty($req['open']),
            ],
            'catalog_rev' => sanitize_text_field((string) (isset($in['catalog_rev']) ? $in['catalog_rev'] : '')),
        ]);
        if (isset($in['top']) && is_array($in['top'])) {
            $top = [];
            foreach (['day', 'week', 'month'] as $p) {
                $top[$p] = [];
                $list = isset($in['top'][$p]) ? (array) $in['top'][$p] : [];
                foreach (array_slice($list, 0, 20) as $t) {
                    if (!is_array($t)) {
                        continue;
                    }
                    $top[$p][] = [
                        'title' => sanitize_text_field((string) (isset($t['title']) ? $t['title'] : '')),
                        'artist' => sanitize_text_field((string) (isset($t['artist']) ? $t['artist'] : '')),
                        'plays' => max(0, (int) (isset($t['plays']) ? $t['plays'] : 0)),
                    ];
                }
            }
            State::save_top($top);
        }
        $rev = (string) (isset($in['catalog_rev']) ? $in['catalog_rev'] : '');
        return self::no_cache(new \WP_REST_Response([
            'ok' => true,
            'requests' => Requests::fresh(),
            'need_catalog' => $rev !== '' && $rev !== Catalog::rev(),
            'catalog_count' => Catalog::count(),
            'others' => $others,
        ]));
    }

    public static function catalog(\WP_REST_Request $r)
    {
        $in = json_decode($r->get_body(), true);
        if (!is_array($in) || !isset($in['rev'], $in['items']) || !is_array($in['items'])) {
            return new \WP_Error('eter_body', 'Invalid catalogue.', ['status' => 400]);
        }
        $items = [];
        foreach ($in['items'] as $it) {
            if (is_array($it) && count($it) >= 3 && (int) $it[0] > 0) {
                $items[] = [(int) $it[0], sanitize_text_field((string) $it[1]), sanitize_text_field((string) $it[2])];
            }
        }
        Catalog::save((string) $in['rev'], $items);
        return self::no_cache(new \WP_REST_Response(['ok' => true, 'count' => count($items)]));
    }

    public static function status()
    {
        return self::no_cache(new \WP_REST_Response(State::public_state()));
    }

    public static function search(\WP_REST_Request $r)
    {
        if (!State::requests_open()) {
            return self::no_cache(new \WP_REST_Response(['open' => false, 'items' => [], 'total' => 0, 'page' => 1]));
        }
        $q = mb_substr((string) $r->get_param('q'), 0, 100);
        $page = max(1, min(1000, (int) $r->get_param('page')));
        $found = Catalog::search($q, $page);
        return self::no_cache(new \WP_REST_Response([
            'open' => true,
            'items' => $found['items'],
            'total' => $found['total'],
            'page' => $page,
            'per_page' => Catalog::PAGE_SIZE,
        ]));
    }

    public static function request(\WP_REST_Request $r)
    {
        if (!State::requests_open()) {
            return new \WP_Error('eter_closed', __('Requests are closed right now.', 'eter-radio'), ['status' => 409]);
        }
        $left = Requests::wait_left();
        if ($left > 0) {
            return new \WP_Error('eter_wait', sprintf(__('Please wait %d seconds before requesting another song.', 'eter-radio'), $left),
                ['status' => 429, 'wait' => $left]);
        }
        $item = Catalog::item((int) $r->get_param('item'));
        if (!$item) {
            return new \WP_Error('eter_item', __('This track cannot be requested.', 'eter-radio'), ['status' => 404]);
        }
        $id = Requests::add($item);
        Requests::mark_requested();
        return self::no_cache(new \WP_REST_Response([
            'id' => $id,
            'status' => 'new',
            'title' => $item['title'],
            'artist' => $item['artist'],
        ]));
    }

    public static function request_status(\WP_REST_Request $r)
    {
        $status = Requests::status((int) $r['id']);
        if ($status === null) {
            return new \WP_Error('eter_item', 'Unknown request.', ['status' => 404]);
        }
        return self::no_cache(new \WP_REST_Response(['id' => (int) $r['id'], 'status' => $status]));
    }
}
