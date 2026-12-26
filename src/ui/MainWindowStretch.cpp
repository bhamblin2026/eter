// Időnyújtás: a fix pont előtti utolsó néhány zene kicsit gyorsabban vagy lassabban szól (változatlan hangmagassággal), hogy a
// fix pont pontosan jöjjön. A tervet az updateStartTimes() számolja ki minden körben; a mérték addig frissül, amíg a szám el
// nem indul, a már szóló számé nem változik.
#include "MainWindow.h"
#include "Library.h"
#include "PlayerWidget.h"
#include "Theme.h"
#include "TransOutEdit.h"
#include "core/ErrorLog.h"
#include "i18n.h"

#include <QApplication>
#include <QCheckBox>
#include <QDateTime>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonObject>
#include <QTimer>
#include <algorithm>
#include <cmath>
#include <cstdio>

static QString clockText(qint64 ms)
{
    const qint64 s = (std::llabs(ms) + 500) / 1000;
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

const MainWindow::StretchCfg &MainWindow::stretchCfg()
{
    // Szerver módban a beállítás olvasása hálózati út lehet: legfeljebb két másodpercenként.
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (stretchCfgAt_ && now - stretchCfgAt_ < 2000) return stretchCfg_;
    stretchCfgAt_ = now;
    stretchCfg_.on = db_->setting(QStringLiteral("stretch_on"), QStringLiteral("0")) == QLatin1String("1");
    stretchCfg_.limit = std::clamp(db_->setting(QStringLiteral("stretch_pct"), QStringLiteral("3")).toInt(), 1, 6) / 100.0;
    stretchCfg_.songs = std::clamp(db_->setting(QStringLiteral("stretch_songs"), QStringLiteral("3")).toInt(), 1, 6);
    stretchCfg_.first = db_->setting(QStringLiteral("stretch_use"), QStringLiteral("rest")) == QLatin1String("first");
    return stretchCfg_;
}

bool MainWindow::canStretch(const Row &r) const
{
    if (!r.live() || r.overlay || r.frames <= 0 || r.trans.filler || r.trans.noStretch || r.natural || r.item.trans.noStretch) return false;
    if (r.item.kind != QLatin1String("music") || catNoStretch_.contains(r.item.categoryId)) return false;
    return !r.item.path.contains(QLatin1String("://")) && !eter::isLineUrl(r.item.path.toStdString());
}

// A `fixIndex` előtti zenék tempója (az előző fix pontig, `from`-tól), ha azzal a pont pontos lesz. A sorok kezdését és
// játékidejét átírja; `t` az érkezés. advance: mennyi idő után indul a sor után a következő, nyújtás nélkül.
void MainWindow::planStretch(int fixIndex, int from, QVector<QDateTime> &at, const QVector<qint64> &advance, QDateTime &t, FixInfo &f)
{
    const StretchCfg &c = stretchCfg();
    if (!c.on || (mode_ == Auto && !fixAutoEnabled())) return;
    // Soft pontnál csak az ablakon kívüli rész számít.
    qint64 want = f.diffMs;
    if (f.soft) want = want > f.softEarlyMs ? want - f.softEarlyMs : want < -f.softMs ? want + f.softMs : 0;
    if (std::llabs(want) < 400) return;
    QVector<int> songs;
    qint64 sum = 0;
    for (int i = fixIndex - 1; i >= from && songs.size() < c.songs; --i) {
        if (rows_[i].live() && rows_[i].trans.filler) return;      // a töltelék úgyis pontosan a hiányt tölti ki
        if (!canStretch(rows_[i]) || advance[i] < 20000) continue;
        songs.prepend(i);
        sum += advance[i];
    }
    if (songs.isEmpty()) return;
    const double exact = double(sum) / double(std::max<qint64>(1, sum + want));
    const double tempo = std::clamp(exact, 1.0 - c.limit, 1.0 + c.limit);
    const qint64 gain = std::llround(double(sum) / tempo) - sum;   // > 0: hosszabb lett
    const qint64 rest = f.diffMs - gain;
    // Ha a megengedett mérték sem elég, csak akkor nyújt, ha a maradék már elfogadható: különben a kitöltés vagy a csere dolga.
    if (tempo != exact && !(f.soft ? std::llabs(want - gain) < 1000 : adjustAcceptable(rest))) return;
    f.stretchMs = gain;
    f.stretchSongs = int(songs.size());
    if (mode_ != Auto) return;                                     // kézi módban csak javasol: a sáv mutatja
    f.diffMs = rest;
    qint64 shift = 0;
    for (int i = songs.first(); i < fixIndex; ++i) {
        if (!at[i].isValid()) continue;
        if (shift) {
            at[i] = at[i].addMSecs(shift);
            plannedStart_.insert(rows_[i].id, at[i]);
            startText_[i] = at[i].toString(QStringLiteral("HH:mm:ss"));
        }
        if (!songs.contains(i)) continue;
        const qint64 run = std::llround(double(advance[i]) / tempo);
        stretch_.insert(rows_[i].id, tempo);
        stretchFor_.insert(rows_[i].id, f.rowId);
        runMs_.insert(rows_[i].id, run);
        shift += run - advance[i];
    }
    t = t.addMSecs(shift);
    f.arrive = t;
}

// A betöltött, még nem szóló számok lejátszóin a tervezett tempó beállítása.
void MainWindow::applyStretch()
{
    for (const Row &r : std::as_const(rows_)) {
        if (r.player < 0) continue;
        PlayerWidget *p = players_[r.player];
        if (r.state == Row::Playing) {
            if (p->tempo() != 1.0 && stretchLogged_ != r.id) {
                stretchLogged_ = r.id;
                elog::info(QStringLiteral("Pontos idő"), QStringLiteral("időnyújtás: „%1” %2 %").arg(r.item.title).arg(p->tempo() * 100, 0, 'f', 1));
            }
            continue;
        }
        if (r.state != Row::Cued || p->isPlaying()) continue;
        const double want = stretch_.value(r.id, 1.0);
        if (std::fabs(want - p->tempo()) < (want == 1.0 ? 0.0001 : 0.0008)) continue;
        // Az indulás előtti pillanatokban már nem nyúl hozzá (a puffernek újra kell töltődnie).
        if (const int on = onAirPlayer(); on >= 0 && standbyPlayer() == r.player) {
            const qint64 left = onAirLeftMs();
            if (left >= 0 && left < 1500) continue;
        }
        p->setTempo(want);
    }
}

double MainWindow::rowTempo(const Row &r) const
{
    if (r.state == Row::Playing && r.player >= 0) return players_[r.player]->tempo();
    return r.live() ? stretch_.value(r.id, 1.0) : 1.0;
}

// „⇢ 102,2 % · −0:04”; üres, ha a sor nincs nyújtva.
QString MainWindow::stretchText(const Row &r) const
{
    const double t = rowTempo(r);
    if (t == 1.0) return {};
    const qint64 full = rowAirMs(r), d = std::llround(double(full) / t) - full;
    if (std::llabs(d) < 500) return QStringLiteral("⇢ %1 %").arg(QLocale().toString(t * 100, 'f', 1));
    return QStringLiteral("⇢ %1 % · %2%3").arg(QLocale().toString(t * 100, 'f', 1), d < 0 ? QStringLiteral("−") : QStringLiteral("+"), clockText(d));
}

QString MainWindow::stretchTip(const Row &r) const
{
    const double t = rowTempo(r);
    if (t == 1.0) return {};
    const qint64 full = rowAirMs(r);
    QString s = TR("Időnyújtás: %1 % (%2 helyett %3)").arg(QLocale().toString(t * 100, 'f', 1), clockText(full), clockText(std::llround(double(full) / t)));
    const int fix = stretchFor_.value(r.id);
    for (const Row &x : rows_)
        if (fix && x.id == fix && x.fixedAt.isValid()) s += TR(", hogy a(z) %1 %2 pontos legyen").arg(x.item.title, x.fixedAt.toString(QStringLiteral("H:mm")));
    return s;
}

void MainWindow::setRowNoStretch(int rowId, bool off)
{
    Row *r = rowById(rowId);
    if (!r || !r->live()) return;
    r->trans.noStretch = off;
    if (r->trans.adjust == ClockTrans::In) r->trans.adjust = ClockTrans::NoAdjust;   // kézzel állította: a kezelőé
    db_->setEntryTrans(r->id, r->trans);
    refreshTable();
}

// Fejlesztéshez (ETER_STRETCH_TEST: hangfájlok mappája): egy fix pont előtti számok nyújtása, lejátszással a fix pontig.
void MainWindow::stretchTest(const QString &dir)
{
    auto p = [](const QString &t) { std::printf("%s\n", qPrintable(t)); std::fflush(stdout); };
    auto wait = [](int ms) { QEventLoop l; QTimer::singleShot(ms, &l, &QEventLoop::quit); l.exec(); };
    const int music = db_->addCategory(QStringLiteral("Zene"), "music", "#5cb0ff"), news = db_->addCategory(QStringLiteral("Hírek"), "news", "#ff0000"),
              live = db_->addCategory(QStringLiteral("Élő"), "music", "#00ff00");
    auto add = [&](int cat, const QString &title, const QString &file, qint64 ms) {
        Item it;
        it.categoryId = cat; it.path = dir + file; it.title = title; it.artist = title; it.durationMs = ms;
        return db_->addItem(it);
    };
    QVector<int> ids;
    for (int i = 1; i <= 3; ++i) ids << add(music, QStringLiteral("Szám %1").arg(i), QStringLiteral("/r%1.wav").arg(i), 40000);
    const int liveId = add(live, QStringLiteral("Élő szám"), QStringLiteral("/r4.wav"), 40000);
    const int n = add(news, QStringLiteral("HÍREK"), QStringLiteral("/h1.wav"), 20000);
    db_->setSetting("stretch_on", "1");
    db_->setSetting("stretch_pct", "3");
    db_->setSetting("stretch_songs", "3");
    if (!qEnvironmentVariableIsSet("ETER_STRETCH_SMART")) db_->setSetting("smart_mix", "0");
    db_->notifyItemsChanged();
    const int diffS = qEnvironmentVariableIntValue("ETER_STRETCH_DIFF");      // ennyi hiányzik (negatív: túllóg)
    int key = 0;
    const QDateTime start = eter::now().addSecs(qEnvironmentVariableIsSet("ETER_STRETCH_PLAY") ? 2 : 4);
    for (int id : ids) appendItems({id});
    appendItems({n});
    const QDateTime fix = start.addSecs(120 + diffS);
    const int pl = db_->playlistFor(fix, &key);
    Row &fr = rows_.last();
    fr.playlistId = pl;
    fr.playlistKey = key;
    fr.fixedRaw = fr.fixedAt = fix;
    const int fixId = fr.id;
    setModeKind(2);
    reconcile();
    auto dump = [&](const QString &w) {
        stretchCfgAt_ = 0;
        updateStartTimes();
        QStringList l;
        for (const Row &r : std::as_const(rows_))
            l << QStringLiteral("%1 %2 %3%4").arg(r.item.title, plannedStart_.value(r.id).toString("mm:ss.zzz"), lengthText(r), rowTempo(r) == 1.0 ? QString() : QStringLiteral(" [%1]").arg(stretchText(r)));
        const FixInfo *f = nextFix();
        p(QStringLiteral("%1: %2 | eltérés %3 ms (nyers %4)").arg(w, l.join(QStringLiteral(" | "))).arg(f ? f->diffMs : 0).arg(f ? f->rawDiffMs : 0));
    };
    const bool play = qEnvironmentVariableIsSet("ETER_STRETCH_PLAY");
    wait(1500);
    dump(QStringLiteral("terv"));
    if (const QString use = qEnvironmentVariable("ETER_STRETCH_USE"); !use.isEmpty()) {
        // A nyújtás és az automatikus igazítás együtt: „rest” vagy „first”; x33.wav, x46.wav a cseréhez.
        for (int s : {33, 36, 44, 46}) add(music, QStringLiteral("Csere %1").arg(s), QStringLiteral("/x%1.wav").arg(s), s * 1000);
        db_->notifyItemsChanged();
        db_->setSetting("stretch_pct", "6");
        db_->setSetting("stretch_use", use);
        db_->setSetting("fix_adjust", "both");
        stretchCfgAt_ = 0;
        wait(9000);
        dump(use);
        return;
    }
    if (!play) {
    QStringList remote;
    for (const QJsonValue &v : remoteState().value("rows").toArray()) remote << QString::number(v.toObject().value("tempo").toDouble(1.0), 'f', 4);
    p(QStringLiteral("a távoli szerkesztőnek: ") + remote.join(' '));
    p(stretchTip(rows_.first()));
    setModeKind(0);
    dump(QStringLiteral("kézi mód"));
    p(QStringLiteral("sáv: ") + fixBarTextForTest());
    setModeKind(2);
    setRowNoStretch(rows_[1].id, true);
    dump(QStringLiteral("2. sor nyújtás nélkül"));
    setRowNoStretch(rows_[1].id, false);
    ClockTrans off;
    off.noStretch = true;
    db_->setItemTrans({ids[2]}, off);
    db_->notifyItemsChanged();
    wait(1800);
    dump(QStringLiteral("3. elem tiltva"));
    db_->setItemTrans({ids[2]}, ClockTrans());
    db_->notifyItemsChanged();
    setCategoryTrans(db_, music, off);
    reloadCatTrans();
    db_->notifyItemsChanged();
    wait(1800);
    dump(QStringLiteral("kategória tiltva"));
    setCategoryTrans(db_, music, ClockTrans());
    reloadCatTrans();
    db_->setSetting("fix_auto_follow", "0");
    db_->setSetting("fix_auto_enabled", "0");
    dump(QStringLiteral("főkapcsoló ki"));
    db_->setSetting("fix_auto_enabled", "1");
    for (const auto &[early, late] : {std::pair{0, 0}, std::pair{1, 1}}) {
        for (Row &r : rows_)
            if (r.id == fixId) { r.trans.fixedMode = QStringLiteral("soft"); r.trans.softEarlyMin = early; r.trans.softWindowMin = late; }
        dump(QStringLiteral("soft pont, ablak %1/%2 perc").arg(early).arg(late));
    }
    for (Row &r : rows_)
        if (r.id == fixId) r.trans = {};
    Q_UNUSED(liveId);
    }
    dump(QStringLiteral("minden vissza"));
    if (const QString shot = qEnvironmentVariable("ETER_STRETCH_SHOT"); !shot.isEmpty()) {
        next();
        wait(2500);
        refreshTable();
        for (int v = 0; v < 3; ++v) {
            setPlaylistViewForTest(v);
            wait(400);
            grab().save(shot + QStringLiteral("-%1.png").arg(v));
        }
        library_->openCategories();
        wait(500);
        for (QWidget *w : QApplication::topLevelWidgets())
            if (auto *c = w->findChild<QCheckBox *>(QStringLiteral("categoryNoStretch"))) w->grab().save(shot + QStringLiteral("-cat.png"));
        return;
    }
    if (!qEnvironmentVariableIsSet("ETER_STRETCH_PLAY")) return;
    if (onAirPlayer() < 0) next();
    const QDateTime t0 = eter::now();
    p(QStringLiteral("indul: %1, fix: %2 (%3 mp múlva)").arg(t0.toString("HH:mm:ss.zzz"), fix.toString("HH:mm:ss.zzz")).arg(t0.msecsTo(fix) / 1000.0));
    int last = -1;
    for (int k = 0; k < 20000; ++k) {
        wait(20);
        for (const Row &r : std::as_const(rows_))
            if (r.state == Row::Playing && r.id > last) {
                last = r.id;
                p(QStringLiteral("  %1: %2 indul, tempó %3").arg(eter::now().toString("HH:mm:ss.zzz"), r.item.title).arg(players_[r.player]->tempo(), 0, 'f', 4));
                if (r.id == fixId) {
                    const Row *prev = nullptr;
                    for (const Row &x : std::as_const(rows_)) if (x.id == ids.size()) prev = &x;
                    p(QStringLiteral("a fix ponthoz képest: %1 ms; az előző elem: %2").arg(fix.msecsTo(eter::now())).arg(prev ? playersForTest() : QString()));
                    return;
                }
            }
    }
}
