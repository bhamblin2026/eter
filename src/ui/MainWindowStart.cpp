// Induláskor megnyíló munkatér, és a kilépés kérdése adás közben.
#include "ui/MainWindow.h"

#include "core/ErrorLog.h"
#include "core/StationTime.h"
#include "i18n.h"
#include "sched/Scheduler.h"
#include "ui/PlayerWidget.h"
#include "ui/Theme.h"
#include "ui/UserSwitchDialog.h"
#include "ui/Workspaces.h"

#include <QApplication>
#include <QComboBox>
#include <QDockWidget>
#include <QGridLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStackedWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

// ---------------------------------------------------------------- kilépés adás közben

int MainWindow::askQuitOnAir()
{
    QMessageBox box(QMessageBox::Warning, TR("Kilépés"), TR("Éppen szól valamelyik lejátszó. Kilépéskor az adás megszakad."), QMessageBox::NoButton, this);
    box.setObjectName("quitOnAir");
    box.setInformativeText(TR("Kis méretben vagy az ablakok bezárása után az adás megy tovább."));
    auto *mini = box.addButton(TR("Kis méretre"), QMessageBox::ActionRole);
    auto *others = box.addButton(TR("Többi ablak bezárása"), QMessageBox::ActionRole);
    others->setEnabled(!otherWindows().isEmpty());
    auto *quit = box.addButton(TR("Kilépés"), QMessageBox::DestructiveRole);
    auto *cancel = box.addButton(TR("Mégse"), QMessageBox::RejectRole);
    box.setDefaultButton(cancel);
    box.setEscapeButton(cancel);
    box.exec();
    const auto *b = box.clickedButton();
    return b == mini ? QuitMinimize : b == others ? QuitCloseOthers : b == quit ? QuitNow : QuitCancel;
}

QList<QWidget *> MainWindow::otherWindows() const
{
    QList<QWidget *> out;
    for (QWidget *w : QApplication::topLevelWidgets()) {
        if (w == this || !w->isVisible() || qobject_cast<QMessageBox *>(w)) continue;
        const Qt::WindowType t = w->windowType();
        if (t == Qt::Window || t == Qt::Dialog || t == Qt::Tool) out << w;
    }
    return out;
}

void MainWindow::minimizeAll()
{
    for (QWidget *w : otherWindows())
        if (w->windowType() == Qt::Window) w->showMinimized();
    showMinimized();                                         // a kiemelt panelek a főablakkal együtt tűnnek el
}

void MainWindow::closeOtherWindows()
{
    const QList<QWidget *> list = otherWindows();
    for (const QPointer<QWidget> &w : QList<QPointer<QWidget>>(list.begin(), list.end()))
        if (w) w->close();                                   // a saját bezárásuk szerint: a mentetlen munkára rákérdeznek
}

// ---------------------------------------------------------------- az induló munkatér

QVector<std::pair<QString, QString>> MainWindow::startSpaces()
{
    QVector<std::pair<QString, QString>> out;
    // A beállítás számít, nem az, hogy a füle most elfér-e a sávban (a többi a ⋯ menüben van).
    const QStringList off = hiddenTabs();
    for (const QString &k : tabOrder()) {
        const bool hidden = k == QLatin1String("log") ? off.contains(QLatin1String("scheduler")) && off.contains(QLatin1String("playlists")) : off.contains(k);
        if (QToolButton *b = tabButton(k); b && k != QLatin1String("settings") && (k == QLatin1String("live") || !hidden)) out.push_back({k, b->text()});
    }
    return out;
}

void MainWindow::rememberStartSpace()
{
    static const QStringList keys{QStringLiteral("live"), QStringLiteral("log"), QStringLiteral("mix"), QStringLiteral("log"), QStringLiteral("events"),
                                  QStringLiteral("mixdown"), QStringLiteral("stream"), QStringLiteral("ads"), QStringLiteral("system"), QStringLiteral("production")};
    if (stack_) QSettings().setValue(QStringLiteral("start/last"), keys.value(stack_->currentIndex(), QStringLiteral("live")));
}

void MainWindow::goToSpace(const QString &key, const QString &layout)
{
    if (!layout.isEmpty() && namedLayouts().contains(layout)) loadNamedLayout(layout);
    if (key.isEmpty() || key == QLatin1String("live")) {
        if (stack_->currentIndex() != 0) showPage(0);
        return;
    }
    for (const auto &p : startSpaces())                      // az azóta elrejtett lap nem nyílik meg
        if (p.first == key) {
            tabButton(key)->click();
            return;
        }
}

