<?php
// Settings → Éter Radio: the key to paste into Éter, the connection state, the blocks' refresh and appearance, and the
// recent requests.

namespace Eter\Radio;

if (!defined('ABSPATH')) {
    exit;
}

class Admin
{
    const SLUG = 'eter-radio';

    public static function init()
    {
        Chat_Admin::init();
        Stream_Admin::init();
        add_action('admin_menu', function () {
            $hook = add_options_page(__('Éter Radio', 'eter-radio'), __('Éter Radio', 'eter-radio'), 'manage_options',
                self::SLUG, [__CLASS__, 'page']);
            add_action('load-' . $hook, [__CLASS__, 'assets']);
        });
        add_action('admin_post_eter_radio_save', [__CLASS__, 'save']);
        add_filter('plugin_action_links_' . plugin_basename(ETER_RADIO_FILE), function ($links) {
            array_unshift($links, '<a href="' . esc_url(self::url()) . '">' . esc_html__('Settings', 'eter-radio') . '</a>');
            return $links;
        });
    }

    private static function url($msg = '')
    {
        return admin_url('options-general.php?page=' . self::SLUG . ($msg !== '' ? '&eter_msg=' . $msg : ''));
    }

    // The CSS box gets the WordPress code editor (syntax highlighting) when the user has it switched on; the example
    // buttons copy to the clipboard or add to that box.
    public static function assets()
    {
        $editor = wp_enqueue_code_editor(['type' => 'text/css']);
        wp_register_script('eter-radio-admin', false, ['jquery'], ETER_RADIO_VERSION, true);
        wp_enqueue_script('eter-radio-admin');
        $texts = [
            'copied' => __('Copied ✓', 'eter-radio'),
            'added' => __('Added ✓ – now press Save Changes', 'eter-radio'),
            'copy' => __('Copy', 'eter-radio'),
            'add' => __('Add to my CSS', 'eter-radio'),
        ];
        $js = 'jQuery(function($){var T=' . wp_json_encode($texts) . ',S=' . wp_json_encode($editor ? $editor : null) . ','
            . 'ta=document.getElementById("eter-custom-css"),ed=null;'
            . 'if(ta&&S&&window.wp&&wp.codeEditor){ed=wp.codeEditor.initialize(ta,S);}'
            . 'function flash(b,t,o){var old=b.data("o")||b.text();b.data("o",old).text(t);setTimeout(function(){b.text(old);},2200);}'
            . 'function copy(text,b){var done=function(){flash(b,T.copied);};'
            . 'if(navigator.clipboard&&window.isSecureContext){navigator.clipboard.writeText(text).then(done);return;}'
            . 'var x=document.createElement("textarea");x.value=text;x.style.position="fixed";x.style.opacity="0";document.body.appendChild(x);'
            . 'x.select();try{document.execCommand("copy");}catch(e){}document.body.removeChild(x);done();}'
            . '$(document).on("click","[data-eter-copy]",function(){var b=$(this);copy(b.closest(".eter-example").find("code").text(),b);});'
            . '$(document).on("click","[data-eter-add]",function(){var b=$(this),code=b.closest(".eter-example").find("code").text();'
            . 'if(ed){var cm=ed.codemirror,end=cm.lineCount();cm.replaceRange((cm.getValue()?"\n\n":"")+code+"\n",{line:end,ch:0});}'
            . 'else if(ta){ta.value=(ta.value?ta.value.replace(/\s+$/,"")+"\n\n":"")+code+"\n";}'
            . 'flash(b,T.added);});'
            . '});';
        wp_add_inline_script('eter-radio-admin', $js);
        wp_register_style('eter-radio-admin', false, [], ETER_RADIO_VERSION);
        wp_enqueue_style('eter-radio-admin');
        wp_add_inline_style('eter-radio-admin',
            '.eter-help{margin-top:10px;max-width:900px}.eter-help summary{cursor:pointer;padding:6px 0}'
            . '.eter-help h4{margin:20px 0 6px;font-size:14px}.eter-tips{list-style:disc;margin-left:20px}'
            . '.eter-example-wrap{margin:0 0 12px}.eter-example-title{font-weight:600;margin-bottom:3px}'
            . '.eter-example{position:relative}.eter-code{margin:0 0 4px;padding:8px 10px;overflow:auto;background:#f6f7f7;border:1px solid #dcdcde;border-radius:3px;font-size:12px;line-height:1.5}'
            . '.eter-code code{background:none;padding:0;white-space:pre}'
            . '.eter-actions{display:flex;flex-wrap:wrap;gap:8px;margin:8px 0}.eter-actions form{margin:0}.eter-admin-table{max-width:900px;margin-top:8px}.eter-admin-table td,.eter-admin-table th{vertical-align:top}'
            . '.eter-admin-table .eter-code{margin:0 0 4px}'
            . '.eter-presets{display:grid;grid-template-columns:repeat(auto-fill,minmax(210px,1fr));gap:10px;max-width:900px}'
            . '.eter-preset{display:block;cursor:pointer}.eter-preset input{position:absolute;opacity:0;pointer-events:none}'
            . '.eter-preset-card{display:block;height:100%;box-sizing:border-box;padding:10px 12px;background:#fff;border:1px solid #c3c4c7;border-radius:4px}'
            . '.eter-preset:hover .eter-preset-card{border-color:#2271b1}'
            . '.eter-preset input:checked+.eter-preset-card{border-color:#2271b1;box-shadow:0 0 0 2px #2271b1}'
            . '.eter-preset input:focus-visible+.eter-preset-card{outline:2px solid #2271b1;outline-offset:2px}'
            . '.eter-chips{display:flex;margin-bottom:8px;border:1px solid #c3c4c7;border-radius:3px;overflow:hidden;height:18px}'
            . '.eter-chips i{flex:1}.eter-preset-desc{display:block;margin-top:3px;color:#50575e;font-size:12px;line-height:1.4}');
    }

