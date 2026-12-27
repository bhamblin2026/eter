#include "ui/Access.h"
#include "core/StationTime.h"
#include "core/ExternalEditor.h"
#include "core/CartNumbers.h"
#include "i18n.h"
#include "core/ErrorLog.h"
#include "ui/TransOutEdit.h"
#include "Widgets.h"
#include "Library.h"
#include "UiCustom.h"
#include "TagRereadDialog.h"

#include "core/CueOut.h"
#include "LibraryTree.h"
#include <QSplitter>
#include "ListImportDialog.h"
#include "core/SmartMixConfig.h"
#include "net/ArtistInfo.h"
#include "core/MusicKey.h"
#include "core/Vocal.h"

#include <QMessageBox>
#include <QInputDialog>
#include "Theme.h"
#include "DateText.h"
#include "audio/Decoder.h"
#include "audio/Stream.h"
#include "net/StreamFetcher.h"

#include <QCheckBox>
#include <QTimeEdit>
#include <QCollator>
#include <QColorDialog>
#include <QComboBox>
#include <QDataStream>
#include <QDateTime>
#include <QDirIterator>
#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QDropEvent>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <functional>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QDir>
#include <QEventLoop>
#include <QApplication>
#include <thread>
#include <QPointer>
#include <QDialogButtonBox>
#include <QDialog>
#include "audio/Analysis.h"
#include "sched/Scheduler.h"
#include <QMimeData>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QSettings>
#include <QTableView>
#include <QTableWidget>
#include <QTextStream>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QElapsedTimer>
#include <QCoreApplication>
#include <mutex>
#include <atomic>
#include <QThread>

// ------------------------------------------------------------ segédek

QStringList audioExtensions()
{
    return {"mp3", "flac", "ogg", "oga", "opus", "wav", "m4a", "aac", "aiff", "aif", "wma", "mp2", "mka"};
}

QByteArray encodeIds(const QVector<int> &ids)
{
    QByteArray data;
    QDataStream out(&data, QIODevice::WriteOnly);
    out << ids;
    return data;
}

QVector<int> decodeIds(const QByteArray &data)
{
    QVector<int> ids;
    QDataStream in(data);
    in >> ids;
    return ids;
}