void MainWindow::openStartSpace()
{
    const QSettings s;
    const QString what = s.value(QStringLiteral("start/space"), QStringLiteral("live")).toString();
    if (what == QLatin1String("ask")) {
        if (modeKind() == 2) return;                         // automata üzemmódban nem kérdez
        // A felhasználó kérdése után jön: a munkatér a felhasználóé.
        const Workspaces &ws = Workspaces::instance();
        const bool userFirst = Workspaces::instance().enabled() && ws.startMode() == QLatin1String("ask");
        QTimer::singleShot(userFirst ? 1200 : 500, this, [this] {
            if (userDialog_) connect(userDialog_, &QObject::destroyed, this, [this] { QTimer::singleShot(200, this, [this] { askStartSpace(); }); });
            else askStartSpace();
        });
        return;
    }
    const QString key = what == QLatin1String("last") ? s.value(QStringLiteral("start/last"), QStringLiteral("live")).toString() : what;
    const QString layout = s.value(QStringLiteral("start/layout")).toString();
    if (key != QLatin1String("live") || !layout.isEmpty()) QTimer::singleShot(300, this, [this, key, layout] { goToSpace(key, layout); });
}

void MainWindow::askStartSpace()
{
    if (startDialog_) {
        startDialog_->raise();
        return;
    }
    auto *d = new QDialog(this);
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setObjectName("startSpaceDialog");
    d->setWindowTitle(TR("Munkatér"));
    startDialog_ = d;
    auto *v = new QVBoxLayout(d);
    v->setContentsMargins(20, 18, 20, 16);
    v->setSpacing(12);
    auto *lead = new QLabel(TR("Melyik munkatérben kezdesz?"));
    lead->setObjectName("panelTitle");
    v->addWidget(lead);
    auto *layout = new QComboBox;
    layout->addItem(TR("ahogy kilépéskor volt"), QString());
    for (const QString &n : namedLayouts()) layout->addItem(n, n);
    auto *g = new QGridLayout;
    g->setSpacing(8);
    const QString last = QSettings().value(QStringLiteral("start/last"), QStringLiteral("live")).toString();
    int i = 0;
    for (const auto &p : startSpaces()) {
        auto *b = new QPushButton(p.second);
        b->setObjectName("start_" + p.first);
        b->setMinimumSize(150, 54);
        b->setAutoDefault(p.first == last);
        if (p.first == last) {
            b->setProperty("accent", true);
            b->setDefault(true);
            b->setToolTip(TR("Itt léptél ki legutóbb"));
        }
        connect(b, &QPushButton::clicked, d, [this, d, layout, key = p.first] {
            const QString name = layout->currentData().toString();
            d->close();
            goToSpace(key, name);
        });
        g->addWidget(b, i / 3, i % 3);
        ++i;
    }
    v->addLayout(g);
    auto *row = new QHBoxLayout;
    row->addWidget(new QLabel(TR("Elrendezés")));
    row->addWidget(layout, 1);
    v->addLayout(row);
    if (layout->count() < 2)
        for (int k = 0; k < row->count(); ++k) row->itemAt(k)->widget()->hide();      // nincs mentett elrendezés
    auto *note = new QLabel(TR("Az adást nem érinti. Beállítások → Állomás és rendszer: itt kikapcsolható."));
    note->setObjectName("small");
    note->setWordWrap(true);
    v->addWidget(note);
    d->show();                                               // nem modális: az adás közben kezelhető marad
}

// ---------------------------------------------------------------- indulás az óra közepén

