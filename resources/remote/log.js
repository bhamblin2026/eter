// Éter browser studio: the Log (Napló) and Reports (Riportok) pages. app.js owns the pairing, the signatures and the
// header; this file gets what it needs from it. Everything is built with textContent, never from received markup.
// Protocol: docs/remote-control.md.
'use strict';

window.EterLog = (ctx) => {
  const { el, ask, send, can, fresh, fmt, openSheet, S, lang } = ctx;

  const HU = {
    air: 'Vezérlőterem', airShort: 'Adás', log: 'Napló', plan: 'Ütemezés', rep: 'Riportok', sections: 'Oldalak',
    today: 'Ma', prevDay: 'Előző nap', nextDay: 'Következő nap', past: 'lement', onAir: 'szól', short: 'rövid', none: 'nincs generálva', held: 'zárolt',
    genLater: 'Napot és órát itt választasz. A generálás egyelőre a stúdióban történik.',
    items: (n) => `${n} elem`, when: 'Kezdés', type: 'Típus', what: 'Előadó – cím', len: 'Hossz', empty: 'Ebben az órában nincs semmi.',
    move: 'Áthelyezés', swap: 'Csere', del: 'Törlés', undo: 'Visszavonás', insert: 'Beszúrás', cancel: 'Mégse', toEnd: 'Az óra végére',
    moveHint: 'Koppints arra a sorra, amely elé kerüljön.', swapHint: 'Válaszd ki a hangtárból, mire cseréljem.', selected: (n) => `${n} kijelölve`,
    readOnly: 'Lement óra: csak olvasható.', help: 'Egérrel húzható. A lement, a szóló és a betöltött sorok csak olvashatók.', loaded: 'betöltve',
    delAsk: (n) => `${n} sort törölsz a naplóból. Biztosan?`,
    library: 'Hangtár', search: 'Keresés: előadó, cím', allCats: 'Minden kategória', category: 'Kategória', close: 'Bezárás', more: 'Több', noHit: 'Nincs találat',
    insBefore: 'Beszúrás a kijelölt sor elé', insEnd: 'Beszúrás az óra végére', add: (t) => `Beszúrás: ${t}`, swapTo: (t) => `Csere erre: ${t}`,
    loading: 'Betöltés…', noConn: 'Nincs friss kapcsolat az Éterrel.',
    kinds: { music: 'Zene', jingle: 'Jingle', ad: 'Reklám', news: 'Hírek', voicetrack: 'Voice track', playlist: 'Playlist', note: 'Jegyzet', other: 'Egyéb' },
    playLog: 'Játszási napló', adProof: 'Reklám adásigazolás', from: 'Ettől', to: 'Eddig', anyType: 'minden', find: 'Keresés', findHint: 'előadó vagy cím',
    yesterday: 'Tegnap', week: 'Elmúlt 7 nap', csv: 'CSV letöltése', csvSum: 'Összesítő CSV', busy: 'Készül…', moreRows: 'Több sor', noRows: 'Erre az időszakra nincs adat.',
    range: 'Az időszak legfeljebb 92 nap lehet, és a kezdete nem lehet a vége után.', rows: (a, b) => `${a} / ${b} sor`,
    aired: 'Elhangzott', artist: 'Előadó', title: 'Cím', player: 'Lejátszó', mode: 'Üzemmód', end: 'Vége', auto: 'Automata', assist: 'Live Assist',
    reasons: { finished: 'végigment', mixed: 'átúsztatva', faded: 'kiúsztatva', stopped: 'megállítva', error: 'megszakadt', '': 'szól' },
    campaign: 'Kampány', client: 'Megrendelő', sched: 'Ütemezett', done: 'Adásba ment', total: 'Összes hossz', spot: 'Spot',
    cEnd: 'vege', fileLog: 'jatszasi-naplo', fileAds: 'adasigazolas', fileSum: 'reklam-osszesito',
  };
  const EN = Object.assign({}, HU, {
    air: 'Control room', airShort: 'On air', log: 'Log', plan: 'Schedule', rep: 'Reports', sections: 'Sections',
    today: 'Today', prevDay: 'Previous day', nextDay: 'Next day', past: 'aired', onAir: 'on air', short: 'short', none: 'not generated', held: 'locked',
    genLater: 'Choose the day and the hour here. For now, playlists are generated in the studio.',
    items: (n) => `${n} items`, when: 'Start', type: 'Type', what: 'Artist – title', len: 'Length', empty: 'There is nothing in this hour.',
    move: 'Move', swap: 'Replace', del: 'Delete', undo: 'Undo', insert: 'Insert', cancel: 'Cancel', toEnd: 'To the end of the hour',
    moveHint: 'Tap the row it should go before.', swapHint: 'Choose the replacement from the library.', selected: (n) => `${n} selected`,
    readOnly: 'Aired hour: read only.', help: 'Drag with the mouse. Aired, playing and loaded rows are read only.', loaded: 'loaded',
    delAsk: (n) => `You are deleting ${n} rows from the log. Are you sure?`,
    library: 'Library', search: 'Search: artist, title', allCats: 'All categories', category: 'Category', close: 'Close', more: 'More', noHit: 'No results',
    insBefore: 'Inserted before the selected row', insEnd: 'Inserted at the end of the hour', add: (t) => `Insert: ${t}`, swapTo: (t) => `Replace with: ${t}`,
    loading: 'Loading…', noConn: 'No fresh connection to Éter.',
    kinds: { music: 'Music', jingle: 'Jingle', ad: 'Ad', news: 'News', voicetrack: 'Voice track', playlist: 'Playlist', note: 'Note', other: 'Other' },
    playLog: 'Play log', adProof: 'Ad proof of play', from: 'From', to: 'To', anyType: 'all', find: 'Search', findHint: 'artist or title',
    yesterday: 'Yesterday', week: 'Last 7 days', csv: 'Download CSV', csvSum: 'Summary CSV', busy: 'Working…', moreRows: 'More rows', noRows: 'No data for this period.',
    range: 'The period can be 92 days at most, and it must not start after it ends.', rows: (a, b) => `${a} of ${b} rows`,
    aired: 'Aired', artist: 'Artist', title: 'Title', player: 'Player', mode: 'Mode', end: 'Ending', auto: 'Auto',
    reasons: { finished: 'played out', mixed: 'crossfaded', faded: 'faded out', stopped: 'stopped', error: 'interrupted', '': 'playing' },
    campaign: 'Campaign', client: 'Client', sched: 'Scheduled', done: 'Aired', total: 'Total length', spot: 'Spot',
    cEnd: 'end', fileLog: 'play-log', fileAds: 'ad-proof', fileSum: 'ad-summary',
  });
  const DE = Object.assign({}, EN, {
    air: 'Regieraum', airShort: 'Sendung', log: 'Sendeplan', plan: 'Planung', rep: 'Berichte', sections: 'Bereiche',
    today: 'Heute', prevDay: 'Vorheriger Tag', nextDay: 'Nächster Tag', past: 'gelaufen', onAir: 'läuft', short: 'zu kurz', none: 'nicht erzeugt', held: 'gesperrt',
    genLater: 'Wähle hier Tag und Stunde. Erzeugt werden die Playlists vorerst im Studio.',
    items: (n) => `${n} Elemente`, when: 'Beginn', type: 'Typ', what: 'Interpret – Titel', len: 'Länge', empty: 'In dieser Stunde ist nichts.',
    move: 'Verschieben', swap: 'Ersetzen', del: 'Löschen', undo: 'Rückgängig', insert: 'Einfügen', cancel: 'Abbrechen', toEnd: 'Ans Ende der Stunde',
    moveHint: 'Tippe die Zeile an, vor der es stehen soll.', swapHint: 'Wähle den Ersatz aus der Bibliothek.', selected: (n) => `${n} ausgewählt`,
    readOnly: 'Gelaufene Stunde: nur lesbar.', help: 'Mit der Maus ziehbar. Gelaufene, laufende und geladene Zeilen sind nur lesbar.', loaded: 'geladen',
    delAsk: (n) => `Du löschst ${n} Zeilen aus dem Sendeplan. Sicher?`,
    library: 'Bibliothek', search: 'Suche: Interpret, Titel', allCats: 'Alle Kategorien', category: 'Kategorie', close: 'Schließen', more: 'Mehr', noHit: 'Keine Treffer',
    insBefore: 'Wird vor der ausgewählten Zeile eingefügt', insEnd: 'Wird am Ende der Stunde eingefügt', add: (t) => `Einfügen: ${t}`, swapTo: (t) => `Ersetzen durch: ${t}`,
    loading: 'Lade…', noConn: 'Keine aktuelle Verbindung zu Éter.',
    kinds: { music: 'Musik', jingle: 'Jingle', ad: 'Werbung', news: 'Nachrichten', voicetrack: 'Voice-Track', playlist: 'Playlist', note: 'Notiz', other: 'Sonstiges' },
    playLog: 'Sendeprotokoll', adProof: 'Werbenachweis', from: 'Von', to: 'Bis', anyType: 'alle', find: 'Suche', findHint: 'Interpret oder Titel',
    yesterday: 'Gestern', week: 'Letzte 7 Tage', csv: 'CSV herunterladen', csvSum: 'Übersicht als CSV', busy: 'Wird erstellt…', moreRows: 'Mehr Zeilen', noRows: 'Für diesen Zeitraum gibt es keine Daten.',
    range: 'Der Zeitraum darf höchstens 92 Tage lang sein und nicht nach seinem Ende beginnen.', rows: (a, b) => `${a} von ${b} Zeilen`,
    aired: 'Gesendet', artist: 'Interpret', title: 'Titel', player: 'Player', mode: 'Modus', end: 'Ende', auto: 'Automatik',
    reasons: { finished: 'ausgespielt', mixed: 'überblendet', faded: 'ausgeblendet', stopped: 'gestoppt', error: 'abgebrochen', '': 'läuft' },
    campaign: 'Kampagne', client: 'Auftraggeber', sched: 'Geplant', done: 'Gesendet', total: 'Gesamtlänge', spot: 'Spot',
    cEnd: 'ende', fileLog: 'sendeprotokoll', fileAds: 'werbenachweis', fileSum: 'werbeuebersicht',
  });
  const NL = Object.assign({}, EN, {
    air: 'Regiekamer', airShort: 'Uitzending', log: 'Draaiboek', plan: 'Programmering', rep: 'Rapporten', sections: 'Onderdelen',
    today: 'Vandaag', prevDay: 'Vorige dag', nextDay: 'Volgende dag', past: 'uitgezonden', onAir: 'speelt', short: 'te kort', none: 'niet gegenereerd', held: 'vergrendeld',
    genLater: 'Kies hier de dag en het uur. Het genereren gebeurt voorlopig in de studio.',
    items: (n) => `${n} items`, when: 'Start', type: 'Type', what: 'Artiest – titel', len: 'Duur', empty: 'In dit uur staat niets.',
    move: 'Verplaatsen', swap: 'Vervangen', del: 'Verwijderen', undo: 'Ongedaan maken', insert: 'Invoegen', cancel: 'Annuleren', toEnd: 'Naar het einde van het uur',
    moveHint: 'Tik op de rij waar het vóór moet komen.', swapHint: 'Kies de vervanger uit de bibliotheek.', selected: (n) => `${n} geselecteerd`,
    readOnly: 'Uitgezonden uur: alleen lezen.', help: 'Met de muis te slepen. Uitgezonden, spelende en geladen rijen zijn alleen-lezen.', loaded: 'geladen',
    delAsk: (n) => `Je verwijdert ${n} rijen uit het draaiboek. Weet je het zeker?`,
    library: 'Bibliotheek', search: 'Zoeken: artiest, titel', allCats: 'Alle categorieën', category: 'Categorie', close: 'Sluiten', more: 'Meer', noHit: 'Geen resultaten',
    insBefore: 'Wordt vóór de geselecteerde rij ingevoegd', insEnd: 'Wordt aan het einde van het uur ingevoegd', add: (t) => `Invoegen: ${t}`, swapTo: (t) => `Vervangen door: ${t}`,
    loading: 'Laden…', noConn: 'Geen actuele verbinding met Éter.',
    kinds: { music: 'Muziek', jingle: 'Jingle', ad: 'Reclame', news: 'Nieuws', voicetrack: 'Voicetrack', playlist: 'Playlist', note: 'Notitie', other: 'Overig' },
    playLog: 'Afspeellog', adProof: 'Reclameverantwoording', from: 'Van', to: 'Tot en met', anyType: 'alles', find: 'Zoeken', findHint: 'artiest of titel',
    yesterday: 'Gisteren', week: 'Laatste 7 dagen', csv: 'CSV downloaden', csvSum: 'Overzicht als CSV', busy: 'Bezig…', moreRows: 'Meer rijen', noRows: 'Geen gegevens voor deze periode.',
    range: 'De periode mag hoogstens 92 dagen zijn en niet na het einde beginnen.', rows: (a, b) => `${a} van ${b} rijen`,
    aired: 'Uitgezonden', artist: 'Artiest', title: 'Titel', player: 'Speler', mode: 'Modus', end: 'Einde', auto: 'Automaat',
    reasons: { finished: 'uitgespeeld', mixed: 'overgevloeid', faded: 'uitgefade', stopped: 'gestopt', error: 'afgebroken', '': 'speelt' },
    campaign: 'Campagne', client: 'Opdrachtgever', sched: 'Gepland', done: 'Uitgezonden', total: 'Totale duur', spot: 'Spot',
    cEnd: 'einde', fileLog: 'afspeellog', fileAds: 'reclameverantwoording', fileSum: 'reclameoverzicht',
  });
  const FR = Object.assign({}, EN, {
    air: 'Régie', airShort: 'Antenne', log: 'Conducteur', plan: 'Programmation', rep: 'Rapports', sections: 'Sections',
    today: 'Aujourd’hui', prevDay: 'Jour précédent', nextDay: 'Jour suivant', past: 'diffusé', onAir: 'à l’antenne', short: 'trop court', none: 'non généré', held: 'verrouillé',
    genLater: 'Choisissez ici le jour et l’heure. Pour l’instant, la génération se fait au studio.',
    items: (n) => `${n} éléments`, when: 'Début', type: 'Type', what: 'Artiste – titre', len: 'Durée', empty: 'Il n’y a rien dans cette heure.',
    move: 'Déplacer', swap: 'Remplacer', del: 'Supprimer', undo: 'Annuler l’action', insert: 'Insérer', cancel: 'Annuler', toEnd: 'À la fin de l’heure',
    moveHint: 'Touchez la ligne devant laquelle le placer.', swapHint: 'Choisissez le remplaçant dans la bibliothèque.', selected: (n) => `${n} sélectionnés`,
    readOnly: 'Heure diffusée : lecture seule.', help: 'Déplaçable à la souris. Les lignes diffusées, en cours ou chargées sont en lecture seule.', loaded: 'chargé',
    delAsk: (n) => `Vous supprimez ${n} lignes du conducteur. Confirmer ?`,
    library: 'Bibliothèque', search: 'Recherche : artiste, titre', allCats: 'Toutes les catégories', category: 'Catégorie', close: 'Fermer', more: 'Plus', noHit: 'Aucun résultat',
    insBefore: 'Insertion avant la ligne sélectionnée', insEnd: 'Insertion à la fin de l’heure', add: (t) => `Insérer : ${t}`, swapTo: (t) => `Remplacer par : ${t}`,
    loading: 'Chargement…', noConn: 'Pas de connexion à jour avec Éter.',
    kinds: { music: 'Musique', jingle: 'Jingle', ad: 'Publicité', news: 'Infos', voicetrack: 'Voix off', playlist: 'Playlist', note: 'Note', other: 'Autre' },
    playLog: 'Journal de diffusion', adProof: 'Justificatif publicitaire', from: 'Du', to: 'Au', anyType: 'tous', find: 'Recherche', findHint: 'artiste ou titre',
    yesterday: 'Hier', week: '7 derniers jours', csv: 'Télécharger en CSV', csvSum: 'Synthèse en CSV', busy: 'En cours…', moreRows: 'Plus de lignes', noRows: 'Aucune donnée pour cette période.',
    range: 'La période ne peut dépasser 92 jours et ne doit pas commencer après sa fin.', rows: (a, b) => `${a} sur ${b} lignes`,
    aired: 'Diffusé', artist: 'Artiste', title: 'Titre', player: 'Lecteur', mode: 'Mode', end: 'Fin', auto: 'Auto',
    reasons: { finished: 'joué en entier', mixed: 'enchaîné', faded: 'fondu', stopped: 'arrêté', error: 'interrompu', '': 'en lecture' },
    campaign: 'Campagne', client: 'Annonceur', sched: 'Programmé', done: 'Diffusé', total: 'Durée totale', spot: 'Spot',
    cEnd: 'fin', fileLog: 'journal-diffusion', fileAds: 'justificatif-pub', fileSum: 'synthese-pub',
  });
  const T = { hu: HU, en: EN, de: DE, nl: NL, fr: FR }[lang] || EN;

  const pad = (n) => String(n).padStart(2, '0');
  const dayInt = (d) => d.getFullYear() * 10000 + (d.getMonth() + 1) * 100 + d.getDate();
  const dateOf = (n) => new Date(Math.floor(n / 10000), Math.floor(n / 100) % 100 - 1, n % 100, 12);
  const iso = (n) => `${Math.floor(n / 10000)}-${pad(Math.floor(n / 100) % 100)}-${pad(n % 100)}`;
  const addDays = (n, k) => { const d = dateOf(n); d.setDate(d.getDate() + k); return dayInt(d); };
  const dayName = (n) => dateOf(n).toLocaleDateString(lang, { month: 'short', day: 'numeric', weekday: 'short' });
  const kindName = (k) => T.kinds[k] || k;
  const dur = (ms) => (ms < 0 ? '' : fmt(ms));

  let section = 'air';
  const views = {
    log: el('section', { class: 'view nlog', hidden: true }),
    rep: el('section', { class: 'view nrep', hidden: true }),
  };
  const nav = el('nav', { class: 'sections', 'aria-label': T.sections, hidden: true });

  // ---- The Log page ------------------------------------------------------------------------------------------------

  const N = { day: 0, today: 0, hours: [], key: 0, rows: [], ro: false, sel: new Set(), anchor: null, mode: '', drag: null,
    at: 0, rev: '', busy: false, again: false, error: '', libOpen: false,
    lib: { q: '', cat: 0, items: [], n: -1, id: 0, busy: false }, cats: false };
  const L = {};      // its elements

  const editable = () => can('playlist') && !N.ro && fresh() && !S.locked;
  const pending = (r) => r.st === 'pending';
  const picked = () => N.rows.filter((r) => N.sel.has(r.id) && pending(r));
  const hourName = () => (N.hours.find((h) => h.key === N.key) || {}).name || '';

  function buildLog() {
    L.side = el('aside', { class: 'card nl-side' });
    L.head = el('div', { class: 'nl-head' });
    L.hint = el('div', { class: 'modebar', hidden: true });
    L.list = el('div', { class: 'nl-list' });
    L.foot = el('div', { class: 'foot muted small' });
    L.main = el('div', { class: 'card nl-main' }, L.head, L.hint, L.list, L.foot);
    let timer = 0;
    L.search = el('input', { id: 'nl-search', type: 'search', autocomplete: 'off', maxlength: '100', placeholder: T.search, 'aria-label': T.search,
      oninput: () => { clearTimeout(timer); timer = setTimeout(() => { N.lib.q = L.search.value.trim(); loadLib(true); }, 250); } });
    L.cat = el('select', { id: 'nl-cat', 'aria-label': T.category, onchange: () => { N.lib.cat = Number(L.cat.value); loadLib(true); } }, el('option', { value: 0, text: T.allCats }));
    L.libNote = el('span', { class: 'muted small' });
    L.hits = el('div', { class: 'nl-hits' });
    L.lib = el('aside', { class: 'card nl-lib' },
      el('div', { class: 'nl-libhead' }, el('div', { class: 'row' }, el('strong', { class: 'grow', text: T.library }),
        el('button', { class: 'nl-close small-btn', text: T.close, onclick: () => { N.libOpen = false; if (N.mode === 'swap') N.mode = ''; drawLog(); } })),
        L.search, L.cat, L.libNote), L.hits);
    views.log.replaceChildren(L.side, L.main, L.lib);
  }

  async function refresh() {
    if (section !== 'log' || !fresh()) return;
    if (N.busy) { N.again = true; return; }
    N.busy = true;
    try {
      const asked = N.day;
      const h = await ask('hours', { day: asked });
      if (N.day !== asked) { N.busy = false; refresh(); return; }       // another day was chosen meanwhile
      N.hours = h.hours || [];
      N.today = h.today;
      N.day = h.day;
      if (!N.hours.some((x) => x.key === N.key)) {
        const air = N.hours.find((x) => x.st === 'air');
        N.key = (air || N.hours.find((x) => x.st !== 'past') || N.hours[0] || {}).key || 0;
      }
      if (N.key) {
        const key = N.key;
        const d = await ask('hour', { key });
        if (key === N.key) {
          N.rows = d.rows || [];
          N.ro = !!d.ro;
          const have = new Set(N.rows.filter(pending).map((r) => r.id));
          N.sel = new Set([...N.sel].filter((id) => have.has(id)));
        } else N.again = true;
      }
      N.error = '';
    } catch (e) { N.error = e.message; }
    N.at = Date.now();
    N.busy = false;
    drawLog();
    if (N.again) { N.again = false; refresh(); }
  }

  function goDay(day) {
    N.day = day;
    N.key = 0;
    N.rows = [];
    N.sel.clear();
    N.mode = '';
    drawLog();
    refresh();
  }
  function goHour(key) {
    if (key === N.key) return;
    N.key = key;
    N.rows = [];
    N.ro = true;
    N.sel.clear();
    N.mode = '';
    drawLog();
    refresh();
  }

  const label = (what) => `${T.log}: ${what}`;
  function moveTo(before, ids) {
    if (!ids.length || ids.includes(before)) return;
    send('dmove', { key: N.key, ids, before }, label(`${T.move} (${ids.length})`));
    N.mode = '';
    N.sel.clear();
    drawLog();
  }
  function removeSel() {
    const ids = picked().map((r) => r.id);
    if (!ids.length || !editable()) return;
    const go = () => { send('ddel', { key: N.key, ids }, label(`${T.del} (${ids.length})`)); N.sel.clear(); drawLog(); };
    if (ids.length === 1) go(); else openSheet({ text: T.delAsk(ids.length), yes: T.del, fn: go });
  }
  function useItem(it) {
    if (!editable()) return;
    const sel = picked();
    if (N.mode === 'swap') {
      if (sel.length !== 1) return;
      send('dswap', { key: N.key, id: sel[0].id, item: it.id }, label(T.swapTo(it.title)));
      N.mode = '';
      N.sel.clear();
      N.libOpen = false;
    } else {
      send('dins', { key: N.key, items: [it.id], before: sel.length ? sel[0].id : 0 }, label(T.add(it.title)));
    }
    drawLog();
  }

  function rowClick(r, e) {
    if (!editable()) return;
    if (N.mode === 'move') { if (r.st === 'pending' || r.st === 'cued') moveTo(r.id, picked().map((x) => x.id)); return; }
    if (!pending(r)) return;
    if (e.shiftKey && N.anchor !== null) {
      const list = N.rows.filter(pending);
      const a = list.findIndex((x) => x.id === N.anchor), b = list.findIndex((x) => x.id === r.id);
      if (a >= 0 && b >= 0) for (let i = Math.min(a, b); i <= Math.max(a, b) && N.sel.size < 50; i++) N.sel.add(list[i].id);
    } else if (e.ctrlKey || e.metaKey || e.target.type === 'checkbox' || matchMedia('(pointer: coarse)').matches) {
      if (N.sel.has(r.id)) N.sel.delete(r.id); else if (N.sel.size < 50) N.sel.add(r.id);
      N.anchor = r.id;
    } else {
      const only = N.sel.size === 1 && N.sel.has(r.id);
      N.sel.clear();
      if (!only) N.sel.add(r.id);
      N.anchor = r.id;
    }
    drawLog();
  }

  function rowNode(r) {
    const can2 = editable();
    const drop = can2 && (r.st === 'pending' || r.st === 'cued');
    const box = can2 && pending(r) ? el('input', { type: 'checkbox', checked: N.sel.has(r.id), 'aria-label': r.title }) : el('span');
    const row = el('div', {
      class: `nl-row ${r.st}${N.sel.has(r.id) ? ' sel' : ''}${N.mode === 'move' && drop && !N.sel.has(r.id) ? ' target' : ''}`,
      draggable: can2 && pending(r) ? 'true' : null,
      onclick: (e) => rowClick(r, e),
      ondragstart: (e) => { N.drag = N.sel.has(r.id) ? picked().map((x) => x.id) : [r.id]; e.dataTransfer.effectAllowed = 'move'; e.dataTransfer.setData('text/plain', ''); },
      ondragend: () => { N.drag = null; drawLog(); },
      ondragover: (e) => { if (N.drag && drop) { e.preventDefault(); row.classList.add('over'); } },
      ondragleave: () => row.classList.remove('over'),
      ondrop: (e) => { e.preventDefault(); row.classList.remove('over'); const ids = N.drag; N.drag = null; if (ids && drop) moveTo(r.id, ids); },
    },
    box,
    el('span', { class: 'nl-when', text: r.start }),
    el('span', { class: `nl-kind k-${r.kind}`, text: kindName(r.kind) }),
    el('span', { class: 'nl-what cut', text: r.artist ? `${r.artist} – ${r.title}` : r.title }),
    el('span', { class: 'nl-len', text: fmt(r.lenMs) }),
    el('span', { class: 'nl-mark', text: r.st === 'playing' ? T.onAir : r.st === 'cued' ? T.loaded : r.fixed ? `FIX ${r.fixed}` : r.held ? T.held : '' }));
    return row;
  }

  function drawLog() {
    if (section !== 'log') return;
    const ok = fresh();
    // Day and hours
    const hourState = (h) => (h.st === 'past' ? T.past : h.st === 'air' ? T.onAir : h.st === 'none' ? T.none : h.st === 'short' ? `${fmt(h.ms)} · ${T.short}` : fmt(h.ms));
    memo('side', [N.day, N.today, N.key, N.hours, ok, S.kind], () => {
      const moved = L.kind !== S.kind;      // a new layout: the chosen hour is brought into view again
      L.kind = S.kind;
      const keep = L.side.querySelector('.nl-hours');
      const top = keep ? keep.scrollTop : 0, left = keep ? keep.scrollLeft : 0;
      const list = el('div', { class: 'nl-hours' }, ...N.hours.map((h) => el('button', {
        class: `nl-hour ${h.st}${h.key === N.key ? ' on' : ''}`, 'aria-pressed': String(h.key === N.key), onclick: () => goHour(h.key) },
      el('span', { text: h.name }), el('span', { class: 'nl-state', text: hourState(h) + (h.held ? ` · ${T.held}` : '') }))));
      L.side.replaceChildren(
        el('div', { class: 'nl-day' },
          el('button', { 'aria-label': T.prevDay, text: '‹', disabled: !ok, onclick: () => goDay(addDays(N.day, -1)) }),
          el('button', { class: 'grow strong', text: N.day ? (N.day === N.today ? `${T.today} · ${dayName(N.day)}` : dayName(N.day)) : T.loading, disabled: !ok, onclick: () => goDay(0) }),
          el('button', { 'aria-label': T.nextDay, text: '›', disabled: !ok, onclick: () => goDay(addDays(N.day, 1)) })),
        list, el('p', { class: 'muted small nl-note', text: T.genLater }));
      list.scrollTop = top;
      list.scrollLeft = left;
      const on = list.querySelector('.on');
      if (on && (moved || !keep?.querySelector('.on'))) on.scrollIntoView({ block: 'nearest', inline: 'center' });
    });
    const can2 = editable();
    const sel = picked();
    if (N.mode === 'move' && !sel.length) N.mode = '';
    if (N.mode === 'swap' && sel.length !== 1) N.mode = '';
    memo('head', [N.key, hourName(), N.rows.length, sel.length, N.mode, can2, N.ro], () => {
      const total = N.rows.reduce((a, r) => a + r.lenMs, 0);
      const act = (text, on, fn, cls) => (can('playlist') && !N.ro ? el('button', { class: cls, disabled: !can2 || !on, onclick: fn, text }) : null);
      L.head.replaceChildren(...[
        el('strong', { class: 'nl-title', text: hourName() }),
        el('span', { class: 'muted', text: `${T.items(N.rows.length)} · ${fmt(total)}${sel.length ? ` · ${T.selected(sel.length)}` : ''}` }),
        el('span', { class: 'grow' }),
        act(T.insert, true, () => { N.libOpen = true; drawLog(); openLib(); L.search.focus(); }, 'nl-open'),
        act(T.move, sel.length > 0, () => { N.mode = N.mode === 'move' ? '' : 'move'; drawLog(); }, N.mode === 'move' ? 'on' : ''),
        act(T.swap, sel.length === 1, () => { N.mode = 'swap'; N.libOpen = true; drawLog(); openLib(); L.search.focus(); }, N.mode === 'swap' ? 'on' : ''),
        act(T.del, sel.length > 0, removeSel, 'danger'),
        act(T.undo, true, () => send('dundo', {}, label(T.undo))),
      ].filter(Boolean));
    });
    L.hint.hidden = !N.mode;
    memo('hint', [N.mode], () => {
      L.hint.replaceChildren(...(N.mode ? [el('span', { class: 'grow', text: N.mode === 'move' ? T.moveHint : T.swapHint }),
        el('button', { text: T.cancel, onclick: () => { N.mode = ''; drawLog(); } })] : []));
    });
    if (!N.drag) {
      memo('rows', [N.key, N.rows, [...N.sel], N.mode, can2, N.error, N.at > 0], () => {
        const top = L.list.scrollTop;
        const end = can2 ? el('div', { class: `nl-end${N.mode === 'move' ? ' target' : ''}`, text: N.mode === 'move' ? T.toEnd : '',
          onclick: () => { if (N.mode === 'move') moveTo(0, picked().map((x) => x.id)); },
          ondragover: (e) => { if (N.drag) { e.preventDefault(); e.currentTarget.classList.add('over'); } },
          ondragleave: (e) => e.currentTarget.classList.remove('over'),
          ondrop: (e) => { e.preventDefault(); const ids = N.drag; N.drag = null; if (ids) moveTo(0, ids); } }) : null;
        L.list.replaceChildren(...[
          el('div', { class: 'nl-row nl-cols' }, el('span'), el('span', { text: T.when }), el('span', { text: T.type }), el('span', { text: T.what }), el('span', { class: 'nl-len', text: T.len }), el('span')),
          ...N.rows.map(rowNode),
          N.rows.length ? null : el('p', { class: 'muted pad', text: N.error || (N.at ? T.empty : T.loading) }),
          end,
        ].filter(Boolean));
        L.list.scrollTop = top;
      });
    }
    L.foot.textContent = !ok ? T.noConn : N.error ? N.error : N.ro ? T.readOnly : T.help;
    L.lib.hidden = !can('playlist') || N.ro;
    L.lib.classList.toggle('open', N.libOpen);
    L.libNote.textContent = N.mode === 'swap' ? T.swapHint : sel.length ? T.insBefore : T.insEnd;
    drawHits(can2);
  }

  function drawHits(can2) {
    const l = N.lib;
    memo('hits', [l.id, l.items.length, l.n, l.busy, can2, N.mode, l.error], () => {
      const top = L.hits.scrollTop;
      L.hits.replaceChildren(...[
        ...l.items.map((it) => {
          const dot = el('span', { class: 'dot' });
          if (/^#[0-9a-fA-F]{6}$/.test(it.cc || '')) dot.style.backgroundColor = it.cc;
          return el('div', { class: 'hit' }, dot,
            el('span', { class: 'two' }, el('span', { class: 'ttl', text: it.artist ? `${it.artist} – ${it.title}` : it.title }), el('span', { class: 'art', text: fmt(it.lenMs || 0) })),
            el('button', { disabled: !can2, 'aria-label': N.mode === 'swap' ? T.swapTo(it.title) : T.add(it.title), text: N.mode === 'swap' ? T.swap : '+', onclick: () => useItem(it) }));
        }),
        l.error ? el('p', { class: 'muted pad', text: l.error }) : l.n === 0 && !l.busy ? el('p', { class: 'muted pad', text: T.noHit }) : null,
        l.items.length < l.n ? el('button', { class: 'nl-more', text: T.more, onclick: () => loadLib(false) }) : null,
      ].filter(Boolean));
      L.hits.scrollTop = top;
    });
  }

  async function openLib() {
    if (!can('playlist') || !fresh()) return;
    if (!N.cats) {
      N.cats = true;
      try {
        const c = (await ask('cats')).cats || [];
        L.cat.replaceChildren(el('option', { value: 0, text: T.allCats }), ...c.map((x) => el('option', { value: x.id, text: `${x.name} (${x.n})` })));
        L.cat.value = String(N.lib.cat);
      } catch (e) { N.cats = false; }
    }
    if (N.lib.n < 0 && !N.lib.busy) loadLib(true);
  }
  async function loadLib(anew) {
    const l = N.lib;
    if (!anew && (l.busy || l.items.length >= l.n)) return;
    const mine = anew ? ++l.id : l.id;
    l.busy = true;
    l.error = '';
    try {
      const d = await ask('lib', { q: l.q, cat: l.cat, sort: 'title', from: anew ? 0 : l.items.length });
      if (mine !== l.id) return;
      if (d.busy) { setTimeout(() => { if (mine === l.id) loadLib(true); }, 600); return; }
      l.items = anew ? d.items : l.items.concat(d.items);
      l.n = d.n;
      if (anew) L.hits.scrollTop = 0;
    } catch (e) {
      if (mine !== l.id) return;
      l.error = e.message;
    }
    l.busy = false;
    drawLog();
  }

  const memos = {};
  function memo(name, inputs, fn) {
    const key = JSON.stringify(inputs);
    if (memos[name] === key) return;
    memos[name] = key;
    fn();
  }

  // ---- Reports -----------------------------------------------------------------------------------------------------

  const R = { tab: 'report', rows: [], n: 0, sum: [], id: 0, busy: false, csv: false, error: '', loaded: false };
  const P = {};

  function buildRep() {
    const today = dayInt(new Date());
    const tabBtn = (t, text) => el('button', { onclick: () => { R.tab = t; load(); }, text, 'data-tab': t });
    P.tabs = el('div', { class: 'nr-tabs' }, tabBtn('report', T.playLog), tabBtn('ads', T.adProof));
    P.from = el('input', { type: 'date', id: 'nr-from', value: iso(today), onchange: () => load() });
    P.to = el('input', { type: 'date', id: 'nr-to', value: iso(today), onchange: () => load() });
    P.kind = el('select', { id: 'nr-kind', onchange: () => load() }, el('option', { value: '', text: T.anyType }),
      ...['music', 'jingle', 'ad', 'news', 'voicetrack', 'other'].map((k) => el('option', { value: k, text: kindName(k) })));
    let timer = 0;
    P.q = el('input', { type: 'search', id: 'nr-q', maxlength: '100', autocomplete: 'off', placeholder: T.findHint, oninput: () => { clearTimeout(timer); timer = setTimeout(load, 300); } });
    const quick = (text, a, b) => el('button', { text, onclick: () => { const now = dayInt(new Date()); P.from.value = iso(addDays(now, a)); P.to.value = iso(addDays(now, b)); load(); } });
    const field = (text, input) => el('label', {}, el('span', { text }), input);
    P.kindField = field(T.type, P.kind);
    P.qField = field(T.find, P.q);
    P.csv = el('button', { class: 'primary', id: 'nr-csv', onclick: () => download(false) });
    P.csvSum = el('button', { id: 'nr-sum', text: T.csvSum, onclick: () => download(true) });
    P.note = el('div', { class: 'foot muted small' });
    P.table = el('div', { class: 'nr-scroll' });
    views.rep.replaceChildren(el('div', { class: 'card nr' }, P.tabs,
      el('div', { class: 'nr-filters' }, field(T.from, P.from), field(T.to, P.to), P.kindField, P.qField,
        quick(T.today, 0, 0), quick(T.yesterday, -1, -1), quick(T.week, -6, 0), el('span', { class: 'grow' }), P.csvSum, P.csv),
      P.table, P.note));
  }

  const dayArg = (input) => Number(input.value.replace(/-/g, '')) || 0;
  function query(offset) {
    const a = { from: dayArg(P.from), to: dayArg(P.to), offset };
    if (R.tab === 'report') Object.assign(a, { kind: P.kind.value, q: P.q.value.trim() });
    return a;
  }

  async function load(more) {
    if (!can('reports') || !fresh()) return;
    const tab = R.tab, mine = ++R.id, args = query(more === true ? R.rows.length : 0);
    R.busy = true;
    if (more !== true) { R.rows = []; R.sum = []; R.n = 0; }
    R.error = '';
    drawRep();
    try {
      if (!args.from || !args.to) throw new Error(T.range);
      const d = await ask(tab, args);
      if (mine !== R.id) return;
      if (d.bad) throw new Error(T.range);
      R.rows = R.rows.concat(d.rows || []);
      R.n = d.n;
      R.sum = d.sum || R.sum;
      R.loaded = true;
    } catch (e) {
      if (mine !== R.id) return;
      R.error = e.message;
    }
    R.busy = false;
    drawRep();
  }

  const shortWhen = (s) => `${s.slice(5, 7)}.${s.slice(8, 10)}. ${s.slice(11)}`;
  const logCells = (r, when) => [when(r[0]), kindName(r[1]), r[2], r[3], dur(r[4]), ['', 'A', 'B', 'C', 'D'][r[5]] || '', r[6] === 'auto' ? T.auto : r[6] === 'assist' ? T.assist : r[6], T.reasons[r[7]] ?? r[7]];
  const adCells = (r, when) => [when(r[0]), r[1], r[2], r[3], dur(r[4])];
  const sumCells = (r) => [r[0], r[1], r[2], r[3], dur(r[4])];
  const logHead = () => [T.aired, T.type, T.artist, T.title, T.len, T.player, T.mode, T.end];
  const adHead = () => [T.aired, T.campaign, T.client, T.spot, T.len];
  const sumHead = () => [T.campaign, T.client, T.sched, T.done, T.total];

  const table = (head, rows) => el('table', {}, el('thead', {}, el('tr', {}, ...head.map((h) => el('th', { text: h })))),
    el('tbody', {}, ...rows.map((r) => el('tr', {}, ...r.map((c) => el('td', { text: String(c) }))))));

  function drawRep() {
    if (section !== 'rep') return;
    const ads = R.tab === 'ads';
    for (const b of P.tabs.children) { b.classList.toggle('on', b.dataset.tab === R.tab); b.setAttribute('aria-pressed', String(b.dataset.tab === R.tab)); }
    P.kindField.hidden = ads;
    P.qField.hidden = ads;
    P.csvSum.hidden = !ads;
    P.csv.textContent = R.csv ? T.busy : T.csv;
    P.csv.disabled = R.csv || R.busy || !R.n || !fresh();
    P.csvSum.disabled = R.csv || R.busy || !R.sum.length || !fresh();
    const top = P.table.scrollTop;
    const parts = [];
    if (ads && R.sum.length) parts.push(table(sumHead(), R.sum.map(sumCells)));
    if (R.rows.length) parts.push(table(ads ? adHead() : logHead(), R.rows.map((r) => (ads ? adCells(r, shortWhen) : logCells(r, shortWhen)))));
    if (!parts.length) parts.push(el('p', { class: 'muted pad', text: R.busy ? T.loading : R.error || T.noRows }));
    if (!R.busy && R.rows.length < R.n) parts.push(el('button', { class: 'nl-more', text: T.moreRows, onclick: () => load(true) }));
    P.table.replaceChildren(...parts);
    P.table.scrollTop = top;
    P.note.textContent = R.error || (R.busy ? T.loading : T.rows(R.rows.length, R.n));
  }

  // A cell that a spreadsheet would read as a formula gets an apostrophe in front.
  const csvCell = (v) => { let s = String(v); if (/^[=+\-@\t\r]/.test(s)) s = `'${s}`; return `"${s.replace(/"/g, '""')}"`; };
  async function download(summary) {
    if (R.csv) return;
    const tab = R.tab, args = query(0), id = R.id;
    const ads = tab === 'ads';
    R.csv = true;
    drawRep();
    try {
      let head, rows;
      if (summary) {
        head = sumHead();
        rows = R.sum.map(sumCells);
      } else {
        const all = [];
        for (;;) {
          const d = await ask(tab, Object.assign({}, args, { offset: all.length }));
          if (d.bad) throw new Error(T.range);
          all.push(...(d.rows || []));
          if (!d.rows || !d.rows.length || all.length >= d.n) break;
        }
        head = ads ? adHead() : logHead();
        rows = all.map((r) => (ads ? adCells(r, (s) => s) : logCells(r, (s) => s)));
      }
      const text = '\ufeff' + [head, ...rows].map((r) => r.map(csvCell).join(';')).join('\r\n') + '\r\n';
      const url = URL.createObjectURL(new Blob([text], { type: 'text/csv;charset=utf-8' }));
      const a = el('a', { href: url, download: `${summary ? T.fileSum : ads ? T.fileAds : T.fileLog}-${iso(args.from)}_${iso(args.to)}.csv` });
      document.body.append(a);
      a.click();
      a.remove();
      setTimeout(() => URL.revokeObjectURL(url), 10000);
    } catch (e) { if (id === R.id) R.error = e.message; }
    R.csv = false;
    drawRep();
  }

  // ---- The Schedule page (sched.js) --------------------------------------------------------------------------------

  const plan = window.EterSched({ el, ask, send, can, fresh, openSheet, S, lang, redraw: () => render(),
    openLog: (day) => { go('log'); goDay(day); } });
  views.plan = plan.view;

  // ---- The section switch ------------------------------------------------------------------------------------------

  const allowed = () => ['air', ...(can('view') ? ['log'] : []), ...(can('schedule') ? ['plan'] : []), ...(can('reports') ? ['rep'] : [])];

  function go(s) {
    section = s;
    S.sheet = null;
    ctx.shown();          // app.js hides or shows the control room right away, and calls render() below
    if (s === 'log') { N.at = 0; refresh(); openLib(); }
    if (s === 'rep') load();
    if (s === 'plan') plan.open();
  }

  let navKey = '';
  function render() {
    const list = allowed();
    if (fresh() && !list.includes(section)) section = 'air';
    const key = list.join() + section;
    if (key !== navKey) {
      navKey = key;
      nav.hidden = list.length < 2;
      nav.replaceChildren(...list.map((s) => el('button', { id: 'sec-' + s, class: s === section ? 'on' : '', 'aria-pressed': String(s === section), onclick: () => go(s),
        text: s === 'air' ? (S.kind === 'phone' ? T.airShort : T.air) : T[s] })));
    }
    document.body.dataset.section = section;
    views.log.hidden = section !== 'log';
    views.rep.hidden = section !== 'rep';
    views.plan.hidden = section !== 'plan';
    if (section === 'plan') plan.render();
    if (section === 'log') {
      const rev = (S.state && S.state.pl && S.state.pl.rev) || '';
      const age = Date.now() - N.at;
      if (fresh() && !N.busy && (age > 10000 || (rev !== N.rev && age > 1500))) { N.rev = rev; refresh(); openLib(); }
      drawLog();
    }
    if (section === 'rep') {
      if (!R.loaded && !R.busy && !R.error && fresh()) load();
      drawRep();
    }
  }

  buildLog();
  buildRep();
  document.addEventListener('keydown', (e) => {
    if (section !== 'log' || S.sheet) return;
    if (e.key === 'Escape') { N.mode = ''; N.sel.clear(); N.libOpen = false; drawLog(); }
    if (e.key === 'Delete' && !/^(INPUT|SELECT|TEXTAREA)$/.test((document.activeElement || {}).tagName) ) removeSel();
  });

  return { nav, views, render, section: () => section,
    // A command of these pages has been answered: show what it did.
    answered: () => { if (section === 'log') setTimeout(refresh, 100); if (section === 'plan') plan.answered(); } };
};
