#include "core/StationTime.h"
#include "SpotEditor.h"
#include "DateText.h"
#include "ItemEditor.h"
#include "Library.h"
#include "Theme.h"
#include "Widgets.h"
#include "audio/Decoder.h"
#include "audio/Engine.h"
#include "core/CartNumbers.h"
#include "i18n.h"

#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateEdit>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollBar>
#include <QScreen>
#include <QScrollArea>
#include <QSettings>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimeEdit>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

using eter::Engine;

// ------------------------------------------------------------- műveletek

namespace spots {

QString timeText(int day, int minute)
{
    if (!day) return {};
    return datetext::dateTime(QDateTime(QDate(day / 10000, day / 100 % 100, day % 100), QTime(minute / 60, minute % 60)));
}

int adCategory(Database *db)
{
    for (const Category &c : db->itemCategories())
        if (c.kind == QLatin1String("ad")) return c.id;
    return db->addCategory(TR("Reklám"), QStringLiteral("ad"), QStringLiteral("#ff8fc7"));
}

// A fájl hossza (ezredmásodperc); 0 = nem olvasható.
static qint64 fileMs(const QString &path)
{
    eter::Decoder dec;
    return dec.open(path.toStdString()) ? dec.durationFrames() * 1000 / eter::kRate : 0;
}

int newSpot(Database *db, const QString &path, const QString &title, QString *err)
{
    const int cat = adCategory(db);
    int id = 0;
    if (path.isEmpty()) {
        id = db->addEmptyItem(title.isEmpty() ? TR("Új reklám") : title, cat, err);
    } else {
        if (const int have = db->itemIdByPath(path)) return have;      // már a hangtárban van: azt nyitjuk meg
        Item it;
        it.categoryId = cat;
        it.path = path;
        it.title = title.isEmpty() ? QFileInfo(path).completeBaseName() : title;
        it.durationMs = fileMs(path);
        if (it.durationMs <= 0) {
            if (err) *err = TR("Nem hangfájl, vagy nem olvasható: %1").arg(QFileInfo(path).fileName());
            return 0;
        }
        id = db->addItem(it, err);
    }
    if (id) {
        db->notifyItemsChanged();
        emit db->categoriesChanged();
    }
    return id;
}

int newVersion(Database *db, int srcId, const QString &path, QString *err)
{
    Item src = db->item(srcId);
    if (!src.id) return 0;
    if (!path.isEmpty() && db->itemIdByPath(path)) {
        if (err) *err = TR("Ez a fájl már egy másik elemé a hangtárban: %1").arg(db->item(db->itemIdByPath(path)).title);
        return 0;
    }
    const qint64 ms = path.isEmpty() ? 0 : fileMs(path);
    if (!path.isEmpty() && ms <= 0) {
        if (err) *err = TR("Nem hangfájl, vagy nem olvasható: %1").arg(QFileInfo(path).fileName());
        return 0;
    }
    int id = 0;
    {
        Database::Batch batch(db);
        if (src.cartNo <= 0 || src.version <= 0) {
            if (src.cartNo <= 0) src.cartNo = db->nextCartNo(src.kind, src.categoryId);
            src.version = 1;
            db->setItemSpot(src);
        }
        int top = src.version;
        for (const Item &v : db->itemVersions(src.cartNo)) top = std::max(top, v.version);
        id = path.isEmpty() ? db->addEmptyItem(src.title, src.categoryId, err) : db->duplicateItem(src.id, path, src.categoryId, err);
        if (!id) return 0;
        if (!path.isEmpty()) {
            // Az adatok a forrásé, a hang új: a jelölők, a görbe és a hangerő nem öröklődik.
            const QFileInfo fi(path);
            db->setItemMarkers(id, 0, 0, 0);
            db->setItemEnds(id, 0, 0);
            db->setItemVolumeEnvelope(id, QString());
            db->setItemGain(id, 0, false);
            db->refreshItemFile(id, path, fi.size(), fi.lastModified().toSecsSinceEpoch(), ms, ms);
        } else {
            db->setItemValidity(id, src.validFrom, src.validUntil, src.validFromMin, src.validUntilMin);
            db->setItemNotes(id, src.comment, src.ending, src.restHours);
        }
        Item it = src;
        it.id = id;
        it.version = top + 1;
        db->setItemSpot(it);
        for (AdCampaign c : db->adCampaigns())
            if (c.spots.contains(srcId) && !c.spots.contains(id)) {
                int at = 0;                                          // a szám utolsó változata után
                for (int k = 0; k < c.spots.size(); ++k)
                    if (c.spots[k] == srcId || db->item(c.spots[k]).cartNo == src.cartNo) at = k + 1;
                c.spots.insert(at, id);
                db->saveAdCampaign(c);
            }
    }
    db->notifyItemsChanged();
    emit db->categoriesChanged();
    return id;
}
} // namespace spots

// ------------------------------------------------------------- az ablak

static QFrame *panel(const QString &title, QVBoxLayout *&v, QHBoxLayout **headRow = nullptr)
{
    auto *f = new QFrame;
    f->setObjectName("panel");
    v = new QVBoxLayout(f);
    v->setContentsMargins(16, 12, 16, 12);
    v->setSpacing(8);
    auto *c = new QLabel(title);
    c->setObjectName("caption");
    auto *h = new QHBoxLayout;
    h->addWidget(c);
    h->addStretch(1);
    v->addLayout(h);
    if (headRow) *headRow = h;
    return f;
}

