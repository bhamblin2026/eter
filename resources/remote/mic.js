// Éter remote microphone: this phone or laptop becomes a microphone of the studio. The page is served by Éter over HTTPS
// (browsers give the microphone only there). The device key and the pairing are the same as on the control page.
// Audio goes up in small POST requests (mono, 48 kHz, 16 bit, 20 ms units); the program and the state come back in one
// long response. Protocol: docs/remote-control.md. All HTML is built with textContent.
'use strict';

(() => {
  const EN = {
    title: 'Éter Microphone', connected: 'connected', connecting: 'connecting…', offline: 'no connection', delay: (s) => `delay ${s} s`,
    old: 'This browser is too old for the remote microphone. Use a current Safari, Chrome, Edge or Firefox.',
    pairTitle: 'Pair this device', pairHelp: 'In Éter: Settings → Remote microphone → Pair a new device. Type the code shown there.',
    code: 'Pairing code', devName: 'Name of this device', pair: 'Pair', badCode: 'The code has 16 characters (for example ABCD-EFGH-JKMN-PQRS).',
    sending: 'Sending…', check: 'Check number', checkHelp: 'If Éter shows exactly the same number, approve it there. If it differs, do not.',
    badReply: 'The answer did not come from Éter. Do not go on, tell the studio.', rejectedPair: 'The pairing was rejected or has expired. Ask for a new code.', pairFailed: 'Pairing failed: ',
    startTitle: 'Speak on air from this device', startHelp: 'The studio decides when you can be heard.', start: 'Turn on the microphone',
    denied: 'The browser did not allow the microphone. Allow it in the site settings, then try again.', noMic: 'No microphone was found.',
    testTitle: 'Try the microphone before you ask to go on air', mic: 'Microphone', level: 'Speech level',
    lvOk: 'The level is good, keep this distance.', lvLow: 'Too quiet: come closer or speak up.', lvHigh: 'Too loud: move back a little.', lvNone: 'Say a few words.',
    before: 'Before you start', head: 'Use headphones, otherwise the loudspeaker gets back into the microphone.', stay: 'Keep this page open. When the screen is locked, the phone mutes the microphone.',
    ask: 'Ask to go on air', askNote: 'The studio sees the request and opens the microphone.', self: 'Go on air', selfNote: 'This device may open its microphone without the studio.',
    selfOff: 'Remote live is off in the studio, so the studio has to open the microphone.',
    rejected: 'The studio did not accept the request.', waiting: 'Waiting for the studio', waitingNote: 'The request was sent. You are not on air yet.', withdraw: 'Withdraw the request',
    ready: 'You are ready', readyNote: 'The studio has accepted. Your microphone is not on air yet.', now: 'Now playing', nothing: 'Nothing is playing', end: 'Ends in', next: 'Next', fix: 'Next fixed point',
    prog: 'Program in the headphones', on: 'on', off: 'off', progNote: 'Your own voice is not in it, so you do not hear yourself with an echo.',
    air: 'ON AIR', under: 'Under your voice', mute: 'Mute', unmute: 'Muted. Tap to speak', done: 'I have finished', awake: 'The screen stays on while you are on air.',
    lost: 'The connection was lost. Trying again…', replaced: 'The studio closed the connection.', again: 'Connect again', forget: 'Forget this device', forgetAsk: 'Forget this device? It has to be paired again.',
  };
  const HU = {
    title: 'Éter Mikrofon', connected: 'kapcsolódva', connecting: 'kapcsolódás…', offline: 'nincs kapcsolat', delay: (s) => `késés ${s} mp`,
    old: 'Ez a böngésző túl régi a távoli mikrofonhoz. Használj friss Safarit, Chrome-ot, Edge-et vagy Firefoxot.',
    pairTitle: 'Az eszköz párosítása', pairHelp: 'Az Éterben: Beállítások → Távoli mikrofon → Új eszköz párosítása. Írd be az ott látható kódot.',
    code: 'Párosító kód', devName: 'Az eszköz neve', pair: 'Párosítás', badCode: 'A kód 16 karakter (például ABCD-EFGH-JKMN-PQRS).',
    sending: 'Küldés…', check: 'Ellenőrző szám', checkHelp: 'Ha az Éterben is pontosan ez látszik, ott hagyd jóvá. Ha eltér, ne engedélyezd.',
    badReply: 'A válasz nem az Étertől jött. Ne folytasd, szólj a stúdiónak.', rejectedPair: 'A párosítást elutasították vagy lejárt. Kérj új kódot.', pairFailed: 'A párosítás nem sikerült: ',
    startTitle: 'Beszélj adásba erről az eszközről', startHelp: 'A stúdió dönti el, mikor hallatszol.', start: 'Mikrofon bekapcsolása',
    denied: 'A böngésző nem engedte a mikrofont. Engedélyezd a webhely beállításainál, és próbáld újra.', noMic: 'Nem található mikrofon.',
    testTitle: 'Próbáld ki a mikrofont, mielőtt adásba kérsz', mic: 'Mikrofon', level: 'Beszédszint',
    lvOk: 'Jó a szint, tartsd ezt a távolságot.', lvLow: 'Túl halk: menj közelebb, vagy beszélj hangosabban.', lvHigh: 'Túl hangos: menj kicsit távolabb.', lvNone: 'Mondj néhány szót.',
    before: 'Mielőtt elkezded', head: 'Használj fülhallgatót, különben a telefon hangszórója visszakerül a mikrofonba.', stay: 'Hagyd nyitva ezt az oldalt. Lezárt képernyőnél a telefon elnémítja a mikrofont.',
    ask: 'Adásba kérek', askNote: 'A stúdió látja a kérést, és ő nyitja meg a mikrofont.', self: 'Adásba kapcsolok', selfNote: 'Ez az eszköz a stúdió nélkül is megnyithatja a mikrofonját.',
    selfOff: 'A stúdióban a Távoli élő ki van kapcsolva, ezért a mikrofont a stúdió nyitja meg.',
    rejected: 'A stúdió most nem fogadta el a kérést.', waiting: 'Várakozás a stúdióra', waitingNote: 'A kérés elment. Még nem vagy adásban.', withdraw: 'Kérés visszavonása',
    ready: 'Készen állsz', readyNote: 'A stúdió engedélyezett. A mikrofonod még nem hallatszik.', now: 'Most szól', nothing: 'Nem szól semmi', end: 'Vége', next: 'Utána', fix: 'Következő fix',
    prog: 'Adás a fülhallgatóban', on: 'be', off: 'ki', progNote: 'A saját hangod nincs benne, így nem hallod visszhangosan magad.',
    air: 'ADÁSBAN', under: 'Alatta szól', mute: 'Némítás', unmute: 'Némítva. Koppints, ha beszélsz', done: 'Befejeztem', awake: 'A képernyő adás közben nem alszik el.',
    lost: 'Megszakadt a kapcsolat. Újrapróbálkozás…', replaced: 'A stúdió bontotta a kapcsolatot.', again: 'Újra csatlakozom', forget: 'Eszköz elfelejtése', forgetAsk: 'Elfelejtsem ezt az eszközt? Utána újra párosítani kell.',
  };
  const DE = {
    title: 'Éter Mikrofon', connected: 'verbunden', connecting: 'verbinden…', offline: 'keine Verbindung', delay: (s) => `Verzögerung ${s} s`,
    old: 'Dieser Browser ist zu alt für das Fernmikrofon. Verwende ein aktuelles Safari, Chrome, Edge oder Firefox.',
    pairTitle: 'Dieses Gerät koppeln', pairHelp: 'In Éter: Einstellungen → Fernmikrofon → Neues Gerät koppeln. Gib den dort angezeigten Code ein.',
    code: 'Kopplungscode', devName: 'Name dieses Geräts', pair: 'Koppeln', badCode: 'Der Code hat 16 Zeichen (zum Beispiel ABCD-EFGH-JKMN-PQRS).',
    sending: 'Senden…', check: 'Prüfnummer', checkHelp: 'Wenn Éter genau dieselbe Nummer zeigt, dort bestätigen. Wenn sie abweicht, nicht.',
    badReply: 'Die Antwort kam nicht von Éter. Nicht fortfahren, dem Studio Bescheid geben.', rejectedPair: 'Die Kopplung wurde abgelehnt oder ist abgelaufen. Neuen Code anfordern.', pairFailed: 'Kopplung fehlgeschlagen: ',
    startTitle: 'Von diesem Gerät auf Sendung sprechen', startHelp: 'Das Studio entscheidet, wann du zu hören bist.', start: 'Mikrofon einschalten',
    denied: 'Der Browser hat das Mikrofon nicht erlaubt. Erlaube es in den Website-Einstellungen und versuche es erneut.', noMic: 'Kein Mikrofon gefunden.',
    testTitle: 'Teste das Mikrofon, bevor du auf Sendung gehst', mic: 'Mikrofon', level: 'Sprachpegel',
    lvOk: 'Der Pegel ist gut, halte diesen Abstand.', lvLow: 'Zu leise: näher heran oder lauter sprechen.', lvHigh: 'Zu laut: etwas Abstand nehmen.', lvNone: 'Sprich ein paar Worte.',
    before: 'Bevor du beginnst', head: 'Verwende Kopfhörer, sonst gelangt der Lautsprecher zurück ins Mikrofon.', stay: 'Lass diese Seite offen. Bei gesperrtem Bildschirm schaltet das Telefon das Mikrofon stumm.',
    ask: 'Auf Sendung bitten', askNote: 'Das Studio sieht die Anfrage und öffnet das Mikrofon.', self: 'Auf Sendung gehen', selfNote: 'Dieses Gerät darf sein Mikrofon auch ohne das Studio öffnen.',
    selfOff: 'Fern-Live ist im Studio aus, deshalb muss das Studio das Mikrofon öffnen.',
    rejected: 'Das Studio hat die Anfrage nicht angenommen.', waiting: 'Warten auf das Studio', waitingNote: 'Die Anfrage wurde gesendet. Du bist noch nicht auf Sendung.', withdraw: 'Anfrage zurückziehen',
    ready: 'Du bist bereit', readyNote: 'Das Studio hat zugestimmt. Dein Mikrofon ist noch nicht auf Sendung.', now: 'Jetzt läuft', nothing: 'Es läuft nichts', end: 'Endet in', next: 'Danach', fix: 'Nächster Fixpunkt',
    prog: 'Programm im Kopfhörer', on: 'an', off: 'aus', progNote: 'Deine eigene Stimme ist nicht dabei, du hörst dich also nicht mit Echo.',
    air: 'AUF SENDUNG', under: 'Unter deiner Stimme', mute: 'Stumm', unmute: 'Stumm. Tippen zum Sprechen', done: 'Ich bin fertig', awake: 'Der Bildschirm bleibt während der Sendung an.',
    lost: 'Verbindung verloren. Neuer Versuch…', replaced: 'Das Studio hat die Verbindung getrennt.', again: 'Neu verbinden', forget: 'Gerät vergessen', forgetAsk: 'Dieses Gerät vergessen? Es muss dann neu gekoppelt werden.',
  };
  const NL = {
    title: 'Éter Microfoon', connected: 'verbonden', connecting: 'verbinden…', offline: 'geen verbinding', delay: (s) => `vertraging ${s} s`,
    old: 'Deze browser is te oud voor de microfoon op afstand. Gebruik een recente Safari, Chrome, Edge of Firefox.',
    pairTitle: 'Dit apparaat koppelen', pairHelp: 'In Éter: Instellingen → Microfoon op afstand → Nieuw apparaat koppelen. Typ de code die daar staat.',
    code: 'Koppelcode', devName: 'Naam van dit apparaat', pair: 'Koppelen', badCode: 'De code heeft 16 tekens (bijvoorbeeld ABCD-EFGH-JKMN-PQRS).',
    sending: 'Verzenden…', check: 'Controlenummer', checkHelp: 'Toont Éter precies hetzelfde nummer, keur het daar dan goed. Wijkt het af, doe het dan niet.',
    badReply: 'Het antwoord kwam niet van Éter. Ga niet verder en waarschuw de studio.', rejectedPair: 'De koppeling is geweigerd of verlopen. Vraag een nieuwe code.', pairFailed: 'Koppelen mislukt: ',
    startTitle: 'Spreek in de uitzending vanaf dit apparaat', startHelp: 'De studio bepaalt wanneer je te horen bent.', start: 'Microfoon aanzetten',
    denied: 'De browser heeft de microfoon niet toegestaan. Sta hem toe bij de site-instellingen en probeer opnieuw.', noMic: 'Geen microfoon gevonden.',
    testTitle: 'Test de microfoon voordat je de uitzending in wilt', mic: 'Microfoon', level: 'Spraakniveau',
    lvOk: 'Het niveau is goed, houd deze afstand.', lvLow: 'Te zacht: kom dichterbij of spreek harder.', lvHigh: 'Te hard: neem iets afstand.', lvNone: 'Zeg een paar woorden.',
    before: 'Voordat je begint', head: 'Gebruik een koptelefoon, anders komt de luidspreker terug in de microfoon.', stay: 'Houd deze pagina open. Bij een vergrendeld scherm dempt de telefoon de microfoon.',
    ask: 'Vraag om de uitzending', askNote: 'De studio ziet het verzoek en opent de microfoon.', self: 'De uitzending in', selfNote: 'Dit apparaat mag de microfoon ook zonder de studio openen.',
    selfOff: 'Live op afstand staat uit in de studio, dus de studio moet de microfoon openen.',
    rejected: 'De studio heeft het verzoek niet aangenomen.', waiting: 'Wachten op de studio', waitingNote: 'Het verzoek is verstuurd. Je bent nog niet in de uitzending.', withdraw: 'Verzoek intrekken',
    ready: 'Je bent klaar', readyNote: 'De studio is akkoord. Je microfoon is nog niet te horen.', now: 'Nu te horen', nothing: 'Er speelt niets', end: 'Eindigt over', next: 'Daarna', fix: 'Volgend vast punt',
    prog: 'Programma in de koptelefoon', on: 'aan', off: 'uit', progNote: 'Je eigen stem zit er niet in, dus je hoort jezelf niet met echo.',
    air: 'ON AIR', under: 'Onder je stem', mute: 'Dempen', unmute: 'Gedempt. Tik om te spreken', done: 'Ik ben klaar', awake: 'Het scherm blijft aan tijdens de uitzending.',
    lost: 'Verbinding verbroken. Opnieuw proberen…', replaced: 'De studio heeft de verbinding verbroken.', again: 'Opnieuw verbinden', forget: 'Dit apparaat vergeten', forgetAsk: 'Dit apparaat vergeten? Het moet dan opnieuw worden gekoppeld.',
  };
  const FR = {
    title: 'Éter Micro', connected: 'connecté', connecting: 'connexion…', offline: 'pas de connexion', delay: (s) => `retard ${s} s`,
    old: 'Ce navigateur est trop ancien pour le micro à distance. Utilisez une version récente de Safari, Chrome, Edge ou Firefox.',
    pairTitle: 'Associer cet appareil', pairHelp: 'Dans Éter : Réglages → Micro à distance → Associer un nouvel appareil. Saisissez le code affiché.',
    code: 'Code d’association', devName: 'Nom de cet appareil', pair: 'Associer', badCode: 'Le code comporte 16 caractères (par exemple ABCD-EFGH-JKMN-PQRS).',
    sending: 'Envoi…', check: 'Nombre de contrôle', checkHelp: 'Si Éter affiche exactement le même nombre, approuvez-le là-bas. S’il est différent, ne le faites pas.',
    badReply: 'La réponse ne vient pas d’Éter. N’allez pas plus loin, prévenez le studio.', rejectedPair: 'L’association a été refusée ou a expiré. Demandez un nouveau code.', pairFailed: 'Échec de l’association : ',
    startTitle: 'Parlez à l’antenne depuis cet appareil', startHelp: 'Le studio décide quand on vous entend.', start: 'Activer le micro',
    denied: 'Le navigateur n’a pas autorisé le micro. Autorisez-le dans les réglages du site, puis réessayez.', noMic: 'Aucun micro trouvé.',
    testTitle: 'Essayez le micro avant de demander l’antenne', mic: 'Micro', level: 'Niveau de la voix',
    lvOk: 'Le niveau est bon, gardez cette distance.', lvLow: 'Trop faible : approchez-vous ou parlez plus fort.', lvHigh: 'Trop fort : reculez un peu.', lvNone: 'Dites quelques mots.',
    before: 'Avant de commencer', head: 'Utilisez un casque, sinon le haut-parleur revient dans le micro.', stay: 'Laissez cette page ouverte. Écran verrouillé, le téléphone coupe le micro.',
    ask: 'Demander l’antenne', askNote: 'Le studio voit la demande et ouvre le micro.', self: 'Passer à l’antenne', selfNote: 'Cet appareil peut ouvrir son micro sans le studio.',
    selfOff: 'Le Direct à distance est désactivé au studio, c’est donc le studio qui doit ouvrir le micro.',
    rejected: 'Le studio n’a pas accepté la demande.', waiting: 'En attente du studio', waitingNote: 'La demande est envoyée. Vous n’êtes pas encore à l’antenne.', withdraw: 'Retirer la demande',
    ready: 'Vous êtes prêt', readyNote: 'Le studio a accepté. Votre micro n’est pas encore à l’antenne.', now: 'En cours', nothing: 'Rien n’est en lecture', end: 'Fin dans', next: 'Suivant', fix: 'Prochain point fixe',
    prog: 'Programme dans le casque', on: 'oui', off: 'non', progNote: 'Votre propre voix n’y est pas, vous ne vous entendez donc pas en écho.',
    air: 'À L’ANTENNE', under: 'Sous votre voix', mute: 'Couper', unmute: 'Coupé. Touchez pour parler', done: 'J’ai terminé', awake: 'L’écran reste allumé pendant que vous êtes à l’antenne.',
    lost: 'Connexion perdue. Nouvel essai…', replaced: 'Le studio a fermé la connexion.', again: 'Se reconnecter', forget: 'Oublier cet appareil', forgetAsk: 'Oublier cet appareil ? Il faudra l’associer à nouveau.',
  };
  const lang = (navigator.language || '').toLowerCase().slice(0, 2);
  const L = { hu: HU, de: DE, nl: NL, fr: FR }[lang] || EN;
  document.documentElement.lang = L === EN ? 'en' : lang;
  document.title = L.title;

  // ---- Helpers ----------------------------------------------------------------------------------------------------

  const app = document.getElementById('app');
  const enc = new TextEncoder(), dec = new TextDecoder();
  const C = window.EterCrypto;
  function el(tag, attrs, ...children) {
    const e = document.createElement(tag);
    for (const [k, v] of Object.entries(attrs || {})) {
      if (v === undefined || v === null || v === false) continue;
      if (k === 'class') e.className = v;
      else if (k.startsWith('on')) e.addEventListener(k.slice(2), v);
      else if (k === 'text') e.textContent = v;
      else e.setAttribute(k, v === true ? '' : String(v));
    }
    for (const c of children.flat()) if (c !== null && c !== undefined && c !== false) e.append(c instanceof Node ? c : String(c));
    return e;
  }
  const b64u = (buf) => btoa(String.fromCharCode(...new Uint8Array(buf))).replace(/\+/g, '-').replace(/\//g, '_').replace(/=+$/, '');
  const unb64u = (s) => Uint8Array.from(atob(s.replace(/-/g, '+').replace(/_/g, '/') + '==='.slice((s.length + 3) % 4)), (c) => c.charCodeAt(0));
  const hex = (buf) => Array.from(new Uint8Array(buf), (b) => b.toString(16).padStart(2, '0')).join('');
  const sha256 = (t) => C.sha256(typeof t === 'string' ? enc.encode(t) : t);
  const hmac = (secret, text) => b64u(C.hmacSha256(enc.encode(secret), enc.encode(text)));
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const fmt = (ms) => { const s = Math.max(0, Math.round(ms / 1000)); return `${Math.floor(s / 60)}:${String(s % 60).padStart(2, '0')}`; };
  function verify(sig, msg, pub) { try { return C.verify(unb64u(sig), enc.encode(msg), pub); } catch (e) { return false; } }

  function db() {
    return new Promise((resolve, reject) => {
      const r = indexedDB.open('eter-remote', 1);
      r.onupgradeneeded = () => r.result.createObjectStore('kv');
      r.onsuccess = () => resolve(r.result);
      r.onerror = () => reject(r.error);
    });
  }
  async function kv(mode, fn) {
    const d = await db();
    return new Promise((resolve, reject) => {
      const tx = d.transaction('kv', mode);
      const req = fn(tx.objectStore('kv'));
      tx.oncomplete = () => resolve(req && req.result);
      tx.onerror = () => reject(tx.error);
    });
  }
  const kvGet = (k) => kv('readonly', (s) => s.get(k));
  const kvPut = (k, v) => kv('readwrite', (s) => s.put(v, k));
  const kvDel = (k) => kv('readwrite', (s) => s.delete(k));

  async function api(path, opts) {
    const r = await fetch('/api/' + path, Object.assign({ cache: 'no-store', credentials: 'omit', redirect: 'error' }, opts || {}));
    let data = null;
    try { data = await r.json(); } catch (e) { /* not JSON */ }
    if (!r.ok) throw Object.assign(new Error((data && (data.message || data.error)) || `HTTP ${r.status}`), { status: r.status, data });
    return data;
  }
  const post = (path, body) => api(path, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) });

  // ---- State ------------------------------------------------------------------------------------------------------

  const S = { dev: null, offset: 0, sid: '', ctx: null, node: null, gain: null, src: null, stream: null, micId: '', mics: [], seq: 0, queue: [], inflight: 0, rtt: 0,
    muted: false, prog: true, vol: 0.8, st: null, stAt: 0, conn: 'connecting', error: '', peak: 0, hold: 0, holdAt: 0, wake: null, run: 0, view: '' };
  try { S.prog = localStorage.getItem('eter-mic-prog') !== '0'; S.vol = Math.min(1, Math.max(0, parseFloat(localStorage.getItem('eter-mic-vol') || '0.8'))); } catch (e) { /* storage is off */ }
  const keep = (k, v) => { try { localStorage.setItem(k, v); } catch (e) { /* storage is off */ } };
  let ui = {};

  function page(cls, ...children) {
    document.body.className = cls;
    ui.conn = el('span', { role: 'status' });
    app.replaceChildren(el('main', { class: 'page' }, el('div', { class: 'top' }, el('strong', { text: L.title }), ui.conn), children));
  }

  // ---- Pairing ----------------------------------------------------------------------------------------------------

  function showPairing(message) {
    S.view = 'pair';
    const code = el('input', { type: 'text', id: 'code', autocomplete: 'off', autocapitalize: 'characters', spellcheck: 'false', maxlength: '24', placeholder: 'ABCD-EFGH-JKMN-PQRS' });
    const name = el('input', { type: 'text', id: 'name', maxlength: '60' });
    const status = el('p', { class: 'note', role: 'status', text: message || '' });
    const btn = el('button', { class: 'primary', type: 'submit', text: L.pair });
    // The QR code of Éter carries the code after the # sign (it is not sent to any server).
    const given = decodeURIComponent(location.hash.slice(1)).toUpperCase().replace(/[^0-9A-Z]/g, '');
    if (given.length === 16) { code.value = given.match(/.{4}/g).join('-'); history.replaceState(null, '', location.pathname); }
    page('', el('h1', { text: L.pairTitle }), el('p', { class: 'note', text: L.pairHelp }),
      el('form', { onsubmit: (e) => { e.preventDefault(); pair(code.value, name.value.trim(), status, btn); } },
        el('label', { for: 'code', text: L.code }), code, el('label', { for: 'name', text: L.devName }), name, btn, status));
  }

  async function pair(raw, name, status, btn) {
    const code = raw.toUpperCase().replace(/[^0-9A-Z]/g, '');
    if (code.length !== 16) { status.textContent = L.badCode; return; }
    if (!name) name = /iPhone|iPad|Android/.exec(navigator.userAgent)?.[0] || navigator.platform || 'Browser';
    const slot = code.slice(0, 4), secret = code.slice(4);
    btn.disabled = true;
    status.textContent = L.sending;
    try {
      const keys = C.keygen(), pub = b64u(keys.publicKey);
      const mac = hmac(secret, `ETR1 pair-dev\n${slot}\n${pub}\n${name}`);
      const reply = await post('pair', { slot, name, pub, mac });
      if (hmac(secret, `ETR1 pair-eter\n${slot}\n${reply.pub}\n${pub}`) !== reply.mac) { status.textContent = L.badReply; return; }
      const b = sha256(`ETR1 check\n${reply.pub}\n${pub}`);
      const n = String((((b[0] << 24) >>> 0) + (b[1] << 16) + (b[2] << 8) + b[3]) % 1000000000).padStart(9, '0');
      status.replaceChildren(`${L.check}: `, el('span', { class: 'check', text: `${n.slice(0, 3)} ${n.slice(3, 6)} ${n.slice(6)}` }), el('br'), L.checkHelp);
      for (;;) {
        await sleep(1000);
        const st = await api(`pair-status?slot=${slot}&mac=${encodeURIComponent(mac)}`);
        if (st.state === 'rejected' || st.state === 'expired') { status.textContent = L.rejectedPair; btn.disabled = false; return; }
        if (st.state === 'approved') {
          await kvPut('device', { sk: keys.secretKey, pub, id: hex(sha256(unb64u(pub))).slice(0, 12), epub: reply.pub, name, seq: 0 });
          return boot();
        }
      }
    } catch (e) {
      status.textContent = L.pairFailed + e.message;
      btn.disabled = false;
    }
  }

  // ---- Microphone -------------------------------------------------------------------------------------------------

  function showStart(message) {
    S.view = 'start';
    const btn = el('button', { class: 'primary', text: L.start, onclick: async () => {
      btn.disabled = true;
      try { await openAudio(); } catch (e) {
        showStart(e && (e.name === 'NotFoundError' || e.name === 'OverconstrainedError') ? L.noMic : e && e.name === 'NotAllowedError' ? L.denied : `${L.denied} (${e && e.message})`);
        return;
      }
      S.conn = 'connecting';
      render();
      connect();
    } });
    page('', el('h1', { text: L.startTitle }), el('p', { class: 'note', text: L.startHelp }), message ? el('div', { class: 'card err', role: 'alert', text: message }) : null,
      el('div', { class: 'grow' }), btn, forgetButton());
  }

  const forgetButton = () => el('button', { class: 'toggle', text: L.forget, onclick: async () => { if (confirm(L.forgetAsk)) { await kvDel('device'); location.reload(); } } });

  async function openMic(id) {
    // The phone's own echo and noise processing is off: it would cut into the speech; Éter levels the voice itself.
    const audio = { channelCount: 1, echoCancellation: false, noiseSuppression: false, autoGainControl: false };
    if (id) audio.deviceId = { exact: id };
    const stream = await navigator.mediaDevices.getUserMedia({ audio, video: false });
    if (S.src) S.src.disconnect();
    if (S.stream) S.stream.getTracks().forEach((t) => t.stop());
    S.stream = stream;
    S.src = S.ctx.createMediaStreamSource(stream);
    S.src.connect(S.node);
    S.micId = stream.getAudioTracks()[0].getSettings().deviceId || id || '';
    S.mics = (await navigator.mediaDevices.enumerateDevices()).filter((d) => d.kind === 'audioinput');
  }

  async function openAudio() {
    const AC = window.AudioContext || window.webkitAudioContext;
    if (!S.ctx) {
      S.ctx = new AC({ latencyHint: 'interactive' });
      await S.ctx.audioWorklet.addModule('/mic-worklet.js');
      S.node = new AudioWorkletNode(S.ctx, 'eter-mic', { numberOfInputs: 1, numberOfOutputs: 1, outputChannelCount: [2] });
      S.gain = S.ctx.createGain();
      S.gain.gain.value = S.prog ? S.vol : 0;
      S.node.connect(S.gain).connect(S.ctx.destination);
      S.node.port.onmessage = (e) => onBlock(e.data);
    }
    await S.ctx.resume();
    await openMic(S.micId);
    awake();
  }

  async function awake() {
    try { if (navigator.wakeLock && !S.wake) { S.wake = await navigator.wakeLock.request('screen'); S.wake.addEventListener('release', () => { S.wake = null; }); } } catch (e) { /* not allowed now */ }
  }
  document.addEventListener('visibilitychange', () => { if (!document.hidden && S.ctx) { S.ctx.resume(); awake(); } });

  // ---- Up: 20 ms blocks, collected into one request; at most three requests at a time ---------------------------------

  function onBlock(m) {
    S.peak = Math.max(m.peak, S.peak * 0.8);
    if (m.peak >= S.hold || Date.now() - S.holdAt > 1500) { S.hold = m.peak; S.holdAt = Date.now(); }
    if (!S.sid) return;
    S.queue.push(m.pcm);
    S.seq++;
    if (S.queue.length > 50) S.queue.shift();           // a second behind: the oldest is lost, Éter fills it with silence
    pump();
  }

  function pump() {
    if (!S.sid || S.inflight >= 3 || !S.queue.length || (S.inflight && S.queue.length < 2)) return;
    const blocks = S.queue.splice(0, 30), first = S.seq - S.queue.length - blocks.length;
    const body = new Uint8Array(8 + blocks.length * 1920), v = new DataView(body.buffer);
    v.setUint32(0, first >>> 0, true);
    v.setUint8(4, (S.muted ? 1 : 0) | (S.prog ? 2 : 0));
    v.setUint16(6, Math.min(65535, Math.round(S.rtt)), true);
    if (!S.muted) blocks.forEach((b, i) => body.set(new Uint8Array(b), 8 + i * 1920));
    const sid = S.sid, t0 = performance.now();
    S.inflight++;
    fetch('/api/mic/up', { method: 'POST', cache: 'no-store', credentials: 'omit', headers: { 'X-Eter-Mic': sid, 'Content-Type': 'application/octet-stream' }, body })
      .then((r) => { if (!r.ok) throw new Error(String(r.status)); return r.arrayBuffer(); })
      .then(() => { const d = performance.now() - t0; S.rtt = S.rtt ? S.rtt * 0.9 + d * 0.1 : d; })
      .catch(() => { /* the long response notices the lost connection */ })
      .finally(() => { S.inflight--; pump(); });
  }

  // ---- Down: the program and the state ----------------------------------------------------------------------------

  async function openSession() {
    const nonce = hex(crypto.getRandomValues(new Uint8Array(16)));
    const ts = Date.now() + S.offset;
    const sig = b64u(C.sign(enc.encode(`ETR1 mic\n${S.dev.id}\n${ts}\n${nonce}`), S.dev.sk));
    const r = await post('mic/open', { dev: S.dev.id, ts, nonce, sig });
    if (!verify(r.sig, `ETR1 micopen\n${nonce}\n${r.sid}`, unb64u(S.dev.epub))) throw new Error(L.badReply);
    return r.sid;
  }

  async function connect() {
    const run = ++S.run;
    let tries = 0;
    while (run === S.run) {
      try {
        const sid = await openSession();
        if (run !== S.run) return;
        S.queue = [];
        S.sid = sid;
        S.error = '';
        tries = 0;
        await listen(sid, run);                         // returns when the studio closed the session
        S.sid = '';
        if (run !== S.run) return;
        S.st = null;
        S.conn = 'closed';
        render();
        return;
      } catch (e) {
        S.sid = '';
        if (run !== S.run) return;
        S.st = null;
        const code = e.data && e.data.error;
        if (code === 'clock' && tries < 3) { tries++; S.offset = e.data.now - Date.now(); continue; }
        if (code === 'device') { S.error = e.message; S.conn = 'closed'; render(); return; }
        if (code === 'right' || code === 'full') S.error = e.message;
        S.conn = 'offline';
        render();
        await sleep(Math.min(5000, 500 * ++tries));
      }
    }
  }

  async function listen(sid, run) {
    const ctl = new AbortController();
    const r = await fetch('/api/mic/down', { cache: 'no-store', credentials: 'omit', headers: { 'X-Eter-Mic': sid }, signal: ctl.signal });
    if (!r.ok) throw new Error(`HTTP ${r.status}`);
    const reader = r.body.getReader();
    let buf = new Uint8Array(0), last = Date.now(), bye = false;
    const watch = setInterval(() => { if (Date.now() - last > 4000) ctl.abort(); }, 500);     // the state comes every quarter of a second
    try {
      for (;;) {
        const { value, done } = await reader.read();
        if (run !== S.run || (done && bye)) return;
        if (done) throw new Error('lost');                // ended without a goodbye: connect again
        last = Date.now();
        const join = new Uint8Array(buf.length + value.length);
        join.set(buf); join.set(value, buf.length);
        buf = join;
        let at = 0;
        while (buf.length - at >= 5) {
          const len = new DataView(buf.buffer, buf.byteOffset + at + 1, 4).getUint32(0, true);
          if (buf.length - at - 5 < len) break;
          const body = buf.slice(at + 5, at + 5 + len);
          if (buf[at] === 1) { if (S.prog && S.node) S.node.port.postMessage(body.buffer, [body.buffer]); }
          else if (buf[at] === 2) { S.st = JSON.parse(dec.decode(body)); S.stAt = Date.now(); S.conn = 'ok'; if (S.st.st !== 'air') S.muted = false; render(); }
          else if (buf[at] === 3) bye = true;
          at += 5 + len;
        }
        buf = buf.slice(at);
      }
    } finally {
      clearInterval(watch);
    }
  }

  const control = (op) => fetch('/api/mic/ctl', { method: 'POST', cache: 'no-store', credentials: 'omit', headers: { 'X-Eter-Mic': S.sid, 'Content-Type': 'text/plain' }, body: op }).catch(() => {});

  // Opening the own microphone is a signed command, like the live commands of the control page.
  async function selfAir(on) {
    const seq = Math.max((S.dev.seq || 0) + 1, Date.now());
    S.dev.seq = seq;
    await kvPut('device', S.dev);
    const payload = JSON.stringify({ v: 1, dev: S.dev.id, seq, ts: Date.now() + S.offset, cmd: 'micair', args: { on } });
    try {
      const r = await post('cmd', { payload, sig: b64u(C.sign(enc.encode('ETR1 cmd\n' + payload), S.dev.sk)) });
      S.error = r.ok === false ? r.msg : '';
    } catch (e) { S.error = e.message; }
    S.view = '';
    render();
  }

  window.addEventListener('pagehide', () => { if (S.sid) fetch('/api/mic/ctl', { method: 'POST', keepalive: true, headers: { 'X-Eter-Mic': S.sid }, body: 'bye' }).catch(() => {}); });

  // ---- The page ----------------------------------------------------------------------------------------------------

  const meter = () => { ui.bar = el('div'); return el('div', { class: 'meter', role: 'meter', 'aria-label': L.level, 'aria-valuemin': '0', 'aria-valuemax': '100' }, ui.bar); };

  function progCard() {
    ui.progBtn = el('button', { class: 'toggle', 'aria-pressed': String(S.prog), text: S.prog ? L.on : L.off, onclick: () => {
      S.prog = !S.prog;
      keep('eter-mic-prog', S.prog ? '1' : '0');
      S.gain.gain.value = S.prog ? S.vol : 0;
      if (!S.prog) S.node.port.postMessage('clear');
      ui.progBtn.textContent = S.prog ? L.on : L.off;
      ui.progBtn.setAttribute('aria-pressed', String(S.prog));
    } });
    return el('div', { class: 'card' }, el('div', { class: 'row' }, el('strong', { text: L.prog }), ui.progBtn),
      el('input', { type: 'range', min: '0', max: '100', value: String(Math.round(S.vol * 100)), 'aria-label': L.prog, oninput: (e) => { S.vol = e.target.value / 100; keep('eter-mic-vol', S.vol); if (S.prog) S.gain.gain.value = S.vol; } }),
      el('p', { class: 'note', text: L.progNote }));
  }

  function nowCard() {
    ui.nowT = el('div', { class: 'title' }); ui.end = el('span', { class: 'big' }); ui.next = el('b');
    return el('div', { class: 'card' }, el('span', { class: 'note', text: L.now }), ui.nowT, el('div', { class: 'row' }, el('span', { class: 'note', text: L.end }), ui.end),
      el('div', { class: 'row' }, el('span', { class: 'note', text: L.next }), ui.next));
  }

  function build(view) {
    ui = {};
    const st = S.st || {};
    if (view === 'closed') {
      page('', el('h1', { text: S.error ? L.offline : L.replaced }), S.error ? el('div', { class: 'card err', text: S.error }) : null, el('div', { class: 'grow' }),
        el('button', { class: 'primary', text: L.again, onclick: () => { S.conn = 'connecting'; S.view = ''; render(); connect(); } }), forgetButton());
    } else if (view === 'air') {
      ui.time = el('span'); ui.under = el('b'); ui.fix = el('b');
      ui.muteBtn = el('button', { class: 'mute', onclick: () => { S.muted = !S.muted; tick(); } });
      page('air', el('h1', { class: 'live' }, L.air, ui.time), el('label', { text: L.level }), meter(),
        el('div', { class: 'card' }, el('div', { class: 'row' }, el('span', { text: L.under }), ui.under), ui.fixRow = el('div', { class: 'row' }, el('span', { text: L.fix }), ui.fix)),
        el('div', { class: 'grow' }), ui.muteBtn, el('button', { class: 'done', text: L.done, onclick: () => control('finish') }), el('p', { class: 'note', text: L.awake }));
    } else if (view === 'allowed' || view === 'requested') {
      const ok = view === 'allowed';
      page('', el('div', { class: `card ${ok ? 'ready' : 'wait'}`, role: 'status' }, el('h1', { text: ok ? L.ready : L.waiting }), el('p', { text: ok ? L.readyNote : L.waitingNote })),
        nowCard(), st.program ? progCard() : null, el('div', { class: 'grow' }), el('label', { text: L.level }), meter(),
        ok && st.self ? el('button', { class: 'primary', text: L.self, onclick: () => selfAir(true) }) : null,
        S.error ? el('div', { class: 'card err', role: 'alert', text: S.error }) : null,
        el('button', { text: L.withdraw, onclick: () => control('withdraw') }));
    } else {
      const off = view === 'offline';
      ui.hint = el('p', { class: 'ok' });
      const sel = el('select', { id: 'mic', onchange: async (e) => { try { await openMic(e.target.value); } catch (err) { /* the old one stays */ } } },
        ...S.mics.map((d, i) => el('option', { value: d.deviceId, selected: d.deviceId === S.micId, text: d.label || `${L.mic} ${i + 1}` })));
      page('', off ? el('div', { class: 'card err', role: 'alert', text: S.error || L.lost }) : null, el('h1', { text: L.testTitle }),
        st.rejected ? el('div', { class: 'card err', role: 'alert', text: L.rejected }) : null, !off && S.error ? el('div', { class: 'card err', role: 'alert', text: S.error }) : null,
        el('div', { class: 'card' }, el('label', { for: 'mic', text: L.mic }), sel, el('label', { text: L.level }), meter(), ui.hint),
        el('strong', { text: L.before }), el('p', { class: 'note', text: L.head }), el('p', { class: 'note', text: L.stay }), el('div', { class: 'grow' }),
        st.self ? el('button', { class: 'primary', text: L.self, onclick: () => selfAir(true) }) : null,
        el('button', { class: st.self ? '' : 'primary', text: L.ask, disabled: view !== 'testing', onclick: () => { S.error = ''; control('request'); } }),
        el('p', { class: 'note', text: st.self ? L.selfNote : st.selfRight ? L.selfOff : L.askNote }));
    }
  }

  function render() {
    if (S.view === 'pair' || S.view === 'start') { if (!S.ctx || S.view === 'pair') return; }
    const st = S.st;
    const view = S.conn === 'closed' ? 'closed' : S.conn !== 'ok' || !st ? (S.conn === 'offline' ? 'offline' : 'connecting') : st.st;
    // Rebuilt only when something structural changed, so that a button does not disappear under the finger.
    const key = [view, st && st.self, st && st.selfRight, st && st.rejected, st && st.program, S.error, S.mics.length].join('|');
    if (key !== S.view) { S.view = key; build(view); }
    tick();
  }

  function tick() {
    if (!ui.conn || S.view === 'pair' || S.view === 'start') return;
    const st = S.st || {};
    ui.conn.textContent = '● ' + (S.conn === 'ok' ? (st.st === 'air' ? L.delay(((st.delay || 0) / 1000).toFixed(2).replace('.', L === EN ? '.' : ',')) : L.connected) : S.conn === 'connecting' ? L.connecting : L.offline);
    ui.conn.className = S.conn === 'ok' ? 'ok' : 'bad';
    const db = 20 * Math.log10(Math.max(1e-5, S.peak));
    if (ui.bar) {
      const p = S.muted ? 0 : Math.max(0, Math.min(100, (db + 50) * 2));
      ui.bar.style.width = `${p}%`;
      ui.bar.parentNode.setAttribute('aria-valuenow', String(Math.round(p)));
    }
    if (ui.hint) {
      const h = 20 * Math.log10(Math.max(1e-5, S.hold));
      const [t, c] = h < -45 ? [L.lvNone, 'note'] : h < -28 ? [L.lvLow, 'bad'] : h > -1.5 ? [L.lvHigh, 'bad'] : [L.lvOk, 'ok'];
      if (ui.hint.textContent !== t) { ui.hint.textContent = t; ui.hint.className = c; }
    }
    const gone = Date.now() - S.stAt;
    if (ui.nowT) {
      ui.nowT.textContent = st.now || L.nothing;
      ui.end.textContent = st.now && st.endMs >= 0 ? '−' + fmt(st.endMs - gone) : '–';
      ui.next.textContent = st.next || '–';
    }
    if (ui.time) {
      ui.time.textContent = fmt((st.airMs || 0) + gone);
      ui.under.textContent = st.now || L.nothing;
      ui.fixRow.hidden = !st.fix;
      if (st.fix) ui.fix.textContent = `${st.fix} −${fmt(st.fixMs - gone)}`;
      ui.muteBtn.textContent = S.muted ? L.unmute : L.mute;
      ui.muteBtn.classList.toggle('on', S.muted);
      ui.muteBtn.setAttribute('aria-pressed', String(S.muted));
    }
  }
  setInterval(tick, 100);

  async function boot() {
    if (!window.isSecureContext || !navigator.mediaDevices || !window.AudioWorkletNode || !window.indexedDB || !C) { page('', el('div', { class: 'card err', text: L.old })); return; }
    const dev = await kvGet('device').catch(() => null);
    if (!dev || !(dev.sk instanceof Uint8Array)) return showPairing();
    S.dev = dev;
    showStart();
  }
  boot();
})();
