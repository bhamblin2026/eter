#include "ui/Access.h"

#include "core/ErrorLog.h"
#include "core/Secrets.h"
#include "core/Station.h"
#include "core/StationTime.h"
#include "db/Database.h"
#include "i18n.h"
#include "ui/AccessDialogs.h"
#include "ui/MainWindow.h"
#include "ui/Workspaces.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QSizeGrip>
#include <QSplitter>
#include <QTabBar>
#include <QTextEdit>
#include <QTimer>
#include <QToolButton>

namespace {
const char *kTag = "access", *kDouble = "accessDouble", *kClick = "accessClick", *kFrom = "accessFrom", *kGranted = "accessGranted";
const QString kKey = QStringLiteral("access");
const QString kAdmin = QStringLiteral("admin");
}

// ---------------------------------------------------------------- beállítás

Access &Access::instance()
{
    static Access a;
    return a;
}

QString Access::permName(int p)
{
    switch (p) {
    case Play: return TR("Lejátszás, mikrofon, cartwall");
    case Playlist: return TR("Playlist módosítása");
    case Unlock: return TR("Zárolt rész feloldása");
    case LibEdit: return TR("Hangtár és Produkció: felvitel és szerkesztés");
    case LibDelete: return TR("Hangtár: törlés");
    case Schedule: return TR("Ütemező, órasémák, időzítések");
    case Ads: return TR("Reklám és kampányok");
    case Mode: return TR("Üzemmód váltása, kilépés adás közben");
    case Emergency: return TR("Vészhelyzeti műsor indítása");
    case System: return TR("Hangeszközök, stream, adatbázis, felhasználók");
    default: return {};
    }
}

QVector<Access::Role> Access::builtinRoles()
{
    return {{QStringLiteral("presenter"), {}, QStringLiteral("yyannnnayn")},
            {QStringLiteral("editor"), {}, QStringLiteral("yyyyyyyayn")},
            {kAdmin, {}, QString(PermCount, QLatin1Char('y'))},
            {QStringLiteral("viewer"), {}, QString(PermCount, QLatin1Char('n'))}};
}

QString Access::roleName(const Role &r)
{
    if (!r.name.isEmpty()) return r.name;
    if (r.id == QLatin1String("presenter")) return TR("Műsorvezető");
    if (r.id == QLatin1String("editor")) return TR("Szerkesztő");
    if (r.id == kAdmin) return TR("Rendszergazda");
    return TR("Csak nézi");
}

Access::Right Access::Role::right(int p) const
{
    if (id == kAdmin) return Yes;
    const QChar c = p >= 0 && p < rights.size() ? rights[p] : QLatin1Char('n');
    return c == QLatin1Char('y') ? Yes : c == QLatin1Char('a') ? Access::Ask : No;
}

const Access::Role *Access::Config::role(const QString &id) const
{
    for (const Role &r : roles)
        if (r.id == id) return &r;
    return nullptr;
}

const Access::Role *Access::Config::roleOf(const QString &uid) const
{
    const Role *r = role(accounts.value(uid).role);
    return r ? r : role(QStringLiteral("viewer"));
}

int Access::Config::admins() const
{
    int n = 0;
    for (const Account &a : accounts) n += a.role == kAdmin && !a.pass.isEmpty();
    return n;
}

void Access::parse(const QString &json)
{
    raw_ = json;
    const QJsonObject o = QJsonDocument::fromJson(json.toUtf8()).object();
    Config c;
    c.login = o.value("login").toBool();
    c.idleMin = std::clamp(o.value("idle").toInt(30), 0, 1440);
    c.roles = builtinRoles();
    for (const QJsonValue &v : o.value("roles").toArray()) {
        const QJsonObject x = v.toObject();
        Role r{x.value("id").toString(), x.value("name").toString(), x.value("rights").toString()};
        if (r.id.isEmpty() || r.id == kAdmin) continue;
        auto it = std::find_if(c.roles.begin(), c.roles.end(), [&](const Role &y) { return y.id == r.id; });
        if (it != c.roles.end()) *it = r;
        else c.roles.push_back(r);
    }
    const QJsonObject users = o.value("users").toObject();
    for (auto it = users.begin(); it != users.end(); ++it)
        c.accounts.insert(it.key(), {it.value().toObject().value("role").toString(), it.value().toObject().value("pass").toString()});
    cfg_ = c;
}

