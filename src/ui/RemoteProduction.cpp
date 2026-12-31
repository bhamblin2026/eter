// A távoli szerkesztő Produkció lapja: a stúdió Reklámszerkesztője, Elemszerkesztője és Hangfelvétele a másolaton dolgozik, a
// módosítás és az új hang a playoutra megy (net/RemoteSync). A mérés és a törlés a playouton fut le.
#include "RemoteEditor.h"
#include "ItemEditor.h"
#include "Library.h"
#include "MixEditorPage.h"
#include "ProductionPage.h"
#include "RecorderDialog.h"
#include "SpotEditor.h"
#include "audio/Decoder.h"
#include "audio/Engine.h"
#include "core/LoudnessScanner.h"
#include "i18n.h"
#include "net/AudioFetcher.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QJsonArray>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QSettings>
#include <QStatusBar>
#include <QTimer>
#include <cmath>

using eter::Engine;

void RemoteEditorWindow::setupProduction()
{
    prod_->setOutputText(TR("ennek a gépnek az alapértelmezett kimenete"));
    prod_->setRemote([this](const Item &it) { return placeText(it); },
                     [this](int id, std::function<void()> ready) {
                         if (fetcher_->ready(id, db_->item(id).path)) return true;
                         withAudio(id, std::move(ready));
                         return false;
                     });
    connect(prod_, &ProductionPage::message, this, [this](const QString &m) { say(m); });
    connect(prod_, &ProductionPage::previewStarting, this, [this] { stopOtherPreviews(prod_); });
    connect(prod_, &ProductionPage::editRequested, this, &RemoteEditorWindow::openEditorFor);
    connect(prod_, &ProductionPage::newSpotRequested, this, &RemoteEditorWindow::newSpot);
    connect(prod_, &ProductionPage::newVersionRequested, this, &RemoteEditorWindow::newSpotVersion);
    connect(prod_, &ProductionPage::recordRequested, this, [this](int cat) { openRecorder(0, cat); });
    connect(prod_, &ProductionPage::importRequested, this, [this] {
        const QStringList files = QFileDialog::getOpenFileNames(this, TR("Feltöltés a playoutra"), QSettings().value("ui/lastDir").toString(),
                                                                TR("Hangfájlok (*.%1);;Minden fájl (*)").arg(audioExtensions().join(" *.")));
        if (files.isEmpty()) return;
        QSettings().setValue("ui/lastDir", QFileInfo(files.first()).absolutePath());
        uploadPaths(files, -1);
    });
    connect(prod_, &ProductionPage::deleteRequested, this, &RemoteEditorWindow::confirmErase);
    connect(prod_, &ProductionPage::measureRequested, this, &RemoteEditorWindow::measure);
    connect(library_, &LibraryPanel::editRequested, this, &RemoteEditorWindow::openEditorFor);
    {
        auto *edit = new QAction(library_);                // a hangtárban kijelölt elem, mint a főablakban
        edit->setShortcut(QKeySequence(Qt::Key_F2));
        edit->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        connect(edit, &QAction::triggered, this, [this] { if (const int id = library_->currentItem().id) openEditorFor(id); });
        library_->addAction(edit);
    }
    connect(library_, &LibraryPanel::deleteRequested, this, &RemoteEditorWindow::confirmErase);

    mirror_->setUploader([this](const QString &local, const QString &title, std::function<void(const QString &, const QString &)> done) {
        if (!client_->can(QStringLiteral("upload"))) {
            done({}, TR("Nincs jogod fájlt feltölteni a playoutra."));
            return;
        }
        UploadJob j;
        j.local = local;
        j.title = title;
        j.fileOnly = true;
        j.fileDone = std::move(done);
        uploads_.push_back(j);
        if (uploads_.size() == 1) nextUpload();
    });
    connect(mirror_, &remsync::Mirror::audioStored, fetcher_, &AudioFetcher::adopt);
    connect(mirror_, &remsync::Mirror::itemRenumbered, this, [this](int before, int now) {
        // A nyitott ablakok ugyanazt az elemet szerkesztik tovább, az új azonosítójával.
        if (spotEditor_) spotEditor_->renumbered(before, now);
        if (itemEditor_) itemEditor_->renumbered(before, now);
        if (recorder_) recorder_->renumbered(before, now);
        mix_->renumbered();
    });
}

