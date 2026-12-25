// Éter voice tracking in the browser: the hours of the playlist are downloaded with the end and the beginning of the songs,
// speech is recorded between them (also without a connection), and only the speech is sent to the studio. The page is served
// by Éter over HTTPS, the device key and the pairing are the same as on the control page. Protocol: docs/remote-control.md.
// All HTML is built with textContent.
'use strict';

(() => {
  const EN = {
    title: 'Éter Voice track', head: 'Voice track', old: 'This browser is too old for recording. Use a current Safari, Chrome, Edge or Firefox.',
    pairTitle: 'Pair this device', pairHelp: 'In Éter: Settings → Remote microphone → Pair for voice tracking. Type the code shown there.',
    code: 'Pairing code', devName: 'Name of this device', pair: 'Pair', badCode: 'The code has 16 characters (for example ABCD-EFGH-JKMN-PQRS).',
    sending: 'Sending…', check: 'Check number', checkHelp: 'If Éter shows exactly the same number, approve it there. If it differs, do not.',
    badReply: 'The answer did not come from Éter. Do not go on, tell the studio.', rejectedPair: 'The pairing was rejected or has expired. Ask for a new code.', pairFailed: 'Pairing failed: ',
    today: 'Today', tomorrow: 'Tomorrow', prev: 'Previous hour', next: 'Next hour', done: (a, b) => `${b} places, ${a} done`, nothing: 'There is no generated playlist to speak into yet.', noPlace: 'There is no place for speech in this hour.',
    loading: (a, b) => `downloading ${a}/${b}`, ready: 'downloaded, ready to record', offline: 'no connection', offReady: 'no connection, ready to record', partial: 'some songs are missing', intro: (t) => `intro ${t}`,
    place: 'Speech can go here', fits: (t) => `up to ${t} fits into the hour`, tight: 'the hour is already full, keep it short', over: 'there is already speech here; yours will replace it', rec: 'Record', again: 'Again', listen: 'Listen',
    kept: 'Recorded', heard: 'listened to', notHeard: 'not listened to yet', wait: 'Sent, waiting for approval', placed: 'Sent, it is in the playlist', refused: 'The studio did not accept it', lib: 'Sent, it is in the library',
    gone: 'The playlist has changed here in the meantime. You can still send the recording, the studio will decide.', nextHour: 'the first item of the next hour',
    send: (n) => n === 1 ? 'Send 1 recording' : `Send ${n} recordings`, only: 'Until you send it, it is only on this device. You can also record without a connection.', sent: 'Everything is sent.', sendFail: 'Sending failed, the recording is still here: ',
    before: 'Previous', you: 'You', after: 'Next', help1: 'You hear the end of the previous song.', help2: 'You speak.', help3: 'The button starts the next song, and it plays softer under your voice.',
    helpNote: 'The recording holds only your voice; the songs go on air from the studio. Use headphones.', start: 'Start', startNext: 'Start the next song', stop: 'Finish recording', vocal: (t) => `the singing starts in ${t}`, vocalOn: 'the singing has started',
    preview: 'Listen', stopPreview: 'Stop', drop: 'Discard', keep: 'Done', dropAsk: 'Discard this recording?', quiet: 'No speech was found in the recording. Check the microphone.', tooLong: 'The recording reached 5 minutes.', opening: 'Opening the microphone…', back: 'Back', mic: 'Microphone',
    denied: 'The browser did not allow the microphone. Allow it in the site settings, then try again.', noMic: 'No microphone was found.', noSound: 'The sound of this song is not on the device; you will not hear it while recording.', forget: 'Forget this device', forgetAsk: 'Forget this device? It has to be paired again, and unsent recordings are deleted.', level: 'Speech level', full: 'There is no room on this device for the recording.',
  };
  const HU = {
    title: 'Éter Voice track', head: 'Voice track', old: 'Ez a böngésző túl régi a felvételhez. Használj friss Safarit, Chrome-ot, Edge-et vagy Firefoxot.',
    pairTitle: 'Az eszköz párosítása', pairHelp: 'Az Éterben: Beállítások → Távoli mikrofon → Párosítás voice trackhez. Írd be az ott látható kódot.',
    code: 'Párosító kód', devName: 'Az eszköz neve', pair: 'Párosítás', badCode: 'A kód 16 karakter (például ABCD-EFGH-JKMN-PQRS).',
    sending: 'Küldés…', check: 'Ellenőrző szám', checkHelp: 'Ha az Éterben is pontosan ez látszik, ott hagyd jóvá. Ha eltér, ne engedélyezd.',
    badReply: 'A válasz nem az Étertől jött. Ne folytasd, szólj a stúdiónak.', rejectedPair: 'A párosítást elutasították vagy lejárt. Kérj új kódot.', pairFailed: 'A párosítás nem sikerült: ',
    today: 'Ma', tomorrow: 'Holnap', prev: 'Előző óra', next: 'Következő óra', done: (a, b) => `${b} helyből ${a} kész`, nothing: 'Még nincs elkészített playlist, amelybe beszélhetnél.', noPlace: 'Ebben az órában nincs hely beszédnek.',
    loading: (a, b) => `letöltés: ${a}/${b}`, ready: 'letöltve, kész a felvételre', offline: 'nincs kapcsolat', offReady: 'nincs kapcsolat, de felvehetsz', partial: 'néhány szám hangja hiányzik', intro: (t) => `intró ${t}`,
    place: 'Ide jöhet beszéd', fits: (t) => `eddig ${t} belefér az óra hosszába`, tight: 'az óra már tele van, legyen rövid', over: 'itt már van beszéd; a tiéd kerül a helyére', rec: 'Felvétel', again: 'Újra', listen: 'Meghallgatás',
    kept: 'Felvéve', heard: 'próbahallgatva', notHeard: 'még nem hallgattad vissza', wait: 'Beküldve, jóváhagyásra vár', placed: 'Beküldve, benne van a playlistben', refused: 'A stúdió nem fogadta el', lib: 'Beküldve, a hangtárban van',
    gone: 'Itt közben megváltozott a playlist. A felvételt így is beküldheted, a stúdió dönt róla.', nextHour: 'a következő óra első eleme',
    send: (n) => `${n} felvétel beküldése`, only: 'Beküldésig csak ezen az eszközön van. Kapcsolat nélkül is rögzíthetsz.', sent: 'Minden felvétel elment.', sendFail: 'A küldés nem sikerült, a felvétel megmaradt: ',
    before: 'Előző', you: 'Te', after: 'Következő', help1: 'Hallod az előző szám végét.', help2: 'Beszélsz.', help3: 'A gombbal indul a következő szám, és halkul alattad.',
    helpNote: 'A felvételen csak a hangod van; a zenék a stúdióból mennek adásba. Használj fülhallgatót.', start: 'Kezdés', startNext: 'Következő szám indítása', stop: 'Felvétel vége', vocal: (t) => `az ének ${t} múlva kezdődik`, vocalOn: 'az ének már elkezdődött',
    preview: 'Visszahallgatás', stopPreview: 'Leállítás', drop: 'Eldobás', keep: 'Kész', dropAsk: 'Eldobod ezt a felvételt?', quiet: 'A felvételen nincs beszéd. Ellenőrizd a mikrofont.', tooLong: 'A felvétel elérte az 5 percet.', opening: 'A mikrofon megnyitása…', back: 'Vissza', mic: 'Mikrofon',
    denied: 'A böngésző nem engedte a mikrofont. Engedélyezd a webhely beállításainál, és próbáld újra.', noMic: 'Nem található mikrofon.', noSound: 'Ennek a számnak a hangja nincs az eszközön; felvétel közben nem fogod hallani.', forget: 'Eszköz elfelejtése', forgetAsk: 'Elfelejtsem ezt az eszközt? Utána újra párosítani kell, és a be nem küldött felvételek törlődnek.', level: 'Beszédszint', full: 'Nincs hely ezen az eszközön a felvételnek.',
  };
  const DE = {
    title: 'Éter Voice-Track', head: 'Voice-Track', old: 'Dieser Browser ist zu alt für Aufnahmen. Verwende ein aktuelles Safari, Chrome, Edge oder Firefox.',
    pairTitle: 'Dieses Gerät koppeln', pairHelp: 'In Éter: Einstellungen → Fernmikrofon → Für Voice-Tracks koppeln. Gib den dort angezeigten Code ein.',
    code: 'Kopplungscode', devName: 'Name dieses Geräts', pair: 'Koppeln', badCode: 'Der Code hat 16 Zeichen (zum Beispiel ABCD-EFGH-JKMN-PQRS).',
    sending: 'Senden…', check: 'Prüfnummer', checkHelp: 'Wenn Éter genau dieselbe Nummer zeigt, dort bestätigen. Wenn sie abweicht, nicht.',
    badReply: 'Die Antwort kam nicht von Éter. Nicht fortfahren, dem Studio Bescheid geben.', rejectedPair: 'Die Kopplung wurde abgelehnt oder ist abgelaufen. Neuen Code anfordern.', pairFailed: 'Kopplung fehlgeschlagen: ',
    today: 'Heute', tomorrow: 'Morgen', prev: 'Vorige Stunde', next: 'Nächste Stunde', done: (a, b) => `${a} von ${b} Stellen fertig`, nothing: 'Es gibt noch keine erstellte Playlist, in die du sprechen könntest.', noPlace: 'In dieser Stunde ist keine Stelle für Sprache.',
    loading: (a, b) => `lädt ${a}/${b}`, ready: 'geladen, bereit zur Aufnahme', offline: 'keine Verbindung', offReady: 'keine Verbindung, Aufnahme möglich', partial: 'einige Titel fehlen', intro: (t) => `Intro ${t}`,
    place: 'Hier kann Sprache hin', fits: (t) => `bis zu ${t} passen noch in die Stunde`, tight: 'die Stunde ist schon voll, fasse dich kurz', over: 'hier gibt es schon Sprache; deine ersetzt sie', rec: 'Aufnehmen', again: 'Neu', listen: 'Anhören',
    kept: 'Aufgenommen', heard: 'angehört', notHeard: 'noch nicht angehört', wait: 'Gesendet, wartet auf Freigabe', placed: 'Gesendet, steht in der Playlist', refused: 'Vom Studio nicht angenommen', lib: 'Gesendet, liegt in der Bibliothek',
    gone: 'Die Playlist hat sich hier inzwischen geändert. Du kannst die Aufnahme trotzdem senden, das Studio entscheidet.', nextHour: 'das erste Element der nächsten Stunde',
    send: (n) => n === 1 ? '1 Aufnahme senden' : `${n} Aufnahmen senden`, only: 'Bis zum Senden liegt sie nur auf diesem Gerät. Du kannst auch ohne Verbindung aufnehmen.', sent: 'Alles ist gesendet.', sendFail: 'Senden fehlgeschlagen, die Aufnahme ist noch hier: ',
    before: 'Davor', you: 'Du', after: 'Danach', help1: 'Du hörst das Ende des vorigen Titels.', help2: 'Du sprichst.', help3: 'Die Taste startet den nächsten Titel, er läuft leiser unter deiner Stimme.',
    helpNote: 'Die Aufnahme enthält nur deine Stimme; die Titel kommen aus dem Studio. Verwende Kopfhörer.', start: 'Beginnen', startNext: 'Nächsten Titel starten', stop: 'Aufnahme beenden', vocal: (t) => `der Gesang beginnt in ${t}`, vocalOn: 'der Gesang hat begonnen',
    preview: 'Anhören', stopPreview: 'Stopp', drop: 'Verwerfen', keep: 'Fertig', dropAsk: 'Diese Aufnahme verwerfen?', quiet: 'In der Aufnahme ist keine Sprache. Prüfe das Mikrofon.', tooLong: 'Die Aufnahme hat 5 Minuten erreicht.', opening: 'Mikrofon wird geöffnet…', back: 'Zurück', mic: 'Mikrofon',
    denied: 'Der Browser hat das Mikrofon nicht erlaubt. Erlaube es in den Website-Einstellungen und versuche es erneut.', noMic: 'Kein Mikrofon gefunden.', noSound: 'Der Ton dieses Titels ist nicht auf dem Gerät; du hörst ihn bei der Aufnahme nicht.', forget: 'Gerät vergessen', forgetAsk: 'Dieses Gerät vergessen? Es muss dann neu gekoppelt werden, und nicht gesendete Aufnahmen werden gelöscht.', level: 'Sprachpegel', full: 'Auf diesem Gerät ist kein Platz für die Aufnahme.',
  };
  const NL = {
    title: 'Éter Voicetrack', head: 'Voicetrack', old: 'Deze browser is te oud om op te nemen. Gebruik een recente Safari, Chrome, Edge of Firefox.',
    pairTitle: 'Dit apparaat koppelen', pairHelp: 'In Éter: Instellingen → Microfoon op afstand → Koppelen voor voicetracks. Typ de code die daar staat.',
    code: 'Koppelcode', devName: 'Naam van dit apparaat', pair: 'Koppelen', badCode: 'De code heeft 16 tekens (bijvoorbeeld ABCD-EFGH-JKMN-PQRS).',
    sending: 'Verzenden…', check: 'Controlenummer', checkHelp: 'Toont Éter precies hetzelfde nummer, keur het daar dan goed. Wijkt het af, doe het dan niet.',
    badReply: 'Het antwoord kwam niet van Éter. Ga niet verder en waarschuw de studio.', rejectedPair: 'De koppeling is geweigerd of verlopen. Vraag een nieuwe code.', pairFailed: 'Koppelen mislukt: ',
    today: 'Vandaag', tomorrow: 'Morgen', prev: 'Vorig uur', next: 'Volgend uur', done: (a, b) => `${a} van ${b} plekken klaar`, nothing: 'Er is nog geen gemaakte playlist waarin je kunt spreken.', noPlace: 'In dit uur is geen plek voor spraak.',
    loading: (a, b) => `downloaden ${a}/${b}`, ready: 'gedownload, klaar om op te nemen', offline: 'geen verbinding', offReady: 'geen verbinding, opnemen kan wel', partial: 'van enkele nummers ontbreekt het geluid', intro: (t) => `intro ${t}`,
    place: 'Hier kan spraak komen', fits: (t) => `tot ${t} past nog in het uur`, tight: 'het uur is al vol, houd het kort', over: 'hier is al spraak; de jouwe komt ervoor in de plaats', rec: 'Opnemen', again: 'Opnieuw', listen: 'Beluisteren',
    kept: 'Opgenomen', heard: 'beluisterd', notHeard: 'nog niet beluisterd', wait: 'Verstuurd, wacht op goedkeuring', placed: 'Verstuurd, staat in de playlist', refused: 'De studio heeft hem niet aangenomen', lib: 'Verstuurd, staat in de bibliotheek',
    gone: 'De playlist is hier intussen veranderd. Je kunt de opname toch versturen, de studio beslist.', nextHour: 'het eerste item van het volgende uur',
    send: (n) => n === 1 ? '1 opname versturen' : `${n} opnamen versturen`, only: 'Tot je verstuurt, staat hij alleen op dit apparaat. Opnemen kan ook zonder verbinding.', sent: 'Alles is verstuurd.', sendFail: 'Versturen mislukt, de opname staat hier nog: ',
    before: 'Vorige', you: 'Jij', after: 'Volgende', help1: 'Je hoort het einde van het vorige nummer.', help2: 'Je spreekt.', help3: 'De knop start het volgende nummer, dat zachter onder je stem speelt.',
    helpNote: 'De opname bevat alleen je stem; de nummers komen uit de studio. Gebruik een koptelefoon.', start: 'Beginnen', startNext: 'Volgend nummer starten', stop: 'Opname stoppen', vocal: (t) => `de zang begint over ${t}`, vocalOn: 'de zang is begonnen',
    preview: 'Beluisteren', stopPreview: 'Stoppen', drop: 'Weggooien', keep: 'Klaar', dropAsk: 'Deze opname weggooien?', quiet: 'Er is geen spraak in de opname. Controleer de microfoon.', tooLong: 'De opname heeft 5 minuten bereikt.', opening: 'De microfoon wordt geopend…', back: 'Terug', mic: 'Microfoon',
    denied: 'De browser heeft de microfoon niet toegestaan. Sta hem toe bij de site-instellingen en probeer opnieuw.', noMic: 'Geen microfoon gevonden.', noSound: 'Het geluid van dit nummer staat niet op het apparaat; je hoort het niet tijdens het opnemen.', forget: 'Dit apparaat vergeten', forgetAsk: 'Dit apparaat vergeten? Het moet dan opnieuw worden gekoppeld, en niet-verstuurde opnamen worden verwijderd.', level: 'Spraakniveau', full: 'Er is op dit apparaat geen ruimte voor de opname.',
  };
  const FR = {
    title: 'Éter Voice track', head: 'Voice track', old: 'Ce navigateur est trop ancien pour enregistrer. Utilisez une version récente de Safari, Chrome, Edge ou Firefox.',
    pairTitle: 'Associer cet appareil', pairHelp: 'Dans Éter : Réglages → Micro à distance → Associer pour le voice tracking. Saisissez le code affiché.',
    code: 'Code d’association', devName: 'Nom de cet appareil', pair: 'Associer', badCode: 'Le code comporte 16 caractères (par exemple ABCD-EFGH-JKMN-PQRS).',
    sending: 'Envoi…', check: 'Nombre de contrôle', checkHelp: 'Si Éter affiche exactement le même nombre, approuvez-le là-bas. S’il est différent, ne le faites pas.',
    badReply: 'La réponse ne vient pas d’Éter. N’allez pas plus loin, prévenez le studio.', rejectedPair: 'L’association a été refusée ou a expiré. Demandez un nouveau code.', pairFailed: 'Échec de l’association : ',
    today: 'Aujourd’hui', tomorrow: 'Demain', prev: 'Heure précédente', next: 'Heure suivante', done: (a, b) => `${a} sur ${b} faits`, nothing: 'Il n’y a pas encore de playlist générée dans laquelle parler.', noPlace: 'Il n’y a pas de place pour la parole dans cette heure.',
    loading: (a, b) => `téléchargement ${a}/${b}`, ready: 'téléchargé, prêt à enregistrer', offline: 'pas de connexion', offReady: 'pas de connexion, prêt à enregistrer', partial: 'le son de certains titres manque', intro: (t) => `intro ${t}`,
    place: 'La parole peut aller ici', fits: (t) => `jusqu’à ${t} tiennent dans l’heure`, tight: 'l’heure est déjà pleine, soyez bref', over: 'il y a déjà de la parole ici ; la vôtre la remplacera', rec: 'Enregistrer', again: 'Refaire', listen: 'Écouter',
    kept: 'Enregistré', heard: 'réécouté', notHeard: 'pas encore réécouté', wait: 'Envoyé, en attente d’approbation', placed: 'Envoyé, il est dans la playlist', refused: 'Le studio ne l’a pas accepté', lib: 'Envoyé, il est dans la bibliothèque',
    gone: 'La playlist a changé ici entre-temps. Vous pouvez quand même envoyer l’enregistrement, le studio décidera.', nextHour: 'le premier élément de l’heure suivante',
    send: (n) => n === 1 ? 'Envoyer 1 enregistrement' : `Envoyer ${n} enregistrements`, only: 'Tant qu’il n’est pas envoyé, il est seulement sur cet appareil. Vous pouvez aussi enregistrer sans connexion.', sent: 'Tout est envoyé.', sendFail: 'L’envoi a échoué, l’enregistrement est toujours ici : ',
    before: 'Précédent', you: 'Vous', after: 'Suivant', help1: 'Vous entendez la fin du titre précédent.', help2: 'Vous parlez.', help3: 'Le bouton lance le titre suivant, qui joue plus bas sous votre voix.',
    helpNote: 'L’enregistrement ne contient que votre voix ; les titres partent du studio. Utilisez un casque.', start: 'Commencer', startNext: 'Lancer le titre suivant', stop: 'Terminer l’enregistrement', vocal: (t) => `le chant commence dans ${t}`, vocalOn: 'le chant a commencé',
    preview: 'Écouter', stopPreview: 'Arrêter', drop: 'Jeter', keep: 'Terminé', dropAsk: 'Jeter cet enregistrement ?', quiet: 'Aucune parole dans l’enregistrement. Vérifiez le micro.', tooLong: 'L’enregistrement a atteint 5 minutes.', opening: 'Ouverture du micro…', back: 'Retour', mic: 'Micro',
    denied: 'Le navigateur n’a pas autorisé le micro. Autorisez-le dans les réglages du site, puis réessayez.', noMic: 'Aucun micro trouvé.', noSound: 'Le son de ce titre n’est pas sur l’appareil ; vous ne l’entendrez pas pendant l’enregistrement.', forget: 'Oublier cet appareil', forgetAsk: 'Oublier cet appareil ? Il faudra l’associer à nouveau, et les enregistrements non envoyés seront supprimés.', level: 'Niveau de la voix', full: 'Il n’y a pas de place sur cet appareil pour l’enregistrement.',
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

  const kvKeys = () => kv('readonly', (s) => s.getAllKeys());

  // ---- State ------------------------------------------------------------------------------------------------------

  const S = { dev: null, offset: 0, sid: '', hours: [], key: 0, hour: null, online: null, takes: [], view: '', error: '', info: '', load: [0, 0], missing: 0, run: 0, sending: false, ctx: null, stream: null, micId: '', mics: [] };
  let ui = {};
  const DUCK = Math.pow(10, -9 / 20), MAX_MS = 300000;

  function page(...children) {
    app.replaceChildren(el('main', { class: 'page vt' }, el('div', { class: 'top' }, el('span', {}, el('strong', { text: 'Éter' }), ' ', el('b', { text: L.head })), el('span', { text: S.dev ? S.dev.name : '' })), children));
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
    page(el('h1', { text: L.pairTitle }), el('p', { class: 'note', text: L.pairHelp }),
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

  // ---- Connection: one signed request opens a session --------------------------------------------------------------

  async function openSession() {
    for (let i = 0; ; i++) {
      const nonce = hex(crypto.getRandomValues(new Uint8Array(16)));
      const ts = Date.now() + S.offset;
      const sig = b64u(C.sign(enc.encode(`ETR1 vt\n${S.dev.id}\n${ts}\n${nonce}`), S.dev.sk));
      try {
        const r = await post('vt/open', { dev: S.dev.id, ts, nonce, sig });
        if (!verify(r.sig, `ETR1 vtopen\n${nonce}\n${r.sid}`, unb64u(S.dev.epub))) throw Object.assign(new Error(L.badReply), { status: 1 });
        S.sid = r.sid;
        if (r.name && r.name !== S.dev.name) { S.dev.name = r.name; await kvPut('device', S.dev); }
        return;
      } catch (e) {
        if (i < 2 && e.data && e.data.error === 'clock') { S.offset = e.data.now - Date.now(); continue; }
        throw e;
      }
    }
  }

  async function call(path, opts, raw) {
    for (let i = 0; ; i++) {
      if (!S.sid) await openSession();
      const o = Object.assign({}, opts, { headers: Object.assign({ 'X-Eter-Vt': S.sid }, (opts || {}).headers) });
      try {
        if (!raw) return await api('vt/' + path, o);
        const r = await fetch('/api/vt/' + path, Object.assign({ cache: 'no-store', credentials: 'omit', redirect: 'error' }, o));
        if (!r.ok) { const d = await r.json().catch(() => null); throw Object.assign(new Error((d && d.message) || `HTTP ${r.status}`), { status: r.status, data: d }); }
        return await r.arrayBuffer();
      } catch (e) {
        if (i === 0 && e.data && e.data.error === 'session') { S.sid = ''; continue; }
        throw e;
      }
    }
  }

  // ---- The list of the hours, and one hour with its sound -----------------------------------------------------------

  const audioKey = (id, part) => `vt-audio-${id}-${part}`;
  const problem = (e) => { S.online = !!e.status; S.error = e.status ? e.message : ''; };

  async function refresh() {
    try {
      const r = await call('hours');
      S.online = true;
      S.error = '';
      S.hours = r.hours;
      await kvPut('vt-hours', S.hours);
      const m = await call('mine');
      const state = new Map(m.takes.map((t) => [t.id, t.state]));
      for (const t of S.takes)
        if (t.sent && state.has(t.id) && state.get(t.id) !== t.state) { t.state = state.get(t.id); await kvPut('vt-take-' + t.id, t); }
      await prune();
    } catch (e) {
      problem(e);
      if (!S.hours.length) S.hours = (await kvGet('vt-hours').catch(() => null)) || [];
    }
    if (!S.hours.some((h) => h.key === S.key)) {
      let last = 0;
      try { last = Number(localStorage.getItem('eter-vt-hour')) || 0; } catch (e) { /* storage is off */ }
      S.key = S.hours.some((h) => h.key === last) ? last : S.hours.length ? S.hours[Math.min(1, S.hours.length - 1)].key : 0;
    }
    await openHour(S.key);
  }

  // What belongs to hours that are over goes away: their sound, and the recordings already sent.
  async function prune() {
    const live = new Set(S.hours.map((h) => h.key)), rows = new Set();
    const keys = await kvKeys();
    for (const k of keys) {
      if (typeof k !== 'string' || !/^vt-hour-\d/.test(k)) continue;
      if (!live.has(Number(k.slice(8)))) { await kvDel(k); continue; }
      const h = await kvGet(k);
      for (const r of h.rows) rows.add(String(r.id));
    }
    for (const k of keys) if (typeof k === 'string' && k.startsWith('vt-audio-') && !rows.has(k.split('-')[2])) await kvDel(k);
    for (const t of S.takes.slice())
      if (t.sent && !live.has(t.key) && Date.now() - t.at > 86400000) { await kvDel('vt-take-' + t.id); S.takes = S.takes.filter((x) => x !== t); }
  }

  async function openHour(key) {
    const run = ++S.run;
    S.key = key;
    S.load = [0, 0];
    S.missing = 0;
    try { localStorage.setItem('eter-vt-hour', String(key)); } catch (e) { /* storage is off */ }
    S.hour = key ? (await kvGet('vt-hour-' + key).catch(() => null)) || null : null;
    if (run !== S.run) return;
    render();
    if (!key) return;
    if (S.online) {
      try {
        const h = await call('hour?key=' + key);
        await kvPut('vt-hour-' + key, h);
        if (run !== S.run) return;
        S.hour = h;
      } catch (e) { problem(e); }
    }
    if (run !== S.run || !S.hour) { render(); return; }
    // The end of the song before and the beginning of the song after every place.
    const rows = S.hour.rows, want = [];
    rows.forEach((r, i) => { if (r.gap && i) want.push([rows[i - 1].id, 'tail'], [r.id, 'head']); });
    S.load = [0, want.length];
    render();
    const have = new Set(await kvKeys());
    for (const [id, part] of want) {
      if (!have.has(audioKey(id, part))) {
        try {
          if (!S.online) throw Object.assign(new Error(L.offline), { status: 0 });
          const b = await call(`audio?entry=${id}&part=${part}`, null, true);
          if (run !== S.run) return;
          await kvPut(audioKey(id, part), b);
        } catch (e) { if (!e.status) S.online = false; S.missing++; }
        if (run !== S.run) return;
      }
      S.load[0]++;
      status();
    }
  }

  // ---- List -------------------------------------------------------------------------------------------------------

  const localDay = (d) => `${d.getFullYear()}-${String(d.getMonth() + 1).padStart(2, '0')}-${String(d.getDate()).padStart(2, '0')}`;
  function hourName(h) {
    const now = new Date(), tom = new Date(now.getFullYear(), now.getMonth(), now.getDate() + 1);
    const [y, m, d] = h.day.split('-').map(Number);
    const day = h.day === localDay(now) ? L.today : h.day === localDay(tom) ? L.tomorrow : new Date(y, m - 1, d).toLocaleDateString(document.documentElement.lang, { month: 'short', day: 'numeric', weekday: 'short' });
    return `${day} ${h.hour}`;
  }
  const takeOf = (a, b) => S.takes.find((t) => t.from === a && t.to === b);

  function status() {
    if (!ui.load) return;
    const [a, b] = S.load, busy = a < b;
    ui.load.textContent = busy ? L.loading(a, b) : S.missing ? (S.online ? L.partial : L.offline) : S.online ? L.ready : L.offReady;
    ui.load.className = !busy && !S.missing ? 'ok' : busy ? '' : 'bad';
  }

  function takeCard(t, a, b) {
    const text = !t.sent ? L.kept : [L.wait, L.placed, L.refused, L.lib][t.state] || L.wait;
    const sub = t.sent ? fmt(t.ms) : `${fmt(t.ms)}, ${t.heard ? L.heard : L.notHeard}`;
    return el('div', { class: 'gap done' + (t.sent && t.state === 2 ? ' no' : '') }, el('div', { class: 'grow' }, el('b', { text }), el('span', { class: 'note', text: sub })),
      !t.sent ? el('button', { text: L.listen, onclick: () => review(t, a, b) }) : null,
      a && b && b.gap ? el('button', { text: L.again, onclick: () => recordView(a, b) }) : null);
  }

  function render() {
    if (S.view !== 'list') return;
    ui = {};
    const at = S.hours.findIndex((h) => h.key === S.key), rows = S.hour ? S.hour.rows : [];
    if (at < 0) {
      page(S.error ? el('div', { class: 'card err', role: 'alert', text: S.error }) : null, el('p', { text: S.online === null ? '…' : S.online === false && !S.hours.length ? L.offline : L.nothing }), el('div', { class: 'grow' }), foot());
      return;
    }
    const places = rows.filter((r, i) => i && r.gap), ready = places.filter((r) => takeOf(rows[rows.indexOf(r) - 1].id, r.id)).length;
    ui.load = el('span', { role: 'status' });
    const list = [];
    rows.forEach((r, i) => {
      const a = rows[i - 1];
      if (i) {
        const t = takeOf(a.id, r.id);
        if (t) list.push(takeCard(t, a, r));
        else if (r.gap) {
          const left = S.hour.left;
          const sub = r.note || (r.over ? L.over : left === undefined ? '' : left > 5000 ? L.fits(fmt(left)) : L.tight);
          list.push(el('div', { class: 'gap' }, el('div', { class: 'grow' }, el('b', { text: L.place }), el('span', { class: 'note', text: sub })), el('button', { class: 'go', text: L.rec, 'aria-label': `${L.rec}: ${a.title} → ${r.title}`, onclick: () => recordView(a, r) })));
        }
      }
      const sub = [r.artist, r.intro > 0 ? L.intro(fmt(r.intro)) : '', r.nextHour ? L.nextHour : ''].filter(Boolean).join(' · ');
      list.push(el('div', { class: 'item' + (r.music ? '' : ' minor') }, el('span', { class: 'at', text: r.at }), el('div', {}, el('b', { text: r.title }), sub ? el('span', { class: 'note', text: sub }) : null)));
    });
    // Recordings whose place has disappeared from the playlist.
    const lost = S.takes.filter((t) => t.key === S.key && !t.sent && !rows.some((r, i) => i && rows[i - 1].id === t.from && r.id === t.to));
    const go = (d) => openHour(S.hours[at + d].key);
    page(el('div', { class: 'hour' }, el('button', { text: '‹', 'aria-label': L.prev, disabled: at <= 0, onclick: () => go(-1) }), el('h1', { text: hourName(S.hours[at]) }), el('button', { text: '›', 'aria-label': L.next, disabled: at >= S.hours.length - 1, onclick: () => go(1) })),
      el('div', { class: 'row' }, el('span', { class: 'note', text: places.length ? L.done(ready, places.length) : rows.length ? L.noPlace : '' }), ui.load),
      S.error ? el('div', { class: 'card err', role: 'alert', text: S.error }) : null, el('div', { class: 'list' }, list),
      lost.length ? el('div', { class: 'card' }, el('p', { text: L.gone }), lost.map((t) => el('div', {}, el('b', { text: `${t.fromTitle} → ${t.toTitle}` }), takeCard(t, null, null)))) : null,
      el('div', { class: 'grow' }), foot());
    status();
  }

  function foot() {
    const n = S.takes.filter((t) => !t.sent).length;
    const out = el('div', { class: 'foot' });
    if (n) {
      ui.send = el('button', { class: 'primary', text: S.sending ? L.sending : L.send(n), disabled: S.sending, onclick: sendAll });
      out.append(ui.send);
      if (!S.info) out.append(el('p', { class: 'note', text: L.only }));
    }
    if (S.info) out.append(el('p', { class: 'note', role: 'status', text: S.info }));
    out.append(el('button', { class: 'toggle', text: L.forget, onclick: async () => {
      if (!confirm(L.forgetAsk)) return;
      for (const k of await kvKeys()) if (typeof k === 'string' && k.startsWith('vt-')) await kvDel(k);
      await kvDel('device');
      location.reload();
    } }));
    return out;
  }

  // ---- Sending: in parts, so that a broken connection goes on from where it stopped ----------------------------------

  async function sendAll() {
    if (S.sending) return;
    S.sending = true;
    S.info = '';
    render();
    try {
      for (const t of S.takes.filter((x) => !x.sent)) {
        const pcm = new Uint8Array(t.pcm), part = 192 * 1024;
        for (let round = 0; ; round++) {
          for (let at = 0; at < pcm.length;) {
            const r = await call(`up?id=${t.id}&at=${at}`, { method: 'POST', headers: { 'Content-Type': 'application/octet-stream' }, body: pcm.slice(at, at + part) });
            if (r.have < 0) break;
            at = r.have;
            if (ui.send) ui.send.textContent = `${L.sending} ${Math.round(at * 100 / pcm.length)}%`;
          }
          try {
            const r = await call('finish', { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ id: t.id, from: t.from, to: t.to, fromTitle: t.fromTitle, toTitle: t.toTitle, when: t.when, start: t.start, next: t.next, rate: 48000, sha: hex(sha256(pcm)) }) });
            t.state = r.state;
            break;
          } catch (e) { if (round || !e.data || (e.data.error !== 'broken' && e.data.error !== 'missing')) throw e; }
        }
        t.sent = true;
        t.pcm = null;
        await kvPut('vt-take-' + t.id, t);
      }
      S.online = true;
      S.info = L.sent;
    } catch (e) {
      if (!e.status) S.online = false;
      S.info = L.sendFail + (e.status ? e.message : L.offline);
    }
    S.sending = false;
    render();
  }

  // ---- Sound ------------------------------------------------------------------------------------------------------

  async function context() {
    const AC = window.AudioContext || window.webkitAudioContext;
    if (!S.ctx) {
      S.ctx = new AC({ latencyHint: 'interactive' });
      await S.ctx.audioWorklet.addModule('/mic-worklet.js');
    }
    await S.ctx.resume();
    return S.ctx;
  }

  async function clip(id, part) {
    const b = await kvGet(audioKey(id, part)).catch(() => null);
    if (!b) return null;
    try { return await S.ctx.decodeAudioData(b.slice(0)); } catch (e) { return null; }
  }

  async function openMic() {
    const audio = { channelCount: 1, echoCancellation: false, noiseSuppression: false, autoGainControl: false };
    if (S.micId) audio.deviceId = { exact: S.micId };
    S.stream = await navigator.mediaDevices.getUserMedia({ audio, video: false });
    S.micId = S.stream.getAudioTracks()[0].getSettings().deviceId || S.micId;
    S.mics = (await navigator.mediaDevices.enumerateDevices()).filter((d) => d.kind === 'audioinput');
  }
  function closeMic() { if (S.stream) S.stream.getTracks().forEach((t) => t.stop()); S.stream = null; }

  function play(buf, when, offset, gain) {
    const s = S.ctx.createBufferSource(), g = S.ctx.createGain();
    s.buffer = buf;
    g.gain.value = gain;
    s.connect(g).connect(S.ctx.destination);
    s.start(when, offset);
    return { s, g, stop: () => { try { s.stop(); } catch (e) { /* already over */ } g.disconnect(); } };
  }

  // Where the speech is: from the first to the last block that rises out of the silence, with a little room around it.
  function trim(pcm) {
    const n = Math.floor(pcm.length / 960), lv = new Float32Array(n);
    let top = 0;
    for (let i = 0; i < n; i++) {
      let e = 0;
      for (let k = i * 960; k < (i + 1) * 960; k++) e += pcm[k] * pcm[k];
      lv[i] = Math.sqrt(e / 960) / 32768;
      top = Math.max(top, lv[i]);
    }
    const thr = Math.max(0.004, top * 0.06);
    const on = (i) => lv[i] > thr && ((i + 1 < n && lv[i + 1] > thr) || (i > 0 && lv[i - 1] > thr));      // a single click is not speech
    let a = 0, b = n - 1;
    while (a < n && !on(a)) a++;
    while (b > a && !on(b)) b--;
    if (top < 0.006 || b - a < 12) return null;
    return [Math.max(0, a - 4) * 960, Math.min(n, b + 11) * 960];
  }

  // ---- Recording --------------------------------------------------------------------------------------------------

  const track = (name, cls) => { const c = el('canvas', { class: 'wave ' + cls, width: '600', height: '64' }); return [c, el('div', { class: 'track' }, el('span', { class: 'note', text: name }), c)]; };

  function draw(c, peaks, from, len, cls, span, now) {
    const g = c.getContext('2d'), w = c.width, h = c.height;
    g.clearRect(0, 0, w, h);
    g.fillStyle = cls;
    const x0 = from / span * w, dx = len / span * w / Math.max(1, peaks.length);
    peaks.forEach((p, i) => { const y = Math.max(2, p * h); g.fillRect(x0 + i * dx, (h - y) / 2, Math.max(1, dx * 0.7), y); });
    if (now !== undefined) { g.fillStyle = '#fff'; g.fillRect(now / span * w, 0, 2, h); }
  }
  function peaksOf(data, n) {
    const out = [], step = Math.max(1, Math.floor(data.length / n)), scale = data instanceof Int16Array ? 32768 : 1;
    for (let i = 0; i + step <= data.length; i += step) { let m = 0; for (let k = i; k < i + step; k += 7) m = Math.max(m, Math.abs(data[k])); out.push(m / scale); }
    return out;
  }

  function recordView(a, b, message) {
    S.view = 'rec';
    ui = {};
    const btn = el('button', { class: 'primary', text: L.start, onclick: () => { btn.disabled = true; btn.textContent = L.opening; record(a, b); } });
    const pick = S.mics.length > 1 ? el('select', { id: 'mic', onchange: (e) => { S.micId = e.target.value; } }, S.mics.map((m) => el('option', { value: m.deviceId, selected: m.deviceId === S.micId, text: m.label || L.mic }))) : null;
    const soundless = el('p', { class: 'note', hidden: true, text: L.noSound });
    Promise.all([kvGet(audioKey(a.id, 'tail')), kvGet(audioKey(b.id, 'head'))]).then((x) => { soundless.hidden = !!(x[0] && x[1]); }).catch(() => {});
    page(el('h1', { text: `${a.title} → ${b.title}` }), message ? el('div', { class: 'card err', role: 'alert', text: message }) : null,
      el('ol', { class: 'help' }, el('li', { text: L.help1 }), el('li', { text: L.help2 }), el('li', { text: L.help3 })), el('p', { class: 'note', text: L.helpNote }), soundless,
      pick ? [el('label', { for: 'mic', text: L.mic }), pick] : null, el('div', { class: 'grow' }), btn, el('button', { text: L.back, onclick: list }));
  }

  async function record(a, b) {
    let node, src, mute, tail, head, wake;
    try {
      await context();
      [tail, head] = [await clip(a.id, 'tail'), await clip(b.id, 'head')];
      await openMic();
    } catch (e) {
      closeMic();
      return recordView(a, b, e && (e.name === 'NotFoundError' || e.name === 'OverconstrainedError') ? L.noMic : e && e.name === 'NotAllowedError' ? L.denied : `${L.denied} (${e && e.message})`);
    }
    try { wake = navigator.wakeLock && await navigator.wakeLock.request('screen'); } catch (e) { /* not allowed now */ }
    const ctx = S.ctx, blocks = [], levels = [];
    let t0 = ctx.currentTime + 0.25, recT = 0, prev = null, nextS = null, nextT = 0, speech = 0, over = false, peak = 0, timer = 0;
    if (tail) prev = play(tail, t0, 0, 1);
    const tailLen = tail ? tail.duration : 0;

    const [ca, ta] = track(L.before, 'a'), [cv, tv] = track(L.you, 'v'), [cb, tb] = track(L.after, 'b');
    const clock = el('div', { class: 'clock', role: 'timer', text: '0:00' }), vocal = el('p', { class: 'vocal', role: 'status' }), bar = el('div');
    const nextBtn = el('button', { class: 'go big2', text: L.startNext, onclick: () => {
      if (nextS || over) return;
      nextT = ctx.currentTime + 0.02;
      nextS = head ? play(head, nextT, 0, speech ? DUCK : 1) : { stop() {}, g: null };
      nextBtn.disabled = true;
    } });
    const stopBtn = el('button', { class: 'primary rec', text: L.stop, onclick: () => finish() });
    ui = {};
    page(el('h1', { text: `${a.title} → ${b.title}` }), el('div', { class: 'card' }, ta, tv, tb), clock, el('div', { class: 'meter', 'aria-label': L.level }, bar), vocal, el('div', { class: 'grow' }), nextBtn, stopBtn);
    const pa = tail ? peaksOf(tail.getChannelData(0), 60) : [], pb = head ? peaksOf(head.getChannelData(0), 100) : [];

    node = new AudioWorkletNode(ctx, 'eter-mic', { numberOfInputs: 1, numberOfOutputs: 1, outputChannelCount: [2] });
    mute = ctx.createGain();
    mute.gain.value = 0;
    node.connect(mute).connect(ctx.destination);
    node.port.onmessage = (e) => {
      if (over) return;
      if (!blocks.length) recT = e.data.t - 0.02;
      blocks.push(new Int16Array(e.data.pcm));
      levels.push(e.data.peak);
      peak = Math.max(e.data.peak, peak * 0.8);
      // Once you speak, the music goes down, as it will on air.
      if (!speech && e.data.peak > 0.05 && levels.length > 2 && levels[levels.length - 2] > 0.05) {
        speech = ctx.currentTime;
        for (const p of [prev, nextS]) if (p && p.g) p.g.gain.setTargetAtTime(DUCK, ctx.currentTime, 0.08);
      }
    };
    src = ctx.createMediaStreamSource(S.stream);
    src.connect(node);
    S.stream.getAudioTracks()[0].onended = () => finish();

    const tick = () => {
      const now = ctx.currentTime - t0, span = Math.max(30, now + 5);
      clock.textContent = fmt(Math.max(0, now) * 1000);
      bar.style.width = `${Math.max(0, Math.min(100, (20 * Math.log10(Math.max(1e-5, peak)) + 50) * 2))}%`;
      draw(ca, pa, 0, tailLen, '#7f8a99', span, now);
      const step = Math.max(1, Math.ceil(levels.length / 200)), lv = [];
      for (let i = 0; i < levels.length; i += step) lv.push(Math.max(...levels.slice(i, i + step)));
      draw(cv, lv, recT - t0, levels.length * 0.02, '#f5a524', span, now);
      if (nextS) draw(cb, pb, nextT - t0, head ? head.duration : 0, '#5cb0ff', span, now);
      if (nextS && b.intro > 0) { const left = b.intro - (ctx.currentTime - nextT) * 1000; vocal.textContent = left > 0 ? L.vocal(fmt(left)) : L.vocalOn; vocal.classList.toggle('bad', left <= 0); }
      if (now * 1000 > MAX_MS - 1000) finish(L.tooLong);
    };
    timer = setInterval(tick, 100);

    function finish(note) {
      if (over) return;
      over = true;
      clearInterval(timer);
      for (const p of [prev, nextS]) if (p) p.stop();
      node.disconnect(); src.disconnect(); mute.disconnect();
      closeMic();
      if (wake) wake.release().catch(() => {});
      const pcm = new Int16Array(blocks.length * 960);
      blocks.forEach((x, i) => pcm.set(x, i * 960));
      const cut = trim(pcm);
      if (!cut) return recordView(a, b, L.quiet);
      // What was heard left the loudspeaker later than it was started: the speech is moved back by that much.
      const late = Math.min(0.5, (ctx.outputLatency || 0) + (ctx.baseLatency || 0));
      const at = recT + cut[0] / 48000 - late;                                       // the start of the speech on the clock of the music
      const voice = pcm.slice(cut[0], cut[1]), ms = Math.round(voice.length / 48);
      let start = Math.round((at - t0) * 1000), next = nextS ? Math.round((nextT - at) * 1000) : null;
      if (next !== null && next >= ms) next = null;                                   // started after the speech: it simply follows
      if (next !== null && next < 0) { start += next; next = 0; }                      // started before the speech: they start together
      start = Math.max(0, start);
      const t = { id: hex(crypto.getRandomValues(new Uint8Array(12))), at: Date.now(), key: S.key, from: a.id, to: b.id, fromTitle: a.title, toTitle: b.title, when: `${S.hour.day.slice(5).replace('-', '. ')}. ${b.at || S.hour.hour}`,
        start: a.tail + (tail ? Math.min(start, Math.max(0, a.end - a.tail - 100)) : Math.max(0, a.end - a.tail - 1500)), tail: a.tail, end: a.end, next, ms, pcm: voice.buffer, heard: false, sent: false, state: 0 };
      review(t, a, b, true, note);
    }
  }

  // ---- Listening back: the way it will sound on air -----------------------------------------------------------------

  async function review(t, a, b, fresh, note) {
    S.view = 'review';
    ui = {};
    let playing = [], timer = 0, now;
    const stop = () => { playing.forEach((p) => p.stop()); playing = []; clearInterval(timer); now = undefined; if (btn) btn.textContent = L.preview; paint(); };
    const btn = el('button', { class: 'go big2', text: L.preview, onclick: () => (playing.length ? stop() : start()) });
    const [ca, ta] = track(L.before, 'a'), [cv, tv] = track(L.you, 'v'), [cb, tb] = track(L.after, 'b');
    let tail = null, head = null;
    const pcm = new Int16Array(t.pcm), lead = Math.min(6, (t.start - t.tail) / 1000), voiceMs = t.ms / 1000, nextAt = lead + (t.next === null ? voiceMs : t.next / 1000);
    const span = Math.max(nextAt + 8, lead + voiceMs + 2);
    let pa = [], pb = [];
    const pv = peaksOf(pcm, 150);
    function paint() {
      draw(ca, pa, lead - (t.start - t.tail) / 1000, tail ? tail.duration : 0, '#7f8a99', span, now);
      draw(cv, pv, lead, voiceMs, '#f5a524', span, now);
      draw(cb, pb, nextAt, head ? head.duration : 0, '#5cb0ff', span, now);
    }
    async function sounds() {
      await context();
      tail = tail || await clip(t.from, 'tail');
      head = head || await clip(t.to, 'head');
      if (tail) pa = peaksOf(tail.getChannelData(0), 60);
      if (head) pb = peaksOf(head.getChannelData(0), 100);
    }
    async function start() {
      await sounds();
      if (S.view !== 'review') return;
      const ctx = S.ctx, t0 = ctx.currentTime + 0.1, vb = ctx.createBuffer(1, pcm.length, 48000), f = vb.getChannelData(0);
      for (let i = 0; i < pcm.length; i++) f[i] = pcm[i] / 32768;
      const down = (g) => { g.gain.setTargetAtTime(DUCK, t0 + lead, 0.08); g.gain.setTargetAtTime(1, t0 + lead + voiceMs, 0.15); };
      if (tail) { const p = play(tail, t0, Math.max(0, (t.start - t.tail) / 1000 - lead), 1); down(p.g); playing.push(p); }
      playing.push(play(vb, t0 + lead, 0, 1));
      if (head) { const p = play(head, t0 + nextAt, 0, nextAt < lead + voiceMs ? DUCK : 1); p.g.gain.setTargetAtTime(1, t0 + lead + voiceMs, 0.15); playing.push(p); }
      btn.textContent = L.stopPreview;
      timer = setInterval(() => {
        now = ctx.currentTime - t0;
        if (now > lead + voiceMs && !t.heard) { t.heard = true; if (!fresh) kvPut('vt-take-' + t.id, t).catch(() => {}); }
        if (now > span) stop(); else paint();
      }, 60);
    }
    page(el('h1', { text: `${t.fromTitle} → ${t.toTitle}` }), note ? el('div', { class: 'card err', text: note }) : null, el('div', { class: 'card' }, ta, tv, tb),
      el('div', { class: 'clock', text: fmt(t.ms) }), btn, el('div', { class: 'grow' }),
      el('div', { class: 'two' }, el('button', { text: L.drop, onclick: async () => {
        if (!confirm(L.dropAsk)) return;
        stop();
        if (!fresh) { await kvDel('vt-take-' + t.id); S.takes = S.takes.filter((x) => x !== t); list(); }
        else if (a && b) recordView(a, b); else list();
      } }), el('button', { class: 'primary', text: L.keep, onclick: async () => {
        stop();
        if (fresh) {
          try { await kvPut('vt-take-' + t.id, t); } catch (e) { alert(L.full); return; }
          // One recording for one place: the earlier one goes, unless the studio already has it in the playlist.
          for (const x of S.takes.filter((y) => y.from === t.from && y.to === t.to)) await kvDel('vt-take-' + x.id);
          S.takes = S.takes.filter((y) => y.from !== t.from || y.to !== t.to);
          S.takes.push(t);
        }
        S.info = '';
        list();
      } })));
    paint();
    if (S.ctx) sounds().then(paint).catch(() => {});
  }

  function list() { S.view = 'list'; render(); }

  async function boot() {
    if (!window.isSecureContext || !navigator.mediaDevices || !window.AudioWorkletNode || !window.indexedDB || !C) { page(el('div', { class: 'card err', text: L.old })); return; }
    // Keeps the page itself on the device, so that it opens without a connection too (needs a trusted certificate).
    if (navigator.serviceWorker) navigator.serviceWorker.register('/vt-sw.js', { scope: '/vt' }).catch(() => {});
    const dev = await kvGet('device').catch(() => null);
    if (!dev || !(dev.sk instanceof Uint8Array)) return showPairing();
    S.dev = dev;
    if (navigator.storage && navigator.storage.persist) navigator.storage.persist().catch(() => {});
    for (const k of await kvKeys()) if (typeof k === 'string' && k.startsWith('vt-take-')) S.takes.push(await kvGet(k));
    list();
    await refresh();
  }
  window.addEventListener('online', () => { if (S.dev) refresh(); });
  document.addEventListener('visibilitychange', () => { if (!document.hidden && S.dev && S.view === 'list' && !S.sending) refresh(); });
  boot();
})();