bool Access::change(const std::function<void(Config &)> &fn, QString *err)
{
    bool ok = false;
    const QString now = db_ ? db_->sharedSetting(kKey, &ok) : QString();
    if (!ok) {
        if (err) *err = TR("Az adatbázis most nem érhető el.");
        return false;
    }
    parse(now);
    Config c = cfg_;
    fn(c);
    if (c.login && c.admins() < 1) {
        if (err) *err = TR("Legalább egy rendszergazdának jelszóval kell maradnia.");
        return false;
    }
    QJsonArray roles;
    for (const Role &r : std::as_const(c.roles))
        if (r.id != kAdmin) roles.append(QJsonObject{{"id", r.id}, {"name", r.name}, {"rights", r.rights}});
    QJsonObject users;
    for (auto it = c.accounts.cbegin(); it != c.accounts.cend(); ++it) users.insert(it.key(), QJsonObject{{"role", it->role}, {"pass", it->pass}});
    const QString text = QString::fromUtf8(QJsonDocument(QJsonObject{{"login", c.login}, {"idle", c.idleMin}, {"roles", roles}, {"users", users}}).toJson(QJsonDocument::Compact));
    if (!db_->setSharedSetting(kKey, text, err)) return false;
    parse(text);
    apply();
    emit changed();
    return true;
}

void Access::refresh()
{
    if (!db_) return;
    bool ok = false;
    const QString now = db_->sharedSetting(kKey, &ok);
    if (!ok || now == raw_) {                      // kiesett adatbázisnál az utolsó ismert beállítás marad
        const bool was = on_;
        apply();
        if (was != on_) emit changed();
        return;
    }
    parse(now);
    apply();
    emit changed();
}

void Access::apply()
{
    const Workspaces::Index ix = Workspaces::instance().index();
    // Az index is üres, ha az adatbázis épp nem érhető el: a belépést ez nem kapcsolhatja ki.
    on_ = cfg_.login && (ix.enabled || (on_ && ix.users.isEmpty()));
    if (on_ != installed_) {
        installed_ = on_;
        if (on_) qApp->installEventFilter(this);
        else qApp->removeEventFilter(this);
    }
    if (!on_) user_.clear();
    else if (!user_.isEmpty() && !cfg_.accounts.contains(user_)) logout(TR("a fiókja megszűnt"));
}

QString Access::recoveryFile() { return station::dataDir() + QStringLiteral("/disable-login.txt"); }

void Access::start(Database *db, MainWindow *main)
{
    db_ = db;
    main_ = main;
    lastInput_ = QDateTime::currentMSecsSinceEpoch();
    bool ok = false;
    parse(db_->sharedSetting(kKey, &ok));
    if (cfg_.login && QFile::exists(recoveryFile())) {
        QString err;
        if (change([](Config &c) { c.login = false; }, &err)) {
            QFile::remove(recoveryFile());
            log(QString(), TR("A belépést a helyreállító fájl kikapcsolta."));
            QTimer::singleShot(1500, main, [main] {
                QMessageBox::warning(main, TR("Belépés"), TR("A helyreállító fájl miatt a belépés ki van kapcsolva. Adj új jelszót a rendszergazdának, majd kapcsold be újra (Beállítások → Felhasználók)."));
            });
        }
    }
    apply();
    connect(&Workspaces::instance(), &Workspaces::changed, this, &Access::refresh);
    auto *t = new QTimer(this);
    t->setInterval(15000);
    connect(t, &QTimer::timeout, this, [this] {
        refresh();
        if (on_ && !user_.isEmpty() && !stay_ && cfg_.idleMin > 0 && !asking_
            && QDateTime::currentMSecsSinceEpoch() - lastInput_ > cfg_.idleMin * 60000LL) logout(TR("tétlenség"));
    });
    t->start();
}

// ---------------------------------------------------------------- belépés

