#include "core/CartNumbers.h"
#include "core/CartRotation.h"
#include "core/StationTime.h"
#include "i18n.h"
#include "CartwallPanel.h"
#include "Library.h"
#include "SchedulerPage.h"
#include "Access.h"
#include "Workspaces.h"
#include "Theme.h"
#include "audio/Decoder.h"
#include "db/Dialect.h"

#include <QDragEnterEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QDialog>
#include <QDialogButtonBox>
#include <QSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QConicalGradient>
#include <QPainterPath>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QToolButton>
#include <QVBoxLayout>
#include <QCoreApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QTimer>

#include <cmath>
#include <numbers>
#include <thread>

static QColor mix(const QColor &a, const QColor &b, double t)
{
    return QColor(int(a.red() + (b.red() - a.red()) * t), int(a.green() + (b.green() - a.green()) * t),
                  int(a.blue() + (b.blue() - a.blue()) * t));
}

static QColor textOn(const QColor &bg)
{
    return theme::onColor(bg);
}

static const theme::ColorRef kPanel{"#1b1e24"};

// ================================================================ gomb

CartButton::CartButton(int slot, QWidget *parent) : QWidget(parent), slot_(slot)
{
    setAcceptDrops(true);
    setMinimumSize(96, 62);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setFocusPolicy(Qt::NoFocus);
    setCursor(Qt::PointingHandCursor);
    cart_.slot = -1;
}

void CartButton::setCart(const Cart &cart, const QColor &wallColor)
{
    if (cart.path != cart_.path) missing_ = false;      // az új fájl megléte külön derül ki
    cart_ = cart;
    color_ = cart.slot >= 0 && QColor(cart.color).isValid() ? QColor(cart.color) : wallColor;
    if (cart_.slot < 0) {
        setToolTip(TR("Üres hely: kattints, vagy húzz ide egy elemet a hangtárból vagy a fájlkezelőből"));
    } else {
        setToolTip(TR("%1\n%2\n\nKattintás: indítás, újabb kattintás: leállítás · jobb gomb: beállítás")
                       .arg(cart_.label, cart_.path));
    }
    setAccessibleName(cart_.slot < 0 ? TR("Üres cart, %1. hely").arg(slot_ + 1) : cart_.label);
    update();
}

void CartButton::setMissing(bool on)
{
    if (on == missing_) return;
    missing_ = on;
    if (cart_.slot >= 0)
        setToolTip(on ? TR("%1\n%2\n\nA hangfájl nem érhető el: a gomb nem fog megszólalni.").arg(cart_.label, cart_.path)
                      : TR("%1\n%2\n\nKattintás: indítás, újabb kattintás: leállítás · jobb gomb: beállítás").arg(cart_.label, cart_.path));
    setAccessibleName(on ? TR("%1, a hangfájl hiányzik").arg(cart_.label) : cart_.label);
    update();
}

void CartButton::setPlaying(bool playing, qint64 posMs)
{
    // A visszaszámlálás tizedmásodpercenként változik; ritkább újrarajzolás elég.
    if (playing == playing_ && posMs / 100 == posMs_ / 100) return;
    playing_ = playing;
    posMs_ = posMs;
    update();
}

void CartButton::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QRectF r = QRectF(rect()).adjusted(1, 1, -1, -1);
    const bool empty = cart_.slot < 0;
    QFont small = font();
    small.setPixelSize(11);
    QFont mono(theme::baseFamily());
    mono.setPixelSize(12);

    if (empty) {
        p.setPen(QPen(dropping_ ? theme::amber : (hover_ ? theme::c("#6b7380") : theme::c("#3a4150")), 1, Qt::DashLine));
        p.setBrush(dropping_ ? theme::c("#262b34") : (hover_ ? theme::c("#20242b") : theme::c("#181b20")));
        p.drawRoundedRect(r, 6, 6);
        p.setPen(theme::c("#6b7380"));
        p.setFont(small);
        p.drawText(r.adjusted(8, 6, -8, -6), Qt::AlignLeft | Qt::AlignTop, QString::number(slot_ + 1));
        QFont plus = font();
        plus.setPixelSize(22);
        p.setFont(plus);
        p.setPen(hover_ || dropping_ ? theme::c("#c9ced6") : theme::c("#4a5160"));
        p.drawText(r, Qt::AlignCenter, QStringLiteral("+"));
        return;
    }

    // Lejátszás közben a gomb a saját színének sötét árnyalata, és fölötte az óramutató járásával megegyezően,
    // 12 órától körbefutó „mutató” jelzi, hol tart: a mögötte lévő rész a sötétből a világos árnyalatba vált.
    QColor bg = playing_ ? mix(kPanel, color_, 0.38) : mix(kPanel, color_, hover_ ? 0.42 : 0.30);
    if (missing_ && !playing_) bg = mix(kPanel, color_, 0.10);
    if (pressed_) bg = bg.lighter(115);
    p.setPen(Qt::NoPen);
    p.setBrush(bg);
    p.drawRoundedRect(r, 6, 6);
    if (playing_ && cart_.durationMs > 0) {
        const double f = std::clamp(double(posMs_) / double(cart_.durationMs), 0.0, 1.0);
        QPainterPath clip;
        clip.addRoundedRect(r, 6, 6);
        p.save();
        p.setClipPath(clip);
        const QPointF c = r.center();
        const double radius = std::hypot(r.width(), r.height());
        // A kúpos színátmenet az óramutatóval ellentétesen halad: a mutató hegye (1 − f) a legvilágosabb.
        QConicalGradient g(c, 90);
        const QColor head = color_.lighter(118), tail = mix(kPanel, color_, 0.62);
        g.setColorAt(0.0, head);
        g.setColorAt(std::max(0.0, 1.0 - f), head);
        g.setColorAt(1.0, tail);
        p.setBrush(g);
        p.drawPie(QRectF(c.x() - radius, c.y() - radius, 2 * radius, 2 * radius), 90 * 16, -int(std::lround(f * 360 * 16)));
        // A mutató
        if (f > 0 && f < 1) {
            const double a = (90.0 - f * 360.0) * std::numbers::pi / 180.0;
            p.setPen(QPen(color_.lighter(160), 1.6));
            p.drawLine(c, QPointF(c.x() + radius * std::cos(a), c.y() - radius * std::sin(a)));
        }
        p.restore();
    }
    p.setPen(QPen(dropping_ ? theme::amber : (playing_ ? color_.lighter(135) : mix(kPanel, color_, 0.75)), dropping_ ? 2 : 1));
    p.setBrush(Qt::NoBrush);
    p.drawRoundedRect(r, 6, 6);

    const QColor fg = missing_ && !playing_ ? theme::c("#9aa3af") : theme::c("#eef0f3");
    QColor dim = fg;
    dim.setAlphaF(0.72);
    // Lejátszás közben a világos háttéren is olvasható legyen: halvány árnyék a szöveg alatt.
    auto text = [&](const QRectF &rect, int flags, const QString &s) {
        if (playing_) {
            const QPen pen = p.pen();
            p.setPen(QColor(0, 0, 0, 150));
            p.drawText(rect.translated(1, 1), flags, s);
            p.setPen(pen);
        }
        p.drawText(rect, flags, s);
    };

    // Fent: sorszám és idő (lejátszás közben a hátralévő idő)
    p.setFont(small);
    p.setPen(dim);
    text(r.adjusted(8, 6, -8, -6), Qt::AlignLeft | Qt::AlignTop, QString::number(slot_ + 1));
    p.setFont(mono);
    if (cart_.loop) {                                         // ismétlődő: körbefutó nyíl a sorszám mellett
        const QRectF a(r.left() + 8 + QFontMetricsF(small).horizontalAdvance(QString::number(slot_ + 1)) + 6, r.top() + 7.5, 10, 10);
        p.setPen(QPen(playing_ ? fg : dim, 1.6, Qt::SolidLine, Qt::RoundCap));
        p.setBrush(Qt::NoBrush);
        p.drawArc(a, 60 * 16, 290 * 16);
        const QPointF tip(a.center().x() + 2.5, a.top() + 0.7);
        p.drawLine(tip, tip + QPointF(-0.6, -3));
        p.drawLine(tip, tip + QPointF(-3, 1.4));
    }
    if (cart_.cartNo > 0 && QSettings().value(QStringLiteral("numbers/cart"), false).toBool()) {
        p.setFont(small);
        p.setPen(playing_ ? fg : dim);
        const double x = 8 + QFontMetricsF(small).horizontalAdvance(QString::number(slot_ + 1)) + (cart_.loop ? 22 : 6), room = r.width() - x - 56;
        text(QRectF(r.left() + x, r.top() + 6, std::max(0.0, room), 16), Qt::AlignLeft | Qt::AlignTop, QFontMetrics(small).elidedText(cart_.rotating > 1 ? cartno::format(cart_.cartNo, 0) + QStringLiteral(" · ") + TR("%1 v.").arg(cart_.rotating) : cartno::format(cart_.cartNo, cart_.version), Qt::ElideRight, int(room)));
        p.setFont(mono);
    }
    // Fent jobbra lejátszás közben a hátralévő idő; a teljes hossz a felirat alatt mindig látszik.
    auto mmss = [](qint64 ms) { return QStringLiteral("%1:%2").arg(ms / 60000).arg(ms / 1000 % 60, 2, 10, QLatin1Char('0')); };
    if (playing_) {
        p.setPen(fg);
        const qint64 left = std::max<qint64>(0, cart_.durationMs - posMs_);
        text(r.adjusted(8, 5, -8, -6), Qt::AlignRight | Qt::AlignTop, QStringLiteral("−%1.%2").arg(mmss(left)).arg(left / 100 % 10));
    }
    const bool showLen = cart_.durationMs > 0 && !missing_ && r.height() >= 52;
    if (showLen) {
        QFont lf = mono;
        lf.setPixelSize(11);
        p.setFont(lf);
        p.setPen(dim);
        text(QRectF(r.left() + 8, r.bottom() - 17, r.width() - 16, 14), Qt::AlignHCenter | Qt::AlignVCenter, mmss(cart_.durationMs));
        p.setFont(mono);
    } else if (!playing_ && cart_.durationMs > 0) {           // alacsony gomb vagy hiányzó fájl: a hossz fent jobbra
        p.setPen(dim);
        text(r.adjusted(8, 5, -8, -6), Qt::AlignRight | Qt::AlignTop, mmss(cart_.durationMs));
    }

    // Hiányzó hangfájl: piros sáv alul, felirattal.
    if (missing_) {
        const QRectF band(r.left() + 1, r.bottom() - 15, r.width() - 2, 14);
        p.fillRect(band, theme::c("#d9443a"));
        QFont mf = small;
        mf.setPixelSize(10);
        mf.setWeight(QFont::Bold);
        p.setFont(mf);
        p.setPen(Qt::white);
        p.drawText(band, Qt::AlignCenter, QFontMetrics(mf).elidedText(TR("HIÁNYZÓ FÁJL"), Qt::ElideRight, int(band.width()) - 4));
    }

    // Felirat: legfeljebb annyi sor, amennyi elfér
    QFont label = font();
    const int own = QSettings().value(QStringLiteral("ui/cartFontPx"), 0).toInt();
    label.setPixelSize(own > 0 ? own : 13);
    label.setWeight(QFont::DemiBold);
    p.setFont(label);
    p.setPen(fg);
    const QRectF textRect = r.adjusted(8, 24, -8, showLen ? -19 : -14);
    const QFontMetrics fm(label);
    const int lines = std::max(1, int(textRect.height()) / fm.lineSpacing());
    QStringList out;
    QString line;
    for (const QString &word : cart_.label.split(' ', Qt::SkipEmptyParts)) {
        const QString tryLine = line.isEmpty() ? word : line + ' ' + word;
        if (line.isEmpty() || fm.horizontalAdvance(tryLine) <= textRect.width()) {
            line = tryLine;
        } else {
            out << line;
            line = word;
        }
    }
    if (!line.isEmpty()) out << line;
    // Ami nem fér ki, az utolsó látható sor végére kerül, levágva.
    while (out.size() > lines) {
        const QString last = out.takeLast();
        out.last() += ' ' + last;
    }
    for (QString &l : out) l = fm.elidedText(l, Qt::ElideRight, int(textRect.width()));
    const double total = out.size() * fm.lineSpacing();
    double y = textRect.top() + std::max(0.0, (textRect.height() - total) / 2);
    for (const QString &l : out) {
        text(QRectF(textRect.left(), y, textRect.width(), fm.lineSpacing()), Qt::AlignHCenter | Qt::AlignVCenter, l);
        y += fm.lineSpacing();
    }
}