SpotEditor::SpotEditor(Database *db, Engine *engine, const Backend &b, int itemId, QWidget *parent)
    : QDialog(parent), db_(db), engine_(engine), b_(b)
{
    setWindowTitle(TR("Reklámszerkesztő"));
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(14, 12, 14, 12);
    root->setSpacing(10);
    auto *top = new QHBoxLayout;
    head_ = new QLabel;
    head_->setObjectName("heading");
    QFont hf = head_->font();
    hf.setPixelSize(18);
    hf.setWeight(QFont::Bold);
    head_->setFont(hf);
    head_->setTextFormat(Qt::PlainText);
    sub_ = new QLabel;
    sub_->setObjectName("small");
    dirtyLabel_ = new QLabel(TR("Nem mentett módosítás"));
    dirtyLabel_->setStyleSheet(QStringLiteral("color: %1;").arg(theme::amber.name()));
    top->addWidget(head_);
    top->addWidget(sub_);
    top->addStretch(1);
    top->addWidget(dirtyLabel_);
    root->addLayout(top);

    auto *area = new QScrollArea;
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    root->addWidget(area, 1);
    auto *inner = new QWidget;
    area->setWidget(inner);
    auto *cols = cols_ = new QBoxLayout(QBoxLayout::LeftToRight, inner);
    cols->setContentsMargins(0, 0, 0, 0);
    cols->setSpacing(10);
    auto *right = new QVBoxLayout;
    right->setSpacing(10);

    // ---- Adatok
    QVBoxLayout *v = nullptr;
    cols->addWidget(panel(TR("ADATOK"), v), 5);
    cols->addLayout(right, 7);
    auto *form = new QFormLayout;
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(9);
    form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    v->addLayout(form);
    v->addStretch(1);
    number_ = new QSpinBox;
    number_->setRange(0, 9999999);
    number_->setSpecialValueText(TR("nincs"));
    number_->setAccessibleName(TR("Szám"));
    version_ = new QSpinBox;
    version_->setRange(0, 999);
    version_->setSpecialValueText(QStringLiteral("–"));
    version_->setAccessibleName(TR("Változat"));
    auto *nextNo = new QPushButton(TR("Következő szabad"));
    nextNo->setToolTip(TR("A legnagyobb kiosztott szám után a következő"));
    nextNo->setAutoDefault(false);
    of_ = new QLabel;
    of_->setObjectName("small");
    auto *noRow = new QHBoxLayout;
    noRow->setSpacing(8);
    noRow->addWidget(number_);
    noRow->addWidget(nextNo);
    noRow->addStretch(1);
    form->addRow(TR("Szám"), noRow);
    auto *verRow = new QHBoxLayout;
    verRow->setSpacing(8);
    verRow->addWidget(version_);
    verRow->addWidget(of_);
    verRow->addStretch(1);
    form->addRow(TR("Változat"), verRow);
    title_ = new QLineEdit;
    form->addRow(TR("Cím"), title_);
    client_ = new QComboBox;
    client_->setEditable(true);
    client_->setInsertPolicy(QComboBox::NoInsert);
    client_->setAccessibleName(TR("Ügyfél"));
    form->addRow(TR("Ügyfél"), client_);
    campaign_ = new QComboBox;
    campaign_->setToolTip(TR("Melyik kampányban fut. A kampány többi spotja változatlan; a spotok a kampányban felváltva mennek."));
    form->addRow(TR("Kampány"), campaign_);
    talent_ = new QLineEdit;
    form->addRow(TR("Bemondó"), talent_);
    outCue_ = new QLineEdit;
    outCue_->setPlaceholderText(TR("az utolsó szavak, például: „…a körforgalomnál!”"));
    form->addRow(TR("Kimenő szöveg"), outCue_);
    comment_ = new QPlainTextEdit;
    comment_->setFixedHeight(64);
    comment_->setTabChangesFocus(true);
    form->addRow(TR("Megjegyzés"), comment_);
    file_ = new QLineEdit;
    file_->setReadOnly(true);
    folder_ = new QPushButton(TR("Mappa"));
    folder_->setToolTip(TR("A fájl mappájának megnyitása"));
    folder_->setAutoDefault(false);
    auto *fileRow = new QHBoxLayout;
    fileRow->setSpacing(8);
    fileRow->addWidget(file_, 1);
    fileRow->addWidget(folder_);
    form->addRow(TR("Fájl"), fileRow);
    coop_ = new QCheckBox;
    coop_->setAccessibleName(TR("Közös reklám"));
    coop_->setToolTip(TR("Két ügyfél közös reklámja: a partner és a partner része"));
    coopName_ = new QLineEdit;
    coopName_->setPlaceholderText(TR("a partner"));
    coopPct_ = new QSpinBox;
    coopPct_->setRange(0, 100);
    coopPct_->setSuffix(QStringLiteral(" %"));
    auto *coopRow = new QHBoxLayout;
    coopRow->setSpacing(8);
    coopRow->addWidget(coop_);
    coopRow->addWidget(coopName_, 1);
    coopRow->addWidget(coopPct_);
    form->addRow(TR("Közös reklám"), coopRow);

    // ---- Hang
    right->addWidget(panel(TR("HANG"), v), 1);
    wave_ = new MarkerWave;
    wave_->setSimple(true);
    wave_->setMinimumHeight(118);
    wave_->setAccessibleName(TR("Hullámforma a jelölőpontokkal"));
    v->addWidget(wave_, 1);
    v->addWidget(wave_->makeScrollBar(this));
    auto spin = [](double top) {
        auto *s = new QDoubleSpinBox;
        s->setRange(0, top);
        s->setDecimals(2);
        s->setSingleStep(0.1);
        s->setSuffix(TR(" mp"));
        return s;
    };
    auto *cueRow = new QHBoxLayout;
    cueIn_ = spin(36000);
    cueOut_ = spin(36000);
    cueOut_->setSpecialValueText(TR("a fájl vége"));
    pos_ = new QLabel;
    pos_->setObjectName("small");
    cueRow->addWidget(new QLabel(TR("Kezdőpont")));
    cueRow->addWidget(cueIn_);
    cueRow->addSpacing(10);
    cueRow->addWidget(new QLabel(TR("Cue Out")));
    cueRow->addWidget(cueOut_);
    cueRow->addStretch(1);
    cueRow->addWidget(pos_);
    v->addLayout(cueRow);
    auto *flowHost = new QWidget;
    auto *flow = new FlowLayout(flowHost);
    flow->setContentsMargins(0, 0, 0, 0);
    flow->setSpacing(6);
    auto btn = [flow](const QString &t, const QString &tip) {
        auto *b = new QPushButton(t);
        b->setToolTip(tip);
        b->setAutoDefault(false);
        flow->addWidget(b);
        return b;
    };
    play_ = btn(TR("▶  Meghallgatás"), TR("Lejátszás az előhallgatás kimenetén a kezdőponttól (a hullámformára kattintva onnan) · Szóköz"));
    play_->setProperty("accent", true);
    wizard_ = btn(TR("Varázsló…"), TR("Egy lépésben: csend levágása, hangerő beállítása, szám kiosztása, érvényesség a kampány szerint"));
    mini_ = btn(TR("Kis szerkesztő"), TR("Az elemszerkesztő: minden jelölőpont, hangerőgörbe és átmenet"));
    ext_ = btn(TR("Külső szerkesztő"), TR("Megnyitás a beállított külső hangszerkesztőben (Beállítások → Állomás és rendszer)"));
    mix_ = btn(TR("Mix editor"), TR("Az elem átmenete a playlistben (ha benne van)"));
    record_ = btn(TR("●  Felvétel…"), TR("Új hang felvétele ehhez a reklámhoz"));
    replace_ = btn(TR("Hangcsere…"), TR("Másik hangfájl ugyanehhez a reklámhoz: az adatai és az előzményei megmaradnak"));
    v->addWidget(flowHost);
    auto *gainRow = new QHBoxLayout;
    gain_ = new QDoubleSpinBox;
    gain_->setRange(-24, 20);
    gain_->setDecimals(1);
    gain_->setSingleStep(0.5);
    gain_->setSuffix(QStringLiteral(" dB"));
    gain_->setToolTip(TR("Ennyivel hangosabban vagy halkabban szól. A fájl nem változik."));
    norm_ = new QPushButton;
    norm_->setAutoDefault(false);
    norm_->setToolTip(TR("A mért hangosságból a célhangosságra állítja a hangerőt (cél: Beállítások → Általános és hang → Elemek hangereje)"));
    loud_ = new QLabel;
    loud_->setObjectName("small");
    gainRow->addWidget(new QLabel(TR("Hangerő")));
    gainRow->addWidget(gain_);
    gainRow->addWidget(norm_);
    gainRow->addWidget(loud_, 1);
    v->addLayout(gainRow);

    // ---- Idő
    right->addWidget(panel(TR("IDŐ"), v));
    auto when = [this](QHBoxLayout *row, const QString &text, QCheckBox *&on, QDateEdit *&d, QTimeEdit *&t, const QTime &def) {
        on = new QCheckBox(text);
        d = new QDateEdit(eter::today());
        d->setCalendarPopup(true);
        d->setDisplayFormat(TR("yyyy. MM. dd."));
        d->setMinimumWidth(124);
        d->setAccessibleName(text);
        t = new QTimeEdit(def);
        t->setDisplayFormat(QStringLiteral("HH:mm"));
        t->setMinimumWidth(70);
        t->setAccessibleName(text);
        row->addWidget(on);
        row->addWidget(d);
        row->addWidget(t);
        connect(on, &QCheckBox::toggled, d, &QWidget::setEnabled);
        connect(on, &QCheckBox::toggled, t, &QWidget::setEnabled);
        d->setEnabled(false);
        t->setEnabled(false);
        connect(on, &QCheckBox::toggled, this, &SpotEditor::markDirty);
        connect(d, &QDateEdit::dateChanged, this, &SpotEditor::markDirty);
        connect(t, &QTimeEdit::timeChanged, this, &SpotEditor::markDirty);
    };
    auto *timeRow = new QHBoxLayout;
    when(timeRow, TR("Kezdet"), fromOn_, from_, fromT_, QTime(0, 0));
    timeRow->addSpacing(14);
    when(timeRow, TR("Vége"), untilOn_, until_, untilT_, QTime(23, 59));
    timeRow->addStretch(1);
    v->addLayout(timeRow);
    auto *dayRow = new QHBoxLayout;
    dayRow->addWidget(new QLabel(TR("Napok")));
    for (int i = 0; i < 7; ++i) {
        days_[i] = new QCheckBox(i18n::locale().standaloneDayName(i + 1, QLocale::ShortFormat));
        dayRow->addWidget(days_[i]);
        connect(days_[i], &QCheckBox::toggled, this, &SpotEditor::markDirty);
    }
    dayRow->addStretch(1);
    enabled_ = new QCheckBox(TR("Ütemezhető"));
    enabled_->setToolTip(TR("Kikapcsolva az ütemező, a kitöltés és a reklámok tervezése nem választja."));
    dayRow->addWidget(enabled_);
    v->addLayout(dayRow);
    info_ = new QLabel;
    info_->setObjectName("small");
    info_->setWordWrap(true);
    v->addWidget(info_);

    // ---- Változatok
    QHBoxLayout *verHead = nullptr;
    right->addWidget(panel(TR("VÁLTOZATOK"), v, &verHead));
    auto *addVer = new QPushButton(TR("+ Új változat"));
    addVer->setAutoDefault(false);
    auto *verMenu = new QMenu(addVer);
    verMenu->addAction(TR("Hangfájlból…"), this, [this] { if (saveFirst()) emit newVersionRequested(item_.id, 0); });
    verMenu->addAction(TR("Felvétellel…"), this, [this] { if (saveFirst()) emit newVersionRequested(item_.id, 1); });
    verMenu->addAction(TR("Hang nélkül (a felvétel később készül)"), this, [this] { if (saveFirst()) emit newVersionRequested(item_.id, 2); });
    addVer->setMenu(verMenu);
    auto *rotation = new QPushButton(TR("Rotáció…"));
    rotation->setObjectName("spotRotation");
    rotation->setAutoDefault(false);
    rotation->setToolTip(TR("Változatok és rotáció: melyik változat mikor és milyen arányban szóljon"));
    connect(rotation, &QPushButton::clicked, this, [this] { if (saveFirst() && item_.cartNo > 0) emit cartRequested(item_.cartNo); });
    verHead->addWidget(rotation);
    verHead->addWidget(addVer);
    versions_ = new QTableWidget(0, 5);
    versions_->setHorizontalHeaderLabels({TR("Szám"), TR("Cím"), TR("Hossz"), TR("Érvényes eddig"), TR("Állapot")});
    versions_->verticalHeader()->hide();
    versions_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    versions_->setSelectionBehavior(QAbstractItemView::SelectRows);
    versions_->setSelectionMode(QAbstractItemView::SingleSelection);
    versions_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    versions_->setColumnWidth(0, 84);
    versions_->setColumnWidth(2, 60);
    versions_->setColumnWidth(3, 140);
    versions_->setColumnWidth(4, 110);
    versions_->setFixedHeight(156);
    versions_->setToolTip(TR("Dupla kattintás: ennek a változatnak a szerkesztése. A kampányban a változatok felváltva mennek, vagy a szám rotációja szerint, ha be van kapcsolva."));
    v->addWidget(versions_);

    status_ = new QLabel;
    status_->setObjectName("small");
    status_->setWordWrap(true);
    root->addWidget(status_);
    auto *buttons = new QHBoxLayout;
    auto *clear = new QPushButton(TR("Ürítés"));
    clear->setToolTip(TR("Kiüríti a mezőket. Mentésig az adatbázisban semmi nem változik."));
    saveNew_ = new QPushButton(TR("Mentés és új…"));
    auto *cancel = new QPushButton(TR("Mégse"));
    saveClose_ = new QPushButton(TR("Mentés és bezárás"));
    saveClose_->setProperty("accent", true);
    saveClose_->setToolTip(QStringLiteral("Ctrl+Enter"));
    for (QPushButton *x : {clear, saveNew_, cancel, saveClose_}) x->setAutoDefault(false);
    buttons->addWidget(clear);
    buttons->addWidget(saveNew_);
    buttons->addStretch(1);
    buttons->addWidget(cancel);
    buttons->addWidget(saveClose_);
    root->addLayout(buttons);

    timer_ = new QTimer(this);
    timer_->setInterval(40);
    connect(timer_, &QTimer::timeout, this, [this] {
        auto &src = engine_->source(Engine::Pfl);
        if (!playing_) return;
        if (src.path() != item_.path.toStdString()) {                 // más kapta meg az előhallgatást
            releasePreview();
            return;
        }
        const qint64 ms = src.position() * 1000 / eter::kRate;
        if (src.takeFinished() || !src.playing() || (cueOut_->value() > 0 && ms >= qint64(cueOut_->value() * 1000))) {
            stopPreview();
            return;
        }
        wave_->setPlayhead(ms);
        pos_->setText(QStringLiteral("%1 / %2").arg(formatMs(ms), formatMs(durMs_)));
    });

    // ---- Kapcsolatok
    for (QLineEdit *e : {title_, talent_, outCue_, coopName_}) connect(e, &QLineEdit::textEdited, this, &SpotEditor::markDirty);
    connect(client_, &QComboBox::currentTextChanged, this, &SpotEditor::markDirty);
    connect(campaign_, &QComboBox::currentIndexChanged, this, [this] {
        // A kampány ügyfele az ügyfél, ha még nincs megadva.
        if (!loading_ && client_->currentText().trimmed().isEmpty())
            for (const AdCampaign &c : db_->adCampaigns())
                if (c.id == campaign_->currentData().toInt()) client_->setCurrentText(c.client);
        markDirty();
    });
    connect(comment_, &QPlainTextEdit::textChanged, this, &SpotEditor::markDirty);
    for (QSpinBox *s : {number_, version_, coopPct_}) connect(s, &QSpinBox::valueChanged, this, &SpotEditor::markDirty);
    connect(coop_, &QCheckBox::toggled, this, [this](bool on) {
        coopName_->setEnabled(on);
        coopPct_->setEnabled(on);
        if (on && !loading_ && coopPct_->value() == 0) coopPct_->setValue(50);
        markDirty();
    });
    connect(enabled_, &QCheckBox::toggled, this, &SpotEditor::markDirty);
    connect(nextNo, &QPushButton::clicked, this, [this] {
        number_->setValue(db_->nextCartNo(item_.kind, item_.categoryId));
        version_->setValue(1);
    });
    connect(cueIn_, &QDoubleSpinBox::valueChanged, this, [this](double s) {
        wave_->setMarker(MarkerWave::CueIn, qint64(std::llround(s * 1000)));
        markDirty();
    });
    connect(cueOut_, &QDoubleSpinBox::valueChanged, this, [this](double s) {
        wave_->setMarker(MarkerWave::CueOut, qint64(std::llround(s * 1000)));
        markDirty();
    });
    connect(wave_, &MarkerWave::markerMoved, this, [this](int m, qint64 ms) {
        if (m == MarkerWave::CueIn) cueIn_->setValue(ms / 1000.0);
        else if (m == MarkerWave::CueOut) cueOut_->setValue(ms / 1000.0);
    });
    connect(wave_, &MarkerWave::seekRequested, this, [this](qint64 ms) { togglePreview(ms); });
    connect(gain_, &QDoubleSpinBox::valueChanged, this, [this](double db) {
        if (loading_) return;
        gainManual_ = true;
        if (playing_) engine_->source(Engine::Pfl).setGain(float(std::pow(10.0, (db - item_.gainDb) / 20.0)));
        updateInfo();
        markDirty();
    });
    connect(norm_, &QPushButton::clicked, this, [this] {
        if (item_.measured()) {
            loudnessMeasured();
            return;
        }
        normWhenMeasured_ = true;
        loud_->setText(TR("mérés…"));
        if (b_.measure) b_.measure(item_.id);
    });
    connect(play_, &QPushButton::clicked, this, [this] { togglePreview(); });
    connect(wizard_, &QPushButton::clicked, this, &SpotEditor::wizard);
    connect(mini_, &QPushButton::clicked, this, [this] { if (saveFirst() && b_.miniEditor) b_.miniEditor(item_.id); });
    connect(ext_, &QPushButton::clicked, this, [this] { if (b_.externalEditor) b_.externalEditor(item_.id); });
    connect(mix_, &QPushButton::clicked, this, [this] { if (saveFirst() && b_.mixEditor) b_.mixEditor(item_.id); });
    connect(record_, &QPushButton::clicked, this, [this] { stopPreview(); if (b_.record) b_.record(item_.id); });
    connect(replace_, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, TR("Hangfájl cseréje: %1").arg(item_.title),
                                                          item_.hasAudioFile() ? QFileInfo(item_.path).absolutePath() : QSettings().value("ui/lastDir").toString(),
                                                          TR("Hangfájlok (*.%1);;Minden fájl (*)").arg(audioExtensions().join(" *.")));
        if (path.isEmpty()) return;
        stopPreview();
        if (b_.replaceAudio && b_.replaceAudio(item_.id, path)) audioChanged();
        else status_->setText(TR("Ez a hangfájl nem vehető át: nem olvasható, vagy már egy másik elemé."));
    });
    connect(folder_, &QPushButton::clicked, this, [this] { QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(item_.path).absolutePath())); });
    connect(versions_, &QTableWidget::cellDoubleClicked, this, [this](int r, int) {
        if (const int id = versions_->item(r, 0)->data(Qt::UserRole).toInt(); id && id != item_.id) openItem(id);
    });
    connect(clear, &QPushButton::clicked, this, &SpotEditor::clearFields);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(saveClose_, &QPushButton::clicked, this, [this] { if (!dirty_ || save()) QDialog::reject(); });
    connect(saveNew_, &QPushButton::clicked, this, [this] { if (!dirty_ || save()) emit nextRequested(); });

    QSize want = QSettings().value(QStringLiteral("spotEditor/size"), QSize(1180, 900)).toSize();
    if (const QScreen *sc = parent ? parent->screen() : nullptr) want = want.boundedTo(sc->availableSize() - QSize(40, 60));
    resize(want);
    load(itemId);
}