QString formatMs(qint64 ms)
{
    const qint64 s = (ms + 500) / 1000;
    if (s >= 3600)
        return QStringLiteral("%1:%2:%3").arg(s / 3600).arg(s / 60 % 60, 2, 10, QLatin1Char('0')).arg(s % 60, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

QColor readableOn(const QColor &bg)
{
    const double lum = 0.299 * bg.redF() + 0.587 * bg.greenF() + 0.114 * bg.blueF();
    return lum > 0.5 ? theme::c("#121418") : theme::c("#e8eaed");
}

static int g_listMonoPx = 12;          // a számoszlopok betűje (Megjelenés → A hangtár listája)

static QString formatLastPlayed(qint64 secs)
{
    if (secs <= 0) return QStringLiteral("–");
    const QDateTime t = eter::local(secs);
    const QDate today = eter::today();
    if (t.date() == today) return TR("ma ") + t.toString("HH:mm");
    if (t.date() == today.addDays(-1)) return TR("tegnap ") + t.toString("HH:mm");
    if (QSettings().value(QStringLiteral("ui/dateFormat"), QStringLiteral("lang")).toString() != QLatin1String("lang"))
        return t.date().year() == today.year() ? datetext::shortDateTime(t) : datetext::date(t.date());
    return i18n::locale().toString(t, t.date().year() == today.year() ? TR("MMM d. HH:mm") : TR("yyyy. MMM d."));
}

static QIcon swatch(const QColor &c)
{
    QPixmap pm(14, 14);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(theme::c("#6b7380"));
    p.setBrush(c);
    p.drawRoundedRect(QRectF(0.5, 0.5, 13, 13), 3, 3);
    return QIcon(pm);
}

QIcon swatchIcon(const QColor &color) { return swatch(color); }

// Az importálás háttérszálainak közös állapota (a párbeszédablak bezárása után is érvényes marad, amíg a szál fut).
struct ImportScanJob {
    std::atomic<bool> cancel{false};
    std::atomic<int> seen{0}, found{0};          // átnézett fájlok, ebből hangfájl
};

struct ImportReadJob {
    struct Result {
        QString path;
        int existingId = 0;                      // már a hangtárban
        bool ok = false;                         // olvasható hangfájl (különben: nem olvasható)
        Item item;
        QString album;                           // a fájl címkéjéből
        int year = 0;
    };
    std::atomic<bool> cancel{false}, done{false};
    std::mutex mutex;
    QVector<Result> ready;                       // a fő szál ezt üríti, és írja be az adatbázisba
};

static QStringList collectFiles(const QStringList &paths, bool recursive, ImportScanJob *job = nullptr)
{
    const QStringList exts = audioExtensions();
    QStringList out;
    // Fejlesztéshez: lassú (hálózati) meghajtó utánzása, fájlonként ennyi mikroszekundum várakozással.
    static const int slowUs = qEnvironmentVariableIntValue("ETER_SLOW_SCAN_US");
    auto consider = [&](const QString &f) {
        if (slowUs > 0) QThread::usleep(slowUs);
        if (job) ++job->seen;
        if (exts.contains(QFileInfo(f).suffix().toLower())) {
            out << f;
            if (job) ++job->found;
        }
    };
    for (const QString &p : paths) {
        if (job && job->cancel) break;
        const QFileInfo fi(p);
        if (fi.isDir()) {
            QDirIterator it(p, QDir::Files | QDir::Readable,
                            recursive ? QDirIterator::Subdirectories | QDirIterator::FollowSymlinks
                                      : QDirIterator::NoIteratorFlags);
            while (it.hasNext() && !(job && job->cancel)) consider(it.next());
        } else if (fi.isFile()) {
            consider(fi.absoluteFilePath());
        }
    }
    out.removeDuplicates();
    QCollator col;
    col.setNumericMode(true);
    std::sort(out.begin(), out.end(), [&](const QString &a, const QString &b) { return col.compare(a, b) < 0; });
    return out;
}

static void showNonModal(QDialog *d)
{
    d->setModal(false);              // önállóan mozgatható, az adás közben is kezelhető
    d->show();
    d->raise();
    d->activateWindow();
}

// ------------------------------------------------------------- modell

LibraryModel::LibraryModel(Database *db, QObject *parent) : QAbstractTableModel(parent), db_(db), collator_(i18n::locale())
{
    collator_.setCaseSensitivity(Qt::CaseInsensitive);
    collator_.setNumericMode(true);
    reload();
}

void LibraryModel::reload()
{
    beginResetModel();
    const QVector<Item> old = all_;
    all_ = db_->items();
    ++rev_;
    catNames_.clear();
    for (const Category &c : db_->categories()) catNames_.insert(c.id, c.name);
    // A rendezési kulcsok (QCollator) a változatlan szövegű elemeknél megmaradnak: nagy hangtárnál ezek újraszámolása
    // a teljes újratöltés nagyobbik része volt (Windowson különösen).
    for (int f = 0; f < 4; ++f) {
        QVector<QCollatorSortKey> &k = keys_[f];
        if (k.size() != old.size() || old.isEmpty()) {
            k.clear();
            continue;
        }
        QHash<int, int> oldIdx;
        oldIdx.reserve(old.size());
        for (int i = 0; i < old.size(); ++i) oldIdx.insert(old.at(i).id, i);
        auto text = [f](const Item &it) -> const QString & { return f == 0 ? it.title : f == 1 ? it.artist : f == 2 ? it.categoryName : it.genre; };
        QVector<QCollatorSortKey> fresh;
        fresh.reserve(all_.size());
        for (const Item &it : std::as_const(all_)) {
            const int o = oldIdx.value(it.id, -1);
            fresh.push_back(o >= 0 && text(old.at(o)) == text(it) ? k.at(o) : collator_.sortKey(text(it)));
        }
        k = fresh;
    }
    dupDirty_ = true;
    apply();
    endResetModel();
}

void LibraryModel::refreshItem(int itemId)
{
    for (int i = 0; i < all_.size(); ++i) {
        if (all_.at(i).id != itemId) continue;
        const Item fresh = db_->item(itemId);
        if (!fresh.id) return;
        // Helyi módban a gyorsítótár eldobása (így a lista példánya nem másolódik le; az SQLite-ból gyorsan újraolvasható).
        // Szerver módban a gyorsítótár is frissül: a teljes hangtár újraolvasása a szerverről sokkal drágább egy másolatnál.
        if (db_->isServer()) db_->updateCachedItem(fresh);
        else db_->dropItemsCache();
        const bool moves = sortKeyChanged(all_.at(i), fresh);
        all_[i] = fresh;
        ++rev_;
        for (int f = 0; f < 4; ++f)
            if (keys_[f].size() == all_.size()) {
                const QString &t = f == 0 ? fresh.title : f == 1 ? fresh.artist : f == 2 ? fresh.categoryName : fresh.genre;
                keys_[f][i] = collator_.sortKey(t);
            }
        if (moves) repositionRows({i});   // a rendezés szerinti érték változott: csak ez a sor kerül a helyére
        else ensureSorted();
        const int row = int(rows_.indexOf(i));
        if (row >= 0) emit dataChanged(index(row, 0), index(row, columnCount() - 1));
        return;
    }
}

// Sok elem friss adatai egyszerre (külső változás a szerveren): egy menetben, újratöltés nélkül. Ha a szűrést érintő
// adat változott (kategória, be/ki), a sorok újraszűrődnek (az adatbázist ez sem kérdezi újra).
void LibraryModel::refreshItems(const QHash<int, Item> &fresh)
{
    if (fresh.isEmpty()) return;
    bool moves = false, refilter = false;
    int changed = 0;
    QSet<int> changedIdx;
    for (int i = 0; i < all_.size(); ++i) {
        auto f = fresh.constFind(all_.at(i).id);
        if (f == fresh.constEnd()) continue;
        const Item &old = all_.at(i);
        if (sortKeyChanged(old, *f)) moves = true;
        if (old.enabled != f->enabled || old.categoryId != f->categoryId || old.extraCategories != f->extraCategories) refilter = true;
        all_[i] = *f;
        changedIdx.insert(i);
        for (int k = 0; k < 4; ++k)
            if (keys_[k].size() == all_.size()) {
                const QString &t = k == 0 ? f->title : k == 1 ? f->artist : k == 2 ? f->categoryName : f->genre;
                keys_[k][i] = collator_.sortKey(t);
            }
        ++changed;
    }
    if (!changed) return;
    ++rev_;
    dupDirty_ = true;
    if (refilter || !text_.isEmpty() || !smart_.isEmpty()) {
        // A keresés és a szűrők a megváltozott szövegre is illeszkedjenek.
        beginResetModel();
        apply();
        endResetModel();
        return;
    }
    if (moves && changedIdx.size() <= 2000) repositionRows(changedIdx);
    else if (moves) resortRows();
    else ensureSorted();
    if (!rows_.isEmpty()) emit dataChanged(index(0, 0), index(int(rows_.size()) - 1, columnCount() - 1));
}

// Néhány sor új helyre (a rendezés szerinti értékük változott): a többi sorrendje marad, nem rendez újra mindent.
void LibraryModel::repositionRows(const QSet<int> &itemIdx)
{
    if (sortDirty_) {
        resortRows();
        return;
    }
    emit layoutAboutToBeChanged({}, QAbstractItemModel::VerticalSortHint);
    const QModelIndexList before = persistentIndexList();
    QVector<int> itemOf;
    itemOf.reserve(before.size());
    for (const QModelIndex &ix : before) itemOf << (ix.row() >= 0 && ix.row() < rows_.size() ? rows_[ix.row()] : -1);
    QVector<int> moving;
    rows_.erase(std::remove_if(rows_.begin(), rows_.end(), [&](int i) {
                    if (!itemIdx.contains(i)) return false;
                    moving << i;
                    return true;
                }),
                rows_.end());
    const bool desc = sortOrder_ == Qt::DescendingOrder;
    for (int i : moving) {
        auto pos = std::upper_bound(rows_.begin(), rows_.end(), i, [&](int a, int b) {
            const int r = compareRows(a, b);
            return desc ? r > 0 : r < 0;
        });
        rows_.insert(pos, i);
    }
    QModelIndexList after;
    after.reserve(before.size());
    if (!before.isEmpty()) {
        QHash<int, int> rowOf;
        rowOf.reserve(rows_.size());
        for (int r = 0; r < rows_.size(); ++r) rowOf.insert(rows_[r], r);
        for (int k = 0; k < before.size(); ++k) {
            const int r = rowOf.value(itemOf[k], -1);
            after << (r >= 0 ? index(r, before[k].column()) : QModelIndex());
        }
    }
    changePersistentIndexList(before, after);
    emit layoutChanged({}, QAbstractItemModel::VerticalSortHint);
}

void LibraryModel::markPlayed(int itemId, qint64 at)
{
    for (int i = 0; i < all_.size(); ++i) {
        if (all_.at(i).id != itemId) continue;
        if (!db_->isServer()) db_->dropItemsCache();   // lásd refreshItem
        all_[i].lastPlayedAt = at;
        ++rev_;
        ++all_[i].playCount;
        if (db_->isServer()) db_->updateCachedItem(all_.at(i));
        if (sortUsesPlayInfo()) repositionRows({i});
        else ensureSorted();
        const int row = int(rows_.indexOf(i));
        if (row >= 0) emit dataChanged(index(row, 0), index(row, columnCount() - 1));
        return;
    }
}

int LibraryModel::totalCount() const
{
    return int(std::count_if(all_.begin(), all_.end(), [this](const Item &it) { return it.enabled != disabledView_; }));
}

void LibraryModel::setDisabledView(bool on)
{
    if (disabledView_ == on) return;
    beginResetModel();
    disabledView_ = on;
    ++rev_;
    apply();
    endResetModel();
    emit headerDataChanged(Qt::Horizontal, 4, 4);
}

void LibraryModel::setFilter(int categoryId, const QString &text)
{
    setFilter(categoryId ? QSet<int>{categoryId} : QSet<int>{}, text);
}

void LibraryModel::setFilter(const QSet<int> &categoryIds, const QString &text)
{
    beginResetModel();
    categoryIds_ = categoryIds;
    text_ = text.trimmed();
    apply();
    endResetModel();
}

void LibraryModel::apply()
{
    rows_.clear();
    const QStringList words = text_.split(' ', Qt::SkipEmptyParts);
    for (int i = 0; i < all_.size(); ++i) {
        const Item &it = all_.at(i);
        if (it.enabled == disabledView_) continue;     // a kikapcsolt elemek külön nézetben
        if (!categoryIds_.isEmpty() && !categoryIds_.contains(it.categoryId)
            && std::none_of(it.extraCategories.begin(), it.extraCategories.end(), [this](int c) { return categoryIds_.contains(c); }))
            continue;
        if (!smart_.isEmpty() && !smartMatch(smart_, it)) continue;
        bool match = true;
        for (const QString &w : words) {
            if (!it.title.contains(w, Qt::CaseInsensitive) && !it.artist.contains(w, Qt::CaseInsensitive) && !it.genre.contains(w, Qt::CaseInsensitive)
                && !cartno::matches(it.cartNo, it.version, w)) {
                match = false;
                break;
            }
        }
        if (match) rows_.push_back(i);
    }
    sortDirty_ = true;
}

const QVector<QCollatorSortKey> &LibraryModel::keysFor(int field) const
{
    QVector<QCollatorSortKey> &k = keys_[field];
    if (k.size() != all_.size()) {
        k.clear();
        k.reserve(all_.size());
        for (const Item &it : all_) {
            k.push_back(collator_.sortKey(field == 0 ? it.title : field == 1 ? it.artist : field == 2 ? it.categoryName : it.genre));
            if ((k.size() & 4095) == 0) elog::startupKeepAlive();
        }
    }
    return k;
}

bool LibraryModel::sortKeyChanged(const Item &a, const Item &b) const
{
    if (a.title != b.title || a.artist != b.artist) return true;   // minden rendezésnél másodlagos kulcs
    switch (sortColumn_) {
    case 0: return a.title != b.title || a.artist != b.artist;
    case 1: return a.artist != b.artist || a.title != b.title;
    case 2: return a.categoryName != b.categoryName || a.artist != b.artist || a.title != b.title;
    case 3: return a.durationMs != b.durationMs;
    case 5: return a.energy != b.energy;
    case 6: return a.bpm != b.bpm;
    case 7: return a.musicKey != b.musicKey;
    case 8: return a.vocal != b.vocal;
    case 9: return a.introMs != b.introMs || a.autoIntroMs != b.autoIntroMs || a.autoIntroConf != b.autoIntroConf;
    case 10: return a.genre != b.genre;
    case 11: return a.cartNo != b.cartNo || a.version != b.version;
    default: return a.lastPlayedAt != b.lastPlayedAt || a.disabledAt != b.disabledAt;
    }
}

bool LibraryModel::sortUsesPlayInfo() const
{
    // A rendezés „alapértelmezett” ága (lásd ensureSorted): az Utoljára szólt (kikapcsolt nézetben a kikapcsolás ideje).
    static const int named[] = {0, 1, 2, 3, 5, 6, 7, 8, 9, 10, 11};
    return std::find(std::begin(named), std::end(named), sortColumn_) == std::end(named) && !disabledView_;
}

void LibraryModel::resortRows()
{
    ensureSorted();
    emit layoutAboutToBeChanged({}, QAbstractItemModel::VerticalSortHint);
    const QModelIndexList before = persistentIndexList();
    QVector<int> itemOf;
    itemOf.reserve(before.size());
    for (const QModelIndex &ix : before) itemOf << (ix.row() >= 0 && ix.row() < rows_.size() ? rows_[ix.row()] : -1);
    sortDirty_ = true;
    ensureSorted();
    QModelIndexList after;
    after.reserve(before.size());
    if (!before.isEmpty()) {
        QHash<int, int> rowOf;
        rowOf.reserve(rows_.size());
        for (int r = 0; r < rows_.size(); ++r) rowOf.insert(rows_[r], r);
        for (int k = 0; k < before.size(); ++k) {
            const int r = rowOf.value(itemOf[k], -1);
            after << (r >= 0 ? index(r, before[k].column()) : QModelIndex());
        }
    }
    changePersistentIndexList(before, after);
    emit layoutChanged({}, QAbstractItemModel::VerticalSortHint);
}

int LibraryModel::compareRows(int a, int b) const
{
    const int c = sortColumn_;
    const QVector<QCollatorSortKey> &kt = keysFor(0), &ka = keysFor(1);
    const QVector<QCollatorSortKey> *kc = c == 2 ? &keysFor(2) : c == 10 ? &keysFor(3) : nullptr;
    const Item &x = all_[a], &y = all_[b];
    int r = 0;
    switch (c) {
    case 0: r = kt[a].compare(kt[b]); break;
    case 1: r = ka[a].compare(ka[b]); break;
    case 2:
    case 10: r = (*kc)[a].compare((*kc)[b]); break;
    case 3: r = x.durationMs < y.durationMs ? -1 : x.durationMs > y.durationMs; break;
    case 5: r = x.energy < y.energy ? -1 : x.energy > y.energy; break;
    case 6: r = x.bpm < y.bpm ? -1 : x.bpm > y.bpm; break;
    case 7: r = mkey::sortKey(x.musicKey) < mkey::sortKey(y.musicKey) ? -1 : mkey::sortKey(x.musicKey) > mkey::sortKey(y.musicKey); break;
    case 8: {   // a nem ismert a végére
        const int a = x.vocal ? x.vocal : 99, b = y.vocal ? y.vocal : 99;
        r = a < b ? -1 : a > b;
        break;
    }
    case 9: {   // intró nélkül, csak javaslat, megjelölt intró (hossza szerint)
        auto key = [](const Item &it) { return it.introMs > 0 ? it.introLenMs() : it.autoIntroMs > 0 ? -1 : -2; };
        const qint64 a = key(x), b = key(y);
        r = a < b ? -1 : a > b;
        break;
    }
    default:
        if (disabledView_) r = x.disabledAt < y.disabledAt ? -1 : x.disabledAt > y.disabledAt;
        else r = x.lastPlayedAt < y.lastPlayedAt ? -1 : x.lastPlayedAt > y.lastPlayedAt;
        break;
    }
    if (r == 0) r = ka[a].compare(ka[b]);
    if (r == 0) r = kt[a].compare(kt[b]);
    return r;
}

void LibraryModel::ensureSorted() const
{
    if (!sortDirty_) return;
    sortDirty_ = false;
    auto less = [this](int a, int b) { return compareRows(a, b) < 0; };
    std::stable_sort(rows_.begin(), rows_.end(), less);
    if (sortOrder_ == Qt::DescendingOrder) std::reverse(rows_.begin(), rows_.end());
}

void LibraryModel::sort(int column, Qt::SortOrder order)
{
    beginResetModel();
    sortColumn_ = column;
    sortOrder_ = order;
    apply();
    endResetModel();
}

const Item *LibraryModel::itemAt(int row) const
{
    ensureSorted();
    return row >= 0 && row < rows_.size() ? &all_[rows_[row]] : nullptr;
}

QVariant LibraryModel::data(const QModelIndex &index, int role) const
{
    const Item *it = itemAt(index.row());
    if (!it) return {};
    const int c = index.column();
    if (role == Qt::DisplayRole) {
        switch (c) {
        case 0: return it->title;
        case 1: return it->artist;
        case 2: return it->extraCategories.isEmpty() ? it->categoryName
                                                     : QStringLiteral("%1 +%2").arg(it->categoryName).arg(it->extraCategories.size());
        case 3: return formatMs(it->durationMs);
        case 5: return it->energy > 0 ? QString(it->energy, QChar(0x25CF)) + QString(5 - it->energy, QChar(0x25CB)) : QString();
        case 6: return it->bpm > 0 ? QString::number(it->bpm, 'f', 0) : QString();
        case 7: return mkey::display(it->musicKey);
        case 8: return it->vocal ? vocal::name(it->vocal) : QStringLiteral("–");
        case 10: return it->genre;
        case 11: return it->number();
        case 9:
            // Az intró hossza a kezdőponttól (az introMs pozíció a fájl elejétől).
            if (it->introMs > 0) return it->introLenMs() > 0 ? formatMs(it->introLenMs()) : QStringLiteral("–");
            if (it->autoIntroMs > 0) return it->autoIntroLenMs() > 0 ? QStringLiteral("~") + formatMs(it->autoIntroLenMs()) + (it->autoIntroUnsure() ? QStringLiteral(" ?") : QString()) : QStringLiteral("–");
            return QStringLiteral("–");
        default:
            if (disabledView_)
                return (it->disabledAt > 0 ? datetext::dateTime(eter::local(it->disabledAt)) + QStringLiteral(" · ") : QString())
                       + it->disabledReason;
            return formatLastPlayed(it->lastPlayedAt);
        }
    }
    if (disabledView_ && c == 4) {
        if (role == Qt::ToolTipRole)
            return TR("Kikapcsolva: %1\nOk: %2\n%3")
                .arg(it->disabledAt > 0 ? datetext::dateTime(eter::local(it->disabledAt), true) : QStringLiteral("–"),
                     it->disabledReason.isEmpty() ? QStringLiteral("–") : it->disabledReason, it->path);
        if (role == Qt::ForegroundRole) return theme::c("#ff8f85");
        if (role == Qt::TextAlignmentRole) return int(Qt::AlignLeft | Qt::AlignVCenter);
        if (role == Qt::FontRole) return QVariant();
    }
    if (c == 9 && it->introMs <= 0) {
        // Csak az automatikus felismerés javaslata: halványan, dőlten (a hangtárban vagy a szerkesztőben elfogadható).
        if (role == Qt::ForegroundRole) return theme::c("#8a93a0");
        if (role == Qt::FontRole && it->autoIntroMs > 0) {
            QFont mono(theme::baseFamily());
            mono.setPixelSize(g_listMonoPx);
            mono.setItalic(true);
            return mono;
        }
        if (role == Qt::ToolTipRole)
            return it->autoIntroUnsure() ? TR("Bizonytalan intró-javaslat, elfogadás előtt hallgasd meg: %1").arg(formatMs(it->autoIntroMs))
                   : it->autoIntroMs > 0 ? TR("Intró-javaslat (még nincs elfogadva): %1").arg(formatMs(it->autoIntroMs)) : TR("Nincs intró megjelölve");
    }
    if (role == Qt::TextAlignmentRole && c >= 3) return int((c >= 7 && c != 9 ? Qt::AlignLeft : Qt::AlignRight) | Qt::AlignVCenter);
    if (role == Qt::FontRole && c >= 3) {
        QFont mono(theme::baseFamily());
        mono.setPixelSize(g_listMonoPx);
        return mono;
    }
    if (role == Qt::ForegroundRole && (c == 2 || c == 4) && !theme::listStyle().text.isValid()) return theme::c("#c9ced6");
    if (role == Qt::DecorationRole && c == 2 && !it->color.isEmpty()) return swatch(QColor(it->color));
    if (role == Qt::ForegroundRole && c == 5) return theme::c("#f5a524");
    if (role == Qt::DecorationRole && c == 7 && mkey::valid(it->musicKey))   // a Camelot-kerék színe
        return swatch(QColor::fromHsv((mkey::camelotNumber(it->musicKey) - 1) * 30, mkey::isMinor(it->musicKey) ? 150 : 210, 235));
    if (role == Qt::ToolTipRole && c == 7 && mkey::valid(it->musicKey)) return mkey::both(it->musicKey);
    if (role == Qt::ToolTipRole && c == 2 && !it->extraCategories.isEmpty()) {
        QStringList names;
        for (int id : it->extraCategories) names << catNames_.value(id, QString::number(id));
        return TR("Fő kategória: %1\nTovábbi kategóriák: %2").arg(it->categoryName, names.join(QStringLiteral(", ")));
    }
    if (role == Qt::ForegroundRole && c == 8) return vocal::color(it->vocal);
    // Ma adásba ment: piros háttér (éjfélkor magától lekerül).
    if (role == Qt::BackgroundRole && it->lastPlayedAt > 0
        && it->lastPlayedAt >= eter::dayStart(eter::today()).toSecsSinceEpoch())
        return theme::c("#5a1f24");
    if (role == Qt::ToolTipRole && it->lastPlayedAt > 0
        && it->lastPlayedAt >= eter::dayStart(eter::today()).toSecsSinceEpoch())
        return TR("Ma adásba ment: %1\n%2").arg(eter::local(it->lastPlayedAt).toString("HH:mm"), it->path);
    if (role == Qt::ToolTipRole) return it->path;
    return {};
}

QVariant LibraryModel::headerData(int section, Qt::Orientation o, int role) const
{
    if (o != Qt::Horizontal || role != Qt::DisplayRole) return {};
    static const QString names[] = {TR("Cím"), TR("Előadó"), TR("Kategória"),
                                    TR("Hossz"), TR("Utoljára adásban"), TR("Energia"), TR("BPM"), TR("Hangnem"), TR("Ének"), TR("Intró"), TR("Műfaj"), TR("Szám")};
    if (section == 4 && disabledView_) return TR("Kikapcsolva (ok)");
    return names[section];
}

Qt::ItemFlags LibraryModel::flags(const QModelIndex &index) const
{
    return index.isValid() ? Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled : Qt::NoItemFlags;
}

QMimeData *LibraryModel::mimeData(const QModelIndexList &indexes) const
{
    QVector<int> ids;
    for (const QModelIndex &i : indexes)
        if (i.column() == 0)
            if (const Item *it = itemAt(i.row())) ids << it->id;
    auto *mime = new QMimeData;
    mime->setData(kItemsMime, encodeIds(ids));
    return mime;
}

// -------------------------------------------------------------- panel

// Az oszlopok mentett (vagy eredeti) sorrendje és a rendezés.
void LibraryPanel::applyColumnOrder()
{
    QHeaderView *hh = view_->horizontalHeader();
    QSettings s;
    QStringList order = s.value(QStringLiteral("ui/columnOrder/library")).toStringList();
    if (order.isEmpty())
        for (int c = 0; c < hh->count(); ++c) order << QString::number(c);
    for (int v = 0; v < order.size() && order.size() <= hh->count(); ++v)
        if (const int from = hh->visualIndex(order[v].toInt()); from >= 0 && from != v) hh->moveSection(from, v);
    const QStringList sort = s.value(QStringLiteral("ui/columnSort/library")).toStringList();
    if (sort.size() == 2 && sort[0].toInt() >= 0 && sort[0].toInt() < hh->count())
        view_->sortByColumn(sort[0].toInt(), sort[1] == QLatin1String("desc") ? Qt::DescendingOrder : Qt::AscendingOrder);
}

void LibraryPanel::reloadView()
{
    {
        const QSignalBlocker b(view_->horizontalHeader());     // a betöltés ne írja vissza a beállítást
        applyColumnOrder();
    }
    showColumns_();
    view_->viewport()->update();
    reloadTreeSettings();
}

LibraryPanel::LibraryPanel(Database *db, QWidget *parent) : QFrame(parent), db_(db)
{
    setObjectName("panel");
    layout_ = new QVBoxLayout(this);
    layout_->setContentsMargins(1, 1, 1, 1);
    layout_->setSpacing(0);

    auto *head = new QFrame;
    head->setObjectName("panelHeader");
    // Két sor: fent a fülek, a Kategóriák… és az Infó; lent a fa gombja, az útvonal, a keresés, a Szűrő és az Importálás.
    auto *headCol = new QVBoxLayout(head);
    headCol->setContentsMargins(10, 8, 10, 8);
    headCol->setSpacing(6);
    auto *top = new QHBoxLayout;
    top->setContentsMargins(0, 0, 0, 0);
    top->setSpacing(6);
    auto *h = new QHBoxLayout;
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(6);
    headCol->addLayout(top);
    headCol->addLayout(h);
    // A panel tetején három fül: Hangtár / Cartwall / Lejátszott elemek (a kikapcsolt elemek a kategóriafában vannak).
    viewMode_ = new ViewTabs;
    viewMode_->setObjectName("libraryView");
    auto *title = viewMode_;
    search_ = new QLineEdit;
    Access::free(search_);
    search_->setObjectName("librarySearch");
    search_->setPlaceholderText(TR("Keresés cím, előadó, szám szerint…"));
    search_->setClearButtonEnabled(true);
    search_->setMinimumWidth(140);
    search_->setAccessibleName(TR("Keresés az adatbázisban"));
    auto *importBtn = importBtn_ = new QPushButton(TR("Importálás"));
    importBtn->setFocusPolicy(Qt::NoFocus);
    auto *menu = new QMenu(importBtn);
    menu->addAction(TR("Fájlok…"), this, &LibraryPanel::chooseFiles);
    menu->addAction(TR("Mappa…"), this, &LibraryPanel::chooseFolder);
    menu->addAction(TR("Lista (CSV, TXT, M3U)…"), this, &LibraryPanel::chooseList);
    menu->addSeparator();
    menu->addAction(TR("Élő stream…"), this, [this] { editStream(0); });
    menu->addAction(TR("Vonalbemenet (hangkártya)…"), this, [this] { editLine(0); });
    importBtn->setMenu(menu);
    auto *catBtn = catBtn_ = new QPushButton(TR("Kategóriák…"));
    catBtn->setFocusPolicy(Qt::NoFocus);
    auto *right = new QWidget;   // a fa melletti rész: a táblázat (vagy az adásnapló)
    auto *rightLay = new QVBoxLayout(right);
    rightLay->setContentsMargins(0, 0, 0, 0);
    rightLay->setSpacing(0);
    QWidget *split = buildTree(right);
    top->addWidget(title);
    remoteTitle_ = new QLabel(TR("Hangtár a playouton"));
    remoteTitle_->setObjectName("panelTitle");
    remoteTitle_->hide();
    top->addWidget(remoteTitle_);
    top->addStretch(1);
    h->addWidget(treeBtn_);
    h->addWidget(crumbBtn_);
    h->addWidget(search_, 1);
    h->addWidget(makeFilterButton());
    infoBtn_ = new QPushButton(TR("Infó"));
    Access::free(infoBtn_);
    infoBtn_->setObjectName("infoBtn");
    infoBtn_->setFocusPolicy(Qt::NoFocus);
    infoBtn_->setToolTip(TR("Infó panel: a kijelölt elem albuma, éve, az előadó adatai és életrajza (Ctrl+I)"));
    connect(infoBtn_, &QPushButton::clicked, this, &LibraryPanel::infoRequested);
    h->addWidget(importBtn);
    top->addWidget(catBtn);
    top->addWidget(infoBtn_);
    layout_->addWidget(head);
    layout_->addWidget(makeToolBars());
    // A felület testreszabása (a playlist-szerkesztő hangtárában is ugyanezek a kulcsok).
    uic::tag(viewMode_, "library.views", TR("Hangtár / Cartwall / Lejátszott elemek fülek"), uic::groupLibrary());
    uic::tag(search_, "library.search", TR("Keresőmező"), uic::groupLibrary());
    uic::tag(importBtn_, "library.import", TR("Importálás"), uic::groupLibrary(), uic::SimpleHidden | uic::Textual);
    uic::tag(catBtn_, "library.categories", TR("Kategóriák…"), uic::groupLibrary(), uic::SimpleHidden | uic::Textual);
    uic::tag(infoBtn_, "library.info", TR("Infó"), uic::groupLibrary(), uic::SimpleHidden | uic::Textual);
    if (treeBtn_) uic::tag(treeBtn_, "library.treeToggle", TR("Kategóriafa kapcsoló"), uic::groupLibrary(), uic::SimpleHidden);
    if (filterBtn_) uic::tag(filterBtn_, "library.filter", TR("Szűrő"), uic::groupLibrary(), uic::SimpleHidden | uic::Textual);

    model_ = new LibraryModel(db_, this);
    view_ = new QTableView;
    theme::stripeTable(view_);
    view_->setModel(model_);
    view_->verticalHeader()->hide();
    view_->verticalHeader()->setDefaultSectionSize(30);
    view_->setShowGrid(false);
    view_->setSelectionBehavior(QAbstractItemView::SelectRows);
    view_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    view_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    view_->setFrameShape(QFrame::NoFrame);
    view_->setSortingEnabled(true);
    view_->sortByColumn(1, Qt::AscendingOrder);
    view_->setDragEnabled(true);
    view_->setDragDropMode(QAbstractItemView::DragOnly);
    view_->setContextMenuPolicy(Qt::CustomContextMenu);
    view_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    view_->setIconSize(QSize(14, 14));
    view_->setAcceptDrops(false);
    auto *hh = view_->horizontalHeader();
    hh->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    hh->setHighlightSections(false);
    hh->setSectionResizeMode(0, QHeaderView::Stretch);
    hh->setSectionResizeMode(1, QHeaderView::Stretch);
    hh->setSectionResizeMode(2, QHeaderView::Fixed);
    hh->setSectionResizeMode(3, QHeaderView::Fixed);
    hh->setSectionResizeMode(4, QHeaderView::Fixed);
    hh->setSectionResizeMode(5, QHeaderView::Fixed);
    hh->setSectionResizeMode(6, QHeaderView::Fixed);
    hh->setSectionResizeMode(7, QHeaderView::Fixed);
    hh->setSectionResizeMode(8, QHeaderView::Fixed);
    hh->setSectionResizeMode(9, QHeaderView::Fixed);
    hh->moveSection(9, 4);   // az intró a hossz mellett látszik (a modellben az utolsó oszlop)
    view_->setColumnWidth(2, 150);
    view_->setColumnWidth(3, 64);
    view_->setColumnWidth(4, 130);
    view_->setColumnWidth(5, 70);
    view_->setColumnWidth(6, 50);
    view_->setColumnWidth(7, 72);
    view_->setColumnWidth(8, 120);
    view_->setColumnWidth(9, 64);
    view_->setColumnWidth(10, 120);
    view_->setColumnWidth(11, 100);
    // A fejlécen jobb gombbal: melyik oszlop látszik. A Szám alapból nem.
    showColumns_ = [this] {
        const QStringList hidden = QSettings().value(QStringLiteral("ui/columnHidden/library"), QStringList{QStringLiteral("11")}).toStringList();
        for (int c = 1; c < model_->columnCount(); ++c) view_->setColumnHidden(c, hidden.contains(QString::number(c)));
    };
    showColumns_();
    view_->horizontalHeader()->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(view_->horizontalHeader(), &QHeaderView::customContextMenuRequested, this, [this](const QPoint &p) {
        QMenu m;
        for (int c = 1; c < model_->columnCount(); ++c) {
            QAction *a = m.addAction(model_->headerData(c, Qt::Horizontal, Qt::DisplayRole).toString());
            Access::free(a);
            a->setCheckable(true);
            a->setChecked(!view_->isColumnHidden(c));
            connect(a, &QAction::toggled, this, [this, c](bool on) {
                QStringList h = QSettings().value(QStringLiteral("ui/columnHidden/library"), QStringList{QStringLiteral("11")}).toStringList();
                h.removeAll(QString::number(c));
                if (!on) h << QString::number(c);
                QSettings().setValue(QStringLiteral("ui/columnHidden/library"), h);
                showColumns_();
            });
        }
        m.exec(view_->horizontalHeader()->mapToGlobal(p));
    });
    makeColumnsResizable(view_, QStringLiteral("library"));
    applyFont();
    // Az oszlopok sorrendje (a fejléc húzásával) és a rendezés is megmarad.
    hh->setSectionsMovable(true);
    applyColumnOrder();
    connect(hh, &QHeaderView::sectionMoved, this, [hh] {
        QStringList order;
        for (int v = 0; v < hh->count(); ++v) order << QString::number(hh->logicalIndex(v));
        QSettings().setValue(QStringLiteral("ui/columnOrder/library"), order);
    });
    connect(hh, &QHeaderView::sortIndicatorChanged, this, [](int column, Qt::SortOrder o) {
        QSettings().setValue(QStringLiteral("ui/columnSort/library"),
                             QStringList{QString::number(column), o == Qt::DescendingOrder ? QStringLiteral("desc") : QStringLiteral("asc")});
    });
    view_->installEventFilter(this);
    setAcceptDrops(true);
    installEventFilter(this);

    empty_ = new QLabel;
    empty_->setObjectName("muted");
    empty_->setAlignment(Qt::AlignCenter);
    empty_->setWordWrap(true);
    disabledHint_ = new QLabel(TR("Kikapcsolt elemek: az ütemező és a fix pont előtti kitöltés nem választja őket, kézzel "
                                  "viszont a playlistbe húzhatók. Sérült fájl magától is ide kerül. Visszakapcsolás: jobb gomb."));
    disabledHint_->setObjectName("muted");
    disabledHint_->setWordWrap(true);
    disabledHint_->setContentsMargins(8, 4, 8, 4);
    disabledHint_->hide();
    rightLay->addWidget(disabledHint_);
    rightLay->addWidget(view_, 1);
    rightLay->addWidget(empty_, 1);
    layout_->addWidget(split, 1);

    // Lejátszott elemek: az adásnapló, a legutóbb játszott felül.
    log_ = new QTableWidget(0, 5);
    log_->setObjectName("playLog");
    theme::stripeTable(log_);
    log_->setHorizontalHeaderLabels({TR("Kezdés"), TR("Cím"), TR("Előadó"), TR("Típus"), TR("Hossz")});
    log_->verticalHeader()->hide();
    log_->verticalHeader()->setDefaultSectionSize(30);
    log_->setShowGrid(false);
    log_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    log_->setSelectionBehavior(QAbstractItemView::SelectRows);
    log_->setFrameShape(QFrame::NoFrame);
    log_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    log_->setToolTip(TR("Dupla kattintás: az elem a playlist végére kerül"));
    {
        auto *lh = log_->horizontalHeader();
        lh->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
        lh->setHighlightSections(false);
        lh->setSectionResizeMode(1, QHeaderView::Stretch);
        lh->setSectionResizeMode(2, QHeaderView::Stretch);
        log_->setColumnWidth(0, 120);
        log_->setColumnWidth(3, 90);
        log_->setColumnWidth(4, 64);
        makeColumnsResizable(log_, QStringLiteral("playLog"));
    }
    log_->hide();
    rightLay->addWidget(log_, 1);
    Access::tagDouble(log_, Access::Playlist);
    connect(log_, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        if (row >= 0 && row < log_->rowCount())
            if (const int id = log_->item(row, 0)->data(Qt::UserRole).toInt(); id > 0 && db_->item(id).id) emit addToPlaylist({id});
    });
    logTimer_ = new QTimer(this);
    logTimer_->setInterval(10000);   // a hossz a lejátszás végén íródik be
    connect(logTimer_, &QTimer::timeout, this, [this] {
        if (logMode()) reloadLog();
        view_->viewport()->update();    // éjfélkor a „ma játszott” jelölés eltűnik
    });
    logTimer_->start();
    connect(viewMode_, &ViewTabs::activated, this, [this](int i) {
        if (i == 2) viewMode_->setCurrent(logMode_ ? 1 : 0);   // a cartwall külön panel: a főablak hozza előre
        else setLogMode(i == 1);
        emit viewRequested(i);
    });

    auto refilter = [this] { refilterNow(); };
    connect(search_, &QLineEdit::textChanged, this, refilter);
    connect(search_, &QLineEdit::textChanged, this, [this] { if (logMode()) reloadLog(); });
    connect(db_, &Database::itemsChanged, this, [this] {
        // Nem látható panel (például a playlist-szerkesztő oldalán, amíg az nincs elöl): a frissítés a megjelenéskor.
        if (!isVisible()) {
            reloadPending_ = true;
            return;
        }
        reloadFromDb();
    });
    connect(db_, &Database::itemAnalyzed, this, [this](int itemId) { model_->refreshItem(itemId); });
    connect(db_, &Database::itemsUpdated, this, [this](const QVector<Item> &items) {
        if (reloadPending_) return;      // a megjelenéskori teljes frissítés úgyis tartalmazza
        QElapsedTimer t;
        t.start();
        QHash<int, Item> fresh;
        fresh.reserve(items.size());
        for (const Item &it : items) fresh.insert(it.id, it);
        const qint64 a = t.elapsed();
        model_->refreshItems(fresh);
        if (qEnvironmentVariableIsSet("ETER_ITEMS_TRACE")) std::fprintf(stderr, "hangtár frissítés: gyűjtés %lld ms, modell %lld ms\n", (long long)a, (long long)(t.elapsed() - a));
        if (logMode()) reloadLog();
    });
    connect(db_, &Database::itemPlayed, this, [this](int itemId, qint64 at) {
        model_->markPlayed(itemId, at);
        if (logMode()) reloadLog();
    });
    connect(db_, &Database::categoriesChanged, this, [this, refilter] {
        reloadCategories();
        refilter();
    });
    connect(catBtn, &QPushButton::clicked, this, &LibraryPanel::openCategories);
    Access::tagDouble(view_, Access::Playlist);
    connect(view_, &QTableView::doubleClicked, this, [this](const QModelIndex &i) {
        if (const Item *it = model_->itemAt(i.row())) emit addToPlaylist({it->id});
    });
    connect(view_, &QTableView::customContextMenuRequested, this, &LibraryPanel::contextMenu);
    connect(view_, &QTableView::pressed, this, [this] { emit selectionTouched(); });
    connect(view_->selectionModel(), &QItemSelectionModel::currentRowChanged, this, [this] { emit selectionTouched(); });
    connect(view_->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] { updateBulkBar(); });
    connect(model_, &QAbstractItemModel::modelReset, this, [this] { updateBulkBar(); });

    reloadCategories();
    refilter();
    reloadTree();
    updateTreeVisibility();
}