    public static function save()
    {
        if (!current_user_can('manage_options')) {
            wp_die(esc_html__('You are not allowed to do this.', 'eter-radio'));
        }
        check_admin_referer('eter_radio_save');
        $what = isset($_POST['what']) ? sanitize_key($_POST['what']) : 'settings';
        $msg = 'saved';
        if ($what === 'newkey') {
            Settings::reset_key();
            $msg = 'newkey';
        } elseif ($what === 'clear') {
            Requests::clear_rejected();
            $msg = 'cleared';
        } elseif ($what === 'wipe') {
            Requests::delete_all();
            $msg = 'wiped';
        } else {
            Settings::save($_POST);
        }
        wp_safe_redirect(self::url($msg));
        exit;
    }

    private static function form_start($what)
    {
        echo '<form method="post" action="' . esc_url(admin_url('admin-post.php')) . '">';
        wp_nonce_field('eter_radio_save');
        echo '<input type="hidden" name="action" value="eter_radio_save">';
        echo '<input type="hidden" name="what" value="' . esc_attr($what) . '">';
    }

    // The classes and variables the stylesheet works with, for the "Styling with CSS" help on the page.
    private static function reference()
    {
        return [
            [__('Every block', 'eter-radio'), '.eter-block  .eter-now  .eter-next  .eter-recent  .eter-top  .eter-requested  .eter-request'],
            [__('Heading', 'eter-radio'), '.eter-header  .eter-header-text'],
            [__('A track', 'eter-radio'), '.eter-track  .eter-artist  .eter-sep  .eter-title  .eter-badge  .eter-time  .eter-plays'],
            [__('Lists and rows', 'eter-radio'), '.eter-list  .eter-item  .eter-is-request  .eter-empty  .eter-muted'],
            [__('Most requested', 'eter-radio'), '.eter-requested  .eter-request-count  (a Most played list too: also .eter-top, .eter-position, .eter-plays)'],
            [__('Stream info', 'eter-radio'), '.eter-streaminfo  .eter-si-count  .eter-si-number  .eter-si-label  .eter-si-bitrate  .eter-si-peak  .eter-si-stats  .eter-si-stat  .eter-si-players  .eter-si-player'],
            [__('Stream player', 'eter-radio'), '.eter-sp-stage  .eter-sp-player  .eter-sp-speaker  .eter-sp-visualizer  .eter-sp-controls  .eter-sp-play-btn  .eter-sp-track-info  .eter-sp-status  .eter-sp-artist  .eter-sp-title  .eter-sp-volume  .eter-sp-popout-btn  --eter-sp-color-bg  --eter-sp-color-primary  --eter-sp-color-accent  --eter-sp-color-text'],
            [__('Chat', 'eter-radio'), '.eter-chat  .eter-chat-log  .eter-chat-msg  .eter-chat-time  .eter-chat-author  .eter-chat-text  .eter-chat-mine  .eter-chat-admin  .eter-chat-form  .eter-chat-input  .eter-chat-notice  .eter-chat-join  .eter-chat-online  .eter-chat-user  .eter-chat-badge  .eter-chat-pill  .eter-chat-admin-bar  .eter-chat-mod  .eter-chat-delete  --eter-chat-height  --eter-chat-pad  --eter-chat-gap  --eter-chat-control  --eter-chat-control-small  --eter-chat-sat  --eter-chat-light  --eter-chat-admin  --eter-chat-open  (the chat rules start with .eter-block.eter-chat)'],
            [__('Rank numbers', 'eter-radio'), '.eter-position  .eter-rank-top (1-3)  .eter-rank-high (4-10)  .eter-rank-1 … .eter-rank-20'],
            [__('Now playing', 'eter-radio'), '.eter-body  .eter-progress  .eter-progress-bar'],
            [__('Progress bar', 'eter-radio'), '.eter-progress  .eter-progress-bar  --eter-progress-height (4px)  --eter-progress-fill  --eter-progress-track'],
            [__('Song request', 'eter-radio'), '.eter-open  .eter-closed  .eter-search  .eter-results  .eter-result  .eter-button  .eter-error  .eter-more-row  .eter-results-info  .eter-more  .eter-mine  .eter-mine-title  .eter-mine-status'],
            [__('Variables', 'eter-radio'), '--eter-bg  --eter-bg-image  --eter-text  --eter-text-muted  --eter-primary  --eter-accent  --eter-rank-top  --eter-rank-high  --eter-font  --eter-font-size  --eter-radius  --eter-header-bg  --eter-header-text  --eter-rank-size  --eter-border  --eter-badge-*  --eter-pill-*  --eter-input-*  --eter-note-*  … (see assets/eter-radio.css)'],
        ];
    }

    // ---- Help on the page: CSS examples and shortcodes ----------------------------------------------------------------