SpotEditor::~SpotEditor()
{
    stopWaveThread();
    stopPreview();
}

void SpotEditor::stopWaveThread()
{
    if (cancel_) cancel_->store(true);
    if (thread_.joinable()) thread_.join();
}

void SpotEditor::load(int id)
{
    stopPreview();
    item_ = db_->item(id);
    loading_ = true;
    normWhenMeasured_ = false;
    status_->clear();
    number_->setValue(item_.cartNo);
    version_->setValue(item_.version);
    title_->setText(item_.title);
    // Az ügyfelek: a kampányokból és a többi reklámból.
    const QVector<AdCampaign> camps = db_->adCampaigns();
    QStringList clients;
    for (const AdCampaign &c : camps) clients << c.client.trimmed();
    for (const Item &it : db_->items())
        if (!it.client.isEmpty()) clients << it.client;
    clients.removeAll(QString());
    clients.removeDuplicates();
    clients.sort(Qt::CaseInsensitive);
    campaignId_ = 0;
    QStringList in;
    campaign_->clear();
    campaign_->addItem(TR("nincs kampányban"), 0);
    for (const AdCampaign &c : camps) {
        campaign_->addItem(QStringLiteral("%1 (%2 – %3)").arg(c.name, datetext::shortDate(c.startDate), datetext::shortDate(c.endDate)), c.id);
        if (c.spots.contains(id)) {
            in << c.name;
            if (!campaignId_) campaignId_ = c.id;
        }
    }
    campaign_->setCurrentIndex(std::max(0, campaign_->findData(campaignId_)));
    if (in.size() > 1) status_->setText(TR("Ez a spot több kampányban is fut: %1. Itt az első állítható, a többit a Reklám lapon kezeld.").arg(in.join(QStringLiteral(", "))));
    client_->clear();
    client_->addItems(clients);
    QString client = item_.client;
    if (client.isEmpty() && campaignId_)
        for (const AdCampaign &c : camps)
            if (c.id == campaignId_) client = c.client;
    client_->setCurrentText(client);
    if (client.isEmpty()) client_->setCurrentIndex(-1);
    talent_->setText(item_.talent);
    outCue_->setText(item_.outCue);
    comment_->setPlainText(item_.comment);
    coop_->setChecked(!item_.coopName.isEmpty());
    coopName_->setText(item_.coopName);
    coopPct_->setValue(item_.coopPct);
    coopName_->setEnabled(coop_->isChecked());
    coopPct_->setEnabled(coop_->isChecked());
    auto when = [](QCheckBox *on, QDateEdit *d, QTimeEdit *t, int day, int minute) {
        on->setChecked(day > 0);
        d->setDate(day ? QDate(day / 10000, day / 100 % 100, day % 100) : eter::today());
        t->setTime(QTime(minute / 60, minute % 60));
    };
    when(fromOn_, from_, fromT_, item_.validFrom, item_.validFromMin);
    when(untilOn_, until_, untilT_, item_.validUntil, item_.validUntilMin);
    for (int i = 0; i < 7; ++i) days_[i]->setChecked(!item_.validDays || (item_.validDays & (1 << i)));
    loading_ = false;
    audioChanged();
    loadVersions();
    setDirty(false);
}