// Hol tartana most az óra, ha a program végig futott volna: az utolsó lejátszott elem végétől (ha ebből az órából már szólt
// valami), különben az óra elejétől számolva. Az az elem (egyben kezelt blokk) jön, amelyiknek a kezdése a legközelebb van.
MainWindow::StartPoint MainWindow::startPoint() const
{
    StartPoint out;
    const QDateTime now = eter::now();
    const int nowKey = Scheduler::keyOf(now), first = firstMovable();
    int from = first;
    while (from < rows_.size() && rows_[from].playlistKey < nowKey) ++from;
    if (from >= rows_.size() || rows_[from].playlistKey != nowKey) return out;
    for (int i = first; i < rows_.size() && rows_[i].playlistKey <= nowKey; ++i)
        if (rows_[i].programId) return out;                          // a védett műsornak saját szabálya van
    // Ha ebben az órában egyszer már ugrott, és azóta nem szólt semmi, az ugrás ideje a kiindulás (a kihagyottak nem számítanak újra).
    const QStringList last = QSettings().value(QStringLiteral("start/jumped")).toString().split(QLatin1Char(':'));
    const qint64 jumped = last.size() == 2 && last[0].toInt() == nowKey ? last[1].toLongLong() : 0;
    const qint64 aired = std::max(jumped, const_cast<Database *>(db_)->lastAiredEnd(nowKey));
    QDateTime t = aired > 0 ? now.addSecs(-std::max<qint64>(0, QDateTime::currentSecsSinceEpoch() - aired)) : eter::keyStart(nowKey);
    int best = -1;
    qint64 bestDiff = 0;
    for (int i = from; i < rows_.size() && rows_[i].playlistKey == nowKey; ++i) {
        const Row &r = rows_[i];
        if (r.overlay || !r.live()) continue;
        // Még nem esedékes fix idejű elemre nem ugrik: az idő előtt indulna. Addig az előtte álló elem szól.
        if (r.fixedAt.isValid() && now.msecsTo(r.fixedAt) > hardEarlyMs()) break;
        if (r.fixedAt.isValid() && (r.fixedAt > t || !isSoftFix(r))) t = r.fixedAt;
        const bool inBlock = r.groupId && i > from && rows_[i - 1].groupId == r.groupId;
        if (!inBlock) {
            const qint64 diff = std::llabs(t.msecsTo(now));
            if (best < 0 || diff < bestDiff) {
                best = i;
                bestDiff = diff;
            } else if (t > now) {
                break;
            }
        }
        t = t.addMSecs(transAdvanceMs(i, rowAirMs(r)));
    }
    if (best <= from) return out;
    const QSet<int> adGroups = adGroupIds();
    for (int i = first; i < best; ++i) {
        const Row &r = rows_[i];
        if (r.state != Row::Pending && r.state != Row::Cued) continue;
        const bool ad = r.item.kind == QLatin1String("ad");
        // Mint a fix pontoknál és az óraváltáskor: ami nem maradhat ki, és amit kézzel tettek be, az megmarad.
        const bool passed = !r.overlay && r.fixedAt.isValid() && r.fixedAt.secsTo(now) > 600;
        if ((r.scheduled || passed) && !adProtected(r, adGroups)) {
            out.skip << r.id;
            out.ads += ad;
            if (!r.overlay && !r.parked) out.lateMs += rowAirMs(r);
        } else {
            out.keep << r.id;
            out.keptAds += ad;
        }
    }
    if (!out.skip.isEmpty()) out.rowId = rows_[best].id;
    return out;
}

// A „start/playlist” beállítás: auto (Automata módban magától, különben kérdez), jump (mindig), ask (mindig kérdez), first (soha).
void MainWindow::checkStartPoint()
{
    const QString how = QSettings().value(QStringLiteral("start/playlist"), QStringLiteral("auto")).toString();
    if (maintenance_ || how == QLatin1String("first") || programResume_) return;
    startAsk_ = true;
    QTimer::singleShot(1000, this, [this, how] {
        const StartPoint at = playoutHeld_ || programResume_ || onAirPlayer() >= 0 ? StartPoint{} : startPoint();
        if (!at.rowId) {
            startAsk_ = false;
            return;
        }
        if (how == QLatin1String("jump") || (how != QLatin1String("ask") && modeKind() == 2)) applyStartPoint();
        else askStartPoint(at);
    });
}

void MainWindow::applyStartPoint()
{
    startAsk_ = false;
    if (startPointDialog_) startPointDialog_->close();
    if (playoutHeld_ || onAirPlayer() >= 0) return;
    const StartPoint at = startPoint();                              // közben telt az idő
    const Row *target = at.rowId ? rowById(at.rowId) : nullptr;
    if (!target) return;
    const QString title = target->item.title;
    {
        PlaylistUndo undo(this, TR("indulás a becsült helyen"));
        Database::Batch batch(db_);
        const QSet<int> skip(at.skip.begin(), at.skip.end());
        QVector<Row> gone, rest;
        const int first = firstMovable();
        for (int i = first; i < rows_.size(); ++i) {
            Row r = rows_[i];
            if (!skip.contains(r.id)) {
                rest.push_back(r);
                continue;
            }
            if (r.state == Row::Cued && r.player >= 0) players_[r.player]->eject();
            r.state = Row::Skipped;
            r.player = -1;
            db_->setEntryStatus(r.id, QStringLiteral("skipped"));
            gone.push_back(r);
        }
        for (int i = 0; i < gone.size(); ++i) rows_[first + i] = gone[i];
        for (int i = 0; i < rest.size(); ++i) rows_[first + int(gone.size()) + i] = rest[i];
        moveRowsAfterFix(at.keep, at.rowId);
        trimHistory();
        persistOrder();
    }
    QSettings().setValue(QStringLiteral("start/jumped"), QStringLiteral("%1:%2").arg(Scheduler::keyOf(eter::now())).arg(QDateTime::currentSecsSinceEpoch()));
    reconcile();
    refreshTable();
    QString msg = TR("Indulás az óra közepén: a playlist a becsült helyen folytatódik („%1”). Kimarad: %2 elem.").arg(title).arg(at.skip.size());
    if (at.ads) msg += QLatin1Char(' ') + TR("Ebből reklám: %1.").arg(at.ads);
    if (at.keptAds) msg += QLatin1Char(' ') + TR("Az első elem után még szól: %1 reklám.").arg(at.keptAds);
    if (at.ads) sayWarning(QStringLiteral("Playlist"), msg, 20000);
    else {
        elog::info(QStringLiteral("Playlist"), msg);
        say(msg, 20000);
    }
}

