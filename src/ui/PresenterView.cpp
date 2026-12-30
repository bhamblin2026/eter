#include "ui/Access.h"
#include "PresenterView.h"
#include "Shortcuts.h"

#include "CartwallPanel.h"
#include "MainWindow.h"
#include "Theme.h"
#include "db/Database.h"
#include "i18n.h"

#include "core/Secrets.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QTimer>
#include <QStyle>
#include <QToolButton>
#include <QLinearGradient>
#include <QVBoxLayout>

// A folyamatjelző: a lejátszott rész a lejátszó színével, a mix pont a következő lejátszó színével.
class PresenterBar : public QWidget {
public:
    using QWidget::QWidget;
    double pos = 0, mix = -1;
    int warn = 0;
    QColor color, mixColor;
    QSize sizeHint() const override { return {200, 28}; }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        // Mint a főablak hullámformája: sötét sáv, a lejátszott rész kék átmenettel, a mix pont jelével.
        const QRectF r = QRectF(rect()).adjusted(0, 2, 0, -2);
        p.setPen(Qt::NoPen);
        p.setBrush(theme::c("#0b0c0f"));
        p.drawRoundedRect(r, 6, 6);
        const double w = r.width() * std::clamp(pos, 0.0, 1.0);
        if (w > 0.5) {
            QLinearGradient g(r.topLeft(), QPointF(r.left() + std::max(1.0, w), r.top()));
            const QColor own = warn == 2 ? theme::endWarn().color : theme::customProgress() ? theme::progressColor(0) : QColor();
            g.setColorAt(0, own.isValid() ? own.darker(150) : theme::c("#3a6f8f"));
            g.setColorAt(1, own.isValid() ? own : theme::c("#8fe0ff"));
            p.setBrush(g);
            p.drawRoundedRect(QRectF(r.left(), r.top(), std::max(12.0, w), r.height()), 6, 6);
            p.fillRect(QRectF(r.left() + w - 1, r.top(), 2, r.height()), theme::c("#ffffff"));
        }
        if (mix >= 0 && mix <= 1) p.fillRect(QRectF(r.left() + r.width() * mix - 1.5, 0, 3, height()), mixColor);
    }
};

