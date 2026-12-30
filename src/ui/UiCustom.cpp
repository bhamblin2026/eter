#include "ui/UiCustom.h"

#include "i18n.h"
#include "ui/Theme.h"

#include <QAbstractButton>
#include <QApplication>
#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGraphicsOpacityEffect>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QToolButton>

#include <cmath>

namespace uic {

QString groupHeader() { return TR("Fejléc és fülek"); }
QString groupDockTitles() { return TR("Panelcímek"); }
QString groupPlayer() { return TR("Lejátszó gombjai"); }
QString groupControl() { return TR("Adásvezérlés"); }
QString groupPlaylist() { return TR("Playlist gombjai"); }
QString groupLibrary() { return TR("Hangtár"); }
QString groupStatus() { return TR("Állapotsor"); }

static int groupRank(const QString &g)
{
    const QString order[] = {groupDockTitles(), groupHeader(), groupPlayer(), groupControl(), groupPlaylist(), groupLibrary(), groupStatus()};
    for (int i = 0; i < 7; ++i)
        if (order[i] == g) return i;
    return 7;
}

void tag(QWidget *w, const char *key, const QString &label, const QString &group, int flags)
{
    if (!w) return;
    w->setProperty("uiKey", QString::fromLatin1(key));
    w->setProperty("uiLabel", label);
    w->setProperty("uiGroup", group);
    w->setProperty("uiFlags", flags);
    // Már kifényesített (például méretszámítás miatt) elem: a Polish esemény nem jön újra.
    if (w->testAttribute(Qt::WA_WState_Polished)) {
        QPointer<QWidget> p(w);
        QMetaObject::invokeMethod(&Manager::instance(), [p] { if (p) Manager::instance().adopt(p); }, Qt::QueuedConnection);
    }
}

// ---- Beépített ikonok ----

QStringList builtinIcons()
{
    return {QStringLiteral("play"),    QStringLiteral("pause"),  QStringLiteral("stop"),     QStringLiteral("next"),
            QStringLiteral("cue"),     QStringLiteral("fade"),   QStringLiteral("eject"),    QStringLiteral("mic"),
            QStringLiteral("onair"),   QStringLiteral("trash"),  QStringLiteral("clear"),    QStringLiteral("close"),
            QStringLiteral("refresh"), QStringLiteral("home"),   QStringLiteral("record"),   QStringLiteral("insert"),
            QStringLiteral("lock"),    QStringLiteral("unlock"), QStringLiteral("info"),     QStringLiteral("filter"),
            QStringLiteral("folder"),  QStringLiteral("import"), QStringLiteral("star"),     QStringLiteral("clock"),
            QStringLiteral("gear"),    QStringLiteral("list"),   QStringLiteral("grid"),     QStringLiteral("bolt")};
}

QString builtinIconName(const QString &id)
{
    if (id == QLatin1String("play")) return TR("Lejátszás");
    if (id == QLatin1String("pause")) return TR("Szünet");
    if (id == QLatin1String("stop")) return TR("Stop");
    if (id == QLatin1String("next")) return TR("Következő");
    if (id == QLatin1String("cue")) return TR("Fejhallgató");
    if (id == QLatin1String("fade")) return TR("Kiúsztatás");
    if (id == QLatin1String("eject")) return TR("Kiadás");
    if (id == QLatin1String("mic")) return TR("Mikrofon");
    if (id == QLatin1String("onair")) return TR("Adásban");
    if (id == QLatin1String("trash")) return TR("Kuka");
    if (id == QLatin1String("clear")) return TR("Lista ürítése");
    if (id == QLatin1String("close")) return TR("Bezárás");
    if (id == QLatin1String("refresh")) return TR("Frissítés");
    if (id == QLatin1String("home")) return TR("Kezdőpont");
    if (id == QLatin1String("record")) return TR("Felvétel");
    if (id == QLatin1String("insert")) return TR("Beillesztés");
    if (id == QLatin1String("lock")) return TR("Zár");
    if (id == QLatin1String("unlock")) return TR("Nyitott zár");
    if (id == QLatin1String("info")) return TR("Infó");
    if (id == QLatin1String("filter")) return TR("Szűrő");
    if (id == QLatin1String("folder")) return TR("Mappa");
    if (id == QLatin1String("import")) return TR("Importálás");
    if (id == QLatin1String("star")) return TR("Csillag");
    if (id == QLatin1String("clock")) return TR("Óra");
    if (id == QLatin1String("gear")) return TR("Beállítások");
    if (id == QLatin1String("list")) return TR("Lista");
    if (id == QLatin1String("grid")) return TR("Rács");
    if (id == QLatin1String("bolt")) return TR("Villám");
    return id;
}

static void drawIcon(QPainter &p, const QString &id)
{
    // 24×24-es rács, 1,8-as vonal.
    auto line = [&](qreal x1, qreal y1, qreal x2, qreal y2) { p.drawLine(QPointF(x1, y1), QPointF(x2, y2)); };
    QPainterPath path;
    if (id == QLatin1String("play")) {
        path.moveTo(7, 4.5);
        path.lineTo(19, 12);
        path.lineTo(7, 19.5);
        path.closeSubpath();
        p.drawPath(path);
    } else if (id == QLatin1String("pause")) {
        line(9, 5, 9, 19);
        line(15, 5, 15, 19);
    } else if (id == QLatin1String("stop")) {
        p.drawRoundedRect(QRectF(6, 6, 12, 12), 1.5, 1.5);
    } else if (id == QLatin1String("next")) {
        path.moveTo(5, 5);
        path.lineTo(14, 12);
        path.lineTo(5, 19);
        path.closeSubpath();
        p.drawPath(path);
        line(18, 5, 18, 19);
    } else if (id == QLatin1String("cue")) {
        p.drawArc(QRectF(4, 4, 16, 16), 0, 180 * 16);
        p.drawRoundedRect(QRectF(3.5, 12, 4, 7), 1.5, 1.5);
        p.drawRoundedRect(QRectF(16.5, 12, 4, 7), 1.5, 1.5);
    } else if (id == QLatin1String("fade")) {
        path.moveTo(4, 7);
        path.cubicTo(11, 7, 13, 17, 20, 17);
        p.drawPath(path);
        line(4, 20, 20, 20);
    } else if (id == QLatin1String("eject")) {
        path.moveTo(12, 5);
        path.lineTo(19, 13);
        path.lineTo(5, 13);
        path.closeSubpath();
        p.drawPath(path);
        line(5, 18, 19, 18);
    } else if (id == QLatin1String("mic")) {
        p.drawRoundedRect(QRectF(9, 3, 6, 11), 3, 3);
        p.drawArc(QRectF(5, 5, 14, 13), 180 * 16, 180 * 16);
        line(12, 18, 12, 21);
    } else if (id == QLatin1String("onair")) {
        p.drawEllipse(QPointF(12, 12), 2.5, 2.5);
        p.drawArc(QRectF(5, 5, 14, 14), 120 * 16, 120 * 16);
        p.drawArc(QRectF(5, 5, 14, 14), -60 * 16, 120 * 16);
        p.drawArc(QRectF(2, 2, 20, 20), 125 * 16, 110 * 16);
        p.drawArc(QRectF(2, 2, 20, 20), -55 * 16, 110 * 16);
    } else if (id == QLatin1String("trash")) {
        line(4, 7, 20, 7);
        path.moveTo(9, 7);
        path.lineTo(9, 4);
        path.lineTo(15, 4);
        path.lineTo(15, 7);
        path.moveTo(6, 7);
        path.lineTo(7, 20);
        path.lineTo(17, 20);
        path.lineTo(18, 7);
        p.drawPath(path);
    } else if (id == QLatin1String("clear")) {
        line(4, 6, 20, 6);
        line(4, 12, 14, 12);
        line(4, 18, 11, 18);
        line(16, 15, 21, 20);
        line(21, 15, 16, 20);
    } else if (id == QLatin1String("close")) {
        line(6, 6, 18, 18);
        line(18, 6, 6, 18);
    } else if (id == QLatin1String("refresh")) {
        p.drawArc(QRectF(4, 4, 16, 16), 30 * 16, 290 * 16);
        line(19, 4, 19, 9);
        line(19, 9, 14, 9);
    } else if (id == QLatin1String("home")) {
        path.moveTo(4, 11);
        path.lineTo(12, 4);
        path.lineTo(20, 11);
        path.moveTo(6, 10);
        path.lineTo(6, 20);
        path.lineTo(18, 20);
        path.lineTo(18, 10);
        p.drawPath(path);
    } else if (id == QLatin1String("record")) {
        p.drawEllipse(QPointF(12, 12), 7, 7);
        p.save();
        p.setBrush(p.pen().color());
        p.drawEllipse(QPointF(12, 12), 3.5, 3.5);
        p.restore();
    } else if (id == QLatin1String("insert")) {
        line(4, 6, 14, 6);
        line(4, 12, 11, 12);
        line(4, 18, 11, 18);
        line(17, 11, 17, 21);
        line(12, 16, 22, 16);
    } else if (id == QLatin1String("lock") || id == QLatin1String("unlock")) {
        p.drawRoundedRect(QRectF(5, 11, 14, 10), 1.5, 1.5);
        if (id == QLatin1String("lock")) p.drawArc(QRectF(8, 4, 8, 14), 0, 180 * 16);
        else p.drawArc(QRectF(8, 4, 8, 12), 20 * 16, 160 * 16);
    } else if (id == QLatin1String("info")) {
        p.drawEllipse(QPointF(12, 12), 8.5, 8.5);
        line(12, 11, 12, 16.5);
        line(12, 7.5, 12, 7.6);
    } else if (id == QLatin1String("filter")) {
        path.moveTo(4, 5);
        path.lineTo(20, 5);
        path.lineTo(14, 12);
        path.lineTo(14, 19);
        path.lineTo(10, 17);
        path.lineTo(10, 12);
        path.closeSubpath();
        p.drawPath(path);
    } else if (id == QLatin1String("folder")) {
        path.moveTo(3, 7);
        path.lineTo(9, 7);
        path.lineTo(11, 9);
        path.lineTo(21, 9);
        path.lineTo(21, 19);
        path.lineTo(3, 19);
        path.closeSubpath();
        p.drawPath(path);
    } else if (id == QLatin1String("import")) {
        line(12, 3, 12, 15);
        line(7, 10, 12, 15);
        line(17, 10, 12, 15);
        line(5, 20, 19, 20);
    } else if (id == QLatin1String("star")) {
        for (int k = 0; k < 10; ++k) {
            const qreal a = -M_PI / 2 + k * M_PI / 5;
            const qreal r = k % 2 ? 3.8 : 8.5;
            const QPointF pt(12 + r * std::cos(a), 12.5 + r * std::sin(a));
            if (k == 0) path.moveTo(pt);
            else path.lineTo(pt);
        }
        path.closeSubpath();
        p.drawPath(path);
    } else if (id == QLatin1String("clock")) {
        p.drawEllipse(QPointF(12, 12), 8.5, 8.5);
        line(12, 7, 12, 12);
        line(12, 12, 15.5, 14);
    } else if (id == QLatin1String("gear")) {
        p.drawEllipse(QPointF(12, 12), 3, 3);
        for (int k = 0; k < 8; ++k) {
            const qreal a = k * M_PI / 4;
            line(12 + 6 * std::cos(a), 12 + 6 * std::sin(a), 12 + 8.5 * std::cos(a), 12 + 8.5 * std::sin(a));
        }
        p.drawEllipse(QPointF(12, 12), 6, 6);
    } else if (id == QLatin1String("list")) {
        for (int y : {6, 12, 18}) {
            line(9, y, 20, y);
            line(4.5, y, 5, y);
        }
    } else if (id == QLatin1String("grid")) {
        p.drawRoundedRect(QRectF(4, 4, 7, 7), 1, 1);
        p.drawRoundedRect(QRectF(13, 4, 7, 7), 1, 1);
        p.drawRoundedRect(QRectF(4, 13, 7, 7), 1, 1);
        p.drawRoundedRect(QRectF(13, 13, 7, 7), 1, 1);
    } else if (id == QLatin1String("bolt")) {
        path.moveTo(13, 3);
        path.lineTo(5, 14);
        path.lineTo(12, 14);
        path.lineTo(11, 21);
        path.lineTo(19, 10);
        path.lineTo(12, 10);
        path.closeSubpath();
        p.drawPath(path);
    }
}

QIcon builtinIcon(const QString &id, const QColor &color)
{
    QIcon icon;
    const QColor normal = color.isValid() ? color : theme::c("#e8eaed");
    for (const auto &[col, mode] : {std::pair{normal, QIcon::Normal}, std::pair{theme::c("#6b7380"), QIcon::Disabled}}) {
        for (int size : {16, 24, 32}) {
            const qreal dpr = 2;
            QPixmap pm(QSize(size, size) * dpr);
            pm.setDevicePixelRatio(dpr);
            pm.fill(Qt::transparent);
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing);
            p.scale(size / 24.0, size / 24.0);
            QPen pen(col, 1.9);
            pen.setCapStyle(Qt::RoundCap);
            pen.setJoinStyle(Qt::RoundJoin);
            p.setPen(pen);
            p.setBrush(Qt::NoBrush);
            drawIcon(p, id);
            p.end();
            icon.addPixmap(pm, mode);
        }
    }
    return icon;
}