void LibraryPanel::refilterNow()
{
    {
        model_->setFilter(filterCategories(), search_->text());
        updateFilterBar();
        selectTreeNode();
        const bool none = model_->totalCount() == 0;
        view_->setVisible(!none);
        empty_->setVisible(none);
        if (none && model_->disabledView())
            empty_->setText(TR("Nincs kikapcsolt elem."));
        else if (none)
            empty_->setText(db_->itemCategories().isEmpty()
                ? TR("A hangtár még üres.\n\nElőször hozz létre legalább egy kategóriát a „Kategóriák…” gombbal,\n"
                                 "utána az „Importálás” gombbal olvashatsz be fájlokat vagy egy egész mappát.")
                : TR("A hangtár még üres.\n\nAz „Importálás” gombbal olvashatsz be fájlokat vagy egy egész mappát,\n"
                                 "vagy húzd ide őket a fájlkezelőből."));
    }
}

void LibraryPanel::setFooter(QWidget *footer) { layout_->addWidget(footer); }

void LibraryPanel::reloadCategories()
{
    cats_ = db_->itemCategories();
    if (selCat_ && std::none_of(cats_.begin(), cats_.end(), [this](const Category &c) { return c.id == selCat_; })) selCat_ = 0;
    if (!selKind_.isEmpty() && std::none_of(cats_.begin(), cats_.end(), [this](const Category &c) { return c.kind == selKind_; }))
        selKind_.clear();
    scheduleTreeReload();
}

QVector<int> LibraryPanel::selectedItemIds() const
{
    QVector<int> ids;
    QModelIndexList rows = view_->selectionModel()->selectedRows();
    std::sort(rows.begin(), rows.end(), [](const QModelIndex &a, const QModelIndex &b) { return a.row() < b.row(); });
    for (const QModelIndex &i : rows)
        if (const Item *it = model_->itemAt(i.row())) ids << it->id;
    return ids;
}

void LibraryPanel::selectItems(const QVector<int> &ids)
{
    if (ids.isEmpty()) return;
    setView(0);
    const QSet<int> idSet(ids.begin(), ids.end());
    auto findRows = [this, &idSet] {
        QList<int> out;
        for (int r = 0; r < model_->rowCount(); ++r)
            if (const Item *it = model_->itemAt(r); it && idSet.contains(it->id)) out << r;
        return out;
    };
    QList<int> rows = findRows();
    if (rows.size() < ids.size()) {
        // Valamelyik kiesik a szűrőből: a szűrő törlése (minden kategória, üres keresés).
        search_->clear();
        selCat_ = 0;
        selKind_.clear();
        model_->setSmart(QString());
        model_->setFilter(filterCategories(), QString());
        updateFilterBar();
        selectTreeNode();
        rows = findRows();
    }
    view_->clearSelection();
    QItemSelection sel;
    for (int r : rows) sel.select(model_->index(r, 0), model_->index(r, model_->columnCount() - 1));
    view_->selectionModel()->select(sel, QItemSelectionModel::Select);
    if (!rows.isEmpty()) view_->scrollTo(model_->index(rows.first(), 0), QAbstractItemView::PositionAtCenter);
}

void LibraryPanel::setInfoOpen(bool open)
{
    if (!infoBtn_) return;
    infoBtn_->setProperty("active", open);
    infoBtn_->style()->unpolish(infoBtn_);
    infoBtn_->style()->polish(infoBtn_);
}

Item LibraryPanel::currentItem() const
{
    const Item *it = model_->itemAt(view_->currentIndex().row());
    return it ? *it : Item{};
}

bool LibraryPanel::hasFocusInTable() const { return view_->hasFocus(); }

bool LibraryPanel::eventFilter(QObject *obj, QEvent *ev)
{
    if (obj == view_ && ev->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent *>(ev)->key();
        if (key == Qt::Key_Return || key == Qt::Key_Enter) {
            const QVector<int> ids = selectedItemIds();
            if (!ids.isEmpty()) emit addToPlaylist(ids);
            return true;
        }
        if (key == Qt::Key_Delete) {
            if (!remote_) deleteSelected();
            else if (const QVector<int> ids = selectedItemIds(); remoteEdit_ && !ids.isEmpty()) emit deleteRequested(ids);
            return true;
        }
    }
    if (obj == treePopup_ && ev->type() == QEvent::Hide && tree_->parentWidget() == treePopup_) {
        // A lenyíló fa bezárult: a fa visszakerül a helyére.
        split_->insertWidget(0, tree_);
        if (splitSizes_.size() == 2 && splitSizes_[0] > 0) split_->setSizes(splitSizes_);
        updateTreeVisibility();
    }
    if (obj == this) {
        if (ev->type() == QEvent::DragEnter) {
            auto *e = static_cast<QDragEnterEvent *>(ev);
            if (e->mimeData()->hasUrls()) {
                e->acceptProposedAction();
                return true;
            }
        } else if (ev->type() == QEvent::Drop) {
            auto *e = static_cast<QDropEvent *>(ev);
            QStringList paths;
            for (const QUrl &u : e->mimeData()->urls())
                if (u.isLocalFile()) paths << u.toLocalFile();
            if (!paths.isEmpty()) {
                e->acceptProposedAction();
                if (remote_) emit filesDropped(paths);
                else importPaths(paths);
                return true;
            }
        }
    }
    return QFrame::eventFilter(obj, ev);
}