namespace {

QString mmss(qint64 ms)
{
    const qint64 s = std::max<qint64>(0, (ms + 999) / 1000);
    return s >= 3600 ? QStringLiteral("%1:%2:%3").arg(s / 3600).arg(s / 60 % 60, 2, 10, QLatin1Char('0')).arg(s % 60, 2, 10, QLatin1Char('0'))
                     : QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

QWidget *card(QWidget *content = nullptr)
{
    auto *w = content ? content : new QWidget;
    w->setObjectName("presenterCard");
    w->setAttribute(Qt::WA_StyledBackground, true);
    return w;
}

QLabel *capLabel(const QString &text)
{
    auto *l = new QLabel(text);
    l->setObjectName("presenterCaption");
    return l;
}

} // namespace

bool PresenterView::locked() { return QSettings().value(QStringLiteral("presenter/locked"), false).toBool() && hasPin(); }
bool PresenterView::hasPin() { return !QSettings().value(QStringLiteral("presenter/pin")).toString().isEmpty(); }
bool PresenterView::checkPin(const QString &pin) { return secrets::checkPin(pin, QSettings().value(QStringLiteral("presenter/pin")).toString()); }
void PresenterView::setPin(const QString &pin) { QSettings().setValue(QStringLiteral("presenter/pin"), secrets::hashPin(pin)); }

PresenterView::PresenterView(MainWindow *main, Database *db, QWidget *parent) : QWidget(parent), main_(main), db_(db)
{
    setObjectName("presenterView");
    setAttribute(Qt::WA_StyledBackground, true);
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Felső sáv: óra, üzemmód, következő fix pont, vissza a teljes nézetbe
    auto *top = new QWidget;
    top->setObjectName("presenterTop");
    top->setAttribute(Qt::WA_StyledBackground, true);
    auto *tl = new QHBoxLayout(top);
    tl->setContentsMargins(28, 10, 20, 10);
    tl->setSpacing(18);
    auto *brand = new QLabel(QStringLiteral("Éter"));
    brand->setObjectName("presenterBrand");
    clock_ = new QLabel;
    clock_->setObjectName("presenterClock");
    // Üzemmód: kattintható kapcsoló, mint a főablak Adásvezérlésén.
    mode_ = new QWidget;
    mode_->setObjectName("modeSwitch");
    mode_->setAttribute(Qt::WA_StyledBackground);
    {
        auto *ml = new QHBoxLayout(mode_);
        ml->setContentsMargins(2, 2, 2, 2);
        ml->setSpacing(2);
        for (int k = 0; k < 3; ++k) {
            auto *b = new QToolButton;
            b->setText(MainWindow::modeName(k));
            b->setCheckable(true);
            b->setFocusPolicy(Qt::NoFocus);
            ml->addWidget(b);
            modeBtns_[k] = b;
            connect(b, &QToolButton::clicked, this, [this, k, b] { main_->requestModeKind(k, TR("műsorvezetői nézet"), b); });
        }
    }
    fixedCaption_ = new QLabel(TR("Következő fix pont"));
    fixedCaption_->setObjectName("presenterMuted");
    fixed_ = new QLabel;
    fixed_->setObjectName("presenterFixed");
    leave_ = new QPushButton(TR("Teljes nézet"));
    Access::free(leave_);
    leave_->setObjectName("presenterLeave");
    leave_->setFocusPolicy(Qt::NoFocus);
    leave_->setToolTip(TR("Vissza a teljes főablakhoz (F11)"));
    tl->addWidget(brand);
    tl->addWidget(clock_);
    tl->addWidget(mode_);
    tl->addStretch(1);
    tl->addWidget(fixedCaption_);
    tl->addWidget(fixed_);
    tl->addSpacing(8);
    tl->addWidget(leave_);
    root->addWidget(top);
    connect(leave_, &QPushButton::clicked, this, &PresenterView::leaveRequested);

    auto *body = new QHBoxLayout;
    body->setContentsMargins(28, 20, 28, 24);
    body->setSpacing(20);
    auto *left = new QVBoxLayout;
    left->setSpacing(20);

    // Most szól
    nowCard_ = card();
    nowCard_->setObjectName("presenterNow");
    auto *nl = new QVBoxLayout(nowCard_);
    nl->setContentsMargins(30, 24, 30, 22);
    nl->setSpacing(14);
    auto *nh = new QHBoxLayout;
    nowBadge_ = new QLabel;
    nowBadge_->setAlignment(Qt::AlignCenter);
    nowBadge_->setObjectName("presenterBadge");
    auto *nowCap = new QLabel(TR("ADÁSBAN"));   // mint a főablak ADÁSBAN jelzése
    nowCap->setObjectName("presenterNowCaption");
    duckChip_ = new QLabel;
    duckChip_->setObjectName("presenterDuck");
    nowChip_ = new QLabel;
    nowChip_->setObjectName("presenterChip");
    nh->addWidget(nowBadge_);
    nh->addWidget(nowCap);
    nh->addStretch(1);
    nh->addWidget(duckChip_);
    nh->addWidget(nowChip_);
    nl->addLayout(nh);
    auto *nm = new QHBoxLayout;
    auto *names = new QVBoxLayout;
    names->setSpacing(4);
    nowArtist_ = new QLabel;
    nowArtist_->setObjectName("presenterNowArtist");
    nowTitle_ = new QLabel;
    nowTitle_->setObjectName("presenterNowTitle");
    nowTitle_->setWordWrap(true);
    names->addStretch(1);
    names->addWidget(nowTitle_);
    names->addWidget(nowArtist_);
    auto *leftBox = new QVBoxLayout;
    leftBox->setSpacing(0);
    auto *leftCap = capLabel(TR("HÁTRA"));
    leftCap->setAlignment(Qt::AlignRight);
    nowLeft_ = new QLabel;
    nowLeft_->setObjectName("presenterNowLeft");
    nowLeft_->setAlignment(Qt::AlignRight | Qt::AlignBottom);
    leftBox->addWidget(leftCap);
    leftBox->addWidget(nowLeft_);
    nm->addLayout(names, 1);
    nm->addLayout(leftBox);
    nl->addLayout(nm);
    bar_ = new PresenterBar;
    bar_->setMinimumHeight(28);
    nl->addWidget(bar_);
    nowInfo_ = new QLabel;
    nowInfo_->setObjectName("presenterMuted");
    nl->addWidget(nowInfo_);
    left->addWidget(nowCard_);

    // Következő
    nextCard_ = card();
    auto *xl = new QHBoxLayout(nextCard_);
    xl->setContentsMargins(30, 18, 24, 18);
    xl->setSpacing(20);
    nextBadge_ = new QLabel;
    nextBadge_->setAlignment(Qt::AlignCenter);
    nextBadge_->setObjectName("presenterBadge");
    auto *xv = new QVBoxLayout;
    xv->setSpacing(3);
    auto *nextCap = capLabel(TR("KÖVETKEZŐ"));
    nextTitle_ = new QLabel;
    nextTitle_->setObjectName("presenterNextTitle");
    nextInfo_ = new QLabel;
    nextInfo_->setObjectName("presenterMuted");
    xv->addWidget(nextCap);
    xv->addWidget(nextTitle_);
    xv->addWidget(nextInfo_);
    startNext_ = new QPushButton;
    startNext_->setObjectName("presenterStart");
    startNext_->setFocusPolicy(Qt::NoFocus);
    xl->addWidget(nextBadge_);
    xl->addLayout(xv, 1);
    xl->addWidget(startNext_);
    left->addWidget(nextCard_);
    connect(startNext_, &QPushButton::clicked, main_, &MainWindow::next);

    // Utána
    upcomingCard_ = card();
    auto *ul = new QVBoxLayout(upcomingCard_);
    ul->setContentsMargins(30, 14, 30, 14);
    ul->setSpacing(2);
    ul->addWidget(capLabel(TR("UTÁNA")));
    for (int i = 0; i < 4; ++i) {
        auto *l = new QLabel;
        l->setObjectName("presenterRow");
        l->setTextFormat(Qt::RichText);
        upRows_ << l;
        ul->addWidget(l);
    }
    ul->addStretch(1);
    left->addWidget(upcomingCard_, 1);
    body->addLayout(left, 1);

    // Jobb oszlop: mikrofon, jegyzetek, gyorsgombok
    auto *right = new QVBoxLayout;
    right->setSpacing(20);
    mic_ = new QPushButton;
    mic_->setObjectName("presenterMic");
    mic_->setFocusPolicy(Qt::NoFocus);
    mic_->setFixedHeight(110);
    connect(mic_, &QPushButton::clicked, main_, [this] { main_->toggleMic(); });
    right->addWidget(mic_);
    notesCard_ = card();
    auto *ol = new QVBoxLayout(notesCard_);
    ol->setContentsMargins(22, 16, 22, 16);
    ol->addWidget(capLabel(TR("JEGYZETEK")));
    notes_ = new QLabel;
    notes_->setObjectName("presenterNotes");
    notes_->setWordWrap(true);
    notes_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    notes_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    ol->addWidget(notes_, 1);
    right->addWidget(notesCard_, 1);
    cartsCard_ = card();
    auto *cl = new QVBoxLayout(cartsCard_);
    cl->setContentsMargins(22, 16, 22, 16);
    cl->setSpacing(10);
    cl->addWidget(capLabel(TR("GYORSGOMBOK")));
    cartGrid_ = new QGridLayout;
    cartGrid_->setSpacing(10);
    cl->addLayout(cartGrid_);
    right->addWidget(cartsCard_);
    auto *rw = new QWidget;
    rw->setFixedWidth(400);
    rw->setLayout(right);
    body->addWidget(rw);
    root->addLayout(body, 1);

    auto *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, &PresenterView::refresh);
    timer->start(100);
    reloadSettings();
}

