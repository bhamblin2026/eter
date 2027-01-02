// Hook-ajánló a playlistben: nyitó jingle, a következő számok hookjai (köztük effekttel), záró jingle, egyetlen sorként. Az ütemező csak
// a helyét és a jingle-jeit adja (hook_promos); a hangja itt készül el, abból a sorrendből, amely ténylegesen utána következik. Ha a sorrend
// megváltozik, újra elkészül, amíg az elem nem szól. A számok sorai, statisztikája és ismétlési szabályai nem érintettek.
#include "core/Paths.h"
#include "MainWindow.h"

#include "audio/Analysis.h"
#include "audio/Mixdown.h"
#include "core/ErrorLog.h"
#include "core/Station.h"
#include "i18n.h"
#include "PlayerWidget.h"

#include <QApplication>

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QMutex>
#include <QPointer>
#include <QRandomGenerator>

#include <algorithm>

#include <cmath>
#include <thread>

namespace {

constexpr int kAhead = 60;                  // ennyi sorral előre készülnek el
constexpr int kSongsWithin = 40;            // ennyi soron belül keresi a következő számokat
constexpr int kSongsFar = 400;              // a véletlenszerű módoknál ennyi soron belül
constexpr qint64 kWindowSlackMs = 300000;   // a már kiválasztott szám ennyivel csúszhat ki az időablakból
constexpr qint64 kFreezeMs = 5000;          // ennyivel a kezdése előtt már nem cseréli le

// Egy darab a keverésben: jingle vagy effekt (a jelölőivel), illetve egy szám részlete.
struct Piece {
    std::string path;
    qint64 fromMs = 0, toMs = 0;            // toMs 0: a fájl vége
    qint64 nextMs = 0;                      // a következő darab itt indul (a fájlban); 0: a végénél
    double gainDb = 0;
    bool hook = false;
    bool guess = false;                     // nincs megjelölt hook: a program keresi meg
    qint64 minMs = 0, maxMs = 0, lenMs = 0; // a keresés határai
};

// A megtalált részletek a program futása alatt: újrakeverésnél ne olvassa végig megint az egész számot.
QMutex g_guessLock;
QHash<QString, qint64> g_guess;

} // namespace

struct MainWindow::HookWork {
    int itemId = 0;
    QString sig, title, path;
    std::vector<Piece> pieces;
    qint64 fadeMs = 250;            // a hook kiúszása; a következő darab a kiúszás kezdetén indul
};

QString MainWindow::hookDir() const { return paths::dir(paths::Hooks); }

// Az ajánlóba kerülő számok, a playlist sorrendjében. Alapból a sor után következő számok; a véletlenszerű módok az ajánló órájából,
// illetve a kezdése utáni időablakból sorsolnak. A korábbi sorsolás (h.picked) megmarad, amíg a szám a helyén van.
QVector<const MainWindow::Row *> MainWindow::hookSongs(int row, const HookPromo &h, const QSet<int> &taken) const
{
    const int key = rows_[row].playlistKey;
    const QDateTime from = plannedStart_.value(rows_[row].id);
    const qint64 window = h.windowMin * 60000LL;
    QVector<const Row *> pool, spare;      // pool: ebből sorsol; spare: a határon túliak (csak tartalék, illetve a már kiválasztottak)
    QSet<int> seen;
    int skipped = 0, nextKey = -1;
    qint64 ahead = rowAirMs(rows_[row]);
    const int end = std::min<int>(int(rows_.size()), row + 1 + (h.pick ? kSongsFar : kSongsWithin));
    for (int i = row + 1; i < end; ++i) {
        const Row &r = rows_[i];
        if (!r.live() || r.overlay) continue;
        const QDateTime at = plannedStart_.value(r.id);
        const qint64 dt = from.isValid() && at.isValid() ? from.msecsTo(at) : ahead;
        ahead += rowAirMs(r);
        if (r.item.kind != QLatin1String("music") || seen.contains(r.item.id)) continue;
        if (!r.item.hasAudioFile() || missingItems_.contains(r.item.id) || r.item.airMs() < 20000) continue;
        if (h.markedOnly && !r.item.hasHook()) continue;
        seen.insert(r.item.id);
        if (skipped < h.skip) {
            ++skipped;
            continue;
        }
        if (h.unique && taken.contains(r.item.id)) continue;
        if (h.pick == 1) {
            if (r.playlistKey == key) {
                pool << &r;
            } else {
                // Ha az órában nincs elég szám, a következő órából egészül ki.
                if (nextKey < 0) nextKey = r.playlistKey;
                if (r.playlistKey != nextKey) break;
                spare << &r;
            }
        } else if (h.pick == 2) {
            if (dt > window + kWindowSlackMs) break;
            (dt <= window ? pool : spare) << &r;
        } else {
            pool << &r;
            if (pool.size() >= h.count) break;
        }
    }
    if (!h.pick) return pool;
    QVector<const Row *> out;
    for (const QString &id : h.picked.split(QLatin1Char(','), Qt::SkipEmptyParts))
        for (const QVector<const Row *> *list : {&pool, &spare})
            for (const Row *r : *list)
                if (out.size() < h.count && r->item.id == id.toInt() && !out.contains(r)) out << r;
    QVector<const Row *> rest;
    for (const Row *r : pool)
        if (!out.contains(r)) rest << r;
    while (out.size() < h.count && !rest.isEmpty()) out << rest.takeAt(int(QRandomGenerator::global()->bounded(int(rest.size()))));
    if (h.pick == 1)
        for (int k = 0; k < spare.size() && out.size() < h.count; ++k)
            if (!out.contains(spare[k])) out << spare[k];
    std::sort(out.begin(), out.end());     // mind a rows_ eleme: a cím szerinti sorrend a playlist sorrendje
    return out;
}