// ---- Kezelő ----

Manager &Manager::instance()
{
    static Manager *m = new Manager;
    return *m;
}

Manager::Manager() { load(); }

void Manager::install(QWidget *mainWindow)
{
    main_ = mainWindow;
    qApp->installEventFilter(this);
    // A már kifényesített (például méretszámítás miatt) megjelölt elemek: a Polish eseményük már elment.
    for (QWidget *w : mainWindow->findChildren<QWidget *>())
        if (w->property("uiKey").isValid()) registerWidget(w);
    if (mainWindow->property("uiKey").isValid()) registerWidget(mainWindow);
}

QVector<Entry> Manager::entries() const
{
    QVector<Entry> out = entries_;
    std::stable_sort(out.begin(), out.end(), [](const Entry &a, const Entry &b) { return groupRank(a.group) < groupRank(b.group); });
    return out;
}

QList<QWidget *> Manager::widgetsOf(const QString &key) const
{
    QList<QWidget *> out;
    for (const QPointer<QWidget> &w : widgets_.value(key))
        if (w) out << w;
    return out;
}

QString Manager::keyOf(QWidget *w) const
{
    for (QWidget *x = w; x; x = x->parentWidget()) {
        if (state_.contains(x)) return x->property("uiKey").toString();
        if (x == main_) break;
    }
    return {};
}

