// Éter browser studio: the Schedule (Ütemezés) page: week grid, playlist generation and clock editing. log.js owns the section
// switch and hands this file what it needs. Everything is built with textContent, never from received markup. The page changes
// nothing by itself: every change is a signed command and what it shows is read back from Éter. Protocol: docs/remote-control.md.
'use strict';

window.EterSched = (ctx) => {
  const { el, ask, send, can, fresh, openSheet, openLog, redraw, S, lang } = ctx;

  const HU = {
    grid: 'Heti rács', clocks: 'Órasémák', gridSel: 'Heti rács', today: 'ma érvényes', makeActive: 'Legyen ez az aktív',
    otherActive: 'Az aktív rács most nem érvényes: időszak írja felül (a stúdióban állítható).', gen: 'Playlistek generálása…', genShort: 'Generálás',
    days: ['Hétfő', 'Kedd', 'Szerda', 'Csütörtök', 'Péntek', 'Szombat', 'Vasárnap'], dayMark: 'ma',
    gridHint: 'Kattintás vagy húzás jelöl ki órákat; Ctrl hozzáad a kijelöléshez. A nap neve az egész napot, az óra az egész hetet jelöli ki.',
    selected: (n) => `Kijelölve: ${n} óra`, nothing: 'Jelölj ki órákat a rácsban.', assign: 'Séma hozzárendelése', clear: 'Kiürítés', assignShort: (n) => `Séma (${n} óra)`,
    undo: 'Visszavonás', gridNote: 'A rács módosítása a már elkészült playlisteket nem írja át; ahhoz generálj újra.', studioOnly: 'Csak a stúdióban: új rács, rácsok időszakai, szabályok.',
    noClock: 'Még nincs óraséma.', prevDay: 'Előző nap', nextDay: 'Következő nap', emptyCell: 'nincs séma',
    newClock: 'Új', copy: 'Másolat', del: 'Törlés', name: 'A séma neve', color: 'Szín', custom: 'jelenlegi', fill: 'Kitöltés a fix pontok előtt ebből',
    fillGeneral: 'az általános beállítás szerint', fillPrev: 'az előtte szóló zene kategóriája', fillOwn: 'a séma kitöltő kategóriája',
    length: (t) => `Becsült hossz: ${t}`, add: '+ Elem', up: 'Feljebb', down: 'Lejjebb', dup: 'Kettőzés', start: 'Kezdés ≈', type: 'Típus', source: 'Forrás', count: 'Darab',
    move: 'Áthelyezés', dragHint: 'A sorok húzással is átrendezhetők.', noSlots: 'A sémában még nincs elem.', dirtyHint: 'Előbb mentsd vagy vesd el a megkezdett módosítást.',
    injects: (t) => `Beszórás: ${t}`, weightsNote: 'Az arányok és a beszórás itt látszik, de a stúdióban szerkeszthető; mentéskor megmarad.',
    delClock: (n) => `Törlöd a(z) „${n}” órasémát? A heti rácsból is kikerül. Ez nem vonható vissza.`, delRows: (n) => `Törlöd a kijelölt ${n} elemet?`,
    newTitle: 'Új óraséma', copyTitle: 'Óraséma másolása', copyName: (n) => `${n} – másolat`, ok: 'Rendben', cancel: 'Mégse', close: 'Bezárás',
    elem: 'A kijelölt elem', save: 'Mentés', discard: 'Elvetés', discardAsk: 'A megkezdett módosítás nincs elmentve. Elveted?', discardYes: 'Elvetés',
    changed: 'A séma közben változott; a mentés ezt nem írja felül. Vesd el, és módosítsd újra.',
    types: { category: 'Kategória', item: 'Konkrét elem', fill: 'Kitöltés', note: 'Jegyzet', ads: 'Reklámblokk', hooks: 'Hook-ajánló' },
    typeLong: { category: 'Kategóriából, véletlenszerűen', item: 'Konkrét elem', fill: 'Kitöltés a következő fix pontig', note: 'Jegyzet (csak felirat)', ads: 'Reklámblokk (a Reklám oldalról)', hooks: 'Hook-ajánló (számok részletei)' },
    category: 'Kategória', weighted: 'Arányok szerint (a stúdióban szerkeszthető)', upTo: 'legfeljebb, amennyi elfér', own: 'csak a saját elemei',
    item: 'Elem', pick: 'Elem választása…', noItem: '(nincs kiválasztva)', note: 'Felirat', search: 'Keresés: előadó, cím', noHit: 'Nincs találat',
    blockNo: 'Blokkhely sorszáma', group: 'Blokkcsoport', back: 'Visszafelé: a következő fix pontnál érjen véget', fixed: 'Fix időpont az órán belül', at: 'Perc:másodperc',
    fixMode: 'Fix időpont típusa', fixGeneral: 'Mint az általános szabály', fixHard: 'HARD: az időben kiúsztat', fixSoft: 'SOFT: megvárja a szólót',
    later: 'Később indulhat', earlier: 'Korábban indulhat', asGeneral: 'mint az általános', any: 'bármennyivel', minutes: (n) => `${n} perc`,
    emin: 'Energia ettől', emax: 'eddig', anything: 'bármi', drop: 'Kihagyható', drops: ['automatikus (az általános szabály)', 'soha nem marad ki', 'elsőként marad ki'],
    sweeper: 'Sweeper az átmenetre', none: 'nincs', duck: 'Alatta a zene (dB)', transIn: 'Átmenet: belépés', transOut: 'Átmenet: kilépés',
    ins: ['Automatikus', 'Egymás után', 'Az előző végére', 'Kiúsztatja az előzőt'], outs: ['Automatikus', 'Egymás után', 'A következő intrójára'],
    align: 'Igazítás az intróhoz', aligns: ['a vége az intró végére esik', 'a számmal együtt indul'],
    hCount: 'Számok száma', hPick: 'Számok kiválasztása', hPicks: ['A következő számok', 'Véletlenszerűen az órából', 'Véletlenszerűen időablakból'], hWindow: 'Időablak (perc)',
    hSkip: 'Kihagyott számok', hIntro: 'Nyitó jingle', hSfx: 'Effekt a részletek között', hOutro: 'Záró jingle', hLen: 'Részlet hossza (mp)',
    hMarked: 'csak a megjelölt hookú számok', hUnique: 'egy szám csak egy ajánlóban az órán belül', oneItem: 'Konkrét elem…',
    genTitle: 'Playlistek generálása', tomorrow: 'Holnap', todayBtn: 'Ma', restWeek: 'A hét hátralévő része', nextWeek: 'Jövő hét',
    from: 'Napok: ettől', to: 'eddig', h1: 'Órák: ettől', h2: 'bezárólag', replace: 'A már elkészült órák újragenerálása',
    replaceHint: 'Kikapcsolva csak a még üres órák készülnek el. Lement és szóló óra nem változik.', genGo: (n) => `Generálás (${n} óra)`, working: 'Készül…',
    result: 'Eredmény', openLog: 'Megnyitás a Naplóban', loading: 'Betöltés…', noConn: 'Nincs friss kapcsolat az Éterrel.', back2: 'Vissza',
  };
  const EN = Object.assign({}, HU, {
    grid: 'Week grid', clocks: 'Clocks', gridSel: 'Week grid', today: 'valid today', makeActive: 'Make this the active one',
    otherActive: 'The active grid is not in force now: a period overrides it (set in the studio).', gen: 'Generate playlists…', genShort: 'Generate',
    days: ['Monday', 'Tuesday', 'Wednesday', 'Thursday', 'Friday', 'Saturday', 'Sunday'], dayMark: 'today',
    gridHint: 'Click or drag to select hours; Ctrl adds to the selection. A day name selects the whole day, an hour the whole week.',
    selected: (n) => `Selected: ${n} hours`, nothing: 'Select hours in the grid.', assign: 'Assign a clock', clear: 'Clear', assignShort: (n) => `Clock (${n} h)`,
    undo: 'Undo', gridNote: 'Changing the grid does not rewrite playlists that are ready; generate them again for that.', studioOnly: 'Studio only: new grid, grid periods, rules.',
    noClock: 'There is no clock yet.', prevDay: 'Previous day', nextDay: 'Next day', emptyCell: 'no clock',
    newClock: 'New', copy: 'Copy', del: 'Delete', name: 'Clock name', color: 'Colour', custom: 'current', fill: 'Fill before fixed points from',
    fillGeneral: 'as in the general setting', fillPrev: 'the category of the music before', fillOwn: 'the fill category of the clock',
    length: (t) => `Estimated length: ${t}`, add: '+ Element', up: 'Up', down: 'Down', dup: 'Duplicate', start: 'Start ≈', type: 'Type', source: 'Source', count: 'Count',
    move: 'Move', dragHint: 'Rows can also be dragged.', noSlots: 'The clock has no elements yet.', dirtyHint: 'Save or discard the change you started first.',
    injects: (t) => `Injections: ${t}`, weightsNote: 'Weights and injections are shown here but edited in the studio; saving keeps them.',
    delClock: (n) => `Delete the clock “${n}”? It is removed from the week grid too. This cannot be undone.`, delRows: (n) => `Delete the ${n} selected elements?`,
    newTitle: 'New clock', copyTitle: 'Copy clock', copyName: (n) => `${n} – copy`, ok: 'OK', cancel: 'Cancel', close: 'Close',
    elem: 'Selected element', save: 'Save', discard: 'Discard', discardAsk: 'The change you started is not saved. Discard it?', discardYes: 'Discard',
    changed: 'The clock has changed meanwhile; saving will not overwrite that. Discard and edit again.',
    types: { category: 'Category', item: 'Item', fill: 'Fill', note: 'Note', ads: 'Ad block', hooks: 'Hook promo' },
    typeLong: { category: 'From a category, at random', item: 'A specific item', fill: 'Fill up to the next fixed point', note: 'Note (text only)', ads: 'Ad block (from the Ads page)', hooks: 'Hook promo (song excerpts)' },
    category: 'Category', weighted: 'By weights (edited in the studio)', upTo: 'at most, as many as fit', own: 'only its own items',
    item: 'Item', pick: 'Choose item…', noItem: '(none chosen)', note: 'Text', search: 'Search: artist, title', noHit: 'No results',
    blockNo: 'Ad position number', group: 'Block group', back: 'Backwards: end at the next fixed point', fixed: 'Fixed time within the hour', at: 'Minutes:seconds',
    fixMode: 'Kind of fixed time', fixGeneral: 'As the general rule', fixHard: 'HARD: fades out on time', fixSoft: 'SOFT: waits for what plays',
    later: 'May start later', earlier: 'May start earlier', asGeneral: 'as in general', any: 'by any amount', minutes: (n) => `${n} min`,
    emin: 'Energy from', emax: 'to', anything: 'any', drop: 'May be left out', drops: ['automatic (the general rule)', 'never left out', 'left out first'],
    sweeper: 'Sweeper on the transition', none: 'none', duck: 'Music under it (dB)', transIn: 'Transition: in', transOut: 'Transition: out',
    ins: ['Automatic', 'One after the other', 'At the end of the previous', 'Fades the previous out'], outs: ['Automatic', 'One after the other', 'Over the next intro'],
    align: 'Aligned to the intro', aligns: ['ends where the intro ends', 'starts with the song'],
    hCount: 'Number of songs', hPick: 'Choosing the songs', hPicks: ['The next songs', 'At random from the hour', 'At random from a time window'], hWindow: 'Time window (min)',
    hSkip: 'Songs skipped', hIntro: 'Opening jingle', hSfx: 'Effect between excerpts', hOutro: 'Closing jingle', hLen: 'Excerpt length (s)',
    hMarked: 'only songs with a marked hook', hUnique: 'a song only in one promo per hour', oneItem: 'A specific item…',
    genTitle: 'Generate playlists', tomorrow: 'Tomorrow', todayBtn: 'Today', restWeek: 'Rest of the week', nextWeek: 'Next week',
    from: 'Days: from', to: 'to', h1: 'Hours: from', h2: 'through', replace: 'Regenerate hours that are ready',
    replaceHint: 'Off: only empty hours are generated. Aired and playing hours do not change.', genGo: (n) => `Generate (${n} hours)`, working: 'Working…',
    result: 'Result', openLog: 'Open in the Log', loading: 'Loading…', noConn: 'No fresh connection to Éter.', back2: 'Back',
  });
  const DE = Object.assign({}, EN, {
    grid: 'Wochenraster', clocks: 'Stundenuhren', gridSel: 'Wochenraster', today: 'heute gültig', makeActive: 'Als aktives festlegen',
    otherActive: 'Das aktive Raster gilt gerade nicht: ein Zeitraum hat Vorrang (im Studio einstellbar).', gen: 'Playlists erzeugen…', genShort: 'Erzeugen',
    days: ['Montag', 'Dienstag', 'Mittwoch', 'Donnerstag', 'Freitag', 'Samstag', 'Sonntag'], dayMark: 'heute',
    gridHint: 'Klicken oder ziehen markiert Stunden; Strg fügt hinzu. Der Tagesname markiert den ganzen Tag, die Uhrzeit die ganze Woche.',
    selected: (n) => `Ausgewählt: ${n} Stunden`, nothing: 'Markiere Stunden im Raster.', assign: 'Uhr zuweisen', clear: 'Leeren', assignShort: (n) => `Uhr (${n} Std.)`,
    undo: 'Rückgängig', gridNote: 'Eine Änderung am Raster schreibt fertige Playlists nicht um; dafür neu erzeugen.', studioOnly: 'Nur im Studio: neues Raster, Zeiträume, Regeln.',
    noClock: 'Es gibt noch keine Uhr.', prevDay: 'Vorheriger Tag', nextDay: 'Nächster Tag', emptyCell: 'keine Uhr',
    newClock: 'Neu', copy: 'Kopie', del: 'Löschen', name: 'Name der Uhr', color: 'Farbe', custom: 'aktuell', fill: 'Vor festen Zeiten auffüllen aus',
    fillGeneral: 'wie in der allgemeinen Einstellung', fillPrev: 'Kategorie der Musik davor', fillOwn: 'Füllkategorie der Uhr',
    length: (t) => `Geschätzte Länge: ${t}`, add: '+ Element', up: 'Nach oben', down: 'Nach unten', dup: 'Duplizieren', start: 'Beginn ≈', type: 'Typ', source: 'Quelle', count: 'Anzahl',
    move: 'Verschieben', dragHint: 'Zeilen lassen sich auch ziehen.', noSlots: 'Die Uhr hat noch keine Elemente.', dirtyHint: 'Erst die begonnene Änderung speichern oder verwerfen.',
    injects: (t) => `Einstreuungen: ${t}`, weightsNote: 'Gewichtungen und Einstreuungen werden hier angezeigt, aber im Studio bearbeitet; beim Speichern bleiben sie erhalten.',
    delClock: (n) => `Uhr „${n}“ löschen? Sie verschwindet auch aus dem Wochenraster. Das lässt sich nicht rückgängig machen.`, delRows: (n) => `Die ${n} ausgewählten Elemente löschen?`,
    newTitle: 'Neue Uhr', copyTitle: 'Uhr kopieren', copyName: (n) => `${n} – Kopie`, ok: 'OK', cancel: 'Abbrechen', close: 'Schließen',
    elem: 'Ausgewähltes Element', save: 'Speichern', discard: 'Verwerfen', discardAsk: 'Die begonnene Änderung ist nicht gespeichert. Verwerfen?', discardYes: 'Verwerfen',
    changed: 'Die Uhr wurde inzwischen geändert; Speichern überschreibt das nicht. Verwerfen und neu bearbeiten.',
    types: { category: 'Kategorie', item: 'Element', fill: 'Auffüllen', note: 'Notiz', ads: 'Werbeblock', hooks: 'Hook-Vorschau' },
    typeLong: { category: 'Aus einer Kategorie, zufällig', item: 'Bestimmtes Element', fill: 'Bis zur nächsten festen Zeit auffüllen', note: 'Notiz (nur Text)', ads: 'Werbeblock (von der Seite Werbung)', hooks: 'Hook-Vorschau (Ausschnitte)' },
    category: 'Kategorie', weighted: 'Nach Gewichtung (im Studio bearbeitbar)', upTo: 'höchstens so viele wie passen', own: 'nur eigene Elemente',
    item: 'Element', pick: 'Element wählen…', noItem: '(nicht gewählt)', note: 'Text', search: 'Suche: Interpret, Titel', noHit: 'Keine Treffer',
    blockNo: 'Nummer des Werbeplatzes', group: 'Blockgruppe', back: 'Rückwärts: zur nächsten festen Zeit enden', fixed: 'Feste Zeit in der Stunde', at: 'Minuten:Sekunden',
    fixMode: 'Art der festen Zeit', fixGeneral: 'Wie die allgemeine Regel', fixHard: 'HARD: blendet pünktlich aus', fixSoft: 'SOFT: wartet das Laufende ab',
    later: 'Darf später starten', earlier: 'Darf früher starten', asGeneral: 'wie allgemein', any: 'beliebig', minutes: (n) => `${n} Min.`,
    emin: 'Energie von', emax: 'bis', anything: 'beliebig', drop: 'Darf entfallen', drops: ['automatisch (allgemeine Regel)', 'entfällt nie', 'entfällt zuerst'],
    sweeper: 'Sweeper auf dem Übergang', none: 'keiner', duck: 'Musik darunter (dB)', transIn: 'Übergang: Einstieg', transOut: 'Übergang: Ausstieg',
    ins: ['Automatisch', 'Nacheinander', 'Auf das Ende des vorigen', 'Blendet das vorige aus'], outs: ['Automatisch', 'Nacheinander', 'Auf das nächste Intro'],
    align: 'Ausrichtung am Intro', aligns: ['endet mit dem Intro', 'startet mit dem Titel'],
    hCount: 'Anzahl der Titel', hPick: 'Auswahl der Titel', hPicks: ['Die nächsten Titel', 'Zufällig aus der Stunde', 'Zufällig aus einem Zeitfenster'], hWindow: 'Zeitfenster (Min.)',
    hSkip: 'Übersprungene Titel', hIntro: 'Opener-Jingle', hSfx: 'Effekt zwischen den Ausschnitten', hOutro: 'Schluss-Jingle', hLen: 'Länge des Ausschnitts (s)',
    hMarked: 'nur Titel mit markiertem Hook', hUnique: 'ein Titel nur in einer Vorschau pro Stunde', oneItem: 'Bestimmtes Element…',
    genTitle: 'Playlists erzeugen', tomorrow: 'Morgen', todayBtn: 'Heute', restWeek: 'Rest der Woche', nextWeek: 'Nächste Woche',
    from: 'Tage: von', to: 'bis', h1: 'Stunden: von', h2: 'einschließlich', replace: 'Fertige Stunden neu erzeugen',
    replaceHint: 'Aus: nur leere Stunden werden erzeugt. Gelaufene und laufende Stunden ändern sich nicht.', genGo: (n) => `Erzeugen (${n} Stunden)`, working: 'Wird erzeugt…',
    result: 'Ergebnis', openLog: 'Im Sendeplan öffnen', loading: 'Lade…', noConn: 'Keine aktuelle Verbindung zu Éter.', back2: 'Zurück',
  });
  const NL = Object.assign({}, EN, {
    grid: 'Weekrooster', clocks: 'Uurklokken', gridSel: 'Weekrooster', today: 'vandaag geldig', makeActive: 'Dit actief maken',
    otherActive: 'Het actieve rooster geldt nu niet: een periode gaat voor (in te stellen in de studio).', gen: 'Playlists genereren…', genShort: 'Genereren',
    days: ['Maandag', 'Dinsdag', 'Woensdag', 'Donderdag', 'Vrijdag', 'Zaterdag', 'Zondag'], dayMark: 'vandaag',
    gridHint: 'Klik of sleep om uren te selecteren; Ctrl voegt toe. De dagnaam selecteert de hele dag, het uur de hele week.',
    selected: (n) => `Geselecteerd: ${n} uur`, nothing: 'Selecteer uren in het rooster.', assign: 'Klok toewijzen', clear: 'Leegmaken', assignShort: (n) => `Klok (${n} u)`,
    undo: 'Ongedaan maken', gridNote: 'Een wijziging in het rooster herschrijft klare playlists niet; genereer ze daarvoor opnieuw.', studioOnly: 'Alleen in de studio: nieuw rooster, periodes, regels.',
    noClock: 'Er is nog geen klok.', prevDay: 'Vorige dag', nextDay: 'Volgende dag', emptyCell: 'geen klok',
    newClock: 'Nieuw', copy: 'Kopie', del: 'Verwijderen', name: 'Naam van de klok', color: 'Kleur', custom: 'huidige', fill: 'Opvullen vóór vaste tijden uit',
    fillGeneral: 'volgens de algemene instelling', fillPrev: 'de categorie van de muziek ervoor', fillOwn: 'de vulcategorie van de klok',
    length: (t) => `Geschatte duur: ${t}`, add: '+ Element', up: 'Omhoog', down: 'Omlaag', dup: 'Dupliceren', start: 'Start ≈', type: 'Type', source: 'Bron', count: 'Aantal',
    move: 'Verplaatsen', dragHint: 'Rijen zijn ook te slepen.', noSlots: 'De klok heeft nog geen elementen.', dirtyHint: 'Sla de begonnen wijziging eerst op of verwerp ze.',
    injects: (t) => `Instrooien: ${t}`, weightsNote: 'Verhoudingen en instrooien zie je hier, maar bewerk je in de studio; bij opslaan blijven ze behouden.',
    delClock: (n) => `De klok „${n}” verwijderen? Ze verdwijnt ook uit het weekrooster. Dit kan niet ongedaan worden gemaakt.`, delRows: (n) => `De ${n} geselecteerde elementen verwijderen?`,
    newTitle: 'Nieuwe klok', copyTitle: 'Klok kopiëren', copyName: (n) => `${n} – kopie`, ok: 'OK', cancel: 'Annuleren', close: 'Sluiten',
    elem: 'Geselecteerd element', save: 'Opslaan', discard: 'Verwerpen', discardAsk: 'De begonnen wijziging is niet opgeslagen. Verwerpen?', discardYes: 'Verwerpen',
    changed: 'De klok is intussen gewijzigd; opslaan overschrijft dat niet. Verwerp en bewerk opnieuw.',
    types: { category: 'Categorie', item: 'Item', fill: 'Opvullen', note: 'Notitie', ads: 'Reclameblok', hooks: 'Hookpromo' },
    typeLong: { category: 'Uit een categorie, willekeurig', item: 'Een bepaald item', fill: 'Opvullen tot de volgende vaste tijd', note: 'Notitie (alleen tekst)', ads: 'Reclameblok (van de pagina Reclame)', hooks: 'Hookpromo (fragmenten)' },
    category: 'Categorie', weighted: 'Volgens verhoudingen (in de studio te bewerken)', upTo: 'hoogstens zoveel als past', own: 'alleen eigen items',
    item: 'Item', pick: 'Item kiezen…', noItem: '(niet gekozen)', note: 'Tekst', search: 'Zoeken: artiest, titel', noHit: 'Geen resultaten',
    blockNo: 'Nummer van de reclameplek', group: 'Blokgroep', back: 'Achterwaarts: eindigen op de volgende vaste tijd', fixed: 'Vaste tijd binnen het uur', at: 'Minuten:seconden',
    fixMode: 'Soort vaste tijd', fixGeneral: 'Volgens de algemene regel', fixHard: 'HARD: fadet op tijd uit', fixSoft: 'SOFT: wacht op wat speelt',
    later: 'Mag later starten', earlier: 'Mag eerder starten', asGeneral: 'als algemeen', any: 'onbeperkt', minutes: (n) => `${n} min`,
    emin: 'Energie van', emax: 'tot', anything: 'alles', drop: 'Mag wegvallen', drops: ['automatisch (de algemene regel)', 'valt nooit weg', 'valt als eerste weg'],
    sweeper: 'Sweeper op de overgang', none: 'geen', duck: 'Muziek eronder (dB)', transIn: 'Overgang: in', transOut: 'Overgang: uit',
    ins: ['Automatisch', 'Na elkaar', 'Op het einde van het vorige', 'Fadet het vorige uit'], outs: ['Automatisch', 'Na elkaar', 'Op de volgende intro'],
    align: 'Uitlijning op de intro', aligns: ['eindigt met de intro', 'start samen met het nummer'],
    hCount: 'Aantal nummers', hPick: 'Keuze van de nummers', hPicks: ['De volgende nummers', 'Willekeurig uit het uur', 'Willekeurig uit een tijdvenster'], hWindow: 'Tijdvenster (min)',
    hSkip: 'Overgeslagen nummers', hIntro: 'Openingsjingle', hSfx: 'Effect tussen fragmenten', hOutro: 'Slotjingle', hLen: 'Lengte van het fragment (s)',
    hMarked: 'alleen nummers met gemarkeerde hook', hUnique: 'een nummer maar in één promo per uur', oneItem: 'Een bepaald item…',
    genTitle: 'Playlists genereren', tomorrow: 'Morgen', todayBtn: 'Vandaag', restWeek: 'Rest van de week', nextWeek: 'Volgende week',
    from: 'Dagen: van', to: 'tot en met', h1: 'Uren: van', h2: 'tot en met', replace: 'Klare uren opnieuw genereren',
    replaceHint: 'Uit: alleen lege uren worden gegenereerd. Uitgezonden en spelende uren veranderen niet.', genGo: (n) => `Genereren (${n} uur)`, working: 'Bezig…',
    result: 'Resultaat', openLog: 'Openen in het draaiboek', loading: 'Laden…', noConn: 'Geen actuele verbinding met Éter.', back2: 'Terug',
  });
  const FR = Object.assign({}, EN, {
    grid: 'Grille', clocks: 'Horloges', gridSel: 'Grille hebdomadaire', today: 'valable aujourd’hui', makeActive: 'Rendre active',
    otherActive: 'La grille active ne s’applique pas en ce moment : une période passe avant (réglable au studio).', gen: 'Générer les playlists…', genShort: 'Générer',
    days: ['Lundi', 'Mardi', 'Mercredi', 'Jeudi', 'Vendredi', 'Samedi', 'Dimanche'], dayMark: 'aujourd’hui',
    gridHint: 'Cliquez ou glissez pour sélectionner des heures ; Ctrl ajoute. Le nom du jour sélectionne tout le jour, l’heure toute la semaine.',
    selected: (n) => `Sélection : ${n} heures`, nothing: 'Sélectionnez des heures dans la grille.', assign: 'Attribuer une horloge', clear: 'Vider', assignShort: (n) => `Horloge (${n} h)`,
    undo: 'Annuler l’action', gridNote: 'Modifier la grille ne réécrit pas les playlists prêtes ; générez-les à nouveau.', studioOnly: 'Au studio seulement : nouvelle grille, périodes, règles.',
    noClock: 'Il n’y a pas encore d’horloge.', prevDay: 'Jour précédent', nextDay: 'Jour suivant', emptyCell: 'aucune horloge',
    newClock: 'Nouvelle', copy: 'Copie', del: 'Supprimer', name: 'Nom de l’horloge', color: 'Couleur', custom: 'actuelle', fill: 'Remplir avant les heures fixes avec',
    fillGeneral: 'selon le réglage général', fillPrev: 'la catégorie de la musique précédente', fillOwn: 'la catégorie de remplissage de l’horloge',
    length: (t) => `Durée estimée : ${t}`, add: '+ Élément', up: 'Monter', down: 'Descendre', dup: 'Dupliquer', start: 'Début ≈', type: 'Type', source: 'Source', count: 'Nombre',
    move: 'Déplacer', dragHint: 'Les lignes peuvent aussi être glissées.', noSlots: 'L’horloge n’a pas encore d’élément.', dirtyHint: 'Enregistrez ou abandonnez d’abord la modification en cours.',
    injects: (t) => `Insertions : ${t}`, weightsNote: 'Les proportions et insertions sont visibles ici mais se modifient au studio ; l’enregistrement les conserve.',
    delClock: (n) => `Supprimer l’horloge « ${n} » ? Elle est aussi retirée de la grille. Action irréversible.`, delRows: (n) => `Supprimer les ${n} éléments sélectionnés ?`,
    newTitle: 'Nouvelle horloge', copyTitle: 'Copier l’horloge', copyName: (n) => `${n} – copie`, ok: 'OK', cancel: 'Annuler', close: 'Fermer',
    elem: 'Élément sélectionné', save: 'Enregistrer', discard: 'Abandonner', discardAsk: 'La modification en cours n’est pas enregistrée. L’abandonner ?', discardYes: 'Abandonner',
    changed: 'L’horloge a changé entre-temps ; l’enregistrement ne l’écrasera pas. Abandonnez et recommencez.',
    types: { category: 'Catégorie', item: 'Élément', fill: 'Remplissage', note: 'Note', ads: 'Écran pub', hooks: 'Bande-annonce' },
    typeLong: { category: 'D’une catégorie, au hasard', item: 'Un élément précis', fill: 'Remplir jusqu’à la prochaine heure fixe', note: 'Note (texte seul)', ads: 'Écran publicitaire (page Publicité)', hooks: 'Bande-annonce (extraits)' },
    category: 'Catégorie', weighted: 'Selon les proportions (modifiables au studio)', upTo: 'au plus, autant que possible', own: 'seulement ses propres éléments',
    item: 'Élément', pick: 'Choisir un élément…', noItem: '(aucun)', note: 'Texte', search: 'Recherche : artiste, titre', noHit: 'Aucun résultat',
    blockNo: 'Numéro de l’emplacement', group: 'Groupe d’écrans', back: 'À rebours : finir à la prochaine heure fixe', fixed: 'Heure fixe dans l’heure', at: 'Minutes:secondes',
    fixMode: 'Type d’heure fixe', fixGeneral: 'Selon la règle générale', fixHard: 'HARD : fondu à l’heure', fixSoft: 'SOFT : attend la fin en cours',
    later: 'Peut commencer plus tard', earlier: 'Peut commencer plus tôt', asGeneral: 'comme en général', any: 'sans limite', minutes: (n) => `${n} min`,
    emin: 'Énergie de', emax: 'à', anything: 'toutes', drop: 'Peut être omis', drops: ['automatique (règle générale)', 'jamais omis', 'omis en premier'],
    sweeper: 'Sweeper sur la transition', none: 'aucun', duck: 'Musique en dessous (dB)', transIn: 'Transition : entrée', transOut: 'Transition : sortie',
    ins: ['Automatique', 'L’un après l’autre', 'Sur la fin du précédent', 'Fond le précédent'], outs: ['Automatique', 'L’un après l’autre', 'Sur l’intro suivante'],
    align: 'Alignement sur l’intro', aligns: ['finit avec l’intro', 'démarre avec le titre'],
    hCount: 'Nombre de titres', hPick: 'Choix des titres', hPicks: ['Les titres suivants', 'Au hasard dans l’heure', 'Au hasard dans une fenêtre'], hWindow: 'Fenêtre (min)',
    hSkip: 'Titres sautés', hIntro: 'Jingle d’ouverture', hSfx: 'Effet entre les extraits', hOutro: 'Jingle de fin', hLen: 'Durée de l’extrait (s)',
    hMarked: 'seulement les titres avec hook marqué', hUnique: 'un titre dans une seule annonce par heure', oneItem: 'Un élément précis…',
    genTitle: 'Générer les playlists', tomorrow: 'Demain', todayBtn: 'Aujourd’hui', restWeek: 'Reste de la semaine', nextWeek: 'Semaine prochaine',
    from: 'Jours : du', to: 'au', h1: 'Heures : de', h2: 'jusqu’à', replace: 'Régénérer les heures déjà prêtes',
    replaceHint: 'Désactivé : seules les heures vides sont générées. Les heures diffusées ou en cours ne changent pas.', genGo: (n) => `Générer (${n} heures)`, working: 'En cours…',
    result: 'Résultat', openLog: 'Ouvrir dans le conducteur', loading: 'Chargement…', noConn: 'Pas de connexion à jour avec Éter.', back2: 'Retour',
  });
  const T = { hu: HU, en: EN, de: DE, nl: NL, fr: FR }[lang] || EN;

  const pad = (n) => String(n).padStart(2, '0');
  const dayInt = (d) => d.getFullYear() * 10000 + (d.getMonth() + 1) * 100 + d.getDate();
  const dateOf = (n) => new Date(Math.floor(n / 10000), Math.floor(n / 100) % 100 - 1, n % 100, 12);
  const iso = (n) => `${Math.floor(n / 10000)}-${pad(Math.floor(n / 100) % 100)}-${pad(n % 100)}`;
  const addDays = (n, k) => { const d = dateOf(n); d.setDate(d.getDate() + k); return dayInt(d); };
  const mmss = (s) => `${pad(Math.floor(s / 60))}:${pad(s % 60)}`;
  const dark = (hex, k) => {        // a clock colour dimmed so that white text stays readable on it
    if (!/^#[0-9a-fA-F]{6}$/.test(hex || '')) return '#2a2f38';
    const c = [1, 3, 5].map((i) => Math.round(parseInt(hex.slice(i, i + 2), 16) * k + 0x16 * (1 - k)));
    return `rgb(${c.join(',')})`;
  };
  const square = (color) => { const s = el('span', { class: 'ns-sq' }); if (/^#[0-9a-fA-F]{6}$/.test(color || '')) s.style.backgroundColor = color; return s; };

  const view = el('section', { class: 'view nsched', hidden: true });
  const dlg = el('div', { class: 'overlay', hidden: true, onclick: (e) => { if (e.target === dlg) closeDlg(); } });
  const body = el('div', { class: 'ns-body' });
  view.append(body, dlg);

  const G = {
    tab: 'grid', grid: 0, data: null, cells: new Set(), anchor: null, dragging: false, day: -1,
    clockId: 0, clock: null, sel: new Set(), draft: null, orig: '', draftId: 0, draftRev: '', formOpen: false, drag: null,
    at: 0, busy: false, again: false, error: '', knownIds: null, selectName: '', waiting: null, gen: null,
  };

  const editable = () => can('schedule') && fresh() && !S.locked;
  const slotList = () => (G.clock && G.clock.slots) || [];
  const slotById = (id) => slotList().find((s) => s.id === id);
  const FIELDS = ['type', 'cat', 'item', 'count', 'upTo', 'own', 'fixed', 'emin', 'emax', 'adg', 'back', 'note', 'sw', 'duck', 'in', 'out', 'align', 'tduck', 'fix', 'swin', 'searly', 'drop', 'hc', 'hl', 'hm', 'hp', 'hw', 'hs', 'hu', 'hi', 'hx', 'ho'];
  const fieldsOf = (s) => Object.fromEntries(FIELDS.map((k) => [k, s[k]]));
  const dirty = () => !!G.draft && JSON.stringify(fieldsOf(G.draft)) !== G.orig;
  const dropDraft = () => { G.draft = null; G.draftId = 0; };

  // ---- Reading ------------------------------------------------------------------------------------------------------

  async function refresh() {
    if (view.hidden || !fresh() || !can('schedule')) return;
    if (G.busy) { G.again = true; return; }
    G.busy = true;
    try {
      if (G.tab === 'grid') {
        const d = await ask('grid', { grid: G.grid });
        G.data = d;
        G.grid = d.grid;
        if (G.day < 0) G.day = (dateOf(d.day).getDay() + 6) % 7;
      } else {
        const asked = G.clockId;
        const d = await ask('clock', { id: asked });
        if (asked === G.clockId) takeClock(d); else G.again = true;
      }
      G.error = '';
    } catch (e) { G.error = e.message; }
    G.at = Date.now();
    G.busy = false;
    draw(true);
    if (G.again) { G.again = false; refresh(); }
  }

  function takeClock(d) {
    const other = !G.clock || G.clock.id !== d.id;
    G.clock = d;
    G.clockId = d.id;
    if (G.selectName) {
      const c = d.clocks.find((x) => x.name === G.selectName);
      G.selectName = '';
      if (c && c.id !== d.id) { G.clockId = c.id; dropDraft(); G.sel.clear(); G.again = true; return; }
    }
    const ids = slotList().map((s) => s.id);
    if (other) { G.sel.clear(); dropDraft(); }
    G.sel = new Set([...G.sel].filter((id) => ids.includes(id)));
    if (G.knownIds) {
      const added = ids.filter((id) => !G.knownIds.includes(id));
      if (added.length) { G.sel = new Set(added); dropDraft(); G.knownIds = null; }
    }
    if (!G.sel.size && ids.length && S.kind !== 'phone') G.sel.add(ids[0]);
    syncDraft();
  }

  // The form shows the one selected element; a started change stays until it is saved or discarded.
  function syncDraft() {
    const one = G.sel.size === 1 ? slotById([...G.sel][0]) : null;
    if (dirty() && one && one.id === G.draftId) return;
    if (!one) { if (!dirty()) dropDraft(); return; }
    G.draft = Object.assign({}, one);
    G.draftId = one.id;
    G.draftRev = G.clock.rev;
    G.orig = JSON.stringify(fieldsOf(one));
  }

  // ---- Commands -----------------------------------------------------------------------------------------------------

  async function command(cmd, args, label, then) {
    if (!editable()) return;
    const entry = await send(cmd, args, label);
    if (entry) { G.waiting = G.waiting || []; G.waiting.push({ entry, then }); settle(); }
  }
  function settle() {
    if (!G.waiting) return;
    const done = G.waiting.filter((w) => w.entry.st === 'done' || w.entry.st === 'refused');
    if (!done.length) return;
    G.waiting = G.waiting.filter((w) => !done.includes(w));
    for (const w of done) if (w.then) w.then(w.entry);
    refresh();
  }

  function guard(fn) {        // before leaving a started change
    if (!dirty()) { fn(); return; }
    openSheet({ text: T.discardAsk, yes: T.discardYes, fn: () => { dropDraft(); fn(); } });
  }

  function closeDlg() { dlg.hidden = true; dlg.replaceChildren(); G.gen = null; }
  function openDlg(label, ...kids) {
    const box = el('div', { class: 'sheet', role: 'dialog', 'aria-modal': 'true', 'aria-label': label }, el('strong', { class: 'ttl', text: label }), ...kids);
    dlg.replaceChildren(box);
    dlg.hidden = false;
    const f = box.querySelector('input, select, button');
    if (f) f.focus();
    return box;
  }
  const field = (text, input, cls) => el('label', { class: `ns-field${cls ? ` ${cls}` : ''}` }, el('span', { text }), input);
  const check = (id, text, on, off, fn) => {
    const c = el('input', { type: 'checkbox', id, checked: on, disabled: off });
    c.addEventListener('change', () => fn(c.checked));
    return el('label', { class: 'ns-check' }, c, el('span', { text }));
  };
  const select = (id, options, value, off, fn) => {
    const s = el('select', { id, disabled: off }, ...options.map(([v, t]) => el('option', { value: v, text: t })));
    s.value = String(value);
    s.addEventListener('change', () => fn(s.value));
    return s;
  };

  // A library item for a clock element: the same search the Log page uses.
  function pickItem(title, fn) {
    let mine = 0, timer = 0;
    const list = el('div', { class: 'ns-hits' });
    const q = el('input', { type: 'search', id: 'ns-pick', maxlength: '100', autocomplete: 'off', placeholder: T.search, 'aria-label': T.search,
      oninput: () => { clearTimeout(timer); timer = setTimeout(load, 300); } });
    async function load() {
      const n = ++mine;
      try {
        const d = await ask('lib', { q: q.value.trim(), cat: 0, sort: 'title', from: 0 });
        if (n !== mine) return;
        if (d.busy) { setTimeout(load, 600); return; }
        list.replaceChildren(...(d.items.length ? d.items.map((it) => el('button', { class: 'item', text: it.artist ? `${it.artist} – ${it.title}` : it.title,
          onclick: () => { closeDlg(); fn(it); } })) : [el('p', { class: 'muted', text: T.noHit })]));
      } catch (e) { list.replaceChildren(el('p', { class: 'muted', text: e.message })); }
    }
    openDlg(title, q, list, el('button', { text: T.cancel, onclick: closeDlg }));
    load();
  }

  function askName(title, value, color, fn) {
    const name = el('input', { type: 'text', id: 'ns-newname', maxlength: '80', value });
    const colors = (G.clock && G.clock.colors) || [];
    let chosen = color || (colors[0] && colors[0][1]) || '#5cb0ff';
    const go = () => { const v = name.value.trim(); if (!v) { name.focus(); return; } closeDlg(); fn(v, chosen); };
    name.addEventListener('keydown', (e) => { if (e.key === 'Enter') go(); });
    openDlg(title, field(T.name, name),
      color === null ? null : field(T.color, select('ns-newcolor', colors.map((c) => [c[1], c[0]]), chosen, false, (v) => { chosen = v; })),
      el('div', { class: 'row' }, el('button', { class: 'grow', text: T.cancel, onclick: closeDlg }), el('button', { class: 'grow primary', id: 'ns-nameok', text: T.ok, onclick: go })));
  }

  // ---- Generation ---------------------------------------------------------------------------------------------------

  function openGenerate() {
    const d = G.data;
    if (!d || !editable()) return;
    const today = d.day;
    const wd = (dateOf(today).getDay() + 6) % 7;
    const from = el('input', { type: 'date', id: 'ns-from', min: iso(today), value: iso(today) });
    const to = el('input', { type: 'date', id: 'ns-to', min: iso(today), value: iso(today) });
    const hours = [...Array(24).keys()].map((h) => [h, `${pad(h)}:00`]);
    const h1 = select('ns-h1', hours, 0, false, () => upd());
    const h2 = select('ns-h2', hours, 23, false, () => upd());
    const replace = el('input', { type: 'checkbox', id: 'ns-replace' });
    const go = el('button', { class: 'grow primary', id: 'ns-go' });
    const result = el('div', { class: 'ns-result', hidden: true, role: 'status' });
    const dayArg = (i) => Number(i.value.replace(/-/g, '')) || 0;
    const count = () => {
      const a = Number(h1.value), b = Number(h2.value);
      let n = 0;
      for (let day = Math.max(dayArg(from), today), i = 0; day <= dayArg(to) && i < 92; day = addDays(day, 1), i++) {
        for (let h = 0; h < 24; h++) if ((a <= b ? h >= a && h <= b : h >= a || h <= b) && !(day === today && h < d.hour)) n++;
      }
      return n;
    };
    function upd() {
      if (to.value < from.value) to.value = from.value;
      const n = count();
      go.textContent = G.gen && G.gen.running ? T.working : T.genGo(n);
      go.disabled = !n || !editable() || !!(G.gen && G.gen.running);
    }
    from.addEventListener('change', upd);
    to.addEventListener('change', upd);
    const preset = (text, a, b) => el('button', { text, onclick: () => { from.value = iso(addDays(today, a)); to.value = iso(addDays(today, b)); h1.value = '0'; h2.value = '23'; upd(); } });
    go.addEventListener('click', () => {
      const gen = G.gen;
      const first = Math.max(dayArg(from), today);
      gen.running = true;
      result.hidden = true;
      upd();
      command('sgen', { from: dayArg(from), to: dayArg(to), h1: Number(h1.value), h2: Number(h2.value), replace: replace.checked }, T.genTitle, (entry) => {
        if (G.gen !== gen) return;
        gen.running = false;
        result.replaceChildren(el('strong', { text: T.result }), ...String(entry.msg).split(' · ').map((t) => el('span', { text: t })),
          entry.st === 'done' ? el('button', { id: 'ns-openlog', text: T.openLog, onclick: () => { closeDlg(); openLog(first); } }) : null);
        result.classList.toggle('bad', entry.st !== 'done');
        result.hidden = false;
        upd();
      });
    });
    openDlg(T.genTitle,
      el('div', { class: 'row wrap' }, preset(T.todayBtn, 0, 0), preset(T.tomorrow, 1, 1), preset(T.restWeek, 0, 6 - wd), preset(T.nextWeek, 7 - wd, 13 - wd)),
      el('div', { class: 'row' }, field(T.from, from, 'grow'), field(T.to, to, 'grow')),
      el('div', { class: 'row' }, field(T.h1, h1, 'grow'), field(T.h2, h2, 'grow')),
      el('label', { class: 'ns-check' }, replace, el('span', { text: T.replace })),
      el('span', { class: 'muted small', text: T.replaceHint }),
      el('div', { class: 'row' }, el('button', { class: 'grow', id: 'ns-genclose', text: T.close, onclick: closeDlg }), go),
      result);
    G.gen = { running: false };
    upd();
  }

  // ---- The week grid ------------------------------------------------------------------------------------------------

  const clockOf = (id) => ((G.data && G.data.clocks) || []).find((c) => c.id === id);
  const assignable = () => ((G.data && G.data.clocks) || []).filter((c) => !c.off);
  function assign(clock) {
    if (!G.cells.size) return;
    const c = clockOf(clock);
    command('sgrid', { grid: G.grid, cells: [...G.cells], clock }, c ? c.name : T.clear);
  }
  const undoButton = (data) => el('button', { id: 'ns-undo', text: T.undo, disabled: !editable() || !data || data.undoBy !== S.dev.id, onclick: () => guard(() => command('sundo', {}, T.undo)) });

  function tabs() {
    const tab = (t, text) => el('button', { id: `ns-tab-${t}`, class: G.tab === t ? 'on' : '', 'aria-pressed': String(G.tab === t), text,
      onclick: () => { if (G.tab !== t) guard(() => { G.tab = t; G.formOpen = false; G.at = 0; draw(); refresh(); }); } });
    return el('div', { class: 'ns-tabs' }, tab('grid', T.grid), tab('clock', T.clocks));
  }

  function paintSel() {
    for (const b of body.querySelectorAll('[data-cell]')) {
      const on = G.cells.has(Number(b.dataset.cell));
      b.classList.toggle('sel', on);
      b.setAttribute('aria-pressed', String(on));
    }
    const side = body.querySelector('.ns-assign');
    if (side) side.replaceChildren(...assignPanel());
    const bar = body.querySelector('.ns-bar');
    if (bar) bar.replaceChildren(...phoneBar());
  }

  function rect(a, b, keep) {
    const d1 = Math.floor(a / 100), d2 = Math.floor(b / 100), h1 = a % 100, h2 = b % 100;
    G.cells = new Set(keep);
    for (let d = Math.min(d1, d2); d <= Math.max(d1, d2); d++) for (let h = Math.min(h1, h2); h <= Math.max(h1, h2); h++) G.cells.add(d * 100 + h);
    paintSel();
  }
  const toggle = (keys) => {
    const all = keys.every((k) => G.cells.has(k));
    for (const k of keys) if (all) G.cells.delete(k); else G.cells.add(k);
    paintSel();
  };

  function cellButton(key, withTime) {
    const id = G.data.cells[key] || 0;
    const c = clockOf(id);
    const h = key % 100;
    const b = el('button', { class: `ns-cell${c ? '' : ' empty'}`, 'data-cell': key,
      'aria-label': `${T.days[Math.floor(key / 100)]} ${pad(h)}:00, ${c ? c.name : T.emptyCell}` },
    withTime ? el('span', { class: 'ns-h', text: `${pad(h)}:00` }) : null, el('span', { class: 'cut', text: c ? c.name : withTime ? T.emptyCell : '' }));
    if (c) b.style.backgroundColor = dark(c.color, .55);
    return b;
  }

  function buildGrid() {
    const d = G.data;
    const phone = S.kind === 'phone';
    const todayWd = (dateOf(d.day).getDay() + 6) % 7;
    const gridSel = select('ns-gridsel', d.grids.map((g) => [g.id, g.id === d.current ? `${g.name} (${T.today})` : g.name]), d.grid, !fresh(),
      (v) => { G.grid = Number(v); G.cells.clear(); G.data = null; draw(); refresh(); });
    gridSel.setAttribute('aria-label', T.gridSel);
    const head = el('div', { class: 'ns-head' }, tabs(), gridSel,
      el('button', { id: 'ns-active', text: T.makeActive, disabled: !editable() || d.active === d.grid, onclick: () => command('sactive', { grid: d.grid }, T.makeActive) }),
      el('span', { class: 'grow' }),
      phone ? null : el('button', { class: 'primary', id: 'ns-generate', text: T.gen, disabled: !editable(), onclick: openGenerate }));
    const note = d.current !== d.active ? el('div', { class: 'modebar', text: T.otherActive }) : null;
    let table;
    if (phone) {
      table = el('div', { class: 'ns-list' },
        el('div', { class: 'nl-day' },
          el('button', { 'aria-label': T.prevDay, text: '‹', onclick: () => { G.day = (G.day + 6) % 7; G.cells.clear(); draw(); } }),
          el('strong', { class: 'grow ns-dayname', text: T.days[G.day] + (G.day === todayWd ? ` · ${T.dayMark}` : '') }),
          el('button', { 'aria-label': T.nextDay, text: '›', onclick: () => { G.day = (G.day + 1) % 7; G.cells.clear(); draw(); } })),
        ...[...Array(24).keys()].map((h) => {
          const b = cellButton(G.day * 100 + h, true);
          b.addEventListener('click', () => toggle([G.day * 100 + h]));
          return b;
        }));
    } else {
      table = el('div', { class: 'ns-grid' },
        el('span'), ...T.days.map((name, i) => el('button', { class: 'ns-dayhead', text: name + (i === todayWd ? ` · ${T.dayMark}` : ''), onclick: () => toggle([...Array(24).keys()].map((h) => i * 100 + h)) })));
      for (let h = 0; h < 24; h++) {
        table.append(el('button', { class: 'ns-hourhead', text: `${pad(h)}:00`, onclick: () => toggle([...Array(7).keys()].map((x) => x * 100 + h)) }));
        for (let day = 0; day < 7; day++) {
          const key = day * 100 + h;
          const b = cellButton(key, false);
          b.addEventListener('pointerdown', (e) => {
            if (e.pointerType !== 'mouse' || e.button !== 0) return;
            e.preventDefault();
            const add = e.ctrlKey || e.metaKey;
            G.anchor = { key, keep: add ? [...G.cells] : [] };
            G.dragging = true;
            rect(key, key, G.anchor.keep);
          });
          b.addEventListener('pointerenter', () => { if (G.dragging) rect(G.anchor.key, key, G.anchor.keep); });
          b.addEventListener('click', (e) => { if (e.pointerType !== 'mouse') toggle([key]); });       // touch and keyboard
          table.append(b);
        }
      }
    }
    const main = el('div', { class: 'card ns-main' }, head, note, el('div', { class: 'ns-scroll' }, table, phone ? null : el('p', { class: 'muted small', text: T.gridHint })));
    if (phone) return [main, el('div', { class: 'card ns-bar' })];
    return [main, el('aside', { class: 'card ns-side ns-assign' })];
  }

  function describeCells() {
    const days = [...new Set([...G.cells].map((k) => Math.floor(k / 100)))].sort((a, b) => a - b);
    const hours = [...new Set([...G.cells].map((k) => k % 100))].sort((a, b) => a - b);
    if (!days.length) return T.nothing;
    const span = (list, name) => (list.length > 2 && list[list.length - 1] - list[0] === list.length - 1 ? `${name(list[0])}–${name(list[list.length - 1])}` : list.map(name).join(', '));
    return `${span(days, (d) => T.days[d])} · ${span(hours, (h) => `${pad(h)}:00`)}`;
  }

  function assignPanel() {
    const ok = editable() && G.cells.size > 0;
    return [el('strong', { text: T.selected(G.cells.size) }), el('span', { class: 'muted small', text: describeCells() }),
      el('span', { class: 'muted small ns-caps', text: T.assign }),
      ...(assignable().length ? assignable().map((c) => el('button', { class: 'ns-clockbtn', disabled: !ok, 'data-clock': c.id, onclick: () => assign(c.id) }, square(c.color), el('span', { class: 'cut', text: c.name })))
        : [el('span', { class: 'muted', text: T.noClock })]),
      el('button', { class: 'danger', id: 'ns-clear', text: T.clear, disabled: !ok, onclick: () => assign(0) }),
      undoButton(G.data),
      el('p', { class: 'muted small', text: T.gridNote }), el('p', { class: 'muted small ns-rule', text: T.studioOnly })];
  }
  function phoneBar() {
    const ok = editable() && G.cells.size > 0;
    return [
      el('button', { id: 'ns-assign', text: T.assignShort(G.cells.size), disabled: !ok, onclick: () => openSheet({ title: T.assign, sub: describeCells(),
        items: assignable().map((c) => ({ text: c.name, fn: () => assign(c.id) })) }) }),
      el('button', { class: 'danger', id: 'ns-clear', text: T.clear, disabled: !ok, onclick: () => assign(0) }),
      undoButton(G.data),
      el('button', { class: 'primary', id: 'ns-generate', text: T.genShort, disabled: !editable(), onclick: openGenerate })];
  }

  // ---- Clocks -------------------------------------------------------------------------------------------------------

  const picked = () => slotList().filter((s) => G.sel.has(s.id)).map((s) => s.id);
  const structural = () => editable() && !dirty();

  function moveBefore(before, ids) {
    if (!ids.length || ids.includes(before) || !structural()) return;
    command('smove', { clock: G.clockId, ids, before }, `${T.move} (${ids.length})`);
  }
  function step(delta) {
    const ids = picked(), all = slotList().map((s) => s.id);
    if (!ids.length) return;
    if (delta < 0) {
      const first = all.indexOf(ids[0]);
      if (first > 0) moveBefore(all[first - 1], ids);
    } else {
      const last = all.indexOf(ids[ids.length - 1]);
      if (last < all.length - 1) moveBefore(all[last + 2] || 0, ids);
    }
  }
  function removeSlots() {
    const ids = picked();
    if (!ids.length || !structural()) return;
    openSheet({ text: T.delRows(ids.length), yes: T.del, fn: () => { G.formOpen = false; command('sdelslot', { clock: G.clockId, ids }, `${T.del} (${ids.length})`); } });
  }

  function chooseClock(id) {
    if (id === G.clockId) return;
    guard(() => { G.clockId = id; G.sel.clear(); dropDraft(); G.formOpen = false; draw(); refresh(); });
  }

  function clockActions() {
    const c = G.clock;
    const cur = c && c.clocks.find((x) => x.id === c.id);
    return el('div', { class: 'row wrap' },
      el('button', { id: 'ns-new', text: T.newClock, disabled: !structural(), onclick: () => askName(T.newTitle, '', '', (name, color) => {
        command('snew', { name, color }, T.newTitle, (e) => { if (e.st === 'done') { G.selectName = name; G.sel.clear(); } });
      }) }),
      el('button', { id: 'ns-copy', text: T.copy, disabled: !structural() || !cur, onclick: () => askName(T.copyTitle, T.copyName(cur.name), null, (name) => {
        command('scopy', { id: c.id, name }, T.copyTitle, (e) => { if (e.st === 'done') G.selectName = name; });
      }) }),
      el('button', { class: 'danger', id: 'ns-delclock', text: T.del, disabled: !structural() || !cur, onclick: () => openSheet({ text: T.delClock(cur.name), yes: T.del,
        fn: () => { command('sdel', { id: c.id }, `${T.del}: ${cur.name}`); G.clockId = 0; } }) }));
  }

  function clockHead() {
    const c = G.clock;
    const name = el('input', { type: 'text', id: 'ns-name', maxlength: '80', value: c.name || '', disabled: !structural() });
    const colors = (c.colors || []).map((x) => [x[1], x[0]]);
    if (c.color && !colors.some((x) => x[0].toLowerCase() === c.color.toLowerCase())) colors.push([c.color, `${T.custom} (${c.color})`]);
    const shown = (colors.find((x) => x[0].toLowerCase() === String(c.color).toLowerCase()) || colors[0] || ['#5cb0ff'])[0];
    const values = { name: c.name, color: c.color, fill: c.fill || '' };
    const save = (key, v) => {
      const a = Object.assign({ id: c.id }, values, { [key]: v });
      a.name = String(a.name).trim();
      if (!a.name) { name.value = c.name; return; }
      if (!/^#[0-9a-fA-F]{6}$/.test(a.color)) a.color = '#5cb0ff';
      command('sclock', a, a.name);
    };
    name.addEventListener('change', () => save('name', name.value));
    const color = select('ns-color', colors, shown, !structural(), (v) => save('color', v));
    const fills = [['', T.fillGeneral], ['0', T.fillPrev], ['-1', T.fillOwn], ...c.cats.map((x) => [x.id, x.name])];
    const fill = select('ns-fill', fills, c.fill || '', !structural(), (v) => save('fill', v));
    return el('div', { class: 'ns-head ns-meta' }, field(T.name, name), field(T.color, color), field(T.fill, fill), el('span', { class: 'grow' }),
      el('span', { class: 'ns-length', text: T.length(mmss(Math.round((c.totalMs || 0) / 1000))) }));
  }

  function slotRow(s) {
    const ok = structural();
    const box = el('input', { type: 'checkbox', checked: G.sel.has(s.id), disabled: !can('schedule'), 'aria-label': s.row[2] });
    const phone = S.kind === 'phone';
    const source = el('span', { class: 'ns-src' }, el('span', { class: 'cut', text: s.row[2] }),
      s.fixed >= 0 ? el('span', { class: 'ns-badge', text: `FIX ${mmss(s.fixed)}${s.fix ? ` · ${s.fix.toUpperCase()}` : ''}` }) : null,
      s.row[4] ? el('span', { class: 'ns-badge soft cut', text: s.row[4] }) : null);
    const row = el('div', { class: `ns-row${G.sel.has(s.id) ? ' sel' : ''}`, 'data-slot': s.id, draggable: ok && !phone ? 'true' : null },
      box, el('span', { class: 'ns-when', text: s.row[5] }), el('span', { class: `ns-type t-${s.type}`, text: T.types[s.type] }), source,
      el('span', { class: 'ns-count', text: s.type === 'category' || s.type === 'ads' ? String(s.count) : '' }));
    row.addEventListener('click', (e) => {
      const many = e.target.type === 'checkbox' || e.ctrlKey || e.metaKey;
      guard(() => {
        if (many) { if (G.sel.has(s.id)) G.sel.delete(s.id); else G.sel.add(s.id); }
        else { G.sel.clear(); G.sel.add(s.id); G.formOpen = true; }
        syncDraft();
        draw();
      });
      if (dirty()) box.checked = G.sel.has(s.id);
    });
    row.addEventListener('dragstart', (e) => { G.drag = G.sel.has(s.id) ? picked() : [s.id]; e.dataTransfer.effectAllowed = 'move'; e.dataTransfer.setData('text/plain', ''); });
    row.addEventListener('dragend', () => { G.drag = null; draw(); });
    row.addEventListener('dragover', (e) => { if (G.drag) { e.preventDefault(); row.classList.add('over'); } });
    row.addEventListener('dragleave', () => row.classList.remove('over'));
    row.addEventListener('drop', (e) => { e.preventDefault(); row.classList.remove('over'); const ids = G.drag; G.drag = null; if (ids) moveBefore(s.id, ids); });
    return row;
  }

  function slotTable() {
    const ok = structural(), n = picked().length;
    const btn = (id, text, on, fn, cls) => el('button', { id, class: cls, text, disabled: !ok || !on, onclick: fn });
    const end = el('div', { class: 'nl-end' });
    end.addEventListener('dragover', (e) => { if (G.drag) { e.preventDefault(); end.classList.add('over'); } });
    end.addEventListener('dragleave', () => end.classList.remove('over'));
    end.addEventListener('drop', (e) => { e.preventDefault(); const ids = G.drag; G.drag = null; if (ids) moveBefore(0, ids); });
    return [
      el('div', { class: 'ns-tools' },
        btn('ns-add', T.add, true, () => { G.knownIds = slotList().map((s) => s.id); command('sadd', { clock: G.clockId, after: n ? picked()[n - 1] : 0 }, T.add); }),
        btn('ns-up', T.up, n > 0, () => step(-1)), btn('ns-down', T.down, n > 0, () => step(1)),
        btn('ns-dup', T.dup, n > 0, () => { G.knownIds = slotList().map((s) => s.id); command('sdup', { clock: G.clockId, ids: picked() }, `${T.dup} (${n})`); }),
        btn('ns-delslot', T.del, n > 0, removeSlots, 'danger'), undoButton(G.clock)),
      dirty() ? el('div', { class: 'modebar', text: T.dirtyHint }) : null,
      el('div', { class: 'ns-scroll ns-rows' },
        el('div', { class: 'ns-row ns-cols' }, el('span'), el('span', { text: T.start }), el('span', { text: T.type }), el('span', { text: T.source }), el('span', { class: 'ns-count', text: T.count })),
        ...slotList().map(slotRow),
        slotList().length ? null : el('p', { class: 'muted pad', text: T.noSlots }),
        end,
        G.clock.injects ? el('p', { class: 'muted small ns-pad', text: T.injects(G.clock.injects) }) : null,
        S.kind === 'phone' ? null : el('p', { class: 'muted small ns-pad', text: T.dragHint })),
    ];
  }

  // Sets fields of the draft and rebuilds the form; `quiet` leaves the inputs as they are (typing).
  function set(values, quiet) {
    Object.assign(G.draft, values);
    if (quiet) { updateSave(); return; }
    const focus = document.activeElement && document.activeElement.id;
    draw();
    const f = focus && document.getElementById(focus);
    if (f) f.focus();
  }
  function updateSave() {
    const s = body.querySelector('#ns-save'), d = body.querySelector('#ns-discard');
    if (!s) return;
    const broken = G.draft.type === 'item' && !G.draft.item;
    s.disabled = !editable() || !dirty() || broken;
    d.disabled = !dirty();
  }
  function setType(type) {
    const v = { type };
    const cats = G.clock.cats;
    if ((type === 'category' || type === 'fill') && !cats.some((c) => c.id === G.draft.cat)) v.cat = cats.length ? cats[0].id : 0;
    if (type === 'category' || type === 'ads') v.count = 1;
    set(v);
    if (type === 'item' && !G.draft.item) chooseItem();
  }
  function chooseItem() {
    const id = G.draftId;
    pickItem(T.pick, (it) => { if (G.draft && G.draftId === id) set({ item: it.id, itemTitle: it.artist ? `${it.artist} – ${it.title}` : it.title }); });
  }

  function slotForm() {
    const s = G.draft;
    const off = !editable();
    if (!s) return [el('strong', { text: T.elem }), el('span', { class: 'muted', text: picked().length > 1 ? T.selected(picked().length).replace(/\d+.*/, `${picked().length}`) : T.noSlots })];
    const c = G.clock;
    const num = (id, value, min, max, key, disabled) => {
      const i = el('input', { type: 'number', id, min, max, value, disabled: off || disabled });
      i.addEventListener('input', () => set({ [key]: Math.min(max, Math.max(min, Math.round(Number(i.value) || min))) }, true));
      return i;
    };
    const sel = (id, options, key, cast) => select(id, options, s[key], off, (v) => set({ [key]: (cast || Number)(v) }));
    const chk = (id, text, key) => check(id, text, !!s[key], off, (v) => set({ [key]: v }));
    const cats = c.cats.map((x) => [x.id, `${x.name} (${x.n})`]);
    const music = s.type === 'category' || s.type === 'fill';
    const plain = s.type !== 'note' && s.type !== 'ads';
    const titles = Object.assign({}, slotById(G.draftId) && slotById(G.draftId).titles, s.titles);
    const out = [el('div', { class: 'row' }, el('strong', { class: 'grow', text: T.elem }), el('button', { class: 'ns-formclose small-btn', text: T.back2, onclick: () => guard(() => { G.formOpen = false; draw(); }) })),
      G.draftRev !== c.rev ? el('div', { class: 'warn', text: T.changed }) : null,
      field(T.type, select('nf-type', Object.entries(T.typeLong), s.type, off, setType))];
    if (music) {
      const weighted = s.type === 'category' && (s.weights || []).length > 0;
      out.push(field(T.category, weighted ? el('input', { type: 'text', id: 'nf-cat', value: T.weighted, disabled: true }) : sel('nf-cat', cats, 'cat')));
    }
    if (s.type === 'category') out.push(field(T.count, num('nf-count', s.count, 1, 20, 'count')), chk('nf-upto', T.upTo, 'upTo'));
    if (music) out.push(chk('nf-own', T.own, 'own'));
    if (s.type === 'item') {
      out.push(field(T.item, el('input', { type: 'text', id: 'nf-item', value: s.item ? (s.itemTitle || '') : T.noItem, disabled: true })),
        el('button', { id: 'nf-pick', text: T.pick, disabled: off, onclick: chooseItem }));
    }
    if (s.type === 'note') {
      const t = el('input', { type: 'text', id: 'nf-note', maxlength: '500', value: s.note || '', disabled: off });
      t.addEventListener('input', () => set({ note: t.value }, true));
      out.push(field(T.note, t));
    }
    if (s.type === 'ads') {
      out.push(field(T.blockNo, num('nf-block', Math.max(1, s.count), 1, 12, 'count')));
      if (c.groups.length > 1) out.push(field(T.group, sel('nf-group', c.groups.map((g) => [g.id, g.name]), 'adg')));
      out.push(chk('nf-back', T.back, 'back'));
    }
    if (s.type === 'hooks') {
      const source = (id, key, text) => {
        const v = s[key] || 0;
        const options = [[0, T.none], ['pick', T.oneItem]];
        if (v > 0) options.push([v, titles[v] || `#${v}`]);
        options.push(...c.cats.map((x) => [-x.id, `${x.name} (${x.n})`]));
        return field(text, select(id, options, v, off, (x) => {
          if (x !== 'pick') { set({ [key]: Number(x) }); return; }
          const slot = G.draftId;
          pickItem(text, (it) => { if (G.draft && G.draftId === slot) set({ [key]: it.id, titles: Object.assign({}, titles, { [it.id]: it.title }) }); });
          draw();
        }));
      };
      out.push(field(T.hCount, num('nf-hc', s.hc, 1, 5, 'hc')), field(T.hPick, sel('nf-hp', T.hPicks.map((t, i) => [i, t]), 'hp')));
      if (s.hp === 2) out.push(field(T.hWindow, num('nf-hw', s.hw, 5, 240, 'hw')));
      out.push(field(T.hSkip, num('nf-hs', s.hs, 0, 10, 'hs')), source('nf-hi', 'hi', T.hIntro), source('nf-hx', 'hx', T.hSfx), source('nf-ho', 'ho', T.hOutro),
        field(T.hLen, num('nf-hl', s.hl, 3, 30, 'hl')), chk('nf-hm', T.hMarked, 'hm'), chk('nf-hu', T.hUnique, 'hu'));
    }
    if (s.type === 'category' || s.type === 'item' || s.type === 'hooks') {
      out.push(check('nf-fixed', T.fixed, s.fixed >= 0, off, (v) => set({ fixed: v ? 0 : -1, fix: v ? s.fix : '' })));
      if (s.fixed >= 0) {
        const t = el('input', { type: 'text', id: 'nf-time', value: mmss(s.fixed), maxlength: '5', inputmode: 'numeric', disabled: off });
        t.addEventListener('change', () => {
          const m = /^(\d{1,2})[:.](\d{1,2})$/.exec(t.value.trim());
          if (m && Number(m[1]) < 60 && Number(m[2]) < 60) set({ fixed: Number(m[1]) * 60 + Number(m[2]) });
          else t.value = mmss(G.draft.fixed);
        });
        out.push(field(T.at, t));
      }
    }
    if (s.type === 'ads' || (s.type !== 'fill' && s.type !== 'note' && s.fixed >= 0)) {
      out.push(field(T.fixMode, select('nf-fix', [['', T.fixGeneral], ['hard', T.fixHard], ['soft', T.fixSoft]], s.fix, off, (v) => set({ fix: v }))));
      if (s.fix === 'soft') {
        const mins = [...Array(11).keys()].map((m) => [m, T.minutes(m)]);
        out.push(el('div', { class: 'row' }, field(T.earlier, sel('nf-searly', [[-1, T.asGeneral], [99, T.any], ...mins], 'searly'), 'grow'),
          field(T.later, sel('nf-swin', [[-1, T.asGeneral], ...mins], 'swin'), 'grow')));
      }
    }
    if (music) {
      const energy = [[0, T.anything], ...[1, 2, 3, 4, 5].map((e) => [e, String(e)])];
      out.push(el('div', { class: 'row' }, field(T.emin, sel('nf-emin', energy, 'emin'), 'grow'), field(T.emax, sel('nf-emax', energy, 'emax'), 'grow')));
    }
    if (plain) {
      out.push(field(T.drop, sel('nf-drop', T.drops.map((t, i) => [i, t]), 'drop')),
        field(T.sweeper, sel('nf-sw', [[0, T.none], ...cats], 'sw')));
      if (s.sw > 0) out.push(field(T.duck, num('nf-duck', s.duck, -30, 0, 'duck')));
      const pair = (keys, names) => keys.map((k, i) => [k, names[i]]);
      out.push(field(T.transIn, sel('nf-in', pair(['auto', 'after', 'outro', 'cut'], T.ins), 'in', String)),
        field(T.transOut, sel('nf-out', pair(['auto', 'after', 'intro'], T.outs), 'out', String)));
      if (s.out === 'intro') out.push(field(T.align, sel('nf-align', T.aligns.map((t, i) => [i, t]), 'align')), field(T.duck, num('nf-tduck', s.tduck, -30, 0, 'tduck')));
    }
    out.push(el('div', { class: 'row ns-save' },
      el('button', { class: 'grow primary', id: 'ns-save', text: T.save, onclick: () => {
        const slot = fieldsOf(G.draft);
        const sent = JSON.stringify(slot), id = G.draftId;
        command('sslot', { clock: G.clockId, rev: G.draftRev, id, slot }, T.save, (e) => {
          if (e.st === 'done' && G.draft && G.draftId === id && JSON.stringify(fieldsOf(G.draft)) === sent) dropDraft();
        });
      } }),
      el('button', { id: 'ns-discard', text: T.discard, onclick: () => { dropDraft(); syncDraft(); draw(); refresh(); } })),
      el('p', { class: 'muted small', text: T.weightsNote }));
    return out;
  }

  function buildClock() {
    const c = G.clock;
    const phone = S.kind === 'phone';
    const list = c.clocks.map((x) => el('button', { class: `ns-clockbtn${x.id === c.id ? ' on' : ''}`, 'data-clock': x.id, 'aria-pressed': String(x.id === c.id), onclick: () => chooseClock(x.id) },
      square(x.color), el('span', { class: 'cut', text: x.name })));
    const left = el('aside', { class: 'card ns-clocks' }, tabs(),
      phone ? select('ns-clocksel', c.clocks.map((x) => [x.id, x.name]), c.id, false, (v) => chooseClock(Number(v))) : el('div', { class: 'ns-clocklist' }, ...list),
      clockActions());
    const main = el('div', { class: 'card ns-main' }, ...(c.id ? [clockHead(), ...slotTable()] : [el('p', { class: 'muted pad', text: T.noClock })]));
    const form = el('aside', { class: `card ns-side ns-form${G.formOpen ? ' open' : ''}` }, ...(c.id ? slotForm() : []));
    return [left, main, form];
  }

  // ---- Drawing ------------------------------------------------------------------------------------------------------

  let drawn = '';
  // `calm`: a redraw of its own (new data, the clock), which must not pull a field away from under someone typing in it.
  function draw(calm) {
    if (view.hidden) return;
    const data = G.tab === 'grid' ? G.data : G.clock;
    const key = JSON.stringify([G.tab, S.kind, data, editable(), fresh(), G.tab === 'clock' ? [[...G.sel], G.draft, G.formOpen] : G.day, G.error && !data]);
    if (key === drawn || G.dragging || G.drag) return;
    const a = document.activeElement;
    if (calm === true && a && body.contains(a) && a.tagName === 'INPUT' && (a.type === 'text' || a.type === 'number') && drawn.startsWith(JSON.stringify([G.tab, S.kind]).slice(0, -1))) {
      if (G.tab === 'clock') updateSave();
      return;
    }
    drawn = key;
    const keep = [...body.querySelectorAll('.ns-scroll, .ns-form, .ns-clocklist')].map((e) => [e.scrollTop, e.scrollLeft]);
    body.className = `ns-body tab-${G.tab}`;
    if (!data) body.replaceChildren(el('div', { class: 'card ns-main' }, el('div', { class: 'ns-head' }, tabs()), el('p', { class: 'muted pad', text: G.error || (fresh() ? T.loading : T.noConn) })));
    else {
      body.replaceChildren(...(G.tab === 'grid' ? buildGrid() : buildClock()));
      if (G.tab === 'grid') paintSel(); else updateSave();
    }
    [...body.querySelectorAll('.ns-scroll, .ns-form, .ns-clocklist')].forEach((e, i) => { if (keep[i]) { e.scrollTop = keep[i][0]; e.scrollLeft = keep[i][1]; } });
  }

  addEventListener('pointerup', () => { G.dragging = false; });
  addEventListener('pointercancel', () => { G.dragging = false; });
  document.addEventListener('keydown', (e) => {
    if (view.hidden || S.sheet) return;
    if (e.key === 'Escape') {
      if (!dlg.hidden) { closeDlg(); return; }
      if (G.tab === 'grid') { G.cells.clear(); paintSel(); }
    }
    if (e.key === 'Delete' && G.tab === 'clock' && dlg.hidden && !/^(INPUT|SELECT|TEXTAREA)$/.test((document.activeElement || {}).tagName)) removeSlots();
  });

  return {
    view,
    open: () => { G.at = 0; draw(); refresh(); },
    render: () => {
      settle();
      if (fresh() && !G.busy && Date.now() - G.at > 10000) refresh();
      draw(true);
    },
    answered: () => { setTimeout(() => { settle(); refresh(); redraw(); }, 100); },
  };
};