void CartButton::mousePressEvent(QMouseEvent *e)
{
    if (e->button() == Qt::RightButton) {
        emit menuRequested(slot_, e->globalPosition().toPoint());
        return;
    }
    if (e->button() != Qt::LeftButton) return;
    pressed_ = true;
    update();
    // Cartnál a lenyomás pillanata számít, nem a felengedésé.
    const bool empty = cart_.slot < 0;
    emit triggered(slot_);
    if (empty) {                                // üres helyen menü nyílt, a felengedés már nem ide érkezik
        pressed_ = false;
        update();
    }
}

void CartButton::mouseReleaseEvent(QMouseEvent *)
{
    pressed_ = false;
    update();
}

void CartButton::enterEvent(QEnterEvent *)
{
    hover_ = true;
    update();
}

void CartButton::leaveEvent(QEvent *)
{
    hover_ = false;
    update();
}

void CartButton::dragEnterEvent(QDragEnterEvent *e)
{
    if (!e->mimeData()->hasFormat(kItemsMime) && !e->mimeData()->hasUrls()) return;
    e->acceptProposedAction();
    dropping_ = true;
    update();
}

void CartButton::dragLeaveEvent(QDragLeaveEvent *)
{
    dropping_ = false;
    update();
}

void CartButton::dropEvent(QDropEvent *e)
{
    dropping_ = false;
    update();
    const QMimeData *mime = e->mimeData();
    if (mime->hasFormat(kItemsMime)) {
        e->acceptProposedAction();
        emit itemsDropped(slot_, decodeIds(mime->data(kItemsMime)));
    } else if (mime->hasUrls()) {
        QStringList paths;
        for (const QUrl &u : mime->urls())
            if (u.isLocalFile()) paths << u.toLocalFile();
        if (paths.isEmpty()) return;
        e->acceptProposedAction();
        emit pathsDropped(slot_, paths);
    }
}

// ================================================================ panel