void MainWindow::hookTick()
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now < hookNextMs_) return;
    hookNextMs_ = now + 1000;
    const int cat = db_->setting("hook_category", "0").toInt();
    if (!cat) return;
    // A program saját lépése: nem kerül a visszavonásba, és nem kérdez zárolt óránál.
    auto park = [this](int id, bool on) {
        Row *row = rowById(id);
        if (!row || (row->state != Row::Pending && row->state != Row::Cued)) return;
        if (on && row->state == Row::Cued && row->player >= 0) {
            players_[row->player]->eject();
            row->state = Row::Pending;
            row->player = -1;
        }
        row->parked = on;
        db_->setEntryParked(row->id, on);
        reconcile();
        refreshTable();
    };
    QHash<int, HookPromo> promos;
    int first = -1, seenLive = 0;
    QSet<int> done;
    for (int i = 0; i < rows_.size() && seenLive < kAhead; ++i) {
        const Row &r = rows_[i];
        if (!r.live() && !hookParked_.contains(r.id)) continue;
        if (first < 0 && r.live()) first = i;
        ++seenLive;
        if (r.item.categoryId != cat || done.contains(r.item.id)) continue;
        done.insert(r.item.id);
        if (promos.isEmpty()) promos = db_->hookPromos();
        auto spec = promos.constFind(r.item.id);
        if (spec == promos.cend()) continue;               // kézzel ebbe a kategóriába tett elem
        const int id = r.id;
        QSet<int> taken;
        if (spec->unique)
            for (int k = 0; k < i; ++k) {      // az óra korábbi ajánlóiban szereplő számok
                if (rows_[k].playlistKey != r.playlistKey || rows_[k].item.categoryId != cat || rows_[k].item.id == r.item.id) continue;
                const auto other = promos.constFind(rows_[k].item.id);
                if (other == promos.cend()) continue;
                for (const QString &x : other->picked.split(QLatin1Char(','), Qt::SkipEmptyParts)) taken.insert(x.toInt());
            }
        const QVector<const Row *> songs = hookSongs(i, *spec, taken);
        if (!songs.isEmpty()) {
            QStringList ids;
            for (const Row *s : songs) ids << QString::number(s->item.id);
            const QString picked = ids.join(QLatin1Char(','));
            if (picked != spec->picked) {
                db_->setHookPicked(r.item.id, picked);
                promos[r.item.id].picked = picked;
                spec = promos.constFind(r.item.id);
            }
        }
        const qint64 left = i == first ? onAirLeftMs() : -1;
        const bool soon = left >= 0 && left < kFreezeMs;
        if (songs.isEmpty()) {
            // Nincs mit ajánlani: jingle-ök magukban ne szóljanak. Ha közben jön utána szám, visszakerül.
            if (r.live() && (r.state == Row::Cued || i == first)) {
                hookParked_.insert(id);
                park(id, true);
                elog::info(QStringLiteral("Hook-ajánló"), QStringLiteral("Nincs utána ajánlható szám: kimarad."));
                return;
            }
            continue;
        }
        if (r.parked) {
            hookParked_.remove(id);
            park(id, false);
            return;
        }
        HookWork w;
        w.itemId = r.item.id;
        // A hook mix pontja a kiúszás kezdete: ekkor indul az effekt vagy a záró jingle, a hook pedig ennyi idő alatt alatta úszik ki.
        w.fadeMs = std::clamp(db_->setting("hook_fade_ms", "250").toInt(), 50, 2000);
        QStringList titles, key{QStringLiteral("5"), QString::number(w.fadeMs)};
        auto jingle = [&](int item) {
            const Item it = item ? db_->item(item) : Item();
            if (!it.id || !it.hasAudioFile() || missingItems_.contains(it.id)) return;
            Piece p;
            p.path = it.path.toStdString();
            p.fromMs = it.cueInMs;
            p.toMs = it.cueOutMs;
            p.nextMs = it.mixOutMs;                        // a hallható vége (vagy a kézzel megadott outro)
            p.gainDb = it.gainDb;
            w.pieces.push_back(p);
            key << QStringLiteral("%1:%2:%3:%4:%5:%6").arg(it.id).arg(p.fromMs).arg(p.toMs).arg(p.nextMs).arg(p.gainDb, 0, 'f', 1).arg(it.path);
        };
        jingle(spec->introItem);
        for (int k = 0; k < songs.size(); ++k) {
            const Item &it = songs[k]->item;
            if (k > 0) jingle(spec->sfxItem);
            Piece p;
            p.path = it.path.toStdString();
            p.gainDb = it.gainDb;
            p.hook = true;
            const qint64 end = it.cueOutMs > 0 ? it.cueOutMs : it.durationMs;
            if (it.hasHook()) {
                p.fromMs = it.hookInMs;
                p.toMs = std::min(it.hookOutMs, it.durationMs);
            } else {
                p.guess = true;
                p.lenMs = spec->lenS * 1000LL;
                p.minMs = std::max({it.cueInMs, it.introMs, qint64(double(end) * 0.15)});
                p.maxMs = std::max(p.minMs + p.lenMs, std::min(it.mixOutMs > 0 ? it.mixOutMs : end, qint64(double(end) * 0.9)));
            }
            w.pieces.push_back(p);
            titles << it.title;
            key << QStringLiteral("%1:%2:%3:%4:%5:%6").arg(it.id).arg(p.fromMs).arg(p.toMs).arg(p.lenMs).arg(p.gainDb, 0, 'f', 1).arg(it.path);
        }
        jingle(spec->outroItem);
        w.sig = QString::fromLatin1(QCryptographicHash::hash(key.join(QLatin1Char('|')).toUtf8(), QCryptographicHash::Sha1).toHex());
        w.title = titles.join(QStringLiteral(" · "));
        const bool ready = spec->sig == w.sig && QFile::exists(r.item.path);
        if (ready) {
            hookFailed_.remove(w.itemId);
            continue;
        }
        if (soon) {
            // Már nem cseréli le. Ami még egyszer sem készült el, az nem szólhat (csak helyőrző hang van benne).
            if (spec->sig.isEmpty() && left < 1500) {
                park(id, true);
                elog::warning(QStringLiteral("Hook-ajánló"), QStringLiteral("Nem készült el időben: kimarad."));
                return;
            }
            if (!spec->sig.isEmpty()) continue;
        }
        if (hookBusy_) continue;
        if (hookFailed_.value(w.itemId).first == w.sig && now < hookFailed_.value(w.itemId).second) continue;
        // Két egymás utáni nézésnél ugyanaz a sorrend: húzogatás közben ne keverjen minden lépésnél.
        if (hookWant_.value(w.itemId) != w.sig) {
            hookWant_.insert(w.itemId, w.sig);
            continue;
        }
        QDir().mkpath(hookDir());
        w.path = hookDir() + QStringLiteral("/hook-%1-%2.wav").arg(w.itemId).arg(now);
        renderHook(w);
    }
}

