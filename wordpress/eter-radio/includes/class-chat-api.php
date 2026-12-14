<?php
// REST endpoints of the chat (all POST, so that a token never ends up in a URL or a log):
//   eter/v1/chat/join   {name, old}          a visitor chooses a name → {token, me}
//   eter/v1/chat/poll   {token, since}       new messages, who is online, state of the chat
//   eter/v1/chat/send   {token, text}        post a message
//   eter/v1/chat/mod    {action, session, message}   moderators only
// A moderator is recognised by the login cookie plus the X-WP-Nonce header (see Chat::admin_user()); visitors by their
// token. The routes are public on purpose, every handler decides for itself.

namespace Eter\Radio;

if (!defined('ABSPATH')) {
    exit;
}

class Chat_Api
{
    public static function register()
    {
        foreach (['join', 'poll', 'send', 'mod'] as $route) {
            register_rest_route(Rest::NS, '/chat/' . $route, [
                'methods' => 'POST',
                'callback' => [__CLASS__, $route],
                'permission_callback' => '__return_true',
            ]);
        }
    }

    private static function reply($data)
    {
        $res = new \WP_REST_Response($data);
        $res->header('Cache-Control', 'no-store, max-age=0');
        return $res;
    }

    // The session of whoever calls: the moderator (by login), or the visitor (by token).
    private static function caller($r)
    {
        $admin = Chat::admin_user($r);
        return $admin ? Chat::admin_session($admin) : Chat::visitor_session($r->get_param('token'));
    }

    public static function join(\WP_REST_Request $r)
    {
        $res = Chat::join((string) $r->get_param('name'), (string) $r->get_param('old'));
        return is_wp_error($res) ? $res : self::reply($res);
    }

    public static function poll(\WP_REST_Request $r)
    {
        return self::reply(Chat::poll(self::caller($r), (int) $r->get_param('since')));
    }

    public static function send(\WP_REST_Request $r)
    {
        $row = self::caller($r);
        if (!$row) {
            return new \WP_Error('removed', __('You are not in the chat any more.', 'eter-radio'), ['status' => 403]);
        }
        $res = Chat::send($row, (string) $r->get_param('text'));
        return is_wp_error($res) ? $res : self::reply($res);
    }

    public static function mod(\WP_REST_Request $r)
    {
        if (!Chat::admin_user($r)) {
            return new \WP_Error('forbidden', __('Only moderators can do this.', 'eter-radio'), ['status' => 403]);
        }
        $res = Chat::moderate((string) $r->get_param('action'), (int) $r->get_param('session'), (int) $r->get_param('message'));
        return is_wp_error($res) ? $res : self::reply($res);
    }
}