void SpotEditor::audioChanged()
{
    const Item fresh = db_->item(item_.id);
    if (!fresh.id) return;
    // Az űrlap mentetlen adatai maradnak; csak ami a hanghoz tartozik, az töltődik újra.
    const bool wasDirty = dirty_;
    const bool soundOnly = !item_.path.isEmpty() && fresh.path != item_.path;
    item_ = fresh;
    loading_ = true;
    file_->setText(item_.noAudio() ? TR("még nincs hangja") : QFileInfo(item_.path).fileName());
    file_->setToolTip(item_.noAudio() ? QString() : QDir::toNativeSeparators(item_.path));
    durMs_ = item_.durationMs;
    wave_->setWave({}, durMs_);
    wave_->resetZoom();
    wave_->setPlayhead(-1);
    cueIn_->setValue(item_.cueInMs / 1000.0);
    cueOut_->setValue(item_.cueOutMs / 1000.0);
    wave_->setMarker(MarkerWave::CueIn, item_.cueInMs);
    wave_->setMarker(MarkerWave::CueOut, item_.cueOutMs);
    gain_->setValue(item_.gainDb);
    gainManual_ = item_.gainManual;
    enabled_->setChecked(item_.enabled || (soundOnly && !item_.noAudio()));
    loading_ = false;
    updateSoundButtons();
    updateInfo();
    loadVersions();
    loadWave();
    dirty_ = wasDirty;
}