void LibraryPanel::contextMenu(const QPoint &pos)
{
    const QVector<int> ids = selectedItemIds();
    if (ids.isEmpty()) return;
    QMenu menu(this);
    Access::tag(menu.addAction(TR("Hozzáadás a playlisthez"), this, [this, ids] { emit addToPlaylist(ids); }), Access::Playlist);
    Access::free(menu.addAction(TR("Előhallgatás"), this, [this] { emit previewRequested(); }));
    if (remote_) {
        if (remoteEdit_) {
            menu.addSeparator();
            menu.addAction(TR("Szerkesztés… (adatok, intro, outro)"), this, [this, ids] { emit editRequested(ids.first()); });
            menu.addSeparator();
            menu.addAction(TR("Törlés…"), this, [this, ids] { emit deleteRequested(ids); });
        }
        menu.exec(view_->viewport()->mapToGlobal(pos));
        return;
    }
    if (eter::isLineUrl(db_->item(ids.first()).path.toStdString()))
        menu.addAction(TR("Vonalbemenet beállításai… (bemenet, tervezett hossz)"), this, [this, ids] { editLine(ids.first()); });
    else if (eter::isStreamUrl(db_->item(ids.first()).path.toStdString()))
        menu.addAction(TR("Stream beállításai… (cím, tervezett hossz)"), this, [this, ids] { editStream(ids.first()); });
    menu.addAction(TR("Szerkesztés… (adatok, intro, outro)"), this, [this, ids] { emit editRequested(ids.first()); });
    menu.addAction(TR("Címkék újraolvasása a fájlokból…"), this, [this, ids] { TagRereadDialog(db_, ids, this).exec(); });
    if (!eter::isLineUrl(db_->item(ids.first()).path.toStdString()) && !eter::isStreamUrl(db_->item(ids.first()).path.toStdString())) {
        QAction *ext = menu.addAction(TR("Megnyitás külső szerkesztőben"), this, [this, id = ids.first()] {
            QString err;
            const bool ok = exted::open(db_, id, this, [this](const QString &changed) {
                if (changed.startsWith(QLatin1Char('!'))) emit message(TR("A külső szerkesztő nem indult el: %1").arg(changed.mid(1)));
                else if (!changed.isEmpty()) emit message(TR("A fájl megváltozott, a hossza frissült. A jelölőket érdemes átnézni."));
            }, &err);
            if (!ok) emit message(TR("A fájl nem érhető el: %1").arg(err));
        });
        ext->setEnabled(exted::configured());
        if (!exted::configured()) ext->setToolTip(TR("Beállítások → Állomás és rendszer → Külső hangszerkesztő"));
    }
    if (ids.size() == 1 && !eter::isLineUrl(db_->item(ids.first()).path.toStdString()) && !eter::isStreamUrl(db_->item(ids.first()).path.toStdString()))
        menu.addAction(TR("Hangfájl cseréje…"), this, [this, id = ids.first()] {
            const Item it = db_->item(id);
            const QString path = QFileDialog::getOpenFileName(window(), TR("Hangfájl cseréje: %1").arg(it.title), QFileInfo(it.path).absolutePath(),
                                                              TR("Hangfájlok") + QStringLiteral(" (*.mp3 *.wav *.flac *.ogg *.oga *.opus *.m4a *.aac *.mp2 *.aif *.aiff *.wma)"));
            if (!path.isEmpty()) replaceAudio(id, path);
        });
    if (ids.size() == 1 && db_->item(ids.first()).kind == QLatin1String("ad"))
        menu.addAction(TR("Reklámszerkesztő…"), this, [this, id = ids.first()] { emit spotEditorRequested(id); });
    if (const int no = ids.size() == 1 ? db_->item(ids.first()).cartNo : 0; no > 0)
        menu.addAction(TR("Változatok és rotáció…"), this, [this, no] { emit cartRequested(no); });
    Access::tag(menu.addAction(TR("Időzítés…"), this, [this, ids] { emit scheduleRequested(ids.first()); }), Access::Schedule);
    menu.addSeparator();
    QMenu *move = menu.addMenu(TR("Áthelyezés másik kategóriába"));
    for (const Category &c : db_->itemCategories()) {
        move->addAction(swatch(QColor(c.color)), c.name, this, [this, ids, c] {
            db_->setItemsCategory(ids, c.id);
            emit message(TR("%1 elem áthelyezve ide: %2").arg(ids.size()).arg(c.name));
        });
    }
    // Egy elem több kategóriában: a fő kategória marad, az elem a többiben is megjelenik (ütemező, szűrő, webes kérések).
    QVector<Item> sel;
    for (int id : ids) sel << db_->item(id);
    QMenu *copy = menu.addMenu(TR("Másolás másik kategóriába is"));
    copy->setToolTipsVisible(true);
    QSet<int> extraUsed;
    for (const Item &it : sel)
        for (int c : it.extraCategories) extraUsed.insert(c);
    for (const Category &c : db_->itemCategories()) {
        int inIt = 0, main = 0;
        for (const Item &it : sel) {
            if (it.categoryId == c.id) ++main;
            else if (it.extraCategories.contains(c.id)) ++inIt;
        }
        QAction *a = copy->addAction(swatch(QColor(c.color)), c.name, this, [this, ids, c] {
            db_->addItemsToCategory(ids, c.id);
            emit message(TR("%1 elem ebben a kategóriában is: %2").arg(ids.size()).arg(c.name));
        });
        if (main == sel.size()) a->setEnabled(false);              // ez a fő kategóriájuk
        a->setCheckable(inIt + main == sel.size() && main < sel.size());
        a->setChecked(inIt + main == sel.size() && main < sel.size());
        if (main == sel.size()) a->setToolTip(TR("Ez a fő kategóriája"));
    }
    // Önálló másolat: új fájl és új elem, minden adattal; utána a kettő külön szerkeszthető.
    QMenu *dup = menu.addMenu(TR("Önálló másolat készítése ide"));
    dup->setToolTipsVisible(true);
    for (const Category &c : db_->itemCategories()) {
        QAction *a = dup->addAction(swatch(QColor(c.color)), c.name, this, [this, ids, c] { copyItems(ids, c.id); });
        a->setToolTip(TR("A hangfájl is lemásolódik, az eredeti mellé; az új elem az összes adatot és jelölőt megkapja."));
    }
    if (!extraUsed.isEmpty()) {
        QMenu *remove = menu.addMenu(TR("Kivétel a további kategóriából"));
        for (const Category &c : db_->itemCategories()) {
            if (!extraUsed.contains(c.id)) continue;
            remove->addAction(swatch(QColor(c.color)), c.name, this, [this, ids, c] {
                db_->removeItemsFromCategory(ids, c.id);
                emit message(TR("%1 elem kivéve innen: %2 (a fájl és a fő kategória marad)").arg(ids.size()).arg(c.name));
            });
        }
    }
    // Az ütemező szabályaihoz: energia, napszak, tempó (több elemre egyszerre is).
    QMenu *energy = menu.addMenu(TR("Energia"));
    for (int e = 0; e <= 5; ++e) energy->addAction(Scheduler::energyName(e), this, [this, ids, e] { setEnergy(ids, e); });
    menu.addAction(TR("Napszakok…"), this, [this, ids] { editDayparts(ids); });
    menu.addAction(ids.size() == 1 ? TR("Tempó becslése") : TR("Tempó becslése (%1 elem)").arg(ids.size()), this,
                   [this, ids] { estimateTempo(ids); });
    menu.addAction(ids.size() == 1 ? TR("Hangnem becslése") : TR("Hangnem becslése (%1 elem)").arg(ids.size()), this,
                   [this, ids] { estimateTempo(ids, true); });
    menu.addAction(ids.size() == 1 ? TR("Csend levágása") : TR("Csend levágása (%1 elem)").arg(ids.size()), this,
                   [this, ids] { trimSilence(ids); });
    {
        QMenu *vm = menu.addMenu(ids.size() == 1 ? TR("Ének beállítása") : TR("Ének beállítása (%1 elem)").arg(ids.size()));
        for (int v : {vocal::Male, vocal::Female, vocal::Group, vocal::Mixed, vocal::Instrumental})
            vm->addAction(vocal::name(v) + QStringLiteral("\t") + vocal::letter(v), this, [this, ids, v] {
                db_->setItemVocal(ids, v);
                db_->notifyItemsChanged();
            });
        vm->addSeparator();
        vm->addAction(TR("Törlés (nem ismert)"), this, [this, ids] {
            db_->setItemVocal(ids, vocal::Unknown);
            db_->notifyItemsChanged();
        });
    }
    menu.addAction(ids.size() == 1 ? TR("Műfaj beállítása…") : TR("Műfaj beállítása… (%1 elem)").arg(ids.size()), this, [this, ids] {
        // Szabad szöveg; a legördülőben a hangtárban már használt műfajok. Üresen hagyva: törlés.
        QString cur;
        for (int id : ids) {
            const QString g = db_->item(id).genre;
            if (cur.isEmpty()) cur = g;
            else if (cur != g) { cur.clear(); break; }
        }
        QStringList all = db_->genres();
        if (!cur.isEmpty() && !all.contains(cur)) all.prepend(cur);     // több műfaj együtt („Pop, Rock”)
        bool ok = false;
        const QString g = QInputDialog::getItem(window(), TR("Műfaj beállítása"),
                                                TR("Műfaj, több is vesszővel elválasztva (üresen hagyva: nincs megadva):"), all, std::max<int>(0, int(all.indexOf(cur))), true, &ok);
        if (!ok) return;
        db_->setItemGenre(ids, g);
        db_->touchItems(ids);
        db_->notifyItemsChanged();
        emit message(g.simplified().isEmpty() ? TR("%1 elem műfaja törölve").arg(ids.size())
                                             : TR("%1 elem műfaja: %2").arg(ids.size()).arg(g.simplified()));
    });
    {
        // Időnyújtás tiltása a kijelölt zenéknél (egyszerre többnél is).
        QVector<Item> songs;
        for (int id : ids)
            if (const Item it = db_->item(id); it.kind == QLatin1String("music")) songs << it;
        if (!songs.isEmpty()) {
            const bool allOff = std::all_of(songs.cbegin(), songs.cend(), [](const Item &it) { return it.trans.noStretch; });
            QAction *a = menu.addAction(songs.size() == 1 ? TR("Időnyújtás tiltva") : TR("Időnyújtás tiltva (%1 elem)").arg(songs.size()), this, [this, songs, allOff] {
                db_->beginBatch();
                for (const Item &it : songs) {
                    ClockTrans t = it.trans;
                    t.noStretch = !allOff;
                    db_->setItemTrans({it.id}, t);
                }
                db_->endBatch();
                db_->notifyItemsChanged();
            });
            a->setCheckable(true);
            a->setChecked(allOff);
        }
    }
    if (ArtistInfoService *info = ArtistInfoService::instance(); info && info->anyEnabled())
        menu.addAction(ids.size() == 1 ? TR("Előadói adatok lekérése") : TR("Előadói adatok lekérése (%1 elem)").arg(ids.size()),
                       this, [info, ids] { info->requestItems(ids, true); });
    if (ids.size() > 1) {
        menu.addAction(TR("Hangnem törlése (%1 elem)").arg(ids.size()), this, [this, ids] {
            db_->setItemKey(ids, 0);
            db_->notifyItemsChanged();
        });
    }
    menu.addSeparator();
    if (model_->disabledView())
        menu.addAction(ids.size() == 1 ? TR("Visszakapcsolás") : TR("Visszakapcsolás (%1 elem)").arg(ids.size()), this,
                       [this, ids] { setItemsEnabled(ids, true); });
    else
        menu.addAction(ids.size() == 1 ? TR("Kikapcsolás (az ütemező nem választja)") : TR("Kikapcsolás (%1 elem)").arg(ids.size()), this,
                       [this, ids] { setItemsEnabled(ids, false); });
    menu.addAction(TR("Mentés csomagba…"), this, [this, ids] { emit packageRequested(ids); });
    menu.addAction(TR("Küldés másik Éternek…"), this, [this, ids] { emit sendRequested(ids); });
    menu.addAction(TR("Törlés…"), this, &LibraryPanel::deleteSelected);
    menu.exec(view_->viewport()->mapToGlobal(pos));
}

// A hang cseréje: ugyanaz az elem marad (cím, kategória, előzmények, playlistek), csak a fájlja és a hossza változik.
bool LibraryPanel::replaceAudio(int id, const QString &path)
{
    const Item it = db_->item(id);
    if (const int other = db_->itemIdByPath(path); other && other != id) {
        emit message(TR("Ez a fájl már egy másik elemé a hangtárban: %1").arg(db_->item(other).title));
        return false;
    }
    eter::Decoder dec;
    if (!dec.open(path.toStdString()) || dec.durationFrames() <= 0) {
        emit message(TR("Nem hangfájl, vagy nem olvasható: %1").arg(QFileInfo(path).fileName()));
        return false;
    }
    const qint64 ms = dec.durationFrames() * 1000 / eter::kRate;
    const QFileInfo fi(path);
    QString err;
    if (!db_->refreshItemFile(id, path, fi.size(), fi.lastModified().toSecsSinceEpoch(), ms, it.durationMs, &err)) {
        emit message(TR("A hangfájl nem cserélhető: %1").arg(err));
        return false;
    }
    db_->touchItems({id});
    elog::info(QStringLiteral("Hangtár"), QStringLiteral("„%1” hangja lecserélve: %2 → %3").arg(it.title, it.path, path));
    db_->notifyItemAnalyzed(id);
    db_->notifyItemsChanged();
    emit message(TR("„%1” hangja lecserélve (hossz: %2 → %3). A jelölőket érdemes átnézni.").arg(it.title, formatMs(it.durationMs), formatMs(ms)));
    return true;
}

QVector<int> LibraryPanel::copyItems(const QVector<int> &ids, int categoryId)
{
    QVector<int> out;
    QStringList failed;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    for (int id : ids) {
        const Item it = db_->item(id);
        const QFileInfo fi(it.path);
        if (it.path.contains(QLatin1String("://")) || !fi.exists()) { failed << it.title; continue; }
        QString target;
        for (int n = 1; n < 1000; ++n) {
            const QString suffix = n == 1 ? TR("másolat") : TR("másolat") + QLatin1Char(' ') + QString::number(n);
            target = fi.dir().filePath(QStringLiteral("%1 - %2.%3").arg(fi.completeBaseName(), suffix, fi.suffix()));
            if (!QFileInfo::exists(target) && !db_->itemIdByPath(target)) break;
        }
        // Nagy fájl vagy hálózati mappa: a másolás külön szálon, közben a felület él (a kezelés tiltva).
        bool ok = false;
        QEventLoop loop;
        std::thread copy([&] {
            ok = QFile::copy(it.path, target);
            QMetaObject::invokeMethod(&loop, "quit", Qt::QueuedConnection);
        });
        loop.exec(QEventLoop::ExcludeUserInputEvents);
        copy.join();
        QString err;
        const int n = ok ? db_->duplicateItem(id, target, categoryId, &err) : 0;
        if (n) out << n;
        else {
            if (ok) QFile::remove(target);
            failed << it.title;
        }
    }
    QApplication::restoreOverrideCursor();
    if (!out.isEmpty()) {
        emit db_->categoriesChanged();
        db_->notifyItemsChanged();
    }
    emit message(failed.isEmpty() ? TR("%1 önálló másolat készült.").arg(out.size())
                                  : TR("%1 önálló másolat készült; nem sikerült: %2").arg(out.size()).arg(failed.join(QStringLiteral(", "))));
    return out;
}

void LibraryPanel::deleteSelected()
{
    if (const QVector<int> ids = selectedItemIds(); !ids.isEmpty()) emit deleteRequested(ids);
}

void LibraryPanel::chooseFiles()
{
    auto *dlg = new QFileDialog(this, TR("Fájlok importálása"), QSettings().value("ui/lastDir").toString(),
                                TR("Hangfájlok (*.%1);;Minden fájl (*)").arg(audioExtensions().join(" *.")));
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setFileMode(QFileDialog::ExistingFiles);
    connect(dlg, &QFileDialog::filesSelected, this, [this](const QStringList &files) {
        if (files.isEmpty()) return;
        QSettings().setValue("ui/lastDir", QFileInfo(files.first()).absolutePath());
        importPaths(files);
    });
    showNonModal(dlg);
}

void LibraryPanel::chooseFolder()
{
    auto *dlg = new QFileDialog(this, TR("Mappa importálása"), QSettings().value("ui/lastDir").toString());
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setFileMode(QFileDialog::Directory);
    dlg->setOption(QFileDialog::ShowDirsOnly, true);
    connect(dlg, &QFileDialog::filesSelected, this, [this](const QStringList &dirs) {
        if (dirs.isEmpty()) return;
        QSettings().setValue("ui/lastDir", dirs.first());
        importPaths(dirs);
    });
    showNonModal(dlg);
}

void LibraryPanel::chooseList()
{
    auto *dlg = new ListImportDialog(db_, window());
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    connect(dlg, &ListImportDialog::importRequested, this, &LibraryPanel::importList);
    showNonModal(dlg);
    QMetaObject::invokeMethod(dlg, [dlg] { dlg->browseForList(); }, Qt::QueuedConnection);
}

// A lista adatainak hangtárba írása: az új fájlokat az ismert importálás veszi fel (címke, hossz), utána kerülnek rájuk a
// listából a jelölőpontok és a többi adat. A hiányzó fájlokról jelentés készül.
void LibraryPanel::importList(const QVector<listimp::Record> &records, bool updateExisting)
{
    const QHash<QString, int> known = db_->itemPathIds();
    QStringList toImport, missing;
    QVector<listimp::Record> work;
    int skipped = 0;
    QSet<QString> queued;
    for (const listimp::Record &r : records) {
        const bool inDb = known.contains(r.path);
        if (inDb && !updateExisting) { ++skipped; continue; }
        if (!inDb && !eter::isStreamUrl(r.path.toStdString()) && !QFileInfo::exists(r.path)) { missing << r.path; continue; }
        work << r;
        if (!inDb && !queued.contains(r.path)) { queued.insert(r.path); toImport << r.path; }
    }
    auto apply = [this, work, missing, skipped, known](const QVector<int> &) {
        int updated = 0, added = 0, createdCats = 0;
        QSet<QString> unknownCats;
        QHash<QString, int> catCache;                 // a lista kategória-szövege → kategória (soronként ne keressen újra)
        db_->beginBatch();
        for (const listimp::Record &r : work) {
            const int id = db_->itemIdByPath(r.path);
            if (!id) { continue; }
            known.contains(r.path) ? ++updated : ++added;
            const Item it = db_->item(id);
            QString album;
            int year = 0;
            db_->itemExtra(id, &album, &year);
            int cat = it.categoryId;
            if (!r.category.isEmpty()) {
                // Név vagy útvonal („80s/Rock”, „THE MIX › 80s › Rock”); ha az útvonal eleje megvan, a hiányzó
                // alkategóriák létrejönnek alatta.
                const QString key = r.category.toLower();
                auto found = catCache.constFind(key);
                const int c = found != catCache.constEnd() ? *found : db_->categoryByPath(r.category, true, &createdCats);
                catCache.insert(key, c);
                if (c) cat = c;
                else unknownCats.insert(r.category);
            }
            const QString title = r.title.isEmpty() ? it.title : r.title, artist = r.artist.isEmpty() ? it.artist : r.artist;
            if (cat != it.categoryId || title != it.title || artist != it.artist || (!r.album.isEmpty() && r.album != album) ||
                (r.year > 0 && r.year != year))
                db_->updateItemDetails(id, cat, title, artist, r.album.isEmpty() ? album : r.album, r.year > 0 ? r.year : year);
            // Jelölőpontok: a lista értékei (ms a fájl elejétől); ami nincs az adatban, marad.
            const qint64 dur = it.durationMs;
            qint64 cue = r.cueMs >= 0 ? r.cueMs : it.cueInMs;
            qint64 intro = r.introMs > 0 ? r.introMs : it.introMs;
            qint64 mix = r.mixMs > 0 ? r.mixMs : it.userMixOutMs;
            // A StationPlaylist a szám végére állított Segue-t is kiírja: az nem mix pont.
            if (r.mixMs > 0 && dur > 0 && r.mixMs >= dur - 500) mix = it.userMixOutMs;
            if (dur > 0) {
                if (cue >= dur) cue = 0;
                if (intro >= dur) intro = it.introMs;
            }
            if (intro > 0 && intro <= cue) intro = 0;
            if (mix > 0 && mix <= cue) mix = it.userMixOutMs;
            if (cue != it.cueInMs || intro != it.introMs || mix != it.userMixOutMs) db_->setItemMarkers(id, cue, intro, mix);
            if (r.energy > 0 || r.bpm > 0)
                db_->setItemFlow({id}, r.energy > 0 ? r.energy : it.energy, r.bpm > 0 ? r.bpm : it.bpm, it.dayparts);
            if (r.key > 0) db_->setItemKey({id}, r.key);
            if (r.vocal > 0) db_->setItemVocal({id}, r.vocal);
            if (!r.genre.isEmpty() && r.genre.simplified() != it.genre) db_->setItemGenre({id}, r.genre);
            if (r.lastPlayed > 0) db_->setItemLastPlayed(id, r.lastPlayed);
        }
        db_->endBatch();
        db_->notifyItemsChanged();
        QStringList parts{TR("Lista importálva: %1 új, %2 frissített elem").arg(added).arg(updated)};
        if (skipped) parts << TR("%1 már szerepelt (kihagyva)").arg(skipped);
        if (createdCats) parts << TR("%1 új alkategória").arg(createdCats);
        if (!unknownCats.isEmpty()) {
            QStringList names(unknownCats.begin(), unknownCats.end());
            names.sort();
            parts << TR("ismeretlen kategória (az elem a régiben maradt): %1").arg(names.mid(0, 5).join(QStringLiteral(", "))
                                                                                  + (names.size() > 5 ? QStringLiteral(" …") : QString()));
        }
        if (!missing.isEmpty()) parts << TR("%1 fájl hiányzik").arg(missing.size());
        emit message(parts.join(QStringLiteral(" · ")));
        if (!missing.isEmpty()) {
            auto *box = new QMessageBox(QMessageBox::Warning, TR("Hiányzó fájlok"),
                                        TR("%1 fájlt nem találtunk ezen a gépen, ezeket nem importáltuk. Ellenőrizd az útvonal-cserét.")
                                            .arg(missing.size()),
                                        QMessageBox::Ok, window());
            box->setDetailedText(missing.mid(0, 500).join(QLatin1Char('\n')) +
                                 (missing.size() > 500 ? QStringLiteral("\n") + TR("… és még %1").arg(missing.size() - 500) : QString()));
            box->setAttribute(Qt::WA_DeleteOnClose);
            box->open();
        }
    };
    if (toImport.isEmpty()) apply({});
    else importPaths(toImport, apply);
}