    // Groups of ready-made CSS examples: [group title, [[example title, css], …]]. The titles are translated, the CSS
    // (with its English comments) is copied into the user's own CSS as it is.
    private static function examples()
    {
        return [
            [__('Colours and look', 'eter-radio'), [
                [__('Change the main colour', 'eter-radio'), ".eter-block {\n    --eter-primary: #e91e63;        /* heading bar, buttons, rank rings */\n    --eter-primary-dark: #5b0a26;   /* the dark side of the heading gradient */\n    --eter-primary-hover: #f06292;\n    --eter-accent: #ffeb3b;         /* progress bar, request tag, numbers 4-10 */\n    --eter-rank-high: #ffeb3b;\n}"],
                [__('Light version', 'eter-radio'), ".eter-block {\n    --eter-bg: #ffffff;\n    --eter-text: #1d2327;\n    --eter-text-light: #50575e;\n    --eter-text-muted: #6c7781;\n    --eter-row-alt: rgba(0, 0, 0, .04);\n    --eter-row-current: rgba(46, 163, 163, .12);\n    --eter-rank-bg: #f0f4f4;\n}\n.eter-search { color: #1d2327; background: #fff; border-color: #c3c4c7; }\n.eter-plays { background: rgba(0, 0, 0, .05); border-color: rgba(0, 0, 0, .15); }"],
                [__('Follow the visitor’s light or dark mode', 'eter-radio'), "@media (prefers-color-scheme: light) {\n    .eter-block {\n        --eter-bg: #ffffff;\n        --eter-text: #1d2327;\n        --eter-text-light: #50575e;\n        --eter-text-muted: #6c7781;\n        --eter-row-alt: rgba(0, 0, 0, .04);\n        --eter-rank-bg: #f0f4f4;\n    }\n}"],
                [__('Transparent blocks, your page shows through', 'eter-radio'), ".eter-block {\n    --eter-bg: transparent;\n    --eter-text: #ffffff;\n    --eter-text-light: #e0e0e0;\n    --eter-row-alt: rgba(255, 255, 255, .06);\n}"],
                [__('Frosted glass look', 'eter-radio'), ".eter-block {\n    --eter-bg: rgba(10, 10, 10, .45);\n    backdrop-filter: blur(10px);\n}"],
                [__('Solid heading bar instead of the gradient', 'eter-radio'), ".eter-block {\n    --eter-header-bg: #e91e63;\n    --eter-header-shadow: none;\n    --eter-header-text: #ffffff;\n}"],
                [__('Sharp or very round corners', 'eter-radio'), ".eter-block { --eter-radius: 0; }          /* sharp */\n/* .eter-block { --eter-radius: 24px; }    very round */"],
                [__('Divider lines instead of striped rows', 'eter-radio'), ".eter-item:nth-child(odd) { background: none; }\n.eter-item { border-bottom: 1px solid rgba(255, 255, 255, .1); }\n.eter-item:last-child { border-bottom: 0; }"],
                [__('A different colour for each block', 'eter-radio'), ".eter-now     { --eter-primary: #2ea3a3; }\n.eter-next    { --eter-primary: #3f51b5; --eter-primary-dark: #141a4d; }\n.eter-top     { --eter-primary: #ff9800; --eter-primary-dark: #4a2c00; }\n.eter-request { --eter-primary: #8dc63f; --eter-primary-dark: #20330a; --eter-on-primary: #10200a; }"],
                [__('Make the request tag stand out', 'eter-radio'), ".eter-badge {\n    color: #000;\n    font-weight: bold;\n    text-transform: uppercase;\n    background: #ffeb3b;\n    border-color: #ffeb3b;\n}"],
                [__('Style the request button and search box', 'eter-radio'), ".eter-button {\n    padding: 10px 22px;\n    color: #fff;\n    text-transform: uppercase;\n    letter-spacing: 1px;\n    background: #e91e63;\n    border-radius: 999px;\n}\n.eter-button:hover:not(:disabled) { background: #f06292; }\n.eter-search { border-radius: 999px; padding-left: 18px; }"],
                [__('Only on one page (use your theme’s body class)', 'eter-radio'), ".home .eter-block { --eter-primary: #ff5722; }\n.page-id-42 .eter-top { --eter-bg: #000; }"],
            ]],
            [__('Fonts', 'eter-radio'), [
                [__('Another font', 'eter-radio'), ".eter-block {\n    --eter-font: Georgia, \"Times New Roman\", serif;\n    --eter-font-size: 16px;\n}"],
                [__('A Google font (@import)', 'eter-radio'), "/* Pick a font on fonts.google.com, press \"Get embed code\", choose @import and copy the address. */\n@import url('https://fonts.googleapis.com/css2?family=Poppins:wght@400;700&display=swap');\n\n.eter-block { --eter-font: 'Poppins', sans-serif; }"],
                [__('Your own font file (@font-face, no Google)', 'eter-radio'), "/* Upload the .woff2 file to the Media Library, then use its address. */\n@font-face {\n    font-family: 'MyRadioFont';\n    src: url('/wp-content/uploads/fonts/myradiofont.woff2') format('woff2');\n    font-display: swap;\n}\n.eter-block { --eter-font: 'MyRadioFont', sans-serif; }"],
                [__('A different font for the heading only', 'eter-radio'), "@import url('https://fonts.googleapis.com/css2?family=Bebas+Neue&display=swap');\n\n.eter-header {\n    font-family: 'Bebas Neue', sans-serif;\n    font-size: 1.6em;\n    font-weight: normal;\n    letter-spacing: 3px;\n    text-transform: uppercase;\n}"],
                [__('Artist and title style', 'eter-radio'), ".eter-block {\n    --eter-artist-weight: 800;\n    --eter-artist-style: normal;\n    --eter-title-weight: 300;\n    --eter-title-style: normal;     /* no italics */\n}\n.eter-artist { text-transform: uppercase; }"],
                [__('Bigger text in Now playing', 'eter-radio'), ".eter-now .eter-body {\n    padding: 22px;\n    font-size: 1.7em;\n}"],
            ]],
            [__('Pictures', 'eter-radio'), [
                [__('A picture behind a block, with a dark layer on top', 'eter-radio'), ".eter-now {\n    --eter-bg-image: linear-gradient(rgba(0, 0, 0, .6), rgba(0, 0, 0, .6)), url(/wp-content/uploads/studio.jpg);\n    --eter-bg-size: cover;\n    --eter-bg-position: center;\n}\n.eter-now .eter-body { background: none; }"],
                [__('A tiled pattern as background', 'eter-radio'), ".eter-top {\n    --eter-bg-image: url(/wp-content/uploads/pattern.png);\n    --eter-bg-size: 120px;\n    --eter-bg-repeat: repeat;\n}"],
                [__('A picture in the heading bar', 'eter-radio'), ".eter-header {\n    --eter-header-bg: url(/wp-content/uploads/banner.jpg) center / cover;\n    --eter-header-shadow: none;\n    text-shadow: 0 1px 4px rgba(0, 0, 0, .8);\n}"],
                [__('A logo or icon before the heading', 'eter-radio'), ".eter-header::before {\n    content: '';\n    display: inline-block;\n    width: 26px;\n    height: 26px;\n    margin-right: 10px;\n    vertical-align: middle;\n    background: url(/wp-content/uploads/logo.svg) center / contain no-repeat;\n}"],
                [__('A picture instead of number 1', 'eter-radio'), ".eter-rank-1 {\n    color: transparent;\n    background: url(/wp-content/uploads/gold.svg) center / contain no-repeat;\n    border: 0;\n    box-shadow: none;\n}"],
                [__('Medals for the top 3', 'eter-radio'), ".eter-rank-1, .eter-rank-2, .eter-rank-3 {\n    font-size: 0;\n    background: none;\n    border: 0;\n    box-shadow: none;\n}\n.eter-rank-1::before { content: '🥇'; font-size: 26px; }\n.eter-rank-2::before { content: '🥈'; font-size: 26px; }\n.eter-rank-3::before { content: '🥉'; font-size: 26px; }"],
            ]],
            [__('Rank numbers', 'eter-radio'), [
                [__('Bigger numbers', 'eter-radio'), ".eter-block {\n    --eter-rank-size: 46px;\n    --eter-rank-font-size: 22px;\n}"],
                [__('Square numbers without glow', 'eter-radio'), ".eter-block {\n    --eter-rank-radius: 6px;\n    --eter-rank-glow: none;\n    --eter-rank-top-glow: none;\n    --eter-rank-high-glow: none;\n}"],
                [__('Other colours for the top 3 and for 4-10', 'eter-radio'), ".eter-block {\n    --eter-rank-top: #e91e63;\n    --eter-rank-top-glow: 0 0 8px #e91e63;\n    --eter-rank-high: #9c27b0;\n    --eter-rank-high-glow: 0 0 8px #9c27b0;\n}"],
                [__('Plain numbers, no circles', 'eter-radio'), ".eter-position {\n    color: inherit;\n    background: none;\n    border: 0;\n    box-shadow: none;\n}\n.eter-position::after { content: '.'; }"],
            ]],
            [__('Layout and extras', 'eter-radio'), [
                [__('Up next: artist and title on one line', 'eter-radio'), ".eter-next .eter-track,\n.eter-recent .eter-track { display: block; }\n.eter-next .eter-sep,\n.eter-recent .eter-sep { display: inline; }\n.eter-next .eter-badge,\n.eter-recent .eter-badge { margin-left: 8px; }"],
                [__('Most played in two columns', 'eter-radio'), ".eter-top .eter-list {\n    display: grid;\n    grid-template-columns: 1fr 1fr;\n}"],
                [__('Style the request counter', 'eter-radio'), ".eter-request-count {\n    color: #fff;\n    font-weight: bold;\n    background: #e91e63;\n    border-color: #e91e63;\n}\n/* .eter-request-count { display: none; }   or hide it */"],
                [__('Chat: stronger or softer name colours', 'eter-radio'), ".eter-block {\n    --eter-chat-sat: 85%;     /* 0% = grey, 100% = very colourful */\n    --eter-chat-light: 60%;   /* lower on a light page, higher on a dark one */\n    --eter-chat-admin: #e91e63;   /* the colour of the moderator's name */\n}"],
                [__('Chat: messages as bubbles', 'eter-radio'), "/* chat rules are a little stronger than other rules, so start with .eter-block.eter-chat */\n.eter-block.eter-chat .eter-chat-msg {\n    display: block;\n    margin: 6px 0;\n    padding: 8px 12px;\n    background: rgba(128, 128, 128, .14);\n    border-radius: 14px;\n}\n.eter-block.eter-chat .eter-chat-msg.eter-chat-mine { background: rgba(46, 163, 163, .25); }\n.eter-block.eter-chat .eter-chat-time { margin-right: 8px; }"],
                [__('Chat: taller messages, no list of people online', 'eter-radio'), ".eter-chat { --eter-chat-height: 480px; }\n.eter-block.eter-chat .eter-chat-online { display: none; }"],
                [__('Stream info: a big number', 'eter-radio'), ".eter-si-number {\n    font-size: 2.2em;\n    color: var(--eter-primary);\n}\n.eter-si-body { text-align: left; }"],
                [__('Stream player: other colours', 'eter-radio'), ".eter-sp-stage {\n    --eter-sp-color-bg: #1b1b1b;\n    --eter-sp-color-primary: #e91e63;   /* play button and spectrum */\n    --eter-sp-color-accent: #ffc107;    /* spectrum gradient and live dot */\n}"],
                [__('Stream player: smaller, without speakers', 'eter-radio'), ".eter-sp-speaker { display: none; }\n.eter-sp-stage { max-width: 480px; }\n.eter-sp-play-btn { width: 44px; height: 44px; }"],
                [__('Hide parts you do not need', 'eter-radio'), ".eter-header { display: none; }     /* the heading bar */\n.eter-plays { display: none; }      /* number of plays */\n.eter-time { display: none; }       /* start times in Up next */\n.eter-badge { display: none; }      /* request tag */"],
                [__('Compact lists', 'eter-radio'), ".eter-block {\n    --eter-font-size: 12px;\n    --eter-header-pad: 8px 12px;\n    --eter-rank-size: 26px;\n    --eter-rank-font-size: 12px;\n}\n.eter-item { padding: 4px 8px; }"],
                [__('Fixed width, centred', 'eter-radio'), ".eter-block {\n    max-width: 420px;\n    margin-left: auto;\n    margin-right: auto;\n}"],
                [__('Scroll a long list', 'eter-radio'), ".eter-top .eter-list {\n    max-height: 320px;\n    overflow-y: auto;\n}"],
                [__('Hide a block on phones', 'eter-radio'), "@media (max-width: 600px) {\n    .eter-top { display: none; }\n}"],
                [__('Progress bar: thicker, other colour', 'eter-radio'), ".eter-block {\n    --eter-progress-height: 8px;\n    --eter-progress-fill: #ff5722;\n    --eter-progress-track: rgba(255, 255, 255, .2);\n}\n.eter-progress { border-radius: 4px; }"],
                [__('Progress bar between heading and track', 'eter-radio'), ".eter-now { display: flex; flex-direction: column; }\n.eter-now .eter-progress { order: 1; }\n.eter-now .eter-body { order: 2; }"],
                [__('A blinking “live” dot in Now playing', 'eter-radio'), ".eter-now .eter-body::before {\n    content: '';\n    display: inline-block;\n    width: 10px;\n    height: 10px;\n    margin-right: 10px;\n    background: #f44336;\n    border-radius: 50%;\n    animation: eter-live 1.5s infinite;\n}\n@keyframes eter-live { 0%, 100% { opacity: 1; } 50% { opacity: .25; } }"],
                [__('Now playing as a bar at the bottom of the screen', 'eter-radio'), ".eter-now {\n    position: fixed;\n    left: 0;\n    right: 0;\n    bottom: 0;\n    z-index: 9999;\n    margin: 0;\n    border-radius: 0;\n}\n.eter-now .eter-header { display: none; }"],
            ]],
        ];
    }