void SpotEditor::loadWave()
{
    stopWaveThread();
    if (!item_.hasAudioFile()) return;
    cancel_ = std::make_shared<std::atomic<bool>>(false);
    const std::string path = item_.path.toStdString();
    const int bins = int(std::clamp<qint64>(durMs_ / 10, 2000, 20000));
    const int gen = ++waveGen_;
    QPointer<SpotEditor> self(this);
    auto flag = cancel_;
    thread_ = std::thread([self, path, bins, gen, flag] {
        std::vector<float> peaks;
        int64_t total = 0;
        const bool ok = eter::scanPeaks(path, bins, peaks, total, *flag);
        if (flag->load()) return;
        const QVector<float> q(peaks.begin(), peaks.end());
        const qint64 ms = total * 1000 / eter::kRate;
        QMetaObject::invokeMethod(qApp, [self, ok, q, ms, gen] {
            if (!self || self->waveGen_ != gen) return;
            if (!ok) {
                self->wave_->setDuration(0);
                self->status_->setText(TR("A hangfájl nem olvasható: %1").arg(self->item_.path));
                return;
            }
            self->durMs_ = ms;
            self->wave_->setWave(q, ms);
            self->updateInfo();
        }, Qt::QueuedConnection);
    });
}

void SpotEditor::loadVersions()
{
    const QVector<Item> all = db_->itemVersions(item_.cartNo);
    versions_->setRowCount(0);
    const QDateTime now = eter::wallNow();
    for (const Item &it : all) {
        const int r = versions_->rowCount();
        versions_->insertRow(r);
        const QString state = it.noAudio() ? TR("nincs hang") : !it.enabled ? TR("letiltva")
                              : it.validUntil && Item::dayKey(now.date()) >= it.validUntil && !it.validAt(now) && Item::dayKey(now.date()) >= it.validFrom ? TR("lejárt")
                              : it.validFrom && Item::dayKey(now.date()) < it.validFrom ? TR("még nem érvényes") : TR("érvényes");
        const QString cells[] = {it.number(), it.title, it.noAudio() ? QStringLiteral("–") : formatMs(it.durationMs), spots::timeText(it.validUntil, it.validUntilMin), state};
        for (int c = 0; c < 5; ++c) versions_->setItem(r, c, new QTableWidgetItem(cells[c]));
        versions_->item(r, 0)->setData(Qt::UserRole, it.id);
        if (it.id == item_.id) versions_->selectRow(r);
    }
    of_->setText(all.size() > 1 ? TR("a %1-ből").arg(all.size()) : QString());
    head_->setText(TR("Reklámszerkesztő"));
    sub_->setText(item_.number().isEmpty() ? item_.title : item_.number() + QStringLiteral(" · ") + item_.title);
}

