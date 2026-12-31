// A főablak és a Produkció munkatér kapcsolata: a lap, a Reklámszerkesztő, a Hangfelvétel ablaka és az elemenkénti hangerő.
#include "core/StationTime.h"
#include "MainWindow.h"
#include "ItemEditor.h"
#include "Library.h"
#include "MixEditorPage.h"
#include "ProductionPage.h"
#include "RecorderDialog.h"
#include "SpotEditor.h"
#include "core/ErrorLog.h"
#include "core/ExternalEditor.h"
#include "core/LoudnessScanner.h"
#include "i18n.h"
#include "net/RemoteControl.h"
#include "sched/AdPlanner.h"

#include <QDateTime>
#include <QEventLoop>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QLineEdit>
#include <QSettings>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTimeEdit>
#include <QTimer>
#include <QToolButton>
#include <cmath>
#include <mutex>
#include <unordered_map>

using eter::Engine;

// ---- Elemenkénti hangerő

namespace {
// útvonal → lineáris erősítés; csak a 0 dB-től eltérők. A mixdown a saját szálán is olvassa.
std::mutex g_mx;
std::unordered_map<std::string, float> g_gains;
float toLinear(double db) { return float(std::pow(10.0, db / 20.0)); }
}

void MainWindow::setupLoudness()
{
    eter::Source::setGainLookup([](const std::string &path) {
        std::lock_guard<std::mutex> lk(g_mx);
        const auto it = g_gains.find(path);
        return it == g_gains.end() ? 1.f : it->second;
    });
    rebuildItemGains();
    gainTimer_ = new QTimer(this);
    gainTimer_->setSingleShot(true);
    gainTimer_->setInterval(300);
    connect(gainTimer_, &QTimer::timeout, this, &MainWindow::rebuildItemGains);
    connect(db_, &Database::itemsChanged, gainTimer_, qOverload<>(&QTimer::start));
    connect(db_, &Database::itemsUpdated, gainTimer_, qOverload<>(&QTimer::start));
    connect(db_, &Database::itemAnalyzed, this, [this](int id) {
        const Item it = db_->item(id);
        if (!it.id) return;
        {
            std::lock_guard<std::mutex> lk(g_mx);
            if (std::abs(it.gainDb) < 0.01) g_gains.erase(it.path.toStdString());
            else g_gains[it.path.toStdString()] = toLinear(it.gainDb);
        }
        engine_.refreshItemGains();
    });
    loudness_ = new LoudnessScanner(db_, this);
    if (maintenance_ || qEnvironmentVariable("ETER_ANALYZE") == QLatin1String("0")) loudness_->setPaused(true);
    connect(loudness_, &LoudnessScanner::measured, this, [this](int id) {
        if (spotEditor_ && spotEditor_->itemId() == id) spotEditor_->loudnessMeasured();
    });
}

void MainWindow::stopLoudness()
{
    delete loudness_;                       // a szála még az adatbázis előtt álljon le
    loudness_ = nullptr;
    eter::Source::setGainLookup({});
}

void MainWindow::rebuildItemGains()
{
    std::unordered_map<std::string, float> m;
    for (const Item &it : db_->items())
        if (std::abs(it.gainDb) >= 0.01) m[it.path.toStdString()] = toLinear(it.gainDb);
    {
        std::lock_guard<std::mutex> lk(g_mx);
        if (m == g_gains) return;
        g_gains.swap(m);
    }
    engine_.refreshItemGains();
}

// ---- Produkció lap

// Egyszerre csak egy előhallgatás szólhat; `keep` az, amelyik most indul.
void MainWindow::stopOtherPreviews(QObject *keep)
{
    if (pflActive_) stopPfl();
    if (mixPage_ && keep != mixPage_) mixPage_->stopPreview();
    if (itemEditor_ && keep != itemEditor_) itemEditor_->releasePreview();
    if (spotEditor_ && keep != spotEditor_) spotEditor_->releasePreview();
    if (recorder_ && keep != recorder_) recorder_->releasePreview();
    if (prodPage_ && keep != prodPage_) prodPage_->releasePreview();
}

