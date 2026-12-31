# Éter

> ## 🌐 Hivatalos weboldal: **[eter.co.hu](https://eter.co.hu)**

Rádiós adáslebonyolító Linuxra, Windowsra és macOS-re: három lejátszó (A, B, C) automatikus vagy kézzel beállított keveréssel,
cartwall, hangtár, ütemező, mix editor, távoli playlist-szerkesztés, adásrögzítés, „most szól” kiírás Icecasthoz és
tartalék playout egyetlen asztali alkalmazásban.

**Weboldal és letöltés: [eter.co.hu](https://eter.co.hu)** (angolul) · *English: [README.md](README.md)*

![A Vezérlőterem: az adásban lévő lejátszó a hullámformával, a keverő, az adásvezérlés, az állomás órája, a playlist reklámblokkal és ráfektetett jingle-ekkel, és a hangtár](docs/screenshots/on-air.png)

## Funkciók

### Adás

![Az adásban lévő lejátszó: az előadó fotója és adatai, a hullámforma az automatikus mix pontjával (→ B)](docs/screenshots/player.png)

- **A playlist eszközsora**: egyforma méretű ikonos gombok, a leírás rámutatásra jelenik meg; a 0–23 **órasávval** bármelyik órára lehet ugrani (több napos playlistnél napválasztóval).
- **Első beállítás varázsló**: új telepítéskor lépésenként végigvezet a nyelven és a megjelenésen, a lejátszók számán
  (kettő vagy három), a kimeneteken és a mikrofon-lehalkításon, a zenemappákon és az alap kategóriákon, a streamen és az
  adásrögzítésen. Minden lépés kihagyható; később az *Eszközök → Első beállítás varázsló…* menüből újra indítható.
- **Műsorvezetői nézet** (F11, *Ablakok* menü vagy a menüsor jobb oldali gombja): egyetlen, nagy betűs képernyő annak, aki
  csak műsort vezet: mi szól és mennyi van hátra (intró-visszaszámlálással, mix ponttal), a következő elem nagy
  indítógombbal, a következő fix pont, az utána jövő elemek, nagy mikrofongomb, a jegyzetek és hat gyorsgomb a cartwallból.
  A blokkok, a szövegméret és a gyorsgombok fala a *Beállítások → Műsorvezetői nézet* lapon állítható; indításkor is
  megnyílhat, zárolt módban a teljes nézethez PIN-kód kell.

  ![Műsorvezetői nézet: a szóló elem, a hátralévő idő, a következő elem nagy indítógombbal, a következő fix pont és a mikrofongomb](docs/screenshots/presenter-view.png)
- **Három lejátszó (A, B, C)**, ebből a főablakban egy látszik: az, amelyik adásban van. Alatta egy sáv mutatja
  mindhármat (ADÁSBAN / KIÚSZIK / KÉSZENLÉT, cím, idő, kimenet), és amíg szól, a voice trackot is; a sávon egy
  lejátszóra kattintva az látszik. Három lejátszóval egy zene, egy jingle és a következő zene egyszerre is szólhat
  (a következő dal már a jingle alatt indul, miközben az előző még kiúszik), mindhárom üzemmódban.
  Ha kevesebb kell, **két lejátszóval (A, B)** is lehet dolgozni (*Beállítások → Általános és hang → Lejátszók*): a C ekkor eltűnik.
  Hullámforma, intro-visszaszámláló, mix pont a hullámformán, automatikus vagy kézi átúsztatás. Az adásban
  lévő elem utolsó 10 másodpercében piros visszaszámláló jelenik meg az ablak alján (automata módban a mix pontig
  számol); nem kattintható. Ha kéred, a kézzel beállított átmenet (Mix editor, a playlist mini mix editora)
  Manuális módban is magától indítja a következő elemet (*Beállítások → Automatikus mix*).
  Minden csatorna (A, B és C lejátszó, előhallgatás, cartwall) külön hangkártyára tehető, és minden kimenetnek saját
  ötsávos hangszínszabályzója van (80 Hz, 300 Hz, 1 kHz, 3,5 kHz, 10 kHz, ±12 dB, kész beállításokkal) a kiegyenlítés
  előtt; a stream és a rögzítés az eredeti hangot kapja.
- **Mixdown**: elemek sorozata voice trackekkel, saját idővonalon (az átmenetek az okos mix szerint állnak be, utána
  szabadon állíthatók; a voice track oda kerül, ahová az idővonalon kattintottál), és kikeverés egyetlen MP3 vagy WAV fájlba, amely a hangtár „Mixdown” kategóriájába is bekerül.
- **Mini mixer** az óra paneljén: jelszint és fader a három lejátszóhoz, a voice trackhez, a cartwallhoz és a fő
  kimenethez, némítással.
- **Három üzemmód** (Manuális / Live Assist / Automata), véletlen átváltás elleni védelemmel: kritikus pillanatban az
  első nyomás csak rákérdez (*Beállítások → Megjelenés → Üzemmódváltás*).
- **Ének-szabály**: a számok énekét (férfi, női, együttes, vegyes, instrumentális) egyenként vagy a hangtárban sokat
  egyszerre megadva korlátozható, hány azonos ének jöhet egymás után.
- **Műfaj**: minden elemnek lehet műfaja (a fájl címkéjéből, CSV-oszlopból vagy kézzel, egyenként és tömegesen), és szabály
  korlátozza, hány azonos műfajú szám szólhat egymás után.
- **Okos automatikus mix**: felismeri a lecsengő és a hirtelen véget, a lágy és az erős kezdést, és (ha kéred) ütköző
  tempónál vagy hangnemnél rövidebb az átfedés; minden küszöb állítható a *Beállítások → Automatikus mix* lapon
  (élő ábrával arról, hogyan keveredik két mintaelem), és a Mix editor minden átmenetnél megmutatja a tervet. A
  jingle, reklám, hírek és voice track szorosan, a csend levágásával követik egymást; a hosszú csend utáni rejtett szám kimarad; a csendvédelem továbblép, ha a szóló elem sokáig néma.
- **Vonalbemenet**: egy hangkártya-bemenet (például egy műholdvevő) playlist-elemként, tervezett hosszal, fix időben vagy
  időzítéssel; a végén kiúszik, és jön a következő elem.
- **Élő stream**: Icecast/Shoutcast stream (MP3, AAC, Ogg; http vagy https; a .pls/.m3u listát is feloldja) a playlist
  elemeként, tervezett hosszal; megszakadáskor újrakapcsolódik, és ha nem jön vissza, továbblép.
- **Automatikus mix / Mix editor** kapcsoló a felső sávban: *Automatikus mix* állásban a két zene közti átmeneteket
  a program keveri a hullámforma alapján (a következő dal eleji csendje kimarad); ahol bármelyik oldal nem zene
  (jingle, hírek, reklám), ott a Mix editorban mentett beállítás érvényes, és a mentett voice track is megszólal.
  *Mix editor* állásban minden átmenet a mentett beállítás szerint szól.
- **Hangerőgörbe** elemenként, a hullámformán rajzolva a Mix editorban vagy az elemszerkesztőben: például a hírek
  szignál eleje teljes hangerőn szól, az alapja halkabban folytatódik a hírolvasó alatt. Bárhol szól az elem, így szól.
- **Most szól**: az adásban lévő elem címét minden váltáskor szövegfájlba írja, sablon szerint (`%artist% - %title%`,
  továbbá `%category%`, `%duration%`, `%next_artist%`, `%next_title%`, `%time%`). Ebből olvashatja a stream kódoló
  (butt, Liquidsoap, Mixxx, OBS…), egy weboldal vagy egy képernyőfelirat. Jingle és más nem zenei elem alatt
  maradhat az előző zene címe, de kiírható a saját címe vagy egy állandó szöveg is. Ha kell, az Éter közvetlenül az
  Icecast szerver metaadatát is frissíti (admin/metadata). Beállítások → Most szól.
- **Webhookok**: HTTP-hívás (GET/POST/PUT, JSON, űrlap vagy szöveg törzs, saját fejlécek, `%artist%`/`%title%`…
  helyettesítők), amikor új elem megy adásba, elindul egy cartwall gomb, be- vagy kikapcsolják a Mikrofon gombot, vagy
  leáll az adás – Discord bothoz, OBS jelenetváltáshoz vagy felirathoz, ON AIR lámpához. Beállítások → Webhookok.
- **Mikrofon (ON AIR) gomb**: egyszerű talkover kapcsoló az adásvezérlésben (gomb, F8 billentyű, MIDI; kapcsoló vagy
  nyomva tartva): halkítja a lejátszókat, naplózza a mikrofon idejét, ON AIR feliratot mutat az óránál, és meghívja a
  mikrofon webhookjait.
- **Sweeper az intró végén** (*Ütemező → Szabályok*): a szám eleje helyett a sweeper úgy is szólhat, hogy pontosan az ének kezdetén érjen véget; számonként és
  sweeperenként az intró jelölőből számolja a program.
- **Jingle vagy sweeper a kért szám előtt**: egy kiválasztott elem vagy egy kategória véletlen eleme, önállóan vagy a szám intrójára fektetve.
- **Védelem a kérésáradat ellen**: egy látogató percenként egy számot kérhet (IP-cím szerint), az Éter egyszerre csak néhány kérést
  enged be (alapból 3 percenként hármat, a többi várakozik), és riaszt, ha egy percen belül legalább 50 kérés érkezik, amíg a műsorvezető
  nem törli a riasztást.
- **Weboldal (WordPress)**: az Éter Radio bővítménnyel (`eter-radio-<verzió>.zip`, minden kiadás mellett) az oldalon
  *Most szól*, *Következő számok* és *Számkérés* blokk használható (és a `[eter_now_playing]`, `[eter_up_next]`,
  `[eter_request]` rövidkód). Az Éter néhány másodpercenként elküldi, mi szól, és begyűjti a kéréseket; a kapcsolatot
  mindig ő kezdeményezi (aláírt HTTPS), így a stúdió gépét nem kell az internet felől elérhetővé tenni. A kért szám
  a most szóló elem után kerül a playlistbe, a korábbi kérések alá, KÉRÉS jelöléssel; ha nincs kérés, a playlist a
  szokásos módon megy. A kérés magától bekerülhet, vagy jóváhagyásra várhat (Kérések gomb a felső sávban), és
  korlátozható kijelölt kategóriákra és kijelölt sémák óráira. Beállítások → Weboldal; a WordPressben:
  Beállítások → Éter Radio (itt állítható a bővítmény nyelve is: alapból angol, választható holland, magyar, vagy
  az oldal nyelve). A *Legtöbbet játszott* blokk az elmúlt nap, hét vagy hónap legtöbbet játszott dalait mutatja.
- **Éter Web** (`eter-web-<verzió>.zip`): ugyanezek a blokkok bármilyen, WordPress nélküli weboldalra – egy mappa bármely PHP-s
  tárhelyen, beágyazás egy script sorral (vagy iframe-mel). Lásd: `web/eter-web/README.txt`.
- **Playlist** tervezett adásidővel és óraelválasztókkal. Minden sor mutatja a kezdést, a típusikont,
  a hosszt, a címet és az előadót, valamint az egyedi mix (MIX), a voice track (VT) és a fix időpont (FIX)
  jelzését. A nem zenei elemeket a kategóriájuk színe tölti ki; az adásban és a készenlétben lévő elem
  kiemelve látszik, az adásban lévőn haladási sávval.
- **A playlist követi az adásban lévő elemet**, amíg el nem görgetsz róla; visszagörgetve újra követi.
- **Mini mix editor a playlistben**: a sor végén lévő nyíl lenyitja az átmenetet a következő elemmel.
  A következő elem a kimenő végére húzható, az átmenet meghallgatható, visszaállítható, vagy megnyitható a
  teljes Mix editorban.
- **Megállás ez után**: az átmenet jele melletti stop gomb (vagy jobb gomb) az elem után megállítja a lejátszást manuális és Live Assist
  módban: a következő elem a Következő gombra vár. Piros vonal jelzi, egyszer érvényes, és újraindítás után is megmarad. A fix idejű elemek ettől
  még a saját idejükben indulnak.
- **END és FADE + GO** (a *Következő* alatt; gyorsbillentyűről, MIDI-ről és Stream Deckről is): az *END* végigjátssza a
  szóló elemet, majd megáll, minden módban, automatában is; újabb kattintás visszavonja. A *FADE + GO* kiúsztatja a
  szóló elemet, és amikor elhalkult, indítja a következőt, egymásra szólás nélkül.
- **Playlist menü**: a jobb gombos menü külön felirat alatt mutatja, ami csak ezt a sort módosítja, és ami a
  hangtárelemet (vagyis minden előfordulását).
- **Másolás, kivágás, beillesztés a playlistben** (Ctrl+C, Ctrl+X, Ctrl+V vagy jobb klikk): egy vagy több sor, vagy egy egész blokk, az átmenetével, jegyzetével,
  ráfektetésével együtt.
- **Indulás az óra közepén**: újraindítás után a playlist ott folytatódik, ahol az idő szerint tartana, nem az óra első, még le nem játszott elemével.
  Automata módban magától, különben kérdez; a Beállítások → Állomás oldalon állítható. A kézzel betett elem és a védett reklám megmarad.
- **Ráfektetés**: egy elem az előtte és utána álló elem átmenetére fektethető, így mindhárom egyszerre szól
  (például egy szignál egy átúsztatás fölött). A saját csatornáján szól; várakozó elemen jobb gomb →
  „Ráfektetés az átmenetre”, vagy húzással a Mix editorban (lásd lent).
- **Cartwall** a hangtár helyén (a hangtár fölötti nézetváltóval): színes gombfalak azonnal induló hangokkal, a hangtárból vagy fájlból
  feltöltve, saját kimenettel (alapból az A lejátszóét követi). Falanként állítható rács (legfeljebb 8 × 8), gombonként
  saját szín és méret (normál, széles, magas vagy nagy). A gomb hossza a felirat alatt mindig látszik, lejátszás közben
  a hátralévő idő a felső sarokban. Bekapcsolt felhasználóknál a fal lehet közös vagy csak egy felhasználóé
  (*+ Új fal*, illetve jobb gomb a falon → *Ki látja*); a rendszergazda a mások falait is eléri és átadhatja.
- **Előadói adatok** a MusicBrainzből (ingyenes), a Wikipédiából és a TheAudioDB-ből (*Beállítások → Előadói
  adatok*, mind kikapcsolható): fotó, ország, évek, műfaj és életrajz a lejátszóban; az üres album és év kitöltése.
  Az **Infó panel** (a hangtár fejlécének *Infó* gombja, *Ablakok → Infó*, Ctrl+I) a kijelölt vagy az
  adásban lévő elem minden ismert adatát mutatja.
- **Adatok keresése** az elemszerkesztőben: cím, előadó, album és év a MusicBrainzből (kulcs nélkül) és a Discogsból (saját, ingyenes kulccsal),
  mezőnként átvéve; saját borító minden elemhez. Az **Elemzés most** rögtön újraméri a megnyitott elem hangerejét, jelölőit, tempóját és hangnemét.
- **Jegyzetek panel** (*Ablakok → Jegyzetek*): jegyzetfüzet a főablakban, gépelés közben magától ment.
- **Blokkcsoportok a Reklámban**: saját nevű és színű csoportok, például reklám :10-kor és :40-kor, rövid műsorok :25-kor. A kampány csak a saját csoportja blokkjaiba
  kerül, és minden csoportnak saját korlátai, intrója és zárása van.
- **Kampány kategóriából**: kiválasztott spotok helyett a kampány adásonként egy véletlen elemet is adhat egy kategóriából (például egy több epizódos rövid
  műsorhoz); az új elem magától sorra kerül, és a hossza beleszámít az órák generálásába.
- **Reklámütemező** (*Reklám* lap): kampányok dátummal, forgó spotokkal és heti nap × óra ráccsal; blokkhelyek az óra
  bármelyik percére, a generált playlistbe kinyitható sorként bekerülő reklámblokkok, teljesülés, és két CSV-be menthető riport.

  ![Reklám → Kampányok: hirdető, dátumok, forgó spotok és a heti rács](docs/screenshots/ads-campaigns.png)

  ![Reklám → Blokkhelyek és teljesülés: az órák blokkhelyei, a blokk beállításai, a teljesülés és a nap reklámblokkjai](docs/screenshots/ads-blocks.png)
- **Figyelt mappák** (*Beállítások → Figyelt mappák*): a rendszeresen cserélt fájlokat (napi műsor, hírek) a hangtár magától
  követi: új hossz, új tartalom vagy új dátumú fájlnév, kézi újraimportálás nélkül.
- **Külső playlistek** (*Beállítások → Külső playlistek*): egy másik ütemező (például a StationPlaylist Creator)
  által írt playlistek (M3U vagy `#EXTM3U`) beolvasása egy figyelt mappából, óránként vagy egész napra. Az elemeket
  útvonal szerint keresi a hangtárban, a hiányzókat beolvassa; minden óra fix időponttal indul, és ha egy órához nincs
  fájl, az Éter saját sémája adja a műsort.
- **Dokkolható panelek** (*Ablakok* menü): a lejátszó, az A/B/C sáv, az adásvezérlés, az óra, a keverő, a playlist,
  a hangtár, a cartwall és a számkérések panelek: egymás mellé, alá vagy fülként dokkolhatók, átméretezhetők, vagy
  önálló ablakká emelhetők (akár a második monitorra). Az elrendezés név szerint menthető, az alaphelyzet a megszokott
  főablak, és adás alatt zárolható. Kikapcsolva minden panel fixen az eredeti elrendezésben marad.
- **Hook-ajánló az órasémában**: nyitó jingle, a következő 1–5 szám hookja, köztük effekt, a végén záró jingle, egyetlen elemként. A tényleg utána következő
  számokból készül, és a sorrend változásakor újrakeveri a program. A hook az elemszerkesztőben jelölhető (*Hook eleje*, *Hook vége*), vagy a program keresi meg.
- **Súlyozott kategóriák és beszórás az órasémában**: egy hely több kategóriából is válogathat megadott százalékban, és az órasémának
  lehetnek beszórási szabályai: egy másodlagos kategória (például karácsonyi) adott valószínűséggel kerül az órába, akár évente
  ismétlődő időszakban.
- **[Belépés és jogok](docs/sign-in-and-permissions.md)** (nem kötelező): szerepek, egyszeri engedély egy kollégától, belépési napló; az adás belépés
  nélkül is megy. **Állomások**: egy gépen több állomás, mindegyik saját adatbázissal és beállításokkal.
- **[Felhasználónkénti munkaterek](docs/users-and-workspaces.md)**: mindenkinek saját lapjai, paneljei, színei és oszlopai vannak, nem kötelező
  PIN-kóddal; az állomás dönti el, mi közös. A váltás az adást nem érinti.
- **Kimenet kiegyenlítése** (kimenetenként): egyenletes hangerő például egy külső hangprocesszor (Stereo Tool) előtt. Lassú AGC
  −16 LUFS-re, az erősebb fokozatokban kompresszorral és true-peak limiterrel. A *Külső processzor elé* fokozat ehelyett
  a csúcsszintet állítja −6 dB-re. Az adásrögzítés és a stream a feldolgozatlan hangot
  kapja.
- **Stream enkóderek** (*Stream* fül, *Eszközök → Stream enkóder…*): az Éter maga küldi az adást Icecast 2 vagy
  Shoutcast (v1, v2) szerverre, MP3-ban (32–320 kbit/s, CBR vagy ABR) vagy Ogg Vorbisban (48–320 kbit/s), enkóderenként
  állítható mintavétellel és mono/sztereó móddal. Több enkóder futhat egyszerre (például egy 128 kbit/s-os MP3 és egy
  64 kbit/s-os mobil stream), mindegyik a fő kimenetről vagy egy hangkártya-bemenetről (keverőpult). Az adásban lévő
  cím a hallgatókhoz is eljut, AGC, kompresszor és true-peak limiter (*Enyhe*-től *Erős*-ig, belehallgatással az előhallgatáson) tartja egyenletes
  −16 LUFS-en és túlvezérlés nélkül, megszakadáskor újracsatlakozik, és a
  kifelé menő sávszél összegét a feltöltési kerethez méri. A fülsor STREAM jelzője minden fülről mutatja az állapotot.

  ![A Stream fül: az enkóderek kártyái, a kifelé menő sávszél és a kijelölt enkóder beállításai](docs/screenshots/stream-encoders.png)
- **MIDI-vezérlés** (*Beállítások → MIDI*): MIDI-keverőpult (például RØDECaster Pro) vagy kontroller, tanuló móddal: a
  gombok indítják és leállítják a lejátszókat, a Következő, a kiúsztatás és a cartwall gombjai; a faderek hangerőt
  állítanak, vagy fader-indításként működnek; a mikrofon fadere felhúzva bekapcsolja, lehúzva kikapcsolja a
  Mikrofon (ON AIR) gombot.
- **Zárolás, logimport, változatok**: elem, sorrend, óra vagy nap zárolása; egy nap beolvasása CSV-ből, TSV-ből, JSON-ból vagy M3U-ból, a mostanival
  összevetve; korábbi állapot visszaállítása óránként. Leírás: [Locks, log import and versions](docs/locks-and-log-import.md) (angolul).
- **Cart-számok**: állandó szám és változat minden elemnek, tartományokkal, automatikus és tömeges, visszavonható kiosztással, ütközésvédelemmel az
  adatbázisban, kereséssel és betöltéssel szám szerint. Leírás: [Cart numbers](docs/cart-numbers.md) (angolul).
- **Változatok és rotáció**: egy szám több változata sorban, véletlenül vagy súlyozva, a dátumuk és a napszakuk szerint, a playlistben, a
  reklámkampányokban és a cartwallon. Leírás: [Versions and rotation](docs/cart-rotation.md) (angolul).
- **Voice track a böngészőből** (nem kötelező): telefonon vagy laptopon, kapcsolat nélkül is felvehető beszéd a következő órák számai közé; a stúdió
  jóváhagyása után vagy egyből a playlistbe kerül. Leírás: [Voice tracking in the browser](docs/browser-voice-tracking.md) (angolul).
- **Hangbuszok** (nem kötelező): PGM, AUD, AUX és CUE forrásmátrixszal, buszgombokkal és szintmérőkkel a keverőben, élő mikrofonnal és vonalbemenettel;
  lejátszón is lehet próbálni adás nélkül. Leírás: [Audio buses](docs/audio-buses.md) (angolul).
- **Kiesett hangkimenet**: ha a hangkártya, a keverő vagy a hangrendszer leáll vagy újraindul, a program magától újranyitja az eszközt, és a szóló
  elem onnan folytatódik, ahol megállt; ha nem jön vissza, az alapértelmezett kimenet szól helyette.
- **Vészhelyzeti műsor**: csendnél, elfogyott műsornál, kiesett hálózati meghajtónál vagy SQL szervernél egy mentett playlist indul, a fájljai helyi
  másolatából; a normál műsor magától visszatér. Leírás: [Emergency programme](docs/emergency-programme.md) (angolul).
- **Védett műsor**: több órás felvétel vagy blokk, amelyet fix pont, időzítés és igazítás nem bont meg; természetes lejátszással, az eredeti
  műsor félretételével és visszaállításával, újraindítás után folytatással. Leírás: [Protected programmes](docs/protected-programmes.md) (angolul).
- **Keverőpult Ember+-on** (*Beállítások → Keverőpult*, kísérleti): fader-indítás, gombok, valamint az Éter állapotát követő lámpák és
  feliratok, tanulással, próbaüzemmel és pultprofilokkal. Leírás: [Mixing console](docs/mixing-console.md) (angolul).
- **Külső SQL szerver** (MariaDB 10.5+ / MySQL 8.0.13+, *Beállítások → SQL szerver*; a régebbi szervert érthető üzenettel elutasítja): a szerver a fő tároló, helyi tartalékkal,
  így az adás sosem függ a hálózattól; a meglévő adatbázis átvihető (migrálás).
- **Adatbázis-mód** (*Beállítások → SQL szerver*): helyi SQLite fájl (alap), vagy egy MariaDB / MySQL szerver az egyetlen adatbázisként;
  a saját programjaid közvetlenül használhatják a tábláit, és az Éter másodperceken belül átveszi a változásokat. Egy gép ír, a
  többi csak olvas; a szerver kiesése nem állítja meg az adást; napi mentés. Az adatok mindkét irányba költöztethetők.
- **Stream Deck** (Windows, macOS): bővítmény a Következő, az Automata, a Stop és a cartwall gombjaihoz, a gomb feliratával és
  színével, ugyanazon a párosított, aláírt távvezérlő-protokollon ([útmutató, angolul](docs/stream-deck.md)).
- **A felület testreszabása** (*Ablakok → Felület*): bármelyik elem elrejthető (panelcímek, gombok, lapok, az állapotsor részei), a gombok
  ikonja és felirata cserélhető; *Teljes*, *Egyszerű* és saját profilok, a fejléc gombjával vagy *Ctrl+Shift+U*-val váltva, fájlba menthetők.
- **Letisztult főablak** (új telepítésnél ez az alap): egyetlen fejlécsor ☰ menüvel, tömör keverő, oldalsáv a kéréseknek, a jegyzeteknek
  és az infónak, zárolt elrendezésnél címsor nélküli panelek. A klasszikus főablak is választható.
- **Saját elrendezés**: a nem használt lapok elrejthetők (*Beállítások → Lapok*); minden lista oszlopai
  átméretezhetők, a szélességeket a program megjegyzi. A felület mérete a *Beállítások → Megjelenés* lapon állítható.
- **Munkaterek**: Vezérlőterem, Napló, Rendszer és a többi, tetszőleges sorrendben; a **Rendszer** lapon a rendszerállapot, a
  hangeszközök és a mentések. **Vészhelyzet** jelzése csendnél vagy kiesett streamnél; **üzemi színek** a playlistben.

  ![Rendszer lap: rendszerállapot, hangeszközök, munkaterek és programfunkciók](docs/screenshots/back-page.png)
- **Produkció**: reklámok, jingle-ek és felvételek számmal, változatokkal, kezdettel és véggel; **Reklámszerkesztő** (ügyfél,
  kampány, bemondó, kimenő szöveg, közös reklám, napok), **hangfelvétel** bármelyik bemenetről, és **elemenkénti hangerő** a
  célhangosságra, a fájlok módosítása nélkül. Az elemek minden adatukkal **küldhetők** egy másik Éternek, vagy **csomagba**
  menthetők.

  ![Produkció: az elemek számmal, típussal, hosszal, kezdettel, véggel és állapottal](docs/screenshots/prod.png)
- **Monitor-kimenet** a stúdió hangfalának (adás, előhallgatás vagy mikrofon; elnémul, amíg a mikrofon él), és az adás a
  **fejhallgatóban**, amikor nincs előhallgatás.
- **Távoli mikrofon**: a hálózaton (vagy Tailscale-en) lévő telefon vagy laptop böngészőből adásba beszélhet. A beszélő kéri, a stúdió
  engedélyezi és nyitja meg a mikrofont; a zene lehalkul, a telefon pedig az adást a saját hangja nélkül hallja.

  | A telefonon: mikrofonpróba | A telefonon: adásban |
  |---|---|
  | <img src="docs/screenshots/remote-mic-phone-test.jpg" alt="A telefon oldala adás előtt: mikrofon, beszédszint és az Adásba kérek gomb" width="280"> | <img src="docs/screenshots/remote-mic-phone-on-air.jpg" alt="A telefon oldala adásban: piros háttér, az adásidő, Némítás és Befejeztem gomb" width="280"> |

  ![A stúdióban: a távoli mikrofon adásban van, fent a sávja, jobbra lent a panelje](docs/screenshots/remote-mic-on-air.png)
- **Böngészős távvezérlő**: vezérlőterem a böngészőben, asztali gépre, tabletre és telefonra rendezve. Lejátszók saját idővel és mix ponttal,
  a teljes playlist, a hangtár kategóriánként, a cartwall, az óra vége, a következő fix pont és az állomás állapota.

  ![A böngészős távvezérlő asztali gépen: óra és lejátszók, playlist, vezérlés és cartwall](docs/screenshots/browser-remote.png)
- **Stream**: újrapróbálási szabály, és értesítés (webhookkal is), ha egy stream kiesik. **Mentés minden adatbázis-frissítés
  előtt**, ellenőrzéssel és jelentéssel; az indítóképernyő mutatja a frissítés haladását.
- **Óra másolása, beillesztése, törlése** a generált napokban, múltbeli napok az adásnaplóból, ismétlődések jelzése;
  elemenként **érvényességi idő**; **HARD pontok be/ki** időpont szerint; sor cseréje egy visszavonható lépésben.
- **Hangfájl cseréje** az elem megtartásával és **önálló másolat** (hangtár, jobb gomb); elemenként a **befejezés** (kiúszó vagy
  hirtelen), a **rotáció** (legkevesebb idő két lejátszás között) és megjegyzés.
- **Vége-figyelmeztetés** (*Beállítások → Megjelenés*): a szám utolsó másodperceiben (5–60, vagy ki) a hátralévő idő és a
  folyamatsáv a választott színnel világít vagy villog, a főablakban, a műsorvezetői nézetben és a böngészőben is.
- **NexGen elrendezés** (*Elrendezés* menü): az óra bal felül, mellette a lejátszó. **Teljes képernyő**: Ctrl+F11.
- **Színsémák** (*Beállítások → Megjelenés*): öt beépített séma (Éter sötét, Grafit, Éjkék, Nagy kontraszt, Világos)
  és témaszerkesztő az alapszínekhez (háttér, panelek, gombok, keretek, szöveg, halvány szöveg, kiemelő szín,
  információ, rendben, hiba, a három lejátszó). A változás azonnal látszik; a saját sémák név szerint menthetők, és
  JSON-fájlba exportálhatók, illetve onnan importálhatók.
- **Óra** (Beállítások → Óra és időzóna): digitális óra elemenként állítható betűtípussal, mérettel, színnel, vagy stúdióóra (pontgyűrű
  szegmens-számokkal), amely a színsémát követi.
- **Indulás a rendszerrel** (*Beállítások → Állomás és rendszer*): az Éter bejelentkezéskor elindul (Windows, Linux, macOS), automata módban a
  lejátszás is. **Külső hangszerkesztő**: a hangtárban jobb gombbal megnyitható (Audacity, Audition…); a megváltozott fájl hosszát újraméri.
- **Playlist-beállítások**: a lejátszott elemek maguktól eltűnhetnek, és a típusokhoz lejátszó rendelhető (például zene a B-n, jingle az
  A-n). Alapból mindkettő kikapcsolva.
- **Állomásazonosító** (Beállítások → Állomás és rendszer): az állomás neve vagy hívójele az óra mellett, alatta
  ADÁSBAN / ÜRESJÁRAT / ADÁS NINCS; a betűméret és a színek állíthatók. A dátum formátuma (a felület nyelve, a rendszer,
  USA, hosszú angol, ISO) és helye (az óra fölött vagy alatt) a Beállítások → Óra lapon választható. **Indítás a
  rendszerrel**: az Éter a bejelentkezéskor elindul (Windows, Linux, macOS). **Külső hangszerkesztő**: hangtár jobb
  klikk → „Megnyitás külső szerkesztőben” (Audacity, Audition…); ha a fájl megváltozott, a hosszát újraméri.
  **Alacsony lejátszógombok** és **NexGen színséma** (ciánkék lejátszott sorok) a Megjelenés lapon.
- **Pontos időre igazítás**: minden fix idejű elem (például az óra eleji hírek) előtt látszik, mennyi hiányzik vagy
  mennyivel lóg túl a playlist, és a program javítást javasol: beszúrandó számokat, vagy az ütemező által betett számok
  kivételét, illetve jobban illőre cseréjét, hogy a fix elem néhány másodpercen belül érkezzen (kis túllógás inkább
  kiúszik, mint hogy csend legyen). Automata módban ezt magától is elvégzi, legfeljebb 30 perccel előre.
- **Hiányzó fájlok**: a háttérben ellenőrzi a fájlokat; amelyik nem érhető el, az a sorban pirosan látszik jóval az
  adásba kerülése előtt. A teljes hangtár is átnézhető.
- **Adásrögzítés (logger)**: az adás óránkénti MP3 fájlokba kerül, a régieket a beállított idő után törli.
- **Automatikus beszédfelvétel**: külön MP3 fájlokba menti a beszédet, csak amikor áll a lejátszás vagy be van kapcsolva a mikrofon, és csak
  amíg hang van. Az adást vagy egy választott bemenetet (például csak a mikrofont) veszi fel.
- **Adásnapló** CSV-exporttal.
- **Hibanapló:** minden hiba és figyelmeztetés (váratlan kilépés, összeomlás, felület, adatbázis, hang, stream, weboldal,
  SQL szerver, MIDI, …) napi szövegfájlokban a program mappájában (`logs/`); *Súgó → Hibanapló mappája…*.
  **Diagnosztika** (*Beállítások → Diagnosztika*): egy őrszem rögzíti a felület fagyásait a fő szál hívási láncával
  (Windowson memóriaképpel), továbbá a lassú SQL-lekérdezéseket, a hang akadásait és az eszközváltásokat, a késve induló
  elemeket, a memória növekedését és a weboldal lassú válaszait. A *Súgó → Hibajelentés készítése…* egy .zip-et ment a
  naplókkal és egy rendszerösszegzéssel, jelszavak és címek nélkül. Részletek: [docs/diagnostics.md](docs/diagnostics.md)
  (angolul).

| Színsémák és témaszerkesztő | Az automatikus mix előnézete |
|---|---|
| ![Beállítások → Megjelenés: színséma, alapszínek, a lejátszók színei](docs/screenshots/colour-schemes.png) | ![Beállítások → Automatikus mix: két mintaelem átmenetének előnézete](docs/screenshots/automatic-mix-preview.png) |

| MIDI-vezérlés tanuló móddal | Külső SQL szerver |
|---|---|
| ![Beállítások → MIDI: eszköz, utolsó üzenet, műveletek a Tanítás gombokkal](docs/screenshots/midi.png) | ![Beállítások → SQL szerver: kapcsolat, tesztelés, feltöltés és letöltés](docs/screenshots/sql-server.png) |

### Előkészítés

- **Hangtár** SQLite adatbázisban, saját kategóriákkal (egy elem további kategóriákban is lehet, például egy dal a Zenében és az Ünnepiben is), fájlok és egész mappák importálásával,
  elemszerkesztővel (cím, előadó, album, év, kategória, kezdőpont, intro és outro jelölő).
- **Kategóriafa** a hangtár bal oldalán, tetszőleges mélységű alkategóriákkal (THE MIX › 80s › Rock), elemszámokkal, karbantartó szűrőkkel
  és mentett keresésekkel; kattintásra szűr, és az elemek ráhúzhatók.
- **Hangtár-karbantartás**: szűrők darabszámmal (nincs intro, 90 napja nem szólt, sosem szólt, hiányzó fájl, nincs tempó vagy hangnem,
  lehetséges duplikátum…), tömeges műveletek, és a **duplikátumok** összevonása, amely a lejátszási előzményt, a playlistsorokat, a kampányokat
  és a kategóriákat is megtartja.
- **Csend levágása** (elemszerkesztő és tömegesen): a kezdőpont, a jingle-ek outrója és a kilépés oda kerül, ahol a hang végleg a küszöb alá
  esik; külön küszöb a zenének és a jingle-eknek.
- **Automatikus intró-felismerés** (alapból kikapcsolva): beépített énekfelismerő modell keresi meg, hol kezdődik az ének a jelöletlen zenéknél. A gépen
  fut. A javaslat egyenként vagy tömegesen elfogadható, a bizonytalant külön jelzi, a pontossága a saját kézi jelölőidhez mérhető. Leírás:
  [Intro detection](docs/intro-detection.md).
- **Fájlcímkék (ID3, Vorbis, MP4), csak olvasva**: az import az albumot és az évet is átveszi, az elemszerkesztő minden címkét és a borítót
  is mutatja, és sok elem címkéje egyszerre újraolvasható. Az Éter a hangfájlokba sosem ír.
- **Testreszabható gyorsbillentyűk** minden művelethez, ütközésvizsgálattal, exporttal és importtal; a felület nagy része billentyűzetről is
  elérhető (Alt+1/2/3, Ctrl+F, Alt+P, F6).
- **Ütemező** (1920×1080-nál kisebb képernyőn külön ablakban nyílik): órasémák kategóriákból, fix idejű elemekkel, kitöltéssel, jegyzet sorokkal, soronkénti sweeperrel és elemenkénti átmenettel (egymás után, az előző végére, a következő intrójára, kiúsztatás; „a következő szám intrójára” egy elemre vagy egy egész kategóriára, például a sweeperekre is beállítható),
  több heti rács kézi vagy időszak szerinti váltással, előadó- (az „A and B” két előadó) és számismétlési szabályok, automatikus előre generálás folyamatosan, vagy naponta megadott időben a következő 1–7 napra. Az elemeknek energiája (1–5), tempója (a hangból
  becsülve vagy kopogtatva), hangneme és napszakai lehetnek; a szabályok szétválasztják a lassú számokat, korlátozzák
  az energiaugrást és a tempóváltást, és egy séma-hely energiasávot is kérhet. A kitöltés a következő fix pont közelében
  ér véget (az utolsó 1–3 számot együtt választja ki). A **SOFT** fix pontoknak (például reklám :20-kor és :40-kor)
  ablakuk van, a korai és a késői oldala külön állítható (alapból 2–2 perc, szlotonként is; korábban *bármennyivel* is
  indulhat, így a soft pont soha nem vár és nincs előtte csend): ezen belül a program semmit nem tesz be és nem vesz ki,
  a blokk a szóló elem végén indul; a késői oldalon túl csak egy ütemezett zenét hagy ki. A **HARD** fix pont (hírek
  :00-kor, visszaidőzített blokk) előtt a már el sem induló számok előre áthúzva látszanak, és sorra kerülve kimaradnak;
  a belelógó utolsó zene csak akkor marad, ha legalább 70 %-a elszól (állítható), különben a lista egy beleférő eleme,
  töltelék (például instrumentális alap), vagy legfeljebb 20 mp-cel korábban induló hard pont kerül a helyére. A
  reklámot ezek a szabályok nem hagyják ki és nem vágják el: ami a hard pont előtt nem szólna végig, utána kerül adásba.
  Ha a fix pont előtt hiány van, a program úgy cserél vagy tesz be számot, hogy a
  pont előtti szám végigszóljon; **töltelék** (a fix pontnál kiúszó szám) csak akkor jön, ha pontos megoldás nincs. Az óraséma elemeinél megadható, hogy *soha ne* vagy *elsőként* maradjon ki. Az **Auto igazítás** tartós főkapcsolóval
  (playlist fejléce, *Lejátszás* menü, MIDI, böngészős távvezérlő) minden automatikus igazítás kikapcsolható: ilyenkor
  csak jelzi az eltérést. Alapból az üzemmódot követi: Automata módban be, Live Assist és Manuális módban ki. Amit kivett,
  *auto kivette* jelöléssel a helyén marad, amit betett, *auto betette* jelölést kap; kikapcsoláskor az előbbi visszajön, az utóbbi kikerül.
- **Hangnem és harmonikus keverés**: a hangtárban Hangnem oszlop van, Camelot (8A) vagy hagyományos (Am) jelöléssel
  (Beállítások → Elemzés). A hangnem a fájl címkéjéből (TKEY, INITIALKEY), az elemszerkesztőből (kézzel vagy
  *Becslés*), vagy a **háttérelemzésből** jön: ez a legkisebb prioritással végignézi a zenéket, és kitölti a hiányzó
  tempót és hangnemet – folyamatosan, vagy csak egy beállított időablakban (például éjjel); a kézzel vagy címkéből
  kapott értéket nem írja felül. Az ütemező **hangnem-szabálya** (Ütemező → Szabályok) a Camelot-kereket követi:
  *előnyben az illő* esetén illő hangnemű számot választ, ha amúgy is sorra kerülne egy; *csak illő* esetén kötelező, és
  csak akkor lazít, ha egyáltalán nincs illő jelölt. A playlistben minden szám tempója és hangneme látszik, a
  szabályt sértő átmenet figyelmeztető jelet kap, és a *Generálás* után az ütemező kiírja, hány átmenet tartja a tempó-
  és a hangnem-szabályt.
- **Mix editor** (1920×1080-nál kisebb képernyőn külön ablakban nyílik, így mellette látszik az adás): két vagy három egymást követő elem átmenete idővonalon állítható: mix pont, a kimenő elem
  vége, úsztatási görbék, kezdőpont, beúsztatás, intro, voice track (felvétel vagy fájl) és zenehalkítás,
  előhallgatással. Hármas nézetben a harmadik elemet a második eleje elé húzva és elengedve a középső elem
  ráfekszik az átmenetre, saját sávval. Bármelyik sávba kattintva onnan szól az előhallgatás. A nem zenei elemek
  alapból nem halkulnak el: a végükig szólnak a következő elem alatt.
- **Playlist szerkesztő**: kézzel összeállított playlistek mentése kategóriába, és beillesztésük
  a fő playlistbe kinyitható blokként. A *Generált napok* nézet az élő playlistet szerkeszti óránként, mától bármelyik
  napra: minden változás azonnal adásba kerül, és a hiányzó órák is elkészíthetők.

  ![Playlist szerkesztő → Generált napok: a nap órái, az élő playlist és a hangtár](docs/screenshots/generated-days.png)
- **Időzítések**: egy hangtárelem, egy mentett playlist vagy egy kategória véletlen eleme (az ismétlési szabályokkal) a playlistbe (következőként vagy a
  végére), vagy azonnali indítása adásba; egyszer egy adott napon, vagy hetente a kiválasztott napokon.
- **Időnyújtás** (alapból kikapcsolva; Ütemező → Szabályok → Fix időpontok): Automata módban a fix pont előtti utolsó néhány zene
  kicsit gyorsabban vagy lassabban szól, változatlan hangmagassággal (alapból legfeljebb ±3 %), így a pont időben jön, és egy számot
  sem kell elvágni. A tempó a playlistben és a lejátszón is látszik, a már szóló számé nem változik. Jingle, reklám és beszéd soha
  nem nyúlik; elemenként és kategóriánként is tiltható.
- **A tárolt jelszavak titkosítva vannak** (SQL-szerver, stream, távoli elérés, weboldal, webhook): a kulcs külön fájlban van,
  amelyet csak a felhasználó olvashat, Windowson a Windows-felhasználóhoz kötve. A beállítás-mentésbe és a hibajelentésbe
  jelszó nem kerül.
- **Az állomás időzónája és az óraátállítás** (Beállítások → Óra és időzóna): a műsor, a napló és a riportok az állomás saját idejét
  követhetik, minden gépen. Ősszel az ismétlődő óra külön playlistet kap (02:00 A és 02:00 B), a reklám és az időzítés alapból nem
  ismétlődik. Tavasszal a kimaradó óra időzítései 3:00-kor indulnak, a reklámjai a szomszédos órákba kerülnek.

### Távoli szerkesztés

![A távoli szerkesztő: mi szól, az élő playlist és a playout hangtára](docs/screenshots/remote-editor.png)

A playout gép élő playlistje, hangtára, Napló, Produkció, Reklám és Kérések lapja egy másik gépről is használható a hálózaton át: sorrend, törlés,
ráfektetés, a teljes Mix editor, a Playlist szerkesztő, az Ütemező, az Időzítések, a Reklámszerkesztő, az Elemszerkesztő,
hangfelvétel, feltöltés és előhallgatás. A playlistek generálása távolról indítva is a playouton fut. Az automatikus mix
és a playlist beállításai is módosíthatók. Az élő
playlist módosításait a playout hajtja végre azonnal; minden csatlakozott szerkesztő az élő állapotot látja.

1. **A playout gépen**: Eszközök → Beállítások → Hálózat, Távoli szerkesztés rész. Pipáld be az *Engedélyezve*
   lehetőséget, adj meg portot (alapból 7341) és jelszót (legalább 6 karakter), majd *Alkalmazás*. Alatta
   látszanak a gép IP-címei és az ujjlenyomata. A tűzfalon engedélyezd a portot.
2. **A szerkesztő gépen**: Fájl → Távoli szerkesztő (vagy az Éter indítása `--editor` kapcsolóval; Windowson
   az `Eter-szerkeszto.cmd`). Add meg a playout IP-címét, a portot és a jelszót. A megjegyzett állomásoknál a jelszó
   helyett csak egy kulcs tárolódik.

**Mindkét gépen ugyanaz a verzió kell** (0.126.0-tól a régebbi szerkesztő nem tud csatlakozni).

**Hangfájlok**: a kapcsolaton át jönnek a playoutról, közös mappa nem kell. Ami egyszer lejött, a szerkesztő gépen marad (a
helyi tár mérete állítható, alapból 5 GB). Ha van közös mappa, megadható: ilyenkor a fájlok onnan szólnak, és csak az jön a
kapcsolaton át, ami ott nincs meg.

**Jogok**: a Beállítások → Hálózat lapon felhasználónként és az alap jelszóhoz is külön pipálhatók: sorrend, törlés a
playlistből, beszúrás, mix, feltöltés, tartalék playout, a *Hangtár, Produkció* (0.126.0), a *Napló* (0.127.0),
a *Reklám* és a *Kérések* (0.128.0), az *Élő vezérlés* és a *Beállítások* (0.129.0). Ezek az új jogok senkinél nincsenek maguktól bekapcsolva; nélkülük a lapjuk nem látszik. A *Napló* joggal a generált napok (a mai is)
a playlist többi joga nélkül is szerkeszthetők. A felvételhez és az új hanghoz a feltöltés joga is kell.

**Élő vezérlés**: Következő, Kiúsztatás, lejátszónként ▶, kiúsztatás és CUE, üzemmód, cartwall és Megállítás. Az *Élő vezérlés* jog
kell hozzá, és hogy a stúdióban be legyen kapcsolva a *Távoli élő* (az állapotsorban; az Éter indításakor mindig ki van kapcsolva). A
Megállítás 5 mp múlva hajtódik végre, addig a stúdióban visszavonható.

**Playlist-nézetek**: a Vezérlőterem playlistje *Normál*, *Tömör* vagy *Kártya* nézetben látszik; minden szerkesztő gép a sajátját jegyzi meg.

**Ha megszakad a kapcsolat**, az adás a playouton megy tovább. A Produkció, a Napló és a Reklám lapon közben is lehet dolgozni: a módosítások és az
új hangok megvárják az újracsatlakozást (a generált napokhoz és a generáláshoz kapcsolat kell). Ha közben a stúdióban ugyanazt az adatot módosították, a szerkesztő megkérdezi, melyik
változat maradjon.

**Ki mit módosított**: a playout naplót vezet a távoli módosításokról (ki, mikor, honnan, mit): Rendszer lap vagy Beállítások →
Hálózat → *Távoli módosítások…*. Kereshető, és CSV-be menthető. A böngészős távvezérlő parancsai is benne vannak.

**Biztonság**: a kapcsolat titkosított, és a két gép kölcsönösen igazolja, hogy ismeri a jelszót; maga a jelszó nem megy át a
hálózaton. Ha az állomás ujjlenyomata megváltozik, a szerkesztő szól, és nem lép be kérdés nélkül. Interneten át így is VPN-t
(például Tailscale-t) javaslunk; a portot ne nyisd ki az internet felé.

### Tartalék playout

Egy második gép tartalékként állhat készenlétben: Fájl → Újraindítás tartalék playoutként (vagy az Éter indítása
`--backup` kapcsolóval; Windowson `Eter-tartalek.cmd`), majd add meg a fő playout címét, egy *tartalék playout* joggal
rendelkező felhasználót (vagy az alap jelszót), és ha kell, hogy hol van a közös hangfájlmappa a két gépen. A tartalék
másolatot tart a fő gép teljes adatbázisáról, átveszi a programbeállításait, kérésre a hangfájlokat is átmásolja magára, és követi, mi szól. Ha a fő gép adás közben nem válaszol, a tartalék a
beállított idő (alapból 10 másodperc) után átveszi az adást, vagy beállítástól függően csak az *Átvétel most* gombra. A
szóló elemet onnan folytatja, ahol tartana. Ha a fő gép újra elérhető, a *Visszaadás a fő playoutnak* ugyanott adja
vissza neki az adást. A fő gép szabályos leállítása soha nem indít átvételt.

A hangfájlok vagy egy közös mappából szólnak, vagy a tartalék saját másolatából (*Hangfájlok másolata a tartalék
gépre*). Ha a két gép közti hálózat szakad meg, de mindkettő
fut, mindkettő adásba kerülhet: a tartalék a lefagyó vagy áramszünet miatt leálló fő gépre való.

### Egyéb

- Angol, német, holland, francia, brazil portugál és magyar felület (Beállítások → Nyelv); a böngészős távvezérlő és a telefonos mikrofon oldala a
  böngésző nyelvét követi (magyar, angol, német, holland, francia).
- **Parancskereső** (Ctrl+K): szám keresése és felvétele, cartwall gomb lejátszása, lap megnyitása vagy bármelyik menüpont egyetlen mezőből.
- **Visszavonás és ismétlés a playlistben** (Ctrl+Z, Ctrl+Shift+Z), és több sor kijelölése (Ctrl/Shift + kattintás).
- **Mentetlen munka**: kilépés előtt rákérdez, ha a szerkesztett playlist vagy a mixdown nincs elmentve.
- **Beállítások exportálása és importálása** (*Eszközök* menü): elrendezések, hangeszközök, MIDI, webhookok és kapcsolatok fájlba, például új géphez.
- **Adatbázis exportálása és importálása** (Beállítások → Adatbázis): a teljes adatbázis (hangtár, playlistek,
  ütemező, mixek, cartwall, beállítások – a hangfájlok nélkül) konzisztens másolata mentéshez vagy másik gépre
  költöztetéshez. Az import ellenőrzi a fájlt, előbb biztonsági mentést készít a mostaniról, majd az importálttal
  indítja újra az Étert.
- Egy adatbázissal egyszerre csak egy példány futhat: a második ugyanazt a playlistet játszaná egyszerre.

| Mix editor ráfektetett elemmel | Ütemező |
|---|---|
| ![Mix editor](docs/screenshots/mix-editor.png) | ![Ütemező](docs/screenshots/scheduler.png) |

![Elemszerkesztő](docs/screenshots/item-editor.png)

## Telepítés

Legkisebb rendszerek egy pillantásra: **Linux** x86-64, glibc 2.39+ (Ubuntu 24.04 és újabb), **Windows** 10 vagy 11
(64 bites), **macOS** 14 vagy újabb (Apple Silicon, vagy 2018-as, illetve újabb Intel Mac); a külön SQL szerverhez
(nem kötelező) **MariaDB 10.5+** vagy **MySQL 8.0.13+** kell. Minden rendszer részletei:
[docs/SYSTEM-REQUIREMENTS.md](docs/SYSTEM-REQUIREMENTS.md) (angolul).

### Linux

Töltsd le a legfrissebb `Eter-…-x86_64.AppImage` fájlt a Releases oldalról, majd:

    chmod +x Eter-*-x86_64.AppImage
    ./Eter-*-x86_64.AppImage

64 bites Linux kell hozzá glibc 2.39-cel vagy újabbal (Ubuntu 24.04 és későbbi, illetve hasonló
disztribúciók), a hanghoz PipeWire, PulseAudio, ALSA vagy JACK. A hangtár helye
`~/.local/share/eter/library.sqlite`, a beállításoké `~/.config/Eter/Eter.conf`.

### Windows

Töltsd le az `Eter-…-win64.zip` fájlt a Releases oldalról, csomagold ki bárhová, és indítsd el az
`eter.exe`-t (64 bites Windows 10 vagy 11); az `Eter-szerkeszto.cmd` a távoli szerkesztőt, az `Eter-tartalek.cmd` a tartalék playoutot indítja. A program
nincs digitálisan aláírva, ezért az első indításkor a Windows „ismeretlen kiadó” figyelmeztetést adhat. A hang
WASAPI-n megy. A hangtár helye `%LOCALAPPDATA%\eter\library.sqlite`, a beállítások a rendszerleíró
adatbázisban vannak (`HKEY_CURRENT_USER\Software\Eter`).

A windowsos változat jóval kevesebb tesztelést kapott, mint a linuxos.

### macOS (Apple Silicon és Intel)

Töltsd le az `Eter-…-macos-arm64.dmg` (M1/M2/M3/M4 Mac) vagy az `Eter-…-macos-x86_64.dmg` (Intel Mac) fájlt a Releases
oldalról, nyisd meg, és húzd az `Eter.app`-ot az Alkalmazások mappába (macOS 14 vagy újabb; Intelen ez a 2018-as vagy
újabb Mac). A program nincs Apple fejlesztői tanúsítvánnyal
aláírva, ezért az első indításkor a macOS nem engedi megnyitni: jobb klikk az `Eter.app`-on → Megnyitás → Megnyitás
(vagy Rendszerbeállítások → Adatvédelem és biztonság → Megnyitás mégis); a lemezkép `Olvass el` fájlja részletesen
leírja. A távoli szerkesztő: Fájl → Távoli szerkesztő, vagy `/Applications/Eter.app/Contents/MacOS/eter --editor`. A
hangtár helye `~/Library/Application Support/eter/library.sqlite`, a napló `~/Library/Logs/Eter`. A MIDI vezérlés
macOS-en egyelőre nem érhető el. A macOS-es változat új, és ez kapta a legkevesebb tesztelést.

### Mindkettő

A hangfájlokat a program nem másolja és nem módosítja, a hangtár csak hivatkozik rájuk. A korábbi verziók
adatbázisát az első indításkor automatikusan frissíti. Az adatbázis mentéséhez vagy másik gépre költöztetéséhez
a Beállítások → Adatbázis (exportálás, importálás) való.

A Beállítások → Általános és hang lapon mindegyik lejátszóhoz (A, B, C), az előhallgatáshoz és a cartwallhoz külön
hangkártya választható; a Beállítások → Most szól lapon a címfájl és az Icecast-frissítés állítható be.

Hasznos kapcsolók: `--editor` (távoli szerkesztő), `--backup` (tartalék playout), `--backend NÉV` (Linuxon `pulseaudio`, `alsa`, `jack`;
Windowson `wasapi`, `dsound`), `--db FÁJL` (másik adatbázis), `--selftest FÁJL` (a hangmotor ellenőrzése egy
hangfájllal), `--help`.

## Fordítás forrásból

### Linux

Ubuntu 24.04-en vagy újabbon:

    sudo apt install build-essential cmake ninja-build nasm git curl \
        qt6-base-dev libqt6sql6-sqlite qt6-wayland libgl1-mesa-dev libmp3lame-dev libvorbis-dev libsodium-dev
    scripts/build_ffmpeg.sh      # kis, statikus FFmpeg csak hangdekóderekkel, a third_party/ffmpeg alá
    cmake -S . -B build/release -G Ninja
    cmake --build build/release
    build/release/eter

AppImage készítése (első alkalommal letölti a linuxdeploy eszközt):

    scripts/build_appimage.sh    # eredmény: build/Eter-<verzió>-x86_64.AppImage

### Windows

[MSYS2](https://www.msys2.org/) **UCRT64** parancssorban:

    pacman -S --needed git make diffutils zip mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake \
        mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-nasm mingw-w64-ucrt-x86_64-qt6-base \
        mingw-w64-ucrt-x86_64-lame mingw-w64-ucrt-x86_64-libvorbis mingw-w64-ucrt-x86_64-libsodium
    scripts/build_ffmpeg.sh
    scripts/build_windows.sh     # eredmény: build/Eter-<verzió>-win64.zip

VS Code-ból: telepítsd az MSYS2-t az alapértelmezett helyére (`C:\msys64`), nyisd meg a projekt
mappáját, majd Terminal → Run Task…, és futtasd sorban az „Éter: 1 … 4” nevű feladatokat (az első
kettőt csak egyszer kell). Utána a Ctrl+Shift+B újraépíti a csomagot. A projekt olyan útvonalon
legyen, amelyben nincs szóköz és ékezetes betű, például `C:\eter`.

### macOS (Apple Silicon és Intel)

[Homebrew](https://brew.sh/)-val:

    brew install cmake ninja qt lame libvorbis libogg mpg123 libsodium nasm
    sh scripts/build_ffmpeg.sh
    sh scripts/build_macos.sh    # eredmény: build/Eter-<verzió>-macos-<arm64|x86_64>.dmg

A szkript arra az architektúrára fordít, amelyiken fut (a `nasm` csak Intelen kell).

### Kiadások

Ha egy `v0.29.3` formájú címkét (tag) töltesz fel, a `.github/workflows/build.yml` munkafolyamat
megépíti az AppImage-et, a windowsos zipet és a macOS-es lemezképet, és egy kiadáshoz (release) csatolja őket.

### Weboldal

A program weboldala ([eter.co.hu](https://eter.co.hu), angolul) a `site/` mappából
készül: minden `main` ágra feltöltés után a `.github/workflows/pages.yml` munkafolyamat építi és teszi közzé. Benne
a funkciók összefoglalója, a `docs/screenshots` képei, és a `CHANGELOG.md` legújabb része („What's new”). A letöltő
gombok a böngészőben kérdezik le a legutóbbi kiadás fájljait, így új kiadásnál az oldalon nem kell változtatni.
Egyszeri beállítás a GitHubon: *Settings → Pages → Build and deployment → Source: GitHub Actions*. Helyi előnézet:
`python3 scripts/build_site.py`, utána a `build/site/index.html` megnyitása.

## A forrás felépítése

- `src/audio` – dekóder (FFmpeg → 48 kHz sztereó), források (dekódoló szál és gyűrűpuffer),
  hangmotor (miniaudio: kimenetek, útválasztás, keverés, felvétel)
- `src/ui` – főablak, lejátszók, hangtár, ütemező, mix editor és mini mix editor, playlist szerkesztő,
  cartwall, időzítések, távoli szerkesztő
- `src/net` – a távoli szerkesztés protokollja (titkosított, HMAC-belépés), szerver és kliens, a táblák kétirányú másolata, a hang letöltése; a weboldal-szinkron
- `wordpress/eter-radio` – a WordPress-bővítmény (csomagolás: `scripts/build_wp_plugin.sh`)
- `web/eter-web` – az univerzális webes modul (csomagolás: `scripts/build_web_module.sh`)
- `src/core` – hiányzó fájlok ellenőrzése, „most szól” kiírás (címfájl, Icecast-frissítés)
- `src/db` – SQLite réteg és adatbázis-frissítések; `schema.sql` – az adatbázis sémája
- `src/sched` – playlist-generálás
- `packaging` – asztali bejegyzés, windowsos erőforrások, az AppImage-ben használt libproxy-helyettesítő
- `i18n/en.json`, `i18n/de.json`, `i18n/nl.json`, `i18n/pt.json`, `i18n/fr.json` – a felület angol, német, holland, brazil portugál és francia szövegei

A forrás megjegyzései magyarul vannak. Az egyes verziók változásai: [CHANGELOG.md](CHANGELOG.md); a 0.18 óta érkezett újdonságok angol nyelvű
összefoglalója: [docs/whats-new-since-0.18.md](docs/whats-new-since-0.18.md).

## Fordítások

A felület szövegei a forrásban magyarul vannak, `TR("magyar szöveg")` alakban; az angol
megfelelőjük az `i18n/en.json`, a német az `i18n/de.json`, a holland az `i18n/nl.json` fájlban van (ami a német
vagy a holland fájlból hiányzik, az angolul jelenik meg). Módosítás után `python3 scripts/gen_i18n.py` generálja újra a
táblákat.

## Készítők

Tervezte és irányította: laczfy001. A kódot Claude, az Anthropic MI-asszisztense írta.

## Licenc

Az Éter szabad szoftver, a [GNU General Public License 3.0 vagy újabb](LICENSE) feltételei
szerint. A felhasznált könyvtárak és licenceik: [THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).