CartwallPanel::CartwallPanel(Database *db, eter::Engine *engine, QWidget *parent) : QFrame(parent), db_(db), engine_(engine)
{
    setObjectName("panel");
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(1, 1, 1, 1);
    v->setSpacing(0);

    auto *head = new QFrame;
    head->setObjectName("panelHeader");
    header_ = new QHBoxLayout(head);
    header_->setContentsMargins(10, 8, 10, 8);
    header_->setSpacing(6);
    stop_ = new QPushButton(TR("Mind leáll"));
    stop_->setFocusPolicy(Qt::NoFocus);
    stop_->setToolTip(TR("Minden szóló cart leállítása"));
    header_->addStretch(1);
    // A kiválasztott fal lejátszási módja.
    auto *modeCap = new QLabel(TR("Lejátszás:"));
    modeCap->setObjectName("small");
    header_->addWidget(modeCap);
    auto *modeBox = new QWidget;
    modeBox->setObjectName("modeSwitch");
    modeBox->setAttribute(Qt::WA_StyledBackground);
    auto *ml = new QHBoxLayout(modeBox);
    ml->setContentsMargins(2, 2, 2, 2);
    ml->setSpacing(2);
    modeMix_ = new QToolButton;
    modeMix_->setText(TR("Mix"));
    modeMix_->setObjectName("cartModeMix");
    modeMix_->setToolTip(TR("A fal gombjai egyszerre is szólhatnak"));
    modeEx_ = new QToolButton;
    modeEx_->setText(TR("Exkluzív"));
    modeEx_->setObjectName("cartModeExclusive");
    modeEx_->setToolTip(TR("Új gomb indításakor a fal éppen szóló gombja leáll (a többi fal nem)"));
    for (QToolButton *b : {modeMix_, modeEx_}) {
        b->setCheckable(true);
        b->setAutoExclusive(true);
        b->setFocusPolicy(Qt::NoFocus);
        ml->addWidget(b);
    }
    connect(modeMix_, &QToolButton::clicked, this, [this] { setExclusive(wallId_, false); });
    connect(modeEx_, &QToolButton::clicked, this, [this] { setExclusive(wallId_, true); });
    header_->addWidget(modeBox);
    header_->addSpacing(10);
    header_->addWidget(stop_);
    v->addWidget(head);

    // A falak fülei
    auto *tabRow = new QFrame;
    tabRow->setObjectName("panelHeader");
    tabs_ = new QHBoxLayout(tabRow);
    tabs_->setContentsMargins(10, 7, 10, 7);
    tabs_->setSpacing(6);
    v->addWidget(tabRow);

    auto *gridHost = new QWidget;
    grid_ = new QGridLayout(gridHost);
    grid_->setContentsMargins(10, 10, 10, 10);
    grid_->setSpacing(8);
    placed_.fill(false, kSlots);
    for (int i = 0; i < kSlots; ++i) {
        auto *b = new CartButton(i, gridHost);
        b->hide();
        buttons_ << b;
        connect(b, &CartButton::triggered, this, &CartwallPanel::trigger);
        connect(b, &CartButton::menuRequested, this, &CartwallPanel::cartMenu);
        connect(b, &CartButton::itemsDropped, this, &CartwallPanel::assignItems);
        connect(b, &CartButton::pathsDropped, this, &CartwallPanel::assignPaths);
    }
    v->addWidget(gridHost, 1);

    auto *foot = new QFrame;
    foot->setObjectName("panelFooter");
    auto *f = new QHBoxLayout(foot);
    f->setContentsMargins(10, 7, 10, 7);
    info_ = new QLabel;
    info_->setObjectName("small");
    auto *hint = new QLabel(TR("Kattintás: indítás / leállítás · jobb gomb: beállítás · húzd a gombra a hangtárból vagy a fájlkezelőből"));
    hint->setObjectName("small");
    f->addWidget(info_);
    f->addStretch(1);
    f->addWidget(hint);
    v->addWidget(foot);

    connect(stop_, &QPushButton::clicked, this, [this] { stopAll(); });
    connect(db_, &Database::itemsChanged, this, [this] { reloadCarts(); refillFollowing(); });
    // A fájlok megléte percenként is (kivett meghajtó, megszakadt hálózati mappa).
    auto *check = new QTimer(this);
    check->setInterval(60000);
    connect(check, &QTimer::timeout, this, &CartwallPanel::checkFiles);
    check->start();

    if (db_->cartwalls().isEmpty()) db_->addCartwall(TR("Cartwall 1"), QStringLiteral("#f5a524"));
    shownFor_ = currentUser();
    wallId_ = db_->setting(currentKey(), db_->setting("cartwall_current", "0")).toInt();
    reloadWalls();
    connect(&Workspaces::instance(), &Workspaces::changed, this, &CartwallPanel::userChanged);
    connect(&Access::instance(), &Access::changed, this, &CartwallPanel::userChanged);
}

QString CartwallPanel::currentUser()
{
    Workspaces &ws = Workspaces::instance();
    if (!ws.enabled()) return {};
    return Access::instance().required() ? Access::instance().userId() : ws.userId();
}

bool CartwallPanel::isAdmin()
{
    return Access::instance().required() && Access::instance().right(Access::System) == Access::Yes;
}

QString CartwallPanel::userLabel(const QString &uid)
{
    const Workspaces::Index ix = Workspaces::instance().index();
    const Workspaces::User *u = ix.user(uid);
    return u ? u->name : uid;
}

QVector<Cartwall> CartwallPanel::visibleWalls(Database *db)
{
    const QVector<Cartwall> all = db->cartwalls();
    const Workspaces::Index ix = Workspaces::instance().index();
    if (!ix.enabled) return all;                          // felhasználók nélkül minden fal látszik
    const QString who = currentUser();
    QVector<Cartwall> out, own;
    for (const Cartwall &w : all) {
        // A megszűnt felhasználó fala nem tűnhet el: közösként látszik.
        if (w.owner.isEmpty() || (!ix.users.isEmpty() && !ix.user(w.owner))) out << w;
        else if (w.owner == who) own << w;
    }
    return out + own;
}

QString CartwallPanel::currentKey() const
{
    return shownFor_.isEmpty() ? QStringLiteral("cartwall_current") : QStringLiteral("cartwall_current_%1").arg(shownFor_);
}

void CartwallPanel::userChanged()
{
    const QString who = currentUser();
    if (who != shownFor_) {
        shownFor_ = who;
        wallId_ = db_->setting(currentKey(), QString::number(wallId_)).toInt();
        reloadWalls();
        return;
    }
    QVector<int> now, had;
    for (const Cartwall &w : visibleWalls(db_)) now << w.id;
    for (const Cartwall &w : std::as_const(walls_)) had << w.id;
    if (now != had) reloadWalls();
}

void CartwallPanel::setHeaderWidget(QWidget *w)
{
    header_->insertWidget(0, w);
}

void CartwallPanel::reloadWalls()
{
    walls_ = visibleWalls(db_);
    bool found = false;
    for (const Cartwall &w : walls_) found = found || w.id == wallId_;
    if (!found) wallId_ = walls_.isEmpty() ? 0 : walls_.first().id;

    while (QLayoutItem *item = tabs_->takeAt(0)) {
        if (item->widget()) item->widget()->deleteLater();
        delete item;
    }
    wallButtons_.clear();
    bool mine = false;
    for (const Cartwall &w : std::as_const(walls_)) mine = mine || (!w.owner.isEmpty() && w.owner == shownFor_);
    int section = -1;
    for (const Cartwall &w : walls_) {
        // Ha van saját fal is, a két csoport felirattal válik el.
        const int own = !w.owner.isEmpty() && w.owner == shownFor_;
        if (mine && own != section) {
            section = own;
            auto *cap = new QLabel(own ? TR("SAJÁT") : TR("KÖZÖS"));
            cap->setStyleSheet(QStringLiteral("color: #9aa3af; font-size: 10px; font-weight: 700; letter-spacing: 1px; background: transparent;"));
            cap->setContentsMargins(own ? 10 : 0, 0, 2, 0);
            tabs_->addWidget(cap);
        }
        auto *b = new QToolButton;
        b->setText(exclusive(w.id) ? w.name + QStringLiteral("  ①") : w.name);
        b->setCheckable(true);
        b->setChecked(w.id == wallId_);
        b->setFocusPolicy(Qt::NoFocus);
        b->setContextMenuPolicy(Qt::CustomContextMenu);
        b->setToolTip(exclusive(w.id) ? TR("Exkluzív fal: egyszerre egy hang szól rajta") + QLatin1Char('\n') + TR("Jobb gomb: átnevezés, szín, törlés")
                                      : TR("Jobb gomb: átnevezés, szín, törlés"));
        const QColor c(w.color.isEmpty() ? QStringLiteral("#3a4150") : w.color);
        const QColor idle = mix(kPanel, c, 0.28);
        theme::rawCss(b);
        b->setStyleSheet(QStringLiteral(
            "QToolButton { border: 1px solid %1; border-radius: 4px; padding: 4px 14px; background: %2; color: %7; }"
            "QToolButton:hover { background: %3; }"
            "QToolButton:checked { background: %4; color: %5; font-weight: 600; border-color: %6; }")
                             .arg(mix(kPanel, c, 0.7).name(), idle.name(), mix(kPanel, c, 0.42).name(), c.name(), textOn(c).name(), c.lighter(130).name()).arg(theme::text.name()));
        connect(b, &QToolButton::clicked, this, [this, id = w.id] { selectWall(id); });
        connect(b, &QWidget::customContextMenuRequested, this, [this, b, id = w.id](const QPoint &pos) { wallMenu(id, b->mapToGlobal(pos)); });
        tabs_->addWidget(b);
        wallButtons_ << b;
    }
    auto *add = new QToolButton;
    add->setText(TR("+ Új fal"));
    add->setFocusPolicy(Qt::NoFocus);
    add->setToolTip(TR("Új cartwall létrehozása"));
    add->setStyleSheet("QToolButton { border: 1px dashed #3a4150; border-radius: 4px; padding: 4px 12px; color: #9aa3af; background: transparent; }"
                       "QToolButton:hover { color: #e8eaed; border-color: #6b7380; }");
    connect(add, &QToolButton::clicked, this, &CartwallPanel::newWall);
    tabs_->addWidget(add);
    tabs_->addStretch(1);
    reloadCarts();
    emit wallsChanged();
}