void MainWindow::buildProductionPage()
{
    prodPage_ = new ProductionPage(db_, &engine_, [this] { return missingItems_; });
    connect(prodPage_, &ProductionPage::message, this, [this](const QString &m) { say(m, 8000); });
    connect(prodPage_, &ProductionPage::previewStarting, this, [this] { stopOtherPreviews(prodPage_); });
    connect(prodPage_, &ProductionPage::editRequested, this, &MainWindow::openEditorFor);
    connect(prodPage_, &ProductionPage::newSpotRequested, this, &MainWindow::newSpot);
    connect(prodPage_, &ProductionPage::newVersionRequested, this, &MainWindow::newSpotVersion);
    connect(prodPage_, &ProductionPage::recordRequested, this, [this](int cat) { openRecorder(0, cat); });
    connect(prodPage_, &ProductionPage::importRequested, this, [this] { library_->chooseFiles(); });
    connect(prodPage_, &ProductionPage::deleteRequested, this, &MainWindow::deleteItems);
    connect(prodPage_, &ProductionPage::measureRequested, this, [this](const QVector<int> &ids) {
        for (int id : ids)
            if (const Item it = db_->item(id); it.gainManual) db_->setItemGain(id, it.gainDb, false);
        loudness_->measure(ids);
        say(TR("%1 elem hangerejének mérése és beállítása a háttérben…").arg(ids.size()), 5000);
    });
}

void MainWindow::updateProductionOutput()
{
    const QString dev = routes_[Engine::Pfl];
    if (prodPage_) prodPage_->setOutputText(dev.isEmpty() ? TR("Alapértelmezett kimenet") : dev);
}

void MainWindow::openEditorFor(int itemId)
{
    const Item it = db_->item(itemId);
    if (!it.id) return;
    if (it.path.contains(QLatin1String("://"))) library_->editStream(itemId);
    else if (it.kind == QLatin1String("ad") || it.cartNo > 0 || it.noAudio()) openSpotEditor(itemId);
    else openItemEditor(itemId);
}

SpotEditor *MainWindow::openSpotEditor(int itemId)
{
    if (!spotEditor_) {
        SpotEditor::Backend b;
        b.replaceAudio = [this](int id, const QString &path) { return attachAudio(id, path); };
        b.record = [this](int id) { openRecorder(id, 0); };
        b.miniEditor = [this](int id) { openItemEditor(id); };
        b.externalEditor = [this](int id) {
            QString err;
            const bool ok = exted::open(db_, id, this, [this, id](const QString &changed) {
                if (changed.startsWith(QLatin1Char('!'))) say(TR("A külső szerkesztő nem indult el: %1").arg(changed.mid(1)), 8000);
                else if (!changed.isEmpty()) {
                    say(TR("A fájl megváltozott, a hossza frissült. A jelölőket érdemes átnézni."), 8000);
                    loudness_->measure({id});
                    if (spotEditor_ && spotEditor_->itemId() == id) spotEditor_->audioChanged();
                }
            }, &err);
            if (!ok) say(TR("A fájl nem érhető el: %1").arg(err), 8000);
        };
        b.externalReady = [] { return exted::configured(); };
        b.mixEditor = [this](int id) {
            for (int i = 0; i < rows_.size(); ++i) {
                const Row &r = rows_[i];
                if (r.item.id != id || (r.state != Row::Pending && r.state != Row::Cued && r.state != Row::Playing)) continue;
                const int next = nextPlayableAfter(i);
                if (next < 0) continue;
                mixPage_->selectEntries(r.id, rows_[next].id);
                showPage(2);
                return;
            }
            say(TR("Az elem most nincs a playlistben (vagy az utolsó): a Mix editor két egymás utáni elem átmenetét szerkeszti."), 9000);
        };
        b.measure = [this](int id) { loudness_->measure({id}); };
        b.gainFor = [this](double lufs, double peak) { return LoudnessScanner::gainFor(lufs, peak, loudness_->config()); };
        b.targetText = [this] { return i18n::locale().toString(loudness_->config().target, 'f', std::fmod(loudness_->config().target, 1.0) != 0 ? 1 : 0).replace(QLatin1Char('-'), QStringLiteral("−")) + QStringLiteral(" LUFS"); };
        spotEditor_ = new SpotEditor(db_, &engine_, b, itemId, this);
        spotEditor_->setAttribute(Qt::WA_DeleteOnClose);
        spotEditor_->setModal(false);
        connect(spotEditor_, &SpotEditor::previewStarting, this, [this] { stopOtherPreviews(spotEditor_); });
        connect(spotEditor_, &SpotEditor::saved, this, [this](int id) {
            onMixSaved({id});
            if (prodPage_) prodPage_->reload();
        });
        connect(spotEditor_, &SpotEditor::nextRequested, this, [this] { newSpot(true); });
        connect(spotEditor_, &SpotEditor::newVersionRequested, this, &MainWindow::newSpotVersion);
        connect(spotEditor_, &SpotEditor::cartRequested, this, &MainWindow::openCart);
    } else {
        spotEditor_->openItem(itemId);
    }
    spotEditor_->show();
    spotEditor_->raise();
    spotEditor_->activateWindow();
    return spotEditor_;
}