void MainWindow::renderHook(const HookWork &work)
{
    hookBusy_ = true;
    QPointer<MainWindow> self(this);
    if (hookThread_.joinable()) hookThread_.join();
    hookThread_ = std::thread([self, w = work, stop = hookStop_]() mutable {
        std::string err;
        eter::MixdownJob job;
        auto fr = [](qint64 ms) { return ms * eter::kRate / 1000; };
        int64_t at = 0;
        int hooks = 0;
        for (size_t k = 0; k < w.pieces.size() && !stop->load(); ++k) {
            Piece &p = w.pieces[k];
            eter::Decoder dec;
            if (!dec.open(p.path, &err)) continue;
            const int64_t whole = dec.durationFrames();
            dec.close();
            if (p.guess) {
                const QString key = QStringLiteral("%1|%2|%3|%4").arg(QString::fromStdString(p.path)).arg(p.minMs).arg(p.maxMs).arg(p.lenMs);
                qint64 in = -1;
                {
                    QMutexLocker l(&g_guessLock);
                    in = g_guess.value(key, -1);
                }
                if (in < 0) {
                    in = eter::suggestHookMs(p.path, p.minMs, p.maxMs, p.lenMs, *stop);
                    if (stop->load()) return;
                    if (in < 0) in = p.minMs;
                    QMutexLocker l(&g_guessLock);
                    g_guess.insert(key, in);
                }
                p.fromMs = in;
                p.toMs = in + p.lenMs;
            }
            eter::MixdownClip c;
            c.path = p.path;
            c.in = fr(p.fromMs);
            c.end = p.toMs > 0 ? fr(p.toMs) : whole;
            if (whole > 0) c.end = std::min(c.end, whole);
            if (c.end - c.in < eter::kRate / 10) continue;
            // A darab úsztatása: a hook finoman indul és a végén kiúszik; a többi darab a saját jelölőivel szól.
            if (p.hook) {
                c.fadeIn = std::min<int64_t>(fr(60), c.length() / 4);
                c.fadeOut = std::min<int64_t>(fr(w.fadeMs), c.length() / 3);
                ++hooks;
            }
            if (std::abs(p.gainDb) > 0.01) c.env = {{0, float(std::pow(10.0, p.gainDb / 20))}};
            c.start = at;
            int64_t step = c.length();
            if (p.hook) step = c.length() - c.fadeOut;      // a kiúszás kezdetén
            else if (p.nextMs > 0) step = std::clamp<int64_t>(fr(p.nextMs) - c.in, eter::kRate / 20, c.length());
            at += step;
            job.clips.push_back(c);
        }
        bool ok = false;
        if (hooks > 0 && !stop->load()) {
            eter::MixdownOutput o;
            o.path = w.path.toStdString();
            o.mp3 = false;
            o.bits = 16;
            o.limitPeak = true;
            ok = eter::renderMixdown(job, o, {}, *stop, &err);
        }
        if (stop->load()) {
            QFile::remove(w.path);
            return;
        }
        const qint64 ms = job.total() * 1000 / eter::kRate;
        QMetaObject::invokeMethod(qApp, [self, w, ok, ms, err] {
            if (!self) return;
            self->hookBusy_ = false;
            self->hookRendered(w, ok, ms, QString::fromStdString(err));
        }, Qt::QueuedConnection);
    });
}