void PresenterView::reloadSettings()
{
    QSettings s;
    scale_ = std::clamp(s.value(QStringLiteral("presenter/scale"), 1.0).toDouble(), 0.7, 1.6);
    nextCard_->setVisible(s.value(QStringLiteral("presenter/showNext"), true).toBool());
    upcomingCard_->setVisible(s.value(QStringLiteral("presenter/showUpcoming"), true).toBool());
    const bool fixed = s.value(QStringLiteral("presenter/showFixed"), true).toBool();
    fixedCaption_->setVisible(fixed);
    fixed_->setVisible(fixed);
    mic_->setVisible(s.value(QStringLiteral("presenter/showMic"), true).toBool());
    notesCard_->setVisible(s.value(QStringLiteral("presenter/showNotes"), true).toBool());
    cartsCard_->setVisible(s.value(QStringLiteral("presenter/showCarts"), true).toBool());
    mode_->setVisible(s.value(QStringLiteral("presenter/showMode"), true).toBool());
    cartWall_ = s.value(QStringLiteral("presenter/cartWall"), 0).toInt();
    leave_->setText(locked() ? TR("Teljes nézet (PIN)") : TR("Teljes nézet"));

    auto px = [this](int v) { return QString::number(qRound(v * scale_)); };
    theme::rawCss(this);     // már a séma színeivel készül (lent: css), ne képezze le újra
    setStyleSheet(theme::css(QStringLiteral(
        // A letisztult főablak megjelenése: egysoros fejléc, ADÁSBAN sáv semleges kártyán, narancs Következő gomb.
        "#presenterView { background: #121418; color: #e8eaed; }"
        "#presenterTop { background: #16181d; border-bottom: 1px solid #30353e; }"
        "#presenterBrand { font-size: 18px; font-weight: 700; color: #f5a524; }"
        "#presenterClock { font-size: %1px; font-weight: 600; }"
        "#presenterMuted { color: #9aa3af; font-size: %2px; }"
        "#presenterFixed { font-size: %3px; font-weight: 600; color: #f5a524; }"
        "#presenterLeave { min-height: 36px; padding: 0 16px; border-radius: 7px; }"
        "#presenterCard { background: #1b1e24; border: 1px solid #30353e; border-radius: 10px; }"
        "#presenterNow { background: #1b1e24; border: 1px solid #30353e; border-radius: 10px; }"
        "#presenterCaption { font-size: 12px; letter-spacing: 1.5px; color: #9aa3af; font-weight: 600; }"
        "#presenterNowCaption { padding: 3px 12px; border-radius: 11px; background: #f5a524; color: @ONACC@; font-size: 13px;"
        " letter-spacing: 1.5px; font-weight: 700; }"
        "#presenterNowArtist { font-size: %4px; color: #9aa3af; }"
        "#presenterNowTitle { font-size: %5px; font-weight: 600; }"
        "#presenterNowLeft { font-size: %6px; font-weight: 600; color: #f5a524; }"
        "#presenterChip { padding: 4px 10px; border-radius: 5px; background: #1d3550; color: #bfe0ff; font-weight: 600; }"
        "#presenterDuck { padding: 4px 10px; border-radius: 5px; background: #2a1715; color: #ff8f85; font-weight: 600; }"
        "#presenterNextTitle { font-size: %7px; font-weight: 600; }"
        "#presenterRow { font-size: %2px; padding: 6px 0; border-bottom: 1px solid #23272e; }"
        "#presenterNotes { font-size: %2px; }"
        "#presenterStart { min-height: 68px; padding: 0 26px; border-radius: 8px; border: 0; background: #f5a524; color: @ONACC@;"
        " font-size: %8px; font-weight: 700; }"
        "#presenterStart:disabled { background: #3a3220; color: #8a7a55; }"
        "#modeSwitch QToolButton { padding: 6px 14px; font-size: 13px; }")
                                  .arg(px(36), px(15), px(22), px(22), px(44), px(96), px(26), px(19)))
                      .replace(QLatin1String("@ONACC@"), theme::onColor(theme::amber).name()));   // a kiemelő színen olvasható felirat
    mic_->setFixedHeight(qRound(110 * scale_));
    buildCarts();
    refresh();
}