// Az elem új hangot kap (csere vagy az első hangja); a hangja nélkül kikapcsolva állt elem ezzel ütemezhető lesz.
bool MainWindow::attachAudio(int id, const QString &path)
{
    const Item before = db_->item(id);
    if (!library_->replaceAudio(id, path)) return false;
    if (before.noAudio()) db_->setItemsEnabled({id}, true);
    if (loudness_->config().measureNew) loudness_->measure({id});
    return true;
}

static QString pickAudio(QWidget *parent, const QString &title)
{
    const QString path = QFileDialog::getOpenFileName(parent, title, QSettings().value("ui/lastDir").toString(),
                                                      TR("Hangfájlok (*.%1);;Minden fájl (*)").arg(audioExtensions().join(" *.")));
    if (!path.isEmpty()) QSettings().setValue("ui/lastDir", QFileInfo(path).absolutePath());
    return path;
}

void MainWindow::newSpot(bool withFile)
{
    QString path, title, err;
    if (withFile) {
        path = pickAudio(this, TR("Új reklám hangfájlból"));
        if (path.isEmpty()) return;
        if (const int have = db_->itemIdByPath(path)) say(TR("Ez a fájl már a hangtárban van: „%1”.").arg(db_->item(have).title), 8000);
    } else {
        bool ok = false;
        title = QInputDialog::getText(this, TR("Új reklám hang nélkül"), TR("Cím"), QLineEdit::Normal, TR("Új reklám"), &ok).trimmed();
        if (!ok || title.isEmpty()) return;
    }
    const int id = spots::newSpot(db_, path, title, &err);
    if (!id) {
        QMessageBox::warning(this, TR("Új reklám"), err);
        return;
    }
    if (withFile && loudness_->config().measureNew) loudness_->measure({id});
    openSpotEditor(id);
    if (prodPage_) prodPage_->selectItem(id);
}

void MainWindow::newSpotVersion(int srcId, int how)
{
    if (!srcId) return;
    QString path, err;
    if (how == 0) {
        path = pickAudio(this, TR("Új változat hangja: %1").arg(db_->item(srcId).title));
        if (path.isEmpty()) return;
    }
    const int id = spots::newVersion(db_, srcId, path, &err);
    if (!id) {
        QMessageBox::warning(this, TR("Új változat"), err);
        return;
    }
    if (!path.isEmpty() && loudness_->config().measureNew) loudness_->measure({id});
    elog::info(QStringLiteral("Produkció"), QStringLiteral("Új változat: %1 „%2”").arg(db_->item(id).number(), db_->item(id).title));
    openSpotEditor(id);
    if (prodPage_) prodPage_->selectItem(id);
    if (how == 1) openRecorder(id, 0);
}

