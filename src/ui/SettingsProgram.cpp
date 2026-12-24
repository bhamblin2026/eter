#include "SettingsProgram.h"
#include "MixPreview.h"
#include "Widgets.h"
#include "core/SmartMixConfig.h"
#include "db/Database.h"
#include "i18n.h"

#include <memory>

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

void buildMixSettings(QWidget *self, QVBoxLayout *root, const ProgramSettings &host)
{
    Database *db = host.db;
    auto caption = [&](const QString &t) {
        auto *c = new QLabel(t);
        c->setObjectName("caption");
        root->addWidget(c);
    };
    auto note = [&](const QString &t) {
        auto *l = new QLabel(t);
        l->setObjectName("small");
        l->setWordWrap(true);
        root->addWidget(l);
    };
    auto *form = new QFormLayout;
    auto dbSpin = [](double v, double lo, double hi, const QString &suffix, int decimals = 0) {
        auto *s = new QDoubleSpinBox;
        s->setRange(lo, hi);
        s->setDecimals(decimals);
        s->setSingleStep(decimals ? 0.5 : 1);
        s->setSuffix(suffix);
        s->setValue(v);
        return s;
    };
    // Sablonok: az automatikus mix beállításainak elmentett változatai, a hangtár kategóriáihoz rendelhetők.
    caption(TR("SABLON"));
    note(TR("A lenti beállítások sablonként is elmenthetők, és a sablon a hangtár kategóriáihoz rendelhető (Hangtár → "
            "Kategóriák…). Az ilyen kategóriájú elem utáni átmenetet a sablonja szerint keveri a program (a bejövő elem "
            "kezdőpontjának küszöbét a bejövő elem sablonja szerint); sablon nélkül az alapbeállítás érvényes. Itt "
            "választhatod ki, melyiket szerkeszted: az „Alkalmazás” abba ment."));
    auto *tplRow = new QHBoxLayout;
    tplRow->setSpacing(6);
    auto *tplSel = new QComboBox;
    tplSel->setObjectName("mixTemplate");
    tplSel->setMinimumWidth(240);
    auto *tplNew = new QPushButton(TR("Mentés új sablonként…"));
    tplNew->setObjectName("mixTemplateNew");
    auto *tplRename = new QPushButton(TR("Átnevezés…"));
    auto *tplDelete = new QPushButton(TR("Törlés"));
    tplDelete->setProperty("danger", true);
    tplRow->addWidget(tplSel, 1);
    tplRow->addWidget(tplNew);
    tplRow->addWidget(tplRename);
    tplRow->addWidget(tplDelete);
    root->addLayout(tplRow);
    auto *tplCats = new QLabel;
    tplCats->setObjectName("small");
    tplCats->setWordWrap(true);
    root->addWidget(tplCats);

    // Előnézet: két mintaelem átmenete a lapon éppen beállított értékekkel (az „Alkalmazás” előtt is).
    caption(TR("ELŐNÉZET"));
    auto *pvRow = new QHBoxLayout;
    pvRow->setSpacing(8);
    auto *pvLabel = new QLabel(TR("Példa átmenet"));
    auto *pvScenario = new QComboBox;
    pvScenario->setObjectName("mixPreviewScenario");
    pvScenario->addItems(MixPreview::scenarioNames());
    pvRow->addWidget(pvLabel);
    pvRow->addWidget(pvScenario, 1);
    root->addLayout(pvRow);
    auto *preview = new MixPreview;
    root->addWidget(preview);
    auto *pvSummary = new QLabel;
    pvSummary->setObjectName("mixPreviewSummary");
    pvSummary->setWordWrap(true);
    pvSummary->setTextInteractionFlags(Qt::TextSelectableByMouse);
    root->addWidget(pvSummary);
    QObject::connect(preview, &MixPreview::summaryChanged, pvSummary, &QLabel::setText);
    QObject::connect(pvScenario, &QComboBox::currentIndexChanged, preview, &MixPreview::setScenario);

    caption(TR("OKOS MIX"));
    note(TR("Két zene között (automatikus mix módban) a program megnézi a kimenő szám végét és a következő elejét: "
            "lassan elhalkuló végnél korábban keveri rá a következőt, hirtelen végnél szorosan illeszti; lágy, felfutó "
            "intrónál hosszabb a ráúsztatás, erős kezdésnél rövid. A Mix editorban (automatikus mix módban) a "
            "kiválasztott átmenetnél kiírja, mit tervezett."));
    const eter::SmartMixSettings cur = loadSmartMix(db);
    auto *smartOn = new QCheckBox(TR("Okos mix bekapcsolva"));
    smartOn->setObjectName("smartMixOn");
    smartOn->setChecked(cur.enabled);
    root->addWidget(smartOn);
    auto *endDepth = dbSpin(cur.endDepthDb, 6, 50, TR(" dB"));
    endDepth->setToolTip(TR("A szám hallható vége ott van, ahol a jel ennyivel a szám átlagos szintje alá esik"));
    auto *fadeDepth = dbSpin(cur.fadeDepthDb, 2, 30, TR(" dB"));
    fadeDepth->setToolTip(TR("Lecsengő végnél: a következő szám akkor indul, amikor a kimenő ennyit halkult (nagyobb érték: később)"));
    auto *introMax = dbSpin(cur.introMaxMs / 1000.0, 0, 30, TR(" mp"), 1);
    introMax->setToolTip(TR("Lágy, felfutó intrónál a következő szám legfeljebb ennyivel indul a kimenő vége előtt"));
    auto *tight = dbSpin(cur.tightMs / 1000.0, 0, 3, TR(" mp"), 2);
    tight->setSingleStep(0.05);
    tight->setToolTip(TR("Hirtelen véget érő szám és erős kezdés: ennyi az átfedés (0: pontosan a vége után)"));
    auto *maxOverlap = dbSpin(cur.maxOverlapMs / 1000.0, 0, 30, TR(" mp"), 1);
    maxOverlap->setToolTip(TR("Semmilyen esetben nem szól tovább együtt a két szám"));
    form->addRow(TR("Hallható vég: a szám szintje alatt"), endDepth);
    form->addRow(TR("Lecsengő végnél a következő indul, ha a kimenő ennyit halkult"), fadeDepth);
    form->addRow(TR("Lágy intrónál legfeljebb ennyivel korábban indul"), introMax);
    form->addRow(TR("Hirtelen vég, erős kezdés: átfedés"), tight);
    form->addRow(TR("Leghosszabb átfedés"), maxOverlap);
    root->addLayout(form);

    caption(TR("TEMPÓ ÉS HANGNEM"));
    auto *flowOn = new QCheckBox(TR("Tempó és hangnem figyelése"));
    flowOn->setChecked(cur.flowAware);
    root->addWidget(flowOn);
    note(TR("Ha a két szám tempója eltér, vagy a hangnemük nem illik össze (Camelot-kerék), az átfedés rövidebb, és a "
            "kimenő szám az átfedés alatt végig halkul – így nem csúszik szét az ütem, és nem szól össze két nem illő "
            "hangnem. A fél- és a dupla tempó egyezőnek számít. Ismeretlen tempó vagy hangnem nem korlátoz."));
    auto *form2 = new QFormLayout;
    auto *tempoTol = dbSpin(cur.tempoTolPct, 0, 50, TR(" %"));
    auto *clash = dbSpin(cur.clashOverlapMs / 1000.0, 0, 30, TR(" mp"), 1);
    form2->addRow(TR("Egyezőnek számító tempóeltérés"), tempoTol);
    form2->addRow(TR("Ütköző tempónál vagy hangnemnél az átfedés legfeljebb"), clash);
    root->addLayout(form2);

    caption(TR("MINDEN ELEM, REJTETT SZÁM, CSENDVÉDELEM"));
    note(TR("Automatikus mix módban a jingle, reklám, hírek és voice track átmeneteit is a program kezelheti: levágja a "
            "csendet a kimenő elem végéről és a következő elejéről, és szorosan egymás után indítja őket (átúsztatás "
            "nélkül). A rejtett szám (a dal után hosszú csend, majd még valami) a csendnél véget ér. A csendvédelem "
            "akkor is továbblép, ha bármi más miatt hosszabb ideig nem szól semmi."));
    auto *allItems = new QCheckBox(TR("Automatikus mix a nem zenei elemeknél is (jingle, reklám, hírek, voice track)"));
    allItems->setObjectName("smartAllItems");
    allItems->setChecked(cur.allItems);
    root->addWidget(allItems);
    auto *savedWins = new QCheckBox(TR("A Mix editorban mentett átmenet és az elem saját mix pontja ilyenkor is érvényes"));
    savedWins->setObjectName("smartSavedWins");
    savedWins->setChecked(cur.savedWins);
    savedWins->setToolTip(TR("Kikapcsolva automatikus mix módban minden átmenetet a program kever; a mentett voice track akkor is marad"));
    root->addWidget(savedWins);
    auto *hidden = new QCheckBox(TR("Rejtett szám felismerése"));
    hidden->setObjectName("smartHidden");
    hidden->setChecked(cur.hiddenTrack);
    root->addWidget(hidden);
    auto *deadOn = new QCheckBox(TR("Csendvédelem: ha a szóló elem hosszabb ideig néma, induljon a következő"));
    deadOn->setObjectName("deadAirOn");
    deadOn->setChecked(deadAirGuard(db));
    root->addWidget(deadOn);
    auto *form4 = new QFormLayout;
    auto *gap = dbSpin(cur.segueGapMs / 1000.0, 0, 3, TR(" mp"), 2);
    gap->setSingleStep(0.05);
    gap->setToolTip(TR("Nem zenei elemnél ekkora szünet van az egyik hallható vége és a következő eleje között (0: azonnal)"));
    auto *hiddenSil = dbSpin(cur.hiddenSilenceMs / 1000.0, 1, 30, TR(" mp"), 1);
    hiddenSil->setToolTip(TR("Ilyen hosszú csend után a szám második felében a szám véget ér, ha utána még jön valami"));
    auto *deadSec = dbSpin(deadAirMs(db) / 1000.0, 1, 30, TR(" mp"), 1);
    deadSec->setToolTip(TR("Automata módban, ha a szóló elem második felében ennyi ideig −50 dB alatt van a jel"));
    form4->addRow(TR("Szünet nem zenei elemnél"), gap);
    form4->addRow(TR("Rejtett szám előtti csend legalább"), hiddenSil);
    form4->addRow(TR("Csendvédelem ennyi néma idő után"), deadSec);
    root->addLayout(form4);
    auto syncEnabled = [=] {
        gap->setEnabled(allItems->isChecked());
        savedWins->setEnabled(allItems->isChecked());
        hiddenSil->setEnabled(hidden->isChecked());
        deadSec->setEnabled(deadOn->isChecked());
    };
    syncEnabled();
    for (QCheckBox *c : {allItems, hidden, deadOn}) QObject::connect(c, &QCheckBox::toggled, self, syncEnabled);

    caption(TR("EGYSZERŰ MÓD"));
    note(TR("Ha az okos mix ki van kapcsolva (vagy a kimenő szám elemzése még nem készült el): a mix pont az utolsó "
            "hely, ahol a jel még a küszöb fölött van, és a kimenő szám onnan úszik ki. A bejövő szám ott indul, ahol "
            "a jel először a kezdőpont küszöbe fölé ér (a mentett kezdőpont ezt felülírja)."));
    auto *form3 = new QFormLayout;
    auto *thr = dbSpin(db->setting("auto_mix_threshold_db", "-24").toDouble(), -60, -3, TR(" dB"));
    auto *cueThr = dbSpin(db->setting("auto_cue_threshold_db", "-45").toDouble(), -80, -10, TR(" dB"));
    cueThr->setObjectName("autoCueThreshold");
    auto *defFade = dbSpin(db->setting("default_fade_out_ms", "2500").toDouble() / 1000.0, 0.1, 15, TR(" mp"), 1);
    form3->addRow(TR("Mix pont küszöbe"), thr);
    form3->addRow(TR("Kezdőpont küszöbe"), cueThr);
    auto *trimLead = new QCheckBox(TR("Az eleji csend levágása minden elemnél"));
    trimLead->setObjectName("autoTrimLead");
    trimLead->setToolTip(TR("Ha az elemnek nincs megadott kezdőpontja, a lejátszás ott indul, ahol a jel először a "
                            "kezdőpont küszöbe fölé ér: zenénél, jinglénél, fix időpontban vagy kézzel indítva is. "
                            "(Ha szinte az egész fájl csend, nem vág.)"));
    trimLead->setChecked(db->setting("auto_trim_lead", "1") == QLatin1String("1"));
    QObject::connect(trimLead, &QCheckBox::toggled, self, [db](bool on) { db->setSetting("auto_trim_lead", on ? "1" : "0"); });
    form3->addRow(QString(), trimLead);
    // Cue out küszöb: a „Csend levágása” a végpontot is kiszámolja (zenére és nem zenére külön küszöb); azonnal mentődik.
    auto *outMusic = dbSpin(db->setting("cue_out_music_db", "-50").toDouble(), -90, -20, TR(" dB"));
    outMusic->setObjectName("cueOutMusic");
    outMusic->setToolTip(TR("A zene végén ennél halkabb szakasz kerül a cue out mögé. A fájl végén végleg a küszöb alá esik a hang."));
    auto *outJingle = dbSpin(db->setting("cue_out_jingle_db", "-40").toDouble(), -90, -20, TR(" dB"));
    outJingle->setObjectName("cueOutJingle");
    outJingle->setToolTip(TR("Ugyanez a jingle-re, hangsávra és más nem zenei elemre."));
    auto *outTail = dbSpin(db->setting("cue_out_tail_ms", "300").toDouble() / 1000.0, 0, 5, TR(" mp"), 1);
    outTail->setObjectName("cueOutTail");
    outTail->setToolTip(TR("A küszöb alá esés után ennyi halk lecsengés még megmarad a cue out előtt (0: éles vágás)."));
    auto *outTrim = new QCheckBox(TR("A Csend levágása a cue outot is beállítja (ahol még nincs megadva)"));
    outTrim->setObjectName("cueOutTrim");
    outTrim->setChecked(db->setting("cue_out_trim", "1") == QLatin1String("1"));
    auto *outImport = new QCheckBox(TR("A háttérelemzés is beállítja a cue outot a zenéknél (ahol még nincs megadva)"));
    outImport->setObjectName("cueOutImport");
    outImport->setChecked(db->setting("cue_out_import", "0") == QLatin1String("1"));
    QObject::connect(outMusic, &QDoubleSpinBox::valueChanged, self, [db](double v) { db->setSetting("cue_out_music_db", QString::number(v)); });
    QObject::connect(outJingle, &QDoubleSpinBox::valueChanged, self, [db](double v) { db->setSetting("cue_out_jingle_db", QString::number(v)); });
    QObject::connect(outTail, &QDoubleSpinBox::valueChanged, self, [db](double v) { db->setSetting("cue_out_tail_ms", QString::number(qRound(v * 1000))); });
    QObject::connect(outTrim, &QCheckBox::toggled, self, [db](bool on) { db->setSetting("cue_out_trim", on ? "1" : "0"); });
    QObject::connect(outImport, &QCheckBox::toggled, self, [db](bool on) { db->setSetting("cue_out_import", on ? "1" : "0"); });
    form3->addRow(TR("Cue out küszöb – zene"), outMusic);
    form3->addRow(TR("Cue out küszöb – jingle és más nem zenei elem"), outJingle);
    form3->addRow(TR("Lecsengés a küszöb után"), outTail);
    form3->addRow(QString(), outTrim);
    form3->addRow(QString(), outImport);
    form3->addRow(TR("Alapértelmezett kiúsztatás"), defFade);
    root->addLayout(form3);

    auto *row = new QHBoxLayout;
    auto *apply = new QPushButton(TR("Alkalmazás"));
    apply->setObjectName("smartMixApply");
    auto *defaults = new QPushButton(TR("Alapértékek"));
    row->addWidget(apply);
    row->addWidget(defaults);
    row->addStretch(1);
    root->addLayout(row);
    root->addStretch(1);
    QObject::connect(defaults, &QPushButton::clicked, self, [=] {
        const eter::SmartMixSettings d;
        smartOn->setChecked(d.enabled);
        endDepth->setValue(d.endDepthDb);
        fadeDepth->setValue(d.fadeDepthDb);
        introMax->setValue(d.introMaxMs / 1000.0);
        tight->setValue(d.tightMs / 1000.0);
        maxOverlap->setValue(d.maxOverlapMs / 1000.0);
        flowOn->setChecked(d.flowAware);
        tempoTol->setValue(d.tempoTolPct);
        clash->setValue(d.clashOverlapMs / 1000.0);
        thr->setValue(-24);
        cueThr->setValue(-45);
        outMusic->setValue(-50);
        outJingle->setValue(-40);
        outTail->setValue(0.3);
        outTrim->setChecked(true);
        outImport->setChecked(false);
        defFade->setValue(2.5);
        allItems->setChecked(d.allItems);
        savedWins->setChecked(d.savedWins);
        hidden->setChecked(d.hiddenTrack);
        deadOn->setChecked(true);
        gap->setValue(d.segueGapMs / 1000.0);
        hiddenSil->setValue(d.hiddenSilenceMs / 1000.0);
        deadSec->setValue(3.0);
    });
    // A sablonba kerülő értékek az űrlapról (a csendvédelem minden elemre közös, az csak az alapbeállításban van).
    auto collect = [=] {
        auto ms = [](QDoubleSpinBox *s) { return QString::number(qRound(s->value() * 1000)); };
        QJsonObject v{{"smart_mix", smartOn->isChecked() ? "1" : "0"},
                      {"smart_end_depth_db", QString::number(endDepth->value())},
                      {"smart_fade_depth_db", QString::number(fadeDepth->value())},
                      {"smart_intro_max_ms", ms(introMax)},
                      {"smart_tight_ms", ms(tight)},
                      {"smart_max_overlap_ms", ms(maxOverlap)},
                      {"smart_flow", flowOn->isChecked() ? "1" : "0"},
                      {"smart_tempo_tol_pct", QString::number(qRound(tempoTol->value()))},
                      {"smart_clash_overlap_ms", ms(clash)},
                      {"auto_mix_threshold_db", QString::number(thr->value())},
                      {"auto_cue_threshold_db", QString::number(cueThr->value())},
                      {"default_fade_out_ms", ms(defFade)},
                      {"smart_all_items", allItems->isChecked() ? "1" : "0"},
                      {"smart_saved_wins", savedWins->isChecked() ? "1" : "0"},
                      {"smart_hidden_track", hidden->isChecked() ? "1" : "0"},
                      {"smart_segue_gap_ms", ms(gap)},
                      {"smart_hidden_silence_ms", ms(hiddenSil)}};
        return v;
    };
    // Az előnézet a lap aktuális értékeivel (minden változtatásra).
    auto updatePreview = [=] {
        const QJsonObject v = collect();
        preview->setValues(loadSmartMix(db, &v), thr->value(), cueThr->value(), qRound(defFade->value() * 1000));
    };
    for (QDoubleSpinBox *sp : {endDepth, fadeDepth, introMax, tight, maxOverlap, tempoTol, clash, thr, cueThr, defFade, gap, hiddenSil})
        QObject::connect(sp, &QDoubleSpinBox::valueChanged, self, updatePreview);
    for (QCheckBox *c : {smartOn, flowOn, allItems, hidden}) QObject::connect(c, &QCheckBox::toggled, self, updatePreview);
    updatePreview();
    // Az űrlap kitöltése egy sablon (vagy az alapbeállítás) értékeivel.
    auto fill = [=](const QJsonObject *tpl) {
        const MixValues v{db, tpl};
        const eter::SmartMixSettings c = loadSmartMix(db, tpl);
        smartOn->setChecked(c.enabled);
        endDepth->setValue(c.endDepthDb);
        fadeDepth->setValue(c.fadeDepthDb);
        introMax->setValue(c.introMaxMs / 1000.0);
        tight->setValue(c.tightMs / 1000.0);
        maxOverlap->setValue(c.maxOverlapMs / 1000.0);
        flowOn->setChecked(c.flowAware);
        tempoTol->setValue(c.tempoTolPct);
        clash->setValue(c.clashOverlapMs / 1000.0);
        allItems->setChecked(c.allItems);
        savedWins->setChecked(c.savedWins);
        hidden->setChecked(c.hiddenTrack);
        gap->setValue(c.segueGapMs / 1000.0);
        hiddenSil->setValue(c.hiddenSilenceMs / 1000.0);
        thr->setValue(v.get("auto_mix_threshold_db", "-24").toDouble());
        cueThr->setValue(v.get("auto_cue_threshold_db", "-45").toDouble());
        defFade->setValue(v.get("default_fade_out_ms", "2500").toDouble() / 1000.0);
    };
    // A sablonválasztó: 0 = alapbeállítás; mellette, mely kategóriák használják.
    auto refreshTemplates = [=](int select) {
        const QVector<MixTemplate> list = loadMixTemplates(db);
        QSignalBlocker b(tplSel);
        tplSel->clear();
        tplSel->addItem(TR("Alapbeállítás (minden kategória, amelyhez nincs sablon)"), 0);
        for (const MixTemplate &t : list) tplSel->addItem(t.name, t.id);
        tplSel->setCurrentIndex(std::max(0, tplSel->findData(select)));
        const int id = tplSel->currentData().toInt();
        QStringList cats;
        for (const Category &c : db->categories())
            if (categoryOwnMixTemplate(db, c.id) == id && id > 0) cats << c.label();
        tplCats->setText(id == 0 ? QString()
                         : cats.isEmpty() ? TR("Ehhez a sablonhoz még nincs kategória rendelve (Hangtár → Kategóriák…).")
                                          : TR("Ezek a kategóriák használják: %1").arg(cats.join(QStringLiteral(", "))));
        tplCats->setVisible(id != 0);
        tplRename->setEnabled(id != 0);
        tplDelete->setEnabled(id != 0);
        deadOn->setEnabled(id == 0);
        deadSec->setEnabled(id == 0 && deadOn->isChecked());
        deadOn->setToolTip(id == 0 ? QString() : TR("A csendvédelem minden elemre közös: az alapbeállításban állítható"));
    };
    auto templateValues = [db](int id) {
        for (const MixTemplate &t : loadMixTemplates(db))
            if (t.id == id) return t.values;
        return QJsonObject();
    };
    // Csak az kerül az adatbázisba, amit itt átírtak: a többi közben máshol (stúdió, másik szerkesztő) is módosulhatott.
    auto baseValues = [=] {
        QJsonObject v = collect();
        v.insert("dead_air_guard", deadOn->isChecked() ? "1" : "0");
        v.insert("dead_air_ms", QString::number(qRound(deadSec->value() * 1000)));
        return v;
    };
    auto shown = std::make_shared<QJsonObject>(baseValues());
    refreshTemplates(0);
    QObject::connect(tplSel, &QComboBox::activated, self, [=] {
        const int id = tplSel->currentData().toInt();
        const QJsonObject vals = templateValues(id);
        fill(id ? &vals : nullptr);
        if (!id) *shown = baseValues();
        refreshTemplates(id);
    });
    QObject::connect(tplNew, &QPushButton::clicked, self, [=] {
        bool ok = false;
        QString name = qEnvironmentVariable("ETER_TEMPLATE_NAME");
        if (name.isEmpty())
            name = QInputDialog::getText(self, TR("Mix sablon"), TR("A sablon neve (például Dance, Ballada, Rock):"),
                                         QLineEdit::Normal, QString(), &ok).trimmed();
        if (name.isEmpty()) return;
        QVector<MixTemplate> list = loadMixTemplates(db);
        MixTemplate t;
        for (const MixTemplate &x : list) t.id = std::max(t.id, x.id);
        ++t.id;
        t.name = name;
        t.values = collect();
        list.push_back(t);
        saveMixTemplates(db, list);
        refreshTemplates(t.id);
        host.changed();
    });
    QObject::connect(tplRename, &QPushButton::clicked, self, [=] {
        const int id = tplSel->currentData().toInt();
        if (!id) return;
        bool ok = false;
        const QString name = QInputDialog::getText(self, TR("Mix sablon"), TR("A sablon új neve:"), QLineEdit::Normal,
                                                   tplSel->currentText(), &ok).trimmed();
        if (!ok || name.isEmpty()) return;
        QVector<MixTemplate> list = loadMixTemplates(db);
        for (MixTemplate &t : list)
            if (t.id == id) t.name = name;
        saveMixTemplates(db, list);
        refreshTemplates(id);
    });
    QObject::connect(tplDelete, &QPushButton::clicked, self, [=] {
        const int id = tplSel->currentData().toInt();
        if (!id) return;
        if (QMessageBox::question(self, TR("Mix sablon"), TR("Törlöd a(z) „%1” sablont? Az ehhez rendelt kategóriák ezután az "
                                                           "alapbeállítás szerint keverednek.").arg(tplSel->currentText()),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        QVector<MixTemplate> list = loadMixTemplates(db);
        list.erase(std::remove_if(list.begin(), list.end(), [id](const MixTemplate &t) { return t.id == id; }), list.end());
        saveMixTemplates(db, list);
        for (const Category &c : db->categories())
            if (categoryOwnMixTemplate(db, c.id) == id) setCategoryMixTemplate(db, c.id, 0);
        fill(nullptr);
        *shown = baseValues();
        refreshTemplates(0);
        host.changed();
    });
    QObject::connect(apply, &QPushButton::clicked, self, [=] {
        const int id = tplSel->currentData().toInt();
        if (id) {
            // Sablon: az űrlap értékei a sablonba kerülnek; az alapbeállítás nem változik.
            QVector<MixTemplate> list = loadMixTemplates(db);
            for (MixTemplate &t : list)
                if (t.id == id) t.values = collect();
            saveMixTemplates(db, list);
            host.changed();
            return;
        }
        const QJsonObject v = baseValues();
        for (auto it = v.begin(); it != v.end(); ++it)
            if (it.value() != shown->value(it.key())) db->setSetting(it.key(), it.value().toString());
        *shown = v;
        host.changed();
    });

    caption(TR("MANUÁLIS MÓD"));
    auto *assistAuto = new QCheckBox(TR("A kézzel beállított átmenet manuális módban is magától indul"));
    assistAuto->setObjectName("assistAutoTransitions");
    assistAuto->setChecked(db->setting("assist_auto_transitions", "0") == QLatin1String("1"));
    root->addWidget(assistAuto);
    note(TR("Ha két elem közé a Mix editorban vagy a playlist mini mix editorában átmenetet állítottál be, a következő "
            "elem a mix pontnál magától indul, nem kell a jobb Ctrl. A többi elem továbbra is rád vár. A playlistben az "
            "ilyen átmenet jele zöld „MIX ▶”. A fix időpontú elem manuális módban így sem indul magától."));
    QObject::connect(assistAuto, &QCheckBox::toggled, self, [=](bool on) {
        db->setSetting("assist_auto_transitions", on ? "1" : "0");
        host.changed();
    });
}

void buildPlaylistSettings(QWidget *self, QVBoxLayout *root, const ProgramSettings &host)
{
    Database *db = host.db;
    auto *cap = new QLabel(TR("LEJÁTSZOTT ELEMEK"));
    cap->setObjectName("caption");
    root->addWidget(cap);
    auto *about = new QLabel(TR("Alapból az utolsó 30 lejátszott elem látszik a playlist tetején. Bekapcsolva a lejátszott elemek "
                                "magától eltűnnek a playlistből (a hangtárból nem), és csak a beállított számú marad látható."));
    about->setObjectName("small");
    about->setWordWrap(true);
    root->addWidget(about);
    auto *rem = new QCheckBox(TR("A lejátszott elemek automatikusan eltűnnek a playlistből"));
    rem->setObjectName("removePlayed");
    rem->setChecked(db->setting("remove_played", "0") == QLatin1String("1"));
    root->addWidget(rem);
    auto *keepRow = new QHBoxLayout;
    auto *keep = new QSpinBox;
    keep->setRange(0, 30);
    keep->setSuffix(TR(" elem"));
    keep->setValue(std::clamp(db->setting("keep_played", "0").toInt(), 0, 30));
    keep->setEnabled(rem->isChecked());
    keepRow->addWidget(new QLabel(TR("Ennyi lejátszott elem maradjon látható")));
    keepRow->addWidget(keep);
    keepRow->addStretch(1);
    root->addLayout(keepRow);
    QObject::connect(rem, &QCheckBox::toggled, self, [=](bool on) {
        keep->setEnabled(on);
        db->setSetting("remove_played", on ? "1" : "0");
        host.changed();
    });
    QObject::connect(keep, &QSpinBox::valueChanged, self, [=](int v) {
        db->setSetting("keep_played", QString::number(v));
        host.changed();
    });

    root->addSpacing(14);
    auto *cap2 = new QLabel(TR("ELEMEK LEJÁTSZÓRA OSZTÁSA"));
    cap2->setObjectName("caption");
    root->addWidget(cap2);
    auto *about2 = new QLabel(TR("Alapból a lejátszók körben követik egymást (A → B → C). Bekapcsolva megadhatod, hogy egy elemfajta "
                                 "melyik lejátszóra kerüljön, például a zene a B-re, a jingle az A-ra. Ha a kijelölt lejátszó éppen foglalt, "
                                 "az elem a következő szabad lejátszóra kerül, így semmi nem akad meg."));
    about2->setObjectName("small");
    about2->setWordWrap(true);
    root->addWidget(about2);
    auto *mapOn = new QCheckBox(TR("Elemfajta szerinti lejátszó használata"));
    mapOn->setObjectName("playerMapOn");
    mapOn->setChecked(db->setting("player_map", "0") == QLatin1String("1"));
    root->addWidget(mapOn);
    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(10);
    grid->setVerticalSpacing(6);
    grid->setColumnStretch(2, 1);
    QList<QComboBox *> combos;
    int gr = 0;
    for (const QString &k : kindKeys()) {
        auto *cb = new QComboBox;
        cb->setObjectName(QStringLiteral("playerMap_") + k);
        cb->addItem(TR("Automatikus (körben)"), -1);
        for (int p = 0; p < host.players; ++p) cb->addItem(TR("%1 lejátszó").arg(QChar('A' + p)), p);
        const int cur = db->setting(QStringLiteral("player_map_") + k, "-1").toInt();
        const int ix = cb->findData(cur);
        cb->setCurrentIndex(ix < 0 ? 0 : ix);
        cb->setEnabled(mapOn->isChecked());
        grid->addWidget(new QLabel(kindLabel(k)), gr, 0);
        grid->addWidget(cb, gr, 1);
        combos << cb;
        QObject::connect(cb, &QComboBox::activated, self, [=] {
            db->setSetting(QStringLiteral("player_map_") + k, QString::number(cb->currentData().toInt()));
            host.changed();
        });
        ++gr;
    }
    root->addLayout(grid);
    QObject::connect(mapOn, &QCheckBox::toggled, self, [=](bool on) {
        for (QComboBox *c : combos) c->setEnabled(on);
        db->setSetting("player_map", on ? "1" : "0");
        host.changed();
    });
    root->addStretch(1);
}
