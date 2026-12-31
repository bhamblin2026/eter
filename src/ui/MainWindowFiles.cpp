// A főablak: hiányzó fájlok ellenőrzése (a playlist várakozó elemei és a teljes hangtár).
#include "MainWindow.h"
#include "audio/FileTags.h"
#include "core/TagSync.h"
#include "Widgets.h"
#include "core/FileCheck.h"
#include "i18n.h"
#include "net/Remote.h"
#include "PlayerWidget.h"
#include "PlaylistTable.h"
#include "Theme.h"

#include "core/ErrorLog.h"
#include "core/FolderWatch.h"

#include <QDialog>
#include <QDir>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QSettings>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

static QString fmtTime(qint64 ms)
{
    const qint64 s = (ms + 500) / 1000;
    return s >= 3600 ? QStringLiteral("%1:%2:%3").arg(s / 3600).arg(s / 60 % 60, 2, 10, QLatin1Char('0')).arg(s % 60, 2, 10, QLatin1Char('0'))
                     : QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

bool MainWindow::rowMissing(const Row &r) const
{
    return (r.state == Row::Pending || r.state == Row::Cued) && missing_.contains(r.item.path);
}

void MainWindow::requestFileCheck()
{
    if (!fileCheck_) {
        fileCheck_ = new FileCheck(this);
        connect(fileCheck_, &FileCheck::finished, this, &MainWindow::onFilesChecked);
    }
    QStringList paths;
    QSet<QString> seen;
    QVector<int> ids;
    auto add = [&](const QString &p) {
        if (!p.isEmpty() && !seen.contains(p)) {
            seen.insert(p);
            paths << p;
        }
    };
    for (const Row &r : rows_) {
        if (r.state != Row::Pending && r.state != Row::Cued) continue;
        add(r.item.path);
        ids << r.id;
    }
    // A voice trackek is: az átmenetükkel együtt szólnának.
    for (const Transition &t : db_->transitionsFor(ids))
        if (t.vtItemId) add(db_->item(t.vtItemId).path);
    fileCheck_->check(paths);
}

void MainWindow::onFilesChecked(const QStringList &checked, const QSet<QString> &missing)
{
    const QSet<QString> before = missing_;
    for (const QString &p : checked) missing_.remove(p);
    missing_ |= missing;
    // Az ütemező ne válasszon olyan elemet, amelynek a fájlja most nem érhető el.
    for (const Row &r : rows_) {
        if (!checked.contains(r.item.path)) continue;
        if (missing_.contains(r.item.path)) missingItems_.insert(r.item.id);
        else missingItems_.remove(r.item.id);
    }
    scheduler_.setUnavailable(missingItems_);
    // Figyelmeztetés: hamarosan adásba kerülne egy elérhetetlen fájl.
    const QDateTime now = eter::now();
    for (int i = 0; i < rows_.size(); ++i) {
        const Row &r = rows_[i];
        if (!rowMissing(r) || warnedMissing_.contains(r.id)) continue;
        const QDateTime at = QDateTime::fromString(QStringLiteral("%1 %2").arg(now.date().toString(Qt::ISODate),
                                                                           i < startText_.size() ? startText_[i] : QString()),
                                                   QStringLiteral("yyyy-MM-dd HH:mm:ss"));
        if (at.isValid() && now.secsTo(at) > 30 * 60) continue;
        warnedMissing_.insert(r.id);
        if (r.item.kind == QLatin1String("ad"))
            sayWarning(QStringLiteral("Fájlok"), TR("Hiányzó reklám: „%1” (%2) fájlja nem érhető el, kimarad a blokkból.").arg(r.item.title, r.groupName.isEmpty() ? r.item.path : r.groupName), 20000);
        else
        sayWarning(QStringLiteral("Fájlok"), TR("Figyelem: „%1” fájlja nem érhető el, adásba kerülésekor kimarad. (Adatbázis → Hiányzó fájlok)")
                .arg(r.item.title), 20000);
    }
    if (missing_ != before) {
        table_->viewport()->update();
        if (remote_ && remote_->clientCount()) remoteStateTimer_->start();
    }
    updateMissingUi();
    if (outage_) {                               // visszajöttek a fájlok: a várakozó sorok betöltése
        const auto next = std::find_if(rows_.cbegin(), rows_.cend(), [](const Row &r) { return r.state == Row::Pending && r.live() && !r.overlay; });
        if (next == rows_.cend() || !missing_.contains(next->item.path)) {
            outageProbe_ = 0;
            reconcile();
            refreshTable();
        }
    }
}

int MainWindow::missingInPlaylist() const
{
    int n = 0;
    for (const Row &r : rows_) n += rowMissing(r);
    return n;
}

void MainWindow::updateMissingUi()
{
    int n = 0;
    for (const Row &r : rows_)
        if (rowMissing(r)) ++n;
    if (missingBtn_) {
        missingBtn_->setVisible(n > 0);
        missingBtn_->setText(TR("⚠ %1 hiányzó fájl").arg(n));
    }
    if (!missingDialog_) return;
    auto *table = missingDialog_->findChild<QTableWidget *>();
    auto *info = missingDialog_->findChild<QLabel *>(QStringLiteral("missingInfo"));
    if (!table) return;
    int ads = 0;
    table->setRowCount(0);
    for (int i = 0; i < rows_.size(); ++i) {
        const Row &r = rows_[i];
        if (!rowMissing(r)) continue;
        const int t = table->rowCount();
        table->insertRow(t);
        const QStringList cells{i < startText_.size() ? startText_[i] : QString(), r.item.title, r.item.artist, r.groupName, r.item.path};
        for (int c = 0; c < cells.size(); ++c) {
            auto *it = new QTableWidgetItem(cells[c]);
            it->setData(Qt::UserRole, r.id);
            it->setToolTip(cells[c]);
            if (r.item.kind == QLatin1String("ad")) it->setForeground(theme::c("#ff8f85"));      // reklám: elsőként pótolandó
            table->setItem(t, c, it);
        }
        if (r.item.kind == QLatin1String("ad")) ++ads;
    }
    if (info && ads)
        info->setText(TR("A playlist %1 elemének fájlja nem érhető el, köztük %2 reklám. A reklámblokk a többi elemével szól. "
                         "Pótold a hangot, vagy ellenőrizd a hálózati meghajtót.").arg(n).arg(ads));
    else if (info)
        info->setText(n ? TR("A playlist %1 elemének fájlja nem érhető el ezen a gépen. Ha nem kerül elő, adásba kerülésekor "
                             "kimarad, és a következő elem jön. Ellenőrizd a hálózati meghajtót, vagy vedd ki az elemeket.").arg(n)
                        : TR("A playlist minden fájlja elérhető."));
}

void MainWindow::removeRows(const QVector<int> &removing)
{
    const QVector<int> rowIds = withRequestJingles(removing);
    LockGate gate(this, autoRemoving_ ? QVector<int>() : rowIds, -1, 0,
                  rowIds.size() == 1 && rowById(rowIds.first()) ? TR("„%1” törlése").arg(rowById(rowIds.first())->item.title) : TR("%1 sor törlése").arg(rowIds.size()));
    if (!gate) return;
    QVector<Row> keep;
    for (const Row &row : rows_) {
        if (!rowIds.contains(row.id) || row.state == Row::Playing) {
            keep.push_back(row);
            continue;
        }
        if (row.state == Row::Cued && row.player >= 0) players_[row.player]->eject();
        // Kézzel kivett szám: az automatikus kitöltés egy ideig (két óráig) ne tegye vissza.
        if (!autoRemoving_) removedByHand_.insert(row.item.id, QDateTime::currentMSecsSinceEpoch());
        db_->deleteEntry(row.id);
    }
    rows_ = keep;
    reconcile();
    refreshTable();
}

void MainWindow::showMissingFiles()
{
    if (missingDialog_) {
        missingDialog_->raise();
        missingDialog_->activateWindow();
        requestFileCheck();
        return;
    }
    auto *dlg = new QDialog(this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowTitle(TR("Hiányzó fájlok a playlistben"));
    dlg->resize(860, 420);
    auto *v = new QVBoxLayout(dlg);
    auto *info = new QLabel;
    info->setObjectName("missingInfo");
    info->setWordWrap(true);
    v->addWidget(info);
    auto *table = new QTableWidget(0, 5);
    table->setHorizontalHeaderLabels({TR("Kezdés"), TR("Cím"), TR("Előadó"), TR("Blokk"), TR("Fájl")});
    table->verticalHeader()->hide();
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->horizontalHeader()->setStretchLastSection(true);
    table->setColumnWidth(0, 80);
    table->setColumnWidth(1, 220);
    table->setColumnWidth(2, 160);
    makeColumnsResizable(table, QStringLiteral("relinkFiles5"));
    v->addWidget(table, 1);
    auto *buttons = new QHBoxLayout;
    auto *recheck = new QPushButton(TR("Újraellenőrzés"));
    auto *remove = new QPushButton(TR("Kijelöltek törlése a playlistből"));
    auto *removeAll = new QPushButton(TR("Mind törlése a playlistből"));
    auto *close = new QPushButton(TR("Bezárás"));
    buttons->addWidget(recheck);
    buttons->addStretch(1);
    buttons->addWidget(remove);
    buttons->addWidget(removeAll);
    buttons->addWidget(close);
    v->addLayout(buttons);
    connect(close, &QPushButton::clicked, dlg, &QDialog::close);
    connect(recheck, &QPushButton::clicked, this, [this] { requestFileCheck(); });
    connect(remove, &QPushButton::clicked, this, [this, table] {
        QVector<int> ids;
        for (const QModelIndex &ix : table->selectionModel()->selectedRows()) ids << ix.data(Qt::UserRole).toInt();
        if (!ids.isEmpty()) removeRows(ids);
    });
    connect(removeAll, &QPushButton::clicked, this, [this, dlg] {
        QVector<int> ids;
        for (const Row &r : rows_)
            if (rowMissing(r)) ids << r.id;
        if (ids.isEmpty()) return;
        if (QMessageBox::question(dlg, TR("Hiányzó fájlok"), TR("Kiveszed a playlistből mind a(z) %1 elemet?").arg(ids.size()),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
            removeRows(ids);
    });
    missingDialog_ = dlg;
    updateMissingUi();
    dlg->show();
    requestFileCheck();
}

void MainWindow::scanLibraryFiles()
{
    // A teljes hangtár: minden elem fájlja. Ami nem érhető el, az ütemezőből kimarad, és innen törölhető.
    auto *dlg = new QDialog(this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowTitle(TR("Hiányzó fájlok a hangtárban"));
    dlg->resize(860, 460);
    auto *v = new QVBoxLayout(dlg);
    auto *info = new QLabel(TR("Ellenőrzés…"));
    info->setWordWrap(true);
    v->addWidget(info);
    auto *table = new QTableWidget(0, 4);
    table->setHorizontalHeaderLabels({TR("Cím"), TR("Előadó"), TR("Kategória"), TR("Fájl")});
    table->verticalHeader()->hide();
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->horizontalHeader()->setStretchLastSection(true);
    table->setColumnWidth(0, 220);
    table->setColumnWidth(1, 160);
    table->setColumnWidth(2, 110);
    makeColumnsResizable(table, QStringLiteral("missingFiles"));
    v->addWidget(table, 1);
    auto *buttons = new QHBoxLayout;
    auto *remove = new QPushButton(TR("Kijelöltek törlése a hangtárból"));
    remove->setEnabled(false);
    auto *close = new QPushButton(TR("Bezárás"));
    buttons->addStretch(1);
    buttons->addWidget(remove);
    buttons->addWidget(close);
    v->addLayout(buttons);
    connect(close, &QPushButton::clicked, dlg, &QDialog::close);

    const QVector<Item> items = db_->items();
    QStringList paths;
    for (const Item &it : items) paths << it.path;
    auto *check = new FileCheck(dlg);
    connect(check, &FileCheck::progress, dlg, [info](int done, int total) {
        info->setText(TR("Ellenőrzés: %1 / %2 fájl…").arg(done).arg(total));
    });
    connect(check, &FileCheck::finished, dlg, [this, info, table, remove, items](const QStringList &, const QSet<QString> &missing) {
        table->setRowCount(0);
        for (const Item &it : items) {
            if (!missing.contains(it.path)) {
                missingItems_.remove(it.id);
                continue;
            }
            missingItems_.insert(it.id);
            const int t = table->rowCount();
            table->insertRow(t);
            const QStringList cells{it.title, it.artist, it.categoryName, it.path};
            for (int c = 0; c < cells.size(); ++c) {
                auto *cell = new QTableWidgetItem(cells[c]);
                cell->setData(Qt::UserRole, it.id);
                cell->setToolTip(cells[c]);
                table->setItem(t, c, cell);
            }
        }
        scheduler_.setUnavailable(missingItems_);
        info->setText(table->rowCount()
                          ? TR("%1 elem fájlja nem érhető el a(z) %2 közül. Az ütemező ezeket kihagyja, amíg elő nem kerülnek.")
                                .arg(table->rowCount()).arg(items.size())
                          : TR("Mind a(z) %1 elem fájlja elérhető.").arg(items.size()));
        remove->setEnabled(table->rowCount() > 0);
    });
    connect(remove, &QPushButton::clicked, dlg, [this, dlg, table, info] {
        QVector<int> ids;
        for (const QModelIndex &ix : table->selectionModel()->selectedRows()) ids << ix.data(Qt::UserRole).toInt();
        if (ids.isEmpty()) return;
        if (QMessageBox::question(dlg, TR("Törlés a hangtárból"), TR("Törlöd a hangtárból a kijelölt %1 elemet? A fájlokhoz nem nyúl.").arg(ids.size()),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        int failed = 0;
        for (int id : ids) {
            if (!db_->deleteItem(id)) { ++failed; continue; }
            missingItems_.remove(id);
            for (int t = table->rowCount() - 1; t >= 0; --t)
                if (table->item(t, 0)->data(Qt::UserRole).toInt() == id) table->removeRow(t);
        }
        db_->notifyItemsChanged();
        if (failed) info->setText(TR("%1 elem nem törölhető, mert a playlistben szerepel; előbb onnan vedd ki.").arg(failed));
    });
    dlg->show();
    check->check(paths);
}

QStringList MainWindow::missingTitles() const
{
    QStringList out;
    for (const Row &r : rows_)
        if (rowMissing(r)) out << r.item.title;
    return out;
}

// ---- Figyelt mappák ---------------------------------------------------------------------------------------------------

QStringList MainWindow::watchedFolders()
{
    QStringList out;
    for (const QString &f : QSettings().value(QStringLiteral("watch/folders")).toStringList())
        if (!f.trimmed().isEmpty()) out << QDir::fromNativeSeparators(QDir::cleanPath(f.trimmed()));
    return out;
}

void MainWindow::reloadWatchedFolders()
{
    watchFolders_ = watchedFolders();
    if (watchFolders_.isEmpty() || maintenance_) {
        delete watchFs_;
        watchFs_ = nullptr;
        if (watchTimer_) watchTimer_->stop();
        return;
    }
    if (!folderWatch_) {
        folderWatch_ = new FolderWatch(this);
        connect(folderWatch_, &FolderWatch::changed, this, &MainWindow::onWatchChanges);
        connect(folderWatch_, &FolderWatch::failed, this, [](const QString &path, const QString &why) {
            elog::warning(QStringLiteral("Figyelt mappák"), TR("A megváltozott fájl hossza nem mérhető, az adatbázis nem frissült: %1 (%2)")
                                                                .arg(QDir::toNativeSeparators(path), why));
        });
        watchTimer_ = new QTimer(this);
        watchTimer_->setInterval(60000);
        connect(watchTimer_, &QTimer::timeout, this, &MainWindow::scanWatchedFolders);
        // A mappa változása után: a fájl írása közben is jön jelzés, ezért kis késéssel (a még íródó fájlt a vizsgálat
        // úgyis kihagyja, és a következő kör veszi fel).
        watchSoon_ = new QTimer(this);
        watchSoon_->setSingleShot(true);
        watchSoon_->setInterval((FolderWatch::kSettleSecs + 2) * 1000);
        connect(watchSoon_, &QTimer::timeout, this, &MainWindow::scanWatchedFolders);
    }
    delete watchFs_;
    watchFs_ = new QFileSystemWatcher(this);
    for (const QString &f : std::as_const(watchFolders_))
        if (QFileInfo(f).isDir()) watchFs_->addPath(f);
    connect(watchFs_, &QFileSystemWatcher::directoryChanged, this, [this] { watchSoon_->start(); });
    watchTimer_->start();
    QTimer::singleShot(3000, this, &MainWindow::scanWatchedFolders);
}

QString MainWindow::playerPathForTest(int p) const
{
    return p >= 0 && p < kPlayers && players_[p]->isLoaded() ? players_[p]->path() : QString();
}

void MainWindow::scanWatchedFolders()
{
    if (!folderWatch_ || watchFolders_.isEmpty() || maintenance_) return;
    const QVector<WatchedFile> files = db_->filesUnder(watchFolders_);
    QSet<QString> known;
    for (const WatchedFile &f : files) known.insert(f.path);
    if (!files.isEmpty()) folderWatch_->scan(files, known);
}

void MainWindow::onWatchChanges(const QVector<WatchChange> &changes)
{
    QSet<int> changed;
    for (const WatchChange &c : changes) {
        QString err;
        if (!db_->refreshItemFile(c.id, c.newPath, c.size, c.mtime, c.durationMs, c.oldDurationMs, &err)) {
            elog::warning(QStringLiteral("Figyelt mappák"), TR("Az elem nem frissíthető (%1): %2").arg(QDir::toNativeSeparators(c.newPath), err));
            continue;
        }
        changed.insert(c.id);
        if (tagsync::autoSaved()) {
            // A megváltozott fájl címkéi (Hangtár → Címkék újraolvasása → automatikus): csak olvasás.
            eter::FileTags tags;
            if (eter::readFileTags(c.newPath.toStdString(), tags, false))
                tagsync::apply(db_, c.id, tags, tagsync::Fields::load(), tagsync::overwriteSaved());
        }
        const Item it = db_->item(c.id);
        const QString len = QStringLiteral("%1 → %2").arg(fmtTime(c.oldDurationMs), fmtTime(c.durationMs));
        if (c.newPath != c.oldPath)
            elog::info(QStringLiteral("Figyelt mappák"), TR("„%1” új fájlra mutat: %2 (hossz: %3)")
                                                              .arg(it.title, QDir::toNativeSeparators(c.newPath), len));
        else
            elog::info(QStringLiteral("Figyelt mappák"), TR("„%1” fájlja megváltozott, az adatbázis frissült (hossz: %2)").arg(it.title, len));
        missing_.remove(c.newPath);
        missingItems_.remove(c.id);
    }
    if (changed.isEmpty()) return;
    scheduler_.setUnavailable(missingItems_);
    refreshRowItems();
    // A készenlétben álló lejátszóba a régi fájl van betöltve: újratöltés az új tartalommal. Ami szól, az nem változik.
    for (Row &row : rows_) {
        if (row.state != Row::Cued || !changed.contains(row.item.id) || row.player < 0) continue;
        const int p = row.player;
        if (players_[p]->rowId != row.id || players_[p]->isPlaying()) continue;
        players_[p]->eject();
        row.state = Row::Pending;
        row.player = -1;
        loadIntoPlayer(row, p);
    }
    ++mixVersion_;
    db_->notifyItemsChanged();
    reconcile();
    refreshTable();
    say(changes.size() == 1 ? TR("Figyelt mappa: „%1” frissült (új hossz: %2).").arg(db_->item(changes[0].id).title, fmtTime(changes[0].durationMs))
                            : TR("Figyelt mappák: %1 elem frissült.").arg(changed.size()));
}