RecorderDialog *MainWindow::openRecorder(int targetId, int categoryId)
{
    if (recorder_) {
        if (recorder_->recording() || !recorder_->close()) {          // folyó vagy mentetlen felvétel: az marad elöl
            recorder_->raise();
            recorder_->activateWindow();
            return recorder_;
        }
    }
    auto *dlg = new RecorderDialog(db_, &engine_, targetId, categoryId, this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setModal(false);
    recorder_ = dlg;
    connect(dlg, &RecorderDialog::previewStarting, this, [this, dlg] { stopOtherPreviews(dlg); });
    connect(dlg, &RecorderDialog::saved, this, [this](int id, bool normalize) {
        if (normalize) loudness_->measure({id});
        say(TR("A felvétel a hangtárban van: „%1”.").arg(db_->item(id).title), 8000);
        if (prodPage_) prodPage_->selectItem(id);
    });
    connect(dlg, &RecorderDialog::recordedFor, this, [this](int id, const QString &path, bool normalize) {
        if (!attachAudio(id, path)) return;
        if (normalize) loudness_->measure({id});
        if (spotEditor_ && spotEditor_->itemId() == id) spotEditor_->audioChanged();
    });
    dlg->show();
    dlg->raise();
    dlg->activateWindow();
    return dlg;
}

// ---- Fejlesztői ellenőrzés (ETER_PROD124_TEST)

void MainWindow::prod124Test(const QString &dir, const QStringList &files)
{
    auto p = [](const QString &t) { std::printf("%s\n", qPrintable(t)); std::fflush(stdout); };
    auto wait = [](int ms) { QEventLoop l; QTimer::singleShot(ms, &l, &QEventLoop::quit); l.exec(); };
    resize(1500, 900);
    QString err;
    const int today = Item::dayKey(eter::today());
    // kampány és három változat
    const int s1 = db_->itemIdByPath(files.value(0)) ? db_->itemIdByPath(files.value(0)) : spots::newSpot(db_, files.value(0), QStringLiteral("Autósbolt, téli akció"), &err);
    db_->setItemsCategory({s1}, spots::adCategory(db_));
    db_->setItemTitleArtist(s1, QStringLiteral("Autósbolt, téli akció"), QString());
    AdCampaign c;
    c.name = QStringLiteral("Téli akció");
    c.client = QStringLiteral("Kovács Kft.");
    c.startDate = eter::today().addDays(-3);
    c.endDate = eter::today().addDays(20);
    for (int d = 0; d < 7; ++d) for (int h = 0; h < 24; ++h) c.set(d, h, 2);
    c.id = db_->saveAdCampaign(c);
    SpotEditor *e = openSpotEditor(s1);
    e->fillForTest([&](SpotEditor *x) {
        x->number_->setValue(1204);
        x->version_->setValue(1);
        x->campaign_->setCurrentIndex(x->campaign_->findData(c.id));
        x->talent_->setText(QStringLiteral("Nagy Eszter"));
        x->outCue_->setText(QStringLiteral("„…a körforgalomnál!”"));
        x->comment_->setPlainText(QStringLiteral("Hétvégén a rövid változat menjen."));
        x->coop_->setChecked(true);
        x->coopName_->setText(QStringLiteral("Gumi Nagyker Zrt."));
        x->coopPct_->setValue(40);
        x->fromOn_->setChecked(true);
        x->from_->setDate(eter::today().addDays(-3));
        x->fromT_->setTime(QTime(6, 0));
        x->untilOn_->setChecked(true);
        x->until_->setDate(eter::today().addDays(20));
        x->untilT_->setTime(QTime(22, 0));
        x->days_[6]->setChecked(false);
    });
    p(QStringLiteral("mentés: %1").arg(e->save()));
    loudness_->measure({s1});
    for (int i = 0; i < 100 && loudness_->pending(); ++i) wait(100);
    p(QStringLiteral("1. változat: ") + e->summaryForTest());
    const Item a = db_->item(s1);
    p(QStringLiteral("  adatbázis: %1 ügyfél=%2 bemondó=%3 partner=%4 %5% napok=%6 idő=%7 – %8 mért=%9")
          .arg(a.number(), a.client, a.talent, a.coopName).arg(a.coopPct).arg(a.validDays).arg(spots::timeText(a.validFrom, a.validFromMin), spots::timeText(a.validUntil, a.validUntilMin))
          .arg(QStringLiteral("%1 LUFS %2 dBTP → %3 dB").arg(a.lufs, 0, 'f', 1).arg(a.peakDb, 0, 'f', 1).arg(a.gainDb, 0, 'f', 1)));
    const int s2 = spots::newVersion(db_, s1, files.value(1), &err);
    const int s3 = spots::newVersion(db_, s1, QString(), &err);
    QStringList spotsNow;
    for (const AdCampaign &x : db_->adCampaigns())
        if (x.id == c.id) for (int id : x.spots) spotsNow << db_->item(id).number();
    p(QStringLiteral("új változatok: %1 %2 %3 | a kampányban: %4 | hang nélküli ütemezhető=%5").arg(db_->item(s2).number(), db_->item(s3).number(), err, spotsNow.join(QStringLiteral(", "))).arg(db_->item(s3).enabled));
    p(QStringLiteral("  a 2. változat adatai: %1 / %2 / jelölők %3 %4 / erősítés %5 / hossz %6").arg(db_->item(s2).client, db_->item(s2).talent).arg(db_->item(s2).cueInMs).arg(db_->item(s2).cueOutMs).arg(db_->item(s2).gainDb).arg(db_->item(s2).durationMs));
    // foglalt szám, hibás idő
    e->openItem(s2);
    e->version_->setValue(1);
    p(QStringLiteral("foglalt szám mentése (0 a jó): %1").arg(e->save()));
    e->version_->setValue(2);
    e->untilOn_->setChecked(true);
    e->until_->setDate(e->from_->date().addDays(-1));
    p(QStringLiteral("vége a kezdet előtt (0 a jó): %1").arg(e->save()));
    e->until_->setDate(eter::today());
    e->untilT_->setTime(QTime(23, 59));
    p(QStringLiteral("javítva (1 a jó): %1").arg(e->save()));
    // percre pontos érvényesség
    Item v = db_->item(s1);
    p(QStringLiteral("érvényes: első nap 05:59=%1 06:00=%2; utolsó nap 22:00=%3 22:01=%4").arg(v.validAt(v.validFrom, 359)).arg(v.validAt(v.validFrom, 360)).arg(v.validAt(v.validUntil, 1320) || !v.dayAllowed(v.validUntil)).arg(v.validAt(v.validUntil, 1321)));
    QDate sunday = eter::today();
    while (sunday.dayOfWeek() != 7) sunday = sunday.addDays(1);
    p(QStringLiteral("vasárnap (0 a jó): %1, hétfőn: %2").arg(v.validOn(Item::dayKey(sunday))).arg(v.validOn(Item::dayKey(sunday.addDays(1)))));
    // felvétel az üres változathoz, majd új elem
    e->openItem(s3);
    p(QStringLiteral("3. változat felvétel előtt: ") + e->summaryForTest());
    RecorderDialog *r = openRecorder(s3, 0);
    r->toggleForTest();
    wait(1200);
    r->grab().save(dir + "/felvevo.png");
    wait(1000);
    r->toggleForTest();
    p(QStringLiteral("felvétel: ") + r->statusForTest());
    r->grab().save(dir + "/felvevo2.png");
    r->saveForTest();
    for (int i = 0; i < 100 && (loudness_->pending() || i < 5); ++i) wait(100);
    p(QStringLiteral("3. változat felvétel után: %1 | hossz %2 | ütemezhető=%3 | erősítés %4").arg(e->summaryForTest()).arg(db_->item(s3).durationMs).arg(db_->item(s3).enabled).arg(db_->item(s3).gainDb));
    r = openRecorder(0, 0);
    r->setTitleForTest(QStringLiteral("Próba: felvétel/1"));
    r->toggleForTest();
    wait(1500);
    r->toggleForTest();
    r->saveForTest();
    wait(300);
    // a lap
    showPage(9);
    wait(700);
    for (const QString &x : prodPage_->rowsForTest()) p(QStringLiteral("  ") + x);
    prodPage_->selectItem(s1);
    e->openItem(s1);
    wait(800);
    grab().save(dir + "/produkcio.png");
    e->grab().save(dir + "/reklam.png");
    e->resize(900, 1500);
    wait(300);
    e->grab().save(dir + "/reklam_kicsi.png");
    prodPage_->setSearchForTest(QStringLiteral("1204-2"));
    p(QStringLiteral("keresés „1204-2”: %1").arg(prodPage_->rowsForTest().size()));
    prodPage_->setSearchForTest(QStringLiteral("kovács"));
    p(QStringLiteral("keresés „kovács”: %1").arg(prodPage_->rowsForTest().size()));
    prodPage_->setSearchForTest(QString());
    prodPage_->selectCategoryForTest(spots::adCategory(db_));
    p(QStringLiteral("Reklám kategória: %1").arg(prodPage_->rowsForTest().size()));
    // a hangerő a lejátszásban
    eter::Source &src = engine_.source(Engine::Pfl);
    src.load(db_->item(s1).path.toStdString());
    p(QStringLiteral("betöltött erősítés: %1 dB (adatbázis: %2)").arg(20 * std::log10(src.itemGain()), 0, 'f', 1).arg(db_->item(s1).gainDb));
    db_->setItemGain(s1, -6, true);
    db_->notifyItemAnalyzed(s1);
    p(QStringLiteral("kézi −6 dB után: %1 dB").arg(20 * std::log10(src.itemGain()), 0, 'f', 1));
    loudness_->measure({s1});
    for (int i = 0; i < 100 && loudness_->pending(); ++i) wait(100);
    p(QStringLiteral("újramérés a kézi értéket hagyja: %1").arg(db_->item(s1).gainDb));
    src.unload();
    // a reklámtervező a kikapcsolt napot és az órát figyelembe veszi
    QHash<int, QVector<int>> places;
    for (int h = 0; h < 24; ++h) places[h] = {15, 45};
    db_->setAdPlaces(0, places);
    auto plan = [&, s2, s3](const QDateTime &hour) {
        AdPlanner pl(db_);
        QStringList out;
        for (const AdBlockPlan &b : pl.planHour(hour, {s2, s3}))
            for (const auto &x : b.spots) out << QStringLiteral(":%1 %2").arg(b.minute).arg(db_->item(x.itemId).number());
        return out.join(QStringLiteral(", "));
    };
    db_->setItemValidity(s1, today, today, 0, 12 * 60 + 30);
    p(QStringLiteral("terv 12 óra (12:30-ig érvényes): %1 | 13 óra: %2").arg(plan(eter::at(eter::today(), QTime(12, 0))), plan(eter::at(eter::today(), QTime(13, 0)))));
    showPage(0);
}