void Manager::registerWidget(QWidget *w)
{
    const QString key = w->property("uiKey").toString();
    if (key.isEmpty() || state_.contains(w)) return;
    WState st;
    st.appVisible = !w->isHidden();
    st.seen = true;
    state_.insert(w, st);
    widgets_[key] << w;
    if (!entryIndex_.contains(key)) {
        Entry e;
        e.key = key;
        e.label = w->property("uiLabel").toString();
        e.group = w->property("uiGroup").toString();
        e.flags = w->property("uiFlags").toInt();
        e.button = qobject_cast<QAbstractButton *>(w) != nullptr;
        entryIndex_.insert(key, int(entries_.size()));
        entries_ << e;
        if (auto *b = qobject_cast<QAbstractButton *>(w)) {
            defText_.insert(key, b->text());
            defIcon_.insert(key, b->icon());
        }
    }
    if (auto *b = qobject_cast<QAbstractButton *>(w)) defTip_.insert(w, b->toolTip());
    connect(w, &QObject::destroyed, this, [this, w, key] {
        state_.remove(w);
        defTip_.remove(w);
        QList<QPointer<QWidget>> &l = widgets_[key];
        l.removeAll(nullptr);
        l.removeAll(QPointer<QWidget>(w));
    });
    applyWidget(w);
}