    // The shortcodes and their options: [shortcode, [[option, description], …], example]
    private static function shortcodes()
    {
        $heading = ['heading', __('The heading text. Empty: the name of the block.', 'eter-radio')];
        $header = ['header', __('yes (default) or no: show the heading bar.', 'eter-radio')];
        return [
            ['[eter_now_playing]', [
                $heading, $header,
                ['progress', __('yes (default) or no: the moving bar under the track.', 'eter-radio')],
            ], '[eter_now_playing heading="On air" progress="yes"]'],
            ['[eter_up_next]', [
                $heading, $header,
                ['count', __('How many tracks, 1 to 20. Default 5.', 'eter-radio')],
                ['times', __('yes (default) or no: the start time before each track.', 'eter-radio')],
            ], '[eter_up_next count="3" times="no"]'],
            ['[eter_recently_played]', [
                $heading, $header,
                ['count', __('How many tracks, 1 to 20. Default 5.', 'eter-radio')],
                ['times', __('yes (default) or no: the start time before each track.', 'eter-radio')],
            ], '[eter_recently_played count="5"]'],
            ['[eter_most_played]', [
                $heading, $header,
                ['period', __('day (last 24 hours), week (7 days, default) or month (30 days).', 'eter-radio')],
                ['count', __('How many tracks, 1 to 20. Default 10.', 'eter-radio')],
                ['plays', __('yes (default) or no: the number of plays behind each track.', 'eter-radio')],
            ], '[eter_most_played period="month" count="5" heading="Hits of the month"]'],
            ['[eter_most_requested]', [
                $heading, $header,
                ['period', __('day (last 24 hours), week (7 days), month (30 days, default) or all (all time).', 'eter-radio')],
                ['count', __('How many tracks, 1 to 20. Default 10.', 'eter-radio')],
                ['counts', __('yes (default) or no: how many times each track was requested.', 'eter-radio')],
            ], '[eter_most_requested period="all" count="5" counts="yes"]'],
            ['[eter_request]', [
                $heading, $header,
            ], '[eter_request heading="Request a song"]'],
            ['[eter_streaminfo]', [
                $heading, $header,
                ['bitrate', __('yes or no (default no): the bitrate of the stream.', 'eter-radio')],
                ['peak', __('yes or no (default no): the highest number of listeners since the stream started.', 'eter-radio')],
                ['stats', __('yes or no (default no): the highest number of listeners today, last week, month and year.', 'eter-radio')],
                ['players', __('yes or no (default no): links that open the stream in Winamp, VLC or Windows Media Player.', 'eter-radio')],
            ], '[eter_streaminfo peak="yes" stats="yes"]'],
            ['[eter_streamplayer]', [
                ['speakers', __('yes (default) or no: the two speaker cabinets.', 'eter-radio')],
                ['visualizer', __('yes (default) or no: the moving spectrum behind the player.', 'eter-radio')],
                ['popout', __('yes (default) or no: the button that opens the player in a small window.', 'eter-radio')],
            ], '[eter_streamplayer speakers="no"]'],
            ['[eter_chat]', [
                $heading, $header,
                ['height', __('Height of the messages in pixels, 120 to 1200. Default 320.', 'eter-radio')],
            ], '[eter_chat height="400"]'],
        ];
    }