void CartwallPanel::reloadCarts()
{
    carts_.fill(Cart(), kSlots);
    for (Cart &c : carts_) c.slot = -1;
    QColor color = theme::c("#3a4150");
    cols_ = rows_ = 4;
    for (const Cartwall &w : walls_)
        if (w.id == wallId_) {
            if (!w.color.isEmpty()) color = QColor(w.color);
            cols_ = w.cols;
            rows_ = w.rows;
        }
    if (modeMix_) (exclusive(wallId_) ? modeEx_ : modeMix_)->setChecked(true);
    for (const Cart &c : db_->carts(wallId_)) {
        if (c.slot < 0 || c.slot >= kSlots) continue;
        carts_[c.slot] = c;
    }
    for (int i = 0; i < kSlots; ++i) {
        buttons_[i]->setCart(carts_[i], color);
        const int voice = voiceOf(wallId_, i);
        buttons_[i]->setPlaying(voice >= 0, voice >= 0 ? source(voice).position() * 1000 / eter::kRate - voices_[voice].inMs : 0);
    }
    layoutGrid();
    int used = 0, shown = 0, hidden = 0;
    for (int i = 0; i < kSlots; ++i) {
        if (placed_[i]) ++shown;
        if (carts_[i].slot < 0) continue;
        if (placed_[i]) ++used;
        else ++hidden;
    }
    QString text = TR("%1 / %2 gomb foglalt · %3 × %4 rács").arg(used).arg(shown).arg(cols_).arg(rows_);
    if (hidden) text += TR(" · %1 gomb nem fér el").arg(hidden);
    info_->setText(text);
    checkFiles();
}

// Háttérszálon: egy nem válaszoló hálózati mappa különben megállítaná a felületet.
void CartwallPanel::checkFiles()
{
    QVector<std::pair<int, QString>> todo;
    for (int i = 0; i < kSlots; ++i)
        if (carts_[i].slot >= 0 && !carts_[i].path.contains(QLatin1String("://"))) todo.push_back({i, carts_[i].path});
    const int gen = ++checkGeneration_;
    if (todo.isEmpty()) return;
    QPointer<CartwallPanel> self(this);
    std::thread([self, todo, gen] {
        QVector<int> missing;
        for (const auto &[slot, path] : todo)
            if (!QFileInfo::exists(path)) missing << slot;
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, todo, missing, gen] {
            if (!self || gen != self->checkGeneration_) return;
            for (const auto &[slot, path] : todo) self->buttons_[slot]->setMissing(missing.contains(slot));
        }, Qt::QueuedConnection);
    }).detach();
}

// A fal gombjai a kategória elemeivel, a megadott sorrendben; ami a rácsba nem fér, kimarad. Igaz, ha változott valami.
bool CartwallPanel::fillWall(int wallId, int categoryId, const QString &order)
{
    int cap = 0;
    for (const Cartwall &w : db_->cartwalls())
        if (w.id == wallId) cap = std::min(kSlots, w.cols * w.rows);
    if (!cap || !categoryId) return false;
    QVector<Item> items;
    for (const Item &it : db_->items())
        if (it.enabled && it.inCategory(categoryId)) items << it;
    auto key = [&](const Item &it) { return order == QLatin1String("artist") ? it.artist + QChar(1) + it.title : it.title; };
    std::stable_sort(items.begin(), items.end(), [&](const Item &a, const Item &b) {
        if (order == QLatin1String("new") && a.addedAt != b.addedAt) return a.addedAt > b.addedAt;
        return QString::localeAwareCompare(key(a), key(b)) < 0;
    });
    if (items.size() > cap) items.resize(cap);
    QVector<Cart> old(kSlots);
    for (const Cart &c : db_->carts(wallId))
        if (c.slot >= 0 && c.slot < kSlots) old[c.slot] = c;
    bool same = true;
    for (int i = 0; i < kSlots; ++i) same = same && old[i].itemId == (i < items.size() ? items[i].id : 0) && (i < items.size()) == (old[i].slot >= 0);
    if (same) return false;
    // A saját színű vagy méretű gomb kinézete a hanggal együtt költözik.
    QHash<int, Cart> look;
    for (const Cart &c : old)
        if (c.slot >= 0 && c.itemId) look.insert(c.itemId, c);
    db_->beginBatch();
    for (int i = 0; i < kSlots; ++i) {
        if (i >= items.size()) {
            if (old[i].slot >= 0) db_->clearCart(wallId, i);
            continue;
        }
        Cart c = look.value(items[i].id);
        c.slot = i;
        c.itemId = items[i].id;
        c.path = items[i].path;
        c.durationMs = items[i].durationMs;
        if (c.label == items[i].title) c.label.clear();       // üres felirat: követi a hangtár címét
        db_->setCart(wallId, c);
    }
    db_->endBatch();
    return true;
}

void CartwallPanel::fillFromCategory(int wallId, int categoryId, const QString &order, bool follow)
{
    db_->setSetting(fillSetting(wallId), follow ? QStringLiteral("%1:%2").arg(categoryId).arg(order) : QString());
    fillWall(wallId, categoryId, order);
    if (wallId == wallId_) reloadCarts();
}

void CartwallPanel::refillFollowing()
{
    if (filling_ || dialect::readOnly()) return;        // csak olvasó gépen az író gép frissíti
    filling_ = true;
    bool current = false;
    const QVector<Cartwall> all = db_->cartwalls();      // a mások falai is követik a kategóriát
    for (const Cartwall &w : all) {
        const QStringList f = db_->setting(fillSetting(w.id), QString()).split(QLatin1Char(':'));
        if (f.size() == 2 && f[0].toInt() > 0 && fillWall(w.id, f[0].toInt(), f[1]) && w.id == wallId_) current = true;
    }
    if (current) reloadCarts();
    filling_ = false;
}

// A meglévő gombok sorrendje: felirat szerint, vagy a hangtárelem kategóriája, azon belül a felirat szerint.
void CartwallPanel::sortWall(int wallId, bool byCategory)
{
    QVector<Cart> carts = db_->carts(wallId);
    QHash<int, QString> cat;
    if (byCategory)
        for (const Cart &c : std::as_const(carts))
            if (c.itemId) cat.insert(c.itemId, db_->item(c.itemId).categoryName);
    std::stable_sort(carts.begin(), carts.end(), [&](const Cart &a, const Cart &b) {
        if (byCategory) {
            const QString ca = cat.value(a.itemId), cb = cat.value(b.itemId);
            if (ca.isEmpty() != cb.isEmpty()) return cb.isEmpty();        // a hangtáron kívüli fájlok a végén
            if (const int d = QString::localeAwareCompare(ca, cb)) return d < 0;
        }
        return QString::localeAwareCompare(a.label, b.label) < 0;
    });
    // A szóló gomb helye változhat: a megszólalás helye is vele megy.
    QHash<int, int> moved;
    db_->beginBatch();
    for (const Cart &c : std::as_const(carts)) db_->clearCart(wallId, c.slot);
    for (int i = 0; i < carts.size(); ++i) {
        moved.insert(carts[i].slot, i);
        Cart c = carts[i];
        c.slot = i;
        if (c.itemId && c.label == db_->item(c.itemId).title) c.label.clear();
        db_->setCart(wallId, c);
    }
    db_->endBatch();
    for (Voice &v : voices_)
        if (v.wallId == wallId) v.slot = moved.value(v.slot, v.slot);
    reloadCarts();
}

void CartwallPanel::fillDialog(int wallId)
{
    QDialog dlg(window());
    dlg.setWindowTitle(TR("Feltöltés kategóriából"));
    auto *form = new QFormLayout(&dlg);
    auto *cat = new QComboBox;
    const auto items = db_->items();
    for (const Category &c : db_->itemCategories()) {
        int n = 0;
        for (const Item &it : items) n += it.enabled && it.inCategory(c.id);
        cat->addItem(swatchIcon(QColor(c.color)), QStringLiteral("%1 (%2)").arg(c.name).arg(n), c.id);
    }
    auto *order = new QComboBox;
    order->addItem(TR("cím szerint"), QStringLiteral("title"));
    order->addItem(TR("előadó szerint"), QStringLiteral("artist"));
    order->addItem(TR("a legújabb elöl"), QStringLiteral("new"));
    auto *follow = new QCheckBox(TR("A fal kövesse a kategóriát"));
    follow->setToolTip(TR("Ami bekerül a kategóriába, magától megjelenik a falon, ami kikerül, lekerül róla."));
    const QStringList cur = db_->setting(fillSetting(wallId), QString()).split(QLatin1Char(':'));
    if (cur.size() == 2) {
        cat->setCurrentIndex(std::max(0, cat->findData(cur[0].toInt())));
        order->setCurrentIndex(std::max(0, order->findData(cur[1])));
        follow->setChecked(true);
    }
    form->addRow(TR("Kategória"), cat);
    form->addRow(TR("Sorrend"), order);
    form->addRow(follow);
    auto *note = new QLabel(TR("A fal mostani gombjai lecserélődnek (a hangfájlok és a hangtár elemei megmaradnak). Annyi elem kerül fel, "
                               "amennyi a rácsba fér."));
    note->setObjectName("small");
    note->setWordWrap(true);
    form->addRow(note);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(bb);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() == QDialog::Accepted && cat->currentIndex() >= 0)
        fillFromCategory(wallId, cat->currentData().toInt(), order->currentData().toString(), follow->isChecked());
}