QString Access::userName() const
{
    if (!on_ || user_.isEmpty()) return {};
    const Workspaces::Index ix = Workspaces::instance().index();
    const Workspaces::User *u = ix.user(user_);
    return u ? u->name : TR("ismeretlen");
}

Access::Right Access::right(int perm) const
{
    if (!on_ || perm < 0) return Yes;
    if (user_.isEmpty()) return No;
    const Role *r = cfg_.roleOf(user_);
    return r ? r->right(perm) : No;
}

bool Access::passwordOk(const QString &p, QString *err)
{
    if (p.size() >= 8) return true;
    if (err) *err = TR("A jelszó legalább 8 karakter legyen.");
    return false;
}

bool Access::verify(const QString &uid, const QString &password, QString *err)
{
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now < blockedUntil_) {
        if (err) *err = TR("Túl sok hibás próba. Várj %1 mp-et.").arg((blockedUntil_ - now) / 1000 + 1);
        return false;
    }
    const Account a = cfg_.accounts.value(uid);
    if (a.pass.isEmpty()) {
        if (err) *err = TR("Ennek a felhasználónak még nincs jelszava. A rendszergazda adhat neki.");
        return false;
    }
    if (secrets::checkPin(password, a.pass)) {
        failures_ = 0;
        return true;
    }
    if (++failures_ >= 5) {
        failures_ = 0;
        blockedUntil_ = now + 30000;
    }
    const Workspaces::Index ix = Workspaces::instance().index();
    const Workspaces::User *u = ix.user(uid);
    log(u ? u->name : uid, TR("hibás jelszó"));
    if (err) *err = TR("Hibás jelszó.");
    return false;
}

// A gépen megjegyzett belépés a jelszó kivonatához kötött: jelszócsere után nem érvényes.
static QString stayToken(const QString &uid, const QString &pass)
{
    return uid + QLatin1Char('|') + QString::fromLatin1(QCryptographicHash::hash((uid + QLatin1Char('|') + pass).toUtf8(), QCryptographicHash::Sha256).toHex());
}

void Access::login(const QString &uid, bool stay)
{
    if (!on_ || !cfg_.accounts.contains(uid)) return;
    if (!user_.isEmpty() && user_ != uid) log(userName(), TR("kilépett (felhasználóváltás)"));
    const bool again = user_ == uid;
    user_ = uid;
    stay_ = stay;
    lastInput_ = QDateTime::currentMSecsSinceEpoch();
    if (stay) QSettings().setValue(QStringLiteral("access/stay"), secrets::protect(stayToken(uid, cfg_.accounts.value(uid).pass)));
    else QSettings().remove(QStringLiteral("access/stay"));
    if (!again) log(userName(), stay ? TR("belépett, és bejelentkezve marad") : TR("belépett"));
    emit changed();
}

void Access::logout(const QString &why)
{
    if (user_.isEmpty()) return;
    log(userName(), why.isEmpty() ? TR("kilépett") : TR("kilépett (%1)").arg(why));
    user_.clear();
    stay_ = false;
    QSettings().remove(QStringLiteral("access/stay"));
    emit changed();
}

bool Access::resume()
{
    if (!on_) return false;
    const QString t = secrets::reveal(QSettings().value(QStringLiteral("access/stay")).toString());
    const QString uid = t.section(QLatin1Char('|'), 0, 0);
    const Workspaces::Index ix = Workspaces::instance().index();
    if (uid.isEmpty() || !ix.user(uid) || !cfg_.accounts.contains(uid) || cfg_.accounts.value(uid).pass.isEmpty() || t != stayToken(uid, cfg_.accounts.value(uid).pass)) return false;
    login(uid, true);
    return true;
}

// ---------------------------------------------------------------- engedély

Access::Scope::Scope(int p) { instance().scopes_.push_back(p); }
Access::Scope::~Scope() { instance().scopes_.pop_back(); }

bool Access::open(int perm) const { return !on_ || perm < 0 || scopes_.contains(perm) || right(perm) == Yes; }

bool Access::allow(int perm, const QString &what, bool confirmed)
{
    Access &a = instance();
    return a.open(perm) || a.ask(perm, what, confirmed);
}