void LibraryPanel::importPaths(const QStringList &paths, Done done)
{
    if (importDialog_) {
        emit message(TR("Már folyamatban van egy importálás, előbb azt fejezd be."));
        importDialog_->raise();
        importDialog_->activateWindow();
        return;
    }
    auto *dlg = new ImportDialog(db_, paths, window());
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    importDialog_ = dlg;
    connect(dlg, &ImportDialog::categoriesRequested, this, &LibraryPanel::openCategories);
    connect(dlg, &ImportDialog::imported, this, [this, done](const QVector<int> &ids, int added, int existing, int failed) {
        QStringList parts{TR("%1 új elem importálva").arg(added)};
        if (existing) parts << TR("%1 már szerepelt a hangtárban").arg(existing);
        if (failed) parts << TR("%1 fájl nem olvasható hangként").arg(failed);
        emit message(parts.join(QStringLiteral(" · ")));
        if (done) done(ids);
    });
    showNonModal(dlg);
}

void LibraryPanel::openCategories()
{
    if (!categoriesDialog_) {
        categoriesDialog_ = new CategoriesDialog(db_, window());
        categoriesDialog_->setAttribute(Qt::WA_DeleteOnClose);
    }
    showNonModal(categoriesDialog_);
}

// ---------------------------------------------------------- importálás

ImportDialog::ImportDialog(Database *db, const QStringList &paths, QWidget *parent)
    : QDialog(parent), db_(db), paths_(paths)
{
    setWindowTitle(TR("Importálás a hangtárba"));
    setMinimumWidth(520);
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 14);
    root->setSpacing(12);

    summary_ = new QLabel;
    summary_->setObjectName("panelTitle");
    summary_->setWordWrap(true);
    root->addWidget(summary_);

    bool hasDir = false;
    for (const QString &p : paths_) hasDir = hasDir || QFileInfo(p).isDir();
    recursive_ = new QCheckBox(TR("Az almappákkal együtt"));
    recursive_->setChecked(true);
    recursive_->setVisible(hasDir);
    root->addWidget(recursive_);

    auto *row = new QHBoxLayout;
    auto *label = new QLabel(TR("Kategória"));
    category_ = new QComboBox;
    category_->setMinimumWidth(240);
    label->setBuddy(category_);
    manage_ = new QPushButton(TR("Kategóriák…"));
    row->addWidget(label);
    row->addWidget(category_, 1);
    row->addWidget(manage_);
    root->addLayout(row);

    auto *hint = new QLabel(TR("Minden beolvasott elem ebbe a kategóriába kerül; később áthelyezhetők. "
                                           "A hangtárban már szereplő fájlok nem kerülnek be még egyszer."));
    hint->setObjectName("small");
    hint->setWordWrap(true);
    root->addWidget(hint);

    progress_ = new QProgressBar;
    progress_->setTextVisible(false);
    progress_->setVisible(false);
    root->addWidget(progress_);
    root->addStretch(1);

    auto *buttons = new QHBoxLayout;
    cancel_ = new QPushButton(TR("Mégse"));
    go_ = new QPushButton(TR("Importálás"));
    go_->setProperty("accent", true);
    go_->setDefault(true);
    go_->setMinimumWidth(110);
    buttons->addStretch(1);
    buttons->addWidget(cancel_);
    buttons->addWidget(go_);
    root->addLayout(buttons);

    timer_ = new QTimer(this);
    timer_->setInterval(50);
    connect(timer_, &QTimer::timeout, this, &ImportDialog::step);
    scanTimer_ = new QTimer(this);
    scanTimer_->setInterval(200);
    connect(scanTimer_, &QTimer::timeout, this, [this] {
        if (!scan_) return;
        summary_->setText(TR("Hangfájlok keresése… %1 találat (%2 fájl átnézve)")
                              .arg(i18n::locale().toString(scan_->found.load()), i18n::locale().toString(scan_->seen.load())));
    });
    connect(recursive_, &QCheckBox::toggled, this, &ImportDialog::rescan);
    connect(manage_, &QPushButton::clicked, this, &ImportDialog::categoriesRequested);
    connect(cancel_, &QPushButton::clicked, this, &QDialog::reject);
    connect(go_, &QPushButton::clicked, this, &ImportDialog::start);
    connect(category_, &QComboBox::currentIndexChanged, this, [this] {
        go_->setEnabled(!running_ && !scanning_ && !files_.isEmpty() && category_->currentData().toInt() > 0);
    });
    connect(db_, &Database::categoriesChanged, this, [this] {
        if (!running_) reloadCategories(category_->currentData().toInt());
    });
    connect(this, &QDialog::finished, this, [this] {
        if (scan_) scan_->cancel = true;
        if (!running_) return;
        // Megszakítás: ami eddig bekerült (és ami már beolvasva várakozik), megmarad.
        if (read_) read_->cancel = true;
        step();
        finish();
    });

    reloadCategories();
    rescan();
}

ImportDialog::~ImportDialog()
{
    if (scan_) scan_->cancel = true;
    if (read_) read_->cancel = true;
}

void ImportDialog::rescan()
{
    // A keresés háttérszálon: hálózati meghajtón egy nagy mappa átnézése percekig tarthat, ezalatt a program (és az adás)
    // nem állhat meg. A kategória közben is kiválasztható.
    if (scan_) scan_->cancel = true;
    auto job = std::make_shared<ImportScanJob>();
    scan_ = job;
    const int gen = ++scanGen_;
    scanning_ = true;
    files_.clear();
    go_->setEnabled(false);
    summary_->setText(TR("Hangfájlok keresése…"));
    progress_->setRange(0, 0);
    progress_->setVisible(true);
    scanTimer_->start();
    QPointer<ImportDialog> self(this);
    QThread *t = QThread::create([job, paths = paths_, recursive = recursive_->isChecked(), self, gen] {
        const QStringList files = collectFiles(paths, recursive, job.get());
        if (QCoreApplication::closingDown() || job->cancel) return;
        QMetaObject::invokeMethod(qApp, [self, gen, files, job] {
            if (self) self->scanDone(gen, files, job->cancel);
        }, Qt::QueuedConnection);
    });
    connect(t, &QThread::finished, t, &QObject::deleteLater);
    t->start(QThread::LowPriority);
}

void ImportDialog::scanDone(int gen, const QStringList &files, bool cancelled)
{
    if (gen != scanGen_ || cancelled) return;
    scanning_ = false;
    scanTimer_->stop();
    scan_.reset();
    files_ = files;
    progress_->setVisible(false);
    progress_->setRange(0, 1);
    summary_->setText(files_.isEmpty() ? TR("Nem található hangfájl a kijelölésben.")
                                       : TR("%1 hangfájl beolvasása").arg(i18n::locale().toString(int(files_.size()))));
    go_->setEnabled(!files_.isEmpty() && category_->currentData().toInt() > 0);
}

void ImportDialog::reloadCategories(int selectId)
{
    const QVector<Category> cats = db_->itemCategories();
    // Ha most jött létre az első/új kategória, azt választjuk ki.
    QSet<int> before;
    for (int i = 0; i < category_->count(); ++i) before << category_->itemData(i).toInt();
    category_->blockSignals(true);
    category_->clear();
    category_->addItem(cats.isEmpty() ? TR("Még nincs kategória – hozz létre egyet")
                                      : TR("Válassz kategóriát…"), 0);
    int fresh = 0;
    for (const Category &c : cats) {
        category_->addItem(swatch(QColor(c.color)), QStringLiteral("%1 · %2").arg(c.label(), kindLabel(c.kind)), c.id);
        if (!before.isEmpty() && !before.contains(c.id)) fresh = c.id;
    }
    const int want = fresh ? fresh : selectId;
    category_->setCurrentIndex(std::max(0, category_->findData(want)));
    category_->blockSignals(false);
    go_->setEnabled(!running_ && !scanning_ && !files_.isEmpty() && category_->currentData().toInt() > 0);
}

void ImportDialog::start()
{
    categoryId_ = category_->currentData().toInt();
    if (categoryId_ <= 0 || files_.isEmpty()) return;
    running_ = true;
    go_->setEnabled(false);
    category_->setEnabled(false);
    recursive_->setEnabled(false);
    manage_->setEnabled(false);
    cancel_->setText(TR("Megszakítás"));
    progress_->setRange(0, files_.size());
    progress_->setValue(0);
    progress_->setVisible(true);
    db_->beginBatch();
    // A címkék olvasása (fájlok megnyitása, hálózaton lassú) háttérszálon; az adatbázisba a fő szál ír, rövid
    // szeletekben (step), így a felület és az adás kezelhető marad.
    auto job = std::make_shared<ImportReadJob>();
    read_ = job;
    QThread *t = QThread::create([job, files = files_, known = db_->itemPathIds(), cat = categoryId_] {
        QVector<ImportReadJob::Result> batch;
        auto flush = [&] {
            std::lock_guard<std::mutex> lock(job->mutex);
            job->ready += batch;
            batch.clear();
        };
        QElapsedTimer since;
        since.start();
        for (const QString &path : files) {
            if (job->cancel) break;
            ImportReadJob::Result r;
            r.path = path;
            r.existingId = known.value(path);
            if (!r.existingId) {
                eter::Decoder dec;
                if (dec.open(path.toStdString())) {
                    r.ok = true;
                    Item &it = r.item;
                    it.categoryId = cat;
                    it.path = path;
                    it.title = QString::fromStdString(dec.title()).trimmed();
                    it.artist = QString::fromStdString(dec.artist()).trimmed();
                    it.genre = QString::fromStdString(dec.genre()).simplified().left(80);
                    r.album = QString::fromStdString(dec.album()).trimmed().left(200);
                    r.year = dec.year();
                    if (it.title.isEmpty()) {
                        // Címke nélkül a fájlnévből: „Előadó - Cím"
                        const QString base = QFileInfo(path).completeBaseName();
                        const int dash = base.indexOf(QStringLiteral(" - "));
                        if (dash > 0 && it.artist.isEmpty()) {
                            it.artist = base.left(dash).trimmed();
                            it.title = base.mid(dash + 3).trimmed();
                        } else {
                            it.title = base;
                        }
                    }
                    it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
                    it.musicKey = mkey::parse(QString::fromStdString(dec.keyTag()));
                    it.bpm = mkey::parseBpm(QString::fromStdString(dec.bpmTag()));
                }
            }
            batch << r;
            if (batch.size() >= 200 || since.elapsed() > 100) {
                flush();
                since.restart();
            }
        }
        flush();
        job->done = true;
    });
    connect(t, &QThread::finished, t, &QObject::deleteLater);
    t->start(QThread::LowPriority);
    timer_->start();
}

void ImportDialog::step()
{
    if (!read_ || !running_) return;
    QVector<ImportReadJob::Result> got;
    {
        std::lock_guard<std::mutex> lock(read_->mutex);
        got.swap(read_->ready);
    }
    // Az adatbázisba írás rövid szeletekben (ami nem fér bele, visszakerül a sor elejére).
    QElapsedTimer clock;
    clock.start();
    int i = 0;
    for (; i < got.size() && clock.elapsed() < 25; ++i) {
        const ImportReadJob::Result &r = got[i];
        ++index_;
        if (const int id = r.existingId ? r.existingId : db_->itemIdByPath(r.path)) {
            ids_ << id;
            ++existing_;
        } else if (!r.ok) {
            ++failed_;
        } else if (const int nid = db_->addItem(r.item)) {
            if (!r.album.isEmpty() || r.year > 0)
                db_->updateItemDetails(nid, r.item.categoryId, r.item.title, r.item.artist, r.album, r.year);
            ids_ << nid;
            ++added_;
        } else {
            ++failed_;
        }
    }
    if (i < got.size()) {
        std::lock_guard<std::mutex> lock(read_->mutex);
        read_->ready = got.mid(i) + read_->ready;
    }
    progress_->setValue(index_);
    summary_->setText(TR("Importálás: %1 / %2").arg(i18n::locale().toString(index_), i18n::locale().toString(int(files_.size()))));
    bool empty;
    {
        std::lock_guard<std::mutex> lock(read_->mutex);
        empty = read_->ready.isEmpty();
    }
    if (read_->done && empty && running_) {
        finish();
        accept();
    }
}

void ImportDialog::finish()
{
    if (!running_) return;
    timer_->stop();
    running_ = false;
    db_->endBatch();
    db_->notifyItemsChanged();
    emit db_->categoriesChanged();
    emit imported(ids_, added_, existing_, failed_);
}

// ----------------------------------------------------------- kategóriák

static const struct { const char *name; const char *hex; } kColors[] = {
    {"Szürke", "#3a4150"}, {"Kék", "#5cb0ff"},   {"Borostyán", "#f5a524"}, {"Zöld", "#45d483"},
    {"Lila", "#b99cff"},   {"Rózsaszín", "#ff9fb0"}, {"Türkiz", "#7fd6e8"}, {"Korall", "#ff8f85"},
};

QVector<QPair<QString, QString>> paletteColors()
{
    QVector<QPair<QString, QString>> out;
    for (const auto &c : kColors) out.push_back({i18n::text(c.name), QString::fromLatin1(c.hex)});
    return out;
}

QColor pickCustomColor(QWidget *parent, const QColor &current, const QString &title)
{
    // A paletta „egyéni színek” sorában a beépített színek, hogy azokból is könnyen lehessen kiindulni.
    int i = 0;
    for (const auto &c : kColors)
        if (i < QColorDialog::customCount()) QColorDialog::setCustomColor(i++, QColor(c.hex));
    return QColorDialog::getColor(current.isValid() ? current : QColor("#5cb0ff"), parent, title);
}

static const QLatin1String kCustomColor("custom");

void setComboColor(QComboBox *combo, const QString &hex)
{
    const QColor color(hex);
    if (!color.isValid()) return;
    const QString name = color.name();
    int at = -1;
    for (int i = 0; i < combo->count() && at < 0; ++i)
        if (combo->itemData(i).toString().compare(name, Qt::CaseInsensitive) == 0) at = i;
    if (at < 0) {
        // Egyéni szín: egy sor az „Egyéni szín…” előtt (egyszerre egy; a korábbi egyéni sor helyére).
        const int menu = combo->findData(QString(kCustomColor));
        const int slot = menu - 2;                       // az elválasztó előtti sor
        const bool reuse = slot >= int(std::size(kColors)) && combo->itemData(slot).toString().startsWith(QLatin1Char('#'));
        const QString label = TR("Egyéni (%1)").arg(name);
        if (reuse) {
            combo->setItemIcon(slot, swatch(color));
            combo->setItemText(slot, label);
            combo->setItemData(slot, name);
            at = slot;
        } else {
            // a beépített színek után, az elválasztó elé
            combo->insertItem(menu - 1, swatch(color), label, name);
            at = menu - 1;
        }
    }
    combo->setCurrentIndex(at);
    combo->setProperty("lastColorIndex", at);
}

void fillColorCombo(QComboBox *combo)
{
    combo->setIconSize(QSize(14, 14));
    for (const auto &c : kColors) combo->addItem(swatch(QColor(c.hex)), i18n::text(c.name), QString::fromLatin1(c.hex));
    combo->insertSeparator(combo->count());
    combo->addItem(TR("Egyéni szín…"), QString(kCustomColor));
    combo->setProperty("lastColorIndex", 0);
    // Az „Egyéni szín…” a színpalettát nyitja; mégse esetén marad az előző szín. (Ez a kapcsolat a hívó saját
    // kapcsolata előtt fut, így az már a választott színt látja.)
    QObject::connect(combo, &QComboBox::activated, combo, [combo](int index) {
        if (combo->itemData(index).toString() != kCustomColor) {
            combo->setProperty("lastColorIndex", index);
            return;
        }
        const int last = combo->property("lastColorIndex").toInt();
        const QColor c = pickCustomColor(combo->window(), QColor(combo->itemData(last).toString()), TR("Egyéni szín"));
        if (c.isValid()) setComboColor(combo, c.name());
        else combo->setCurrentIndex(last);
    });
}

