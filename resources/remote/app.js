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
    remaining: 'HÁTRA', mode: 'ÜZEMMÓD', modeAuto: 'Automata', modeAssist: 'Asszisztált', fixAuto: 'AUTO IGAZÍTÁS', fixOn: 'Be', fixOff: 'Ki',
    cmdNames: { next: 'Következő', auto: 'Automata', fixauto: 'Auto igazítás', stop: 'Megállítás', cart: 'Cartwall', add: 'Hozzáadás', move: 'Áthelyezés', remove: 'Törlés', undo: 'Visszavonás', search: 'Keresés' },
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
    remaining: 'REMAINING', mode: 'MODE', modeAuto: 'Automatic', modeAssist: 'Assisted', fixAuto: 'AUTO TIMING', fixOn: 'On', fixOff: 'Off',
    cmdNames: { next: 'Next', auto: 'Auto', fixauto: 'Auto timing', stop: 'Stop', cart: 'Cartwall', add: 'Add', move: 'Move', remove: 'Remove', undo: 'Undo', search: 'Search' },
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
    remaining: 'VERBLEIBEND', mode: 'MODUS', modeAuto: 'Automatik', modeAssist: 'Assistiert', fixAuto: 'AUTO-ANPASSUNG', fixOn: 'An', fixOff: 'Aus',
    cmdNames: { next: 'Weiter', auto: 'Automatik', fixauto: 'Auto-Anpassung', stop: 'Stopp', cart: 'Cartwall', add: 'Hinzufügen', move: 'Verschieben', remove: 'Entfernen', undo: 'Rückgängig', search: 'Suche' },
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
    remaining: 'RESTEREND', mode: 'MODUS', modeAuto: 'Automaat', modeAssist: 'Geassisteerd', fixAuto: 'AUTO-AANPASSING', fixOn: 'Aan', fixOff: 'Uit',
    cmdNames: { next: 'Volgende', auto: 'Automaat', fixauto: 'Auto-aanpassing', stop: 'Stop', cart: 'Cartwall', add: 'Toevoegen', move: 'Verplaatsen', remove: 'Verwijderen', undo: 'Ongedaan maken', search: 'Zoeken' },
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
      tx.oncomplete = () => resolve(req && req.result);
      tx.onerror = () => reject(tx.error);
    });
  }
  const kvGet = (k) => kv('readonly', (s) => s.get(k));
  const kvPut = (k, v) => kv('readwrite', (s) => s.put(v, k));
  const kvDel = (k) => kv('readwrite', (s) => s.delete(k));

  // ---- Talking to the relay --------------------------------------------------------------------------------------

  async function api(path, opts) {
    const r = await fetch('/api/' + path, Object.assign({ cache: 'no-store', credentials: 'omit', redirect: 'error' }, opts || {}));
    let data = null;
    try { data = await r.json(); } catch (e) { /* not JSON */ }
    if (!r.ok) throw new Error((data && (data.message || data.error)) || `HTTP ${r.status}`);
    return data;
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

  const S = { dev: null, ekey: null, state: null, gotAt: 0, lastSeq: -1, bad: false, error: '', cmdSeq: 0,
    pending: [], sel: new Set(), anchor: null, locked: false, confirmStop: false, searchId: '', searchQ: '', wall: null, drag: null };
  const ui = {};

  async function start() {
    const dev = await kvGet('device');
    if (!dev) { showPairing(); return; }
    S.dev = dev;
    S.cmdSeq = dev.seq || 0;
    if (!(dev.sk instanceof Uint8Array)) { await kvDel('device'); showPairing(); return; }   // older pairing
    S.ekey = unb64u(dev.epub);
    buildPage();
    poll();
    setInterval(tick, 250);
  }

  function rights() {
    const d = S.state && S.state.devices && S.state.devices[S.dev.id];
    return new Set((d && d.rights) || []);
  }
  const can = (r) => rights().has(r);

  function buildPage() {
    ui.conn = el('span', { class: 'conn', role: 'status' });
    ui.lockBtn = el('button', { onclick: () => { S.locked = !S.locked; render(); } });
    ui.devInfo = el('span', { class: 'devinfo' });
    ui.forget = el('button', { class: 'ghost', text: L.forget, onclick: async () => {
      if (confirm(L.forgetAsk)) { await kvDel('device'); location.reload(); }
    } });
    ui.clock = el('div', { class: 'warn', hidden: true });
    ui.lockNote = el('div', { class: 'warn', hidden: true, text: L.locked });
    ui.now = el('section', { class: 'card now' });
    ui.playlist = el('section', { class: 'card' });
    ui.cmds = el('section', { class: 'card side' });
    ui.searchIn = el('input', { id: 'libsearch', type: 'search', autocomplete: 'off', placeholder: L.search, oninput: onSearch });
    ui.results = el('div', { class: 'results' });
    ui.lib = el('section', { class: 'card side' }, el('label', { class: 'cap', for: 'libsearch', text: L.library }), ui.searchIn, ui.results);
    ui.carts = el('section', { class: 'card side' });
    app.replaceChildren(
      el('header', {}, el('strong', { class: 'brand', text: 'Éter' }), ui.station = el('span', { class: 'station' }), el('span', { class: 'grow' }),
        ui.conn, ui.devInfo, ui.lockBtn, ui.forget),
      ui.clock, ui.lockNote,
      el('main', { class: 'grid' }, el('div', { class: 'col' }, ui.now, ui.playlist), el('aside', { class: 'col' }, ui.cmds, ui.lib, ui.carts)));
    document.addEventListener('keydown', (e) => {
      if (e.key === 'Delete' && S.sel.size && document.activeElement && document.activeElement.closest('.pl')) removeSel();
      if (e.key === 'Escape') { S.sel.clear(); S.confirmStop = false; render(); }
    });
    render();
  }

  async function poll() {
    try {
      const ts = String(Date.now());
      const sig = sign(`ETR1 read\n${S.dev.id}\n${ts}`);
      const r = await api('state', { headers: { 'X-Eter-Dev': S.dev.id, 'X-Eter-Ts': ts, 'X-Eter-Sig': sig } });
      const ok = typeof r.payload === 'string' && typeof r.sig === 'string' &&
        safeVerify(unb64u(r.sig), enc.encode('ETR1 state\n' + r.payload), S.ekey);
      let st = null;
      if (ok) { try { st = JSON.parse(r.payload); } catch (e) { st = null; } }
      if (!st || st.v !== 1 || typeof st.seq !== 'number' || st.seq < S.lastSeq) {
        S.bad = true;
      } else {
        S.bad = false;
        S.error = '';
        if (st.seq !== S.lastSeq) { S.state = st; S.gotAt = Date.now(); S.lastSeq = st.seq; applyAcks(); }
      }
    } catch (e) {
      S.error = e.message;
    }
    render();
    setTimeout(poll, 1000);
  }

  // A state counts only while Éter's own time stamp in it is fresh (signed, so the relay cannot make it look newer).
  function fresh() {
    return S.state && !S.bad && Date.now() - S.gotAt < 20000 && Math.abs(Date.now() - S.state.ts) < 20000 + skew();
  }
  function skew() { return S.state ? Math.abs(S.gotAt - S.state.ts) : 0; }

  async function send(cmd, args, label) {
    if (S.locked || !fresh()) return;
    S.cmdSeq = Math.max(S.cmdSeq + 1, Date.now());
    S.dev.seq = S.cmdSeq;
    kvPut('device', S.dev).catch(() => {});
    const payload = JSON.stringify({ v: 1, dev: S.dev.id, seq: S.cmdSeq, ts: Date.now(), cmd, args: args || {} });
    const entry = { seq: S.cmdSeq, label: label || L.cmdNames[cmd] || cmd, time: clock(new Date()), st: 'sent', msg: '' };
    S.pending.unshift(entry);
    S.pending = S.pending.slice(0, 8);
    render();
    try {
      const sig = sign('ETR1 cmd\n' + payload);
      await post('cmd', { payload, sig });
      if (entry.st === 'sent') entry.st = 'got';
    } catch (e) {
      entry.st = 'failed';
      entry.msg = e.message;
    }
    render();
  }

  function applyAcks() {
    for (const a of (S.state.acks || [])) {
      if (a.dev !== S.dev.id) continue;
      const p = S.pending.find((x) => x.seq === a.seq);
      if (p) { p.st = a.ok ? 'done' : 'refused'; p.msg = String(a.msg || ''); }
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
    if (rows.length) send('remove', { rows }, `${L.cmdNames.remove} (${rows.length})`);
    S.sel.clear();
  }

  // ---- Drawing ---------------------------------------------------------------------------------------------------

  function button(text, cls, right, live, onclick, title) {
    const st = S.state || {};
    const allowed = can(right) && (!live || st.live) && !S.locked && fresh();
    const why = !can(right) ? L.noRight : (live && !st.live ? L.liveOff : '');
    return el('button', { class: cls, disabled: !allowed, title: why || title, onclick, text });
  }

  function render() {
    if (!S.dev) return;
    const st = S.state;
    ui.station.textContent = st && st.station ? st.station : '';
    const age = S.gotAt ? Math.round((Date.now() - S.gotAt) / 1000) : null;
    let connCls = 'conn bad', connText = L.connNone;
    if (S.bad) connText = L.connBad;
    else if (fresh()) { connCls = 'conn ok'; connText = L.connOk(age); }
    else if (st) connText = L.connStale;
    if (S.error && !fresh()) connText += ` (${S.error})`;
    ui.conn.className = connCls;
    ui.conn.textContent = connText;
    const r = [...rights()].map((x) => L.rights[x] || x);
    ui.devInfo.textContent = `${S.dev.name}${r.length ? ' · ' + r.join(', ') : ''}`;
    ui.lockBtn.textContent = S.locked ? L.unlock : L.lock;
    ui.lockNote.hidden = !S.locked;
    const sk = Math.round(skew() / 1000);
    ui.clock.hidden = !(st && sk > 10);
    ui.clock.textContent = L.clock(sk);
    // Each part is rebuilt only when what it shows has changed: a button that is replaced under the mouse would
    // swallow the click, and a drag would break.
    const st2 = S.state || {};
    const common = [fresh(), S.locked, [...rights()].join(), !!st2.live];
    const now = st2.now ? Object.assign({}, st2.now, { posMs: 0 }) : null;
    const nextTitles = (st2.playlist || []).filter((x) => x.st === 'pending' || x.st === 'cued').slice(0, 2).map((x) => x.title);
    memo('now', [common, now, st2.auto, st2.fixAuto, S.confirmStop, nextTitles], renderNow);
    if (!S.drag) memo('pl', [common, st2.playlist, [...S.sel]], renderPlaylist);
    memo('cmds', S.pending.map((p) => [p.seq, p.st, p.msg]), renderCmds);
    memo('res', [common, S.searchId, st2.search && st2.search[S.dev.id]], renderResults);
    memo('carts', [common, st2.carts, S.wall], renderCarts);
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
    const n = st.now;
    const main = [];
    const nx = (st.playlist || []).filter((x) => x.st === 'pending' || x.st === 'cued').slice(0, 2);
    if (n) {
      // Mint a főablak Adásban sávja: lejátszó betűje, ADÁSBAN, cím és előadó, a hátralévő idő, a haladás a mix out jelével.
      ui.count = el('span', { class: 'count' });
      ui.bar = el('div', { class: 'bar' }, ui.fill = el('span'));
      if (n.mixOutMs && n.durMs) {   // a mix out jele (CSSOM-mal: a CSP nem enged inline stílust)
        const mark = el('i', { title: `${L.mixOut}: ${fmt(n.mixOutMs)}` });
        mark.style.left = `${Math.min(100, (100 * (n.durMs - n.mixOutMs)) / n.durMs)}%`;
        ui.bar.append(mark);
      }
      main.push(el('div', { class: 'row' }, n.player ? el('span', { class: `chip ${n.player}`, text: n.player }) : null,
        el('span', { class: 'badge', text: L.onAir })));
      main.push(el('div', { class: 'row end' }, el('div', { class: 'grow' }, el('div', { class: 'big', text: n.title || '' }),
        el('div', { class: 'artist', text: n.artist || '' })),
        el('div', { class: 'remain' }, el('span', { class: 'cap', text: L.remaining }), ui.count)), ui.bar);
      const info = [];
      if (n.mixOutMs) info.push(`${L.mixOut}: ${fmt(n.mixOutMs)}`);
      if (nx.length) info.push(`${L.upNext}: ${nx.map((x) => x.title + (x.artist ? ' · ' + x.artist : '')).join(', ')}`);
      main.push(el('div', { class: 'muted small', text: info.join('  ·  ') }));
    } else {
      ui.count = ui.fill = null;
      main.push(el('div', { class: 'big muted', text: L.idle }));
    }
    if (!st.live && (can('live') || can('stop'))) main.push(el('div', { class: 'livehint', text: L.liveOffHint }));
    // Jobbra: a nagy Következő (a következő elem nevével), Megállítás, és az üzemmód kapcsolója, mint az Adásvezérlésben.
    const nextBtn = button('', 'primary nextbtn', 'live', true, () => send('next'));
    nextBtn.replaceChildren(document.createTextNode('▶ ' + L.next));
    if (nx.length) nextBtn.append(el('small', { text: nx[0].title || '' }));
    const modeBtn = (on, text) => button(text, on === !!st.auto ? 'on' : '', 'live', true, () => { if (on !== !!st.auto) send('auto', { on }); });
    const side = [nextBtn,
      button(L.stop, 'danger', 'stop', true, () => { S.confirmStop = true; render(); }),
      el('span', { class: 'cap', text: L.mode }),
      el('div', { class: 'seg' }, modeBtn(true, L.modeAuto), modeBtn(false, L.modeAssist))];
    // The fixed-point auto timing master switch (persistent; the same as the button in the studio).
    if (st.fixAuto !== undefined) {
      const fixBtn = (on, text) => button(text, on === !!st.fixAuto ? 'on' : '', 'live', true, () => { if (on !== !!st.fixAuto) send('fixauto', { on }); });
      side.push(el('span', { class: 'cap', text: L.fixAuto }), el('div', { class: 'seg' }, fixBtn(true, L.fixOn), fixBtn(false, L.fixOff)));
    }
    const kids = [el('div', { class: 'now-main' }, ...main), el('div', { class: 'now-side' }, ...side)];
    if (S.confirmStop) {
      kids.push(el('div', { class: 'confirm', role: 'alertdialog' }, el('span', { class: 'grow', text: L.stopAsk }),
        el('button', { text: L.cancel, onclick: () => { S.confirmStop = false; render(); } }),
        el('button', { class: 'danger-solid', text: L.stopYes, onclick: () => { S.confirmStop = false; send('stop'); } })));
    }
    ui.now.replaceChildren(...kids);
    tick();
  }

  function tick() {
    const n = S.state && S.state.now;
    if (!n || !ui.count) return;
    const pos = Math.min(n.durMs, n.posMs + (fresh() && S.state.playing !== false ? Date.now() - S.gotAt : 0));
    ui.count.textContent = '-' + fmt(n.durMs - pos);
    ui.fill.style.width = `${n.durMs ? Math.min(100, (100 * pos) / n.durMs) : 0}%`;
  }

  function renderPlaylist() {
    const st = S.state || {};
    const rows = st.playlist || [];
    const pend = rows.filter((x) => x.st === 'pending' || x.st === 'cued');
    const editable = can('playlist') && !S.locked && fresh();
    for (const id of [...S.sel]) if (!pend.some((x) => x.id === id)) S.sel.delete(id);
    const head = el('div', { class: 'head' }, el('strong', { text: L.playlist }),
      el('span', { class: 'muted small', text: L.waiting(pend.length, fmt(pend.reduce((a, x) => a + (x.lenMs || 0), 0))) }),
      el('span', { class: 'grow' }), el('span', { class: 'muted small', text: L.plHelp }));
    const parts = [head];
    if (S.sel.size) {
      const ids = [...S.sel];
      parts.push(el('div', { class: 'selbar' }, el('strong', { text: L.selected(ids.length) }), el('span', { class: 'grow' }),
        button(L.toNext, '', 'playlist', false, () => { send('move', { rows: ids, where: 'next' }, `${L.cmdNames.move} (${ids.length})`); S.sel.clear(); }),
        button(L.toEnd, '', 'playlist', false, () => { send('move', { rows: ids, where: 'end' }, `${L.cmdNames.move} (${ids.length})`); S.sel.clear(); }),
        button(L.remove, 'danger', 'playlist', false, removeSel),
        el('button', { class: 'ghost', 'aria-label': 'Esc', text: '✕', onclick: () => { S.sel.clear(); render(); } })));
    }
    const list = el('div', { class: 'pl', tabindex: '0' });
    let hour = '';
    for (const x of rows) {
      const h = (x.start || '').slice(0, 2);
      if (h && h !== hour) { hour = h; list.append(el('div', { class: 'hour', text: `${h}:00 – ${String((+h + 1) % 24).padStart(2, '0')}:00` })); }
      const movable = x.st === 'pending' || x.st === 'cued';
      const stText = x.st === 'playing' ? `${L.playing}${x.player ? ' · ' + x.player : ''}` : x.st === 'cued' ? `${L.cued}${x.player ? ' · ' + x.player : ''}`
        : x.st === 'played' ? L.played : x.st === 'skipped' ? L.skipped : x.ovr ? x.ovr : (x.fixed ? `${L.fixed} ${x.fixed}` : '');
      const row = el('div', { class: `plrow ${x.st}${x.ovrSkip ? ' ovrskip' : ''}${S.sel.has(x.id) ? ' sel' : ''}`, draggable: editable && movable ? 'true' : null,
        onclick: (e) => { if (!movable) return; select(x.id, e, pend); },
        ondragstart: (e) => { S.drag = S.sel.has(x.id) ? [...S.sel] : [x.id]; e.dataTransfer.effectAllowed = 'move'; e.dataTransfer.setData('text/plain', ''); },
        ondragover: (e) => { if (S.drag && movable) { e.preventDefault(); row.classList.add('over'); } },
        ondragleave: () => row.classList.remove('over'),
        ondrop: (e) => { e.preventDefault(); row.classList.remove('over'); dropOn(x.id); } },
        el('span', { class: 'num muted', text: x.start || '' }), el('span', { class: 'dot' }),
        el('span', { class: 'num', text: fmt(x.lenMs || 0) }),
        el('span', { class: 'two' }, el('span', { class: 'ttl', text: x.title || '' }), el('span', { class: 'art', text: x.artist || '' })),
        el('span', { class: 'muted small', text: x.cat || '' }),
        el('span', { class: `st${(x.st === 'playing' || x.st === 'cued') && x.player ? ' ' + x.player : ''}`, text: stText }));
      list.append(row);
    }
    list.append(el('div', { class: 'dropend', ondragover: (e) => { if (S.drag) e.preventDefault(); }, ondrop: (e) => { e.preventDefault(); dropOn('end'); } }));
    parts.push(list);
    ui.playlist.replaceChildren(...parts);
  }

  function select(id, e, pend) {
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
    const names = { sent: L.sent, got: L.got, done: L.done };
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

  // ---- Start -----------------------------------------------------------------------------------------------------

  (async () => {
    if (!C || !window.indexedDB || !window.crypto || !crypto.getRandomValues) { app.replaceChildren(el('p', { class: 'boot', text: L.noCrypto })); return; }
    start().catch((e) => app.replaceChildren(el('p', { class: 'boot', text: e.message })));
  })();
})();
