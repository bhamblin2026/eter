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
    sending: 'Küldés…',
    checkTitle: 'Ellenőrző szám', checkHelp: 'Ha az Éterben is pontosan ez látszik, ott hagyd jóvá. Ha eltér, ne engedélyezd, és szólj a rendszergazdának.',
    badReply: 'A válasz nem az Étertől jött (a kód nem egyezik). Ne folytasd, szólj a rendszergazdának.',
    rejected: 'A párosítást elutasították vagy lejárt. Kérj új kódot.', pairFailed: 'A párosítás nem sikerült: ',
    connStale: 'Nincs friss adat az Étertől',
    connBad: 'Hibás vagy hamis állapot – a vezérlés tiltva', connNone: 'Nincs kapcsolat',
    clock: (s) => `A gép órája ${s} mp-cel eltér az Éterétől – a parancsok elutasítódhatnak`,
    lock: 'Zárolás', unlock: 'Feloldás', locked: 'Zárolva: a gombok nem működnek, amíg fel nem oldod.',
    forget: 'Eszköz elfelejtése', forgetAsk: 'Elfelejtsem ezt az eszközt? Utána újra párosítani kell.',
    onAir: 'ADÁSBAN', idle: 'Nem szól semmi', next: 'Következő',
    stop: 'Megállítás…', stopAsk: 'Minden lejátszó leáll, az adásban csend lesz (a stúdióban 5 mp-ig még visszavonható). Biztosan?',
    stopYes: 'Igen, megállítom', cancel: 'Mégse',
    liveOffHint: 'A Következő, az üzemmód, a cartwall és a megállítás most nem használható: a stúdióban, az Éter állapotsorában a „Távoli élő: KI” gombbal lehet bekapcsolni (az Éter minden indulásakor kikapcsol).',
    playlist: 'Playlist',
    toNext: 'Következőnek', remove: 'Törlés', undo: 'Visszavonás',
    sent: 'elküldve…', got: 'az Éter megkapta', done: 'végrehajtva', refused: 'elutasítva: ', failed: 'nem ment el: ',
    noHit: 'Nincs találat',
    played: 'lement', cued: 'kész', skipped: 'kihagyva', fixed: 'fix',
    rights: { view: 'Nézés', playlist: 'Playlist', live: 'Élő vezérlés', stop: 'Megállítás', mic: 'Távoli mikrofon', micself: 'Megnyitás a stúdió nélkül', reports: 'Riportok', schedule: 'Ütemezés' },
    mode: 'ÜZEMMÓD', modeManual: 'Manuális', modeAssist: 'Live Assist', modeAuto: 'Automata',
    modeAsk: (m) => `Átváltasz erre: ${m}? A stúdióban most kockázatos a módváltás.`, modeYes: 'Igen, átváltom', btnSize: 'Gombok mérete', sizes: { low: 'Alacsony gombok', normal: 'Normál gombok', big: 'Nagy gombok' },
    play: 'Lejátszás', fade: 'Kiúsztatás', cue: 'CUE', cueHelp: 'Vissza a kezdőpontra, készenlétbe', pst: { empty: 'üres', ready: 'kész', paused: 'megállítva', playing: 'szól', leaving: 'kiúszik' },
    emergency: 'VÉSZHELYZET', hourEnd: 'Óra vége', fixPt: 'Fix pont', missing: 'hiányzik', over: 'túl', exact: 'pontos', dbOff: 'Az adatbázis-szerver nem érhető el', recOff: 'A rögzítés áll',
    cmdNames: { play: 'Lejátszás', fade: 'Kiúsztatás', cue: 'CUE', next: 'Következő', mode: 'Üzemmód', fixauto: 'Auto igazítás', emergency: 'Vészhelyzeti műsor', stop: 'Megállítás', cart: 'Cartwall', cartstop: 'Mind leáll', add: 'Hozzáadás', move: 'Áthelyezés', remove: 'Törlés', undo: 'Visszavonás', search: 'Keresés' },
    connOk: 'Kapcsolat rendben', connecting: 'Kapcsolódás…', settings: 'Beállítások', pages: 'Lapok',
    tabs: { air: 'Adás', playlist: 'Playlist', lib: 'Hangtár', carts: 'Cartwall', status: 'Állapot', cmds: 'Parancsok' },
    plHelp: 'Húzással rendezhető. Több sor: Ctrl vagy Shift + kattintás. Törlés: Delete.', waiting: (n, t) => `${n} elem vár · ${t}`,
    span: (ms) => { const m = Math.round(ms / 60000); return m < 60 ? `${m} p` : `${Math.floor(m / 60)} ó ${m % 60} p`; }, selected: (n) => `${n} sor kijelölve`,
    insertAbove: 'Beszúrás fölé…', insertBefore: 'Beszúrás elé a hangtárból…', insertHere: 'Beszúrás', insertNote: (t, at) => `Beszúrás elé: ${t}${at ? ` (${at})` : ''}`,
    ready: 'Kész', moveTap: 'Áthelyezés: koppints a célsorra', moveNote: (t) => `„${t}” áthelyezése: koppints arra a sorra, amely elé kerüljön.`,
    removeRow: 'Törlés a playlistből', rowActions: 'műveletek', jump: 'Ugrás az adáshoz', loading: 'Betöltés…', toEnd: 'A playlist végére',
    search: 'Keresés cím vagy előadó szerint', category: 'Kategória', allCats: 'Minden kategória', sort: 'Rendezés',
    sorts: { title: 'Cím szerint', artist: 'Előadó szerint', new: 'Legújabb elöl' }, count: (n) => `${n} elem`, nextShort: 'Köv.', endShort: 'Végére', wall: 'Fal',
    cartsStop: 'Mind leáll', noCarts: 'Nincs cartwall, amelyen gomb lenne.', mixPt: 'mix pont', mixIn: (t) => `mix pont ${t} múlva`, dueAt: (t) => `${t}-kor következik`,
    nextAsk: 'Indulhat a következő?', nextAsk2: (t) => `A most szóló elem kiúszik: ${t}`, nextYes: 'Igen, indítsd', viewOnly: 'Ez az eszköz csak nézheti az adást.',
    viewOnlyHelp: 'Vezérléshez a stúdióban adjanak jogot neki: Beállítások → Távoli vezérlés (böngésző).', allFine: 'Nincs teendő', attention: 'Figyelmet kér',
    noCmds: 'Erről az eszközről még nem ment parancs.', fixAuto: 'Auto igazítás', emgStart: 'Vészhelyzeti műsor', emgBack: 'Vissza a normál műsorra', emgAsk: 'Elindítod a vészhelyzeti műsort? Ami szól, kiúszik.', emgBackAsk: 'Visszatérsz a normál műsorra?', fixOn: 'be', fixOff: 'ki', files: (n) => `${n} hiányzó fájl a playlistben`,
    rec: 'Adásrögzítés megy', playing: 'SZÓL', liveOff: 'A stúdióban a „Távoli élő” ki van kapcsolva: élő parancs most nem megy.',
  };
  const EN = Object.assign({}, HU, {
    title: 'Éter remote control',
    noCrypto: 'This browser is too old for the control page (it needs IndexedDB and secure random numbers). Use a current Chrome, Edge, Firefox or Safari.',
    pairTitle: 'This browser is not paired yet.',
    pairHelp: 'In Éter: Settings → Remote control → Pair a new device. Type the code shown there.',
    code: 'Pairing code', deviceName: 'Name of this device', pair: 'Pair',
    keyNote: 'The browser creates its own key here, and the key never leaves this browser. Another browser or a private window needs pairing again.',
    badCode: 'The code has 16 characters (for example ABCD-EFGH-JKMN-PQRS).',
    sending: 'Sending…',
    checkTitle: 'Check number', checkHelp: 'If Éter shows exactly the same, approve it there. If it differs, do not approve, and tell your administrator.',
    badReply: 'The answer did not come from Éter (the code does not match). Stop and tell your administrator.',
    rejected: 'The pairing was rejected or expired. Ask for a new code.', pairFailed: 'Pairing failed: ',
    connStale: 'No fresh data from Éter',
    connBad: 'Invalid or forged state – controls disabled', connNone: 'No connection',
    clock: (s) => `This computer's clock is ${s} s off from Éter's – commands may be refused`,
    lock: 'Lock', unlock: 'Unlock', locked: 'Locked: the buttons do nothing until you unlock.',
    forget: 'Forget this device', forgetAsk: 'Forget this device? It will have to be paired again.',
    onAir: 'ON AIR', idle: 'Nothing is playing', next: 'Next',
    stop: 'Stop…', stopAsk: 'Every player stops and there will be silence on air (the studio can still cancel it for 5 s). Are you sure?',
    stopYes: 'Yes, stop', cancel: 'Cancel',
    liveOffHint: 'Next, the mode, the cartwall and stop are not available now: turn them on in the studio with the “Remote live: OFF” button in Éter\'s status bar (it is switched off every time Éter starts).',
    playlist: 'Playlist',
    toNext: 'Play next', remove: 'Remove', undo: 'Undo',
    sent: 'sent…', got: 'Éter received it', done: 'done', refused: 'refused: ', failed: 'not sent: ',
    noHit: 'No results',
    played: 'played', cued: 'ready', skipped: 'skipped', fixed: 'fixed',
    rights: { view: 'View', playlist: 'Playlist', live: 'Live control', stop: 'Stop', mic: 'Remote microphone', micself: 'Open without the studio', reports: 'Reports', schedule: 'Schedule' },
    mode: 'MODE', modeManual: 'Manual', modeAssist: 'Live Assist', modeAuto: 'Auto',
    modeAsk: (m) => `Switch to ${m}? Changing the mode is risky in the studio right now.`, modeYes: 'Yes, switch', btnSize: 'Button size', sizes: { low: 'Low buttons', normal: 'Normal buttons', big: 'Large buttons' },
    play: 'Play', fade: 'Fade', cue: 'CUE', cueHelp: 'Back to the cue point, ready', pst: { empty: 'empty', ready: 'ready', paused: 'paused', playing: 'playing', leaving: 'fading' },
    emergency: 'EMERGENCY', hourEnd: 'End of hour', fixPt: 'Fixed point', missing: 'short', over: 'over', exact: 'on time', dbOff: 'The database server is not available', recOff: 'Recording is stopped',
    cmdNames: { play: 'Play', fade: 'Fade', cue: 'CUE', next: 'Next', mode: 'Mode', fixauto: 'Auto timing', emergency: 'Emergency programme', stop: 'Stop', cart: 'Cartwall', cartstop: 'Stop all carts', add: 'Add', move: 'Move', remove: 'Remove', undo: 'Undo', search: 'Search' },
    liveOff: 'Remote live is off in the studio: live commands do not work now.',
    connOk: 'Connected', connecting: 'Connecting…', settings: 'Settings', pages: 'Pages',
    tabs: { air: 'On air', playlist: 'Playlist', lib: 'Library', carts: 'Cartwall', status: 'Status', cmds: 'Commands' },
    plHelp: 'Drag to reorder. Several rows: Ctrl or Shift + click. Remove: Delete.', waiting: (n, t) => `${n} items waiting · ${t}`,
    span: (ms) => { const m = Math.round(ms / 60000); return m < 60 ? `${m} min` : `${Math.floor(m / 60)} h ${m % 60} min`; }, selected: (n) => `${n} selected`,
    insertAbove: 'Insert above…', insertBefore: 'Insert before it from the library…', insertHere: 'Insert',
    insertNote: (t, at) => `Insert before: ${t}${at ? ` (${at})` : ''}`, ready: 'Done', moveTap: 'Move: tap the target row',
    moveNote: (t) => `Moving “${t}”: tap the row it should go before.`, removeRow: 'Remove from the playlist', rowActions: 'actions', jump: 'Go to on air',
    loading: 'Loading…', toEnd: 'To the end of the playlist', search: 'Search by title or artist', category: 'Category', allCats: 'All categories', sort: 'Order',
    sorts: { title: 'By title', artist: 'By artist', new: 'Newest first' }, count: (n) => `${n} items`, nextShort: 'Next', endShort: 'To end', wall: 'Wall',
    cartsStop: 'Stop all', noCarts: 'There is no cartwall with buttons on it.', mixPt: 'mix point', mixIn: (t) => `mix point in ${t}`, dueAt: (t) => `due at ${t}`,
    nextAsk: 'Start the next item?', nextAsk2: (t) => `The item on air fades out: ${t}`, nextYes: 'Yes, start it', viewOnly: 'This device can only watch.',
    viewOnlyHelp: 'To control the playout, ask the studio to give it rights: Settings → Remote control (browser).', allFine: 'Nothing to do',
    attention: 'Needs attention', noCmds: 'No command has been sent from this device yet.', fixAuto: 'Auto timing', emgStart: 'Emergency programme', emgBack: 'Back to normal', emgAsk: 'Start the emergency programme? What is playing fades out.', emgBackAsk: 'Go back to the normal programme?', fixOn: 'on', fixOff: 'off',
    files: (n) => `${n} missing files in the playlist`, rec: 'Recording is running', playing: 'ON AIR',
  });
  const DE = Object.assign({}, EN, {
    title: 'Éter Fernsteuerung',
    noCrypto: 'Dieser Browser ist zu alt für die Steuerseite (er braucht IndexedDB und sichere Zufallszahlen). Verwende einen aktuellen Chrome, Edge, Firefox oder Safari.',
    pairTitle: 'Dieser Browser ist noch nicht gekoppelt.',
    pairHelp: 'In Éter: Einstellungen → Fernsteuerung → Ein neues Gerät koppeln. Gib den dort angezeigten Code ein.',
    code: 'Kopplungscode', deviceName: 'Name dieses Geräts', pair: 'Koppeln',
    keyNote: 'Der Browser erzeugt hier einen eigenen Schlüssel, der diesen Browser nie verlässt. Ein anderer Browser oder ein privates Fenster muss neu gekoppelt werden.',
    badCode: 'Der Code hat 16 Zeichen (zum Beispiel ABCD-EFGH-JKMN-PQRS).',
    sending: 'Sende…',
    checkTitle: 'Prüfzahl', checkHelp: 'Zeigt Éter genau dasselbe, gib es dort frei. Weicht es ab, gib es nicht frei und informiere deinen Administrator.',
    badReply: 'Die Antwort kam nicht von Éter (der Code stimmt nicht). Brich ab und informiere deinen Administrator.',
    rejected: 'Die Kopplung wurde abgelehnt oder ist abgelaufen. Fordere einen neuen Code an.', pairFailed: 'Kopplung fehlgeschlagen: ',
    connStale: 'Keine aktuellen Daten von Éter',
    connBad: 'Ungültiger oder gefälschter Zustand – Steuerung gesperrt', connNone: 'Keine Verbindung',
    clock: (s) => `Die Uhr dieses Computers weicht um ${s} s von der von Éter ab – Befehle können abgelehnt werden`,
    lock: 'Sperren', unlock: 'Entsperren', locked: 'Gesperrt: die Tasten tun nichts, bis du entsperrst.',
    forget: 'Dieses Gerät vergessen', forgetAsk: 'Dieses Gerät vergessen? Es muss dann neu gekoppelt werden.',
    onAir: 'ON AIR', idle: 'Es läuft nichts', next: 'Weiter',
    stop: 'Stopp…', stopAsk: 'Alle Player stoppen und auf Sendung ist Stille (das Studio kann es noch 5 s lang abbrechen). Bist du sicher?',
    stopYes: 'Ja, stoppen', cancel: 'Abbrechen',
    liveOffHint: 'Weiter, Modus, Cartwall und Stopp sind jetzt nicht verfügbar: schalte sie im Studio mit der Taste „Fern-Live: AUS“ in der Statusleiste von Éter ein (sie wird bei jedem Start von Éter ausgeschaltet).',
    playlist: 'Playlist',
    toNext: 'Als nächstes', remove: 'Entfernen', undo: 'Rückgängig',
    sent: 'gesendet…', got: 'Éter hat ihn erhalten', done: 'ausgeführt', refused: 'abgelehnt: ', failed: 'nicht gesendet: ',
    noHit: 'Keine Treffer',
    played: 'gespielt', cued: 'bereit', skipped: 'übersprungen', fixed: 'fest',
    rights: { view: 'Ansehen', playlist: 'Playlist', live: 'Live-Steuerung', stop: 'Stopp', mic: 'Fernmikrofon', micself: 'Öffnen ohne das Studio', reports: 'Berichte', schedule: 'Planung' },
    mode: 'MODUS', modeManual: 'Manuell', modeAssist: 'Live Assist', modeAuto: 'Automatik',
    modeAsk: (m) => `Zu ${m} wechseln? Ein Moduswechsel ist im Studio gerade riskant.`, modeYes: 'Ja, wechseln', btnSize: 'Tastengröße', sizes: { low: 'Niedrige Tasten', normal: 'Normale Tasten', big: 'Große Tasten' },
    play: 'Start', fade: 'Ausblenden', cue: 'CUE', cueHelp: 'Zurück zum Startpunkt, bereit', pst: { empty: 'leer', ready: 'bereit', paused: 'angehalten', playing: 'läuft', leaving: 'blendet aus' },
    emergency: 'NOTFALL', hourEnd: 'Stundenende', fixPt: 'Fixpunkt', missing: 'fehlen', over: 'zu lang', exact: 'pünktlich', dbOff: 'Der Datenbankserver ist nicht erreichbar', recOff: 'Die Aufzeichnung steht',
    cmdNames: { play: 'Start', fade: 'Ausblenden', cue: 'CUE', next: 'Weiter', mode: 'Modus', fixauto: 'Auto-Anpassung', emergency: 'Notprogramm', stop: 'Stopp', cart: 'Cartwall', cartstop: 'Alle Carts stoppen', add: 'Hinzufügen', move: 'Verschieben', remove: 'Entfernen', undo: 'Rückgängig', search: 'Suche' },
    liveOff: 'Fern-Live ist im Studio aus: Live-Befehle funktionieren jetzt nicht.',
    connOk: 'Verbunden', connecting: 'Verbinde…', settings: 'Einstellungen', pages: 'Seiten',
    tabs: { air: 'Sendung', playlist: 'Playlist', lib: 'Bibliothek', carts: 'Cartwall', status: 'Status', cmds: 'Befehle' },
    plHelp: 'Zum Umsortieren ziehen. Mehrere Zeilen: Strg oder Umschalt + Klick. Entfernen: Entf.', waiting: (n, t) => `${n} wartend · ${t}`,
    span: (ms) => { const m = Math.round(ms / 60000); return m < 60 ? `${m} min` : `${Math.floor(m / 60)} h ${m % 60} min`; }, selected: (n) => `${n} ausgewählt`,
    insertAbove: 'Davor einfügen…', insertBefore: 'Aus der Bibliothek davor einfügen…', insertHere: 'Einfügen',
    insertNote: (t, at) => `Einfügen vor: ${t}${at ? ` (${at})` : ''}`, ready: 'Fertig', moveTap: 'Verschieben: Zielzeile antippen',
    moveNote: (t) => `„${t}“ verschieben: tippe die Zeile an, vor der es stehen soll.`, removeRow: 'Aus der Playlist entfernen', rowActions: 'Aktionen',
    jump: 'Zum laufenden Titel', loading: 'Lade…', toEnd: 'Ans Ende der Playlist', search: 'Suche nach Titel oder Interpret', category: 'Kategorie',
    allCats: 'Alle Kategorien', sort: 'Sortierung', sorts: { title: 'Nach Titel', artist: 'Nach Interpret', new: 'Neueste zuerst' }, count: (n) => `${n} Elemente`,
    nextShort: 'Nächst.', endShort: 'Ans Ende', wall: 'Wand', cartsStop: 'Alle stoppen', noCarts: 'Es gibt keine Cartwall mit Tasten.', mixPt: 'Mixpunkt',
    mixIn: (t) => `Mixpunkt in ${t}`, dueAt: (t) => `folgt um ${t}`, nextAsk: 'Den nächsten Titel starten?',
    nextAsk2: (t) => `Der laufende Titel wird ausgeblendet: ${t}`, nextYes: 'Ja, starten', viewOnly: 'Dieses Gerät darf nur zusehen.',
    viewOnlyHelp: 'Zum Steuern muss das Studio ihm Rechte geben: Einstellungen → Fernsteuerung (Browser).', allFine: 'Nichts zu tun', attention: 'Braucht Aufmerksamkeit',
    noCmds: 'Von diesem Gerät wurde noch kein Befehl gesendet.', fixAuto: 'Auto-Anpassung', emgStart: 'Notprogramm', emgBack: 'Zurück zum Programm', emgAsk: 'Notprogramm starten? Was gerade läuft, wird ausgeblendet.', emgBackAsk: 'Zum normalen Programm zurückkehren?', fixOn: 'an', fixOff: 'aus',
    files: (n) => `${n} fehlende Dateien in der Playlist`, rec: 'Aufzeichnung läuft', playing: 'LÄUFT',
  });
  const NL = Object.assign({}, EN, {
    title: 'Éter bediening op afstand',
    noCrypto: 'Deze browser is te oud voor de bedieningspagina (er is IndexedDB en een veilige toevalsgenerator nodig). Gebruik een recente Chrome, Edge, Firefox of Safari.',
    pairTitle: 'Deze browser is nog niet gekoppeld.',
    pairHelp: 'In Éter: Instellingen → Bediening op afstand → Een nieuw apparaat koppelen. Typ de code die daar staat.',
    code: 'Koppelcode', deviceName: 'Naam van dit apparaat', pair: 'Koppelen',
    keyNote: 'De browser maakt hier een eigen sleutel, die deze browser nooit verlaat. Een andere browser of een privévenster moet opnieuw worden gekoppeld.',
    badCode: 'De code heeft 16 tekens (bijvoorbeeld ABCD-EFGH-JKMN-PQRS).',
    sending: 'Verzenden…',
    checkTitle: 'Controlegetal', checkHelp: 'Als Éter precies hetzelfde toont, keur het daar goed. Wijkt het af, keur het dan niet goed en waarschuw je beheerder.',
    badReply: 'Het antwoord kwam niet van Éter (de code klopt niet). Stop en waarschuw je beheerder.',
    rejected: 'Het koppelen is geweigerd of verlopen. Vraag een nieuwe code aan.', pairFailed: 'Koppelen mislukt: ',
    connStale: 'Geen recente gegevens van Éter',
    connBad: 'Ongeldige of vervalste toestand – bediening uitgeschakeld', connNone: 'Geen verbinding',
    clock: (s) => `De klok van deze computer wijkt ${s} s af van die van Éter – opdrachten kunnen worden geweigerd`,
    lock: 'Vergrendelen', unlock: 'Ontgrendelen', locked: 'Vergrendeld: de knoppen doen niets tot je ontgrendelt.',
    forget: 'Dit apparaat vergeten', forgetAsk: 'Dit apparaat vergeten? Het moet dan opnieuw worden gekoppeld.',
    onAir: 'ON AIR', idle: 'Er speelt niets', next: 'Volgende',
    stop: 'Stop…', stopAsk: 'Alle spelers stoppen en er is stilte in de uitzending (de studio kan het nog 5 s annuleren). Weet je het zeker?',
    stopYes: 'Ja, stoppen', cancel: 'Annuleren',
    liveOffHint: 'Volgende, de modus, de cartwall en stop zijn nu niet beschikbaar: zet ze in de studio aan met de knop “Live op afstand: UIT” in de statusbalk van Éter (hij gaat bij elke start van Éter uit).',
    playlist: 'Playlist',
    toNext: 'Als volgende', remove: 'Verwijderen', undo: 'Ongedaan maken',
    sent: 'verzonden…', got: 'Éter heeft het ontvangen', done: 'uitgevoerd', refused: 'geweigerd: ', failed: 'niet verzonden: ',
    noHit: 'Geen resultaten',
    played: 'gespeeld', cued: 'klaar', skipped: 'overgeslagen', fixed: 'vast',
    rights: { view: 'Bekijken', playlist: 'Playlist', live: 'Livebesturing', stop: 'Stop', mic: 'Microfoon op afstand', micself: 'Openen zonder de studio', reports: 'Rapporten', schedule: 'Programmering' },
    mode: 'MODUS', modeManual: 'Handmatig', modeAssist: 'Live Assist', modeAuto: 'Automaat',
    modeAsk: (m) => `Overschakelen naar ${m}? Van modus wisselen is nu riskant in de studio.`, modeYes: 'Ja, overschakelen', btnSize: 'Knopgrootte', sizes: { low: 'Lage knoppen', normal: 'Normale knoppen', big: 'Grote knoppen' },
    play: 'Afspelen', fade: 'Uitfaden', cue: 'CUE', cueHelp: 'Terug naar het startpunt, klaar', pst: { empty: 'leeg', ready: 'klaar', paused: 'gepauzeerd', playing: 'speelt', leaving: 'fadet uit' },
    emergency: 'NOODGEVAL', hourEnd: 'Einde van het uur', fixPt: 'Vast punt', missing: 'tekort', over: 'te lang', exact: 'op tijd', dbOff: 'De databaseserver is niet bereikbaar', recOff: 'De opname staat stil',
    cmdNames: { play: 'Afspelen', fade: 'Uitfaden', cue: 'CUE', next: 'Volgende', mode: 'Modus', fixauto: 'Auto-aanpassing', emergency: 'Noodprogramma', stop: 'Stop', cart: 'Cartwall', cartstop: 'Alle carts stoppen', add: 'Toevoegen', move: 'Verplaatsen', remove: 'Verwijderen', undo: 'Ongedaan maken', search: 'Zoeken' },
    liveOff: 'Live op afstand staat uit in de studio: liveopdrachten werken nu niet.',
    connOk: 'Verbonden', connecting: 'Verbinden…', settings: 'Instellingen', pages: 'Pagina’s',
    tabs: { air: 'Uitzending', playlist: 'Playlist', lib: 'Bibliotheek', carts: 'Cartwall', status: 'Status', cmds: 'Opdrachten' },
    plHelp: 'Slepen om te ordenen. Meerdere rijen: Ctrl of Shift + klik. Verwijderen: Delete.', waiting: (n, t) => `${n} wachtend · ${t}`,
    span: (ms) => { const m = Math.round(ms / 60000); return m < 60 ? `${m} min` : `${Math.floor(m / 60)} u ${m % 60} min`; }, selected: (n) => `${n} geselecteerd`,
    insertAbove: 'Erboven invoegen…', insertBefore: 'Ervoor invoegen uit de bibliotheek…', insertHere: 'Invoegen',
    insertNote: (t, at) => `Invoegen vóór: ${t}${at ? ` (${at})` : ''}`, ready: 'Klaar', moveTap: 'Verplaatsen: tik op de doelrij',
    moveNote: (t) => `“${t}” verplaatsen: tik op de rij waar het vóór moet komen.`, removeRow: 'Uit de playlist verwijderen', rowActions: 'acties',
    jump: 'Naar de uitzending', loading: 'Laden…', toEnd: 'Naar het einde van de playlist', search: 'Zoeken op titel of artiest', category: 'Categorie',
    allCats: 'Alle categorieën', sort: 'Volgorde', sorts: { title: 'Op titel', artist: 'Op artiest', new: 'Nieuwste eerst' }, count: (n) => `${n} items`,
    nextShort: 'Volg.', endShort: 'Einde', wall: 'Wand', cartsStop: 'Alles stoppen', noCarts: 'Er is geen cartwall met knoppen.', mixPt: 'mixpunt',
    mixIn: (t) => `mixpunt over ${t}`, dueAt: (t) => `volgt om ${t}`, nextAsk: 'Het volgende item starten?', nextAsk2: (t) => `Het lopende item fadet uit: ${t}`,
    nextYes: 'Ja, starten', viewOnly: 'Dit apparaat mag alleen meekijken.',
    viewOnlyHelp: 'Om te bedienen moet de studio het rechten geven: Instellingen → Bediening op afstand (browser).', allFine: 'Niets te doen',
    attention: 'Vraagt aandacht', noCmds: 'Er is vanaf dit apparaat nog geen opdracht verzonden.', fixAuto: 'Auto-aanpassing', emgStart: 'Noodprogramma', emgBack: 'Terug naar normaal', emgAsk: 'Noodprogramma starten? Wat nu speelt, faadt uit.', emgBackAsk: 'Terug naar het normale programma?', fixOn: 'aan', fixOff: 'uit',
    files: (n) => `${n} ontbrekende bestanden in de playlist`, rec: 'Opname loopt', playing: 'SPEELT',
  });
  const FR = Object.assign({}, EN, {
    title: 'Éter – commande à distance',
    noCrypto: 'Ce navigateur est trop ancien pour la page de commande (il faut IndexedDB et des nombres aléatoires sûrs). Utilisez une version récente de Chrome, Edge, Firefox ou Safari.',
    pairTitle: 'Ce navigateur n’est pas encore associé.',
    pairHelp: 'Dans Éter : Réglages → Commande à distance → Associer un nouvel appareil. Saisissez le code affiché.',
    code: 'Code d’association', deviceName: 'Nom de cet appareil', pair: 'Associer',
    keyNote: 'Le navigateur crée ici sa propre clé, qui ne quitte jamais ce navigateur. Un autre navigateur ou une fenêtre privée doit être associé à nouveau.',
    badCode: 'Le code comporte 16 caractères (par exemple ABCD-EFGH-JKMN-PQRS).',
    sending: 'Envoi…',
    checkTitle: 'Nombre de contrôle', checkHelp: 'Si Éter affiche exactement le même, approuvez-le là-bas. S’il est différent, n’approuvez pas et prévenez l’administrateur.',
    badReply: 'La réponse ne vient pas d’Éter (le code ne correspond pas). Arrêtez et prévenez l’administrateur.',
    rejected: 'L’association a été refusée ou a expiré. Demandez un nouveau code.', pairFailed: 'Échec de l’association : ',
    connStale: 'Pas de données récentes d’Éter',
    connBad: 'État invalide ou falsifié – commandes désactivées', connNone: 'Pas de connexion',
    clock: (s) => `L’horloge de cet ordinateur diffère de ${s} s de celle d’Éter – des commandes peuvent être refusées`,
    lock: 'Verrouiller', unlock: 'Déverrouiller', locked: 'Verrouillé : les boutons ne font rien tant que vous ne déverrouillez pas.',
    forget: 'Oublier cet appareil', forgetAsk: 'Oublier cet appareil ? Il faudra l’associer à nouveau.',
    onAir: 'À L’ANTENNE', idle: 'Rien n’est en lecture', next: 'Suivant',
    stop: 'Stop…', stopAsk: 'Tous les lecteurs s’arrêtent et l’antenne devient silencieuse (le studio peut encore annuler pendant 5 s). Êtes-vous sûr ?',
    stopYes: 'Oui, arrêter', cancel: 'Annuler',
    liveOffHint: 'Suivant, le mode, le cartwall et stop ne sont pas disponibles : activez-les au studio avec le bouton « Direct à distance : DÉSACTIVÉ » de la barre d’état d’Éter (il se désactive à chaque démarrage d’Éter).',
    playlist: 'Playlist',
    toNext: 'Lire ensuite', remove: 'Retirer', undo: 'Annuler l’action',
    sent: 'envoyé…', got: 'Éter l’a reçu', done: 'fait', refused: 'refusé : ', failed: 'non envoyé : ',
    noHit: 'Aucun résultat',
    played: 'diffusé', cued: 'prêt', skipped: 'ignoré', fixed: 'fixe',
    rights: { view: 'Voir', playlist: 'Playlist', live: 'Commande en direct', stop: 'Stop', mic: 'Micro à distance', micself: 'Ouvrir sans le studio', reports: 'Rapports', schedule: 'Programmation' },
    mode: 'MODE', modeManual: 'Manuel', modeAssist: 'Live Assist', modeAuto: 'Auto',
    modeAsk: (m) => `Passer en ${m} ? Changer de mode est risqué au studio en ce moment.`, modeYes: 'Oui, changer', btnSize: 'Taille des boutons', sizes: { low: 'Boutons bas', normal: 'Boutons normaux', big: 'Grands boutons' },
    play: 'Lecture', fade: 'Fondu', cue: 'CUE', cueHelp: 'Retour au point cue, prêt', pst: { empty: 'vide', ready: 'prêt', paused: 'en pause', playing: 'en lecture', leaving: 'en fondu' },
    emergency: 'URGENCE', hourEnd: 'Fin de l’heure', fixPt: 'Point fixe', missing: 'manquant', over: 'de trop', exact: 'à l’heure', dbOff: 'Le serveur de base de données est indisponible', recOff: 'La pige est arrêtée',
    cmdNames: { play: 'Lecture', fade: 'Fondu', cue: 'CUE', next: 'Suivant', mode: 'Mode', fixauto: 'Ajustement auto', emergency: 'Programme de secours', stop: 'Stop', cart: 'Cartwall', cartstop: 'Arrêter tous les carts', add: 'Ajouter', move: 'Déplacer', remove: 'Retirer', undo: 'Annuler l’action', search: 'Recherche' },
    liveOff: 'Le Direct à distance est désactivé au studio : les commandes en direct ne fonctionnent pas.',
    connOk: 'Connecté', connecting: 'Connexion…', settings: 'Réglages', pages: 'Pages',
    tabs: { air: 'Antenne', playlist: 'Playlist', lib: 'Bibliothèque', carts: 'Cartwall', status: 'État', cmds: 'Commandes' },
    plHelp: 'Glissez pour réordonner. Plusieurs lignes : Ctrl ou Maj + clic. Retirer : Suppr.', waiting: (n, t) => `${n} éléments en attente · ${t}`,
    span: (ms) => { const m = Math.round(ms / 60000); return m < 60 ? `${m} min` : `${Math.floor(m / 60)} h ${m % 60} min`; }, selected: (n) => `${n} sélectionnés`,
    insertAbove: 'Insérer au-dessus…', insertBefore: 'Insérer avant depuis la bibliothèque…', insertHere: 'Insérer',
    insertNote: (t, at) => `Insérer avant : ${t}${at ? ` (${at})` : ''}`, ready: 'Terminé', moveTap: 'Déplacer : touchez la ligne cible',
    moveNote: (t) => `Déplacement de « ${t} » : touchez la ligne devant laquelle le placer.`, removeRow: 'Retirer de la playlist', rowActions: 'actions', jump: 'Aller à l’antenne',
    loading: 'Chargement…', toEnd: 'À la fin de la playlist', search: 'Rechercher par titre ou artiste', category: 'Catégorie', allCats: 'Toutes les catégories', sort: 'Ordre',
    sorts: { title: 'Par titre', artist: 'Par artiste', new: 'Les plus récents d’abord' }, count: (n) => `${n} éléments`, nextShort: 'Suiv.', endShort: 'À la fin', wall: 'Mur',
    cartsStop: 'Tout arrêter', noCarts: 'Il n’y a aucun cartwall avec des boutons.', mixPt: 'point de mix', mixIn: (t) => `point de mix dans ${t}`, dueAt: (t) => `prévu à ${t}`,
    nextAsk: 'Lancer l’élément suivant ?', nextAsk2: (t) => `L’élément à l’antenne baisse en fondu : ${t}`, nextYes: 'Oui, lancer', viewOnly: 'Cet appareil peut seulement regarder.',
    viewOnlyHelp: 'Pour commander l’antenne, demandez au studio de lui donner des droits : Réglages → Commande à distance (navigateur).', allFine: 'Rien à faire',
    attention: 'Demande votre attention', noCmds: 'Aucune commande n’a encore été envoyée depuis cet appareil.', fixAuto: 'Ajustement auto', emgStart: 'Programme de secours', emgBack: 'Retour au normal', emgAsk: 'Lancer le programme de secours ? Ce qui est en lecture baisse en fondu.', emgBackAsk: 'Revenir au programme normal ?', fixOn: 'oui', fixOff: 'non',
    files: (n) => `${n} fichiers manquants dans la playlist`, rec: 'La pige enregistre', playing: 'EN LECTURE',
  });
  const LANGS = { hu: HU, en: EN, de: DE, nl: NL, fr: FR };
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

  // Button size of this browser (low / normal / big), like Settings → Appearance → Playback buttons in Éter.
  const SIZES = ['low', 'normal', 'big'];
  let btnSize = 'normal';
  try { const v = localStorage.getItem('eter-btn-size'); if (SIZES.includes(v)) btnSize = v; } catch (e) { /* storage is off */ }
  function applySize() { document.body.classList.toggle('ctl-low', btnSize === 'low'); document.body.classList.toggle('ctl-big', btnSize === 'big'); }

  let studio = null;      // log.js: the Log and Reports pages
  const S = { dev: null, ekey: null, state: null, gotAt: 0, lastSeq: -1, bad: false, error: '', cmdSeq: 0,
    pending: [], sel: new Set(), anchor: null, locked: false, wall: null, drag: null, tab: '', moving: null, insertAt: null,
    extra: [], extraRev: '', extraAt: 0, extraBusy: false, cats: null, catsAt: 0,
    lib: { q: '', cat: 0, sort: 'title', items: [], n: -1, id: 0, busy: false } };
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

  // ---- Layout: the same parts, placed for the size of the screen --------------------------------------------------
  // wide: three columns · land: tablet on its side, two columns · port: tablet upright, tabs below · phone: tabs at the bottom.

  function layoutKind() {
    const w = innerWidth, h = innerHeight;
    if (w < 700 || (h < 560 && w < 1000)) return 'phone';
    if (w >= 1200) return 'wide';
    return w >= 900 && w >= h ? 'land' : 'port';
  }
  const touch = () => S.kind !== 'wide' || matchMedia('(pointer: coarse)').matches;

  function tabsFor(kind) {
    const live = can('live') ? ['carts'] : [], lib = can('playlist') ? ['lib'] : [];
    if (kind === 'wide') return ['playlist', 'live', 'stop'].some(can) ? [...live, ...lib, 'cmds'] : [];
    if (kind === 'land') return [...live, ...lib, 'status'];
    if (kind === 'port') return ['playlist', ...live, ...lib, 'status'];
    return ['air', 'playlist', ...lib, ...live, 'status'];
  }

  function place() {
    const kind = layoutKind();
    const names = tabsFor(kind);
    const key = kind + names.join();
    if (key === S.placed) return;
    S.placed = key;
    S.kind = kind;
    document.body.dataset.layout = kind;
    if (!names.includes(S.tab)) S.tab = names[0] || '';
    const scroll = ui.list.scrollTop;
    const box = (cls, ...kids) => el('div', { class: cls }, ...kids);
    ui.tabs = el(kind === 'phone' ? 'nav' : 'div', { class: kind === 'phone' ? 'nav' : 'tabs', 'aria-label': L.pages },
      ...names.map((t) => { const b = el('button', { id: 'tab-' + t, text: L.tabs[t], onclick: () => openTab(t) }); b.dataset.tab = t; return b; }));
    ui.statusTab = box('page statuspage', ui.status, ...(kind === 'wide' ? [] : [ui.cmds]), ui.settings);
    ui.pages = { playlist: ui.playlist, carts: ui.carts, lib: ui.lib, cmds: ui.cmds, status: ui.statusTab };
    const tabbed = () => box('tabbed card', ui.tabs, ...names.map((t) => ui.pages[t]));
    let body;
    if (kind === 'wide') {
      body = [box('col col-l', ui.time, ui.players, ui.statusTab), box('col mid', ui.playlist), box('col col-r', ui.ctl, ...(names.length ? [tabbed()] : []))];
    } else if (kind === 'land') {
      body = [box('col col-l', ui.players, ui.playlist), box('col col-r', ui.time, ui.ctl, tabbed())];
    } else if (kind === 'port') {
      body = [box('top', ui.players, box('col', ui.time, ui.ctl)), tabbed()];
    } else {
      ui.pages.air = box('page air', ui.time, ui.players, el('span', { class: 'grow' }), ui.ctl);
      body = [...names.map((t) => ui.pages[t]), ui.mini, ui.tabs];
    }
    ui.main.replaceChildren(...body);
    for (const p of [ui.playlist, ui.carts, ui.lib, ui.cmds, ui.statusTab]) { p.hidden = false; p.classList.toggle('card', !p.closest('.tabbed') && p !== ui.statusTab); }
    ui.list.scrollTop = scroll;
    ui.settings.hidden = kind === 'wide' && !S.showSettings;
    ui.setBtn.hidden = kind !== 'wide';
    showTab();
  }

  function openTab(t) {
    S.tab = t;
    showTab();
    render();
  }
  function showTab() {
    for (const b of ui.tabs.children) {
      const on = b.dataset.tab === S.tab;
      b.setAttribute('aria-pressed', String(on));
      b.classList.toggle('on', on);
      if (ui.pages[b.dataset.tab]) ui.pages[b.dataset.tab].hidden = !on;
    }
    ui.mini.classList.toggle('on-air', S.tab === 'air');      // hidden there on a tall screen, where the big Next is in view
    if (S.tab === 'lib') openLibrary();
  }

  function buildPage() {
    ui.conn = el('span', { class: 'conn', role: 'status' });
    ui.connText = el('span', { class: 'conntext' });
    ui.conn.append(ui.connText);
    ui.lockBtn = el('button', { id: 'btn-lock', onclick: () => { S.locked = !S.locked; closeSheet(); render(); } });
    ui.devName = el('span', { class: 'devinfo' });
    ui.setBtn = el('button', { id: 'btn-settings', text: L.settings, 'aria-expanded': 'false', onclick: () => {
      S.showSettings = !S.showSettings;
      ui.settings.hidden = !S.showSettings;
      ui.setBtn.setAttribute('aria-expanded', String(S.showSettings));
      if (S.showSettings) ui.settings.scrollIntoView({ block: 'nearest' });
    } });
    const size = el('select', { class: 'size', id: 'btnsize', onchange: (e) => {
      btnSize = SIZES.includes(e.target.value) ? e.target.value : 'normal';
      try { localStorage.setItem('eter-btn-size', btnSize); } catch (err) { /* storage is off */ }
      applySize();
    } }, ...SIZES.map((v) => el('option', { value: v, selected: v === btnSize, text: L.sizes[v] })));
    applySize();
    ui.devInfo = el('p', { class: 'muted small' });
    ui.settings = el('section', { class: 'card pad settings' }, el('span', { class: 'cap', text: L.settings }), ui.devInfo,
      el('label', { class: 'row' }, el('span', { class: 'grow', text: L.btnSize }), size),
      el('button', { class: 'danger', text: L.forget, onclick: () => openSheet({ text: L.forgetAsk, yes: L.forget, fn: async () => { await kvDel('device'); location.reload(); } }) }));
    ui.clock = el('div', { class: 'warn', hidden: true });
    ui.lockNote = el('div', { class: 'warn', hidden: true, text: L.locked });
    ui.time = el('section', { class: 'card pad time' });
    ui.players = el('div', { class: 'players' });
    ui.status = el('section', { class: 'card pad status' });
    ui.ctl = el('section', { class: 'card pad ctl' });
    // Playlist: the list element stays, only the rows that changed are replaced (the scroll position and a press survive).
    ui.plHead = el('div', { class: 'head' });
    ui.plNote = el('div', { class: 'modebar', hidden: true });
    ui.list = el('div', { class: 'pl', id: 'pl', tabindex: '0', onscroll: () => { if (ui.list.scrollTop + ui.list.clientHeight > ui.list.scrollHeight - 600) moreRows(); } });
    ui.plFoot = el('div', { class: 'foot muted small' });
    ui.playlist = el('section', { class: 'page playlist' }, ui.plHead, ui.plNote, ui.list, ui.plFoot);
    ui.cmds = el('section', { class: 'page pad cmds' });
    // Library: search, category, order; more pages arrive while scrolling.
    ui.searchIn = el('input', { id: 'libsearch', type: 'search', autocomplete: 'off', maxlength: '100', placeholder: L.search, 'aria-label': L.search,
      oninput: () => { clearTimeout(searchTimer); searchTimer = setTimeout(() => { S.lib.q = ui.searchIn.value.trim(); loadLib(true); }, 250); } });
    ui.catSel = el('select', { id: 'libcat', 'aria-label': L.category, onchange: () => { S.lib.cat = Number(ui.catSel.value); loadLib(true); } }, el('option', { value: 0, text: L.allCats }));
    ui.sortSel = el('select', { id: 'libsort', 'aria-label': L.sort, onchange: () => { S.lib.sort = ui.sortSel.value; loadLib(true); } },
      ...['title', 'artist', 'new'].map((v) => el('option', { value: v, text: L.sorts[v] })));
    ui.libNote = el('div', { class: 'modebar', hidden: true });
    ui.libCount = el('span', { class: 'muted small', role: 'status' });
    ui.results = el('div', { class: 'results', onscroll: () => { if (ui.results.scrollTop + ui.results.clientHeight > ui.results.scrollHeight - 500) loadLib(false); } });
    ui.lib = el('section', { class: 'page lib' }, ui.libNote, el('div', { class: 'libhead' }, ui.searchIn, el('div', { class: 'row' }, ui.catSel, ui.sortSel), ui.libCount), ui.results);
    ui.carts = el('section', { class: 'page pad cartpage' });
    ui.mini = el('div', { class: 'mini' });
    ui.main = el('main', { class: 'studio' });
    ui.onAir = el('span', { class: 'onair', text: L.onAir, hidden: true });
    ui.alarm = el('span', { class: 'pill bad solid', hidden: true });
    ui.toast = el('div', { class: 'toast', role: 'status', hidden: true });
    ui.sheet = el('div', { class: 'overlay', hidden: true, onclick: (e) => { if (e.target === ui.sheet) closeSheet(); } });
    studio = window.EterLog({ el, ask, send, can, fresh, fmt, openSheet, S, lang: document.documentElement.lang, shown: () => render() });
    app.replaceChildren(
      el('header', {}, el('strong', { class: 'brand', text: 'Éter' }), ui.station = el('strong', { class: 'station' }), studio.nav, ui.onAir, ui.alarm, el('span', { class: 'grow' }),
        ui.conn, ui.devName, ui.lockBtn, ui.setBtn),
      ui.clock, ui.lockNote, ui.main, studio.views.log, studio.views.plan, studio.views.rep, ui.toast, ui.sheet);
    document.addEventListener('keydown', (e) => {
      if (studio.section() !== 'air' && ui.sheet.hidden) return;
      if (e.key === 'Escape') {
        if (!ui.sheet.hidden) { closeSheet(); return; }
        S.sel.clear(); S.moving = null; S.insertAt = null; render();
      }
      if (e.key === 'Tab' && !ui.sheet.hidden) {          // the focus stays in the open question
        const f = [...ui.sheet.querySelectorAll('button:not(:disabled)')];
        const i = f.indexOf(document.activeElement);
        if (i < 0 || (e.shiftKey ? i === 0 : i === f.length - 1)) { e.preventDefault(); if (f.length) f[e.shiftKey ? f.length - 1 : 0].focus(); }
      }
      if (e.key === 'Delete' && S.sel.size && document.activeElement && document.activeElement.closest('.pl')) removeSel();
    });
    addEventListener('resize', () => { place(); render(); });
    place();
    render();
  }

  // ---- Talking to Éter --------------------------------------------------------------------------------------------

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
        if (st.seq !== S.lastSeq) { S.state = st; S.gotAt = Date.now(); S.lastSeq = st.seq; applyAcks(); refreshRows(); }
      }
    } catch (e) {
      S.error = e.message;
    }
    render();
    setTimeout(poll, 1000);
  }

  // A read-only question (rows of the playlist, a page of the library). The answer is signed too, and tied to this question.
  async function ask(what, args) {
    const id = hex(crypto.getRandomValues(new Uint8Array(8)));
    const payload = JSON.stringify({ v: 1, dev: S.dev.id, id, ts: Date.now(), what, args: args || {} });
    const r = await post('query', { payload, sig: sign('ETR1 query\n' + payload) });
    if (typeof r.payload !== 'string' || typeof r.sig !== 'string' || !safeVerify(unb64u(r.sig), enc.encode('ETR1 reply\n' + r.payload), S.ekey)) throw new Error(L.connBad);
    const a = JSON.parse(r.payload);
    if (a.id !== id || a.dev !== S.dev.id || a.what !== what || !a.data) throw new Error(L.connBad);
    return a.data;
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
    S.pending = S.pending.slice(0, 20);
    toast(entry);
    render();
    try {
      const sig = sign('ETR1 cmd\n' + payload);
      await post('cmd', { payload, sig });
      if (entry.st === 'sent') entry.st = 'got';
    } catch (e) {
      entry.st = 'failed';
      entry.msg = e.message;
    }
    toast(entry);
    render();
    return entry;
  }

  function applyAcks() {
    for (const a of (S.state.acks || [])) {
      if (a.dev !== S.dev.id) continue;
      const p = S.pending.find((x) => x.seq === a.seq);
      if (p && p.st !== 'done' && p.st !== 'refused') { p.st = a.ok ? 'done' : 'refused'; p.msg = String(a.msg || ''); toast(p); studio.answered(); }
    }
  }

  // What became of the last command, where the list of commands is not on the screen.
  const cmdText = (p) => (p.st === 'refused' ? L.refused + p.msg : p.st === 'failed' ? L.failed + p.msg : { sent: L.sent, got: L.got, done: L.done }[p.st]);
  let toastTimer = 0;
  function toast(p) {
    if (p !== S.pending[0] || (!ui.cmds.hidden && ui.cmds.offsetParent)) { ui.toast.hidden = true; return; }
    clearTimeout(toastTimer);
    ui.toast.replaceChildren(el('span', { text: p.label + ' · ' }), el('span', { class: `cst ${p.st}`, text: cmdText(p) }));
    ui.toast.hidden = false;
    toastTimer = setTimeout(() => { ui.toast.hidden = true; }, p.st === 'refused' || p.st === 'failed' ? 7000 : 2500);
  }

  function removeSel() {
    const rows = [...S.sel];
    if (rows.length) send('remove', { rows }, `${L.cmdNames.remove} (${rows.length})`);
    S.sel.clear();
    render();
  }

  // The state holds the first rows only; the rest is asked for when the list is scrolled down, and again when it has changed.
  const allRows = () => {
    const rows = (S.state && S.state.playlist) || [];
    const total = S.state && S.state.pl ? S.state.pl.n : rows.length;
    if (total <= rows.length || !S.extra.length) return rows;
    const have = new Set(rows.map((x) => x.id));
    return rows.concat(S.extra.filter((x) => !have.has(x.id)));
  };
  async function moreRows() {
    if (S.extraBusy || !fresh() || !S.state.pl || allRows().length >= S.state.pl.n) return;
    await loadRows((S.state.playlist || []).length + S.extra.length, false);
  }
  async function refreshRows() {
    const pl = S.state.pl;
    if (!S.extra.length || !pl || S.extraBusy) return;
    if (pl.n <= (S.state.playlist || []).length) { S.extra = []; return; }
    const age = Date.now() - S.extraAt;
    if (age < 8000 ? true : pl.rev === S.extraRev && age < 30000) return;
    await loadRows((S.state.playlist || []).length, true);
  }
  async function loadRows(from, again) {
    S.extraBusy = true;
    const rev = S.state.pl.rev, want = again ? S.extra.length : 0;
    try {
      let got = [];
      do {
        const d = await ask('rows', { from: from + got.length });
        got = got.concat(d.rows || []);
        if (!d.rows || !d.rows.length) break;
      } while (got.length < want);
      const seen = new Set();
      S.extra = (again ? got : S.extra.concat(got)).filter((x) => !seen.has(x.id) && seen.add(x.id));
      S.extraRev = again || !want ? rev : S.extraRev;
      S.extraAt = Date.now();
    } catch (e) { S.extraAt = Date.now(); }
    S.extraBusy = false;
    render();
  }

  let searchTimer = 0;
  async function openLibrary() {
    if (!fresh()) return;
    if (!S.cats || Date.now() - S.catsAt > 60000) {
      S.catsAt = Date.now();
      try {
        S.cats = (await ask('cats')).cats || [];
        ui.catSel.replaceChildren(el('option', { value: 0, text: L.allCats }), ...S.cats.map((c) => el('option', { value: c.id, text: `${c.name} (${c.n})` })));
        if (!S.cats.some((c) => c.id === S.lib.cat)) S.lib.cat = 0;
        ui.catSel.value = String(S.lib.cat);
      } catch (e) { S.catsAt = 0; }
    }
    if (S.lib.n < 0) loadLib(true);
  }
  async function loadLib(anew) {
    const l = S.lib;
    if (!anew && (l.busy || l.items.length >= l.n)) return;
    const mine = anew ? ++l.id : l.id;
    l.busy = true;
    l.error = '';
    render();
    try {
      const d = await ask('lib', { q: l.q, cat: l.cat, sort: l.sort, from: anew ? 0 : l.items.length });
      if (mine !== l.id) return;
      if (d.busy) { setTimeout(() => { if (mine === l.id) loadLib(true); }, 600); return; }    // Éter is still building its index
      l.items = anew ? d.items : l.items.concat(d.items);
      l.n = d.n;
      if (anew) ui.results.scrollTop = 0;
    } catch (e) {
      if (mine !== l.id) return;
      l.error = e.message;
    }
    l.busy = false;
    render();
  }

  // ---- Questions and row actions: a sheet (at the bottom of a phone, in the middle elsewhere) -----------------------

  function openSheet(o) {      // { title, sub, text, yes, fn, danger, items: [{ text, fn, danger }], valid }
    S.sheet = o;
    S.sheetBack = document.activeElement;
    const run = (fn) => () => { closeSheet(); fn(); };
    const id = o.items ? 'dialog' : 'alertdialog';
    const box = el('div', { class: 'sheet', role: id, 'aria-modal': 'true', 'aria-label': o.title || o.text },
      o.title ? el('strong', { class: 'ttl', text: o.title }) : null, o.sub ? el('span', { class: 'muted small', text: o.sub }) : null, o.text ? el('p', { text: o.text }) : null,
      ...(o.items || []).map((x) => el('button', { class: `item${x.danger ? ' danger' : ''}`, text: x.text, onclick: run(x.fn) })),
      el('div', { class: 'row' }, el('button', { id: 'ask-no', class: 'grow', text: L.cancel, onclick: closeSheet }),
        o.yes ? el('button', { id: 'ask-yes', class: `grow ${o.primary ? 'primary' : 'danger-solid'}`, text: o.yes, onclick: run(o.fn) }) : null));
    ui.sheet.replaceChildren(box);
    ui.sheet.hidden = false;
    (box.querySelector(o.items ? '.item' : '#ask-no') || box).focus();
  }
  function closeSheet() {
    if (ui.sheet.hidden) return;
    ui.sheet.hidden = true;
    ui.sheet.replaceChildren();
    S.sheet = null;
    if (S.sheetBack && S.sheetBack.isConnected) S.sheetBack.focus({ preventScroll: true });
  }

  const waiting = () => ((S.state && S.state.playlist) || []).filter((x) => x.st === 'pending' || x.st === 'cued');
  // On a phone Next asks first; the question goes away when something else is on air or next by then.
  function goNext() {
    if (S.kind !== 'phone') { send('next'); return; }
    const mark = () => { const s = S.state || {}; const w = waiting()[0]; return JSON.stringify([s.now && s.now.title, s.now && s.now.player, w && w.id]); };
    const was = mark(), nx = waiting()[0], n = (S.state || {}).now;
    openSheet({ title: L.nextAsk, sub: nx ? [nx.title, nx.artist].filter(Boolean).join(' · ') : '', text: n ? L.nextAsk2(n.title) : '', yes: L.nextYes, primary: true, fn: () => send('next'), valid: () => mark() === was });
  }
  function askStop() { openSheet({ text: L.stopAsk, yes: L.stopYes, fn: () => send('stop') }); }

  function rowSheet(x) {
    const rows = [x.id];
    openSheet({ title: x.title, sub: [x.artist, x.cat, fmt(x.lenMs || 0), x.start].filter(Boolean).join(' · '), valid: () => allRows().some((r) => r.id === x.id && movable(r)), items: [
      { text: L.toNext, fn: () => send('move', { rows, where: 'next' }, `${L.cmdNames.move}: ${x.title}`) },
      { text: L.moveTap, fn: () => { S.moving = { id: x.id, title: x.title }; render(); } },
      { text: L.toEnd, fn: () => send('move', { rows, where: 'end' }, `${L.cmdNames.move}: ${x.title}`) },
      { text: L.insertBefore, fn: () => insertBefore(x) },
      { text: L.removeRow, danger: true, fn: () => send('remove', { rows }, `${L.cmdNames.remove}: ${x.title}`) }] });
  }
  function insertBefore(x) {
    S.insertAt = { id: x.id, title: x.title, start: x.start };
    S.sel.clear();
    openTab('lib');
    if (S.kind === 'wide') ui.searchIn.focus();
  }

  // ---- Drawing ---------------------------------------------------------------------------------------------------

  // A button the device has no right to is not drawn; one that does not work just now is disabled, with the reason.
  function button(text, cls, right, live, onclick, title) {
    if (!can(right)) return null;
    const st = S.state || {};
    const allowed = (!live || st.live) && !S.locked && fresh();
    return el('button', { class: cls, disabled: !allowed, title: (live && !st.live ? L.liveOff : '') || title, onclick, text });
  }

  // Puts the wanted children in place and leaves alone the ones that are already there.
  function sync(parent, nodes) {
    let at = parent.firstChild;
    for (const n of nodes) {
      if (n === at) { at = at.nextSibling; continue; }
      parent.insertBefore(n, at);
    }
    while (at) { const nx = at.nextSibling; at.remove(); at = nx; }
  }
  // The rows on screen stay where they are when the list is redrawn: the scroll follows the way most of them moved, so neither a moved
  // row nor new rows above change what is being looked at. (The browser's own scroll anchoring is off in the style sheet: it follows
  // the redrawn rows and jumps.)
  function keepPlace(list, rows, change) {
    const top = list.scrollTop, bottom = top + list.clientHeight, seen = [];
    if (top > 0) for (const [key, n] of rowNodes) if (n.e.parentNode === list && n.e.offsetTop + n.e.offsetHeight > top && n.e.offsetTop < bottom) seen.push([key, n.e.offsetTop]);
    change();
    const by = seen.filter(([key]) => rows.has(key)).map(([key, y]) => rows.get(key).e.offsetTop - y).sort((a, b) => a - b);
    const want = top + (by.length ? by[by.length >> 1] : 0);
    if (top > 0 && list.scrollTop !== want) list.scrollTop = want;
  }
  // Rebuilding a part must not throw away the keyboard focus.
  function fill(parent, ...kids) {
    const id = document.activeElement && parent.contains(document.activeElement) ? document.activeElement.id : '';
    parent.replaceChildren(...kids.flat().filter(Boolean));
    const back = id && document.getElementById(id);
    if (back) back.focus({ preventScroll: true });
  }

  function render() {
    if (!S.dev) return;
    place();
    const st = S.state || {};
    ui.station.textContent = st.station || '';
    ui.onAir.hidden = !st.now || !fresh();
    ui.main.classList.toggle('old', !!S.state && !fresh());      // without fresh data nothing may look as if it were on air now
    const hl = st.health || {};
    ui.alarm.hidden = !hl.emergency;
    ui.alarm.textContent = `${L.emergency}: ${hl.emergency || ''}`;
    let connCls = 'conn bad', connText = L.connNone;
    if (S.bad) connText = L.connBad;
    else if (fresh()) { connCls = 'conn ok'; connText = L.connOk; }
    else if (S.state) connText = L.connStale;
    ui.conn.title = S.error && !fresh() ? S.error : '';
    ui.conn.className = connCls;
    if (ui.connText.textContent !== connText) ui.connText.textContent = connText;
    const r = [...rights()].map((x) => L.rights[x] || x);
    ui.devName.textContent = S.dev.name;
    ui.devInfo.textContent = `${S.dev.name}${r.length ? ' · ' + r.join(', ') : ''}`;
    ui.lockBtn.textContent = S.locked ? L.unlock : L.lock;
    ui.lockBtn.setAttribute('aria-pressed', String(S.locked));
    ui.lockBtn.hidden = !['playlist', 'live', 'stop'].some(can);
    ui.lockNote.hidden = !S.locked;
    const sk = Math.round(skew() / 1000);
    ui.clock.hidden = !(S.state && sk > 10);
    ui.clock.textContent = L.clock(sk);
    if (S.sheet && (!fresh() || (S.sheet.valid && !S.sheet.valid()))) closeSheet();
    const bad = !!(hl.emergency || hl.db === false || hl.missing || hl.rec === false || (hl.stream && (hl.stream.error || hl.stream.on < hl.stream.active)));
    for (const b of ui.tabs.children) if (b.dataset.tab === 'status') { b.classList.toggle('alert', bad); b.title = bad ? L.attention : ''; }
    // Each part is rebuilt only when what it shows has changed: a button that is replaced under the mouse would
    // swallow the click, and a drag would break.
    const common = [fresh(), S.locked, [...rights()].join(), !!st.live, S.kind];
    const now = st.now ? [st.now.title, st.now.artist, st.now.player] : null;
    const next = waiting()[0], nx = next ? [next.title, next.artist] : null;
    const f = st.hour && st.hour.fix;
    ui.main.hidden = studio.section() !== 'air';
    ui.setBtn.hidden = S.kind !== 'wide' || studio.section() !== 'air';
    studio.render();
    ui.main.hidden = studio.section() !== 'air';
    memo('time', [!!st.hour, f && [f.at, f.title, Math.round(f.diffMs / 1000), f.ok]], renderTime);
    memo('players', [common, (st.players || []).map((p) => [p.p, p.title, p.artist, p.st, p.durMs, p.mixMs, startOf(p)]), now], renderPlayers);
    memo('status', [common, hl, st.hour ? 1 : 0], renderStatus);
    memo('ctl', [common, st.mode, st.fixAuto, st.emg, nx], renderCtl);
    memo('mini', [common, now], renderMini);
    if (!S.drag) memo('pl', [common, st.playlist, st.pl, S.extra.length, S.extraAt, [...S.sel], S.moving, S.insertAt], renderPlaylist);
    memo('cmds', S.pending.map((p) => [p.seq, p.st, p.msg]), renderCmds);
    memo('res', [common, S.lib.id, S.lib.items.length, S.lib.n, S.lib.busy, S.lib.error, S.insertAt], renderResults);
    memo('carts', [common, st.carts, S.wall, (st.cartsOn || []).map((c) => [c.w, c.s])], renderCarts);
    if (S.tab === 'lib' && fresh() && S.lib.n < 0 && !S.lib.busy && !S.lib.error) openLibrary();
    tick();
  }

  const memos = {};
  function memo(name, inputs, fn) {
    const key = JSON.stringify(inputs);
    if (memos[name] === key) return;
    memos[name] = key;
    fn();
  }

  function renderTime() {
    const st = S.state || {};
    ui.day = el('span', { class: 'day' });
    ui.hourLeft = st.hour ? el('strong', {}) : null;
    const f = st.hour && st.hour.fix;
    const d = f ? (Math.abs(f.diffMs) < 1500 ? L.exact : `${fmt(Math.abs(f.diffMs))} ${f.diffMs > 0 ? L.missing : L.over}`) : '';
    fill(ui.time, el('div', { class: 'row' }, ui.day, el('span', { class: 'grow' }), st.hour ? el('span', { class: 'hourend' }, el('span', { class: 'muted', text: L.hourEnd }), ui.hourLeft) : null),
      f ? el('div', { class: `row fix ${f.ok ? 'okc' : 'badc'}`, id: 'fixline' }, el('span', { class: 'grow cut', text: `${L.fixPt} ${f.at} ${f.title}` }), el('strong', { text: d })) : null);
  }

  // When a player's item is due, from the playlist.
  const startOf = (p) => { const x = p.st === 'playing' || p.st === 'leaving' ? null : waiting().find((r) => r.player === p.p); return x ? x.start : ''; };

  // One card per player with its own time, progress, mix point and commands, as on the players in the studio.
  function renderPlayers() {
    const st = S.state || {};
    ui.pt = {};
    const cards = (st.players || []).filter((p) => p.st !== 'empty' || S.kind === 'wide').map((p) => {
      const on = p.st === 'playing' || p.st === 'leaving';
      const main = st.now && st.now.player === p.p;
      const t = ui.pt[p.p] = { left: el('span', { class: 'left' }) };
      const b = (cmd, text, right, cls, title) => { const x = button(text, cls || '', right, true, () => send(cmd, { player: p.p }, `${p.p}: ${L.cmdNames[cmd]}`), title); if (x) x.id = `p-${cmd}-${p.p}`; return x; };
      const acts = (p.st === 'empty' ? [] : on ? (p.st === 'playing' ? [b('fade', L.fade, 'stop', 'grow')] : [])
        : [b('play', L.play, 'live', 'grow'), p.st === 'paused' ? b('cue', L.cue, 'live', '', L.cueHelp) : null]).filter(Boolean);
      const kids = [el('div', { class: 'row' }, el('span', { class: `chip ${p.p}`, text: p.p }), el('strong', { class: `pst ${p.st}`, text: L.pst[p.st] || p.st }), el('span', { class: 'grow' }), p.st === 'empty' ? null : t.left)];
      if (p.st !== 'empty') kids.push(el('div', { class: 'ptitle cut', text: p.title || '' }), el('div', { class: 'artist cut', text: p.artist || '\u00a0' }));
      if (on) {
        const bar = el('div', { class: 'bar' }, t.fill = el('span'));
        if (p.mixMs && p.durMs) {   // the mix point (through CSSOM: the CSP allows no inline style)
          const mark = el('i', { title: L.mixPt });
          mark.style.left = `${Math.min(100, (100 * p.mixMs) / p.durMs)}%`;
          bar.append(mark);
          t.mix = el('span', { class: 'muted small mix' });
        }
        kids.push(bar);
      }
      const due = !on && startOf(p) ? el('span', { class: 'muted small', text: L.dueAt(startOf(p)) }) : null;
      if (acts.length || t.mix || due) kids.push(el('div', { class: 'row acts' }, ...acts, t.mix, acts.length ? null : due));
      return el('section', { class: `card pad player${main ? ' main' : ''}${p.st === 'empty' ? ' empty' : ''}` }, ...kids);
    });
    if (!cards.length) cards.push(el('section', { class: 'card pad muted', text: S.state ? L.idle : L.connecting }));
    fill(ui.players, cards);
  }

  function renderStatus() {
    const st = S.state || {}, hl = st.health || {};
    const line = (ok, text) => el('div', { class: `sline ${ok ? 'ok' : 'bad'}`, text });
    const out = [];
    if (hl.emergency) out.push(line(false, `${L.emergency}: ${hl.emergency}`));
    if (hl.db === false) out.push(line(false, L.dbOff));
    if (hl.stream) out.push(line(!hl.stream.error && hl.stream.on === hl.stream.active, `Stream ${hl.stream.on} / ${hl.stream.active}`));
    if (hl.rec !== undefined) out.push(line(hl.rec, hl.rec ? L.rec : L.recOff));
    if (hl.missing) out.push(line(false, L.files(hl.missing)));
    if (!out.length) out.push(line(true, L.allFine));
    fill(ui.status, el('span', { class: 'cap', text: L.tabs.status }), out);
  }

  // The big Next (with the name of the next item), Stop, the mode and the auto timing, as in the studio's playback control.
  function renderCtl() {
    const st = S.state || {};
    if (!can('live') && !can('stop')) {
      ui.ctl.hidden = !!S.state && can('playlist');
      fill(ui.ctl, S.state && fresh() ? [el('strong', { text: L.viewOnly }), el('p', { class: 'muted', text: L.viewOnlyHelp })] : [el('span', { class: 'muted', text: L.connecting })]);
      return;
    }
    ui.ctl.hidden = false;
    const nx = waiting()[0];
    const nextBtn = button('', 'primary nextbtn', 'live', true, goNext);
    if (nextBtn) { nextBtn.id = 'btn-next'; nextBtn.append(el('span', { text: L.next }), el('small', { text: nx ? nx.title || '' : '\u00a0' })); }
    // The same three modes as in the studio; when the studio would ask back now (modeGuard), this page asks too.
    const names = { manual: L.modeManual, assist: L.modeAssist, auto: L.modeAuto };
    const setModeTo = (kind, confirm) => send('mode', { kind, confirm }, `${L.cmdNames.mode}: ${names[kind]}`);
    const modeBtn = (kind) => {
      const b = button(names[kind], kind === st.mode ? 'on' : '', 'live', true, () => {
        const s = S.state || {};
        if (kind === s.mode) return;
        if (s.modeGuard) openSheet({ text: L.modeAsk(names[kind]), yes: L.modeYes, fn: () => setModeTo(kind, true), valid: () => S.state.mode !== kind });
        else setModeTo(kind, false);
      });
      if (b) { b.id = 'mode-' + kind; b.setAttribute('aria-pressed', String(kind === st.mode)); }
      return b;
    };
    const stopBtn = button(L.stop, 'danger grow', 'stop', true, askStop);
    if (stopBtn) stopBtn.id = 'btn-stop';
    // The fixed-point auto timing master switch (persistent; the same as the button in the studio).
    const fixBtn = st.fixAuto === undefined ? null : button(`${L.fixAuto}: ${st.fixAuto ? L.fixOn : L.fixOff}`, 'grow', 'live', true, () => send('fixauto', { on: !st.fixAuto }));
    if (fixBtn) { fixBtn.id = 'btn-fix'; fixBtn.setAttribute('aria-pressed', String(!!st.fixAuto)); }
    // The emergency programme, if the studio has one set up.
    const em = st.emg;
    const emgBtn = em ? button(em.on ? L.emgBack : L.emgStart, em.on ? 'primary grow' : 'danger grow', 'live', true, () => openSheet({ text: em.on ? L.emgBackAsk : L.emgAsk,
      yes: em.on ? L.emgBack : L.emgStart, fn: () => send('emergency', { on: !em.on }), valid: () => S.state.emg && S.state.emg.on === em.on })) : null;
    if (emgBtn) emgBtn.id = 'btn-emg';
    fill(ui.ctl, !st.live && S.state ? el('div', { class: 'livehint', text: L.liveOffHint }) : null, nextBtn,
      can('live') ? el('div', { class: 'seg', role: 'group', 'aria-label': L.mode }, modeBtn('manual'), modeBtn('assist'), modeBtn('auto')) : null,
      el('div', { class: 'row' }, stopBtn, fixBtn), emgBtn ? el('div', { class: 'row' }, emgBtn) : null);
  }

  function renderMini() {
    const n = (S.state || {}).now;
    ui.miniLeft = n ? el('strong', { class: 'left' }) : null;
    const b = button(L.next, 'primary', 'live', true, goNext);
    if (b) b.id = 'mini-next';
    fill(ui.mini, n && n.player ? el('span', { class: `chip ${n.player}`, text: n.player }) : null,
      el('span', { class: 'grow cut2' }, el('strong', { class: 'cut', text: n ? n.title || '' : L.idle }), ui.miniLeft), b);
  }

  function tick() {
    const st = S.state;
    if (!st) return;
    const since = fresh() ? Date.now() - S.gotAt : 0;
    if (st.hour && ui.hourLeft) ui.hourLeft.textContent = fmt(Math.max(0, st.hour.leftMs - since));
    if (ui.day) {
      const s = Math.floor((((st.dayMs || 0) + since) % 86400000) / 1000);
      ui.day.textContent = st.dayMs === undefined ? '--:--:--' : [s / 3600, (s / 60) % 60, s % 60].map((x) => String(Math.floor(x)).padStart(2, '0')).join(':');
      ui.day.classList.toggle('stale', !fresh());
    }
    const n = st.now;
    // End warning, as in the studio: the last seconds before the end (in Auto mode before the next item starts).
    let warn = false, lit = false;
    const w = st.warn;
    if (n && w && w.s) {
      const left = (n.endMs >= 0 ? n.endMs : n.durMs - n.posMs) - (st.playing !== false ? since : 0);
      warn = left > 0 && left <= w.s * 1000;
      lit = warn && (!w.p || left % w.p >= w.p / 2);
    }
    const colour = (e, on) => {
      e.classList.toggle('warn', on && warn);
      e.style.color = on && lit ? w.t : on && warn ? w.c : '';
      e.style.backgroundColor = on && lit ? w.c : '';
    };
    for (const p of st.players || []) {
      const t = ui.pt && ui.pt[p.p];
      if (!t || p.st === 'empty') continue;
      const on = p.st === 'playing' || p.st === 'leaving';
      const pos = Math.min(p.durMs || 0, (p.posMs || 0) + (on ? since : 0));
      t.left.textContent = on ? '\u2212' + fmt(p.durMs - pos) : fmt((p.durMs || 0) - (p.st === 'ready' ? p.cueMs || 0 : pos));
      const main = !!n && n.player === p.p;
      colour(t.left, main);
      if (t.fill) {
        t.fill.style.width = `${p.durMs ? Math.min(100, (100 * pos) / p.durMs) : 0}%`;
        t.fill.style.backgroundColor = main && lit ? w.c : '';
      }
      if (t.mix) t.mix.textContent = p.mixMs > pos ? L.mixIn(fmt(p.mixMs - pos)) : L.mixPt;
      if (main && ui.miniLeft) { ui.miniLeft.textContent = t.left.textContent; colour(ui.miniLeft, true); }
    }
    for (const c of st.cartsOn || []) {
      const e = ui.cartLeft && ui.cartLeft[`${c.w}/${c.s}`];
      if (e) e.textContent = c.loop ? '\u21bb' : '\u2212' + fmt(Math.max(0, c.leftMs - since));
    }
  }

  const movable = (x) => x.st === 'pending' || x.st === 'cued';
  let rowNodes = new Map();
  function renderPlaylist() {
    const st = S.state || {};
    const rows = allRows();
    const editable = can('playlist') && !S.locked && fresh();
    const known = new Map(rows.map((x) => [x.id, x]));
    for (const id of [...S.sel]) if (!known.has(id) || !movable(known.get(id))) S.sel.delete(id);
    if (S.moving && (!known.has(S.moving.id) || !movable(known.get(S.moving.id)))) S.moving = null;
    if (S.insertAt && (!known.has(S.insertAt.id) || !movable(known.get(S.insertAt.id)))) S.insertAt = null;
    const jump = el('button', { id: 'btn-jump', text: L.jump, onclick: () => { const e = ui.list.querySelector('.playing') || ui.list.firstChild; if (e) ui.list.scrollTop = Math.max(0, e.offsetTop - 60); } });
    const undo = button(L.undo, '', 'playlist', false, () => send('undo'));
    if (undo) undo.id = 'btn-undo';
    if (S.kind === 'phone') { jump.textContent = L.tabs.air; jump.setAttribute('aria-label', L.jump); }
    fill(ui.plHead, S.kind === 'wide' || S.kind === 'land' ? el('strong', { text: L.playlist }) : null,
      el('span', { class: 'muted small', text: st.pl ? L.waiting(st.pl.wait, L.span(st.pl.waitMs)) : '' }), el('span', { class: 'grow' }), jump, undo);
    ui.plNote.hidden = !S.moving;
    if (S.moving) fill(ui.plNote, el('span', { class: 'grow', text: L.moveNote(S.moving.title) }), el('button', { text: L.cancel, onclick: () => { S.moving = null; render(); } }));
    const drag = editable && !touch();
    ui.plFoot.hidden = !drag;
    ui.plFoot.textContent = L.plHelp;

    const nodes = [], cache = new Map();
    const node = (key, sig, make) => {
      const old = rowNodes.get(key);
      const n = old && old.sig === sig ? old : { sig, e: make() };
      cache.set(key, n);
      nodes.push(n.e);
    };
    const last = S.sel.size ? rows.reduce((a, x, i) => (S.sel.has(x.id) ? i : a), -1) : -1;
    let hour = '', hours = 0;
    rows.forEach((x, i) => {
      const h = (x.start || '').slice(0, 2);
      if (h && h !== hour) { hour = h; node(`h${hours++}`, h, () => el('div', { class: 'hour', text: `${h}:00 \u2013 ${String((+h + 1) % 24).padStart(2, '0')}:00` })); }
      node(x.id, JSON.stringify([x, S.sel.has(x.id), editable, drag, S.moving && [S.moving.id], S.insertAt && S.insertAt.id === x.id]), () => plRow(x, editable, drag));
      if (i === last && editable) node('sel', JSON.stringify([[...S.sel], common0()]), selBar);
    });
    const left = (st.pl ? st.pl.n : rows.length) - rows.length;
    node('end', JSON.stringify([left > 0, drag]), () => el('div', { class: 'dropend muted small', text: left > 0 ? L.loading : '',
      ondragover: (e) => { if (S.drag) e.preventDefault(); }, ondrop: (e) => { e.preventDefault(); dropOn('end'); } }));
    ui.list.classList.toggle('touch', touch() && can('playlist'));
    ui.list.classList.toggle('noacts', !can('playlist'));
    keepPlace(ui.list, cache, () => sync(ui.list, nodes));
    rowNodes = cache;
    // A short list on a tall screen: there is nothing to scroll, so the rest is asked for at once.
    if (left > 0 && ui.list.clientHeight && ui.list.scrollHeight < ui.list.clientHeight + 600) moreRows();
  }
  const common0 = () => [fresh(), S.locked, [...rights()].join()];

  function plRow(x, editable, drag) {
    const can2 = editable && movable(x);
    const pl = x.player ? ' · ' + x.player : '';
    const stText = x.st === 'playing' ? L.playing + pl : x.st === 'cued' ? L.cued + pl : x.st === 'played' ? L.played : x.st === 'skipped' ? L.skipped
      : x.ovr ? x.ovr : x.fixed ? `${L.fixed} ${x.fixed}` : '';
    const dot = el('span', { class: 'dot' });
    if (/^#[0-9a-fA-F]{6}$/.test(x.cc || '')) dot.style.backgroundColor = x.cc;
    const row = el('div', { class: `plrow ${x.st}${x.ovrSkip ? ' ovrskip' : ''}${x.fixed ? ' fixed' : ''}${S.sel.has(x.id) ? ' sel' : ''}${S.moving && S.moving.id === x.id ? ' moving' : ''}${S.moving && can2 && S.moving.id !== x.id ? ' target' : ''}${S.insertAt && S.insertAt.id === x.id ? ' insert' : ''}`,
      draggable: drag && can2 ? 'true' : null,
      onclick: (e) => {
        if (!can2) return;
        if (S.moving) { const m = S.moving; if (m.id === x.id) return; S.moving = null; send('move', { rows: [m.id], where: x.id }, `${L.cmdNames.move}: ${m.title}`); render(); return; }
        if (!touch()) select(x.id, e);
      },
      ondragstart: (e) => { S.drag = S.sel.has(x.id) ? [...S.sel] : [x.id]; e.dataTransfer.effectAllowed = 'move'; e.dataTransfer.setData('text/plain', ''); },
      ondragend: () => { S.drag = null; render(); },
      ondragover: (e) => { if (S.drag && can2) { e.preventDefault(); row.classList.add('over'); } },
      ondragleave: () => row.classList.remove('over'),
      ondrop: (e) => { e.preventDefault(); row.classList.remove('over'); if (can2) dropOn(x.id); } },
      el('span', { class: 'num when' }, (x.start || '').slice(0, 5), el('span', { class: 'sec', text: (x.start || '').slice(5) })), dot,
      el('span', { class: 'two' }, el('span', { class: 'ttl', text: x.title || '' }), el('span', { class: 'art', text: x.artist || x.cat || '' })),
      el('span', { class: 'muted small cat cut', text: x.cat || '' }),
      el('span', { class: 'st', text: stText }), el('span', { class: 'num len', text: fmt(x.lenMs || 0) }),
      touch() && can('playlist') ? (movable(x) ? el('button', { class: 'more', disabled: !editable, 'aria-label': `${x.title}: ${L.rowActions}`, text: '\u2022\u2022\u2022', onclick: (e) => { e.stopPropagation(); rowSheet(x); } }) : el('span')) : null);
    return row;
  }

  function selBar() {
    const ids = [...S.sel];
    const act = (text, fn, cls) => button(text, `small-btn ${cls || ''}`, 'playlist', false, fn);
    const move = (where) => () => { send('move', { rows: ids, where }, `${L.cmdNames.move} (${ids.length})`); S.sel.clear(); render(); };
    const first = allRows().find((x) => S.sel.has(x.id));
    return el('div', { class: 'selbar' }, el('span', { text: L.selected(ids.length) }), act(L.toNext, move('next')), act(L.toEnd, move('end')),
      act(L.insertAbove, () => insertBefore(first)), act(L.remove, removeSel, 'danger'));
  }

  const kMaxSel = 50;       // Éter takes at most this many rows in one command
  function select(id, e) {
    const pend = allRows().filter(movable);
    if (e.shiftKey && S.anchor !== null) {
      const a = pend.findIndex((x) => x.id === S.anchor), b = pend.findIndex((x) => x.id === id);
      if (a >= 0 && b >= 0) for (let i = a; ; i += a < b ? 1 : -1) { if (S.sel.size < kMaxSel) S.sel.add(pend[i].id); if (i === b) break; }
    } else if (e.ctrlKey || e.metaKey) {
      if (S.sel.has(id)) S.sel.delete(id); else if (S.sel.size < kMaxSel) S.sel.add(id);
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
    fill(ui.cmds, S.kind === 'wide' ? null : el('span', { class: 'cap', text: L.tabs.cmds }), S.pending.length ? null : el('p', { class: 'muted small', text: L.noCmds }),
      S.pending.map((p) => el('div', { class: 'cmd' }, el('span', { class: 'num muted', text: p.time }), el('span', { class: 'grow', text: p.label }),
        el('span', { class: `cst ${p.st}`, text: cmdText(p) }))));
  }

  function renderResults() {
    const l = S.lib, at = S.insertAt;
    ui.libNote.hidden = !at;
    if (at) fill(ui.libNote, el('span', { class: 'grow', text: L.insertNote(at.title, (at.start || '').slice(0, 5)) }), el('button', { text: L.ready, onclick: () => { S.insertAt = null; if (tabsFor(S.kind).includes('playlist')) S.tab = 'playlist'; showTab(); render(); } }));
    ui.libCount.textContent = l.error ? l.error : l.n >= 0 ? L.count(l.n.toLocaleString(document.documentElement.lang)) : L.loading;
    if (l.n === 0 && !l.busy) { ui.results.replaceChildren(el('p', { class: 'muted pad', text: L.noHit })); return; }
    const top = ui.results.scrollTop;
    ui.results.replaceChildren(...l.items.map((it) => {
      const add = (where, text, aria) => { const b = button(text, 'small-btn', 'playlist', false, () => send('add', { item: it.id, where }, `${L.cmdNames.add}: ${it.title}`)); if (b) b.setAttribute('aria-label', `${it.title}: ${aria}`); return b; };
      const dot = el('span', { class: 'dot' });
      if (/^#[0-9a-fA-F]{6}$/.test(it.cc || '')) dot.style.backgroundColor = it.cc;
      return el('div', { class: 'hit' }, dot, el('span', { class: 'two' }, el('span', { class: 'ttl', text: it.title || '' }), el('span', { class: 'art', text: [it.artist, fmt(it.lenMs || 0)].filter(Boolean).join(' · ') })),
        ...(at ? [add(at.id, L.insertHere, L.insertHere)] : [add('next', L.nextShort, L.toNext), add('end', L.endShort, L.toEnd)]));
    }), l.items.length < l.n ? el('p', { class: 'muted small pad', text: L.loading }) : '');
    ui.results.scrollTop = top;
  }

  function renderCarts() {
    const walls = (S.state && S.state.carts) || [];
    ui.cartLeft = {};
    if (!walls.length) { fill(ui.carts, el('p', { class: 'muted', text: L.noCarts })); return; }
    if (!walls.some((w) => w.id === S.wall)) S.wall = walls[0].id;
    const on = new Set((S.state.cartsOn || []).map((c) => `${c.w}/${c.s}`));
    const sel = el('select', { id: 'wall', class: 'grow', 'aria-label': L.wall, onchange: (e) => { S.wall = Number(e.target.value); render(); } },
      ...walls.map((w) => el('option', { value: w.id, selected: w.id === S.wall, text: w.name })));
    const stop = button(L.cartsStop, '', 'live', true, () => send('cartstop'));
    if (stop) { stop.id = 'cart-stop'; if (!on.size) stop.disabled = true; }
    const wall = walls.find((w) => w.id === S.wall);
    fill(ui.carts, el('div', { class: 'row' }, sel, stop),
      el('div', { class: 'carts' }, ...(wall.cartSlots || wall.slots || []).map((c) => {
        const key = `${wall.id}/${c.s}`;
        const b = button('', `cart${on.has(key) ? ' playing' : ''}`, 'live', true, () => send('cart', { wall: wall.id, slot: c.s }, `${L.cmdNames.cart}: ${c.label || c.s + 1}`));
        if (!b) return null;
        b.id = `cart-${c.s}`;
        b.append(el('span', { class: 'clabel', text: c.label || String(c.s + 1) }));
        if (on.has(key)) b.append(ui.cartLeft[key] = el('span', { class: 'num' }));
        else if (/^#[0-9a-fA-F]{6}$/.test(c.color || '')) { b.style.borderColor = c.color + '80'; b.style.backgroundColor = c.color + '33'; }
        return b;
      })));
  }

  // ---- Start -----------------------------------------------------------------------------------------------------

  (async () => {
    if (!C || !window.indexedDB || !window.crypto || !crypto.getRandomValues) { app.replaceChildren(el('p', { class: 'boot', text: L.noCrypto })); return; }
    start().catch((e) => app.replaceChildren(el('p', { class: 'boot', text: e.message })));
  })();
})();