    private static function code_box($code)
    {
        echo '<div class="eter-example">';
        echo '<pre class="eter-code"><code>' . esc_html($code) . '</code></pre>';
        echo '<button type="button" class="button button-small" data-eter-copy>' . esc_html__('Copy', 'eter-radio') . '</button>';
        echo '</div>';
    }

    private static function shortcodes_section()
    {
        ?>
        <h2><?php esc_html_e('Shortcodes', 'eter-radio'); ?></h2>
        <p><?php esc_html_e('Do you not use the block editor? Put a shortcode in a classic editor, a text widget, a page builder or a theme template. They show exactly the same as the blocks and can be styled in the same way.', 'eter-radio'); ?></p>
        <table class="widefat striped eter-admin-table">
            <thead><tr>
                <th><?php esc_html_e('Shortcode', 'eter-radio'); ?></th>
                <th><?php esc_html_e('Options', 'eter-radio'); ?></th>
                <th><?php esc_html_e('Example', 'eter-radio'); ?></th>
            </tr></thead>
            <tbody>
            <?php foreach (self::shortcodes() as $sc) : ?>
                <tr>
                    <td><code><?php echo esc_html($sc[0]); ?></code></td>
                    <td>
                        <?php foreach ($sc[1] as $opt) : ?>
                            <div><code><?php echo esc_html($opt[0]); ?></code> – <?php echo esc_html($opt[1]); ?></div>
                        <?php endforeach; ?>
                    </td>
                    <td><?php self::code_box($sc[2]); ?></td>
                </tr>
            <?php endforeach; ?>
            </tbody>
        </table>
        <p class="description"><?php esc_html_e('In a theme template (PHP):', 'eter-radio'); ?>
            <code>&lt;?php echo do_shortcode( '[eter_up_next count="5"]' ); ?&gt;</code></p>
        <?php
    }

