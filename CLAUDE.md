# Éter – munkaleírás a Claude számára

Ezt a fájlt minden új munkamenet elején el kell olvasni. Rövid, hogy ne vesszen el: a részletek a `CHANGELOG.md`-ben,
a `README.md`-ben és a `docs/ROADMAP.md`-ben vannak. **Ide nem kerülhet e-mail-cím, jelszó vagy GitHub-token** (a repó nyilvános).

## A projekt
Éter: rádiós lejátszó/automatizáló (C++20, Qt6, FFmpeg, SQLite). Három lejátszó (A/B/C), ütemező, hangtár, mix-szerkesztő,
távoli szerkesztés, webes kérések, stream. A kezelőfelület szövege **magyar a forrásban**, `TR("...")`-vel; en/de/nl fordítás van.

## Munkamód (a felhasználóval)
- **Mindig magyarul válaszolunk.** A kódkommentek is magyarok.
- „csak kérdés”, „még ne állj neki”, „csak vizsgáld meg”, „ne módosíts semmit” → csak válaszolni, kódot nem módosítani.
- Nagyobb új funkció előtt **GUI-terv** (Design artifact), ha a felhasználó kéri; a tervet a felhasználó jóváhagyja, utána jön a kód.
- Hibajelzésnél (GitHub-beküldő) először az okot kell megérteni és tesztelni, utána javítani. Ne találgassunk.
- Biztonság: a felhasználó e-mail-címe csak azonosításra való, külső szolgáltatásnak sosem küldjük (a User-Agent a GitHub projekt URL-je).
  Tokent, jelszót nem írunk se a chatbe, se a repóba.
- Minden szállításkor: **kiadási jegyzet + forráscsomag + git-parancsok + kész angol válasz a beküldőnek** (lásd lent).

## Build
```
cd build/release && cmake --build . -j6        # új forrásfájl vagy verzióváltás után előbb: cmake .
```
A verzió a `CMakeLists.txt` `project(eter VERSION x.y.z …)` sorában van.

## Verziózás (a felhasználó szabálya)
A GitHubon az előző kiadás már fent van, ezért **minden javításnál vagy új funkciónál változik a verziószám**:
- hibajavítás, finomítás → harmadik szám (0.52.0 → 0.52.1)
- új funkció → középső szám (0.52.1 → 0.53.0)
Kiadásonként: `CMakeLists.txt` verzió, `CHANGELOG.md` új szakasz (angolul, legfelül), README, ha a funkció új.