bool Access::ask(int perm, const QString &what, bool confirmed)
{
    if (asking_ || !main_) return false;
    if (user_.isEmpty()) {
        main_->say(TR("Ehhez be kell jelentkezni: %1").arg(what), 8000);
        QTimer::singleShot(0, main_, [m = main_] { if (m) m->openUserSwitch(); });
        return false;
    }
    struct Busy { bool &b; explicit Busy(bool &x) : b(x) { b = true; } ~Busy() { b = false; } } busy(asking_);
    QWidget *parent = QApplication::activeModalWidget() ? QApplication::activeModalWidget() : QApplication::activeWindow() ? QApplication::activeWindow() : main_.data();
    if (right(perm) == Ask) {
        if (!confirmed && QMessageBox::question(parent, permName(perm), TR("%1: biztosan ezt szeretnéd? A naplóba bekerül.").arg(what), QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) return false;
        log(userName(), TR("megerősítette: %1").arg(what));
        return true;
    }
    QString who;
    if (!accessdlg::permit(parent, perm, what, &who)) return false;
    log(userName(), TR("%1 engedélyével: %2").arg(who, what));
    return true;
}

void Access::guarded(int perm, const QString &what, const std::function<void()> &fn)
{
    if (!allow(perm, what)) return;
    Scope s(perm);
    fn();
}

void Access::run(QAction *a)
{
    if (!a) return;
    const int perm = instance().areaOf(a);
    if (instance().open(perm)) return a->trigger();
    instance().guarded(perm, labelOf(a), [p = QPointer<QAction>(a)] { if (p) p->trigger(); });
}

void Access::tag(QObject *o, int perm) { if (o) o->setProperty(kTag, perm); }
void Access::tagDouble(QWidget *v, int perm) { if (v) v->setProperty(kDouble, perm); }
void Access::tagClick(QWidget *v) { if (v) v->setProperty(kClick, true); }

QString Access::labelOf(QObject *o)
{
    auto clean = [](QString t) {
        t = t.section(QLatin1Char('\t'), 0, 0).section(QLatin1Char('\n'), 0, 0);
        t.remove(QLatin1Char('&'));
        while (t.endsWith(QLatin1Char('.')) || t.endsWith(QChar(0x2026))) t.chop(1);
        return t.trimmed();
    };
    QString t;
    if (auto *a = qobject_cast<QAction *>(o)) t = clean(a->text());
    else if (auto *b = qobject_cast<QAbstractButton *>(o)) {
        t = clean(b->text());
        if (t.size() < 3 && !b->toolTip().isEmpty()) t = clean(b->toolTip());
        if (t.size() < 3 && !b->accessibleName().isEmpty()) t = b->accessibleName();
    }
    return t;
}

// ---------------------------------------------------------------- a szűrő

int Access::areaOf(QObject *o, bool *found) const
{
    if (found) *found = true;
    for (QObject *p = o; p;) {
        if (const QVariant g = p->property(kGranted); g.isValid()) {
            bool ok = false;
            const int perm = areaOf(p->parent(), &ok);
            if (!ok || perm == g.toInt()) return Free;       // az engedélyezett művelet saját ablaka
        }
        if (const QVariant v = p->property(kTag); v.isValid()) return v.toInt();
        if (const QVariant v = p->property(kFrom); v.isValid()) return v.toInt();
        auto *w = qobject_cast<QWidget *>(p);
        p = w ? w->parentWidget() : p->parent();
    }
    if (found) *found = false;
    return Free;
}

static bool passive(QWidget *w)
{
    if (qobject_cast<QScrollBar *>(w) || qobject_cast<QHeaderView *>(w) || qobject_cast<QHeaderView *>(w->parentWidget()) || qobject_cast<QTabBar *>(w)
        || qobject_cast<QSplitterHandle *>(w) || qobject_cast<QSizeGrip *>(w) || qobject_cast<QMenuBar *>(w) || qobject_cast<QLabel *>(w)) return true;
    if (auto *b = qobject_cast<QAbstractButton *>(w)) {
        if (!b->isEnabled()) return true;
        auto *pb = qobject_cast<QPushButton *>(b);
        auto *tb = qobject_cast<QToolButton *>(b);
        if ((pb && pb->menu()) || (tb && tb->menu())) return true;             // a menü pontjai külön számítanak
        const QString t = b->text();
        return t == TR("Bezárás") || t == TR("Mégse");
    }
    if (auto *e = qobject_cast<QLineEdit *>(w)) return e->isReadOnly();
    if (auto *e = qobject_cast<QTextEdit *>(w)) return e->isReadOnly();
    if (auto *e = qobject_cast<QPlainTextEdit *>(w)) return e->isReadOnly();
    const QMetaObject *m = w->metaObject();
    return m == &QWidget::staticMetaObject || m == &QFrame::staticMetaObject || !qstrcmp(m->className(), "QGroupBox") || !qstrcmp(m->className(), "QScrollArea")
           || !qstrcmp(m->className(), "QStackedWidget") || !qstrcmp(m->className(), "QTabWidget");
}

bool Access::blocks(QWidget *w, QEvent *e, int *perm) const
{
    *perm = areaOf(w);
    auto *view = qobject_cast<QAbstractItemView *>(w);
    if (!view && w->parentWidget()) {
        auto *v = qobject_cast<QAbstractItemView *>(w->parentWidget());
        if (v && v->viewport() == w) view = v;
    }
    if (qobject_cast<QHeaderView *>(view)) return false;
    // A szövegmezők belső részei (a léptető és a legördülő mezője, a szövegdoboz lapja).
    if (auto *sa = qobject_cast<QAbstractScrollArea *>(w->parentWidget()); sa && !view && sa->viewport() == w) w = sa;
    if (e->type() == QEvent::MouseButtonDblClick && view) {
        if (const QVariant v = view->property(kDouble); v.isValid()) *perm = v.toInt();
    }
    if (open(*perm)) return false;
    switch (e->type()) {
    case QEvent::MouseButtonPress: {
        auto *m = static_cast<QMouseEvent *>(e);
        if (view) {
            if (m->button() != Qt::LeftButton) return false;
            if (view->property(kClick).toBool()) return true;
            const QModelIndex i = view->indexAt(m->position().toPoint());
            return i.isValid() && (i.flags() & Qt::ItemIsUserCheckable) && i.data(Qt::CheckStateRole).isValid();
        }
        return !passive(w);
    }
    case QEvent::MouseButtonDblClick:
        return view ? static_cast<QMouseEvent *>(e)->button() == Qt::LeftButton && view->indexAt(static_cast<QMouseEvent *>(e)->position().toPoint()).isValid() : !passive(w);
    case QEvent::Wheel: return qobject_cast<QAbstractSpinBox *>(w) || qobject_cast<QComboBox *>(w) || (qobject_cast<QAbstractSlider *>(w) && !qobject_cast<QScrollBar *>(w));
    case QEvent::Drop:
    case QEvent::DragEnter:
    case QEvent::DragMove: return true;
    case QEvent::InputMethod: return !passive(w);
    case QEvent::KeyPress: {
        auto *k = static_cast<QKeyEvent *>(e);
        const int key = k->key();
        const bool ctrl = k->modifiers() & (Qt::ControlModifier | Qt::AltModifier);
        static const QSet<int> nav{Qt::Key_Tab, Qt::Key_Backtab, Qt::Key_Escape, Qt::Key_Home, Qt::Key_End, Qt::Key_PageUp, Qt::Key_PageDown,
                                   Qt::Key_Shift, Qt::Key_Control, Qt::Key_Alt, Qt::Key_AltGr, Qt::Key_Meta, Qt::Key_CapsLock, Qt::Key_Menu};
        if (nav.contains(key)) return false;
        const bool arrow = key == Qt::Key_Up || key == Qt::Key_Down || key == Qt::Key_Left || key == Qt::Key_Right;
        if (view) {
            if (arrow) return ctrl;
            if (ctrl) return key == Qt::Key_X || key == Qt::Key_V || key == Qt::Key_D;
            return key == Qt::Key_Delete || key == Qt::Key_Backspace || key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Space || key == Qt::Key_Insert || key == Qt::Key_F2;
        }
        if (k->matches(QKeySequence::Copy) || k->matches(QKeySequence::SelectAll)) return false;
        if (qobject_cast<QAbstractButton *>(w)) return (key == Qt::Key_Space || key == Qt::Key_Return || key == Qt::Key_Enter) && !passive(w);
        if (passive(w)) return false;
        if (arrow) return !qobject_cast<QLineEdit *>(w) && !qobject_cast<QTextEdit *>(w) && !qobject_cast<QPlainTextEdit *>(w);
        return true;
    }
    default: return false;
    }
}

bool Access::eventFilter(QObject *o, QEvent *e)
{
    const QEvent::Type t = e->type();
    switch (t) {
    case QEvent::MouseMove: lastInput_ = QDateTime::currentMSecsSinceEpoch(); return false;
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonRelease:
    case QEvent::MouseButtonDblClick:
    case QEvent::KeyPress:
    case QEvent::Wheel:
    case QEvent::InputMethod: lastInput_ = QDateTime::currentMSecsSinceEpoch(); break;
    case QEvent::Shortcut:
    case QEvent::DragEnter:
    case QEvent::DragMove:
    case QEvent::Drop:
    case QEvent::Show:
    case QEvent::Hide: break;
    default: return false;
    }
    if (!on_) return false;

    if (t == QEvent::Shortcut) {
        auto *a = qobject_cast<QAction *>(o);
        if (!a) return false;
        const int perm = areaOf(a);
        if (open(perm) || !a->isEnabled()) return false;
        QTimer::singleShot(0, this, [this, perm, p = QPointer<QAction>(a)] { if (p) guarded(perm, labelOf(p), [p] { if (p) p->trigger(); }); });
        return true;
    }
    if (!o->isWidgetType()) return false;
    auto *w = static_cast<QWidget *>(o);
    if (t == QEvent::Show) {
        if (qobject_cast<QMenu *>(w)) {
            // A helyi menü ahhoz a területhez tartozik, ahol kattintottak, akkor is, ha a főablaké.
            w->setProperty(kFrom, QVariant());
            bool own = false, from = false;
            areaOf(w, &own);
            const int perm = pressed_ ? areaOf(pressed_, &from) : int(Free);
            if (!own && from) w->setProperty(kFrom, perm);
        } else if (w->isWindow() && !scopes_.isEmpty()) {
            w->setProperty(kGranted, scopes_.last());
        }
        return false;
    }
    if (t == QEvent::Hide) {
        if (w->isWindow() && !e->spontaneous() && w->property(kGranted).isValid()) w->setProperty(kGranted, QVariant());
        return false;
    }
    if (auto *menu = qobject_cast<QMenu *>(w)) {
        QAction *a = nullptr;
        if (t == QEvent::MouseButtonRelease) a = menu->actionAt(static_cast<QMouseEvent *>(e)->position().toPoint());
        else if (t == QEvent::KeyPress) {
            const int k = static_cast<QKeyEvent *>(e)->key();
            if (k == Qt::Key_Return || k == Qt::Key_Enter || k == Qt::Key_Space) a = menu->activeAction();
        }
        if (!a || a->menu() || a->isSeparator() || !a->isEnabled()) return false;
        const QVariant own = a->property(kTag);
        const int perm = own.isValid() ? own.toInt() : areaOf(menu);
        if (open(perm)) return false;
        // A menüt a hívója várja (exec): bezárul, de a műveletei még élnek, ezért itt helyben kérdez.
        for (int i = 0; i < 10 && QApplication::activePopupWidget(); ++i) QApplication::activePopupWidget()->close();
        guarded(perm, labelOf(a), [p = QPointer<QAction>(a)] { if (p) p->trigger(); });
        return true;
    }
    if (t == QEvent::MouseButtonRelease) return false;
    if (t == QEvent::MouseButtonPress) pressed_ = w;
    int perm = Free;
    if (!blocks(w, e, &perm)) return false;
    e->ignore();
    if (t == QEvent::DragEnter || t == QEvent::DragMove || t == QEvent::Wheel) return true;
    if (asking_) return true;
    QString what = labelOf(w);
    if (what.isEmpty()) what = permName(perm);
    // Az engedély után a művelet megismétlődik: a gomb kattintással, minden más az eredeti eseménnyel.
    const QPointer<QWidget> p(w);
    if (qobject_cast<QAbstractButton *>(w)) {
        QTimer::singleShot(0, this, [=, this] { if (p) guarded(perm, what, [p] { if (auto *b = qobject_cast<QAbstractButton *>(p.data())) b->click(); }); });
    } else if (t == QEvent::KeyPress || t == QEvent::MouseButtonPress || t == QEvent::MouseButtonDblClick) {
        const std::shared_ptr<QEvent> copy(e->clone());
        QTimer::singleShot(0, this, [=, this] {
            if (!p) return;
            guarded(perm, what, [this, p, copy, perm] {
                // Beviteli mezőnél a mező marad nyitva, amíg el nem hagyják.
                QWidget *f = p;
                if (qobject_cast<QAbstractSpinBox *>(p->parentWidget()) || qobject_cast<QComboBox *>(p->parentWidget())) f = p->parentWidget();
                if (qobject_cast<QLineEdit *>(f) || qobject_cast<QAbstractSpinBox *>(f) || qobject_cast<QComboBox *>(f) || qobject_cast<QTextEdit *>(f)
                    || qobject_cast<QPlainTextEdit *>(f) || qobject_cast<QAbstractSlider *>(f) || qobject_cast<QTextEdit *>(p->parentWidget())
                    || qobject_cast<QPlainTextEdit *>(p->parentWidget())) {
                    if (qobject_cast<QAbstractScrollArea *>(p->parentWidget())) f = p->parentWidget();
                    const QVariant old = f->property(kTag);
                    f->setProperty(kTag, int(Free));
                    const QPointer<QWidget> field(f);
                    auto *t = new QTimer(f);
                    t->setInterval(1000);
                    connect(t, &QTimer::timeout, f, [t, field, old] {
                        QWidget *now = QApplication::focusWidget();
                        if (now && (now == field || field->isAncestorOf(now))) return;
                        if (QApplication::activePopupWidget()) return;
                        field->setProperty(kTag, old);
                        t->deleteLater();
                    });
                    t->start();
                    f->setFocus();
                }
                QCoreApplication::sendEvent(p, copy.get());
            });
        });
    } else if (t == QEvent::Drop) {
        main_->say(TR("Ehhez nincs jogod: %1").arg(what), 8000);
    }
    return true;
}

// ---------------------------------------------------------------- napló

static QString logFile() { return station::dataDir() + QStringLiteral("/access-log.jsonl"); }

void Access::log(const QString &who, const QString &what)
{
    elog::info(QStringLiteral("Belépés"), who.isEmpty() ? what : who + QStringLiteral(": ") + what);
    QDir().mkpath(station::dataDir());
    if (QFile::exists(logFile()) && QFile(logFile()).size() > 2 * 1024 * 1024) {
        QFile::remove(logFile() + QStringLiteral(".1"));
        QFile::rename(logFile(), logFile() + QStringLiteral(".1"));
    }
    QFile f(logFile());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Append)) return;
    f.write(QJsonDocument(QJsonObject{{"at", eter::wallNow().toSecsSinceEpoch()}, {"who", who}, {"what", what.left(500)}}).toJson(QJsonDocument::Compact) + '\n');
}

QVector<Access::Event> Access::history()
{
    QVector<Event> out;
    for (const QString &name : {logFile() + QStringLiteral(".1"), logFile()}) {
        QFile f(name);
        if (!f.open(QIODevice::ReadOnly)) continue;
        while (!f.atEnd()) {
            const QJsonObject o = QJsonDocument::fromJson(f.readLine()).object();
            if (!o.isEmpty()) out.push_back({o.value("at").toInteger(), o.value("who").toString(), o.value("what").toString()});
        }
    }
    std::reverse(out.begin(), out.end());
    return out;
}