    // The preset picker: a card with three colour chips, the name and a description for each look.
    private static function preset_cards($current)
    {
        echo '<div class="eter-presets" role="radiogroup">';
        foreach (Presets::all() as $slug => $p) {
            echo '<label class="eter-preset"><input type="radio" name="preset" value="' . esc_attr($slug) . '"' . checked($current, $slug, false) . '>';
            echo '<span class="eter-preset-card"><span class="eter-chips">';
            foreach ($p[2] as $colour) {
                echo '<i style="background:' . esc_attr($colour) . '"></i>';
            }
            echo '</span><strong>' . esc_html($p[0]) . '</strong><span class="eter-preset-desc">' . esc_html($p[1]) . '</span></span></label>';
        }
        echo '</div>';
    }

    // Under the CSS box: a collapsible list of examples and the collapsible list of classes and variables.
    private static function css_help()
    {
        ?>
        <details class="eter-help">
            <summary><strong><?php esc_html_e('Examples: click to open, then copy what you like', 'eter-radio'); ?></strong></summary>
            <p class="description"><?php esc_html_e('“Add to my CSS” puts the example at the end of the box above; press Save Changes to apply it. Change the values (colours, sizes, picture addresses) to what you want. A few tips:', 'eter-radio'); ?></p>
            <ul class="eter-tips">
                <li><?php esc_html_e('Most of the look is set with variables on .eter-block (they start with --eter-). Change those first; the list of variables is at the top of assets/eter-radio.css.', 'eter-radio'); ?></li>
                <li><?php esc_html_e('Set a variable on .eter-now, .eter-next, .eter-top or .eter-request to change one block only.', 'eter-radio'); ?></li>
                <li><?php esc_html_e('A @import line (Google Fonts) is placed at the start of the CSS automatically, where it has to be. Google Fonts are loaded from Google’s servers, which sends your visitors’ addresses to Google; with your own font file (@font-face) that does not happen.', 'eter-radio'); ?></li>
                <li><?php esc_html_e('Pictures: upload them in the Media Library and use their address, for example url(/wp-content/uploads/picture.jpg).', 'eter-radio'); ?></li>
            </ul>
            <?php foreach (self::examples() as $group) : ?>
                <h4><?php echo esc_html($group[0]); ?></h4>
                <?php foreach ($group[1] as $ex) : ?>
                    <div class="eter-example-wrap">
                        <div class="eter-example-title"><?php echo esc_html($ex[0]); ?></div>
                        <div class="eter-example">
                            <pre class="eter-code"><code><?php echo esc_html($ex[1]); ?></code></pre>
                            <button type="button" class="button button-small" data-eter-copy><?php esc_html_e('Copy', 'eter-radio'); ?></button>
                            <button type="button" class="button button-small" data-eter-add><?php esc_html_e('Add to my CSS', 'eter-radio'); ?></button>
                        </div>
                    </div>
                <?php endforeach; ?>
            <?php endforeach; ?>
        </details>
        <details class="eter-help">
            <summary><strong><?php esc_html_e('Classes and variables you can style', 'eter-radio'); ?></strong></summary>
            <table class="widefat striped eter-admin-table"><tbody>
                <?php foreach (self::reference() as $row) : ?>
                    <tr><th scope="row"><?php echo esc_html($row[0]); ?></th><td><code><?php echo esc_html($row[1]); ?></code></td></tr>
                <?php endforeach; ?>
            </tbody></table>
        </details>
        <?php
    }