void MainWindow::askStartPoint(const StartPoint &at)
{
    const Row *target = rowById(at.rowId), *next = nullptr;
    for (int i = firstMovable(); i < rows_.size() && !next; ++i)
        if (!rows_[i].overlay && rows_[i].live()) next = &rows_[i];
    if (!target || !next) {
        startAsk_ = false;
        return;
    }
    auto name = [](const Row &r) { return r.item.artist.isEmpty() ? r.item.title : r.item.artist + QStringLiteral(" – ") + r.item.title; };
    auto *d = new QDialog(this);
    startPointDialog_ = d;
    d->setAttribute(Qt::WA_DeleteOnClose);
    d->setObjectName("startPointAsk");
    d->setWindowTitle(TR("Indulás az óra közepén"));
    d->setMinimumWidth(560);
    auto *v = new QVBoxLayout(d);
    v->setContentsMargins(20, 18, 20, 16);
    v->setSpacing(12);
    auto label = [v](const QString &t, const char *id = nullptr) {
        auto *l = new QLabel(t);
        l->setTextFormat(Qt::PlainText);
        l->setWordWrap(true);
        if (id) l->setObjectName(id);
        v->addWidget(l);
        return l;
    };
    label(TR("Honnan folytatódjon a playlist?"), "panelTitle");
    label(TR("Az idő szerint itt tartana: %1").arg(name(*target)));
    label(TR("A következő, még le nem játszott elem: %1").arg(name(*next)));
    QString what = TR("A becsült helytől indulva %1 elem kimarad.").arg(at.skip.size());
    if (at.ads) what += QLatin1Char(' ') + TR("Ebből reklám: %1.").arg(at.ads);
    if (at.keptAds) what += QLatin1Char(' ') + TR("Az első elem után még szól: %1 reklám.").arg(at.keptAds);
    label(what);
    auto *note = label({}, "small");
    auto *row = new QHBoxLayout;
    row->addStretch(1);
    auto *stay = new QPushButton(TR("A következő elemtől"));
    stay->setObjectName("startPointStay");
    auto *go = new QPushButton;
    go->setObjectName("startPointGo");
    go->setProperty("accent", true);
    go->setDefault(true);
    row->addWidget(stay);
    row->addWidget(go);
    v->addLayout(row);
    connect(go, &QPushButton::clicked, this, &MainWindow::applyStartPoint);
    connect(stay, &QPushButton::clicked, d, &QDialog::reject);
    connect(d, &QDialog::rejected, this, [this] { startAsk_ = false; });
    const QDateTime until = QDateTime::currentDateTimeUtc().addSecs(30);
    auto step = [this, d, go, note, until] {
        if (onAirPlayer() >= 0 || playoutHeld_) {                    // a kezelő közben elindított valamit
            d->reject();
            return;
        }
        // Ahol a program magától lejátszik, ott a kérdés sem tarthatja vissza sokáig az adást.
        const bool countdown = mode_ == Auto;
        const int left = int(std::max<qint64>(0, (QDateTime::currentDateTimeUtc().msecsTo(until) + 999) / 1000));
        go->setText(countdown ? TR("A becsült helytől (%1)").arg(left) : TR("A becsült helytől"));
        note->setText(countdown ? TR("Választás nélkül %1 mp múlva a becsült helytől indul.").arg(left)
                                : TR("Manuális módban semmi nem indul el magától. A választás visszavonható (Ctrl+Z)."));
        if (countdown && left <= 0) applyStartPoint();
    };
    auto *timer = new QTimer(d);
    connect(timer, &QTimer::timeout, d, step);
    timer->start(250);
    step();
    d->show();
    d->raise();
}