void PresenterView::buildCarts()
{
    for (QPushButton *b : std::as_const(cartButtons_)) b->deleteLater();
    cartButtons_.clear();
    cartSlots_.clear();
    CartwallPanel *cw = main_->cartwall();
    int wall = cartWall_ > 0 ? cartWall_ : (cw ? cw->currentWall() : 0);
    if (cw && cartWall_ > 0) {                       // a beállított fal egy másik felhasználóé: a kiválasztott látszik
        bool seen = false;
        for (const Cartwall &w : CartwallPanel::visibleWalls(db_)) seen = seen || w.id == cartWall_;
        if (!seen) wall = cw->currentWall();
    }
    if (wall <= 0) {
        cartsCard_->hide();
        return;
    }
    QVector<Cart> carts = db_->carts(wall);
    std::sort(carts.begin(), carts.end(), [](const Cart &a, const Cart &b) { return a.slot < b.slot; });
    QString wallColor;
    int cols = 4, rows = 4;
    for (const Cartwall &w : db_->cartwalls())
        if (w.id == wall) {
            wallColor = w.color;
            cols = w.cols;
            rows = w.rows;
        }
    // Csak a fal rácsában látható gombok (a rács kicsinyítése után kilógók a cartwallon sem látszanak).
    QVector<Cart> bySlot(CartwallPanel::kSlots);
    for (const Cart &c : carts)
        if (c.slot >= 0 && c.slot < CartwallPanel::kSlots) bySlot[c.slot] = c;
    const QVector<CartwallPanel::Place> place = CartwallPanel::placement(bySlot, cols, rows);
    for (const Cart &c : carts) {
        if (cartButtons_.size() >= 6) break;
        if (c.slot < 0 || c.slot >= CartwallPanel::kSlots || !place[c.slot].placed) continue;
        auto *b = new QPushButton(c.label.isEmpty() ? QStringLiteral("%1").arg(c.slot + 1) : c.label);
        b->setFocusPolicy(Qt::NoFocus);
        b->setMinimumHeight(qRound(60 * scale_));
        QColor col(c.color.isEmpty() ? wallColor : c.color);
        if (!col.isValid()) col = theme::c("#3a4150");
        QColor bg = col;
        bg.setAlphaF(0.30);
        b->setStyleSheet(QStringLiteral("QPushButton { background: rgba(%1,%2,%3,0.28); border: 1px solid %4; border-radius: 8px;"
                                        " color: %5; font-weight: 600; font-size: %6px; }")
                             .arg(col.red()).arg(col.green()).arg(col.blue()).arg(col.name(), theme::hex("#e8eaed"))
                             .arg(qRound(15 * scale_)));
        const int slot = c.slot;
        connect(b, &QPushButton::clicked, this, [this, wall, slot] {
            CartwallPanel *panel = main_->cartwall();
            if (!panel) return;
            if (panel->currentWall() != wall) panel->selectWall(wall);
            panel->trigger(slot);
        });
        cartGrid_->addWidget(b, cartButtons_.size() / 2, cartButtons_.size() % 2);
        cartButtons_ << b;
        cartSlots_ << slot;
    }
    // Üres falnál a blokk nem látszik.
    cartsCard_->setVisible(!cartButtons_.isEmpty() && QSettings().value(QStringLiteral("presenter/showCarts"), true).toBool());
}