void Manager::adopt(QWidget *w) { registerWidget(w); }

static bool customHideable(QObject *w) { return w->metaObject()->indexOfMethod("setCustomHidden(bool,bool)") >= 0; }

bool Manager::eventFilter(QObject *o, QEvent *e)
{
    switch (e->type()) {
    case QEvent::Polish:
        if (o->isWidgetType() && o->property("uiKey").isValid()) registerWidget(static_cast<QWidget *>(o));
        break;
    case QEvent::ShowToParent:
    case QEvent::HideToParent: {
        if (forcing_ || !o->isWidgetType()) break;
        auto it = state_.find(static_cast<QWidget *>(o));
        if (it == state_.end()) break;
        it->appVisible = e->type() == QEvent::ShowToParent;
        if (it->appVisible && !edit_ && isHidden(o->property("uiKey").toString()) && !customHideable(o)) {
            it->forced = true;
            auto *w = static_cast<QWidget *>(o);
            ++forcing_;
            w->hide();
            --forcing_;
        }
        break;
    }
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonRelease:
    case QEvent::MouseButtonDblClick:
    case QEvent::ContextMenu: {
        if (!edit_ || !main_ || !o->isWidgetType()) break;
        auto *w = static_cast<QWidget *>(o);
        if (w->window() != main_->window()) break;
        if (editorPanel_ && (w == editorPanel_ || editorPanel_->isAncestorOf(w))) break;
        if (e->type() == QEvent::MouseButtonPress) {
            const QString key = keyOf(w);
            if (!key.isEmpty()) emit itemClicked(key, static_cast<QMouseEvent *>(e)->button() == Qt::RightButton);
        }
        return true;   // szerkesztés közben a felület nem működik (nem indul el véletlenül semmi)
    }
    default:
        break;
    }
    return false;
}