namespace {
// A kategóriák fája: egy kategória húzással másik alá (vagy a típus sorára, gyökérnek) tehető.
class CategoryTreeWidget : public QTreeWidget {
public:
    std::function<void(int id, QTreeWidgetItem *target)> onMove;
    CategoryTreeWidget()
    {
        setHeaderHidden(true);
        setColumnCount(2);
        header()->setStretchLastSection(false);
        header()->setSectionResizeMode(0, QHeaderView::Stretch);
        header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        setDragDropMode(QAbstractItemView::InternalMove);
        setDefaultDropAction(Qt::MoveAction);
        setSelectionMode(QAbstractItemView::SingleSelection);
        setIndentation(16);
        setIconSize(QSize(14, 14));
        setUniformRowHeights(true);
    }

protected:
    void dropEvent(QDropEvent *e) override
    {
        QTreeWidgetItem *src = currentItem();
        QTreeWidgetItem *target = itemAt(e->position().toPoint());
        e->setDropAction(Qt::IgnoreAction);
        e->accept();
        if (!src || !target || src == target || src->data(0, Qt::UserRole).toInt() <= 0) return;
        if (onMove) onMove(src->data(0, Qt::UserRole).toInt(), target);
    }
};
}

CategoriesDialog::CategoriesDialog(Database *db, QWidget *parent) : QDialog(parent), db_(db)
{
    setWindowTitle(TR("Kategóriák"));
    setMinimumSize(760, 460);
    auto *root = new QHBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 14);
    root->setSpacing(16);

    auto *left = new QVBoxLayout;
    auto *tree = new CategoryTreeWidget;
    tree_ = tree;
    tree_->setMinimumWidth(300);
    tree_->setAccessibleName(TR("Kategóriák fája"));
    tree->onMove = [this](int id, QTreeWidgetItem *target) {
        const int targetCat = target->data(0, Qt::UserRole).toInt();
        QString err;
        if (!db_->setCategoryParent(id, targetCat > 0 ? targetCat : 0, &err)) {
            if (targetCat <= 0) err = TR("Más típusú kategória alá nem tehető (a típust a gyökér adja).");
            info_->setText(err);
            return;
        }
        if (targetCat <= 0) {
            // A típus sorára ejtve: gyökér lesz; a típusa a sor típusa (csak a saját típusán belül engedett).
            const QString kind = target->data(0, Qt::UserRole + 1).toString();
            for (const Category &c : db_->categories())
                if (c.id == id && c.kind != kind) {
                    info_->setText(TR("Más típusú kategória alá nem tehető (a típust a gyökér adja)."));
                    reload(id);
                    return;
                }
        }
        reload(id);
    };
    auto *addRow = new QHBoxLayout;
    auto *add = new QPushButton(TR("Új kategória"));
    add->setToolTip(TR("Új kategória a típus alatt (gyökér)"));
    addSub_ = new QPushButton(TR("Új alkategória"));
    addSub_->setToolTip(TR("Új kategória a kijelölt kategória alá"));
    addRow->addWidget(add);
    addRow->addWidget(addSub_);
    auto *nexgen = new QPushButton(TR("NexGen-készlet"));
    nexgen->setObjectName("nexgenCategories");
    nexgen->setToolTip(TR("Létrehozza a hiányzókat ezek közül: %1. A meglévő kategóriákhoz nem nyúl.").arg([] {
        QStringList n;
        for (const auto &c : Database::nexgenCategories()) n << c.name;
        return n.join(QStringLiteral(", "));
    }()));
    connect(nexgen, &QPushButton::clicked, this, [this] {
        const int n = db_->addNexgenCategories();
        reload();
        QMessageBox::information(this, TR("NexGen-készlet"), n ? TR("%1 új kategória készült.").arg(n) : TR("Már minden kategória megvan."));
    });
    addRow->addWidget(nexgen);
    addRow->addStretch(1);
    auto *dragHint = new QLabel(TR("Húzd a kategóriát egy másik alá (vagy a típus sorára), így áthelyezed az elemeivel és alkategóriáival együtt."));
    dragHint->setObjectName("small");
    dragHint->setWordWrap(true);
    left->addWidget(tree_, 1);
    left->addLayout(addRow);
    left->addWidget(dragHint);
    root->addLayout(left, 1);

    auto *right = new QVBoxLayout;
    right->setSpacing(10);
    path_ = new QLabel;
    path_->setObjectName("panelTitle");
    path_->setWordWrap(true);
    right->addWidget(path_);
    auto *form = new QFormLayout;
    form->setVerticalSpacing(10);
    name_ = new QLineEdit;
    name_->setMaxLength(60);
    parent_ = new QComboBox;
    parent_->setAccessibleName(TR("Szülő kategória"));
    parent_->setToolTip(TR("Alkategória: a szülője alatt jelenik meg; a típusát a szülőtől kapja. Az órasémák a szülő kategóriából az egész ágon válogatnak."));
    kind_ = new QComboBox;
    for (const QString &k : kindKeys()) kind_->addItem(kindLabel(k), k);
    color_ = new QComboBox;
    fillColorCombo(color_);
    form->addRow(TR("Név"), name_);
    form->addRow(TR("Szülő"), parent_);
    form->addRow(TR("Típus"), kind_);
    form->addRow(TR("Szín"), color_);
    mixTpl_ = new QComboBox;
    mixTpl_->setObjectName("categoryMixTemplate");
    mixTpl_->setToolTip(TR("Az ebbe a kategóriába tartozó elem utáni átmenetet az automatikus mix e sablon szerint keveri. "
                           "Sablont a Beállítások → Automatikus mix lapon lehet menteni."));
    form->addRow(TR("Mix sablon"), mixTpl_);
    transOut_ = new TransOutEdit(TR("Automatikus"));
    transOut_->setObjectName("categoryTransOut");
    form->addRow(TR("Utána"), transOut_);
    noStretch_ = new QCheckBox(TR("Időnyújtás tiltva ebben a kategóriában"));
    noStretch_->setObjectName("categoryNoStretch");
    noStretch_->setToolTip(TR("A fix pontok előtti időnyújtás (Ütemező → Szabályok) a kategória számait nem gyorsítja és nem lassítja; az alkategóriákra is érvényes. "
                              "A jingle, a reklám és a beszéd eleve kimarad."));
    form->addRow(QString(), noStretch_);
    right->addLayout(form);
    auto *kindHint = new QLabel(TR("A típus azt mondja meg a programnak, mire való a kategória "
                                   "(az ütemező ez alapján különbözteti meg például a zenét a reklámtól). "
                                   "Az alkategóriák a típust a gyökértől, a mix sablont és az „Utána” beállítást a szülőtől öröklik, ha nincs sajátjuk."));
    kindHint->setObjectName("small");
    kindHint->setWordWrap(true);
    right->addWidget(kindHint);
    info_ = new QLabel;
    info_->setObjectName("small");
    info_->setWordWrap(true);
    right->addWidget(info_);
    right->addStretch(1);
    auto *buttons = new QHBoxLayout;
    delete_ = new QPushButton(TR("Törlés…"));
    delete_->setProperty("danger", true);
    save_ = new QPushButton(TR("Mentés"));
    save_->setProperty("accent", true);
    save_->setDefault(true);
    auto *close = new QPushButton(TR("Bezárás"));
    buttons->addWidget(delete_);
    buttons->addStretch(1);
    buttons->addWidget(close);
    buttons->addWidget(save_);
    right->addLayout(buttons);
    root->addLayout(right, 1);

    connect(tree_, &QTreeWidget::currentItemChanged, this, [this] { showCurrent(); });
    auto startNew = [this](int parentId) {
        QString kind = kind_->currentData().toString();
        if (QTreeWidgetItem *cur = tree_->currentItem()) {
            const QString k = cur->data(0, Qt::UserRole + 1).toString();
            if (!k.isEmpty()) kind = k;
        }
        tree_->blockSignals(true);
        tree_->setCurrentItem(nullptr);
        tree_->blockSignals(false);
        editingId_ = 0;
        newParent_ = parentId;
        name_->clear();
        name_->setFocus();
        fillParents(0, kind, parentId);
        kind_->setCurrentIndex(std::max(0, kind_->findData(kind)));
        kind_->setEnabled(parentId == 0);
        fillTemplates(0, parentId);
        transOut_->setTrans(ClockTrans());
        noStretch_->setChecked(false);
        if (parentId)
            for (const Category &c : db_->categories())
                if (c.id == parentId) setComboColor(color_, c.color);
        delete_->setEnabled(false);
        save_->setText(TR("Létrehozás"));
        path_->setText(parentId ? db_->categoryPath(parentId) + QStringLiteral(" › …") : kindLabel(kind) + QStringLiteral(" › …"));
        info_->setText(parentId ? TR("Új alkategória: add meg a nevét, majd nyomd meg a Létrehozás gombot.")
                                : TR("Új kategória: add meg a nevét, majd nyomd meg a Létrehozás gombot."));
    };
    connect(add, &QPushButton::clicked, this, [startNew] { startNew(0); });
    connect(addSub_, &QPushButton::clicked, this, [this, startNew] {
        if (editingId_) startNew(editingId_);
    });
    connect(parent_, &QComboBox::activated, this, [this] {
        const int p = parent_->currentData().toInt();
        kind_->setEnabled(p == 0);
        if (p)
            for (const Category &c : db_->categories())
                if (c.id == p) kind_->setCurrentIndex(std::max(0, kind_->findData(c.kind)));
        fillTemplates(mixTpl_->currentData().toInt(), p);
    });
    connect(save_, &QPushButton::clicked, this, &CategoriesDialog::save);
    connect(delete_, &QPushButton::clicked, this, &CategoriesDialog::remove);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    connect(name_, &QLineEdit::returnPressed, this, &CategoriesDialog::save);

    reload();
}

void CategoriesDialog::fillTemplates(int select, int parentId)
{
    mixTpl_->clear();
    QString inherited = TR("Alapbeállítás");
    if (parentId) {
        const int t = categoryMixTemplate(db_, parentId);
        QString name = TR("Alapbeállítás");
        for (const MixTemplate &m : loadMixTemplates(db_))
            if (m.id == t) name = m.name;
        inherited = TR("A szülőtől: %1").arg(name);
    }
    mixTpl_->addItem(inherited, 0);
    for (const MixTemplate &t : loadMixTemplates(db_)) mixTpl_->addItem(t.name, t.id);
    mixTpl_->setCurrentIndex(std::max(0, mixTpl_->findData(select)));
    mixTpl_->setEnabled(mixTpl_->count() > 1 || select > 0);
}

void CategoriesDialog::fillParents(int id, const QString &kind, int select)
{
    parent_->clear();
    parent_->addItem(TR("— (gyökér: a típus alatt)"), 0);
    const QSet<int> own = id ? db_->categoryBranch(id) : QSet<int>();
    for (const Category &c : db_->categories()) {
        if (c.kind != kind || own.contains(c.id)) continue;      // a saját ága alá nem tehető
        parent_->addItem(swatch(QColor(c.color)), c.label(), c.id);
    }
    parent_->setCurrentIndex(std::max(0, parent_->findData(select)));
}

void CategoriesDialog::reload(int selectId)
{
    const QVector<Category> cats = db_->categories();
    QSet<int> closed;
    for (QTreeWidgetItemIterator it(tree_); *it; ++it)
        if ((*it)->childCount() && !(*it)->isExpanded()) closed.insert((*it)->data(0, Qt::UserRole).toInt());
    tree_->blockSignals(true);
    tree_->clear();
    QFont bold = tree_->font();
    bold.setBold(true);
    QTreeWidgetItem *select = nullptr;
    const QLocale loc;
    for (const QString &kind : kindKeys()) {
        auto *k = new QTreeWidgetItem(tree_);
        k->setText(0, kindLabel(kind).toUpper());
        k->setFont(0, bold);
        k->setForeground(0, theme::muted);
        k->setData(0, Qt::UserRole, -1);
        k->setData(0, Qt::UserRole + 1, kind);
        k->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDropEnabled);
        QHash<int, QTreeWidgetItem *> nodes;
        int kindTotal = 0;
        for (const Category &c : cats) {
            if (c.kind != kind) continue;
            QTreeWidgetItem *parentNode = nodes.value(c.parentId, k);
            auto *n = new QTreeWidgetItem(parentNode);
            QString tplName;
            if (const int tid = categoryOwnMixTemplate(db_, c.id))
                for (const MixTemplate &t : loadMixTemplates(db_))
                    if (t.id == tid) tplName = t.name;
            n->setText(0, c.name + (tplName.isEmpty() ? QString() : TR("  ·  mix: %1").arg(tplName)));
            n->setText(1, loc.toString(c.branchCount));
            n->setToolTip(1, TR("Saját elemei: %1 · az egész ágban: %2").arg(c.itemCount).arg(c.branchCount));
            n->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
            n->setForeground(1, theme::muted);
            n->setIcon(0, swatch(QColor(c.color)));
            n->setData(0, Qt::UserRole, c.id);
            n->setData(0, Qt::UserRole + 1, kind);
            n->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled);
            nodes.insert(c.id, n);
            if (c.depth == 0) kindTotal += c.branchCount;
            if (c.id == selectId) select = n;
        }
        k->setText(1, loc.toString(kindTotal));
        k->setTextAlignment(1, Qt::AlignRight | Qt::AlignVCenter);
        k->setForeground(1, theme::muted);
        if (!nodes.isEmpty() || !closed.contains(-1)) k->setExpanded(true);
        for (auto it = nodes.cbegin(); it != nodes.cend(); ++it)
            it.value()->setExpanded(!closed.contains(it.key()));
        if (nodes.isEmpty() && kind == QLatin1String("playlist")) k->setHidden(false);
    }
    if (!select && selectId == 0)
        for (QTreeWidgetItemIterator it(tree_); *it; ++it)
            if ((*it)->data(0, Qt::UserRole).toInt() > 0) {
                select = *it;
                break;
            }
    tree_->blockSignals(false);
    tree_->setCurrentItem(select);
    showCurrent();
}

void CategoriesDialog::showCurrent()
{
    const QTreeWidgetItem *item = tree_->currentItem();
    const int id = item ? item->data(0, Qt::UserRole).toInt() : 0;
    addSub_->setEnabled(id > 0);
    if (id <= 0) {
        editingId_ = 0;
        newParent_ = 0;
        name_->clear();
        const QString kind = item ? item->data(0, Qt::UserRole + 1).toString() : kind_->currentData().toString();
        kind_->setCurrentIndex(std::max(0, kind_->findData(kind)));
        kind_->setEnabled(true);
        fillParents(0, kind, 0);
        fillTemplates(0, 0);
        save_->setText(TR("Létrehozás"));
        delete_->setEnabled(false);
        path_->setText(kindLabel(kind) + QStringLiteral(" › …"));
        bool any = false;
        for (QTreeWidgetItemIterator it(tree_); *it && !any; ++it) any = (*it)->data(0, Qt::UserRole).toInt() > 0;
        info_->setText(!any ? TR("Még nincs kategória. Add meg az első nevét, például „Aktuális slágerek”.")
                            : TR("Új kategória ebben a típusban: add meg a nevét, majd nyomd meg a Létrehozás gombot."));
        return;
    }
    for (const Category &c : db_->categories()) {
        if (c.id != id) continue;
        editingId_ = id;
        newParent_ = 0;
        name_->setText(c.name);
        kind_->setCurrentIndex(std::max(0, kind_->findData(c.kind)));
        kind_->setEnabled(c.parentId == 0);
        fillParents(c.id, c.kind, c.parentId);
        setComboColor(color_, c.color);
        fillTemplates(categoryOwnMixTemplate(db_, c.id), c.parentId);
        transOut_->setTrans(categoryOwnTrans(db_, c.id));
        noStretch_->setChecked(categoryOwnTrans(db_, c.id).noStretch);
        save_->setText(TR("Mentés"));
        path_->setText(kindLabel(c.kind) + QStringLiteral(" › ") + c.label());
        int kids = 0;
        for (const Category &d : db_->categories())
            if (d.parentId == c.id) ++kids;
        delete_->setEnabled(true);
        QStringList parts{TR("Saját elemei: %1").arg(c.itemCount), TR("az egész ágban: %1").arg(c.branchCount)};
        if (kids) parts << TR("%1 közvetlen alkategória").arg(kids);
        info_->setText(parts.join(QStringLiteral(" · ")) + QStringLiteral(". ")
                       + TR("Az órasémák, amelyek ezt a kategóriát használják, az egész ágból válogatnak (ha a sémaelemen nincs „csak a saját elemei”)."));
    }
}