void SpotEditor::updateSoundButtons()
{
    const bool has = item_.hasAudioFile();
    for (QWidget *w : {static_cast<QWidget *>(play_), static_cast<QWidget *>(mini_), static_cast<QWidget *>(mix_), static_cast<QWidget *>(norm_),
                       static_cast<QWidget *>(gain_), static_cast<QWidget *>(cueIn_), static_cast<QWidget *>(cueOut_), static_cast<QWidget *>(folder_),
                       static_cast<QWidget *>(enabled_)})
        w->setEnabled(has);
    ext_->setEnabled(has && (!b_.externalReady || b_.externalReady()));
    replace_->setText(has ? TR("Hangcsere…") : TR("Hangfájl…"));
}

void SpotEditor::updateInfo()
{
    norm_->setText(TR("Beállítás %1-re").arg(b_.targetText ? b_.targetText() : QString()));
    auto minus = [](double v) { return i18n::locale().toString(v, 'f', 1).replace(QLatin1Char('-'), QStringLiteral("−")); };
    if (!item_.hasAudioFile()) loud_->setText(TR("Még nincs hangja: vedd fel, vagy adj hozzá hangfájlt."));
    else if (item_.lufs <= -90) loud_->setText(TR("a fájl végig csend"));
    else if (item_.measured()) loud_->setText(TR("mért: %1 LUFS · csúcs %2 dBTP").arg(minus(item_.lufs), minus(item_.peakDb))
                                              + (gainManual_ ? QStringLiteral(" · ") + TR("kézi hangerő") : QString()));
    else loud_->setText(TR("még nincs megmérve"));
    auto t = [](qint64 s) { return s > 0 ? datetext::dateTime(eter::local(s)) : QStringLiteral("–"); };
    info_->setText(TR("Hossz %1 · Felvéve %2 · Módosítva %3 · Utoljára adásban %4 · eddig %5 adás")
                       .arg(formatMs(durMs_), t(item_.addedAt), t(item_.modifiedAt), t(item_.lastPlayedAt)).arg(item_.playCount));
    if (!playing_) pos_->setText(durMs_ > 0 ? formatMs(durMs_) : QString());
}

void SpotEditor::markDirty()
{
    if (!loading_) setDirty(true);
}

void SpotEditor::setDirty(bool on)
{
    dirty_ = on;
    dirtyLabel_->setVisible(on);
}

void SpotEditor::clearFields()
{
    for (QLineEdit *e : {title_, talent_, outCue_, coopName_}) e->clear();
    client_->setCurrentText(QString());
    comment_->clear();
    coop_->setChecked(false);
    coopPct_->setValue(0);
    fromOn_->setChecked(false);
    untilOn_->setChecked(false);
    for (QCheckBox *d : days_) d->setChecked(true);
    title_->setFocus();
    setDirty(true);
}

