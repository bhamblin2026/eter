// Induláskor megnyíló munkatér, és a kilépés kérdése adás közben.
#include "ui/MainWindow.h"

#include "i18n.h"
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