void MainWindow::hookRendered(const HookWork &w, bool ok, qint64 ms, const QString &err)
{
    if (!ok) {
        QFile::remove(w.path);
        hookFailed_.insert(w.itemId, {w.sig, QDateTime::currentMSecsSinceEpoch() + 60000});       // egy perc múlva újra
        elog::warning(QStringLiteral("Hook-ajánló"), QStringLiteral("Nem készült el (%1): %2").arg(w.title, err));
        return;
    }
    // Közben elindult, vagy mindjárt indul: ahhoz a sorhoz már nem nyúl.
    int next = -1;
    for (int i = 0; i < rows_.size() && next < 0; ++i)
        if (rows_[i].live()) next = i;
    if (next >= 0 && rows_[next].item.id == w.itemId && rows_[next].state == Row::Cued) {
        const qint64 left = onAirLeftMs();
        const bool never = db_->hookPromos().value(w.itemId).sig.isEmpty();
        if (left >= 0 && left < (never ? 700 : 2000)) {
            QFile::remove(w.path);
            return;
        }
    }
    if (!db_->setHookRender(w.itemId, w.path, ms, w.title, TR("Hook-ajánló"), w.sig)) {
        QFile::remove(w.path);
        return;
    }
    const Item it = db_->item(w.itemId);
    bool reload = false;
    for (Row &row : rows_) {
        if (row.item.id != w.itemId || row.state == Row::Playing || row.state == Row::Played || row.state == Row::Skipped) continue;
        row.item = it;
        row.frames = it.durationMs * eter::kRate / 1000;
        protectRow(row);
        if (row.state != Row::Cued || row.player < 0 || players_[row.player]->rowId != row.id || players_[row.player]->isPlaying()) continue;
        PlayerWidget *p = players_[row.player];            // a készenlétben álló lejátszó az új hangot kapja
        row.state = Row::Pending;
        row.player = -1;
        p->eject();
        reload = true;
    }
    missingItems_.remove(w.itemId);
    ++mixVersion_;
    if (reload) reconcile();
    refreshTable();
    cleanHookFiles();
}

// A lecserélt keverések: ami egy elemhez sem tartozik, és már biztosan nem szól.
void MainWindow::cleanHookFiles()
{
    QSet<QString> used;
    for (auto it = db_->hookPromos(); const int id : it.keys()) used.insert(QFileInfo(db_->item(id).path).fileName());
    const QDateTime old = QDateTime::currentDateTime().addSecs(-1800);
    for (const QFileInfo &f : QDir(hookDir()).entryInfoList({QStringLiteral("hook-*.wav")}, QDir::Files))
        if (!used.contains(f.fileName()) && f.lastModified() < old) QFile::remove(f.filePath());
}