// A gombok elhelyezése olvasási sorrendben a szabad helyekre; a nagyobb gomb annyi helyet foglal, amennyi szabad
// (a rács szélén vagy egy foglalt helynél kisebb lesz). Ami már nem fér el, rejtve marad (a gombja megmarad).
// A gombok helye a rácsban: sorban kitöltve, a dupla széles / magas gomb ha elfér; ami nem fér el, nem látszik.
QVector<CartwallPanel::Place> CartwallPanel::placement(const QVector<Cart> &cartsBySlot, int cols, int rows)
{
    QVector<Place> out(kSlots);
    cols = std::clamp(cols, 1, int(kMaxColumns));
    rows = std::clamp(rows, 1, int(kMaxRows));
    QVector<bool> used(cols * rows, false);
    auto free = [&](int r, int c) { return r < rows && c < cols && !used[r * cols + c]; };
    int cursor = 0;
    for (int i = 0; i < kSlots; ++i) {
        while (cursor < used.size() && used[cursor]) ++cursor;
        if (cursor >= used.size()) break;
        const int r = cursor / cols, c = cursor % cols;
        const bool has = i < cartsBySlot.size() && cartsBySlot[i].slot >= 0;
        int w = has ? cartsBySlot[i].spanW : 1, h = has ? cartsBySlot[i].spanH : 1;
        if (w > 1 && !free(r, c + 1)) w = 1;
        if (h > 1 && !(free(r + 1, c) && (w == 1 || free(r + 1, c + 1)))) h = 1;
        for (int dy = 0; dy < h; ++dy)
            for (int dx = 0; dx < w; ++dx) used[(r + dy) * cols + c + dx] = true;
        out[i] = {true, r, c, w, h};
    }
    return out;
}

void CartwallPanel::layoutGrid()
{
    while (grid_->count() > 0) delete grid_->takeAt(0);
    for (int c = 0; c < kMaxColumns; ++c) grid_->setColumnStretch(c, c < cols_ ? 1 : 0);
    for (int r = 0; r < kMaxRows; ++r) grid_->setRowStretch(r, r < rows_ ? 1 : 0);
    const QVector<Place> pl = placement(carts_, cols_, rows_);
    for (int i = 0; i < kSlots; ++i) {
        placed_[i] = pl[i].placed;
        if (!pl[i].placed) {
            buttons_[i]->hide();
            continue;
        }
        grid_->addWidget(buttons_[i], pl[i].row, pl[i].col, pl[i].h, pl[i].w);
        buttons_[i]->show();
    }
    grid_->activate();
}

void CartwallPanel::setWallGrid(int wallId, int cols, int rows)
{
    db_->setCartwallGrid(wallId, cols, rows);
    reloadWalls();
}

void CartwallPanel::setCartColor(int slot, const QString &color)
{
    if (slot < 0 || slot >= kSlots || carts_[slot].slot < 0) return;
    Cart c = carts_[slot];
    c.color = color;
    db_->setCart(wallId_, c);
    reloadCarts();
}

void CartwallPanel::setCartSpan(int slot, int w, int h)
{
    if (slot < 0 || slot >= kSlots || carts_[slot].slot < 0) return;
    Cart c = carts_[slot];
    c.spanW = std::clamp(w, 1, 2);
    c.spanH = std::clamp(h, 1, 2);
    db_->setCart(wallId_, c);
    reloadCarts();
}

void CartwallPanel::gridDialog(int wallId)
{
    int cols = 4, rows = 4;
    for (const Cartwall &w : walls_)
        if (w.id == wallId) { cols = w.cols; rows = w.rows; }
    QDialog dlg(window());
    dlg.setWindowTitle(TR("A cartwall rácsa"));
    auto *form = new QFormLayout(&dlg);
    auto *c = new QSpinBox;
    c->setRange(1, kMaxColumns);
    c->setValue(cols);
    auto *r = new QSpinBox;
    r->setRange(1, kMaxRows);
    r->setValue(rows);
    form->addRow(TR("Oszlopok:"), c);
    form->addRow(TR("Sorok:"), r);
    auto *note = new QLabel(TR("Kisebb rácsnál a gombok nagyobbak. A gombok sorrendje megmarad; ami nem fér el, rejtve marad, "
                               "és nagyobb rácsnál újra látszik."));
    note->setWordWrap(true);
    note->setObjectName("small");
    form->addRow(note);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(bb);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() == QDialog::Accepted) setWallGrid(wallId, c->value(), r->value());
}

void CartwallPanel::selectWall(int wallId)
{
    wallId_ = wallId;
    db_->setSetting(currentKey(), QString::number(wallId));
    for (int i = 0; i < wallButtons_.size() && i < walls_.size(); ++i) wallButtons_[i]->setChecked(walls_[i].id == wallId);
    reloadCarts();
}

int CartwallPanel::addWall(const QString &name, const QString &color, const QString &owner)
{
    const int id = db_->addCartwall(name, color, owner);
    if (id) {
        wallId_ = id;
        db_->setSetting(currentKey(), QString::number(id));
    }
    reloadWalls();
    return id;
}

bool CartwallPanel::exclusive(int wallId) const
{
    return db_->setting(QStringLiteral("cartwall_mode_%1").arg(wallId), QString()) == QLatin1String("exclusive");
}

void CartwallPanel::setExclusive(int wallId, bool on)
{
    if (wallId <= 0 || exclusive(wallId) == on) return;
    db_->setSetting(QStringLiteral("cartwall_mode_%1").arg(wallId), on ? QStringLiteral("exclusive") : QString());
    reloadWalls();
    emit message(on ? TR("A fal lejátszási módja: Exkluzív.") : TR("A fal lejátszási módja: Mix."));
}

void CartwallPanel::copyWall(int fromId, int toId)
{
    db_->setSetting(QStringLiteral("cartwall_mode_%1").arg(toId), exclusive(fromId) ? QStringLiteral("exclusive") : QString());
    for (const Cartwall &w : db_->cartwalls())
        if (w.id == fromId) db_->setCartwallGrid(toId, w.cols, w.rows);
    const QVector<Cart> carts = db_->carts(fromId);
    db_->beginBatch();
    for (Cart c : carts) {
        if (c.itemId && c.label == db_->item(c.itemId).title) c.label.clear();   // üres felirat: követi a hangtár címét
        db_->setCart(toId, c);
    }
    db_->endBatch();
    reloadWalls();
}

void CartwallPanel::setWallOwner(int wallId, const QString &owner)
{
    db_->setCartwallOwner(wallId, owner);
    reloadWalls();
}

void CartwallPanel::setWallColor(int wallId, const QString &color)
{
    for (const Cartwall &w : walls_)
        if (w.id == wallId) db_->updateCartwall(wallId, w.name, color);
    reloadWalls();
}