void SpotEditor::wizard()
{
    QDialog d(this);
    d.setWindowTitle(TR("Varázsló"));
    auto *v = new QVBoxLayout(&d);
    v->setSpacing(10);
    auto *t = new QLabel(TR("Mit állítson be? Az eredmény a mezőkbe kerül, a mentésig ellenőrizheted."));
    t->setWordWrap(true);
    v->addWidget(t);
    QSettings s;
    auto box = [&](const QString &text, const char *key, bool can) {
        auto *c = new QCheckBox(text);
        c->setEnabled(can);
        c->setChecked(can && s.value(QStringLiteral("spotEditor/wizard/") + QLatin1String(key), true).toBool());
        v->addWidget(c);
        return c;
    };
    const bool has = item_.hasAudioFile();
    AdCampaign camp;
    for (const AdCampaign &c : db_->adCampaigns())
        if (c.id == campaign_->currentData().toInt()) camp = c;
    auto *trim = box(TR("Csend levágása: kezdőpont az első hangra, Cue Out az utolsó után"), "trim", has);
    auto *loud = box(TR("Hangerő beállítása a célhangosságra (%1)").arg(b_.targetText ? b_.targetText() : QString()), "loud", has);
    auto *num = box(TR("Szám kiosztása (a következő szabad)"), "number", number_->value() == 0);
    auto *valid = box(TR("Kezdet és vége a kampány szerint"), "valid", camp.id > 0);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(TR("Beállítás"));
    bb->button(QDialogButtonBox::Cancel)->setText(TR("Mégse"));
    v->addWidget(bb);
    connect(bb, &QDialogButtonBox::accepted, &d, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() != QDialog::Accepted) return;
    const std::pair<const char *, QCheckBox *> keep[] = {{"trim", trim}, {"loud", loud}, {"number", num}, {"valid", valid}};
    for (const auto &[k, c] : keep)
        if (c->isEnabled()) s.setValue(QStringLiteral("spotEditor/wizard/") + QLatin1String(k), c->isChecked());
    if (trim->isChecked()) {
        const double db = db_->setting("auto_cue_threshold_db", "-45").toDouble();
        const qint64 first = wave_->firstAbove(db), last = wave_->lastAbove(db);
        if (first < 0) status_->setText(TR("A hullámkép még nem készült el, vagy az elem végig csend (a küszöb: %1 dB).").arg(db));
        else {
            cueIn_->setValue(first / 1000.0);
            cueOut_->setValue(last + 200 < durMs_ ? (last + 200) / 1000.0 : 0.0);
        }
    }
    if (num->isChecked()) {
        number_->setValue(db_->nextCartNo(item_.kind, item_.categoryId));
        version_->setValue(1);
    }
    if (valid->isChecked()) {
        fromOn_->setChecked(true);
        from_->setDate(camp.startDate);
        fromT_->setTime(QTime(0, 0));
        untilOn_->setChecked(true);
        until_->setDate(camp.endDate);
        untilT_->setTime(QTime(23, 59));
    }
    if (loud->isChecked()) norm_->click();
}

void SpotEditor::loudnessMeasured()
{
    const Item fresh = db_->item(item_.id);
    if (!fresh.id || !fresh.measured()) return;
    item_.lufs = fresh.lufs;
    item_.peakDb = fresh.peakDb;
    const bool apply = normWhenMeasured_ || sender() == norm_ || !gainManual_;
    normWhenMeasured_ = false;
    if (apply && b_.gainFor) {
        const double g = b_.gainFor(item_.lufs, item_.peakDb);
        const bool change = std::abs(g - gain_->value()) >= 0.05 || gainManual_;
        loading_ = true;
        gain_->setValue(g);
        loading_ = false;
        gainManual_ = false;
        if (playing_) engine_->source(Engine::Pfl).setGain(float(std::pow(10.0, (g - item_.gainDb) / 20.0)));
        if (change && std::abs(g - fresh.gainDb) >= 0.05) markDirty();
    }
    updateInfo();
}

// ------------------------------------------------------------- lejátszás

void SpotEditor::togglePreview(qint64 fromMs)
{
    if (playing_ && fromMs < 0) {
        stopPreview();
        return;
    }
    if (!item_.hasAudioFile()) return;
    auto &src = engine_->source(Engine::Pfl);
    if (!playing_) {
        emit previewStarting();
        std::string err;
        src.takeFinished();
        if (!src.load(item_.path.toStdString(), &err)) {
            status_->setText(TR("Nem játszható le: %1").arg(QString::fromStdString(err)));
            return;
        }
        src.setEnvelope(env::toSource(env::fromString(item_.volumeEnv), eter::kRate));
        src.setGain(float(std::pow(10.0, (gain_->value() - item_.gainDb) / 20.0)));
    }
    const qint64 at = fromMs >= 0 ? fromMs : qint64(cueIn_->value() * 1000);
    src.seek(at * eter::kRate / 1000);
    src.play();
    playing_ = true;
    play_->setText(TR("■  Leállítás"));
    timer_->start();
}

void SpotEditor::stopPreview()
{
    if (!playing_) return;
    auto &src = engine_->source(Engine::Pfl);
    if (src.path() == item_.path.toStdString()) {
        src.stop();
        src.unload();
    }
    releasePreview();
}

void SpotEditor::releasePreview()
{
    if (!playing_) return;
    engine_->source(Engine::Pfl).setGain(1.f);
    playing_ = false;
    timer_->stop();
    play_->setText(TR("▶  Meghallgatás"));
    wave_->setPlayhead(-1);
    updateInfo();
}

// ------------------------------------------------------------- mentés