## Fordítás
1. Az új szöveg magyarul kerül a forrásba: `TR("...")`. Paraméter: `TR("%1 elem").arg(n)`.
2. Fordítás hozzáadása a `i18n/en.json`, `de.json`, `nl.json`, `pt.json`, `fr.json` fájlokba (a kulcs a magyar szöveg *a forrás szerinti, escape-elt alakban*,
   például a `\` kétszeres; indent=1, `ensure_ascii=False`, záró újsor).
3. `python3 scripts/gen_i18n.py` → `src/i18n_*.cpp` (ezeket nem kézzel szerkesztjük).
A német, holland, portugál és francia fordítás gépi; anyanyelvi átnézés várat magára. A franciában a „: ; ? ! » %” előtt nem törhető szóköz áll. A böngészős oldalak (`resources/remote/*.js`) szótára külön van.

## Teszt: fejlesztői kapcsolók
Nincs egység-teszt keretrendszer; a `src/main.cpp`-ben `ETER_…_TEST` környezeti változók futtatnak célzott ellenőrzést felület nélkül:
```
QT_QPA_PLATFORM=offscreen ETER_LISTIMP_TEST=<mappa> ./eter
```
Példák: `ETER_TRANS_TEST` (átmenetek), `ETER_VIEW_SHOT` (playlist-nézetek képernyőképe, `ETER_TRANS_TEST` mellett), `ETER_TRIM_TEST`,
`ETER_FIXCUT_TEST`, `ETER_GAP2_TEST` (kitöltés fix elemek közt), `ETER_REQFIT_TEST` (webes kérés beszúrása), `ETER_LISTIMP_TEST`,
`ETER_QUICKVT_TEST`, `ETER_ADJUST_TEST`; `./eter --flowtest` (ütemező-folyam szabályok). A teljes lista: `grep ETER_ src/main.cpp`.
Új hibajavításnál célszerű ilyen kapcsolót írni (hang nélkül is: hangfájlokat `wave` modullal lehet generálni). Futtatáskor `HOME`
egy ideiglenes mappa legyen, hogy a felhasználó adatai ne keveredjenek.

## Szerkezet (melyik fájl mit csinál)
- `src/audio/` – motor (Engine, Decoder, SmartMix automix, Mixdown, stream-forrás), elemzés (Analysis), program-napló.
- `src/core/` – hangtár-háttérelemzés (LibraryAnalyzer), hangnem/ének, lista-import (ListImport), hibanapló, NowPlaying.
- `src/db/Database.*` – SQLite, séma-migrációk (`kSchemaVersion`, `schema.sql`); `ServerSync` – MySQL-szinkron.
- `src/sched/Scheduler.*` – ütemező: elemválasztás szabályokkal (folyam, ének, műfaj); `ExternalPlaylist` – külső lista.
- `src/ui/MainWindow*.cpp` – főablak, részekre bontva: `Timing` (fix pontok, igazítás, kitöltés), `Requests` (webes kérések),
  `Docks`, `Remote`, `Backup`, `Mic`, `Upload`… A playlist rajzolása: `MainWindow::paintPlaylistRow`.
- `src/ui/Library.cpp` (hangtár), `ItemEditor`, `MixEditorPage`, `MixdownPage`, `SchedulerPage`, `RemoteEditor`, `ListImportDialog`, `QuickVtDialog`.
- `src/net/` – távvezérlés, webes szinkron, Icecast/stream-lekérés, előadói adatok (MusicBrainz), frissítés-ellenőrzés.
- `src/stream/` – stream-enkóderek és hangfeldolgozó (AGC, limiter, hangosság).
- `docs/` – felhasználói leírások; `site/`, `web/`, `wordpress/` – weboldal és webes távvezérlő; `packaging/`, `scripts/` – csomagolás, macOS/Windows build.

## Szállítás (minden kiadáskor)
1. Verzió + `CHANGELOG.md` + fordítások, build, a vonatkozó teszt lefuttatása.
2. Forráscsomag: a repó forrásfájljai `eter-X.Y.Z-forras.tar.gz`-ben (build/, .git nélkül). Ellenőrzés: a `CMakeLists.txt`-ben
   szereplő minden `src/...` fájl benne van-e (új fájl ne maradjon ki!).
2b. `python3 scripts/update_site_release.py` (a `site/latest.json` frissítése: ezt kérdezi le a program az eter.co.hu-ról; előzetes kiadásnál `--prerelease`).
2c. A GitHub kiadás-leírását a `build.yml` `release-notes` munkája állítja össze a `CHANGELOG.md`-ből (`scripts/release_notes.py`): az előző kiadás óta készült összes szakasz pontjai. Ezért a CHANGELOG-szakasz pontjai legyenek önállóan érthetők, és minden verzióhoz legyen szakasz.
3. Git-parancsok a felhasználónak: `git add -A`, `git commit -m "X.Y.Z: …"`, `git tag vX.Y.Z`, `git push origin main`, `git push origin vX.Y.Z`.
4. Kész, beilleszthető **angol válasz** a GitHub-beküldőnek.

## Ismert tanulságok
- A nem-NULL oszlopoknál az üres szöveg `QStringLiteral("")`, nem null `QString` (különben „NOT NULL” hiba; lásd `setSetting`).
- Háttérszálból a főszálra `QMetaObject::invokeMethod(qApp, …, Qt::QueuedConnection)` és `QPointer` védelem.
- A playlist-sorok időbecslése `plannedStart_`; a fix elemekhez igazítás (`autoAdjustFixes`) csak az *ütemező által* betett számokat veszi ki,
  kézzel betett elemet (kérés, voice track) soha.
- Hosszú munkamenet után az összefoglalás részleteket veszíthet: a döntések és a funkciólista a repóban legyenek (`docs/ROADMAP.md`, `CHANGELOG.md`).
- **Funkciófejlesztésnél a `docs/ROADMAP.md` mellett a `docs/Eter-NexGen-osszevetes.xlsx` táblázatot is figyelembe kell venni**
  (a felhasználó kérése, 2026-12-21): egy NexGen-stílusú kívánságlista 247 követelménye, állapottal (Megvan / Részben / Nincs),
  a mostani megoldással és becsült munkával. A táblázat tételei *nem* kerülnek a roadmapbe, amíg a felhasználó nem kéri.
  Ha egy fejlesztés a táblázat egy sorát érinti, a sor állapotát és megjegyzését frissíteni kell (a „Részletes” lapon; az
  „Összesítő” képletekkel számol), és a kiadási üzenetben jelezni, mely sorok változtak. A táblázat forrása
  `scripts/nexgen/rows.py` (soronként: rész, fejezet, követelmény, állapot, megjegyzés, becsült munka); módosítás után
  `python3 scripts/nexgen/build.py`, majd a képletek újraszámolása (LibreOffice) – a kiadott xlsx ebből készül.

## Rögzített viselkedés: kitöltés a fix pontok előtt (a felhasználó kérése, 2026-12-25)
**Új funkció ezt nem változtathatja meg; csak kifejezett kérésre módosítható.** A 0.137.1 szabálya (`planAdjust`, `gapFillOne`, `replacePoorFiller`, `pickHardFiller`,
`Scheduler` `fillUntil`):
- „Automatikus kitöltés, rövidítés és csere”: hiánynál és túllógásnál is cserélhet egy-két ütemezett dalt, hogy a fix pont előtti dal végigszóljon.
- Dal csak pontos csere miatt marad ki, töltelék miatt nem. Olyan dal, amelynek a 70 %-ánál kevesebb szólna el, csak végszükségben kerül be (különben csend lenne).
- Annyi hiányért, amennyivel a hard pont korábban indulhat (`hard_early_s`, 20 mp), nem kerül be semmi.
- A sima „automatikus kitöltés” nem vesz ki dalt a listából.
Minden kiadás előtt: `sh scripts/check_fix_fill.sh` (kilépési kód 0). Zárolásnál, importnál és minden új funkciónál is hibátlannak kell maradnia.

## Az automatikus csere korlátja és visszavétele (0.166.1, bejelentett hiba)
**Rögzített viselkedés (a felhasználó kérése, 2027-01-01: ez ne fordulhasson elő még egyszer). Új funkció nem változtathatja meg.**
Őre: `ETER_AUTOSWAP_TEST` (`src/main.cpp`), a `sh scripts/check_fix_fill.sh` a kitöltési teszttel együtt futtatja; kiadás előtt mindkét sornak
`hibás: 0`-t kell mutatnia. A tesztet vagy a korlátot lazítani csak a felhasználó kifejezett kérésére szabad.
Általános szabály minden, magától ismétlődően módosító automatikára (igazítás, kitöltés, generálás, csere):
1. A korlát az összes körre együtt szól, nem egy-egy újraszámolásra: a már megtett változtatásokat is számolni kell.
2. Ha a körülmény visszaáll, előbb a saját korábbi változtatását vonja vissza, és csak utána tegyen be újat.
3. A tesztje ne egyszer futtassa: többször egymás után, közben a listát megváltoztatva (törlés, rövidülés, hosszabbodás).

A fenti szabály „egy-két dalt” fix pontonként ÖSSZESEN jelent, nem körönként: az `autoAdjustFixes` a `planAdjust`-nak a maradék keretet adja
(`swapBudget` = 2 − `autoRemovedSongs`), és hiánynál csak olyan kivételt enged, amellyel az idő rendbe jön. Hiánynál a kitöltés előtt a
`restoreAdjusted` veszi vissza a korábban kivett számokat. A kézi igazító ablakra (`swapBudget` < 0) a korlát nem vonatkozik; a tiszta
(beszúrás nélküli) rövidítés túllógásnál korlátlan.

## Zárolás, változatok, logimport (0.138.0)
- Kézi playlist-módosítás csak `LockGate`-en át (`MainWindowLocks.cpp`); a program saját művelete `++lockPass_ … --lockPass_` közé kerül, hogy ne nyisson ablakot adás közben.
- Távoli művelet előtt `lockProblem()`; a zárolt rész csak a stúdióban oldható fel. Automatika: `rowLock(row)` ≠ 0 → nem marad ki, nem cserélődik.
- Órák tartalmát cserélő új funkció: `saveDayVersion()` előtte, `applyDayPlan()` a cseréhez.

## Vészhelyzeti műsor (0.140.0)
`EmergencyPlayout` saját csatornákon (Emg1, Emg2) szól, a `rows_`-t és az adatbázist nem érinti; a döntés a `MainWindowEmergency.cpp`-ben van. Ami a normál
műsort magától indítja, annak nézni kell az `emergencyPlaying()`-et. Betöltés előtt a `holdForOutage()` dönt: kiesett meghajtónál a sorok várakoznak.

## Belépés és jogok (0.141.0)
Az `Access` eseményszűrője csak a kezelőfelületet szűri, a `tag`-elt területek szerint (`MainWindow::setupAccess`). Új panelnél, lapnál, menüpontnál meg kell adni a
jogát; a csak nézetet váltó vezérlő `Access::free`. Ami billentyűről vagy ablak nélkül indul, ott `Access::allow` kell. Adatmappa mindig `station::dataDir()`.

## Hangbuszok (0.142.0)
A buszokat a PGM eszközének hangszála keveri (`Engine.cpp` dataCallback, `busMaster`); kikapcsolva a jel útja a régi. Ami a lejátszókat az adás szempontjából nézi,
annak az `onProgramBus()`-t is nézni kell. Automata módban A, B, C mindig PGM (`ensureProgramBus`). Teszt több hangkártyával: PulseAudio null-sinkek.

## Böngészős voice track (0.143.0)
`net/RemoteVt` (kérések, beérkezett lista: `voicetracks/inbox.json`), `MainWindowVt.cpp` (óra a telefonnak, elhelyezés), `resources/remote/vt.*`.
A jóváhagyás az alapértelmezés; a `VtDirect` jog sem tesz be semmit megváltozott, készenlétben álló vagy zárolt helyre. A böngészőből jött felvétel
átmenetét az automatikus mix nem számolja újra (`vtAsRecorded`). A `/vt` oldal CSP-je tiltja az evalt; a teszt: `/tmp/h/vtrun.sh` mintájára Chrome-mal.

## Cart-számok (0.144.0)
`core/CartNumbers` (alak, tartományok, `settings.numbering`), `cart_numbers` (a kulcs őrzi az egyediséget; törölt elemé és foglalásé is), `cart_history`.
Számot csak a `Database::setItemNumber` (vagy a `setItemSpot`) írhat; nyers SQL írás után `cartno::reconcile`. A szám megjelenítése mindig
`Item::number()` / `cartno::format`, a keresés `cartno::matches`. Tartomány nélkül minden úgy megy, mint a 0.143.0-ban: magától semmi nem kap számot.
A felhasználó döntése (2026-12-25): a szám alakja frissítés után a régi; a zenék nem kapnak maguktól számot; a változat (0.145.0) betöltéskor dől el.

## Változatok és rotáció (0.145.0)

- `playlist_entries.rot`: 0 rögzített, 1 rotál (a sorban a várható változat áll), 2 eldőlt. Csak `decideVersion()` dönt, a lejátszóba töltéskor; a várhatót
  `expectVersions()` tartja karban. Új betöltési út is a `loadIntoPlayer()`-en vagy a `decideVersion()`-en menjen át.
- A választás csak a `cartrot::Rotations`-ban van. Aki előre tervez (ütemező, reklámtervező), ugyanabból az állapotból léptesse: `setWaiting`, `advanceTo`,
  `peek`, `next`; mentés (`commit`) csak valódi lejátszáskor.
- Töltelék sor és védett műsor eleme nem rotál (rot = 0). A fix pont előtti kitöltés szabálya nem változott, csak a várható változat hosszával számol.
- A tartalék szám eleme várakozás közben csak a képernyőn áll a sorban (`Row::rotOwn`); mentéshez `ownItem()`.

## Intró-felismerés (0.147.0)
- `eter::estimateIntro` (IntroDetect.cpp) dönt: énekfelismerő háló (`VocalNet`, saját futtatás, `resources/models/vocal.bin`), majd finomítás a hangindításhoz.
  A régi `estimateIntroMs` csak tartalék és összehasonlítás; ne tűnjön el, amíg az ellenőrző ablak méri.
- `auto_intro_conf`: NULL = régi módszer vagy nem nézte, −1 = újraszámolásra vár, 0–100 = bizonyosság (60-tól biztos). Kézi intrót soha nem ír felül.
- A modell cseréje: `scripts/export_vocal_model.py`; az osztályok sorrendje = `VocalNet::Class`. Küszöböt csak több felvételen mérve szabad állítani.

## Átmenetek terve és indulás az óra közepén (0.147.1, 0.148.0)
- Az átmenet-beállítás (ClockTrans) hatását csak a `core/TransPlan.h` számolja, az adás és a Mix editor is ezt hívja: a szerkesztő azt mutassa, ami szól.
  Erősorrend: mentett átmenet > sor/óraséma > rövid elem saját outro jelölője > elem > kategória.
- `startPoint()` / `applyStartPoint()` (MainWindowStart.cpp): kézi, zárolt és „nem marad ki” sort soha nem hagy ki; a kérdés alatt `startAsk_` tartja vissza az őrszemet.
- `Database::saveOrder` átugorja a memóriában nem lévő (már lejátszott) sorok helyét.

## Műfajok és a playlist vágólapja (0.149.0)
- A műfaj mező több műfajt is tartalmazhat: szétbontani csak a `core/Genres.h` bontja (`split`, `keys`), a sorozatot a `genres::Run` számolja.
- Playlist-sorok vágólapja: `MainWindowClip.cpp`. Másolat = kézzel betett, fix idő nélkül; kivágás utáni első beillesztés = áthelyezés. Kampányreklám nem másolható.
- Sáv vagy gombsor, amely a szélességéhez igazítja a tartalmát: a saját legkisebb mérete ne hasson vissza a szülőre (végtelen átméretezés).

## Az automatikus igazítás nyoma (0.150.0)
- `ClockTrans::adjust`: Out = kivette (a sor ilyenkor `parked`, a helyén marad), In = betette, Keep = a kezelő visszaállította, többé nem vehető ki.
  Az automatikus `applyAdjust(…, true)` írja; a kézi *Igazítás…* ablak nem jelöl. Kikapcsoláskor `releaseAutoAdjust()` egy visszavonható lépésben rendez.
- Új kézi művelet, amely egy sort áthelyez vagy átállít: `takenByHand(ids)`. Másolat, terv, zárolt nap: `trans.withoutAdjust()`.
- A kapcsoló alapja az üzemmód (`Database::fixAutoFollows()`); aki korábban kikapcsolta, annál kézi marad. Minden változás után `fixAutoSwitched(volt)`.

## Rövid elem vége és a követés (0.150.1)
- Rövid elem (≤ 30 mp) saját outro jelölője intró nélküli számra csak 1 mp-et lóghat rá; különben a szám a végén, rövid intrónál `vége − intró`-nál indul.
  A szabály a `transplan::markOverlap`-ban van; az adás, a Mix editor és az időbecslés (`transAdvanceMs`) is ezt hívja. `sweeper_intro_only = 0` kikapcsolja.
- Az elgörgetett playlist `follow/returnS` (alap 30) mp tétlenség után visszaáll a szóló elemre (`returnToPlaying`).

## Napi generálás (0.151.0)
- `generate_mode` ahead / daily, `generate_at` (HH:mm), `generate_days` (1–7 teljes nap holnaptól). A terv hosszát mindenhol `Scheduler::aheadHours()` adja.
- Az utolsó futás: `generate_last` („HH:mm|időpont”); a mód vagy az idő váltása újrakezdi. A munka 6 órás adagokban megy (`dailyQueue_`), elem vége és fix pont előtt vár.
- Napi módban is mindig elkészül a folyó és a következő óra, hogy a lista ne fogyjon el.

## Kihagyott sorok kifelé (0.151.1)
- Ami a műsorból kifelé megy (weboldal, konzol, műsorvezetői nézet), csak `row.live()` sor lehet: a `parked` sor Pending állapotú, de nem szól.

## Hangrendszerek (0.151.2)
- Az automatikus sorrend egy helyen van: `kAutoBackends` (Engine.cpp). A `--selftest` hibát ad, ha a platform saját rendszere (WASAPI / Core Audio /
  PulseAudio) nincs benne az élén; a CI ezt hangkártya nélkül is futtatja.
- macOS: a bemenetekhez `NSMicrophoneUsageDescription` kell (`packaging/Info.plist.in`), enélkül a rendszer bezárja a programot.

## Listák stílusa és rejtett oszlopok (0.152.0)
- Új lista-táblázat: `theme::stripeTable(view)` (váltakozó háttér, saját betűszín: `ui/list/…`, `theme::ListStyle`). A modell csak jelentéssel bíró színt adjon.
- Oszlop elrejthető a `makeColumnsResizable` előtt és után is: a `ColumnFitter::dropHiddenSpace()` eltünteti a Qt-fejlécben maradt üres helyet, és a
  ki- és bekapcsolás nem számít kézi szélességnek.

## Sweeper-mód és véletlen időzített elem (0.153.0)
- `sweeper_intro_only`: 1 = csak intróra, különben önállóan; 0 = mindig ráfekszik; 2 = csak intróra, különben kimarad. A 2-es szabálya a
  `Scheduler::sweeperInside` (zene jön, és a teljes hossz elfér az intróban); a saját outro jelölő szabálya (`markOverlap`) az 1-nél és a 2-nél is él (`!= "0"`).
- Időzítés forrása pontosan egy: `itemId`, `playlistId` vagy `categoryId` (43. séma). A véletlen elemet a `Scheduler::pickFrom` választja, ugyanazzal a
  `Picker`-rel (`setupPicker`), mint a generálás; a választás a bekerüléskor (5 perccel előbb) történik.

## Kiesett hangkimenet és a telefonos lista helye (0.153.1)
- A kimenet őre az `audioGuardTick` (`MainWindowAudio.cpp`): előbb csak a kiesett eszközt nyitja újra (`Engine::reopenOutput`), aztán az egész hangrendszert
  (`restartDevices`). A `Source`-ok és a slotok maradnak, így a szóló elem onnan folytatódik. Kiesett kimenetnél (`programOutputDead`) sem a csendvédelem, sem
  a vészhelyzeti műsor nem indulhat. A pótolt útvonalak a `lostRoutes_`-ban vannak; a beállításokban a kért eszköz marad.
- A `third_party/miniaudio.h` egy helyen módosított (`ma_device_uninit`, „Eter:” megjegyzés): enélkül kiesett PulseAudio-eszköz lezárása örökre lefagy.
  Frissítéskor a javítást át kell vinni.
- Böngészős playlist: a lista újrarajzolása csak a `keepPlace`-en át, a `.pl` `overflow-anchor: none`. Az „Áthelyezés” minden sort újraépít, és a böngésző
  saját horgonyzása ilyenkor elugrik.

## Adatok keresése, borító, Elemzés most (0.154.0)
- A felhasználó kérése: **a Discogsból csak a szabadon felhasználható (CC0) adat vehető át.** A `SongSearch` csak a címet, előadót, dátumot, hordozót, számlistát és
  kiadót olvassa ki; képet, műfajt, országot, piactéri adatot nem. A találat mellett kötelező a „Data provided by Discogs.” link és a nyilatkozat (angolul,
  fordítás nélkül), és a találatok nem tárolhatók. A MusicBrainz címkéi (műfaj) sem CC0-k.
- A Cover Art Archive képei a jogtulajdonosokéi: a letöltésük alapból ki van kapcsolva (`songsearch/covers`).
- A borító az `online_meta` táblában van (`cover:<elem>`, base64 JPEG, legfeljebb 45 kB, mert a MySQL TEXT 64 kB). Az elem törlésekor törölni kell, mert az
  azonosítót új elem kaphatja. A `clearOnlineMeta` meghagyja.
- Az űrlapra került mérés és borító csak a `save()`-ben íródik be.
- `closeEvent`-ben a puszta `e->ignore()` + `reject()` nem törli a `WA_DeleteOnClose` ablakot: `e->setAccepted(!isVisible())` kell.

## Az elemszerkesztő magassága (0.154.1)
- A gombsor fölötti rész görgethető (`scroll_`), a Mentés sora mindig látszik. Új tartalom a görgethető részbe (`root`) kerüljön, ne az `outer`-be.
- A fájl címkéinek nyitása a képernyőig növeli az ablakot, a csukás visszaállítja (`fitHeight`), hogy a hullámforma ne nyúljon meg.
- A mezők fölött a kerék csak fókuszban állít értéket, különben a lapot görgeti.

## Jingle, sweeper a kért szám előtt (0.155.0)
- A `requestJingles_` (jingle sora → a kért szám sora) tartja össze a párt; a gépen marad meg (`web/beforeRows`). A `moveRows`, `moveRow`, `parkRows` és `removeRows` a
  `withRequestJingles`-szel egészíti ki a sorokat, így egy visszavonás az egészet visszahozza. Új, sorokat mozgató műveletnél is ezt kell használni.
- Ráfektetve csak akkor kerül be, ha a `Scheduler::sweeperFits` igaz; különben önállóan.
- A kérés helyének számításakor az önálló jingle hossza is beleszámít a fix pontig hátralévő időbe.

## Kampány kategóriából, becsült órahossz (0.156.0, 44. séma)
- `AdCampaign::categoryId`: adásonként egy elem a kategória ágából (`Database::branchItems`: fő és további kategóriák, alkategóriák). Ilyenkor a `spots` megmarad, de
  nem számít. Az `AdPlanner::poolOrder` a legrégebben szólt harmadból sorsol; a lejátszás és a már betervezett sorok is számítanak. Kategória törlésekor a kampány
  marad, forrás nélkül (a szerver kaszkádja nem naplóz, ezért a `deleteCategory` maga írja).
- Az óraséma becsült hossza ugyanabból a készletből számol, mint az ütemező (`SchedulerPage::slotAvgMs`): további kategóriák, alkategóriák, súlyok, `airMs`, a letiltott
  elemek nélkül. Ha az ütemező készlete változik, ezt is igazítani kell.

## Hook-ajánló (0.157.0, 45. séma)
- Jelölők: `items.hook_in_ms`, `hook_out_ms` (`Item::hasHook`), csak zenénél látszanak a szerkesztőben. Elemet másoló, átvivő kód vigye őket.
- Óraséma: az adatbázisban `slot_type = 'note'` és `hook_count > 0`, a kódban `ClockSlot::type == "hooks"`. Ez szóló elem: ami a „note” sorokat kihagyja, ezt ne hagyja ki.
  A források (`hookIntro`, `hookSfx`, `hookOutro`): elem azonosítója, vagy −kategória.
- Az ütemező csak helyet és jingle-öket választ (`Database::newHookPromo`, `hook_promos` tábla); az elem a „Hook-ajánlók” kategóriába kerül, és ha tegnap óta egy
  playlistben sincs, újra felhasználja. A hangot a `MainWindow::hookTick` készíti (MainWindowHooks.cpp) a sor után ténylegesen következő számokból; új sorrend = új fájl,
  a készenlétben álló lejátszó újratölt, a szóló és az 5 mp-en belül induló sorhoz nem nyúl. Üres `sig`: még csak helyőrző csend, nem mehet adásba.
- Kiválasztás (0.164.0, 49. séma): `hookPick` 0 a következő számok, 1 véletlenszerűen az ajánló órájából (kevés számnál a következő órából egészül ki), 2 az időablakból
  (`plannedStart_`); `hookSkip`, `hookUnique`. A sorsolás a `hook_promos.picked` mezőben marad meg: nézésenként ne sorsoljon újra, különben folyton újrakeverne.
- A hook nem lejátszás: a számok statisztikája és ismétlési szabálya nem változhat tőle.
- A hook mix pontja a kiúszás kezdete (`hook_fade_ms`, alap 250 ms): az effekt, a záró jingle (vagy effekt híján a következő hook) ekkor indul, a kiúszás alatta fut.
  A jingle-ök és az effekt a saját outro jelölőjüknél adják át.

## Blokkcsoportok (0.158.0, 46. séma)
- `ad_groups`; `ad_group_id` a kampányokon, a blokkhelyeken és az óraséma „ads” sorain. NULL / 0 = az alapcsoport, amelynek a beállításai a `settings` táblában vannak (`ad_block_…`, `ad_group0_name`).
- A kampány SOHA nem kerülhet másik csoport blokkjába (tele, üres vagy hiányzó blokknál sem): `AdPlanner::planHour` csak az `own` helyekkel dolgozik.
- Az óraséma sorszáma a csoporton belül értendő (`AdPlanner::nthOf`), blokkot index szerint ne keress. A blokk neve: `AdGroup::blockTitle`.
- Hossz, spotszám, intró, zárás, HARD: a csoporté (`Database::adGroup`), nem az `AdSettings`-é. Csoport csak kampány nélkül törölhető.
- `items.request_count`: a kérések száma (a `web_requests` lezárt sorai egy hét után törlődnek).

## Sweeper az intró végén (0.159.0)
- `sweeper_align`: `start` (alap) vagy `intro_end`. A ráfektetett elem tényleges kezdete: `MainWindow::overlayStartMs` (lejátszás, kezdési idő, mini mix) – ne a nyers `overlayOffsetMs`-t használd.
- Csak az ütemező sorára és a kért szám elé tett elemre vonatkozik, és csak 0 eltolásnál; a kézi eltolás marad. Hossz: `Scheduler::sweeperIntroEndMs` (a sweeper teljes hossza).
- A „csak intróra” / „kimarad” beállítás változatlanul előbb dönt arról, hogy ráfekszik-e.

## Ráfektetett elem és a száma (0.159.3)
- A sweeper (ráfektetés) a közvetlenül utána álló számé. Ha az parkol vagy kimaradt, a sweeper sem szól (`overlayTargets`), másik számra sem.
- Fix pont elé beszúrás: `beforeOverlays(index)`, hogy a fix szám sweepere a fix számon maradjon. Kivételnél `overlaysOf(index)` is kimarad (és vele jön vissza).
- A fix elem sweepere a fix elemmel szól: a fix pont előtti kihagyások (`applySchedule` regroup, `rowsPastFix`, `dropOrphanJingles`) nem veszik ki.
- `dropItemsCache()`-t írás után ne hívd: szerveren nagy hangtárnál a teljes újratöltés másodpercekig fogja a fő szálat. Az `items()` a saját írásokat (`itemWriteCount`) elemenként veszi át.
- A vészhelyzeti csendfigyelő csak a hangszint utolsó méréséig (`soundCheckedMs_`) számol: a fő szál elakadása nem csend.

## END, FADE + GO, saját cartwall, EQ, tartalék-szinkron (0.161.0, 47. séma)

- END és FADE + GO minden üzemmódban hat (a `holdAfter` az `endRow_` / `fadeGoRow_` sort Automatában is tartja); a „Megállás ez után” Automatában nem.
- A cartwall gazdája `cartwalls.owner` (üres: közös). A felületen mindig `CartwallPanel::visibleWalls`; a követő kategória minden falat frissít. Egy közös falnak maradnia kell.
- Az EQ a kimenet hangszálán, a kiegyenlítés előtt fut; a stream, a rögzítés és a monitor nem kapja. Emelésnél, kiegyenlítés nélkül, külön limiter (`eqGuard`).
- Tartalék: a fő gépről csak olvas. A gépen tárolt beállításokból csak a `backupsync::portableKey` kulcsai mennek át (hangeszköz, monitor, jelszó soha). A hangmásolat a választott mappa `eter-hang` almappájába kerül, az útvonalakat az átvétel írja át (`AudioCopy::relocate`).

## Playlist eszközsor és órasáv (0.162.0)

`src/ui/PlaylistBar.{h,cpp}`: `toolIcon` (saját ikonmotor, rajzoláskor veszi a téma színeit), `makeTool` (36×36, csak ikon, buborék: név + leírás;
QSS: `QPushButton[tool="true"]`), `HourBar` (0–23, napválasztó, keskenyen két sor). A playlist feletti gombokra ne kerüljön felirat (`setText`);
az állapotot az ikon és az `accessibleName` mutatja. `MainWindow::updateHourBar/jumpToHour`: az ugrás csak a nézetet görgeti.

## Reklámblokk-feltöltés, blokkjelzések, felügyelet nélküli indulás (0.163.0)

- Töltelék: `AdPlanner::addFill` a spotok elosztása után; `Spot::fill`, `campaignId = 0` – **nem reklámadás** (nincs `ad_entries` sor), fizetett spot
  nem marad ki miatta, reklám nélküli blokk üres marad. A zene fix pont előtti kitöltési szabályát nem érinti.
- A blokkhossz a csoport intró/zárás eleme nélkül értendő (`AdGroup::check`). Jelzés: `MainWindowBlocks.cpp` (késik: 3 percnél több).
- `core/Unattended`: `<adatbázis>-fut` jelzőfájl (rendes kilépés, SIGTERM, munkamenet vége törli) + `-leallasok.json`. Újraindítás: `--watch`
  figyelő folyamat; karbantartási módban nem indul (különben végtelen hurok). Karbantartási módban a mentett `ui/mode` nem íródik felül.

## Kézbesítés
- Kiadásonként csak a forrás-tarball kell (eter-X.Y.Z-forras.tar.gz); AppImage-et csak külön kérésre (a felhasználó kérése, 2026-12-14, megerősítve 2026-12-25). A táblázat (`docs/Eter-NexGen-osszevetes.xlsx`) továbbra is megy vele.

## Az állomás ideje (0.130.0)
- Minden idő az `eter::` függvényekből jön (`src/core/StationTime.h`): `now()`, `today()`, `local(secs)`, `at(dátum, idő)`, `dayStart()`. `QDateTime::currentDateTime()` és
  `QDateTime(dátum, idő)` közvetlenül nem használható.
- A `playlists.hour` és a playlist-kulcs utolsó két jegye óraszám a napon belül (slot), nem a faliórán látott óra: ősszel 0–24. Átváltás: `slotOf`, `slotHour`, `slotStart`, `slotName`,
  `keyStart`. Az óraséma (`clockAt`) a faliórás órát várja.
- Próba: `ETER_DST_TEST=mappa` (`ETER_DST_SPRING`, `ETER_DST_RULES`, `ETER_DST_TZ`, `ETER_DST_SHOT`).

## Böngészős stúdió: Napló és Riportok (0.165.0)
`resources/remote/log.js` (a két oldal, saját szótárral) + `src/ui/MainWindowWebLog.cpp` (lekérdezések: `hours`, `hour`, `report`,
`ads`; parancsok: `dins`, `dmove`, `ddel`, `dswap`, `dundo`). A szerkesztés a `dayOps_`-t hívja, mint a „Generált napok” és a
távoli szerkesztő: ugyanaz a zárolás és visszavonás (`undoWho_`: eszközönként). A riportokhoz `remotectl::Reports` jog kell.
A CSV a böngészőben készül; a képletnek látszó cella aposztrófot kap. A CSP nem enged beágyazott stílust vagy szkriptet.

## Böngészős stúdió: Ütemezés (0.166.0)
- Oldal: `resources/remote/sched.js` (a log.js kezeli az oldalváltást); program oldal: `src/ui/MainWindowWebSchedule.cpp`. Jog: `Schedule` („Ütemezés”), eszközönként.
- Ugyanazokat a Database-műveleteket hívja, mint a stúdió. A sémaelem mezőinek szabályai a `SchedulerPage::applySlot` és az `applySlotJson` helyen vannak: **ha az egyik változik (új mező, új típus), a másikat és a `slotJson`/`FIELDS` listát is át kell írni.**
- A sémaelem kiírt alakját a `SchedulerPage::slotTexts` adja a stúdiónak és a böngészőnek is.
- Mentés csak a lekérdezéskor kapott `rev` egyezésekor; a visszavonás csak a legutóbbi böngészős ütemezés-lépésre, és csak ha azóta semmi nem változtatta meg. A séma törlése nem vonható vissza.
- Csak a stúdióban: szabályok, arányok, beszórás, rács-időszakok, új rács, hook kiúszási ideje.
- Próba: `/tmp/h/wl2.cpp` + `wl2.py` (igazi headless Chrome).

## Tárhely, cartwall mód, logger bemenet (0.167.0)
- A program fájljainak helyét a `core/Paths` adja (`paths::dir`). Új fájlfajtát is ezen keresztül vegyél fel, ne `station::dataDir()`-ral.
  Beállítás nélkül a helyek a régiek. Az adatbázis és a vészhelyzeti gyorsítótár mindig helyben marad. Mappaváltáskor az eredeti
  fájlok nem törlődnek; a választott mappában idegen fájlt nem törlünk és nem másolunk.
- A hangkártya-bemeneteket a `MainWindow::pumpLogger` eszközönként egyszer olvassa, és onnan adja tovább (stream, beszédfelvétel,
  logger, szintmérő). Máshol ne hívj `Engine::readInput`-ot, különben a fogyasztók elveszik egymás elől a hangot.
- Exkluzív cartwallnál a régi gomb csak akkor áll le, ha az új tényleg elindul; a többi falat nem érinti.

## ReplayGain, fő fader, nagy hangtár (0.168.0)
- A fő (OUT) fader külön megy a hangmotornak (`Source::setMaster`, `Engine::setLiveGain` harmadik értéke): a csatornák mérői a saját
  szintjüket mutatják. Ne szorozd bele a fő fadert a `setGain`-be. Ami az adás szintjéről szól (OUT mérő, csendfigyelés), azt a
  `MainWindow::tick` szorozza meg vele.
- Nagy (több százezer elemes) hangtárnál a felület nem akadhat meg: sok elem írása kis adagokban, az időzítőből menjen
  (`LoudnessScanner::applyStep`), a hangtár-gyorsítótárat pedig helyben módosítsd (`Database::patchCache`), ne töltesd újra.
- A hangosság-beállítás neve ReplayGain. ID3-címkét a program nem ír (a felhasználó kérésére egyelőre nem is kell).