    public static function page()
    {
        if (!current_user_can('manage_options')) {
            return;
        }
        $state = State::get();
        $set = Settings::all();
        $online = State::online($state);
        $msg = isset($_GET['eter_msg']) ? sanitize_key($_GET['eter_msg']) : '';
        ?>
        <div class="wrap">
            <h1><?php esc_html_e('Éter Radio', 'eter-radio'); ?></h1>
            <?php if ($msg === 'newkey') : ?>
                <div class="notice notice-warning"><p><?php esc_html_e('A new key was created. Paste it into Éter, otherwise Éter can no longer update the site.', 'eter-radio'); ?></p></div>
            <?php elseif ($msg === 'cleared') : ?>
                <div class="notice notice-success"><p><?php esc_html_e('Rejected and unavailable requests were cleared.', 'eter-radio'); ?></p></div>
            <?php elseif ($msg === 'wiped') : ?>
                <div class="notice notice-success"><p><?php esc_html_e('All requests were deleted and the counters are reset.', 'eter-radio'); ?></p></div>
            <?php elseif ($msg === 'saved') : ?>
                <div class="notice notice-success"><p><?php esc_html_e('Settings saved.', 'eter-radio'); ?></p></div>
            <?php endif; ?>

            <h2><?php esc_html_e('Connecting Éter', 'eter-radio'); ?></h2>
            <p><?php esc_html_e('In Éter, open Settings → Website, and enter these two values:', 'eter-radio'); ?></p>
            <table class="form-table" role="presentation">
                <tr>
                    <th scope="row"><?php esc_html_e('Website address', 'eter-radio'); ?></th>
                    <td><code><?php echo esc_html(home_url('/')); ?></code></td>
                </tr>
                <tr>
                    <th scope="row"><?php esc_html_e('Key', 'eter-radio'); ?></th>
                    <td>
                        <input type="text" class="regular-text code" readonly value="<?php echo esc_attr(Settings::key()); ?>" onfocus="this.select()">
                        <p class="description"><?php esc_html_e('Treat it like a password: with it anyone could change what the site shows.', 'eter-radio'); ?></p>
                        <?php self::form_start('newkey'); ?>
                            <?php submit_button(__('Create a new key', 'eter-radio'), 'secondary', 'submit', false); ?>
                        </form>
                    </td>
                </tr>
                <tr>
                    <th scope="row"><?php esc_html_e('Connection', 'eter-radio'); ?></th>
                    <td><?php self::connection($state, $online); ?></td>
                </tr>
            </table>

            <h2><?php esc_html_e('Blocks', 'eter-radio'); ?></h2>
            <p><?php esc_html_e('Add the Now playing, Up next, Recently played, Most played, Most requested and Song request blocks in the block editor (Widgets category). Do you not use the block editor? Use the shortcodes below.', 'eter-radio'); ?></p>
            <?php self::shortcodes_section(); ?>
            <p><a href="<?php echo esc_url(Chat_Admin::url()); ?>"><?php esc_html_e('Chat settings: opening hours, bad words, moderation and bans', 'eter-radio'); ?></a></p>

            <h2><?php esc_html_e('Settings', 'eter-radio'); ?></h2>
            <?php self::form_start('settings'); ?>
                <table class="form-table" role="presentation">
                    <tr>
                        <th scope="row"><label for="eter-language"><?php esc_html_e('Language', 'eter-radio'); ?></label></th>
                        <td>
                            <select id="eter-language" name="language">
                                <?php
                                $langs = [
                                    'en_US' => 'English',
                                    'nl_NL' => 'Nederlands',
                                    'hu_HU' => 'Magyar',
                                    'auto' => __('The site’s language', 'eter-radio'),
                                ];
                                foreach ($langs as $code => $name) {
                                    printf('<option value="%s"%s>%s</option>', esc_attr($code), selected($set['language'], $code, false), esc_html($name));
                                }
                                ?>
                            </select>
                            <p class="description"><?php esc_html_e('The language of the blocks on the site and of this page. With “The site’s language”, it follows Settings → General → Site Language (English if the plugin has no translation for it).', 'eter-radio'); ?></p>
                        </td>
                    </tr>
                    <tr>
                        <th scope="row"><label for="eter-refresh"><?php esc_html_e('Refresh the blocks every', 'eter-radio'); ?></label></th>
                        <td><input id="eter-refresh" name="refresh" type="number" min="5" max="120" value="<?php echo (int) $set['refresh']; ?>" class="small-text"> <?php esc_html_e('seconds', 'eter-radio'); ?></td>
                    </tr>
                    <tr>
                        <th scope="row"><label for="eter-offline"><?php esc_html_e('Show the station as offline after', 'eter-radio'); ?></label></th>
                        <td><input id="eter-offline" name="offline_after" type="number" min="30" max="3600" value="<?php echo (int) $set['offline_after']; ?>" class="small-text"> <?php esc_html_e('seconds without an update from Éter (requests are closed meanwhile)', 'eter-radio'); ?></td>
                    </tr>
                    <tr>
                        <th scope="row"><label for="eter-wait"><?php esc_html_e('Wait between requests', 'eter-radio'); ?></label></th>
                        <td>
                            <input id="eter-wait" name="request_wait" type="number" min="0" max="3600" value="<?php echo (int) $set['request_wait']; ?>" class="small-text"> <?php esc_html_e('seconds (0 = no limit)', 'eter-radio'); ?>
                            <p class="description"><?php esc_html_e('A visitor (by IP address) can request one song, then has to wait this long for the next one. This protects Éter from being flooded with requests.', 'eter-radio'); ?></p>
                            <p><label><input name="behind_proxy" type="checkbox" value="1"<?php echo $set['behind_proxy'] ? ' checked' : ''; ?>> <?php esc_html_e('My site is behind a proxy or CDN (read the visitor’s address from the CF-Connecting-IP or X-Forwarded-For header)', 'eter-radio'); ?></label></p>
                            <p class="description"><?php esc_html_e('Leave this off unless you use one: behind a proxy without it, all visitors share one address and wait for each other.', 'eter-radio'); ?></p>
                        </td>
                    </tr>
                    <tr>
                        <th scope="row"><?php esc_html_e('Preset', 'eter-radio'); ?></th>
                        <td>
                            <?php self::preset_cards($set['preset']); ?>
                            <p class="description"><?php esc_html_e('Pick a look to start from. Your CSS below is loaded after it, so you can still change anything. The preset files are in the presets folder of the plugin; copy one if you want to make your own.', 'eter-radio'); ?></p>
                        </td>
                    </tr>
                    <tr>
                        <th scope="row"><label for="eter-custom-css"><?php esc_html_e('Your CSS', 'eter-radio'); ?></label></th>
                        <td>
                            <textarea id="eter-custom-css" name="custom_css" rows="12" class="large-text code"><?php echo esc_textarea($set['custom_css']); ?></textarea>
                            <p class="description"><?php esc_html_e('Loaded after the stylesheet, on every page that has an Éter block, and in the block editor. Example: .eter-block { --eter-primary: #e91e63; --eter-font: Georgia, serif; }', 'eter-radio'); ?></p>
                            <?php self::css_help(); ?>
                        </td>
                    </tr>
                </table>
                <?php submit_button(); ?>
            </form>

            <h2><?php esc_html_e('Recent requests', 'eter-radio'); ?></h2>
            <?php $rows = Requests::recent(); ?>
            <?php if (!$rows) : ?>
                <p><?php esc_html_e('No requests yet.', 'eter-radio'); ?></p>
            <?php else : ?>
                <?php $labels = Requests::status_labels(); ?>
                <table class="widefat striped" style="max-width:900px">
                    <thead><tr>
                        <th><?php esc_html_e('Time', 'eter-radio'); ?></th>
                        <th><?php esc_html_e('Artist', 'eter-radio'); ?></th>
                        <th><?php esc_html_e('Title', 'eter-radio'); ?></th>
                        <th><?php esc_html_e('Status', 'eter-radio'); ?></th>
                    </tr></thead>
                    <tbody>
                    <?php foreach ($rows as $r) : ?>
                        <tr>
                            <td><?php echo esc_html(get_date_from_gmt($r['created_at'], get_option('date_format') . ' H:i')); ?></td>
                            <td><?php echo esc_html($r['artist']); ?></td>
                            <td><?php echo esc_html($r['title']); ?></td>
                            <td><?php echo esc_html(isset($labels[$r['status']]) ? $labels[$r['status']] : $r['status']); ?></td>
                        </tr>
                    <?php endforeach; ?>
                    </tbody>
                </table>
                <p class="description"><?php esc_html_e('Requests that are not rejected stay in the list: the Most requested counters are made of them.', 'eter-radio'); ?></p>
                <div class="eter-actions">
                    <?php self::form_start('clear'); ?>
                        <?php submit_button(__('Clear rejected requests', 'eter-radio'), 'secondary', 'submit', false); ?>
                    </form>
                    <?php self::form_start('wipe'); ?>
                        <?php submit_button(__('Delete all requests and reset the counters', 'eter-radio'), 'secondary', 'submit', false,
                            ['onclick' => "return confirm('" . esc_js(__('Delete all requests? This also resets the Most requested counters.', 'eter-radio')) . "');"]); ?>
                    </form>
                </div>
            <?php endif; ?>
        </div>
        <?php
    }