// A stílus csak változáskor (a setStyleSheet minden hívása újraszámolja a widget stílusát; a nézet 100 ms-onként frissül).
static void setSheet(QWidget *w, const QString &css)
{
    theme::rawCss(w);        // a színek már a sémából jönnek: ne képezze le még egyszer
    if (w->styleSheet() != css) w->setStyleSheet(css);
}

void PresenterView::refresh()
{
    if (!isVisible()) return;
    const PresenterState st = main_->presenterState();
    clock_->setText(eter::now().toString(QStringLiteral("HH:mm:ss")) + eter::foldMark(eter::now()));
    for (int k = 0; k < 3; ++k) {
        QToolButton *b = modeBtns_[k];
        if (b->isChecked() != (st.modeKind == k)) b->setChecked(st.modeKind == k);
        const bool armed = st.modeArmed == k;
        if (b->property("armed").toBool() == armed) continue;
        b->setText(armed ? TR("Biztos?") : MainWindow::modeName(k));
        b->setProperty("armed", armed);
        b->style()->unpolish(b);
        b->style()->polish(b);
    }
    if (st.nextFixedAt.isValid()) {
        const qint64 left = eter::now().msecsTo(st.nextFixedAt);
        fixed_->setText(TR("%1 %2 · %3 múlva").arg(st.nextFixedTitle, st.nextFixedAt.toString(QStringLiteral("HH:mm")), mmss(left)));
    } else {
        fixed_->setText(TR("nincs"));
    }

    auto badge = [](QLabel *l, int player) {
        const QColor c = MainWindow::playerColor(player);
        l->setText(MainWindow::playerLetter(player));
        if (l->size() != QSize(36, 36)) l->setFixedSize(36, 36);
        setSheet(l, QStringLiteral("background: %1; color: %2; border-radius: 6px; font-size: 20px; font-weight: 700;")
                             .arg(c.name(), theme::onColor(c).name()));
    };
    if (st.now.valid) {
        badge(nowBadge_, st.now.player);
        nowBadge_->show();
        nowArtist_->setText(st.now.artist);
        nowTitle_->setText(st.now.title);
        const qint64 left = std::max<qint64>(0, st.now.durMs - st.now.posMs);
        nowLeft_->setText(mmss(left));
        const int warn = theme::endWarnPhase(st.now.endLeftMs >= 0 ? st.now.endLeftMs : left);
        bar_->warn = warn;
        const QColor wc = theme::endWarn().color;
        setSheet(nowLeft_, warn == 2 ? QStringLiteral("background: %1; color: %2; border-radius: 6px;").arg(wc.name(), theme::onColor(wc).name())
                           : warn == 1 ? QStringLiteral("color: %1;").arg(theme::readable(wc, theme::panel, 3.0).name()) : QString());
        bar_->color = MainWindow::playerColor(st.now.player);
        bar_->pos = st.now.durMs > 0 ? double(st.now.posMs) / st.now.durMs : 0;
        bar_->mix = st.now.mixLeftMs >= 0 && st.now.durMs > 0 ? double(st.now.posMs + st.now.mixLeftMs) / st.now.durMs : -1;
        bar_->mixColor = st.now.nextPlayer >= 0 ? MainWindow::playerColor(st.now.nextPlayer) : theme::c("#5cb0ff");
        bar_->update();
        QStringList info{TR("eltelt %1 · hossz %2").arg(mmss(st.now.posMs), mmss(st.now.durMs))};
        if (st.now.mixLeftMs >= 0 && st.now.nextPlayer >= 0)
            info << TR("mix → %1 %2 múlva").arg(MainWindow::playerLetter(st.now.nextPlayer), mmss(st.now.mixLeftMs));
        nowInfo_->setText(info.join(QStringLiteral("   ·   ")));
        if (st.now.introLeftMs > 0) {
            nowChip_->setText(TR("INTRÓ %1").arg(mmss(st.now.introLeftMs)));
            const QColor chipBg = theme::c("#1d3550");
            setSheet(nowChip_, QStringLiteral("background: %1; color: %2;").arg(chipBg.name(), theme::readable(theme::c("#bfe0ff"), chipBg, 4.5).name()));
            nowChip_->show();
        } else if (st.now.introLeftMs == 0) {
            nowChip_->setText(TR("ÉNEK"));
            setSheet(nowChip_, QStringLiteral("background: %1; color: %2;").arg(theme::hex("#23272e"), theme::readable(theme::c("#c9ced6"), theme::c("#23272e"), 4.5).name()));
            nowChip_->show();
        } else {
            nowChip_->hide();
        }
    } else {
        nowBadge_->hide();
        nowArtist_->clear();
        nowTitle_->setText(TR("Csend – nem szól semmi"));
        nowLeft_->setText(QStringLiteral("–"));
        setSheet(nowLeft_, QString());
        bar_->warn = 0;
        nowInfo_->clear();
        nowChip_->hide();
        bar_->pos = 0;
        bar_->mix = -1;
        bar_->update();
    }
    duckChip_->setVisible(st.micOn);
    duckChip_->setText(TR("ZENE %1 dB").arg(QString::number(qRound(st.duckDb)).replace(QLatin1Char('-'), QStringLiteral("−"))));

    if (st.next.valid) {
        badge(nextBadge_, st.next.player);
        nextBadge_->show();
        nextTitle_->setText(st.next.title);
        QStringList info;
        if (!st.next.artist.isEmpty()) info << st.next.artist;
        info << mmss(st.next.durMs);
        if (st.next.introMs > 0) info << TR("intró %1").arg(mmss(st.next.introMs));
        nextInfo_->setText(info.join(QStringLiteral(" · ")));
        startNext_->setEnabled(true);
    } else {
        nextBadge_->hide();
        nextTitle_->setText(TR("nincs betöltve elem"));
        nextInfo_->clear();
        startNext_->setEnabled(false);
    }
    {
        const QString nk = Shortcuts::display(Shortcuts::instance().key(QStringLiteral("next")));
        startNext_->setText(QStringLiteral("▶ ") + (nk.isEmpty() ? TR("Indítás most") : TR("Indítás most\n%1").arg(nk)));
    }

    for (int i = 0; i < upRows_.size(); ++i) {
        QLabel *l = upRows_[i];
        if (i >= st.upcoming.size()) {
            l->clear();
            continue;
        }
        const auto &u = st.upcoming[i];
        l->setText(QStringLiteral("<table width='100%'><tr><td width='70' style='color:%1'>%2</td><td style='color:%3'>%4</td>"
                                  "<td align='right' style='color:%1'>%5</td></tr></table>")
                       .arg(theme::hex("#9aa3af"), u.time.toHtmlEscaped(), u.note ? theme::hex("#c084fc") : theme::hex("#e8eaed"),
                            u.title.toHtmlEscaped(), u.length));
    }

    if (st.micOn) {
        mic_->setText(TR("ON AIR\nmikrofon bekapcsolva · %1").arg(mmss(st.micOnMs)));
        setSheet(mic_, QStringLiteral("QPushButton { background: %1; color: %2; border: 0; border-radius: 10px; font-size: %3px;"
                                           " font-weight: 700; min-height: %4px; max-height: %4px; }")
                                .arg(theme::hex("#ff5a4f"), theme::onColor(theme::c("#ff5a4f")).name()).arg(qRound(24 * scale_)).arg(qRound(100 * scale_)));
    } else {
        mic_->setText(TR("MIKROFON\nbekapcsolás"));
        setSheet(mic_, QStringLiteral("QPushButton { background: %1; color: %2; border: 2px solid %2; border-radius: 10px;"
                                           " font-size: %3px; font-weight: 700; min-height: %4px; max-height: %4px; }")
                                .arg(theme::hex("#2a1715"), theme::readable(theme::c("#ff8f85"), theme::c("#2a1715"), 4.5).name()).arg(qRound(24 * scale_)).arg(qRound(100 * scale_)));
    }

    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (nowMs - notesAt_ > 2000) {          // a jegyzetek (Ablakok → Jegyzetek) kétmásodpercenként
        notesAt_ = nowMs;
        const QString text = db_->setting("notes_text");
        notes_->setText(text.trimmed().isEmpty() ? TR("Nincs jegyzet. (Ablakok → Jegyzetek)") : text);
    }
}