void Manager::applyWidget(QWidget *w)
{
    auto it = state_.find(w);
    if (it == state_.end()) return;
    const QString key = w->property("uiKey").toString();
    const bool hidden = isHidden(key);
    if (customHideable(w)) {
        QMetaObject::invokeMethod(w, "setCustomHidden", Q_ARG(bool, hidden && !edit_), Q_ARG(bool, hidden && edit_));
    } else {
        if (hidden && !edit_) {
            if (!it->forced) {
                it->forced = true;
                ++forcing_;
                w->hide();
                --forcing_;
            }
        } else if (it->forced) {
            it->forced = false;
            ++forcing_;
            w->setVisible(it->appVisible);
            --forcing_;
        }
        // Szerkesztés közben a rejtett elem halványan látszik (vissza lehessen kapcsolni).
        const bool dim = hidden && edit_;
        auto *eff = qobject_cast<QGraphicsOpacityEffect *>(w->graphicsEffect());
        if (dim && !eff) {
            eff = new QGraphicsOpacityEffect(w);
            eff->setOpacity(0.32);
            eff->setObjectName(QStringLiteral("uicDim"));
            w->setGraphicsEffect(eff);
        } else if (!dim && eff && eff->objectName() == QLatin1String("uicDim")) {
            w->setGraphicsEffect(nullptr);
        }
    }
    // Gomb: ikon, felirat, megjelenés.
    auto *b = qobject_cast<QAbstractButton *>(w);
    if (!b) return;
    const int idx = entryIndex_.value(key, -1);
    const bool textual = idx >= 0 && (entries_[idx].flags & Textual);
    const QString spec = icon(key);
    QIcon ic = defIcon_.value(key);
    if (spec == QLatin1String("none")) ic = QIcon();
    else if (spec.startsWith(QLatin1String("builtin:"))) ic = builtinIcon(spec.mid(8));
    else if (spec.startsWith(QLatin1String("file:"))) ic = QIcon(spec.mid(5));
    const int st = textual ? style(key) : 0;
    const QString label = textual && !text(key).isEmpty() ? text(key) : defText_.value(key);
    if (st == 2) ic = QIcon();
    const bool iconOnly = idx >= 0 && (entries_[idx].flags & IconOnly);
    if (!spec.isEmpty() || st != 0 || textual || iconOnly) b->setIcon(ic);
    if (textual) {
        b->setText(st == 1 && !ic.isNull() ? QString() : label);
        const QString tip = defTip_.value(w);
        b->setToolTip(st == 1 ? (tip.isEmpty() ? label : label + QStringLiteral("\n") + tip) : tip);
        b->setAccessibleName(label);
    }
    if (auto *tb = qobject_cast<QToolButton *>(b))
        if (!ic.isNull() && tb->toolButtonStyle() == Qt::ToolButtonTextOnly)
            tb->setToolButtonStyle(b->text().isEmpty() ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
}

void Manager::applyKey(const QString &key)
{
    for (const QPointer<QWidget> &w : widgets_.value(key))
        if (w) applyWidget(w);
}

void Manager::applyAll()
{
    for (auto it = widgets_.cbegin(); it != widgets_.cend(); ++it) applyKey(it.key());
    emit changed();
}

void Manager::setEditMode(bool on)
{
    if (edit_ == on) return;
    edit_ = on;
    applyAll();
    emit editModeChanged(on);
}

// ---- Profilok ----

static QString settingsKey(const QString &id) { return QStringLiteral("uiCustom/p_") + id; }

void Manager::load()
{
    QSettings s;
    order_ = s.value(QStringLiteral("uiCustom/order")).toStringList();
    for (const QString &builtin : {QStringLiteral("full"), QStringLiteral("simple")})
        if (!order_.contains(builtin)) order_.prepend(builtin);
    order_.removeDuplicates();
    // A két gyári elöl.
    order_.removeAll(QStringLiteral("full"));
    order_.removeAll(QStringLiteral("simple"));
    order_.prepend(QStringLiteral("simple"));
    order_.prepend(QStringLiteral("full"));
    for (const QString &id : std::as_const(order_)) {
        Prof p;
        const QJsonObject o = QJsonDocument::fromJson(s.value(settingsKey(id)).toByteArray()).object();
        p.name = o.value(QStringLiteral("name")).toString();
        for (const QJsonValue &v : o.value(QStringLiteral("hide")).toArray()) p.hidden.insert(v.toString());
        for (const QJsonValue &v : o.value(QStringLiteral("show")).toArray()) p.shown.insert(v.toString());
        p.icons = o.value(QStringLiteral("icons")).toObject().toVariantMap();
        p.styles = o.value(QStringLiteral("styles")).toObject().toVariantMap();
        p.texts = o.value(QStringLiteral("texts")).toObject().toVariantMap();
        profiles_.insert(id, p);
    }
    current_ = s.value(QStringLiteral("uiCustom/current"), QStringLiteral("full")).toString();
    if (!profiles_.contains(current_)) current_ = QStringLiteral("full");
}

void Manager::reload()
{
    if (edit_) setEditMode(false);
    profiles_.clear();
    order_.clear();
    load();
    applyAll();
    emit profileChanged();
}

void Manager::save(const QString &id) const
{
    QSettings s;
    s.setValue(QStringLiteral("uiCustom/order"), order_);
    s.setValue(QStringLiteral("uiCustom/current"), current_);
    const Prof *p = profC(id);
    if (!p) {
        s.remove(settingsKey(id));
        return;
    }
    QJsonObject o;
    o.insert(QStringLiteral("name"), p->name);
    o.insert(QStringLiteral("hide"), QJsonArray::fromStringList(QStringList(p->hidden.begin(), p->hidden.end())));
    o.insert(QStringLiteral("show"), QJsonArray::fromStringList(QStringList(p->shown.begin(), p->shown.end())));
    o.insert(QStringLiteral("icons"), QJsonObject::fromVariantMap(p->icons));
    o.insert(QStringLiteral("styles"), QJsonObject::fromVariantMap(p->styles));
    o.insert(QStringLiteral("texts"), QJsonObject::fromVariantMap(p->texts));
    s.setValue(settingsKey(id), QJsonDocument(o).toJson(QJsonDocument::Compact));
}

Manager::Prof &Manager::prof(const QString &id) { return profiles_[id]; }
const Manager::Prof *Manager::profC(const QString &id) const
{
    auto it = profiles_.constFind(id);
    return it == profiles_.constEnd() ? nullptr : &*it;
}

QStringList Manager::profiles() const { return order_; }

QString Manager::profileName(const QString &id) const
{
    const Prof *p = profC(id);
    if (p && !p->name.isEmpty()) return p->name;
    if (id == QLatin1String("full")) return TR("Teljes");
    if (id == QLatin1String("simple")) return TR("Egyszerű");
    return id;
}

void Manager::setCurrent(const QString &id)
{
    if (!profiles_.contains(id) || id == current_) return;
    current_ = id;
    save(id);
    applyAll();
    emit profileChanged();
}

void Manager::cycleProfile()
{
    const int i = int(order_.indexOf(current_));
    setCurrent(order_.value((i + 1) % qMax<int>(1, order_.size())));
}

// A gyári rejtés: az „Egyszerű” profilban a SimpleHidden jelű elemek (és amit a profil kifejezetten megmutat, az nem).
bool Manager::isHidden(const QString &key) const
{
    const Prof *p = profC(current_);
    if (!p) return false;
    if (p->hidden.contains(key)) return true;
    if (p->shown.contains(key)) return false;
    if (current_ != QLatin1String("simple")) return false;
    const int idx = entryIndex_.value(key, -1);
    return idx >= 0 && (entries_[idx].flags & SimpleHidden);
}

QSet<QString> Manager::hiddenOf(const QString &id) const
{
    QSet<QString> out;
    const QString keep = current_;
    const_cast<Manager *>(this)->current_ = id;
    for (const Entry &e : entries_)
        if (isHidden(e.key)) out.insert(e.key);
    const_cast<Manager *>(this)->current_ = keep;
    return out;
}

void Manager::setHidden(const QString &key, bool hidden)
{
    Prof &p = prof(current_);
    if (hidden) {
        p.hidden.insert(key);
        p.shown.remove(key);
    } else {
        p.hidden.remove(key);
        p.shown.insert(key);
    }
    save(current_);
    applyKey(key);
    emit changed();
}

QString Manager::icon(const QString &key) const
{
    const Prof *p = profC(current_);
    return p ? p->icons.value(key).toString() : QString();
}
void Manager::setIcon(const QString &key, const QString &spec)
{
    Prof &p = prof(current_);
    if (spec.isEmpty()) p.icons.remove(key);
    else p.icons.insert(key, spec);
    save(current_);
    applyKey(key);
    emit changed();
}
int Manager::style(const QString &key) const
{
    const Prof *p = profC(current_);
    return p ? p->styles.value(key, 0).toInt() : 0;
}
void Manager::setStyle(const QString &key, int style)
{
    Prof &p = prof(current_);
    if (style == 0) p.styles.remove(key);
    else p.styles.insert(key, style);
    save(current_);
    applyKey(key);
    emit changed();
}
QString Manager::text(const QString &key) const
{
    const Prof *p = profC(current_);
    return p ? p->texts.value(key).toString() : QString();
}
void Manager::setText(const QString &key, const QString &text)
{
    Prof &p = prof(current_);
    if (text.isEmpty() || text == defText_.value(key)) p.texts.remove(key);
    else p.texts.insert(key, text);
    save(current_);
    applyKey(key);
    emit changed();
}
QString Manager::defaultText(const QString &key) const { return defText_.value(key); }
QIcon Manager::defaultIcon(const QString &key) const { return defIcon_.value(key); }

QString Manager::createProfile(const QString &name, const QString &copyFrom)
{
    int n = 1;
    while (profiles_.contains(QStringLiteral("u%1").arg(n))) ++n;
    const QString id = QStringLiteral("u%1").arg(n);
    Prof p;
    if (const Prof *src = profC(copyFrom)) {
        p = *src;
        p.hidden = hiddenOf(copyFrom);   // a gyári rejtések is (az „Egyszerű” másolata)
        p.shown.clear();
    }
    p.name = name;
    profiles_.insert(id, p);
    order_ << id;
    save(id);
    return id;
}

void Manager::renameProfile(const QString &id, const QString &name)
{
    prof(id).name = name;
    save(id);
    emit profileChanged();
}

void Manager::deleteProfile(const QString &id)
{
    if (id == QLatin1String("full") || id == QLatin1String("simple")) return;
    profiles_.remove(id);
    order_.removeAll(id);
    if (current_ == id) current_ = QStringLiteral("full");
    save(id);
    applyAll();
    emit profileChanged();
}

void Manager::resetProfile(const QString &id)
{
    Prof &p = prof(id);
    const QString name = p.name;
    p = Prof();
    p.name = name;
    save(id);
    if (id == current_) applyAll();
    emit profileChanged();
}

QString Manager::storeIconFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QByteArray data = f.readAll();
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/ui-icons");
    QDir().mkpath(dir);
    const QString target = dir + QLatin1Char('/') + QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha1).toHex().left(16))
                           + QLatin1Char('.') + QFileInfo(path).suffix().toLower();
    if (!QFile::exists(target)) {
        QFile out(target);
        if (!out.open(QIODevice::WriteOnly)) return {};
        out.write(data);
    }
    return target;
}