    private static function connection(array $state, $online)
    {
        if (empty($state['synced_at'])) {
            esc_html_e('Éter has not connected yet.', 'eter-radio');
            return;
        }
        printf(
            /* translators: 1: online/offline, 2: time ago, 3: version */
            esc_html__('%1$s – last update %2$s ago, Éter %3$s.', 'eter-radio'),
            $online ? '<strong style="color:#1a7f37">' . esc_html__('Online', 'eter-radio') . '</strong>'
                    : '<strong style="color:#b32d2e">' . esc_html__('Offline', 'eter-radio') . '</strong>',
            esc_html(human_time_diff((int) $state['synced_at'], time())),
            esc_html(isset($state['version']) ? $state['version'] : '')
        );
        $owner = State::owner_info();
        if ($owner && !empty($owner['name'])) {
            echo '<br>';
            /* translators: %s: computer name */
            printf(esc_html__('Updated by: %s', 'eter-radio'), '<strong>' . esc_html($owner['name']) . '</strong>');
        }
        foreach (State::other_instances() as $other) {
            echo '<br><strong style="color:#b32d2e">';
            /* translators: 1: computer name, 2: Éter version */
            printf(esc_html__('Another Éter is also connected to this site: %1$s (Éter %2$s). Only one of them updates the site and receives the song requests; switch off the website connection in the other one.', 'eter-radio'),
                   esc_html(!empty($other['name']) ? $other['name'] : __('unnamed computer', 'eter-radio')),
                   esc_html(isset($other['version']) ? $other['version'] : ''));
            echo '</strong>';
        }
        echo '<br>';
        $req = isset($state['requests']) ? $state['requests'] : [];
        if (empty($req['enabled'])) {
            esc_html_e('Song requests are turned off in Éter.', 'eter-radio');
        } elseif (!empty($req['open'])) {
            esc_html_e('Song requests are open now.', 'eter-radio');
        } else {
            esc_html_e('Song requests are on, but closed at this hour.', 'eter-radio');
        }
        echo ' ';
        /* translators: %d: number of tracks */
        printf(esc_html__('Requestable tracks: %d.', 'eter-radio'), Catalog::count());
    }
}