void CartwallPanel::newWall()
{
    const QString who = currentUser();
    QDialog dlg(window());
    dlg.setWindowTitle(TR("Új cartwall"));
    auto *form = new QFormLayout(&dlg);
    auto *edit = new QLineEdit(TR("Cartwall %1").arg(walls_.size() + 1));
    edit->setMinimumWidth(280);
    edit->selectAll();
    form->addRow(TR("A fal neve:"), edit);
    QRadioButton *own = nullptr;
    if (!who.isEmpty()) {
        own = new QRadioButton(TR("Csak én látom (%1)").arg(userLabel(who)));
        auto *shared = new QRadioButton(TR("Mindenki látja (közös)"));
        own->setChecked(true);
        form->addRow(own);
        form->addRow(shared);
    }
    auto *copy = new QCheckBox(TR("Másolat a mostani falról"));
    copy->setEnabled(wallId_ > 0);
    form->addRow(copy);
    auto *mode = new QComboBox;
    mode->setObjectName("newWallMode");
    mode->addItem(TR("Mix: több hang szólhat egyszerre"));
    mode->addItem(TR("Exkluzív: az új hang leállítja az előzőt"));
    form->addRow(TR("Lejátszás:"), mode);
    // Másolatnál a forrás fal módja az alap.
    connect(copy, &QCheckBox::toggled, mode, [this, mode](bool on) { mode->setCurrentIndex(on && exclusive(wallId_) ? 1 : 0); });
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    form->addRow(bb);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (dlg.exec() != QDialog::Accepted) return;
    const QString name = edit->text().trimmed();
    if (name.isEmpty()) return;
    // Új falnak olyan szín jut, amilyen még nincs.
    const auto palette = paletteColors();
    QString color = palette.value(2).second;
    for (int i = 1; i < palette.size(); ++i) {
        bool taken = false;
        for (const Cartwall &w : walls_) taken = taken || w.color.compare(palette[i].second, Qt::CaseInsensitive) == 0;
        if (!taken) { color = palette[i].second; break; }
    }
    const int from = wallId_;
    const int id = addWall(name, color, own && own->isChecked() ? who : QString());
    if (id && copy->isChecked()) copyWall(from, id);
    if (id) setExclusive(id, mode->currentIndex() == 1);
    emit message(TR("Új cartwall: %1. A színe a fülén jobb gombbal állítható.").arg(name));
}

void CartwallPanel::renameWall(int wallId)
{
    for (const Cartwall &w : walls_) {
        if (w.id != wallId) continue;
        bool ok = false;
        const QString name = QInputDialog::getText(window(), TR("Cartwall átnevezése"), TR("A fal neve:"),
                                                   QLineEdit::Normal, w.name, &ok).trimmed();
        if (!ok || name.isEmpty()) return;
        db_->updateCartwall(wallId, name, w.color);
        reloadWalls();
        return;
    }
}