void CategoriesDialog::save()
{
    const QString name = name_->text().trimmed();
    if (name.isEmpty()) {
        info_->setText(TR("Adj nevet a kategóriának."));
        name_->setFocus();
        return;
    }
    const QString kind = kind_->currentData().toString();
    const QString color = color_->currentData().toString();
    const int parent = parent_->currentData().toInt();
    QString err;
    const int tpl = mixTpl_->currentData().toInt();
    if (editingId_) {
        setCategoryMixTemplate(db_, editingId_, tpl);
        ClockTrans trans = transOut_->trans();
        trans.noStretch = noStretch_->isChecked();
        setCategoryTrans(db_, editingId_, trans);
        int oldParent = 0;
        for (const Category &c : db_->categories())
            if (c.id == editingId_) oldParent = c.parentId;
        if (parent != oldParent && !db_->setCategoryParent(editingId_, parent, &err)) {
            info_->setText(err);
            return;
        }
        if (!db_->updateCategory(editingId_, name, kind, color, &err)) {
            info_->setText(err);
            return;
        }
        reload(editingId_);
    } else {
        const int id = db_->addCategory(name, kind, color, &err, parent);
        if (!id) {
            info_->setText(err);
            return;
        }
        ClockTrans trans = transOut_->trans();
        trans.noStretch = noStretch_->isChecked();
        setCategoryTrans(db_, id, trans);
        if (tpl) setCategoryMixTemplate(db_, id, tpl);
        emit db_->categoriesChanged();
        reload(id);
    }
}

void CategoriesDialog::remove()
{
    if (!editingId_) return;
    Category cur;
    int kids = 0;
    for (const Category &c : db_->categories()) {
        if (c.id == editingId_) cur = c;
        if (c.parentId == editingId_) ++kids;
    }
    bool toParent = false;
    if (cur.itemCount > 0 && !cur.parentId) {
        info_->setText(TR("%1 elem van benne; gyökér kategóriából csak üreset lehet törölni (vagy előbb tedd egy másik alá).").arg(cur.itemCount));
        return;
    }
    QString question = TR("Törlöd a(z) „%1” kategóriát?").arg(cur.label());
    if (cur.itemCount > 0 || kids > 0) {
        question += QStringLiteral("\n\n") + (cur.parentId ? TR("Az elemei (%1) és az alkategóriái (%2) a szülőhöz kerülnek: %3.")
                                                                  .arg(cur.itemCount).arg(kids).arg(db_->categoryPath(cur.parentId))
                                                            : TR("Az alkategóriái (%1) gyökér kategóriák lesznek.").arg(kids));
        toParent = cur.parentId > 0;
    }
    if (QMessageBox::question(this, TR("Kategória törlése"), question, QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    QString err;
    if (!db_->deleteCategory(editingId_, &err, toParent)) {
        info_->setText(err);
        return;
    }
    const int back = cur.parentId;
    editingId_ = 0;
    reload(back);
}

// ------------------------------------------------------------ adásnapló

static QString reasonLabel(const QString &r)
{
    if (r == "finished") return TR("végigment");
    if (r == "mixed") return TR("átúsztatva");
    if (r == "faded") return TR("kiúsztatva");
    if (r == "stopped") return TR("megállítva");
    if (r == "error") return TR("megszakadt");
    return TR("szól");
}

LogDialog::LogDialog(Database *db, QWidget *parent) : QDialog(parent), db_(db)
{
    setWindowTitle(TR("Adásnapló"));
    resize(860, 520);
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 14);
    root->setSpacing(10);
    table_ = new QTableWidget(0, 7);
    theme::stripeTable(table_);
    table_->setHorizontalHeaderLabels({TR("Kezdés"), TR("Hossz"), TR("Cím"),
                                       TR("Előadó"), TR("Típus"), TR("Lejátszó"),
                                       TR("Befejezés")});
    table_->verticalHeader()->hide();
    table_->verticalHeader()->setDefaultSectionSize(28);
    table_->setShowGrid(false);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    auto *hh = table_->horizontalHeader();
    hh->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    hh->setSectionResizeMode(2, QHeaderView::Stretch);
    hh->setSectionResizeMode(3, QHeaderView::Stretch);
    table_->setColumnWidth(0, 160);
    table_->setColumnWidth(1, 64);
    table_->setColumnWidth(4, 90);
    table_->setColumnWidth(5, 70);
    table_->setColumnWidth(6, 100);
    makeColumnsResizable(table_, QStringLiteral("logDialog"));
    root->addWidget(table_, 1);

    auto *buttons = new QHBoxLayout;
    auto *note = new QLabel(TR("A legutóbbi 2000 elem, a legfrissebb felül."));
    note->setObjectName("small");
    auto *refresh = new QPushButton(TR("Frissítés"));
    auto *exp = new QPushButton(TR("Exportálás CSV-be…"));
    auto *close = new QPushButton(TR("Bezárás"));
    buttons->addWidget(note);
    buttons->addStretch(1);
    buttons->addWidget(refresh);
    buttons->addWidget(exp);
    buttons->addWidget(close);
    root->addLayout(buttons);
    connect(refresh, &QPushButton::clicked, this, &LogDialog::reload);
    connect(exp, &QPushButton::clicked, this, &LogDialog::exportCsv);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    reload();
}

void LogDialog::reload()
{
    rows_ = db_->log(2000);
    table_->setRowCount(rows_.size());
    for (int r = 0; r < rows_.size(); ++r) {
        const LogRow &l = rows_[r];
        const QString cells[7] = {
            datetext::dateTime(eter::local(l.startedAt), true),
            l.endedAt > 0 ? formatMs((l.endedAt - l.startedAt) * 1000) : QString(),
            l.title, l.artist, kindLabel(l.kind), QString::number(l.player), reasonLabel(l.endReason)};
        for (int c = 0; c < 7; ++c) table_->setItem(r, c, new QTableWidgetItem(cells[c]));
    }
}

void LogDialog::exportCsv()
{
    auto *dlg = new QFileDialog(this, TR("Adásnapló exportálása"),
                                QDir::homePath() + QStringLiteral("/adasnaplo-%1.csv").arg(eter::today().toString(Qt::ISODate)),
                                TR("CSV (*.csv)"));
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setAcceptMode(QFileDialog::AcceptSave);
    dlg->setDefaultSuffix("csv");
    connect(dlg, &QFileDialog::fileSelected, this, [this](const QString &path) {
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) return;
        QTextStream out(&f);
        out.setEncoding(QStringConverter::Utf8);
        out.setGenerateByteOrderMark(true);       // táblázatkezelők így ismerik fel az ékezeteket
        auto q = [](QString s) { return '"' + s.replace('"', "\"\"") + '"'; };
        out << "kezdes;vege;cim;eloado;tipus;lejatszo;befejezes\n";
        for (const LogRow &l : rows_) {
            out << eter::isoWall(eter::local(l.startedAt)) << ';'
                << (l.endedAt > 0 ? eter::isoWall(eter::local(l.endedAt)) : QString()) << ';'
                << q(l.title) << ';' << q(l.artist) << ';' << q(kindLabel(l.kind)) << ';' << l.player << ';'
                << q(reasonLabel(l.endReason)) << '\n';
        }
    });
    showNonModal(dlg);
}

void LibraryPanel::setEnergy(const QVector<int> &ids, int energy)
{
    db_->setItemFlow(ids, energy, -1, -1);
    db_->notifyItemsChanged();
    emit message(energy ? TR("%1 elem energiája: %2").arg(ids.size()).arg(energy) : TR("%1 elem energiája törölve").arg(ids.size()));
}

void LibraryPanel::editDayparts(const QVector<int> &ids)
{
    const QVector<int> starts = Scheduler::daypartStarts(db_);
    int mask = db_->item(ids.first()).dayparts;
    QDialog dlg(this);
    dlg.setWindowTitle(ids.size() == 1 ? TR("Napszakok") : TR("Napszakok (%1 elem)").arg(ids.size()));
    auto *v = new QVBoxLayout(&dlg);
    auto *note = new QLabel(TR("Az ütemező ezt az elemet csak a bejelölt napszakokban teszi a playlistbe. "
                               "Ha egyik sincs bejelölve, bármikor szólhat."));
    note->setWordWrap(true);
    v->addWidget(note);
    QCheckBox *boxes[Scheduler::kDayparts];
    for (int p = 0; p < Scheduler::kDayparts; ++p) {
        const int to = p + 1 < Scheduler::kDayparts ? starts[p + 1] : 24;
        boxes[p] = new QCheckBox(QStringLiteral("%1   (%2:00 – %3:00)").arg(Scheduler::daypartName(p)).arg(starts[p]).arg(to));
        boxes[p]->setChecked(mask & (1 << p));
        v->addWidget(boxes[p]);
    }
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(TR("Mentés"));
    bb->button(QDialogButtonBox::Cancel)->setText(TR("Mégse"));
    v->addWidget(bb);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return;
    mask = 0;
    for (int p = 0; p < Scheduler::kDayparts; ++p)
        if (boxes[p]->isChecked()) mask |= 1 << p;
    if (mask == (1 << Scheduler::kDayparts) - 1) mask = 0;     // mind bejelölve: bármikor
    db_->setItemFlow(ids, -1, -1, mask);
    db_->notifyItemsChanged();
    emit message(TR("%1 elem napszakai elmentve.").arg(ids.size()));
}

// Tömeges háttérművelet (tempó, hangnem, csend levágása) közben: a módosult elemek friss adatai a listába és a
// gyorsítótárba, a hangtár teljes újratöltése nélkül (nagy hangtárnál az másodpercekre megállítaná a felületet).
static void publishUpdated(Database *db, QSet<int> &ids)
{
    if (ids.isEmpty()) return;
    QVector<Item> fresh;
    fresh.reserve(ids.size());
    for (int id : std::as_const(ids)) {
        const Item it = db->item(id);
        if (!it.id) continue;
        db->updateCachedItem(it);
        fresh << it;
    }
    ids.clear();
    if (!fresh.isEmpty()) db->notifyItemsUpdated(fresh);
}

void LibraryPanel::estimateTempo(const QVector<int> &ids, bool key)
{
    // Háttérszálon, elemenként; a korábbi, még futó becslés leáll. Kézi kérés: a meglévő értéket is felülírja.
    if (tempoCancel_) tempoCancel_->store(true);
    auto cancel = std::make_shared<std::atomic<bool>>(false);
    tempoCancel_ = cancel;
    QVector<QPair<int, QString>> work;
    for (int id : ids) work.push_back({id, db_->item(id).path});
    QPointer<LibraryPanel> self(this);
    emit message((key ? TR("Hangnem becslése: %1 elem…") : TR("Tempó becslése: %1 elem…")).arg(work.size()));
    auto pending = std::make_shared<QSet<int>>();   // csak a főszálon változik
    std::thread([self, work, cancel, key, pending] {
        int found = 0;
        for (int i = 0; i < work.size(); ++i) {
            if (cancel->load()) return;
            const std::string path = work[i].second.toStdString();
            const double value = key ? double(eter::estimateKey(path, *cancel)) : eter::estimateBpm(path, *cancel);
            if (cancel->load()) return;
            if (value > 0) ++found;
            const int id = work[i].first, n = i + 1, total = int(work.size()), ok = found;
            QMetaObject::invokeMethod(qApp, [self, id, value, n, total, ok, key, pending] {
                if (!self) return;
                if (value > 0) {
                    if (key) self->db_->setItemKey({id}, int(value));
                    else self->db_->setItemFlow({id}, -1, value, -1);
                    pending->insert(id);
                }
                if (n == total || n % 20 == 0) {
                    publishUpdated(self->db_, *pending);
                    if (key)
                        emit self->message(n == total ? TR("Hangnem becslése kész: %1 / %2 elemnél sikerült.").arg(ok).arg(total)
                                                      : TR("Hangnem becslése: %1 / %2…").arg(n).arg(total));
                    else
                        emit self->message(n == total ? TR("Tempó becslése kész: %1 / %2 elemnél sikerült.").arg(ok).arg(total)
                                                      : TR("Tempó becslése: %1 / %2…").arg(n).arg(total));
                }
            }, Qt::QueuedConnection);
        }
    }).detach();
}