// Hol van az elem hangja.
QString RemoteEditorWindow::placeText(const Item &it) const
{
    if (it.noAudio()) return QStringLiteral("–");
    if (it.path.contains(QLatin1String("://"))) return TR("élő forrás");
    if (const int p = downloading_.value(it.id, -1); p >= 0) return TR("letöltés %1%").arg(p);
    if (fetcher_->inCache(it.path)) return fetcher_->has(it.id) ? TR("itt is megvan") : TR("a playouton");
    if (!uploads_.isEmpty() && uploads_.first().local == it.path) return TR("feltöltés %1%").arg(uploads_.first().size ? int(100 * uploads_.first().sent / uploads_.first().size) : 0);
    const QString remote = mirror_->remotePath(it.id);
    if (remote.isEmpty() || mapPath(it.id, remote) != it.path) return TR("feltöltésre vár");
    return TR("közös mappa");
}

void RemoteEditorWindow::withAudio(int itemId, std::function<void()> then, bool anyway)
{
    const Item it = db_->item(itemId);
    if (!it.hasAudioFile() || fetcher_->ready(itemId, it.path)) {
        then();
        return;
    }
    say(TR("A hang letöltése a playoutról: %1").arg(it.title), 60000);
    fetcher_->fetch(itemId, [this, then = std::move(then), anyway, title = it.title](bool ok, const QString &err) {
        if (ok) statusBar()->clearMessage();
        else say(TR("A hang nem tölthető le (%1): %2").arg(title, err), 10000);
        if (ok || anyway) QTimer::singleShot(0, this, then);
    });
}

// Egyszerre csak egy előhallgatás szólhat; `keep` az, amelyik most indul.
void RemoteEditorWindow::stopOtherPreviews(QObject *keep)
{
    if (libPreview_) {
        engine_->source(Engine::Pfl).stop();
        libPreview_ = false;
    }
    if (keep != mix_) mix_->stopPreview();
    if (prod_ && keep != prod_) prod_->releasePreview();
    if (itemEditor_ && keep != itemEditor_) itemEditor_->releasePreview();
    if (spotEditor_ && keep != spotEditor_) spotEditor_->releasePreview();
    if (recorder_ && keep != recorder_) recorder_->releasePreview();
}

void RemoteEditorWindow::openEditorFor(int itemId)
{
    const Item it = db_->item(itemId);
    if (!it.id) return;
    if (it.path.contains(QLatin1String("://"))) {
        say(TR("Az élő források (stream, vonalbemenet) a playouton állíthatók be."));
        return;
    }
    withAudio(itemId, [this, itemId] {
        const Item now = db_->item(itemId);
        if (!now.id) return;
        if (now.kind == QLatin1String("ad") || now.cartNo > 0 || now.noAudio()) openSpotEditor(itemId);
        else openItemEditor(itemId);
    }, true);
}