void CartwallPanel::wallMenu(int wallId, const QPoint &globalPos)
{
    QMenu menu(this);
    menu.addAction(TR("Átnevezés…"), this, [this, wallId] { renameWall(wallId); });
    QMenu *play = menu.addMenu(TR("Lejátszás"));
    for (bool ex : {false, true}) {
        QAction *a = play->addAction(ex ? TR("Exkluzív: az új hang leállítja az előzőt") : TR("Mix: több hang szólhat egyszerre"), this,
                                     [this, wallId, ex] { setExclusive(wallId, ex); });
        a->setCheckable(true);
        a->setChecked(exclusive(wallId) == ex);
    }
    QMenu *colors = menu.addMenu(TR("Szín"));
    QString current;
    for (const Cartwall &w : walls_)
        if (w.id == wallId) current = w.color;
    bool builtIn = false;
    for (const auto &c : paletteColors()) {
        QAction *a = colors->addAction(swatchIcon(QColor(c.second)), c.first, this, [this, wallId, hex = c.second] { setWallColor(wallId, hex); });
        a->setCheckable(true);
        a->setChecked(current.compare(c.second, Qt::CaseInsensitive) == 0);
        builtIn = builtIn || a->isChecked();
    }
    colors->addSeparator();
    if (!builtIn && QColor(current).isValid()) {
        QAction *a = colors->addAction(swatchIcon(QColor(current)), TR("Egyéni (%1)").arg(QColor(current).name()));
        a->setCheckable(true);
        a->setChecked(true);
    }
    colors->addAction(TR("Egyéni szín…"), this, [this, wallId, current] {
        const QColor c = pickCustomColor(window(), QColor(current), TR("Egyéni szín"));
        if (c.isValid()) setWallColor(wallId, c.name());
    });
    QMenu *gridMenu = menu.addMenu(TR("Rácsméret (gombméret)"));
    int curCols = 4, curRows = 4;
    for (const Cartwall &w : walls_)
        if (w.id == wallId) { curCols = w.cols; curRows = w.rows; }
    static const int presets[][2] = {{2, 2}, {3, 3}, {4, 3}, {4, 4}, {5, 4}, {6, 4}, {6, 5}, {6, 6}, {8, 6}, {8, 8}};
    bool presetHit = false;
    for (const auto &pr : presets) {
        QAction *a = gridMenu->addAction(TR("%1 × %2 (%3 gomb)").arg(pr[0]).arg(pr[1]).arg(pr[0] * pr[1]), this,
                                         [this, wallId, c = pr[0], r = pr[1]] { setWallGrid(wallId, c, r); });
        a->setCheckable(true);
        a->setChecked(pr[0] == curCols && pr[1] == curRows);
        presetHit = presetHit || a->isChecked();
    }
    gridMenu->addSeparator();
    QAction *custom = gridMenu->addAction(presetHit ? TR("Egyéni…") : TR("Egyéni (%1 × %2)…").arg(curCols).arg(curRows), this,
                                          [this, wallId] { gridDialog(wallId); });
    custom->setCheckable(!presetHit);
    custom->setChecked(!presetHit);
    menu.addAction(TR("Feltöltés kategóriából…"), this, [this, wallId] { fillDialog(wallId); });
    if (!db_->setting(fillSetting(wallId), QString()).isEmpty())
        menu.addAction(TR("Ne kövesse tovább a kategóriát"), this, [this, wallId] { db_->setSetting(fillSetting(wallId), QString()); });
    else {
        QMenu *sort = menu.addMenu(TR("Gombok rendezése"));
        sort->addAction(TR("felirat szerint"), this, [this, wallId] { sortWall(wallId, false); });
        sort->addAction(TR("kategória szerint"), this, [this, wallId] { sortWall(wallId, true); });
    }
    // Ki látja a falat; a rendszergazda másnak is átadhatja, és a mások falait is eléri.
    const QVector<Cartwall> all = db_->cartwalls();
    QString owner;
    int shared = 0;
    for (const Cartwall &w : all) {
        if (w.id == wallId) owner = w.owner;
        shared += w.owner.isEmpty();
    }
    const bool lastShared = owner.isEmpty() && shared <= 1;      // egy közös falnak maradnia kell
    const Workspaces::Index ix = Workspaces::instance().index();
    const QString who = currentUser();
    const bool admin = isAdmin();
    if (ix.enabled && (!who.isEmpty() || admin)) {
        QMenu *see = menu.addMenu(TR("Ki látja"));
        auto add = [&](const QString &text, const QString &uid, bool may) {
            QAction *a = see->addAction(text, this, [this, wallId, uid] { setWallOwner(wallId, uid); });
            a->setCheckable(true);
            a->setChecked(owner == uid);
            a->setEnabled(owner == uid || (may && !(lastShared && !uid.isEmpty())));
        };
        // Közös falat bejelentkezéshez kötött gépen csak rendszergazda tehet sajáttá.
        const bool mayTake = admin || !Access::instance().required() || owner == who;
        add(TR("Mindenki (közös)"), QString(), admin || owner == who);
        if (!who.isEmpty()) add(TR("Csak én (%1)").arg(userLabel(who)), who, mayTake);
        if (admin)
            for (const Workspaces::User &u : ix.users)
                if (u.id != who) add(TR("Csak %1").arg(u.name), u.id, true);
    }
    if (ix.enabled && admin) {
        QMenu *others = menu.addMenu(TR("Mások falai"));
        for (const Cartwall &w : all) {
            if (w.owner.isEmpty() || w.owner == who || !ix.user(w.owner)) continue;
            QMenu *one = others->addMenu(QStringLiteral("%1 · %2").arg(w.name, userLabel(w.owner)));
            one->addAction(TR("Legyen közös"), this, [this, id = w.id] { setWallOwner(id, {}); });
            if (!who.isEmpty()) one->addAction(TR("Legyen az enyém"), this, [this, id = w.id, who] { setWallOwner(id, who); });
        }
        others->setEnabled(!others->isEmpty());
    }
    menu.addSeparator();
    QAction *del = menu.addAction(TR("Fal törlése…"), this, [this, wallId] {
        QString name;
        for (const Cartwall &w : walls_)
            if (w.id == wallId) name = w.name;
        if (QMessageBox::question(window(), TR("Cartwall törlése"),
                                  TR("Törlöd ezt a cartwallt a gombjaival együtt?\n\n%1\n\nA hangfájlok és a hangtár elemei megmaradnak.").arg(name),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
            return;
        for (int v = 0; v < eter::Engine::kCartVoices; ++v)
            if (voices_[v].wallId == wallId) source(v).fadeOutAndStop(150);
        db_->deleteCartwall(wallId);
        db_->setSetting(fillSetting(wallId), QString());
        reloadWalls();
    });
    del->setEnabled(walls_.size() > 1 && !lastShared);
    menu.exec(globalPos);
}

void CartwallPanel::cartMenu(int slot, const QPoint &globalPos)
{
    if (slot < 0 || slot >= kSlots) return;
    const bool empty = carts_[slot].slot < 0;
    QMenu menu(this);
    menu.addAction(TR("Hang a hangtárból…"), this, [this, slot] { pickFromLibrary(slot); });
    menu.addAction(TR("Hangfájl tallózása…"), this, [this, slot] { browse(slot); });
    if (!empty) {
        menu.addSeparator();
        menu.addAction(TR("Felirat…"), this, [this, slot] {
            bool ok = false;
            const QString label = QInputDialog::getText(window(), TR("A gomb felirata"), TR("Felirat:"), QLineEdit::Normal,
                                                        carts_[slot].label, &ok).trimmed();
            if (!ok) return;
            Cart c = carts_[slot];
            c.label = label;                    // üresen hagyva: a hangtárelem címe
            if (label.isEmpty() && !c.itemId) c.label = QFileInfo(c.path).completeBaseName();
            db_->setCart(wallId_, c);
            reloadCarts();
        });
        QMenu *colors = menu.addMenu(TR("A gomb színe"));
        const QString current = carts_[slot].color;
        QAction *wallColor = colors->addAction(TR("A fal színe"), this, [this, slot] { setCartColor(slot, QString()); });
        wallColor->setCheckable(true);
        wallColor->setChecked(current.isEmpty());
        colors->addSeparator();
        bool builtIn = current.isEmpty();
        for (const auto &c : paletteColors()) {
            QAction *a = colors->addAction(swatchIcon(QColor(c.second)), c.first, this, [this, slot, hex = c.second] { setCartColor(slot, hex); });
            a->setCheckable(true);
            a->setChecked(current.compare(c.second, Qt::CaseInsensitive) == 0);
            builtIn = builtIn || a->isChecked();
        }
        colors->addSeparator();
        if (!builtIn && QColor(current).isValid()) {
            QAction *a = colors->addAction(swatchIcon(QColor(current)), TR("Egyéni (%1)").arg(QColor(current).name()));
            a->setCheckable(true);
            a->setChecked(true);
        }
        colors->addAction(TR("Egyéni szín…"), this, [this, slot, current] {
            const QColor c = pickCustomColor(window(), QColor(current), TR("Egyéni szín"));
            if (c.isValid()) setCartColor(slot, c.name());
        });
        QMenu *sizes = menu.addMenu(TR("A gomb mérete"));
        const struct { const char *name; int w, h; } kSizes[] = {
            {QT_TRANSLATE_NOOP("", "Normál (1 × 1)"), 1, 1},
            {QT_TRANSLATE_NOOP("", "Széles (2 × 1)"), 2, 1},
            {QT_TRANSLATE_NOOP("", "Magas (1 × 2)"), 1, 2},
            {QT_TRANSLATE_NOOP("", "Nagy (2 × 2)"), 2, 2},
        };
        for (const auto &s : kSizes) {
            QAction *a = sizes->addAction(TR(s.name), this, [this, slot, w = s.w, h = s.h] { setCartSpan(slot, w, h); });
            a->setCheckable(true);
            a->setChecked(carts_[slot].spanW == s.w && carts_[slot].spanH == s.h);
        }
        {
            QAction *loop = menu.addAction(TR("Ismétlés, amíg le nem állítják"), this, [this, slot] { setCartLoop(slot, !carts_[slot].loop); });
            loop->setCheckable(true);
            loop->setChecked(carts_[slot].loop);
            loop->setEnabled(!carts_[slot].path.contains(QLatin1String("://")));
        }
        menu.addAction(TR("Gomb ürítése"), this, [this, slot] {
            const int voice = voiceOf(wallId_, slot);
            if (voice >= 0) source(voice).fadeOutAndStop(150);
            db_->clearCart(wallId_, slot);
            reloadCarts();
        });
    }
    menu.exec(globalPos);
}

void CartwallPanel::setCartLoop(int slot, bool on)
{
    if (slot < 0 || slot >= kSlots || carts_[slot].slot < 0) return;
    Cart c = carts_[slot];
    c.loop = on;
    if (c.itemId) {                              // a hangtár címét és hosszát a gomb továbbra is követi
        const Item it = db_->item(c.itemId);
        if (c.label == it.title) c.label.clear();
        c.durationMs = it.durationMs;
    }
    db_->setCart(wallId_, c);
    reloadCarts();
    if (voiceOf(wallId_, slot) >= 0) emit message(TR("A következő indítástól érvényes."));
}

void CartwallPanel::pickFromLibrary(int slot)
{
    if (dialog_) dialog_->close();
    auto *dlg = new ItemPickerDialog(db_, window(), QStringLiteral("picker_category_cart"));
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dialog_ = dlg;
    const int wall = wallId_;
    connect(dlg, &ItemPickerDialog::picked, this, [this, slot, wall](int itemId) {
        if (wall != wallId_) selectWall(wall);
        assignItems(slot, {itemId});
    });
    dlg->setModal(false);
    dlg->show();
    dlg->raise();
    dlg->activateWindow();
}

void CartwallPanel::browse(int slot)
{
    if (dialog_) dialog_->close();
    auto *dlg = new QFileDialog(window(), TR("Hangfájl a cartwallra"), QSettings().value("ui/lastDir").toString(),
                                TR("Hangfájlok (*.%1);;Minden fájl (*)").arg(audioExtensions().join(" *.")));
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setFileMode(QFileDialog::ExistingFiles);
    dialog_ = dlg;
    const int wall = wallId_;
    connect(dlg, &QFileDialog::filesSelected, this, [this, slot, wall](const QStringList &files) {
        if (files.isEmpty()) return;
        QSettings().setValue("ui/lastDir", QFileInfo(files.first()).absolutePath());
        if (wall != wallId_) selectWall(wall);
        assignPaths(slot, files);
    });
    dlg->setModal(false);
    dlg->show();
    dlg->raise();
    dlg->activateWindow();
}

void CartwallPanel::assignItems(int slot, const QVector<int> &itemIds)
{
    QVector<Cart> list;
    for (int id : itemIds) {
        const Item it = db_->item(id);
        if (!it.id) continue;
        Cart c;
        c.itemId = it.id;
        c.path = it.path;
        c.durationMs = it.durationMs;
        list << c;                              // a felirat üres marad: a hangtárelem címe látszik
    }
    assign(slot, list);
}

void CartwallPanel::assignPaths(int slot, const QStringList &paths)
{
    QVector<Cart> list;
    int failed = 0;
    for (const QString &path : paths) {
        if (QFileInfo(path).isDir()) continue;
        // Ha a fájl már a hangtárban van, arra hivatkozunk.
        if (const int id = db_->itemIdByPath(path)) {
            const Item it = db_->item(id);
            Cart c;
            c.itemId = id;
            c.path = it.path;
            c.durationMs = it.durationMs;
            list << c;
            continue;
        }
        eter::Decoder dec;
        std::string err;
        if (!dec.open(path.toStdString(), &err)) {
            ++failed;
            continue;
        }
        Cart c;
        c.path = QFileInfo(path).absoluteFilePath();
        c.label = QString::fromStdString(dec.title()).trimmed();
        if (c.label.isEmpty()) c.label = QFileInfo(path).completeBaseName();
        c.durationMs = dec.durationFrames() * 1000 / eter::kRate;
        list << c;
    }
    if (failed) emit message(TR("%1 fájl nem hangfájl vagy nem olvasható, kimaradt.").arg(failed));
    assign(slot, list);
}

// Az első elem a megadott gombra kerül (felülírja), a többi az utána következő üres helyekre.
void CartwallPanel::assign(int slot, const QVector<Cart> &list)
{
    if (list.isEmpty() || slot < 0 || slot >= kSlots || !wallId_) return;
    int placed = 0, at = slot;
    for (int i = 0; i < list.size(); ++i) {
        if (i > 0) {
            ++at;
            while (at < kSlots && placed_[at] && carts_[at].slot >= 0) ++at;
        }
        if (at >= kSlots || !placed_[at]) break;
        const int voice = voiceOf(wallId_, at);
        if (voice >= 0) source(voice).fadeOutAndStop(150);
        Cart c = list[i];
        if (carts_[at].slot >= 0) {             // a gomb kinézete (szín, méret) megmarad, csak a hang cserélődik
            c.color = carts_[at].color;
            c.spanW = carts_[at].spanW;
            c.spanH = carts_[at].spanH;
        }
        c.slot = at;
        db_->setCart(wallId_, c);
        carts_[at] = c;
        ++placed;
    }
    reloadCarts();
    if (placed < list.size())
        emit message(TR("%1 elem felkerült a falra, %2 nem fért el.").arg(placed).arg(list.size() - placed));
}

int CartwallPanel::voiceOf(int wallId, int slot) const
{
    for (int v = 0; v < eter::Engine::kCartVoices; ++v)
        if (voices_[v].wallId == wallId && voices_[v].slot == slot) return v;
    return -1;
}

void CartwallPanel::trigger(int slot)
{
    if (slot < 0 || slot >= kSlots) return;
    if (!placed_[slot]) {
        emit message(TR("A %1. gomb nem fér el a rácsban (nagyobb rács kell, vagy kisebb gombok).").arg(slot + 1));
        return;
    }
    Cart &cart = carts_[slot];
    if (cart.slot < 0) {
        cartMenu(slot, buttons_[slot]->mapToGlobal(QPoint(12, buttons_[slot]->height() / 2)));
        return;
    }
    const int playing = voiceOf(wallId_, slot);
    if (playing >= 0) {
        source(playing).fadeOutAndStop(120);    // rövid lecsengés, hogy ne kattanjon
        voices_[playing] = Voice();
        buttons_[slot]->setPlaying(false, 0);
        return;
    }
    int voice = -1;
    for (int v = 0; v < eter::Engine::kCartVoices; ++v)
        if (voices_[v].wallId < 0 && !source(v).playing()) { voice = v; break; }
    // Exkluzív falon, ha minden hang foglalt, a fal szóló hangjának a helyére indul (ha a fájl megvan).
    const bool solo = exclusive(wallId_);
    if (voice < 0 && solo && QFileInfo::exists(cart.path)) {
        for (int v = 0; v < eter::Engine::kCartVoices && voice < 0; ++v)
            if (voices_[v].wallId == wallId_) {
                source(v).stop();
                buttons_[voices_[v].slot]->setPlaying(false, 0);
                voices_[v] = Voice();
                voice = v;
            }
    }
    if (voice < 0) {
        emit message(TR("Egyszerre legfeljebb %1 cart szólhat.").arg(eter::Engine::kCartVoices));
        return;
    }
    // Rotáló szám: most dől el, melyik változat szól.
    if (cart.itemId && cart.cartNo > 0 && cartrot::any(db_)) {
        QSet<int> gone;
        for (const Item &it : db_->itemVersions(cart.cartNo))
            if (it.hasAudioFile() && !QFileInfo::exists(it.path)) gone.insert(it.id);
        cartrot::Rotations rot(db_, gone);
        if (const cartrot::Cart *c = rot.cart(cart.cartNo); c && c->set.on()) {
            const Item it = rot.next(cart.cartNo, eter::now());
            if (!it.id) {
                emit message(TR("A(z) %1 számnak most nincs érvényes változata.").arg(cartno::format(cart.cartNo, 0)));
                return;
            }
            rot.commit(db_, cart.cartNo);
            if (it.cartNo != cart.cartNo) rot.commit(db_, it.cartNo);
            cart.path = it.path;
            cart.cueInMs = it.cueInMs;
            cart.cueOutMs = it.cueOutMs;
            cart.durationMs = it.airMs();
            if (it.cartNo == cart.cartNo) cart.version = it.version;
            const auto wall = std::find_if(walls_.cbegin(), walls_.cend(), [this](const Cartwall &w) { return w.id == wallId_; });
            buttons_[slot]->setCart(cart, wall == walls_.cend() ? QColor() : QColor(wall->color));
        }
    }
    std::string err;
    auto &src = source(voice);
    src.takeFinished();
    if (!src.load(cart.path.toStdString(), &err)) {
        emit message(TR("Nem játszható le: %1 – %2").arg(cart.label, QString::fromStdString(err)));
        return;
    }
    // A hangtárelem kezdő- és végpontja (Cue In, Cue Out) itt is érvényes.
    if (cart.cueInMs > 0) src.seek(cart.cueInMs * eter::kRate / 1000);
    src.setEnd(cart.cueOutMs * eter::kRate / 1000);
    if (cart.loop && !src.setLoop(cart.cueInMs * eter::kRate / 1000)) emit message(TR("Ez a hang túl rövid az ismétléshez, egyszer szól: %1").arg(cart.label));
    // Csak akkor áll le az előző, ha az új tényleg indulni tud.
    if (solo)
        for (int v = 0; v < eter::Engine::kCartVoices; ++v) {
            if (v == voice || voices_[v].wallId != wallId_) continue;
            source(v).fadeOutAndStop(100);
            buttons_[voices_[v].slot]->setPlaying(false, 0);
            voices_[v] = Voice();
        }
    src.play();
    voices_[voice] = {wallId_, slot, cart.cueInMs};
    buttons_[slot]->setPlaying(true, 0);
    emit started(slot, cart.label);
}

void CartwallPanel::stopAll(int fadeMs)
{
    for (int v = 0; v < eter::Engine::kCartVoices; ++v) {
        if (voices_[v].wallId < 0) continue;
        source(v).fadeOutAndStop(fadeMs);
        voices_[v] = Voice();
    }
    for (CartButton *b : buttons_) b->setPlaying(false, 0);
}

QVector<CartwallPanel::Sounding> CartwallPanel::sounding() const
{
    QVector<Sounding> out;
    for (int v = 0; v < eter::Engine::kCartVoices; ++v)
        if (voices_[v].wallId >= 0) {
            auto &src = const_cast<CartwallPanel *>(this)->source(v);
            out.push_back({voices_[v].wallId, voices_[v].slot, std::max<qint64>(0, src.playEnd() - src.position()) * 1000 / eter::kRate, src.looping()});
        }
    return out;
}

bool CartwallPanel::anyPlaying() const
{
    for (const Voice &v : voices_)
        if (v.wallId >= 0) return true;
    return false;
}

void CartwallPanel::tick(float *peakL, float *peakR)
{
    bool any = false;
    for (int v = 0; v < eter::Engine::kCartVoices; ++v) {
        auto &src = source(v);
        float l = 0.f, r = 0.f;
        src.takePeaks(l, r);
        if (peakL) *peakL = std::max(*peakL, l);
        if (peakR) *peakR = std::max(*peakR, r);
        Voice &voice = voices_[v];
        if (voice.wallId < 0) continue;
        if (src.takeFinished() || !src.playing()) {
            if (voice.wallId == wallId_ && voice.slot >= 0 && voice.slot < kSlots) buttons_[voice.slot]->setPlaying(false, 0);
            voice = Voice();
            continue;
        }
        any = true;
        if (voice.wallId == wallId_ && voice.slot >= 0 && voice.slot < kSlots)
            buttons_[voice.slot]->setPlaying(true, src.position() * 1000 / eter::kRate - voice.inMs);
    }
    stop_->setEnabled(any);
}

QString CartwallPanel::debugState() const
{
    QStringList parts;
    for (const Cartwall &w : walls_) parts << QStringLiteral("%1%2[%3]").arg(w.id == wallId_ ? "*" : "", w.name, w.color);
    for (int i = 0; i < kSlots; ++i) {
        if (carts_[i].slot < 0) continue;
        QString extra;
        if (!carts_[i].color.isEmpty()) extra += QLatin1Char('{') + carts_[i].color + QLatin1Char('}');
        if (carts_[i].spanW > 1 || carts_[i].spanH > 1) extra += QStringLiteral("<%1x%2>").arg(carts_[i].spanW).arg(carts_[i].spanH);
        if (!placed_[i]) extra += QStringLiteral("!rejtve");
        parts << QStringLiteral("%1:%2%3%4(%5)").arg(i + 1).arg(carts_[i].label, carts_[i].itemId ? "" : "~", extra)
                     .arg(buttons_[i]->playing() ? "szól" : "áll");
    }
    return parts.join("  ");
}