bool SpotEditor::save()
{
    auto fail = [this](const QString &text, QWidget *w) {
        status_->setText(text);
        if (w) w->setFocus();
        return false;
    };
    const QString title = title_->text().trimmed();
    if (title.isEmpty()) return fail(TR("A cím nem lehet üres."), title_);
    int no = number_->value(), ver = version_->value();
    if (no > 0 && ver == 0 && db_->itemVersions(no).size() > (item_.cartNo == no ? 1 : 0)) ver = 1;
    if (no == 0) ver = 0;
    if (const int other = db_->cartOwner(no, ver, item_.id)) {
        Item o = db_->item(other);
        int freeV = 1;
        for (const Item &v : db_->itemVersions(no)) freeV = std::max(freeV, v.version + 1);
        return fail(TR("A %1 szám már foglalt: „%2”. A következő szabad változat: %3.").arg(o.number(), o.title).arg(freeV), version_);
    }
    if (no != item_.cartNo || ver != item_.version) {
        const cartno::Check c = cartno::check(db_, no, ver, item_.id);
        if (c.level == cartno::Check::Refuse) return fail(c.text, number_);
        if (c.level == cartno::Check::Ask && QMessageBox::question(this, TR("Szám"), c.text + QLatin1Char('\n') + TR("Mégis ezt a számot kapja?")) != QMessageBox::Yes) return fail(c.text, number_);
    }
    const qint64 in = qint64(std::llround(cueIn_->value() * 1000)), out = qint64(std::llround(cueOut_->value() * 1000));
    if (item_.hasAudioFile() && ((out > 0 && out <= in) || (durMs_ > 0 && in >= durMs_))) return fail(TR("A Cue Out a kezdőpont után kell legyen."), cueOut_);
    const int f = fromOn_->isChecked() ? Item::dayKey(from_->date()) : 0, u = untilOn_->isChecked() ? Item::dayKey(until_->date()) : 0;
    const int fm = fromT_->time().hour() * 60 + fromT_->time().minute(), um = untilT_->time().hour() * 60 + untilT_->time().minute();
    if (f && u && (u < f || (u == f && um <= fm))) return fail(TR("A vége a kezdet után kell legyen."), until_);
    int mask = 0;
    for (int i = 0; i < 7; ++i)
        if (days_[i]->isChecked()) mask |= 1 << i;
    if (!mask) return fail(TR("Legalább egy nap legyen bejelölve. Ha nem mehet adásba, az Ütemezhető jelölést vedd ki."), days_[0]);
    if (coop_->isChecked() && coopName_->text().trimmed().isEmpty()) return fail(TR("Add meg a közös reklám partnerét, vagy vedd ki a jelölést."), coopName_);

    bool numbered = true;
    {
        Database::Batch batch(db_);
        if (title != item_.title) db_->setItemTitleArtist(item_.id, title, item_.artist);
        Item it = item_;
        it.cartNo = no;
        it.version = ver;
        it.client = client_->currentText();
        it.talent = talent_->text();
        it.outCue = outCue_->text();
        it.coopName = coop_->isChecked() ? coopName_->text() : QString();
        it.coopPct = coop_->isChecked() ? coopPct_->value() : 0;
        it.validDays = mask;
        numbered = db_->setItemSpot(it);
        db_->setItemNotes(item_.id, comment_->toPlainText(), item_.ending, item_.restHours);
        db_->setItemValidity(item_.id, f, u, fm, um);
        if (in != item_.cueInMs) db_->setItemMarkers(item_.id, in, item_.introMs, item_.userMixOutMs);
        if (out != item_.cueOutMs) db_->setItemEnds(item_.id, out, item_.mixInMs);
        if (std::abs(gain_->value() - item_.gainDb) >= 0.05 || gainManual_ != item_.gainManual) db_->setItemGain(item_.id, gain_->value(), gainManual_);
        const int camp = campaign_->currentData().toInt();
        if (camp != campaignId_) {
            for (AdCampaign c : db_->adCampaigns()) {
                if (c.id == campaignId_ && c.spots.removeAll(item_.id)) db_->saveAdCampaign(c);
                if (c.id == camp && !c.spots.contains(item_.id)) {
                    c.spots << item_.id;
                    db_->saveAdCampaign(c);
                }
            }
            campaignId_ = camp;
        }
        db_->touchItems({item_.id});
    }
    if (enabled_->isChecked() != item_.enabled && !item_.noAudio()) db_->setItemsEnabled({item_.id}, enabled_->isChecked(), TR("kézzel, a Reklámszerkesztőben"));
    item_ = db_->item(item_.id);
    loading_ = true;
    version_->setValue(item_.version);
    if (!numbered) number_->setValue(item_.cartNo);
    loading_ = false;
    setDirty(false);
    loadVersions();
    updateInfo();
    status_->setText(numbered ? TR("Elmentve.") : TR("Elmentve, de a számot közben más elem kapta meg."));
    db_->notifyItemsChanged();
    emit saved(item_.id);
    return true;
}

bool SpotEditor::saveFirst() { return !dirty_ || save(); }

bool SpotEditor::leave()
{
    if (!dirty_) return true;
    const auto a = QMessageBox::question(this, TR("Nem mentett módosítások"), TR("A módosítások nincsenek elmentve. Elmented őket?"),
                                         QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);
    if (a == QMessageBox::Cancel) return false;
    if (a == QMessageBox::Save) return save();
    setDirty(false);
    return true;
}

void SpotEditor::openItem(int id)
{
    if (id == item_.id) return;
    if (leave()) load(id);
}

void SpotEditor::closeEvent(QCloseEvent *e)
{
    if (!leave()) {
        e->ignore();
        return;
    }
    QSettings().setValue(QStringLiteral("spotEditor/size"), size());
    QDialog::closeEvent(e);
}

void SpotEditor::reject()
{
    if (!leave()) return;
    QSettings().setValue(QStringLiteral("spotEditor/size"), size());
    QDialog::reject();
}

void SpotEditor::keyPressEvent(QKeyEvent *e)
{
    if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter)) {
        if (e->modifiers() & Qt::ControlModifier) saveClose_->click();
        return;                                      // sima Enter ne zárja be az ablakot
    }
    if (e->key() == Qt::Key_Space && !e->isAutoRepeat()) {
        togglePreview();
        return;
    }
    QDialog::keyPressEvent(e);
}

void SpotEditor::resizeEvent(QResizeEvent *e)
{
    QDialog::resizeEvent(e);
    if (cols_) cols_->setDirection(width() < 1040 ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight);
}

QString SpotEditor::summaryForTest() const
{
    return QStringLiteral("%1 „%2” %3 | %4 | %5 | hang=%6 | %7").arg(item_.number(), item_.title, item_.client, campaign_->currentText(), of_->text())
        .arg(item_.hasAudioFile()).arg(loud_->text() + QStringLiteral(" ") + gain_->text());
}
