// Éter távvezérlés – the control page, served by Éter itself. Every command is signed with this browser's own Ed25519
// key (created here at pairing, kept in this browser's IndexedDB); every state is checked against the Éter key pinned at
// pairing. Plain HTTP pages have no WebCrypto, so the signatures and hashes come from eter-crypto.js (noble-ed25519 and
// noble-hashes). The page builds all of its HTML with textContent, never from received markup.
// Protocol: docs/remote-control.md.
'use strict';

(() => {
  const HU = {
    title: 'Éter távvezérlés',
    noCrypto: 'Ez a böngésző túl régi a vezérlőoldalhoz (IndexedDB és biztonságos véletlenszám kell). Használj friss Chrome-ot, Edge-et, Firefoxot vagy Safarit.',
    pairTitle: 'Ez a böngésző még nincs párosítva.',
    pairHelp: 'Az Éterben: Beállítások → Távoli vezérlés → Új eszköz párosítása. Írd be az ott látható kódot.',
    code: 'Párosító kód', deviceName: 'Az eszköz neve', pair: 'Párosítás',
    keyNote: 'A böngésző itt hoz létre egy saját kulcsot, amely nem hagyja el ezt a böngészőt. Másik böngészőben vagy privát ablakban újra párosítani kell.',
    badCode: 'A kód 16 karakter (például ABCD-EFGH-JKMN-PQRS).',
    sending: 'Küldés…', waitEter: 'Várakozás az Éterre…',
    checkTitle: 'Ellenőrző szám', checkHelp: 'Ha az Éterben is pontosan ez látszik, ott hagyd jóvá. Ha eltér, ne engedélyezd, és szólj a rendszergazdának.',
    badReply: 'A válasz nem az Étertől jött (a kód nem egyezik). Ne folytasd, szólj a rendszergazdának.',
    rejected: 'A párosítást elutasították vagy lejárt. Kérj új kódot.', pairFailed: 'A párosítás nem sikerült: ',
    connOk: (s) => `Kapcsolat rendben · az Éter ${s} mp-e jelentkezett`, connStale: 'Nincs friss adat az Étertől',
    connBad: 'Hibás vagy hamis állapot – a vezérlés tiltva', connNone: 'Nincs kapcsolat',
    clock: (s) => `A gép órája ${s} mp-cel eltér az Éterétől – a parancsok elutasítódhatnak`,
    lock: 'Zárolás', unlock: 'Feloldás', locked: 'Zárolva: a gombok nem működnek, amíg fel nem oldod.',
    forget: 'Eszköz elfelejtése', forgetAsk: 'Elfelejtsem ezt az eszközt? Utána újra párosítani kell.',
    onAir: 'ADÁSBAN', idle: 'Nem szól semmi', next: 'Következő', auto: (on) => `Automata: ${on ? 'be' : 'ki'}`,
    stop: 'Megállítás…', stopAsk: 'Minden lejátszó leáll, az adásban csend lesz (a stúdióban 5 mp-ig még visszavonható). Biztosan?',
    stopYes: 'Igen, megállítom', cancel: 'Mégse', mixOut: 'Mix out', upNext: 'Következik',
    liveOff: 'A stúdióban a „Távoli élő” ki van kapcsolva: élő parancs most nem megy.',
    liveOffHint: 'A Következő, az automata, a cartwall és a megállítás most nem használható: a stúdióban, az Éter állapotsorában a „Távoli élő: KI” gombbal lehet bekapcsolni (az Éter minden indulásakor kikapcsol).',
    noRight: 'Ehhez az eszköznek nincs joga.',
    playlist: 'Playlist', waiting: (n, t) => `${n} vár · ${t}`, plHelp: 'húzással rendezhető · Ctrl/Shift + kattintás: több sor · Delete: törlés',
    selected: (n) => `${n} kijelölve`, toNext: 'Következőnek', toEnd: 'A végére', remove: 'Törlés', undo: 'Visszavonás',
    cmds: 'PARANCSOK', sent: 'elküldve…', got: 'az Éter megkapta', done: 'végrehajtva', refused: 'elutasítva: ', failed: 'nem ment el: ',
    library: 'HANGTÁR', search: 'Keresés a hangtárban', searching: 'Keresés…', noHit: 'Nincs találat', addEnd: '+ Végére',
    cartwall: 'CARTWALL', played: 'lement', playing: 'ADÁSBAN', cued: 'kész', skipped: 'kihagyva', fixed: 'fix',
    rights: { view: 'Nézés', playlist: 'Playlist', live: 'Élő vezérlés', stop: 'Megállítás' },
    remaining: 'HÁTRA', mode: 'ÜZEMMÓD', modeAuto: 'Automata', modeAssist: 'Élő asszisztált', modeManual: 'Manuális',
    cmdNames: { next: 'Következő', auto: 'Automata', stop: 'Megállítás', cart: 'Cartwall', add: 'Hozzáadás', move: 'Áthelyezés', remove: 'Törlés', undo: 'Visszavonás', search: 'Keresés' },
  };
  const EN = Object.assign({}, HU, {
    title: 'Éter remote control',
    noCrypto: 'This browser is too old for the control page (it needs IndexedDB and secure random numbers). Use a current Chrome, Edge, Firefox or Safari.',
    pairTitle: 'This browser is not paired yet.',
    pairHelp: 'In Éter: Settings → Remote control → Pair a new device. Type the code shown there.',
    code: 'Pairing code', deviceName: 'Name of this device', pair: 'Pair',
    keyNote: 'The browser creates its own key here, and the key never leaves this browser. Another browser or a private window needs pairing again.',
    badCode: 'The code has 16 characters (for example ABCD-EFGH-JKMN-PQRS).',
    sending: 'Sending…', waitEter: 'Waiting for Éter…',
    checkTitle: 'Check number', checkHelp: 'If Éter shows exactly the same, approve it there. If it differs, do not approve, and tell your administrator.',
    badReply: 'The answer did not come from Éter (the code does not match). Stop and tell your administrator.',
    rejected: 'The pairing was rejected or expired. Ask for a new code.', pairFailed: 'Pairing failed: ',
    connOk: (s) => `Connected · Éter reported ${s} s ago`, connStale: 'No fresh data from Éter',
    connBad: 'Invalid or forged state – controls disabled', connNone: 'No connection',
    clock: (s) => `This computer's clock is ${s} s off from Éter's – commands may be refused`,
    lock: 'Lock', unlock: 'Unlock', locked: 'Locked: the buttons do nothing until you unlock.',
    forget: 'Forget this device', forgetAsk: 'Forget this device? It will have to be paired again.',
    onAir: 'ON AIR', idle: 'Nothing is playing', next: 'Next', auto: (on) => `Auto: ${on ? 'on' : 'off'}`,
    stop: 'Stop…', stopAsk: 'Every player stops and there will be silence on air (the studio can still cancel it for 5 s). Are you sure?',
    stopYes: 'Yes, stop', cancel: 'Cancel', mixOut: 'Mix out', upNext: 'Up next',
    liveOff: 'Remote live is off in the studio: live commands do not work now.',
    liveOffHint: 'Next, auto, the cartwall and stop are not available now: turn them on in the studio with the “Remote live: OFF” button in Éter\'s status bar (it is switched off every time Éter starts).',
    noRight: 'This device has no right for this.',
    playlist: 'Playlist', waiting: (n, t) => `${n} waiting · ${t}`, plHelp: 'drag to reorder · Ctrl/Shift + click: several rows · Delete: remove',
    selected: (n) => `${n} selected`, toNext: 'Play next', toEnd: 'To the end', remove: 'Remove', undo: 'Undo',
    cmds: 'COMMANDS', sent: 'sent…', got: 'Éter received it', done: 'done', refused: 'refused: ', failed: 'not sent: ',
    library: 'LIBRARY', search: 'Search the library', searching: 'Searching…', noHit: 'No results', addEnd: '+ To the end',
    cartwall: 'CARTWALL', played: 'played', playing: 'ON AIR', cued: 'ready', skipped: 'skipped', fixed: 'fixed',
    rights: { view: 'View', playlist: 'Playlist', live: 'Live control', stop: 'Stop' },
    remaining: 'REMAINING', mode: 'MODE', modeAuto: 'Auto', modeAssist: 'Live Assist', modeManual: 'Manual',
    cmdNames: { next: 'Next', auto: 'Auto', stop: 'Stop', cart: 'Cartwall', add: 'Add', move: 'Move', remove: 'Remove', undo: 'Undo', search: 'Search' },
  });
  const DE = Object.assign({}, EN, {
    title: 'Éter Fernsteuerung',
    noCrypto: 'Dieser Browser ist zu alt für die Steuerseite (er braucht IndexedDB und sichere Zufallszahlen). Verwende einen aktuellen Chrome, Edge, Firefox oder Safari.',
    pairTitle: 'Dieser Browser ist noch nicht gekoppelt.',
    pairHelp: 'In Éter: Einstellungen → Fernsteuerung → Ein neues Gerät koppeln. Gib den dort angezeigten Code ein.',
    code: 'Kopplungscode', deviceName: 'Name dieses Geräts', pair: 'Koppeln',
    keyNote: 'Der Browser erzeugt hier einen eigenen Schlüssel, der diesen Browser nie verlässt. Ein anderer Browser oder ein privates Fenster muss neu gekoppelt werden.',
    badCode: 'Der Code hat 16 Zeichen (zum Beispiel ABCD-EFGH-JKMN-PQRS).',
    sending: 'Sende…', waitEter: 'Warte auf Éter…',
    checkTitle: 'Prüfzahl', checkHelp: 'Zeigt Éter genau dasselbe, gib es dort frei. Weicht es ab, gib es nicht frei und informiere deinen Administrator.',
    badReply: 'Die Antwort kam nicht von Éter (der Code stimmt nicht). Brich ab und informiere deinen Administrator.',
    rejected: 'Die Kopplung wurde abgelehnt oder ist abgelaufen. Fordere einen neuen Code an.', pairFailed: 'Kopplung fehlgeschlagen: ',
    connOk: (s) => `Verbunden · Éter hat sich vor ${s} s gemeldet`, connStale: 'Keine aktuellen Daten von Éter',
    connBad: 'Ungültiger oder gefälschter Zustand – Steuerung gesperrt', connNone: 'Keine Verbindung',
    clock: (s) => `Die Uhr dieses Computers weicht um ${s} s von der von Éter ab – Befehle können abgelehnt werden`,
    lock: 'Sperren', unlock: 'Entsperren', locked: 'Gesperrt: die Tasten tun nichts, bis du entsperrst.',
    forget: 'Dieses Gerät vergessen', forgetAsk: 'Dieses Gerät vergessen? Es muss dann neu gekoppelt werden.',
    onAir: 'ON AIR', idle: 'Es läuft nichts', next: 'Weiter', auto: (on) => `Automatik: ${on ? 'an' : 'aus'}`,
    stop: 'Stopp…', stopAsk: 'Alle Player stoppen und auf Sendung ist Stille (das Studio kann es noch 5 s lang abbrechen). Bist du sicher?',
    stopYes: 'Ja, stoppen', cancel: 'Abbrechen', mixOut: 'Mix out', upNext: 'Als Nächstes',
    liveOff: 'Fern-Live ist im Studio aus: Live-Befehle funktionieren jetzt nicht.',
    liveOffHint: 'Weiter, Automatik, Cartwall und Stopp sind jetzt nicht verfügbar: schalte sie im Studio mit der Taste „Fern-Live: AUS“ in der Statusleiste von Éter ein (sie wird bei jedem Start von Éter ausgeschaltet).',
    noRight: 'Dieses Gerät hat dafür keine Berechtigung.',
    playlist: 'Playlist', waiting: (n, t) => `${n} wartend · ${t}`, plHelp: 'zum Umsortieren ziehen · Strg/Umschalt + Klick: mehrere Zeilen · Entf: entfernen',
    selected: (n) => `${n} ausgewählt`, toNext: 'Als nächstes', toEnd: 'Ans Ende', remove: 'Entfernen', undo: 'Rückgängig',
    cmds: 'BEFEHLE', sent: 'gesendet…', got: 'Éter hat ihn erhalten', done: 'ausgeführt', refused: 'abgelehnt: ', failed: 'nicht gesendet: ',
    library: 'BIBLIOTHEK', search: 'In der Bibliothek suchen', searching: 'Suche…', noHit: 'Keine Treffer', addEnd: '+ Ans Ende',
    cartwall: 'CARTWALL', played: 'gespielt', playing: 'ON AIR', cued: 'bereit', skipped: 'übersprungen', fixed: 'fest',
    rights: { view: 'Ansehen', playlist: 'Playlist', live: 'Live-Steuerung', stop: 'Stopp' },
    remaining: 'VERBLEIBEND', mode: 'MODUS', modeAuto: 'Auto', modeAssist: 'Live-Assist', modeManual: 'Manuell',
    cmdNames: { next: 'Weiter', auto: 'Automatik', stop: 'Stopp', cart: 'Cartwall', add: 'Hinzufügen', move: 'Verschieben', remove: 'Entfernen', undo: 'Rückgängig', search: 'Suche' },
  });
  const NL = Object.assign({}, EN, {
    title: 'Éter bediening op afstand',
    noCrypto: 'Deze browser is te oud voor de bedieningspagina (er is IndexedDB en een veilige toevalsgenerator nodig). Gebruik een recente Chrome, Edge, Firefox of Safari.',
    pairTitle: 'Deze browser is nog niet gekoppeld.',
    pairHelp: 'In Éter: Instellingen → Bediening op afstand → Een nieuw apparaat koppelen. Typ de code die daar staat.',
    code: 'Koppelcode', deviceName: 'Naam van dit apparaat', pair: 'Koppelen',
    keyNote: 'De browser maakt hier een eigen sleutel, die deze browser nooit verlaat. Een andere browser of een privévenster moet opnieuw worden gekoppeld.',
    badCode: 'De code heeft 16 tekens (bijvoorbeeld ABCD-EFGH-JKMN-PQRS).',
    sending: 'Verzenden…', waitEter: 'Wachten op Éter…',
    checkTitle: 'Controlegetal', checkHelp: 'Als Éter precies hetzelfde toont, keur het daar goed. Wijkt het af, keur het dan niet goed en waarschuw je beheerder.',
    badReply: 'Het antwoord kwam niet van Éter (de code klopt niet). Stop en waarschuw je beheerder.',
    rejected: 'Het koppelen is geweigerd of verlopen. Vraag een nieuwe code aan.', pairFailed: 'Koppelen mislukt: ',
    connOk: (s) => `Verbonden · Éter meldde zich ${s} s geleden`, connStale: 'Geen recente gegevens van Éter',
    connBad: 'Ongeldige of vervalste toestand – bediening uitgeschakeld', connNone: 'Geen verbinding',
    clock: (s) => `De klok van deze computer wijkt ${s} s af van die van Éter – opdrachten kunnen worden geweigerd`,
    lock: 'Vergrendelen', unlock: 'Ontgrendelen', locked: 'Vergrendeld: de knoppen doen niets tot je ontgrendelt.',
    forget: 'Dit apparaat vergeten', forgetAsk: 'Dit apparaat vergeten? Het moet dan opnieuw worden gekoppeld.',
    onAir: 'ON AIR', idle: 'Er speelt niets', next: 'Volgende', auto: (on) => `Automaat: ${on ? 'aan' : 'uit'}`,
    stop: 'Stop…', stopAsk: 'Alle spelers stoppen en er is stilte in de uitzending (de studio kan het nog 5 s annuleren). Weet je het zeker?',
    stopYes: 'Ja, stoppen', cancel: 'Annuleren', mixOut: 'Mix out', upNext: 'Hierna',
    liveOff: 'Live op afstand staat uit in de studio: liveopdrachten werken nu niet.',
    liveOffHint: 'Volgende, automaat, de cartwall en stop zijn nu niet beschikbaar: zet ze in de studio aan met de knop “Live op afstand: UIT” in de statusbalk van Éter (hij gaat bij elke start van Éter uit).',
    noRight: 'Dit apparaat heeft hiervoor geen recht.',
    playlist: 'Playlist', waiting: (n, t) => `${n} wachtend · ${t}`, plHelp: 'slepen om te ordenen · Ctrl/Shift + klik: meerdere rijen · Delete: verwijderen',
    selected: (n) => `${n} geselecteerd`, toNext: 'Als volgende', toEnd: 'Naar het einde', remove: 'Verwijderen', undo: 'Ongedaan maken',
    cmds: 'OPDRACHTEN', sent: 'verzonden…', got: 'Éter heeft het ontvangen', done: 'uitgevoerd', refused: 'geweigerd: ', failed: 'niet verzonden: ',
    library: 'BIBLIOTHEEK', search: 'Zoeken in de bibliotheek', searching: 'Zoeken…', noHit: 'Geen resultaten', addEnd: '+ Naar het einde',
    cartwall: 'CARTWALL', played: 'gespeeld', playing: 'ON AIR', cued: 'klaar', skipped: 'overgeslagen', fixed: 'vast',
    rights: { view: 'Bekijken', playlist: 'Playlist', live: 'Livebesturing', stop: 'Stop' },
    remaining: 'RESTEREND', mode: 'MODUS', modeAuto: 'Auto', modeAssist: 'Live Assist', modeManual: 'Handmatig',
    cmdNames: { next: 'Volgende', auto: 'Automaat', stop: 'Stop', cart: 'Cartwall', add: 'Toevoegen', move: 'Verplaatsen', remove: 'Verwijderen', undo: 'Ongedaan maken', search: 'Zoeken' },
  });
  const LANGS = { hu: HU, en: EN, de: DE, nl: NL };
  const langCode = (navigator.language || '').toLowerCase().slice(0, 2);
  const L = LANGS[langCode] || EN;
  document.documentElement.lang = LANGS[langCode] ? langCode : 'en';
  document.title = L.title;

  const ALPHABET = '23456789ABCDEFGHJKMNPQRSTUVWXYZ';
  const enc = new TextEncoder();
  const app = document.getElementById('app');

  // ---- Small helpers --------------------------------------------------------------------------------------------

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
  const C = window.EterCrypto;
  const sha256 = (data) => C.sha256(typeof data === 'string' ? enc.encode(data) : data);
  const hmac = (secret, text) => b64u(C.hmacSha256(enc.encode(secret), enc.encode(text)));
  const sign = (text) => b64u(C.sign(enc.encode(text), S.dev.sk));
  function safeVerify(sig, msg, pub) {
    try { return sig.length === 64 && C.verify(sig, msg, pub); } catch (e) { return false; }
  }
  function same(a, b) {   // comparison without an early exit
    if (a.length !== b.length) return false;
    let d = 0;
    for (let i = 0; i < a.length; i++) d |= a.charCodeAt(i) ^ b.charCodeAt(i);
    return d === 0;
  }
  const fmt = (ms) => {
    const s = Math.max(0, Math.round(ms / 1000));
    return `${Math.floor(s / 60)}:${String(s % 60).padStart(2, '0')}`;
  };
  const clock = (d) => [d.getHours(), d.getMinutes(), d.getSeconds()].map((n) => String(n).padStart(2, '0')).join(':');

  // ---- Key storage (IndexedDB) -----------------------------------------------------------------------------------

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
      tx.oncomplete = () => { d.close(); resolve(req && req.result); };
      tx.onabort = () => { d.close(); reject(tx.error); };
    });
  }
  const kvGet = (k) => kv('readonly', (s) => s.get(k));
  const kvPut = (k, v) => kv('readwrite', (s) => s.put(v, k));
  const kvDel = (k) => kv('readwrite', (s) => s.delete(k));

  // ---- Talking to the relay --------------------------------------------------------------------------------------

  async function api(path, opts = {}) {
    const timeout = opts.signal ? null : new AbortController();
    const timer = timeout && setTimeout(() => timeout.abort(), 5000);
    try {
      const r = await fetch('/api/' + path, { cache: 'no-store', credentials: 'omit', redirect: 'error',
        ...opts, signal: opts.signal || timeout.signal });
      let data = null;
      try { data = await r.json(); } catch (e) { /* not JSON */ }
      if (!r.ok) {
        const error = new Error((data && (data.message || data.error)) || `HTTP ${r.status}`);
        error.terminal = r.status === 403 && data && data.error === 'device';
        throw error;
      }
      return data;
    } finally {
      if (timer) clearTimeout(timer);
    }
  }
  const post = (path, body) => api(path, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) });

  // ---- Pairing ---------------------------------------------------------------------------------------------------

  function checkNumber(buf) {
    const b = new Uint8Array(buf);
    const n = ((b[0] << 24) >>> 0) + (b[1] << 16) + (b[2] << 8) + b[3];
    const s = String(n % 1000000000).padStart(9, '0');
    return `${s.slice(0, 3)} ${s.slice(3, 6)} ${s.slice(6)}`;
  }

  function showPairing(message) {
    const codeIn = el('input', { id: 'code', autocomplete: 'off', spellcheck: 'false', maxlength: '24', placeholder: 'ABCD-EFGH-JKMN-PQRS' });
    const nameIn = el('input', { id: 'devname', maxlength: '60', value: '' });
    const status = el('p', { class: 'note', role: 'status', text: message || '' });
    const btn = el('button', { class: 'primary', type: 'submit', text: L.pair });
    const form = el('form', { class: 'pair', onsubmit: (e) => { e.preventDefault(); startPairing(codeIn.value, nameIn.value.trim(), status, btn); } },
      el('h1', { text: L.title }),
      el('p', { text: L.pairTitle + ' ' + L.pairHelp }),
      el('label', { for: 'code', text: L.code }), codeIn,
      el('label', { for: 'devname', text: L.deviceName }), nameIn,
      btn, status, el('p', { class: 'small', text: L.keyNote }));
    app.replaceChildren(el('main', { class: 'center' }, form));
    codeIn.focus();
  }

  async function startPairing(raw, name, status, btn) {
    const code = raw.toUpperCase().replace(/[^0-9A-Z]/g, '');
    if (code.length !== 16 || [...code].some((c) => !ALPHABET.includes(c))) { status.textContent = L.badCode; return; }
    if (!name) name = navigator.platform ? `Böngésző (${navigator.platform})` : 'Böngésző';
    const slot = code.slice(0, 4), secret = code.slice(4);
    btn.disabled = true;
    status.textContent = L.sending;
    try {
      const keys = C.keygen();
      const pub = b64u(keys.publicKey);
      const mac = hmac(secret, `ETR1 pair-dev\n${slot}\n${pub}\n${name}`);
      // Éter answers at once with its key and a proof that it knows the code too.
      const reply = await post('pair', { slot, name, pub, mac });
      const want = hmac(secret, `ETR1 pair-eter\n${slot}\n${reply.pub}\n${pub}`);
      if (typeof reply.pub !== 'string' || typeof reply.mac !== 'string' || !same(want, reply.mac)) { status.textContent = L.badReply; return; }
      const num = checkNumber(sha256(`ETR1 check\n${reply.pub}\n${pub}`));
      status.replaceChildren(el('strong', { text: `${L.checkTitle}: ` }), el('span', { class: 'check', text: num }), el('br'), L.checkHelp);
      for (;;) {
        await new Promise((r) => setTimeout(r, 1000));
        const st = await api(`pair-status?slot=${slot}&mac=${encodeURIComponent(mac)}`);
        if (st.state === 'rejected' || st.state === 'expired') { status.textContent = L.rejected; btn.disabled = false; return; }
        if (st.state === 'approved') {
          const id = hex(sha256(unb64u(pub))).slice(0, 12);
          await kvPut('device', { sk: keys.secretKey, pub, id, epub: reply.pub, name, seq: 0 });
          start();
          return;
        }
      }
    } catch (e) {
      status.textContent = L.pairFailed + e.message;
      btn.disabled = false;
    }
  }

  // ---- The control page ------------------------------------------------------------------------------------------

  const S = { dev: null, ekey: null, state: null, gotAt: 0, phase: 'disconnected', error: '', sampledAt: 0, follow: true, seenDeck: null, cmdSeq: 0, sending: false,
    pending: [], sel: new Set(), anchor: null, locked: false, confirmStop: false, searchId: '', searchQ: '', wall: null, drag: null };
  const ui = {};
  const work = { date: '', hour: '', target: '', base: '', history: null, reply: null, request: null };
  const V = langCode === 'hu' ? {
    workspace: 'Műsorterv', date: 'Dátum', hour: 'Óra', schedule: 'Óra megtekintése', history: 'Verziók',
    compare: 'Összevetés', preview: 'Javítási előnézet', current: 'Aktuális lista', target: 'Célverzió', base: 'Viszonyítás',
    restore: 'Verzió visszaállítása', apply: 'Javítás alkalmazása', empty: 'Nincs megjeleníthető adat',
    added: 'Hozzáadva', removed: 'Eltávolítva', moved: 'Áthelyezve', modified: 'Módosítva', pinned: 'Védett verzió',
    deficit: 'Szabad idő / túllógás', warning: 'Fix időpont ütközése', safe: 'Az alkalmazás előnézete',
    review: 'Készíts új előnézetet', estimate: 'Becsült műsoridő', visible: 'Megjelenített sorok',
    reports: 'Adásnapló egyeztetése', confirm: 'Jóváhagyod ezt a módosítást?', generated: 'Generált óra', dense: 'Túl sok időablak',
    unsafe: 'A határidő vagy az ismétlési távolság sérülhet', unavailable: 'Nincs jóváhagyható javaslat',
  } : {
    workspace: 'Scheduler', date: 'Date', hour: 'Hour', schedule: 'View schedule', history: 'Revision history',
    compare: 'Compare', preview: 'Correction preview', current: 'Current playlist', target: 'Target revision', base: 'Compare from',
    restore: 'Restore revision', apply: 'Apply correction', empty: 'No results',
    added: 'Added', removed: 'Removed', moved: 'Moved', modified: 'Modified', pinned: 'Pinned',
    deficit: 'Free time / overrun', warning: 'Fixed marker conflict', safe: 'Proposed changes',
    review: 'Request a fresh preview', estimate: 'Estimated content time', visible: 'Rows shown',
    reports: 'As-played report', confirm: 'Approve these changes?', generated: 'Generated hour', dense: 'Too many fixed windows',
    unsafe: 'The proposal may miss a deadline or break separation rules', unavailable: 'No changes eligible for approval',
  };
  const connection = window.EterRemoteConnection.create(readState, stateChanged);
  const W = langCode === 'hu' ? {
    connecting: 'Kapcsolódás', reconnecting: 'Újracsatlakozás', unknown: 'Az eredmény nem ismert', sync: 'Utolsó ellenőrzött frissítés',
      engineering: 'Műszaki állapot', uptime: 'Az alkalmazás futásideje', playback: 'Helyi lejátszás', active: 'Lejátszás', idle: 'Készenlét',
      encoders: 'Enkóderkapcsolatok', reception: 'Nyilvános vétel', unverified: 'Nem igazolt', conflicts: 'Közelgő időzítési ütközések',
      recovery: 'Helyreállítási várakozás', yes: 'Aktív', no: 'Inaktív', ownership: 'Adástulajdon', unavailable: 'Ismeretlen', retry: 'Újrapróbálás', revoke: 'Eszköz visszavonása',
  } : {
    connecting: 'Connecting', reconnecting: 'Reconnecting', unknown: 'Outcome unknown', sync: 'Last verified sync',
    engineering: 'Engineering', uptime: 'Application uptime', playback: 'Local playback', active: 'Playing', idle: 'Idle',
    encoders: 'Encoder connections', reception: 'Public reception', unverified: 'Unverified', conflicts: 'Upcoming marker conflicts',
    recovery: 'Recovery hold', yes: 'Active', no: 'Inactive', ownership: 'Broadcast ownership', unavailable: 'Unknown', retry: 'Retry connection', revoke: 'Revoke device',
  };

  const T = langCode === 'hu' ? {
    studio: 'Adásvezérlés', log: 'Adásnapló', player: 'Lejátszó', standby: 'Készenlét', elapsed: 'ELTELT',
    duration: 'HOSSZ', transition: 'Átmenet', marker: 'Fix esemény', variance: 'Időeltérés', protected: 'Védett',
    signal: 'Sztereó lejátszószint', waveform: 'Hullámforma', current: 'Ugrás az aktuális sorra', hour: 'Óra kiválasztása',
    follow: 'Lejátszás követése', park: 'Parkolás', restore: 'Visszaállítás', parked: 'Parkolva',
    device: 'Eszköz', paused: 'Szünet', noSlot: 'Üres', timing: 'Óra eltérése', issue: 'Adás előtti ellenőrzés',
    changed: 'A lejátszási lista megváltozott. Válaszd ki újra a sorokat.', stationKey: 'Stúdió-gyorsbillentyű',
  } : {
    studio: 'Studio', log: 'Broadcast log', player: 'Player', standby: 'Standby', elapsed: 'ELAPSED',
    duration: 'DURATION', transition: 'Transition', marker: 'Fixed event', variance: 'Timing variance', protected: 'Protected',
    signal: 'Stereo deck levels', waveform: 'Waveform', current: 'Jump to current', hour: 'Jump to hour',
    follow: 'Follow playback', park: 'Park', restore: 'Restore', parked: 'Parked',
    device: 'Device', paused: 'Paused', noSlot: 'Empty', timing: 'Hour variance', issue: 'Preflight',
    changed: 'The log changed. Select the rows again.', stationKey: 'Studio keyboard shortcut',
  };

  async function start() {
    const dev = await kvGet('device');
    if (!dev) { showPairing(); return; }
    S.dev = dev;
    S.cmdSeq = dev.seq || 0;
    if (!(dev.sk instanceof Uint8Array)) { await kvDel('device'); showPairing(); return; }   // older pairing
    S.ekey = unb64u(dev.epub);
    buildPage();
    const refresh = () => {
      if (!document.hidden && navigator.onLine !== false) connection.resume();
      else connection.suspend();
    };
    const restart = () => { connection.suspend(); refresh(); };
    document.addEventListener('visibilitychange', refresh);
    window.addEventListener('online', restart);
    window.addEventListener('offline', refresh);
    window.addEventListener('pagehide', connection.suspend);
    window.addEventListener('pageshow', refresh);
    if (navigator.connection && navigator.connection.addEventListener) navigator.connection.addEventListener('change', restart);
    refresh();
    setInterval(tick, 250);
  }

  function rights() {
    const d = S.state && S.state.devices && S.state.devices[S.dev.id];
    return new Set((d && d.rights) || []);
  }
  const can = (r) => rights().has(r);

  function buildPage() {
    ui.conn = el('span', { class: 'conn', role: 'status' });
    ui.sync = el('span', { class: 'muted small' });
    ui.retry = el('button', { text: W.retry, onclick: () => location.reload() });
    ui.revoke = el('button', { class: 'ghost', text: W.revoke, onclick: () => {
      if (confirm(L.forgetAsk)) send('logout', {}, W.revoke);
    } });
    ui.lockBtn = el('button', { onclick: () => { S.locked = !S.locked; render(); } });
    ui.devInfo = el('span', { class: 'devinfo' });
    ui.forget = el('button', { class: 'ghost', text: L.forget, onclick: async () => {
      if (confirm(L.forgetAsk)) { await kvDel('device'); location.reload(); }
    } });
    ui.clock = el('div', { class: 'warn', hidden: true });
    ui.lockNote = el('div', { class: 'warn', hidden: true, text: L.locked });
    ui.now = el('section', { id: 'studio', class: 'card now', 'aria-label': T.studio });
    ui.transportNotice = el('div', { class: 'transport-notice', role: 'status', hidden: true });
    ui.playlist = el('section', { id: 'broadcast-log', class: 'card' });
    ui.cmds = el('section', { class: 'card side' });
    ui.searchIn = el('input', { id: 'libsearch', type: 'search', autocomplete: 'off', placeholder: L.search, oninput: onSearch });
    ui.results = el('div', { class: 'results' });
    ui.lib = el('section', { class: 'card side' }, el('label', { class: 'cap', for: 'libsearch', text: L.library }), ui.searchIn, ui.results);
    ui.engineering = el('section', { class: 'card side', 'aria-label': W.engineering });
    ui.carts = el('section', { class: 'card side' });
    ui.workspace = el('section', { class: 'card side worksheet', 'aria-label': V.workspace });
    const panels = [
      ['cartwall', L.cartwall, ui.carts], ['scheduler', V.workspace, ui.workspace], ['library', L.library, ui.lib],
      ['engineering', W.engineering, ui.engineering], ['commands', L.cmds, ui.cmds],
    ];
    ui.studioTime = el('time', { text: '—' });
    ui.studioDate = el('span');
    ui.nav = el('nav', { 'aria-label': T.studio },
      el('a', { href: '#studio', text: T.studio }), el('a', { href: '#broadcast-log', text: T.log }),
      ...panels.map(([id, label]) => el('a', { href: '#' + id, text: label, onclick: () => { document.getElementById(id).open = true; } })));
    app.replaceChildren(
      el('header', { class: 'studio-header' }, el('strong', { class: 'brand', text: 'Éter' }),
        ui.station = el('span', { class: 'station' }), ui.nav, el('span', { class: 'grow' }),
        ui.conn, ui.retry,
        el('details', { class: 'device-menu' }, el('summary', { text: T.device }),
          el('div', { class: 'device-controls' }, ui.devInfo, ui.sync, ui.lockBtn, ui.revoke, ui.forget))),
      ui.clock, ui.lockNote, ui.transportNotice,
      el('main', { class: 'studio-layout' },
        el('div', { class: 'studio-top' }, ui.now,
          el('div', { class: 'studio-clock' }, ui.studioTime, ui.studioDate,
            ui.studioTiming = el('div', { class: 'studio-timing' }))),
        el('div', { class: 'studio-workspace' }, ui.playlist,
          el('aside', { class: 'studio-tools' }, ...panels.map(([id, label, panel], i) =>
            el('details', { id, open: i === 0 }, el('summary', { text: label }), panel))))));
    document.addEventListener('keydown', (e) => {
      if (e.key === 'Delete' && S.sel.size && document.activeElement && document.activeElement.closest('.pl')) removeSel();
      if (e.key === 'Escape') { S.sel.clear(); S.confirmStop = false; render(); }
    });
    render();
  }

  async function readState(signal) {
    const ts = String(Date.now());
    const challenge = b64u(crypto.getRandomValues(new Uint8Array(16)));
    const sig = sign(`ETR1 read\n${S.dev.id}\n${ts}\n${challenge}`);
    const r = await api('state', { signal, headers: { 'X-Eter-Dev': S.dev.id, 'X-Eter-Ts': ts,
      'X-Eter-Sig': sig, 'X-Eter-Challenge': challenge } });
    if (!r || typeof r.payload !== 'string' || typeof r.sig !== 'string' ||
        !safeVerify(unb64u(r.sig), enc.encode('ETR1 state\n' + r.payload), S.ekey)) throw new Error(L.connBad);
    const state = JSON.parse(r.payload);
    if (state.v !== 1 || state.challenge !== challenge || !state.devices || !state.devices[S.dev.id])
      throw new Error(L.connBad);
    return state;
  }

  function stateChanged({ phase, snapshot, receivedAt, error }) {
    S.phase = phase;
    S.error = error ? error.message : '';
    if (phase === 'connected') {
      if (S.state && S.state.epoch !== snapshot.epoch) {
        S.sel.clear();
        work.reply = null;
        work.history = null;
        work.request = null;
      }
      if (S.state && (S.state.epoch !== snapshot.epoch || S.state.revision !== snapshot.revision)) {
        S.confirmStop = false;
        S.drag = null;
      }
      S.state = snapshot;
      if (!work.date && Number.isFinite(snapshot.studioTime) && Number.isFinite(snapshot.studioOffset)) {
        const civil = new Date(snapshot.studioTime + snapshot.studioOffset * 1000).toISOString();
        work.date = civil.slice(0, 10);
        work.hour = civil.slice(11, 13);
      }
      if (!snapshot.devices[S.dev.id].rights?.includes('playlist')) {
        work.history = null;
        work.reply = null;
        work.request = null;
      }
      const answer = snapshot.workspace;
      if (work.request && answer?.seq === work.request.seq && answer.kind === work.request.kind) {
        work.reply = { ...answer, revision: snapshot.revision };
        if (answer.ok && answer.kind === 'version-list') {
          work.history = answer.data;
          work.target = answer.data.versions[0]?.id || '';
          work.base = '';
        }
        work.request = null;
      }
      S.gotAt = receivedAt;
      S.sampledAt = performance.now();
      applyAcks();
    } else {
      if (error && error.terminal) {
        S.state = null;
        work.history = null;
        work.reply = null;
        work.request = null;
      }
      S.confirmStop = false;
      S.drag = null;
      S.sel.clear();
      S.anchor = null;
      for (const item of S.pending)
        if (item.st === 'sent' || item.st === 'got') item.st = 'unknown';
    }
    render();
  }

  function fresh() { return connection.fresh() && !document.hidden && navigator.onLine !== false; }
  function skew() { return S.state ? Math.abs(S.gotAt - S.state.ts) : 0; }

  async function send(cmd, args, label, trackWorkspace = false) {
    if (S.locked || S.sending || !fresh()) return;
    S.cmdSeq = Math.max(S.cmdSeq + 1, Date.now());
    S.dev.seq = S.cmdSeq;
    kvPut('device', S.dev).catch(() => {});
    const { epoch, seq, revision } = S.state;
    const payload = JSON.stringify({ v: 1, dev: S.dev.id, seq: S.cmdSeq, ts: Date.now(), cmd,
      args: { ...args, _snapshot: { epoch, seq, revision } } });
    const entry = { seq: S.cmdSeq, label: label || L.cmdNames[cmd] || cmd, at: Date.now(), time: clock(new Date()), st: 'sent', msg: '' };
    if (trackWorkspace) work.request = { seq: S.cmdSeq, kind: cmd };
    S.sending = true;
    S.pending.unshift(entry);
    S.pending = S.pending.slice(0, 8);
    render();
    try {
      const sig = sign('ETR1 cmd\n' + payload);
      await post('cmd', { payload, sig });
      if (entry.st === 'sent') entry.st = 'got';
    } catch (e) {
      if (entry.st === 'sent') entry.st = 'unknown';
    } finally {
      S.sending = false;
    }
    render();
  }

  function applyAcks() {
    for (const a of (S.state.acks || [])) {
      if (a.dev !== S.dev.id) continue;
      const p = S.pending.find((x) => x.seq === a.seq);
      if (p) { p.st = a.ok ? 'done' : 'refused'; p.msg = String(a.msg || ''); }
    }
    for (const p of S.pending) {
      if ((p.st === 'sent' || p.st === 'got') && Date.now() - p.at > 10000) p.st = 'unknown';
    }
  }

  let searchTimer = 0;
  function onSearch() {
    clearTimeout(searchTimer);
    const q = ui.searchIn.value.trim();
    S.searchQ = q;
    if (q.length < 2) { S.searchId = ''; render(); return; }
    searchTimer = setTimeout(() => {
      S.searchId = Math.random().toString(36).slice(2, 10);
      send('search', { q: q.slice(0, 100), id: S.searchId }, `${L.cmdNames.search}: ${q.slice(0, 40)}`);
    }, 400);
    render();
  }

  function removeSel() {
    const rows = [...S.sel];
    if (S.selectedRevision !== S.state?.revision) return;
    if (rows.length && rows.every((id) => S.state?.playlist?.find((x) => x.id === id)?.editable) &&
        confirm(`${L.cmdNames.remove} (${rows.length})?`)) send('remove', { rows }, `${L.cmdNames.remove} (${rows.length})`);
    S.sel.clear();
  }

  // ---- Drawing ---------------------------------------------------------------------------------------------------

  function button(text, cls, right, live, onclick, title) {
    const st = S.state || {};
    const allowed = can(right) && (!live || st.live) && !S.locked && !S.sending && fresh();
    const why = !can(right) ? L.noRight : (live && !st.live ? L.liveOff : '');
    return el('button', { class: cls, disabled: !allowed, title: why || title, onclick, text });
  }

  function render() {
    if (!S.dev) return;
    const st = S.state;
    ui.workspace.closest("details").hidden = !can("playlist");
    ui.nav.querySelector('[href="#scheduler"]').hidden = !can("playlist");
    ui.station.textContent = st && st.station ? st.station : '';
    const age = S.gotAt ? Math.round((Date.now() - S.gotAt) / 1000) : null;
    let connCls = 'conn bad', connText = L.connNone;
    if (S.phase === 'connecting') connText = W.connecting;
    else if (S.phase === 'reconnecting') connText = W.reconnecting;
    else if (fresh()) { connCls = 'conn ok'; connText = L.connOk(age); }
    else if (st) connText = L.connStale;
    if (S.error && !fresh()) connText += ` (${S.error})`;
    ui.conn.className = connCls;
    ui.conn.textContent = connText;
    ui.sync.textContent = S.gotAt ? `${W.sync} · ${clock(new Date(S.gotAt))}` : '';
    ui.retry.hidden = S.phase !== 'disconnected';
    ui.revoke.disabled = !fresh() || S.locked || S.sending;
    const r = [...rights()].map((x) => L.rights[x] || x);
    ui.devInfo.textContent = `${S.dev.name}${r.length ? ' · ' + r.join(', ') : ''}`;
    ui.lockBtn.textContent = S.locked ? L.unlock : L.lock;
    ui.lockNote.hidden = !S.locked;
    const recent = S.pending[0];
    const notice = recent?.st === 'unknown' ? W.unknown : recent?.st === 'refused' ? L.refused + recent.msg : '';
    ui.transportNotice.hidden = !notice;
    ui.transportNotice.textContent = notice;
    const sk = Math.round(skew() / 1000);
    ui.clock.hidden = !(st && sk > 10);
    ui.clock.textContent = L.clock(sk);
    // Each part is rebuilt only when what it shows has changed: a button that is replaced under the mouse would
    // swallow the click, and a drag would break.
    const st2 = S.state || {};
    const common = [fresh(), S.locked, S.sending, [...rights()].join(), !!st2.live];
    const deckShape = (st2.decks || (st2.now ? [st2.now] : [])).map(({ posMs, left, right, ...deck }) => deck);
    const nextTitles = (st2.playlist || []).filter((x) => x.st === 'pending' || x.st === 'cued').slice(0, 2).map((x) => x.title);
    memo('now', [common, deckShape, st2.activeDeck, st2.standbyDeck, st2.modeKind, st2.stationNextKey, st2.auto, S.confirmStop, nextTitles], renderNow);
    if (!S.drag) memo('pl', [common, st2.playlist, st2.now && st2.now.id, st2.revision, S.follow, [...S.sel]], renderPlaylist);
    memo('cmds', S.pending.map((p) => [p.seq, p.st, p.msg]), renderCmds);
    memo('res', [common, S.searchId, st2.search && st2.search[S.dev.id]], renderResults);
    memo('carts', [common, st2.carts, S.wall], renderCarts);
    memo('workspace', [fresh(), S.sending, S.locked, can('playlist'), work.date, work.hour, work.history,
      work.target, work.base, work.reply, work.request, work.reply ? st2.revision : null], renderWorkspace);
    memo('eng', [fresh(), st2.engineering, st2.preflight], renderEngineering);
    tick();
  }

  const memos = {};
  function memo(name, inputs, fn) {
    const key = JSON.stringify(inputs);
    if (memos[name] === key) return;
    memos[name] = key;
    fn();
  }

  function renderNow() {
    const st = S.state || {};
    const decks = st.decks || (st.now ? [st.now] : []);
    const byId = new Map(decks.map((d) => [d.player, d]));
    const order = ['A', 'B'];
    if (byId.get('C')?.loaded || st.activeDeck === 'C' || st.standbyDeck === 'C') order.push('C');
    const nx = (st.playlist || []).find((x) => x.st === 'pending' || x.st === 'cued');
    ui.decks = new Map();
    const strip = el('div', { class: 'deck-strip' }, ...order.map((letter) => {
      const d = byId.get(letter) || {};
      const active = (st.activeDeck || st.now?.player) === letter;
      const standby = st.standbyDeck === letter;
      const label = active && fresh() && d.playing !== false ? L.onAir : standby ? T.standby : d.title ? T.paused : T.noSlot;
      const deck = el('article', { class: `deck deck-${letter}${active ? ' active' : ''}` },
        el('div', { class: 'deck-heading' }, el('strong', { text: `${T.player} ${letter}` }),
          el('span', { class: 'deck-status', text: fresh() ? label : W.unavailable })));
      const elapsed = el('span', { class: 'num' }), remaining = el('span', { class: 'num' }), duration = el('span', { class: 'num' });
      const field = (label, value) => el('div', {}, el('span', { class: 'cap', text: label }), value);
      const cursor = el('span', { class: 'wave-cursor' });
      const track = el('div', { class: 'deck-track', role: 'progressbar', 'aria-label': `${T.player} ${letter}`, 'aria-valuemin': 0, 'aria-valuemax': 100 });
      if (Array.isArray(d.peaks) && d.peaks.length && d.peaks.length <= 96) {
        const canvas = el('canvas', { width: 384, height: 48, role: 'img', 'aria-label': T.waveform });
        const ctx = canvas.getContext('2d');
        const width = canvas.width / d.peaks.length;
        ctx.fillStyle = getComputedStyle(document.documentElement).getPropertyValue('--p' + letter.toLowerCase()).trim();
        d.peaks.forEach((peak, i) => {
          const height = Math.max(1, Math.min(100, Math.max(0, peak)) * 0.48);
          ctx.fillRect(i * width, (48 - height) / 2, Math.max(1, width - 1), height);
        });
        track.append(canvas);
      }
      track.append(cursor);
      const stereo = ['L', 'R'].map((channel) => el('meter', { min: 0, max: 1, 'aria-label': `${T.signal} ${channel}` }));
      const levels = el('div', { class: 'stereo-meter' }, ...stereo, el('span', { class: 'meter-unknown', text: W.unavailable }));
      const transition = el('span', { class: 'num muted' });
      deck.append(el('strong', { class: 'deck-title', text: d.title || '—' }),
        el('div', { class: 'deck-meta' }, el('span', { text: d.artist || '' }), d.protected ? el('span', { text: T.protected }) : null),
        el('div', { class: 'deck-times' }, field(T.elapsed, elapsed), field(L.remaining, remaining), field(T.duration, duration)),
        track, el('div', { class: 'deck-footer' }, levels, transition));
      ui.decks.set(letter, { elapsed, remaining, duration, cursor, track, stereo, levels, transition });
      return deck;
    }));
    const next = button(L.next, 'primary nextbtn', 'live', true, () => send('next'));
    const standby = st.standbyDeck ? `${T.player} ${st.standbyDeck}` : '';
    const detail = [standby || nx?.title, st.stationNextKey].filter(Boolean).join(' · ');
    if (detail) {
      next.append(el('small', { text: detail }));
      next.title = [next.title, nx?.title, standby, st.stationNextKey ? `${T.stationKey}: ${st.stationNextKey}` : ''].filter(Boolean).join(' · ');
    }
    const selectedMode = Number.isInteger(st.modeKind) ? st.modeKind : st.auto ? 2 : 0;
    const mode = (kind, label) => {
      const control = button(label, selectedMode === kind ? 'on' : '', 'live', true, () => {
        if (selectedMode === kind) return;
        if (Number.isInteger(st.modeKind)) send('mode', { kind }, label);
        else if (kind !== 1) send('auto', { on: kind === 2 }, label);
      });
      control.setAttribute('aria-pressed', selectedMode === kind ? 'true' : 'false');
      if (kind === 1 && !Number.isInteger(st.modeKind)) control.disabled = true;
      return control;
    };
    const transport = el('div', { class: 'transport' }, next,
      button(L.stop, 'danger', 'stop', true, () => { S.confirmStop = true; render(); }),
      el('div', { class: 'transport-modes' }, el('span', { class: 'cap', text: L.mode }),
        el('div', { class: 'seg', role: 'group', 'aria-label': L.mode },
          mode(0, L.modeManual), mode(1, L.modeAssist), mode(2, L.modeAuto))));
    const kids = [strip, transport];
    if (!st.live && (can('live') || can('stop'))) kids.push(el('div', { class: 'livehint', text: L.liveOff }));
    if (S.confirmStop) kids.push(el('div', { class: 'confirm', role: 'alertdialog', 'aria-label': L.stop },
      el('span', { class: 'grow', text: L.stopAsk }),
      el('button', { text: L.cancel, onclick: () => { S.confirmStop = false; render(); } }),
      el('button', { class: 'danger-solid', text: L.stopYes, onclick: () => { S.confirmStop = false; send('stop'); } })));
    ui.now.replaceChildren(...kids);
  }

  function tick() {
    if (!ui.studioTime) return;
    const s = S.state || {};
    const valid = fresh();
    const elapsed = Math.max(0, performance.now() - S.sampledAt);
    const sampleAge = Math.min(500, Math.max(0, (s.ts || 0) - (s.sampleTs || s.ts || 0)));
    const clockTime = Number.isFinite(s.studioTime) ? s.studioTime + elapsed + sampleAge : NaN;
    if (valid && Number.isFinite(clockTime) && Number.isFinite(s.studioOffset)) {
      const date = new Date(clockTime + s.studioOffset * 1000);
      const time = date.toISOString();
      ui.studioTime.textContent = time.slice(11, 19);
      ui.studioTime.dateTime = new Date(clockTime).toISOString();
      ui.studioDate.textContent = date.toLocaleDateString(navigator.language, { timeZone: 'UTC', weekday: 'short', day: 'numeric', month: 'short', year: 'numeric' });
    } else {
      ui.studioTime.textContent = '—';
      ui.studioTime.removeAttribute('datetime');
      ui.studioDate.textContent = W.unavailable;
    }
    const marker = valid && Number.isFinite(s.markerAt) && Number.isFinite(clockTime) ? fmt(s.markerAt - clockTime) : '—';
    const variance = (ms) => valid && Number.isFinite(ms) ? `${ms < 0 ? '−' : '+'}${fmt(Math.abs(ms))}` : '—';
    const e = valid && s.engineering;
    const encoders = e && Number.isInteger(e.encodersConnected) ? `${e.encodersConnected} / ${e.encodersActive}` : '—';
    ui.studioTiming.textContent = `${T.marker} ${marker} · ${T.variance} ${variance(s.markerVarianceMs)} · ${T.timing} ${variance(s.hourVarianceMs)} · ${W.encoders} ${encoders}`;
    const decks = s.decks || (s.now ? [s.now] : []);
    for (const [id, uiDeck] of ui.decks || []) {
      const d = decks.find((deck) => deck.player === id);
      const read = window.EterRemoteConnection.reading(d, elapsed + sampleAge, valid);
      uiDeck.elapsed.textContent = read ? fmt(read.elapsed) : '—';
      uiDeck.remaining.textContent = read ? fmt(read.remaining) : '—';
      uiDeck.duration.textContent = read ? fmt(d.durMs) : '—';
      uiDeck.cursor.style.left = read ? `${100 * ((d.fileDurMs > 0) ?
        Math.min(1, ((d.cueMs || 0) + read.elapsed) / d.fileDurMs) : read.fraction)}%` : '0';
      if (read) uiDeck.track.setAttribute('aria-valuenow', Math.round(read.fraction * 100));
      else uiDeck.track.removeAttribute('aria-valuenow');
      const signals = valid && d?.playing === true && Number.isFinite(d.left) && Number.isFinite(d.right);
      uiDeck.levels.classList.toggle('measured', !!signals);
      if (signals) [uiDeck.stereo[0].value, uiDeck.stereo[1].value] = [d.left, d.right];
      uiDeck.transition.textContent = read && read.transition !== null ? `${T.transition} ${fmt(read.transition)}` : '';
    }
  }

  function renderPlaylist() {
    const st = S.state || {};
    const rows = st.playlist || [];
    const pend = rows.filter((x) => x.st === 'pending' || x.st === 'cued');
    const mutable = rows.filter((x) => x.editable || x.restorable);
    const previous = ui.playlist.querySelector('.pl');
    const scroll = previous ? previous.scrollTop : 0;
    const focusRow = previous?.contains(document.activeElement) ? document.activeElement.dataset.row : '';
    const selectedHour = ui.playlist.querySelector('select')?.value || '';
    const activeId = st.now?.id;
    const editable = can('playlist') && !S.locked && !S.sending && fresh();
    for (const id of [...S.sel]) if (!mutable.some((x) => x.id === id)) S.sel.delete(id);
    const head = el('div', { class: 'head' }, el('strong', { text: T.log }),
      el('span', { class: 'muted small', text: L.waiting(pend.length, fmt(pend.reduce((a, x) => a + (x.lenMs || 0), 0))) }),
      el('span', { class: 'grow' }),
      el('label', { class: 'follow' }, el('input', { type: 'checkbox', checked: S.follow, onchange: (e) => { S.follow = e.target.checked; S.seenDeck = null; render(); } }), T.follow),
      el('button', { text: T.current, disabled: !activeId, onclick: () => jumpToRow(activeId) }),
      el('select', { 'aria-label': T.hour, onchange: (e) => {
        S.follow = false;
        const heading = ui.playlist.querySelector(`[data-hour="${e.target.value}"]`);
        if (heading) ui.playlist.querySelector('.pl').scrollTop = heading.offsetTop;
        render();
      } }, el('option', { value: '', text: T.hour }),
      ...[...new Set(rows.map((x) => x.hour).filter(Number.isInteger))].map((key) =>
        el('option', { value: key, selected: String(key) === selectedHour, text: hourLabel(key) }))));
    const parts = [head];
    if (S.sel.size) {
      const ids = [...S.sel];
      const current = S.selectedRevision === st.revision;
      const canEdit = current && ids.every((id) => rows.find((x) => x.id === id)?.editable);
      const canRestore = current && ids.every((id) => rows.find((x) => x.id === id)?.restorable);
      parts.push(el('div', { class: 'selbar' }, el('strong', { text: current ? L.selected(ids.length) : T.changed }), el('span', { class: 'grow' }),
        canEdit ? button(L.toNext, '', 'playlist', false, () => send('move', { rows: ids, where: 'next' })) : null,
        canEdit ? button(L.toEnd, '', 'playlist', false, () => send('move', { rows: ids, where: 'end' })) : null,
        canEdit ? button(T.park, '', 'playlist', false, () => send('park', { rows: ids }, T.park)) : null,
        canRestore ? button(T.restore, '', 'playlist', false, () => send('restore', { rows: ids }, T.restore)) : null,
        canEdit ? button(L.remove, 'danger', 'playlist', false, removeSel) : null,
        el('button', { class: 'ghost', 'aria-label': L.cancel, text: '✕', onclick: () => { S.sel.clear(); render(); } })));
    }
    const list = el('div', { class: 'pl', tabindex: '0', 'aria-label': T.log });
    let hour = '';
    for (const x of rows) {
      const h = Number.isInteger(x.hour) ? x.hour : null;
      if (h && h !== hour) {
        hour = h;
        list.append(el('div', { class: 'hour', 'data-hour': h, text: hourLabel(h) }));
      }
      const movable = x.editable;
      const stText = x.parked ? T.parked : x.st === 'playing' ? `${L.playing}${x.player ? ' · ' + x.player : ''}` : x.st === 'cued' ? `${L.cued}${x.player ? ' · ' + x.player : ''}`
        : x.st === 'played' ? L.played : x.st === 'skipped' ? L.skipped : (x.fixed ? `${L.fixed} ${x.fixed}` : '');
      const row = el('div', { class: `plrow ${x.st}${S.sel.has(x.id) ? ' sel' : ''}`, 'data-row': x.id,
        tabindex: editable && (movable || x.restorable) ? 0 : -1,
        onkeydown: (e) => { if (editable && (movable || x.restorable) && (e.key === 'Enter' || e.key === ' ')) {
          e.preventDefault(); select(x.id, e, mutable); } },
        draggable: editable && movable ? 'true' : null,
        onclick: (e) => { if (!editable || !(movable || x.restorable)) return; select(x.id, e, mutable); },
        ondragstart: (e) => { S.drag = S.selectedRevision === st.revision && S.sel.has(x.id) ? [...S.sel] : [x.id]; e.dataTransfer.effectAllowed = 'move'; e.dataTransfer.setData('text/plain', ''); },
        ondragover: (e) => { if (S.drag && movable) { e.preventDefault(); row.classList.add('over'); } },
        ondragleave: () => row.classList.remove('over'),
        ondrop: (e) => { e.preventDefault(); row.classList.remove('over'); dropOn(x.id); } },
        el('span', { class: 'num muted', text: x.start || '' }), el('span', { class: 'dot' }),
        el('span', { class: 'num', text: fmt(x.lenMs || 0) }),
        el('span', { class: 'two' }, el('span', { class: 'ttl', text: x.title || '' }), el('span', { class: 'art', text: x.artist || '' })),
        el('span', { class: 'muted small', text: x.cat || '' }),
        el('span', { class: `st${(x.st === 'playing' || x.st === 'cued') && x.player ? ' ' + x.player : ''}`, text: [stText, x.protected ? T.protected : '', x.fixed && !stText.includes(x.fixed) ? x.fixed : ''].filter(Boolean).join(' · ') }));
      if (/^#[0-9a-f]{6}$/i.test(x.color || '')) row.querySelector('.dot').style.backgroundColor = x.color;
      list.append(row);
    }
    list.append(el('div', { class: 'dropend', ondragover: (e) => { if (S.drag) e.preventDefault(); }, ondrop: (e) => { e.preventDefault(); dropOn('end'); } }));
    parts.push(list);
    ui.playlist.replaceChildren(...parts);
    list.scrollTop = scroll;
    if (focusRow) list.querySelector(`[data-row="${focusRow}"]`)?.focus({ preventScroll: true });
    if (S.follow && activeId && activeId !== S.seenDeck) jumpToRow(activeId);
    S.seenDeck = S.follow ? activeId : null;
  }

  function hourLabel(key) {
    const value = String(key);
    return `${value.slice(0, 4)}-${value.slice(4, 6)}-${value.slice(6, 8)} · ${value.slice(8)}:00`;
  }

  function jumpToRow(id) {
    if (!Number.isInteger(id)) return;
    const target = ui.playlist.querySelector(`[data-row="${id}"]`);
    if (target) ui.playlist.querySelector('.pl').scrollTop = target.offsetTop;
  }

  function select(id, e, pend) {
    if (S.selectedRevision !== S.state?.revision) {
      S.sel.clear();
      S.anchor = null;
      S.selectedRevision = S.state?.revision;
    }
    if (e.shiftKey && S.anchor !== null) {
      const a = pend.findIndex((x) => x.id === S.anchor), b = pend.findIndex((x) => x.id === id);
      if (a >= 0 && b >= 0) { for (let i = Math.min(a, b); i <= Math.max(a, b); i++) S.sel.add(pend[i].id); }
    } else if (e.ctrlKey || e.metaKey) {
      S.sel.has(id) ? S.sel.delete(id) : S.sel.add(id);
      S.anchor = id;
    } else {
      const only = S.sel.size === 1 && S.sel.has(id);
      S.sel.clear();
      if (!only) S.sel.add(id);
      S.anchor = id;
    }
    render();
  }

  function dropOn(where) {
    const rows = S.drag;
    S.drag = null;
    if (!rows || !rows.length || rows.includes(where)) return;
    send('move', { rows, where }, `${L.cmdNames.move} (${rows.length})`);
    S.sel.clear();
  }

  function renderCmds() {
    const names = { sent: L.sent, got: L.got, done: L.done, unknown: W.unknown };
    ui.cmds.replaceChildren(el('span', { class: 'cap', text: L.cmds }),
      ...S.pending.map((p) => el('div', { class: 'cmd' }, el('span', { class: 'num muted', text: p.time }), el('span', { class: 'grow', text: p.label }),
        el('span', { class: `cst ${p.st}`, text: p.st === 'refused' ? L.refused + p.msg : p.st === 'failed' ? L.failed + p.msg : names[p.st] }))));
  }

  function renderResults() {
    const st = S.state || {};
    const res = st.search && st.search[S.dev.id];
    if (!S.searchId) { ui.results.replaceChildren(); return; }
    if (!res || res.id !== S.searchId) { ui.results.replaceChildren(el('p', { class: 'muted small', text: L.searching })); return; }
    if (!res.items || !res.items.length) { ui.results.replaceChildren(el('p', { class: 'muted small', text: L.noHit })); return; }
    ui.results.replaceChildren(...res.items.slice(0, 30).map((it) => el('div', { class: 'hit' },
      el('span', { class: 'grow ttl' }, it.title || '', el('span', { class: 'muted', text: `${it.artist ? ' · ' + it.artist : ''} · ${fmt(it.lenMs || 0)}` })),
      button(L.toNext, 'small-btn', 'playlist', false, () => send('add', { item: it.id, where: 'next' }, `${L.cmdNames.add}: ${it.title}`)),
      button(L.addEnd, 'small-btn', 'playlist', false, () => send('add', { item: it.id, where: 'end' }, `${L.cmdNames.add}: ${it.title}`)))));
  }

  function renderCarts() {
    const walls = (S.state && S.state.carts) || [];
    if (!walls.length) { ui.carts.replaceChildren(el('span', { class: 'cap', text: L.cartwall })); return; }
    if (!walls.some((w) => w.id === S.wall)) S.wall = walls[0].id;
    const sel = el('select', { 'aria-label': L.cartwall, onchange: (e) => { S.wall = Number(e.target.value); render(); } },
      ...walls.map((w) => el('option', { value: w.id, selected: w.id === S.wall, text: w.name })));
    const wall = walls.find((w) => w.id === S.wall);
    ui.carts.replaceChildren(el('div', { class: 'row' }, el('span', { class: 'cap grow', text: L.cartwall }), sel),
      el('div', { class: 'carts' }, ...(wall.cartSlots || wall.slots || []).map((c) => {
        const b = button(c.label || String(c.s + 1), 'cart', 'live', true, () => send('cart', { wall: wall.id, slot: c.s }, `${L.cmdNames.cart}: ${c.label}`));
        if (/^#[0-9a-fA-F]{6}$/.test(c.color || '')) { b.style.borderTopColor = c.color; b.style.background = c.color + '26'; }
        return b;
      })));
  }

  function workHour() {
    if (!/^20\d{2}-\d{2}-\d{2}$/.test(work.date) || !/^\d{2}$/.test(work.hour)) return 0;
    return Number(work.date.replaceAll('-', '') + work.hour);
  }

  function queryWorkspace(kind) {
    const hour = workHour();
    if (!hour || !can('playlist')) return;
    const args = kind === 'version-compare' ? { hour, base: work.base, target: work.target } : { hour };
    work.reply = null;
    send(kind, args, { 'version-compare': V.compare, 'version-list': V.history,
      'schedule-hour': V.schedule, 'correction-preview': V.preview, 'report-hour': V.reports }[kind], true);
  }

  function renderWorkspace() {
    const allowed = fresh() && can('playlist') && !S.locked && !S.sending;
    const key = workHour();
    const reset = () => { work.reply = null; work.history = null; work.target = ''; work.base = ''; work.request = null; render(); };
    const controls = el('div', { class: 'row wrap' },
      el('label', {}, V.date, el('input', { type: 'date', min: '2000-01-01', max: '2099-12-31', value: work.date,
        onchange: (e) => { work.date = e.target.value; reset(); } })),
      el('label', {}, V.hour, el('select', { onchange: (e) => { work.hour = e.target.value; reset(); } },
        ...Array.from({ length: 24 }, (_, h) => {
          const value = String(h).padStart(2, '0');
          return el('option', { value, selected: value === work.hour, text: value + ':00' });
        }))));
    const action = (label, kind) => el('button', { text: label, disabled: !allowed || !key,
      onclick: () => queryWorkspace(kind) });
    const content = [controls, el('div', { class: 'row wrap' }, action(V.schedule, 'schedule-hour'), action(V.history, 'version-list'),
      action(V.preview, 'correction-preview'), action(V.reports, 'report-hour'))];
    const versions = work.history?.hour === key ? work.history.versions : [];
    if (versions.length) {
      const option = (v, selected) => el('option', { value: v.id, selected: v.id === selected,
        text: [v.pinned ? '★' : '', new Date(v.created * 1000).toLocaleString(), v.description, v.source, v.author].filter(Boolean).join(' · ') });
      content.push(el('div', { class: 'revision-picker' },
        el('label', {}, V.base, el('select', { onchange: (e) => { work.base = e.target.value; work.reply = null; render(); } },
          el('option', { value: '', selected: !work.base, text: V.current }), ...versions.map((v) => option(v, work.base)))),
        el('label', {}, V.target, el('select', { onchange: (e) => { work.target = e.target.value; work.reply = null; render(); } },
          ...versions.map((v) => option(v, work.target)))),
        el('button', { text: V.compare, disabled: !allowed || !work.target || work.target === work.base,
          onclick: () => queryWorkspace('version-compare') })));
    }
    if (work.request) {
      const pending = S.pending.find((p) => p.seq === work.request.seq);
      if (pending?.st === 'unknown' || pending?.st === 'refused')
        content.push(el('p', { class: 'muted', text: pending.msg || W.unknown }));
      else content.push(el('p', { class: 'muted', role: 'status', text: L.searching }));
    }
    const reply = work.reply;
    if (reply && !reply.ok) content.push(el('p', { role: 'status', text: reply.message || V.empty }));
    if (reply?.ok && reply.data.hour === key) {
      const data = reply.data;
      const approve = (label, command, args) => el('button', { class: 'danger', text: label,
        disabled: !allowed || reply.revision !== S.state?.revision,
        onclick: () => {
          if (!confirm(`${label} · ${hourLabel(key)}
${V.confirm}`)) return;
          work.reply = null;
          send(command, args, label);
          render();
        } });
      const changes = (before, after) => `${fmt(before)} → ${fmt(after)}`;
      const signed = (v) => `${v < 0 ? '−' : '+'}${fmt(Math.abs(v))}`;
      if (reply.kind === 'version-list' && !versions.length) content.push(el('p', { text: V.empty }));
      if (reply.kind === 'schedule-hour') {
        content.push(el('strong', { text: `${hourLabel(key)} · ${V.visible} ${data.rows.length} / ${data.count}${data.generated ? ' · ' + V.generated : ''}` }),
          ...data.rows.map((row) => el('div', { class: 'worksheet-row' },
            el('strong', { text: row.title || '—' }),
            el('span', { class: 'muted', text: [row.category, fmt(row.durationMs), row.fixed >= 0 ?
              `${L.fixed} ${String(Math.floor(row.fixed / 60)).padStart(2, '0')}:${String(row.fixed % 60).padStart(2, '0')}` : '',
              row.parked ? T.parked : '', row.protected ? T.protected : ''].filter(Boolean).join(' · ') }))));
      }
      if (reply.kind === 'report-hour') {
        content.push(el('strong', { text: `${V.reports} · ${hourLabel(key)} · ${V.visible} ${data.events.length} / ${data.count}` }),
          el('span', { class: 'muted', text: `${W.reception} · ${W.unverified}` }),
          el('button', { text: 'CSV', disabled: !allowed || !data.events.length, onclick: () => {
            const url = URL.createObjectURL(new Blob([data.csv], { type: 'text/csv;charset=utf-8' }));
            const link = el('a', { href: url, download: `as-played-${key}.csv` });
            link.click();
            setTimeout(() => URL.revokeObjectURL(url), 1000);
          } }),
          ...data.events.map((event) => el('div', { class: 'worksheet-row' },
            el('strong', { text: event.title || '—' }),
            el('span', { text: [event.status, event.started || event.scheduled].filter(Boolean).join(' · ') }))));
      }
      if (reply.kind === 'version-compare') {
        content.push(el('strong', { text: `${data.target.description} · ${data.target.source} · ${data.target.author || '—'}${data.target.pinned ? ' · ' + V.pinned : ''}` }),
          el('span', { text: `${V.estimate} ${changes(data.beforeMs, data.afterMs)} · ${V.visible} ${data.changes.length} / ${data.changeCount}` }),
          ...data.changes.map((c) => el('div', { class: 'worksheet-row' }, el('strong', { text: c.title || '—' }),
            el('span', { class: 'muted', text: [!c.before ? V.added : !c.after ? V.removed : '',
              c.reordered ? V.moved : '', c.modified ? V.modified : '', `${c.before || '—'} → ${c.after || '—'}`].filter(Boolean).join(' · ') }))),
          data.canRestore ? approve(V.restore, 'version-restore', { hour: key, target: data.target.id, expected: data.expected }) : null);
      }
      if (reply.kind === 'correction-preview') {
        content.push(el('strong', { text: V.safe }), !data.safe ? el('span', { text: V.unsafe }) : null,
          data.dense ? el('span', { text: V.dense }) : null,
          ...data.windows.map((w) => el('div', { class: 'worksheet-row' }, el('strong', { text: w.boundary }),
            el('span', { text: `${changes(w.beforeMs, w.afterMs)} · ${V.deficit} ${signed(w.beforeGapMs)} → ${signed(w.afterGapMs)}` }),
            w.conflict ? el('span', { class: 'cst refused', text: V.warning }) : null,
            ...w.fill.map((title) => el('span', { text: `+ ${title}` })),
            ...w.park.map((title) => el('span', { text: `${T.park} · ${title}` })))),
          ...data.findings.map((f) => el('span', { class: 'muted', text: `${f.entry} · ${f.message}` })),
          data.proposal ? approve(V.apply, 'correction-apply', { hour: key, proposal: data.proposal }) : el('span', { text: V.unavailable }));
      }
      if (reply.revision !== S.state?.revision) content.push(el('p', { class: 'muted', text: V.review }));
    }
    ui.workspace.replaceChildren(...content);
  }

  function renderEngineering() {
    const e = fresh() && S.state && S.state.engineering;
    const lines = [
      [W.uptime, e && Number.isFinite(e.uptimeMs) ? fmt(e.uptimeMs) : W.unavailable],
      [W.playback, e && typeof e.playing === 'boolean' ? (e.playing ? W.active : W.idle) : W.unavailable],
      [W.encoders, e && Number.isInteger(e.encodersConnected) ? `${e.encodersConnected} / ${e.encodersActive}` : W.unavailable],
      [W.reception, W.unverified],
      [W.ownership, W.unavailable],
      [W.recovery, e && typeof e.recoveryHold === 'boolean' ? (e.recoveryHold ? W.yes : W.no) : W.unavailable],
      [W.conflicts, e && Number.isInteger(e.markerConflicts) ? String(e.markerConflicts) : W.unavailable],
    ];
    const preflight = fresh() && S.state?.preflight;
    const checked = preflight && Number.isFinite(preflight.scan);
    const stamp = checked ? new Date(preflight.scan + (S.state.studioOffset || 0) * 1000) : null;
    const scan = checked ? `${stamp.toISOString().slice(0, 16).replace('T', ' ')} · ${preflight.minutes} min` : W.unavailable;
    ui.engineering.replaceChildren(el('span', { class: 'cap', text: W.engineering }),
      ...lines.map(([label, value]) => el('div', { class: 'row' }, el('span', { class: 'grow', text: label }), el('span', { text: value }))),
      el('h3', { text: `${T.issue} · ${checked ? preflight.count : W.unavailable}` }),
      el('span', { class: 'muted small', text: scan }),
      ...(checked ? preflight.issues.slice(0, 30).map((issue) =>
        el('div', { class: 'preflight-issue' }, el('strong', { text: `${issue.severity} · ${issue.message}` }),
          el('span', { text: [issue.hour ? hourLabel(issue.hour) : '', issue.title, issue.action].filter(Boolean).join(' · ') }),
          issue.acknowledged ? el('small', { text: langCode === 'hu' ? 'Nyugtázva' : 'Acknowledged' }) : null)) : []));
  }

  // ---- Start -----------------------------------------------------------------------------------------------------

  (async () => {
    if (!C || !window.indexedDB || !window.crypto || !crypto.getRandomValues) { app.replaceChildren(el('p', { class: 'boot', text: L.noCrypto })); return; }
    start().catch((e) => app.replaceChildren(el('p', { class: 'boot', text: e.message })));
  })();
})();
