/* Éter Radio stream info: keeps the number of listeners up to date. The markup is built by includes/class-stream-info.php
   (count_html); this builds the same. The server only answers with the numbers of the stream set in the settings. */
(function () {
    'use strict';
    var cfg = window.eterStreamInfo;
    if (!cfg) return;
    var blocks = document.querySelectorAll('.eter-streaminfo');
    if (!blocks.length) return;

    function el(tag, cls, text) {
        var e = document.createElement(tag);
        if (cls) e.className = cls;
        if (text !== undefined) e.textContent = text;
        return e;
    }
    function text(parent, s) { parent.appendChild(document.createTextNode(s)); }

    // <span now> <span number> <span label> [· bitrate] [· peak since]
    function build(box, v) {
        var wantBitrate = box.getAttribute('data-bitrate') === '1';
        var wantPeak = box.getAttribute('data-peak') === '1';
        var line = box.querySelector('.eter-si-count');
        if (!line) return;
        line.textContent = '';
        if (!v.online) {
            line.appendChild(el('span', 'eter-si-error', v.error));
            return;
        }
        line.appendChild(el('span', 'eter-si-now', v.now));
        text(line, ' ');
        line.appendChild(el('span', 'eter-si-number', v.count));
        text(line, ' ');
        line.appendChild(el('span', 'eter-si-label', v.label));
        if (wantBitrate && v.bitrate) {
            text(line, ' ');
            var b = el('span', 'eter-si-bitrate');
            text(b, '· ');
            b.appendChild(el('span', 'eter-si-bitrate-val', String(v.bitrate)));
            text(b, ' kbps');
            line.appendChild(b);
        }
        if (wantPeak && v.peak !== null && v.peak !== undefined) {
            text(line, ' ');
            var p = el('span', 'eter-si-peak');
            text(p, '· ' + v.peak_label + ' ');
            p.appendChild(el('span', 'eter-si-peak-val', v.peak));
            if (v.since) text(p, ' ' + v.since);
            line.appendChild(p);
        }
    }

    function poll() {
        if (document.hidden) return;
        fetch(cfg.rest + 'streaminfo', { credentials: 'same-origin', cache: 'no-store' })
            .then(function (r) { return r.json(); })
            .then(function (v) { [].forEach.call(blocks, function (b) { build(b, v); }); })
            .catch(function () { /* keep showing the last numbers */ });
    }
    setInterval(poll, Math.max(5000, cfg.refresh || 60000));
    document.addEventListener('visibilitychange', function () { if (!document.hidden) poll(); });
})();