// Exportálás: a saját képek a fájlba ágyazva (másik gépen is meglegyenek).
bool Manager::exportProfile(const QString &id, const QString &path, QString *err) const
{
    const Prof *p = profC(id);
    if (!p) return false;
    QJsonObject o;
    o.insert(QStringLiteral("eterUiProfile"), 1);
    o.insert(QStringLiteral("name"), profileName(id));
    const QSet<QString> hidden = hiddenOf(id);
    o.insert(QStringLiteral("hide"), QJsonArray::fromStringList(QStringList(hidden.begin(), hidden.end())));
    QJsonObject icons, files;
    for (auto it = p->icons.cbegin(); it != p->icons.cend(); ++it) {
        const QString spec = it.value().toString();
        if (spec.startsWith(QLatin1String("file:"))) {
            QFile f(spec.mid(5));
            if (!f.open(QIODevice::ReadOnly)) continue;
            files.insert(it.key(), QJsonObject{{QStringLiteral("suffix"), QFileInfo(f.fileName()).suffix()},
                                               {QStringLiteral("data"), QString::fromLatin1(f.readAll().toBase64())}});
        } else {
            icons.insert(it.key(), spec);
        }
    }
    o.insert(QStringLiteral("icons"), icons);
    o.insert(QStringLiteral("iconFiles"), files);
    o.insert(QStringLiteral("styles"), QJsonObject::fromVariantMap(p->styles));
    o.insert(QStringLiteral("texts"), QJsonObject::fromVariantMap(p->texts));
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        if (err) *err = f.errorString();
        return false;
    }
    f.write(QJsonDocument(o).toJson());
    return true;
}

