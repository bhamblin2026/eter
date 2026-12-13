/* Éter Radio chat. Asks the site every few seconds for new messages and for who is online (that call is also how the
   site knows you are still there). Everything the visitors write is put on the page as text, never as HTML.
   The markup is described in assets/eter-radio.css; the server side is includes/class-chat.php. */
(function () {
    'use strict';
    var cfg = window.eterChat;
    if (!cfg) return;
    var T = cfg.t;
    var blocks = document.querySelectorAll('.eter-block[data-eter="chat"]');
    if (!blocks.length) return;

    var TOKEN_KEY = 'eterChatToken', NAME_KEY = 'eterChatName';
    var state = { token: '', since: 0, me: null, open: true, timer: null, mode: 'loading', hiddenAt: 0, shown: {}, canModerate: false, polling: false };

    function store(k, v) {
        try { if (v === undefined) return window.localStorage.getItem(k) || ''; if (v === null) window.localStorage.removeItem(k); else window.localStorage.setItem(k, v); } catch (e) { /* storage blocked */ }
        return '';
    }
    state.token = store(TOKEN_KEY);

    function el(tag, cls, text) {
        var e = document.createElement(tag);
        if (cls) e.className = cls;
        if (text !== undefined) e.textContent = text;
        return e;
    }
    function api(path, body) {
        var headers = { 'Content-Type': 'application/json' };
        if (cfg.nonce) headers['X-WP-Nonce'] = cfg.nonce;
        return fetch(cfg.rest + path, { method: 'POST', credentials: 'same-origin', cache: 'no-store', headers: headers, body: JSON.stringify(body || {}) })
            .then(function (r) { return r.json().then(function (j) { return { ok: r.ok, j: j || {} }; }); });
    }
    function hhmm(sec) {
        var d = new Date(sec * 1000);
        return ('0' + d.getHours()).slice(-2) + ':' + ('0' + d.getMinutes()).slice(-2);
    }
    function hue(node, h) { node.style.setProperty('--eter-user-hue', String(h)); }

    // ---- One block on the page ---------------------------------------------------------------------------------------
    function View(root) {
        var v = this;
        v.root = root;
        v.q = function (s) { return root.querySelector(s); };
        v.status = v.q('.eter-chat-status');
        v.closed = v.q('.eter-chat-closed');
        v.closedText = v.q('.eter-chat-closed-text');
        v.schedule = v.q('.eter-chat-schedule');
        v.next = v.q('.eter-chat-next');
        v.hours = v.q('.eter-chat-hours');
        v.join = v.q('.eter-chat-join');
        v.room = v.q('.eter-chat-room');
        v.nameInput = v.q('.eter-chat-name-input');
        v.joinError = v.q('.eter-chat-join .eter-error');
        v.log = v.q('.eter-chat-log');
        v.form = v.q('.eter-chat-form');
        v.input = v.q('.eter-chat-input');
        v.notice = v.q('.eter-chat-notice');
        v.online = v.q('.eter-chat-online');
        v.onlineTitle = v.q('.eter-chat-online-title');
        v.users = v.q('.eter-chat-users');
        v.bar = v.q('.eter-chat-admin-bar');
        v.barState = v.q('.eter-chat-state');
        v.toggle = v.q('.eter-chat-toggle');
        v.nameInput.value = store(NAME_KEY);

        v.join.addEventListener('submit', function (e) { e.preventDefault(); doJoin(v); });
        v.form.addEventListener('submit', function (e) { e.preventDefault(); doSend(v); });
        v.toggle.addEventListener('click', function () { mod({ action: 'toggle' }); });
        v.log.addEventListener('click', function (e) {
            var b = e.target.closest ? e.target.closest('.eter-chat-delete') : null;
            if (!b) return;
            var li = b.parentNode;
            mod({ action: 'delete', message: parseInt(li.getAttribute('data-id'), 10) });
            if (li.parentNode) li.parentNode.removeChild(li);
        });
        v.users.addEventListener('click', function (e) {
            var b = e.target.closest ? e.target.closest('.eter-chat-mod') : null;
            if (!b) return;
            var action = b.getAttribute('data-action'), name = b.getAttribute('data-name');
            if (action === 'kick' && !window.confirm(T.confirmKick.replace('%s', name))) return;
            if (action === 'ban' && !window.confirm(T.confirmBan.replace('%s', name))) return;
            mod({ action: action, session: parseInt(b.getAttribute('data-id'), 10) });
        });
    }
    View.prototype.show = function (mode) {
        this.status.hidden = mode !== 'loading';
        this.closed.hidden = mode !== 'closed';
        this.join.hidden = mode !== 'join';
        this.room.hidden = mode !== 'room';
    };
    // A message in place of the chat (closed, banned …). A scheduled chat that is closed also says when it opens
    // again and shows the opening hours.
    View.prototype.say = function (text, schedule) {
        var v = this;
        v.closedText.textContent = text;
        var has = !!(schedule && (schedule.next || (schedule.hours && schedule.hours.length)));
        v.schedule.hidden = !has;
        if (has) {
            v.next.textContent = schedule.next || '';
            v.next.hidden = !schedule.next;
            v.hours.textContent = '';
            (schedule.hours || []).forEach(function (h) {
                var li = el('li', 'eter-chat-hours-row' + (h.today ? ' eter-chat-today' : ''));
                li.appendChild(el('span', 'eter-chat-hours-day', h.day));
                li.appendChild(el('span', 'eter-chat-hours-time', h.hours));
                v.hours.appendChild(li);
            });
        }
        v.show('closed');
    };
    View.prototype.setNotice = function (text) { this.notice.textContent = text || ''; };
    View.prototype.reset = function () { this.log.textContent = ''; this.users.textContent = ''; };
    View.prototype.nearBottom = function () { return this.log.scrollHeight - this.log.scrollTop - this.log.clientHeight < 50; };
    View.prototype.addMessage = function (m) {
        var li = el('li', 'eter-chat-msg' + (m.admin ? ' eter-chat-admin' : '') + (m.mine ? ' eter-chat-mine' : ''));
        li.setAttribute('data-id', m.id);
        li.appendChild(el('span', 'eter-chat-time', hhmm(m.t)));
        var who = el('span', 'eter-chat-author', m.name);
        hue(who, m.hue);
        li.appendChild(who);
        li.appendChild(el('span', 'eter-chat-text', m.text));
        if (state.canModerate) {
            var del = el('button', 'eter-chat-delete', '×');
            del.type = 'button';
            del.title = T.deleteMessage;
            del.setAttribute('aria-label', T.deleteMessage);
            li.appendChild(del);
        }
        this.log.appendChild(li);
    };
    View.prototype.removeMessages = function (ids) {
        var log = this.log;
        ids.forEach(function (id) {
            var li = log.querySelector('.eter-chat-msg[data-id="' + id + '"]');
            if (li && li.parentNode) li.parentNode.removeChild(li);
        });
    };
    View.prototype.renderUsers = function (list, count) {
        var v = this;
        if (!list) { v.online.hidden = true; return; }
        v.online.hidden = false;
        v.onlineTitle.textContent = T.online.replace('%d', count);
        v.users.textContent = '';
        list.forEach(function (u) {
            var li = el('li', 'eter-chat-user' + (u.admin ? ' eter-chat-admin' : '') + (u.muted ? ' eter-chat-muted' : '') + (u.me ? ' eter-chat-me' : ''));
            hue(li, u.hue);
            var pill = el('span', 'eter-chat-pill');
            pill.appendChild(el('span', 'eter-chat-author', u.name));
            if (u.admin) pill.appendChild(el('span', 'eter-chat-badge', T.adminBadge));
            if (u.me) pill.appendChild(el('span', 'eter-chat-self eter-muted', T.you));
            if (u.muted) pill.appendChild(el('span', 'eter-chat-badge eter-chat-silenced', T.silenced));
            li.appendChild(pill);
            if (state.canModerate && !u.admin && u.id) {
                var tools = el('span', 'eter-chat-tools');
                [[u.muted ? 'unsilence' : 'silence', u.muted ? T.unsilence : T.silence], ['kick', T.kick], ['ban', T.ban]].forEach(function (a) {
                    var b = el('button', 'eter-button eter-chat-mod', a[1]);
                    b.type = 'button';
                    b.setAttribute('data-action', a[0]);
                    b.setAttribute('data-id', u.id);
                    b.setAttribute('data-name', u.name);
                    tools.appendChild(b);
                });
                li.appendChild(tools);
            }
            v.users.appendChild(li);
        });
    };
    var views = [].map.call(blocks, function (b) { return new View(b); });
    function each(fn) { views.forEach(fn); }

    // ---- Actions -----------------------------------------------------------------------------------------------------
    function doJoin(v) {
        var name = v.nameInput.value.trim();
        v.joinError.textContent = '';
        if (!name) return;
        var btn = v.join.querySelector('button');
        btn.disabled = true;
        api('join', { name: name, old: state.token })
            .then(function (r) {
                btn.disabled = false;
                if (!r.ok) {
                    if (r.j.code === 'closed') { state.open = false; v.say(r.j.message); poll(); return; }   // the poll adds the opening hours
                    v.joinError.textContent = r.j.message || T.error;
                    return;
                }
                state.token = r.j.token;
                store(TOKEN_KEY, r.j.token);
                store(NAME_KEY, name);
                state.since = 0;
                each(function (x) { x.reset(); });
                state.shown = {};
                poll();
            })
            .catch(function () { btn.disabled = false; v.joinError.textContent = T.error; });
    }
    function doSend(v) {
        var text = v.input.value.trim();
        if (!text) return;
        var btn = v.form.querySelector('button');
        btn.disabled = true;
        v.setNotice('');
        api('send', { token: state.token, text: text })
            .then(function (r) {
                btn.disabled = false;
                if (!r.ok) { v.setNotice(r.j.message || T.error); if (r.j.code === 'removed' || r.j.code === 'muted' || r.j.code === 'closed') poll(); return; }
                v.input.value = '';
                poll();
            })
            .catch(function () { btn.disabled = false; v.setNotice(T.error); });
    }
    function mod(body) {
        api('mod', body).then(function () { poll(); }).catch(function () {});
    }

    // ---- Polling -----------------------------------------------------------------------------------------------------
    function apply(res) {
        state.open = res.open;
        state.canModerate = !!res.can_moderate;
        if (res.banned) {
            state.me = null;
            var until = res.banned_until ? T.bannedUntil.replace('%s', new Date(res.banned_until).toLocaleString()) : T.banned;
            each(function (v) { v.say(until); });
            return 'banned';
        }
        if (res.kicked) {
            state.me = null;
            each(function (v) { v.reset(); v.joinError.textContent = T.kicked; v.show('join'); });
            state.shown = {}; state.since = 0;
            return 'join';
        }
        if (!res.joined) {
            state.me = null;
            if (!res.open) { each(function (v) { v.say(res.closed_message, res.schedule); }); return 'closed'; }
            each(function (v) { v.show('join'); });
            return 'join';
        }
        state.me = res.me;
        if (!res.open && !res.can_moderate) {
            each(function (v) { v.say(res.closed_message, res.schedule); });
            state.shown = {}; state.since = 0;
            each(function (v) { v.reset(); });
            return 'closed';
        }
        each(function (v) {
            v.show('room');
            v.input.maxLength = res.max_length;
            var muted = res.me && res.me.muted > 0 && !res.me.admin;
            v.input.disabled = !!muted;
            v.form.querySelector('button').disabled = !!muted;
            v.setNotice(muted ? (res.me.muted < 7200 ? T.silencedFor.replace('%d', Math.max(1, Math.ceil(res.me.muted / 60))) : T.silencedNow) : '');
            v.bar.hidden = !res.can_moderate;
            if (res.can_moderate) {
                v.barState.textContent = res.open ? T.stateOpen : (T.stateClosed + (res.schedule && res.schedule.next ? ' ' + res.schedule.next : ''));
                v.bar.classList.toggle('eter-chat-is-open', !!res.open);
                v.toggle.textContent = res.open ? T.closeChat : T.openChat;
            }
            var stick = v.nearBottom() || !v.log.children.length;
            if (res.removed && res.removed.length) v.removeMessages(res.removed);
            (res.messages || []).forEach(function (m) {
                if (state.shown[m.id + ':' + v.root.getAttribute('data-n')]) return;
                state.shown[m.id + ':' + v.root.getAttribute('data-n')] = true;
                v.addMessage(m);
            });
            v.renderUsers(res.online, res.online_count);
            if (stick) v.log.scrollTop = v.log.scrollHeight;
        });
        (res.messages || []).forEach(function (m) { if (m.id > state.since) state.since = m.id; });
        return 'room';
    }
    function schedule(ms) {
        clearTimeout(state.timer);
        state.timer = setTimeout(poll, ms);
    }
    function poll() {
        if (state.polling) { state.again = true; return; }      // one request at a time; run again when it is done
        state.polling = true;
        clearTimeout(state.timer);
        api('poll', { token: state.token, since: state.since })
            .then(function (r) {
                state.polling = false;
                if (!r.ok) { schedule(10000); return; }
                var mode = apply(r.j);
                if (state.again) { state.again = false; poll(); return; }
                if (mode === 'banned') { schedule(60000); return; }
                schedule(document.hidden ? 15000 : Math.max(2, cfg.interval || 4) * 1000);
            })
            .catch(function () { state.polling = false; state.again = false; schedule(10000); });
    }

    [].forEach.call(blocks, function (b, i) { b.setAttribute('data-n', i); });
    document.addEventListener('visibilitychange', function () {
        if (document.hidden) { state.hiddenAt = Date.now(); return; }
        if (state.hiddenAt && Date.now() - state.hiddenAt > 60000) {      // away for a while: start again from the history
            state.since = 0; state.shown = {};
            each(function (v) { v.reset(); });
        }
        poll();
    });
    poll();
})();