ItemEditorDialog *RemoteEditorWindow::openItemEditor(int itemId)
{
    if (itemEditor_ && itemEditor_->itemId() == itemId) {
        itemEditor_->raise();
        itemEditor_->activateWindow();
        return itemEditor_;
    }
    if (itemEditor_) {
        itemEditor_->close();
        if (itemEditor_ && itemEditor_->isVisible()) return itemEditor_;
    }
    auto *dlg = new ItemEditorDialog(db_, engine_, itemId, this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    itemEditor_ = dlg;
    connect(dlg, &ItemEditorDialog::saved, this, [this](int id) {
        mirror_->flushSoon();
        rebuildPairs();
        if (spotEditor_ && spotEditor_->itemId() == id) spotEditor_->audioChanged();
        say(TR("Az elem adatai és jelölőpontjai elmentve."), 5000);
    });
    connect(dlg, &ItemEditorDialog::previewStarting, this, [this, dlg] { stopOtherPreviews(dlg); });
    dlg->setModal(false);
    dlg->show();
    dlg->raise();
    dlg->activateWindow();
    return dlg;
}

SpotEditor *RemoteEditorWindow::openSpotEditor(int itemId)
{
    if (!spotEditor_) {
        const QJsonObject l = client_->info().value("loudness").toObject();
        LoudnessScanner::Config cfg;
        cfg.target = l.value("target").toDouble(cfg.target);
        cfg.maxPeak = l.value("peak").toDouble(cfg.maxPeak);
        SpotEditor::Backend b;
        b.replaceAudio = [this](int id, const QString &path) { return attachAudio(id, path); };
        b.record = [this](int id) { openRecorder(id, 0); };
        b.miniEditor = [this](int id) { openItemEditor(id); };
        b.externalEditor = [](int) {};
        b.externalReady = [] { return false; };
        b.mixEditor = [this](int id) {
            for (int i = 0; i < rows_.size(); ++i) {
                if (rows_[i].entry.item.id != id || !live(i)) continue;
                for (int j = i + 1; j < rows_.size(); ++j)
                    if (live(j) && !overlayActive(j)) {
                        mix_->selectEntries(rows_[i].entry.id, rows_[j].entry.id);
                        showPage(Mix);
                        raise();
                        return;
                    }
            }
            say(TR("Az elem most nincs a playlistben (vagy az utolsó): a Mix editor két egymás utáni elem átmenetét szerkeszti."), 9000);
        };
        b.measure = [this](int id) { measure({id}); };
        b.gainFor = [cfg](double lufs, double peak) { return LoudnessScanner::gainFor(lufs, peak, cfg); };
        b.targetText = [cfg] { return i18n::locale().toString(cfg.target, 'f', std::fmod(cfg.target, 1.0) != 0 ? 1 : 0).replace(QLatin1Char('-'), QStringLiteral("−")) + QStringLiteral(" LUFS"); };
        spotEditor_ = new SpotEditor(db_, engine_, b, itemId, this);
        spotEditor_->setAttribute(Qt::WA_DeleteOnClose);
        spotEditor_->setModal(false);
        connect(spotEditor_, &SpotEditor::previewStarting, this, [this] { stopOtherPreviews(spotEditor_); });
        connect(spotEditor_, &SpotEditor::saved, this, [this](int) {
            mirror_->flushSoon();
            prod_->reload();
        });
        connect(spotEditor_, &SpotEditor::nextRequested, this, [this] { newSpot(true); });
        connect(spotEditor_, &SpotEditor::newVersionRequested, this, &RemoteEditorWindow::newSpotVersion);
        if (auto *b = spotEditor_->findChild<QPushButton *>(QStringLiteral("spotRotation"))) b->hide();   // a rotáció a stúdióban állítható
    } else {
        spotEditor_->openItem(itemId);
    }
    spotEditor_->show();
    spotEditor_->raise();
    spotEditor_->activateWindow();
    return spotEditor_;
}

// Új hang az elemhez: itt azonnal használható, a playoutra a háttérben töltődik fel.
bool RemoteEditorWindow::attachAudio(int id, const QString &path)
{
    if (!client_->can(QStringLiteral("upload"))) {
        say(TR("Nincs jogod fájlt feltölteni a playoutra."));
        return false;
    }
    const Item before = db_->item(id);
    if (!library_->replaceAudio(id, path)) return false;
    if (before.noAudio()) db_->setItemsEnabled({id}, true);
    mirror_->flushSoon();
    return true;
}

static QString pickAudio(QWidget *parent, const QString &title)
{
    const QString path = QFileDialog::getOpenFileName(parent, title, QSettings().value("ui/lastDir").toString(),
                                                      TR("Hangfájlok (*.%1);;Minden fájl (*)").arg(audioExtensions().join(" *.")));
    if (!path.isEmpty()) QSettings().setValue("ui/lastDir", QFileInfo(path).absolutePath());
    return path;
}

void RemoteEditorWindow::newSpot(bool withFile)
{
    QString path, title, err;
    if (withFile) {
        path = pickAudio(this, TR("Új reklám hangfájlból"));
        if (path.isEmpty()) return;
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
    mirror_->flushSoon();
    openSpotEditor(id);
    prod_->selectItem(id);
}

void RemoteEditorWindow::newSpotVersion(int srcId, int how)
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
    mirror_->flushSoon();
    openSpotEditor(id);
    prod_->selectItem(id);
    if (how == 1) openRecorder(id, 0);
}

RecorderDialog *RemoteEditorWindow::openRecorder(int targetId, int categoryId)
{
    if (!client_->can(QStringLiteral("upload"))) {
        say(TR("Nincs jogod fájlt feltölteni a playoutra."));
        return nullptr;
    }
    if (recorder_ && (recorder_->recording() || !recorder_->close())) {          // folyó vagy mentetlen felvétel: az marad elöl
        recorder_->raise();
        recorder_->activateWindow();
        return recorder_;
    }
    auto *dlg = new RecorderDialog(db_, engine_, targetId, categoryId, this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setModal(false);
    recorder_ = dlg;
    connect(dlg, &RecorderDialog::previewStarting, this, [this, dlg] { stopOtherPreviews(dlg); });
    connect(dlg, &RecorderDialog::saved, this, [this](int id, bool normalize) {
        if (normalize) measure({id});
        say(TR("A felvétel elkészült, és feltöltődik a playoutra: „%1”.").arg(db_->item(id).title));
        mirror_->flushSoon();
        prod_->selectItem(id);
    });
    connect(dlg, &RecorderDialog::recordedFor, this, [this](int id, const QString &path, bool normalize) {
        if (!attachAudio(id, path)) return;
        if (normalize) measure({id});
        if (spotEditor_ && spotEditor_->itemId() == id) spotEditor_->audioChanged();
    });
    dlg->show();
    dlg->raise();
    dlg->activateWindow();
    return dlg;
}

// A hangerőt a playout méri: az új elemnél akkor, amikor a hangja már ott van.
void RemoteEditorWindow::measure(const QVector<int> &ids)
{
    for (int id : ids)
        mirror_->whenSynced(id, [this](int now) { send(QStringLiteral("measure"), QJsonObject{{"items", QJsonArray{now}}}); });
    say(TR("%1 elem hangerejének mérése és beállítása a háttérben…").arg(ids.size()), 5000);
}

void RemoteEditorWindow::confirmErase(const QVector<int> &ids)
{
    if (ids.isEmpty()) return;
    if (!client_->ready()) {
        say(TR("Törölni csak a playouthoz kapcsolódva lehet."));
        return;
    }
    QMessageBox box(QMessageBox::Question, TR("Törlés: %1 elem").arg(ids.size()),
                    ids.size() == 1 ? TR("Törlöd a playout hangtárából: „%1”?").arg(db_->item(ids.first()).title) : TR("Törlöd a kijelölt %1 elemet a playout hangtárából?").arg(ids.size()),
                    QMessageBox::Yes | QMessageBox::Cancel, this);
    box.setInformativeText(TR("Ami a playlistben vagy egy futó kampányban szerepel, megmarad."));
    box.setDefaultButton(QMessageBox::Cancel);
    box.button(QMessageBox::Yes)->setText(TR("Törlés"));
    auto *trash = new QCheckBox(TR("A hangfájl is, a playout gép Kukájába"));
    box.setCheckBox(trash);
    if (box.exec() != QMessageBox::Yes) return;
    if (spotEditor_ && ids.contains(spotEditor_->itemId()) && !spotEditor_->close()) return;
    if (itemEditor_ && ids.contains(itemEditor_->itemId()) && !itemEditor_->close()) return;
    stopOtherPreviews(nullptr);
    requestErase(ids, trash->isChecked());
}

void RemoteEditorWindow::requestErase(const QVector<int> &ids, bool trash)
{
    QJsonArray a;
    for (int id : ids) a.push_back(id);
    send(QStringLiteral("erase"), QJsonObject{{"items", a}, {"trash", trash}}, [this](const QJsonObject &r) {
        if (!r.value("ok").toBool()) return;
        QString msg = TR("%1 elem törölve a hangtárból.").arg(r.value("removed").toInt());
        if (const int n = r.value("trashed").toInt()) msg += QLatin1Char(' ') + TR("%1 fájl a Kukában.").arg(n);
        if (const int n = r.value("kept").toInt()) msg += QLatin1Char(' ') + TR("%1 elem megmaradt: a playlistben vagy egy futó kampányban szerepel.").arg(n);
        if (!r.value("problems").toArray().isEmpty()) msg += QLatin1Char(' ') + TR("Nem minden hangfájl került a Kukába.");
        say(msg, 12000);
    });
}

// ---- ha a stúdióban is ugyanazt módosították

void RemoteEditorWindow::askConflict(const remsync::Mirror::Conflict &c)
{
    if (remsync::barConflict(c.table) && !conflictAnswer) {
        // A Napló ütközései a sávban várnak a döntésre; ugyanannak a sémának a többi része egy kérdés.
        for (remsync::Mirror::Conflict &x : schedConflicts_)
            if (x.title == c.title && !c.title.isEmpty()) {
                x.also.push_back({c.table, c.key});
                x.also += c.also;
                x.fields += c.fields;
                updateConflicts();
                return;
            }
        schedConflicts_.push_back(c);
        updateConflicts();
        return;
    }
    if (conflictAnswer) {
        mirror_->resolve(c, conflictAnswer == 2);
        return;
    }
    QStringList lines;
    bool more = c.fields.isEmpty();
    for (const auto &f : c.fields) {
        const QString n = remsync::fieldLabel(f.column);
        if (n.isEmpty()) {
            more = true;
            continue;
        }
        auto text = [&](const QVariant &v) {
            const QString t = f.column == QLatin1String("category_id") ? db_->categoryPath(v.toInt()) : v.toString();
            return t.isEmpty() ? TR("(üres)") : t.left(60);
        };
        lines << QStringLiteral("%1: „%2” – %3: „%4”").arg(n, text(f.theirs), TR("nálad"), text(f.mine));
    }
    if (more && !lines.isEmpty()) lines << TR("és más adatok");
    QMessageBox box(QMessageBox::Warning, TR("A stúdióban is módosították"),
                    TR("„%1”: ezt közben a stúdióban (vagy egy másik szerkesztőben) is módosították. A te változatod még nem került be.").arg(c.title), QMessageBox::NoButton, this);
    box.setInformativeText(lines.join(QLatin1Char('\n')));
    auto *theirs = box.addButton(TR("Az övé marad"), QMessageBox::RejectRole);
    auto *mine = box.addButton(TR("Az enyém kerüljön be"), QMessageBox::AcceptRole);
    box.setDefaultButton(theirs);
    box.exec();
    mirror_->resolve(c, box.clickedButton() == mine);
}

// A nyitott szerkesztőablak elemét másutt módosították: mentetlen adat nélkül az új adatokkal nyílik újra.
void RemoteEditorWindow::changedElsewhere(const QSet<int> &ids)
{
    if (spotEditor_ && ids.contains(spotEditor_->itemId())) {
        const QString title = db_->item(spotEditor_->itemId()).title;
        if (!spotEditor_->dirty()) {
            spotEditor_->reloadItem();
            say(TR("„%1”: a stúdióban módosították, az ablak az új adatokat mutatja.").arg(title), 10000);
        } else if (conflictAnswer == 1
                   || (!conflictAnswer && QMessageBox::question(spotEditor_, TR("A stúdióban is módosították"),
                                                                TR("„%1”: ezt közben a stúdióban is módosították. Betöltsem az új adatokat? A mentetlen módosításaid elvesznek.\n\n"
                                                                   "Ha nem, a mentésed felülírja a stúdió adatait.").arg(title),
                                                                QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)) {
            if (spotEditor_) spotEditor_->reloadItem();
        }
    }
    if (itemEditor_ && ids.contains(itemEditor_->itemId())) {
        const int id = itemEditor_->itemId();
        if (!itemEditor_->dirty()) {
            itemEditor_->close();
            QTimer::singleShot(0, this, [this, id] { if (!itemEditor_) openItemEditor(id); });
        }
        say(TR("„%1”: a stúdióban is módosították.").arg(db_->item(id).title), 10000);
    }
}

// ---- Fejlesztői ellenőrzés (ETER_SYNC126_TEST: mappa; ETER_SYNC126_ROLE: a = a teljes forgatókönyv, b = a „másik” szerkesztő, c = jog nélkül)

#include <QCryptographicHash>
#include <QEventLoop>
#include <QFile>

void RemoteEditorWindow::sync126Test(const QString &dir, const QStringList &files)
{
    const QString role = qEnvironmentVariable("ETER_SYNC126_ROLE", "a");
    auto p = [&](const QString &t) { std::printf("[%s] %s\n", qPrintable(role), qPrintable(t)); std::fflush(stdout); };
    auto wait = [](int ms) { QEventLoop l; QTimer::singleShot(ms, &l, &QEventLoop::quit); l.exec(); };
    auto until = [&](const std::function<bool()> &f, int ms) { for (int t = 0; t < ms && !f(); t += 50) wait(50); return f(); };
    auto hash = [](const QString &f) { QFile x(f); return x.open(QIODevice::ReadOnly) ? QCryptographicHash::hash(x.readAll(), QCryptographicHash::Md5).toHex().left(8) : QByteArray("nincs"); };
    auto touch = [&](const char *n) { QFile f(dir + QLatin1Char('/') + QLatin1String(n)); f.open(QIODevice::WriteOnly); };
    auto seen = [&](const char *n) { return QFileInfo::exists(dir + QLatin1Char('/') + QLatin1String(n)); };
    auto byTitle = [&](const QString &t) { for (const Item &i : db_->items()) if (i.title == t) return i; return Item(); };
    auto flushed = [&](const char *what) { const bool ok = until([&] { return mirror_->pending() == 0; }, 15000); p(QStringLiteral("%1: átment=%2").arg(QString::fromUtf8(what)).arg(ok)); };
    auto dump = [&](const char *when) {
        QStringList l;
        for (const Item &i : db_->items()) l << QStringLiteral("%1:%2/%3").arg(i.id).arg(i.title, i.client);
        l.sort();
        p(QStringLiteral("%1 elemek: %2").arg(QString::fromUtf8(when), l.join(QStringLiteral(" | "))));
    };
    connect(mirror_, &remsync::Mirror::refused, this, [p](const QString &w) { p(QStringLiteral("elutasítva: ") + w); });
    connect(mirror_, &remsync::Mirror::conflict, this, [p](const remsync::Mirror::Conflict &c) {
        QStringList f;
        for (const auto &x : c.fields) f << QStringLiteral("%1: itt „%2”, ott „%3”").arg(x.column, x.mine.toString(), x.theirs.toString());
        p(QStringLiteral("ütközés: %1 „%2” [%3]").arg(c.table, c.title, f.join(QStringLiteral("; "))));
    });
    connect(mirror_, &remsync::Mirror::itemRenumbered, this, [p](int a, int b) { p(QStringLiteral("új azonosító: %1 → %2").arg(a).arg(b)); });
    connect(client_, &remote::Client::failed, this, [p](const QString &w) { p(QStringLiteral("nem sikerült: ") + w); });
    QElapsedTimer copyTime;
    copyTime.start();
    int rtt = 0;
    connect(client_, &remote::Client::pinged, this, [&rtt](int ms) { rtt = std::max(rtt, ms); });
    if (!until([&] { return mirror_->synced(); }, 60000)) {
        p(QStringLiteral("NINCS MÁSOLAT"));
        return;
    }
    if (role == QLatin1String("e")) p(QStringLiteral("a másolat ideje: %1 ms, a playout leglassabb válasza %2 ms").arg(copyTime.elapsed()).arg(rtt));
    p(QStringLiteral("másolat: %1 elem, %2 kategória, %3 kampány; jogok: %4; ujjlenyomat %5").arg(db_->itemCount()).arg(db_->categories().size()).arg(db_->adCampaigns().size())
          .arg(client_->perms().join(QLatin1Char(',')), client_->fingerprint()));
    const QString first = QFileInfo(files.value(0)).completeBaseName(), second = QFileInfo(files.value(1)).completeBaseName();
    const Item one = byTitle(first), two = byTitle(second);
    disconnect(client_, &remote::Client::pinged, this, nullptr);
    connect(client_, &remote::Client::pinged, this, [this] { updateBanner(); });
    if (role == QLatin1String("c")) {
        db_->setItemTitleArtist(one.id, QStringLiteral("Tiltott cím"), QString());
        db_->notifyItemsChanged();
        flushed("jog nélküli módosítás");
        wait(500);
        p(QStringLiteral("a cím maradt: %1").arg(db_->item(one.id).title));
        db_->setItemCueIn(one.id, 700);
        db_->notifyItemsChanged();
        flushed("kezdőpont (mix jog)");
        p(QStringLiteral("kezdőpont: %1").arg(db_->item(one.id).cueInMs));
        requestErase({one.id}, false);
        wait(500);
        p(QStringLiteral("Produkció lap látszik: %1").arg(tabs_->button(Production)->isVisibleTo(this)));
        dump("végén");
        return;
    }
    if (role == QLatin1String("e")) {
        // Nagy hangtár: mennyi idő egy módosítás oda-vissza, és mennyit áll közben a felület.
        QElapsedTimer t;
        qint64 worst = 0, last = 0;
        QTimer beat;
        t.start();
        connect(&beat, &QTimer::timeout, this, [&] { worst = std::max(worst, t.elapsed() - last); last = t.elapsed(); });
        beat.start(5);
        showPage(Production);
        wait(1500);
        for (int i = 0; i < 3; ++i) {
            worst = 0;
            const qint64 t0 = t.elapsed();
            db_->setItemGain(one.id, -1 - i, true);
            db_->notifyItemAnalyzed(one.id);
            mirror_->flushSoon();
            wait(20);
            until([&] { return mirror_->pending() == 0; }, 10000);
            const qint64 t1 = t.elapsed();
            wait(800);
            p(QStringLiteral("módosítás: %1 ms oda-vissza, a felület leghosszabb megállása %2 ms").arg(t1 - t0).arg(worst));
        }
        return;
    }
    if (role == QLatin1String("shot")) {
        resize(1466, 900);
        wait(1500);
        grab().save(dir + QStringLiteral("/remote-editor.png"));
        showPage(Production);
        wait(500);
        grab().save(dir + QStringLiteral("/remote-production.png"));
        return;
    }
    if (role == QLatin1String("d")) {
        // Rossz hálózat: közben egy közvetítő újra és újra elvágja a kapcsolatot. A végén minden módosítás egyszer legyen meg.
        connect(client_, &remote::Client::lost, this, [p](const QString &) { p(QStringLiteral("megszakadt")); });
        QString err;
        for (int i = 0; i < 40; ++i) {
            db_->setItemGain(one.id, -0.1 * i, true);
            db_->setItemTitleArtist(two.id, QStringLiteral("cím %1").arg(i), QString());
            if (i % 5 == 0) {
                const QString f = QStringLiteral("%1/uj-%2.wav").arg(dir).arg(i);
                QFile::copy(files.value(2), f);
                spots::newSpot(db_, f, QStringLiteral("új %1").arg(i), &err);
            }
            db_->notifyItemsChanged();
            wait(300);
        }
        const bool ok = until([&] { return online_ && mirror_->synced() && mirror_->pending() == 0; }, 40000);
        p(QStringLiteral("minden átment=%1").arg(ok));
        dump("végén");
        return;
    }
    if (role == QLatin1String("b")) {
        touch("b-kesz");
        until([&] { return seen("a-levalt"); }, 60000);
        db_->setItemTitleArtist(two.id, QStringLiteral("Péter címe"), QString());
        db_->notifyItemsChanged();
        QString err;
        const int id = spots::newSpot(db_, files.value(3), QStringLiteral("Péter új eleme"), &err);
        p(QStringLiteral("új elem itt: %1 %2").arg(id).arg(err));
        flushed("péter módosításai");
        touch("b-atment");
        until([&] { return seen("a-vege"); }, 60000);
        wait(800);
        dump("végén");
        return;
    }
    // hang a kapcsolaton át
    int tries = 0;
    p(QStringLiteral("hang helye: %1 (%2)").arg(one.path.section(QLatin1Char('/'), -3), placeText(one)));
    bool got = false;
    fetcher_->fetch(one.id, [&](bool ok, const QString &e) { got = true; p(QStringLiteral("letöltve=%1 %2").arg(ok).arg(e)); });
    until([&] { return got; }, 15000);
    p(QStringLiteral("  azonos: %1 (%2)").arg(hash(db_->item(one.id).path) == hash(files.value(0))).arg(placeText(db_->item(one.id))));
    got = false;
    fetcher_->fetch(one.id, [&](bool, const QString &) { got = true; ++tries; });
    p(QStringLiteral("  másodszor azonnal: %1").arg(got));
    // meglévő elem adatai
    db_->setItemTitleArtist(one.id, QStringLiteral("Átnevezett szám"), QStringLiteral("Anna"));
    db_->setItemGain(one.id, -3.5, true);
    db_->setItemValidity(one.id, 20270101, 20270201, 360, 1320);
    db_->notifyItemsChanged();
    flushed("adatok");
    // új reklám feltöltéssel, szerkesztővel, kampánnyal
    QString err;
    const int s1 = spots::newSpot(db_, files.value(2), QStringLiteral("Autósbolt, téli akció"), &err);
    SpotEditor *e = openSpotEditor(s1);
    e->number_->setValue(1204);
    e->version_->setValue(1);
    e->client_->setCurrentText(QStringLiteral("Kovács Kft."));
    if (e->campaign_->count() > 1) e->campaign_->setCurrentIndex(1);
    p(QStringLiteral("mentés: %1").arg(e->save()));
    p(QStringLiteral("  hol: %1").arg(placeText(db_->item(s1))));
    flushed("új reklám");
    p(QStringLiteral("  hol: %1; a playouton: %2").arg(placeText(db_->item(s1)), QFileInfo(mirror_->remotePath(s1)).fileName()));
    const int s2 = spots::newVersion(db_, s1, QString(), &err);
    flushed("új változat hang nélkül");
    p(QStringLiteral("  %1 ütemezhető=%2").arg(db_->item(s2).number()).arg(db_->item(s2).enabled));
    p(QStringLiteral("hang hozzá: %1").arg(attachAudio(s2, files.value(4))));
    flushed("hang hozzá");
    p(QStringLiteral("  %1 hossz=%2 ütemezhető=%3 %4").arg(db_->item(s2).number()).arg(db_->item(s2).durationMs).arg(db_->item(s2).enabled).arg(placeText(db_->item(s2))));
    measure({s2});
    until([&] { return db_->item(s2).measured(); }, 8000);
    p(QStringLiteral("  a playout mérte: %1 LUFS, %2 dB").arg(db_->item(s2).lufs, 0, 'f', 1).arg(db_->item(s2).gainDb, 0, 'f', 1));
    // felvétel
    if (RecorderDialog *r = openRecorder(0, 0)) {
        r->setTitleForTest(QStringLiteral("Anna felvétele"));
        r->toggleForTest();
        wait(1500);
        r->toggleForTest();
        r->saveForTest();
    }
    flushed("felvétel");
    p(QStringLiteral("  %1 %2 ms, %3").arg(byTitle(QStringLiteral("Anna felvétele")).title).arg(byTitle(QStringLiteral("Anna felvétele")).durationMs).arg(placeText(byTitle(QStringLiteral("Anna felvétele")))));
    e->close();
    resize(1440, 860);
    showPage(Control);
    wait(500);
    grab().save(dir + QStringLiteral("/vezerlo.png"));
    // megszakadt kapcsolat, közben Péter ugyanazt módosítja és új elemet vesz fel
    until([&] { return seen("b-kesz"); }, 20000);
    client_->disconnectFromHost();
    emit client_->lost(QStringLiteral("próba"));
    retry_->stop();
    db_->setItemTitleArtist(two.id, QStringLiteral("Anna címe"), QString());
    db_->setItemGain(two.id, -1.5, true);
    db_->notifyItemsChanged();
    const int off = spots::newSpot(db_, files.value(5), QStringLiteral("Kapcsolat nélkül"), &err);
    SpotEditor *e2 = openSpotEditor(off);
    p(QStringLiteral("kapcsolat nélkül: új elem %1, vár: %2, %3").arg(off).arg(mirror_->pending()).arg(placeText(db_->item(off))));
    showPage(Production);
    wait(500);
    grab().save(dir + QStringLiteral("/produkcio.png"));
    touch("a-levalt");
    until([&] { return seen("b-atment"); }, 20000);
    conflictAnswer = 2;
    client_->setKeyCache(target_.salt, target_.key);
    client_->connectTo(target_.host, target_.port, target_.user, target_.password);
    until([&] { return mirror_->synced(); }, 15000);
    flushed("kapcsolat nélküli módosítások");
    wait(500);
    p(QStringLiteral("a nyitott ablak eleme: %1 „%2”").arg(e2->itemId()).arg(db_->item(e2->itemId()).title));
    p(QStringLiteral("a kettős cím: %1 (%2 dB)").arg(db_->item(two.id).title).arg(db_->item(two.id).gainDb));
    e2->talent_->setText(QStringLiteral("Nagy Eszter"));
    p(QStringLiteral("mentés az új azonosítóval: %1").arg(e2->save()));
    flushed("mentés");
    e2->grab().save(dir + QStringLiteral("/reklam.png"));
    e2->close();
    // törlés: a playlistben lévő marad
    requestErase({byTitle(QStringLiteral("Anna felvétele")).id, one.id}, false);
    until([&] { return !byTitle(QStringLiteral("Anna felvétele")).id; }, 5000);
    p(QStringLiteral("törlés után: %1").arg(statusBar()->currentMessage()));
    showPage(Mix);
    if (rows_.size() > 1) mix_->selectEntries(rows_[0].entry.id, rows_[1].entry.id);
    wait(2500);
    grab().save(dir + QStringLiteral("/mix.png"));
    showPage(Production);
    wait(500);
    grab().save(dir + QStringLiteral("/produkcio2.png"));
    touch("a-vege");
    wait(500);
    dump("végén");
}