// Csend levágása a kijelölt elemeken, ugyanúgy, mint az elemszerkesztő gombja: a kezdőpont az első hangra kerül; nem zenei
// elemnél (jingle, station ID …) az outro a hallható végére, hogy a következő elem rögtön utána induljon.
void LibraryPanel::trimSilence(const QVector<int> &ids)
{
    if (ids.isEmpty()) return;
    if (ids.size() > 1 &&
        QMessageBox::question(this, TR("Csend levágása"),
                              TR("Levágod a csendet a kijelölt %1 elemen? A kezdőpont az első hangra kerül; nem zenei elemnél az outro a "
                                 "hallható végére. Az elemek meglévő kezdőpontja és outro-ja felülíródik.").arg(ids.size()),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    const CueOutSettings co = CueOutSettings::load(db_);
    struct Work { int id; QString path; qint64 durMs; double outThr; };
    QVector<Work> work;
    for (int id : ids) {
        const Item it = db_->item(id);
        if (!it.id || eter::isStreamUrl(it.path.toStdString())) continue;
        work.push_back({id, it.path, it.durationMs, co.thresholdFor(it)});
    }
    if (work.isEmpty()) return;
    const double thr = db_->setting("auto_cue_threshold_db", "-45").toDouble();
    if (!trimCancel_) trimCancel_ = std::make_shared<std::atomic<bool>>(false);   // csak a panel megszűnésekor áll le
    const auto cancel = trimCancel_;
    QPointer<LibraryPanel> self(this);
    emit message(TR("Csend levágása: %1 elem…").arg(work.size()));
    struct Tally { int changed = 0, failed = 0, cueOuts = 0; };
    auto tally = std::make_shared<Tally>();   // csak a főszálon változik (a sorba tett hívásokban)
    auto pending = std::make_shared<QSet<int>>();
    std::thread([self, work, cancel, thr, tally, co, pending] {
        for (int i = 0; i < work.size(); ++i) {
            if (cancel->load()) return;
            const int bins = int(std::clamp<qint64>(work[i].durMs / 25, 2000, 40000));
            std::vector<float> peaks;
            int64_t total = 0;
            const bool ok = eter::scanPeaks(work[i].path.toStdString(), bins, peaks, total, *cancel);
            if (cancel->load()) return;
            qint64 first = -1, last = -1, lastOut = -1;
            const qint64 dur = total * 1000 / eter::kRate;
            if (ok && !peaks.empty() && dur > 0) {
                const float lim = float(std::pow(10.0, thr / 20.0)), limOut = float(std::pow(10.0, work[i].outThr / 20.0));
                const int n = int(peaks.size());
                for (int k = 0; k < n; ++k)
                    if (peaks[k] >= lim) { first = qint64(k) * dur / n; break; }
                for (int k = n - 1; k >= 0; --k)
                    if (peaks[k] >= lim) { last = std::min<qint64>(dur, qint64(k + 1) * dur / n); break; }
                for (int k = n - 1; k >= 0; --k)
                    if (peaks[k] >= limOut) { lastOut = std::min<qint64>(dur, qint64(k + 1) * dur / n); break; }
            }
            const int id = work[i].id, idx = i + 1, count = int(work.size());
            QMetaObject::invokeMethod(qApp, [self, tally, id, first, last, lastOut, dur, idx, count, co, pending] {
                if (!self) return;
                if (first < 0) {
                    ++tally->failed;   // nem olvasható, vagy végig csend
                } else {
                    const Item it = self->db_->item(id);
                    const bool music = it.kind.isEmpty() || it.kind == QLatin1String("music");
                    qint64 cue = it.cueInMs, outro = it.userMixOutMs;
                    // Az elemszerkesztő szabályai: az intro vége a kezdőpont után, az outro mindkettő után kell legyen.
                    if (!(it.introMs > 0 && it.introMs <= first)) cue = first;
                    if (!music && last > std::max(cue, it.introMs) && last < dur) outro = last;
                    bool changed = false;
                    if (cue != it.cueInMs || outro != it.userMixOutMs) {
                        self->db_->setItemMarkers(id, cue, it.introMs, outro);
                        changed = true;
                    }
                    // Cue out: csak ahol még nincs (a kézzel megadottat nem írja felül); az intro, az outro és a kezdőpont után.
                    if (co.onTrim && it.cueOutMs <= 0) {
                        const qint64 out = cueOutAfterLast(lastOut, dur, co.tailMs);
                        if (out > std::max({cue, it.introMs, outro})) {
                            self->db_->setItemEnds(id, out, it.mixInMs);
                            ++tally->cueOuts;
                            changed = true;
                        }
                    }
                    if (changed) {
                        ++tally->changed;
                        pending->insert(id);
                    }
                }
                if (idx == count || idx % 20 == 0) {
                    publishUpdated(self->db_, *pending);
                    emit self->message(idx == count ? TR("Csend levágása kész: %1 elem módosult (ebből %2 kapott cue outot), %3 elemnél nem sikerült (nem olvasható vagy csendes).").arg(tally->changed).arg(tally->cueOuts).arg(tally->failed)
                                                    : TR("Csend levágása: %1 / %2…").arg(idx).arg(count));
                }
            }, Qt::QueuedConnection);
        }
    }).detach();
}

void LibraryPanel::showEvent(QShowEvent *e)
{
    QFrame::showEvent(e);
    if (reloadPending_) reloadFromDb();     // azonnal: a megjelenítő hívás (például „Keresés a hangtárban”) már a friss listát lássa
}

void LibraryPanel::reloadFromDb()
{
    reloadPending_ = false;
    model_->reload();
    refilterNow();
    if (logMode()) reloadLog();
    scheduleTreeReload();
}

bool LibraryPanel::logMode() const { return logMode_; }

void LibraryPanel::setView(int view)
{
    if (view == 0 || view == 1) setLogMode(view == 1);
}

void LibraryPanel::setDisabledView(bool on)
{
    if (on && logMode_) {
        logMode_ = false;
        log_->hide();
        updateTreeVisibility();
    }
    model_->setDisabledView(on);
    disabledHint_->setVisible(on);
    viewMode_->setCurrent(0);                          // a kikapcsolt elemek a Hangtár fül alatt, a fában vannak
    if (importBtn_) importBtn_->setVisible(!on && !remote_);
    if (catBtn_) catBtn_->setVisible(!on && !remote_);
    search_->setPlaceholderText(on ? TR("Keresés a kikapcsolt elemek között…") : TR("Keresés cím, előadó, szám szerint…"));
    refilterNow();
    updateTreeVisibility();
}

void LibraryPanel::setItemsEnabled(const QVector<int> &ids, bool on)
{
    if (ids.isEmpty()) return;
    db_->setItemsEnabled(ids, on, on ? QString() : TR("kézzel kikapcsolva"));
    emit message(on ? TR("%1 elem visszakapcsolva").arg(ids.size())
                    : TR("%1 elem kikapcsolva (Hangtár → Kikapcsolt elemek): az ütemező nem választja").arg(ids.size()));
}

void LibraryPanel::setLogMode(bool on)
{
    if (model_->disabledView()) {
        model_->setDisabledView(false);
        disabledHint_->hide();
    }
    logMode_ = on;
    viewMode_->setCurrent(on ? 1 : 0);
    if (importBtn_) importBtn_->setVisible(!on && !remote_);
    if (catBtn_) catBtn_->setVisible(!on && !remote_);
    search_->setPlaceholderText(on ? TR("Keresés a lejátszott elemek között…") : TR("Keresés cím, előadó, szám szerint…"));
    log_->setVisible(on);
    updateTreeVisibility();
    if (on) {
        view_->hide();
        empty_->hide();
        reloadLog();
    } else {
        const bool none = model_->totalCount() == 0;
        view_->setVisible(!none);
        empty_->setVisible(none);
    }
}

void LibraryPanel::reloadLog()
{
    logRows_ = db_->log(500);
    const QString q = search_->text().trimmed();
    QVector<const LogRow *> shown;
    for (const LogRow &l : logRows_)
        if (q.isEmpty() || l.title.contains(q, Qt::CaseInsensitive) || l.artist.contains(q, Qt::CaseInsensitive)) shown << &l;
    const int keepRow = log_->currentRow();
    log_->setRowCount(shown.size());
    const QDate today = eter::today();
    for (int r = 0; r < shown.size(); ++r) {
        const LogRow &l = *shown[r];
        const QDateTime at = eter::local(l.startedAt);
        const QString when = at.date() == today ? at.toString("HH:mm:ss") : datetext::shortDateTime(at);
        const QString len = l.endedAt > 0 ? formatMs((l.endedAt - l.startedAt) * 1000) : (r == 0 ? TR("szól") : QString());
        const QString cells[5] = {when, l.title, l.artist, kindLabel(l.kind), len};
        for (int c = 0; c < 5; ++c) {
            auto *it = log_->item(r, c);
            if (!it) {
                it = new QTableWidgetItem;
                log_->setItem(r, c, it);
            }
            it->setText(cells[c]);
            it->setTextAlignment(int((c == 4 ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter));
            if (c == 0) it->setData(Qt::UserRole, l.itemId);
            if (c == 0 || c == 4) it->setFont(QFont(theme::baseFamily(), 9));
            it->setForeground(c == 2 || c == 3 ? theme::c("#9aa3af") : theme::c("#e6e9ee"));
        }
    }
    if (keepRow >= 0 && keepRow < log_->rowCount()) log_->setCurrentCell(keepRow, 0);
}

void LibraryPanel::setRemoteMode(bool on)
{
    remote_ = on;
    remoteTitle_->setVisible(on);
    viewMode_->setVisible(!on);                              // a cartwall és az adásnapló a stúdióé
    infoBtn_->setMaximumWidth(on ? 0 : QWIDGETSIZE_MAX);     // a testreszabás a láthatóságát állítja
    importBtn_->setVisible(!on);
    catBtn_->setVisible(!on);
    if (tree_) tree_->setAcceptItems(!on);
    updateTreeVisibility();
}

// Élő stream (Icecast / Shoutcast, http vagy https) a hangtárban: cím, URL, kategória és tervezett hossz. Adásban a
// tervezett hossz végén 2 mp alatt kiúszik, és jön a következő elem; ha a stream megszakad, a program újrapróbálja,
// és ha 15 mp-ig nem jön adat, továbblép.
void LibraryPanel::editStream(int itemId)
{
    const Item cur = itemId ? db_->item(itemId) : Item();
    QDialog dlg(this);
    dlg.setWindowTitle(itemId ? TR("Élő stream beállításai") : TR("Élő stream felvétele"));
    auto *v = new QVBoxLayout(&dlg);
    v->setSizeConstraint(QLayout::SetMinimumSize);   // a próba eredménye (több sor) se nyomja össze a mezőket
    dlg.setMinimumWidth(600);
    auto *note = new QLabel(TR("Icecast vagy Shoutcast stream (MP3, AAC vagy Ogg), http vagy https címmel; a .pls és .m3u "
                               "lejátszási listát is feloldja. A playlistben a tervezett hossz végéig szól, ott kiúszik, és "
                               "jön a következő elem. Ha a stream megszakad, a program újrakapcsolódik; ha sokáig nem jön adat "
                               "(Beállítások → Általános és hang), továbblép a következő elemre."));
    note->setObjectName("small");
    note->setWordWrap(true);
    v->addWidget(note);
    auto *form = new QFormLayout;
    auto *title = new QLineEdit(cur.title);
    title->setPlaceholderText(TR("Például: Partnerrádió – esti műsor"));
    auto *artist = new QLineEdit(cur.artist);
    artist->setPlaceholderText(TR("nem kötelező (például az állomás neve)"));
    auto *url = new QLineEdit(cur.path);
    url->setPlaceholderText(QStringLiteral("https://stream.example.com/live.mp3"));
    auto *cat = new QComboBox;
    for (const Category &c : db_->itemCategories()) cat->addItem(swatch(QColor(c.color)), c.label(), c.id);
    if (itemId) cat->setCurrentIndex(std::max(0, cat->findData(cur.categoryId)));
    else if (selCat_ > 0) cat->setCurrentIndex(std::max(0, cat->findData(selCat_)));
    auto *len = new QTimeEdit(QTime(0, 0).addMSecs(int(itemId ? cur.durationMs : 3600000)));
    len->setDisplayFormat(QStringLiteral("HH:mm:ss"));
    len->setMinimumTime(QTime(0, 0, 10));
    form->addRow(TR("Cím"), title);
    form->addRow(TR("Előadó"), artist);
    form->addRow(TR("Stream címe (URL)"), url);
    form->addRow(TR("Kategória"), cat);
    form->addRow(TR("Tervezett hossz"), len);
    v->addLayout(form);
    auto *testRow = new QHBoxLayout;
    auto *test = new QPushButton(TR("Kapcsolat ellenőrzése"));
    auto *result = new QLabel;
    result->setObjectName("small");
    result->setWordWrap(true);
    testRow->addWidget(test);
    testRow->addWidget(result, 1);
    v->addLayout(testRow);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(itemId ? TR("Mentés") : TR("Felvétel a hangtárba"));
    bb->button(QDialogButtonBox::Cancel)->setText(TR("Mégse"));
    v->addWidget(bb);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    // Próba: kapcsolódás, a formátum felismerése és pár másodpercnyi dekódolás, a háttérben.
    auto alive = std::make_shared<std::atomic<bool>>(true);
    connect(&dlg, &QObject::destroyed, [alive] { alive->store(false); });
    connect(test, &QPushButton::clicked, &dlg, [&dlg, url, result, test, alive] {
        const QString u = url->text().trimmed();
        if (!eter::isStreamUrl(u.toStdString())) {
            result->setText(TR("A cím http:// vagy https:// kezdetű legyen."));
            return;
        }
        test->setEnabled(false);
        result->setText(TR("Kapcsolódás…"));
        auto input = std::make_shared<QtStreamInput>(u, 10000);
        input->setPlaying(true);              // 10 mp után feladja
        QPointer<QDialog> guard(&dlg);
        std::thread([input, guard, result, test, alive] {
            eter::Decoder d;
            std::string err;
            QString text;
            if (d.openStream(input, &err)) {
                std::vector<float> buf(4800 * 2);
                int got = 0;
                for (int i = 0; i < 20 && got < 48000; ++i) {
                    const int n = d.read(buf.data(), 4800);
                    if (n <= 0) break;
                    got += n;
                }
                QString codec = QString::fromStdString(d.codecName());
                codec = codec.startsWith(QLatin1String("mp3")) ? QStringLiteral("MP3")
                      : codec.startsWith(QLatin1String("aac")) ? QStringLiteral("AAC")
                      : codec == QLatin1String("vorbis") ? QStringLiteral("Ogg Vorbis")
                      : codec == QLatin1String("opus") ? QStringLiteral("Opus") : codec.toUpper();
                const QString name = QString::fromStdString(input->stationName());
                const QString now = QString::fromStdString(input->streamTitle());
                text = got >= 24000 ? TR("Rendben: %1 stream szól.").arg(codec)
                                    : TR("Kapcsolódott, de alig jön adat (%1).").arg(codec);
                if (!name.isEmpty()) text += TR(" Állomás: %1.").arg(name);
                if (!now.isEmpty()) text += TR(" Most: %1.").arg(now);
            } else {
                const QString state = QString::fromStdString(input->state());
                text = TR("Nem sikerült: %1").arg(state.isEmpty() ? QString::fromStdString(err) : state);
            }
            input->abort();
            QMetaObject::invokeMethod(qApp, [guard, result, test, alive, text] {
                if (!alive->load() || !guard) return;
                result->setText(text);
                test->setEnabled(true);
            });
        }).detach();
    });

    connect(bb, &QDialogButtonBox::accepted, &dlg, [&] {
        const QString u = url->text().trimmed();
        if (!eter::isStreamUrl(u.toStdString())) {
            result->setText(TR("A cím http:// vagy https:// kezdetű legyen."));
            return;
        }
        if (title->text().trimmed().isEmpty()) {
            result->setText(TR("Adj címet az elemnek."));
            return;
        }
        const qint64 ms = QTime(0, 0).msecsTo(len->time());
        QString err;
        if (itemId) {
            db_->updateItemDetails(itemId, cat->currentData().toInt(), title->text(), artist->text(), QString(), 0);
            if (!db_->updateStream(itemId, u, ms, &err)) {
                result->setText(TR("Nem menthető: %1").arg(err));
                return;
            }
        } else {
            Item it;
            it.categoryId = cat->currentData().toInt();
            it.title = title->text().trimmed();
            it.artist = artist->text().trimmed();
            it.path = u;
            it.durationMs = ms;
            if (!db_->addItem(it, &err)) {
                result->setText(TR("Nem vehető fel: %1").arg(err));
                return;
            }
        }
        db_->notifyItemsChanged();
        dlg.accept();
    });
    dlg.exec();
    if (dlg.result() == QDialog::Accepted)
        emit message(itemId ? TR("A stream beállításai elmentve.") : TR("Élő stream a hangtárban: %1").arg(title->text().trimmed()));
}

// Vonalbemenet a hangtárban: egy hangkártya-bemenet (például műholdvevő, másik stúdió) élő jele, tervezett hosszal. A
// playlistben, fix időpontként és időzített eseményként is használható; a tervezett hossz végén kiúszik, és jön a
// következő elem (vagy kézzel váltható tovább).
void LibraryPanel::editLine(int itemId)
{
    const Item cur = itemId ? db_->item(itemId) : Item();
    QDialog dlg(this);
    dlg.setWindowTitle(itemId ? TR("Vonalbemenet beállításai") : TR("Vonalbemenet felvétele"));
    auto *v = new QVBoxLayout(&dlg);
    dlg.setMinimumWidth(560);
    auto *note = new QLabel(TR("Egy hangkártya-bemenet élő jele (például műholdvevőről átvett állami műsor) a playlistben. "
                               "Fix időpontra téve vagy időzített eseménnyel a megadott időben kapcsol a bemenetre, a "
                               "tervezett hossz végén kiúszik, és jön a következő elem; kézzel előbb is továbbléphetsz. "
                               "A bemenetet közben más (stream-bemenet, beszédfelvétel) nem használhatja."));
    note->setObjectName("small");
    note->setWordWrap(true);
    v->addWidget(note);
    auto *form = new QFormLayout;
    auto *title = new QLineEdit(cur.title);
    title->setPlaceholderText(TR("Például: A Voz do Brasil (műhold)"));
    auto *artist = new QLineEdit(cur.artist);
    artist->setPlaceholderText(TR("nem kötelező"));
    auto *dev = new QComboBox;
    dev->addItem(TR("Alapértelmezett bemenet"), QString());
    const QString curDev = QString::fromStdString(eter::lineDevice(cur.path.toStdString()));
    if (inputDevices_)
        for (const QString &d : inputDevices_()) dev->addItem(d, d);
    if (!curDev.isEmpty() && dev->findData(curDev) < 0) dev->addItem(TR("%1 (most nem elérhető)").arg(curDev), curDev);
    dev->setCurrentIndex(std::max(0, dev->findData(curDev)));
    auto *cat = new QComboBox;
    for (const Category &c : db_->itemCategories()) cat->addItem(swatch(QColor(c.color)), c.label(), c.id);
    if (itemId) cat->setCurrentIndex(std::max(0, cat->findData(cur.categoryId)));
    else if (selCat_ > 0) cat->setCurrentIndex(std::max(0, cat->findData(selCat_)));
    auto *len = new QTimeEdit(QTime(0, 0).addMSecs(int(itemId ? cur.durationMs : 3600000)));
    len->setDisplayFormat(QStringLiteral("HH:mm:ss"));
    len->setMinimumTime(QTime(0, 0, 10));
    form->addRow(TR("Cím"), title);
    form->addRow(TR("Előadó"), artist);
    form->addRow(TR("Bemenet"), dev);
    form->addRow(TR("Kategória"), cat);
    form->addRow(TR("Tervezett hossz"), len);
    v->addLayout(form);
    auto *result = new QLabel;
    result->setObjectName("small");
    result->setWordWrap(true);
    v->addWidget(result);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(itemId ? TR("Mentés") : TR("Felvétel a hangtárba"));
    bb->button(QDialogButtonBox::Cancel)->setText(TR("Mégse"));
    v->addWidget(bb);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    connect(bb, &QDialogButtonBox::accepted, &dlg, [&] {
        if (title->text().trimmed().isEmpty()) {
            result->setText(TR("Adj címet az elemnek."));
            return;
        }
        QString path = QString::fromStdString(eter::lineUrl(dev->currentData().toString().toStdString()));
        // Ugyanarra a bemenetre több elem is lehet (más címmel, hosszal): „|2”, „|3”… különbözteti meg.
        if (!itemId || QString::fromStdString(eter::lineDevice(cur.path.toStdString())) != dev->currentData().toString()) {
            const QString base = path;
            for (int n = 2; db_->itemIdByPath(path) > 0; ++n) path = base + QStringLiteral("|%1").arg(n);
        } else {
            path = cur.path;
        }
        const qint64 ms = QTime(0, 0).msecsTo(len->time());
        QString err;
        if (itemId) {
            db_->updateItemDetails(itemId, cat->currentData().toInt(), title->text(), artist->text(), QString(), 0);
            if (!db_->updateStream(itemId, path, ms, &err)) {
                result->setText(TR("Nem menthető: %1").arg(err));
                return;
            }
        } else {
            Item it;
            it.categoryId = cat->currentData().toInt();
            it.title = title->text().trimmed();
            it.artist = artist->text().trimmed();
            it.path = path;
            it.durationMs = ms;
            if (!db_->addItem(it, &err)) {
                result->setText(TR("Nem vehető fel: %1").arg(err));
                return;
            }
        }
        db_->notifyItemsChanged();
        dlg.accept();
    });
    dlg.exec();
    if (dlg.result() == QDialog::Accepted)
        emit message(itemId ? TR("A vonalbemenet beállításai elmentve.") : TR("Vonalbemenet a hangtárban: %1").arg(title->text().trimmed()));
}

// ---- billentyűzetes navigáció

QWidget *LibraryPanel::listWidget() const
{
    return logMode_ ? static_cast<QWidget *>(log_) : static_cast<QWidget *>(view_);
}

QWidget *LibraryPanel::searchWidget() const { return search_; }

bool LibraryPanel::searchVisible() const { return !logMode_ && search_ && search_->isVisible(); }

void LibraryPanel::focusList()
{
    QWidget *w = listWidget();
    if (w && w->isVisible()) w->setFocus(Qt::ShortcutFocusReason);
    else focusSearch();                                  // üres hangtárnál nincs lista: a kereső kapja a fókuszt
}

void LibraryPanel::focusSearch()
{
    if (!search_) return;
    search_->setFocus(Qt::ShortcutFocusReason);
    search_->selectAll();
}

// A hangtár listájának saját betűmérete (0 = a program betűjével együtt); a sorok magassága követi.
void LibraryPanel::applyFont()
{
    const int px = QSettings().value(QStringLiteral("ui/libraryFontPx"), 0).toInt();
    g_listMonoPx = px > 0 ? std::max(9, px - 1) : 12;
    view_->setStyleSheet(px > 0 ? QStringLiteral("QTableView { font-size: %1px; }").arg(px) : QString());
    view_->verticalHeader()->setDefaultSectionSize(px > 0 ? std::max(24, px + 17) : 30);
    view_->viewport()->update();
}