QString Manager::importProfile(const QString &path, QString *err)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        if (err) *err = f.errorString();
        return {};
    }
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    if (o.value(QStringLiteral("eterUiProfile")).toInt() != 1) {
        if (err) *err = TR("Ez nem az Éter felületprofil-fájlja.");
        return {};
    }
    const QString id = createProfile(o.value(QStringLiteral("name")).toString(TR("Importált")), QString());
    Prof &p = prof(id);
    for (const QJsonValue &v : o.value(QStringLiteral("hide")).toArray()) p.hidden.insert(v.toString());
    p.icons = o.value(QStringLiteral("icons")).toObject().toVariantMap();
    const QJsonObject files = o.value(QStringLiteral("iconFiles")).toObject();
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/ui-icons");
    QDir().mkpath(dir);
    for (auto it = files.constBegin(); it != files.constEnd(); ++it) {
        const QByteArray data = QByteArray::fromBase64(it.value().toObject().value(QStringLiteral("data")).toString().toLatin1());
        QString suffix = it.value().toObject().value(QStringLiteral("suffix")).toString().toLower();
        if (!QRegularExpression(QStringLiteral("^[a-z0-9]{1,5}$")).match(suffix).hasMatch()) suffix = QStringLiteral("png");
        const QString target = dir + QLatin1Char('/')
                               + QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha1).toHex().left(16))
                               + QLatin1Char('.') + suffix;
        QFile out(target);
        if (out.open(QIODevice::WriteOnly)) {
            out.write(data);
            p.icons.insert(it.key(), QStringLiteral("file:") + target);
        }
    }
    // Csak a beépített és a fájl-ikon fogadható el (más érték: eredeti).
    for (auto it = p.icons.begin(); it != p.icons.end();) {
        const QString s = it.value().toString();
        if (s == QLatin1String("none") || s.startsWith(QLatin1String("file:")) || s.startsWith(QLatin1String("builtin:"))) ++it;
        else it = p.icons.erase(it);
    }
    p.styles = o.value(QStringLiteral("styles")).toObject().toVariantMap();
    p.texts = o.value(QStringLiteral("texts")).toObject().toVariantMap();
    save(id);
    emit profileChanged();
    return id;
}

} // namespace uic
