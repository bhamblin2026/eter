#include "ember/ConsoleControl.h"

#include "core/ErrorLog.h"
#include "core/StationTime.h"
#include "i18n.h"
#include "midi/MidiControl.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>
#include <algorithm>
#include <cmath>

namespace {
const QString kArea = QStringLiteral("Keverőpult");
constexpr int kLog = 1000, kMaxRows = 300;
bool isFader(const QString &action) { return action.startsWith(QLatin1String("fstart_")); }
} // namespace

// A műveletek a MIDI-vezérlőkével közösek; hangerő nincs köztük: a pult maga szabályozza a hangot.
QVector<ConsoleControl::Choice> ConsoleControl::actions()
{
    QVector<Choice> out;
    const QVector<MidiControl::Action> all = MidiControl::actions();
    for (const bool mic : {false, true})                        // előbb a lejátszók faderei, utánuk a mikrofoné
        for (const MidiControl::Action &a : all)
            if (a.kind == MidiControl::FaderStart && (a.id == QLatin1String("fstart_mic")) == mic) out.push_back({a.id, a.label, true});
    for (const MidiControl::Action &a : all)
        if (a.kind == MidiControl::Button) out.push_back({a.id, a.id == QLatin1String("next") ? TR("Következő") : a.label, false});
    return out;
}

QVector<ConsoleControl::Choice> ConsoleControl::states()
{
    QVector<Choice> out;
    for (const char *l : {"a", "b", "c"}) {
        const QString k = QLatin1String(l), n = k.toUpper();
        out.push_back({QStringLiteral("playing_") + k, TR("%1 lejátszó szól").arg(n)});
        out.push_back({QStringLiteral("ready_") + k, TR("%1 lejátszó készen áll").arg(n)});
    }
    out.push_back({QStringLiteral("mic"), TR("Mikrofon (ON AIR)")});
    out.push_back({QStringLiteral("cart"), TR("A cartwall szól")});
    out.push_back({QStringLiteral("auto"), TR("Automata üzemmód")});
    out.push_back({QStringLiteral("warn"), TR("Közeleg az elem vége")});
    out.push_back({QStringLiteral("title"), TR("A szóló elem címe"), true});
    out.push_back({QStringLiteral("artist"), TR("A szóló elem előadója"), true});
    out.push_back({QStringLiteral("remain"), TR("A szóló elemből hátralévő idő"), true});
    out.push_back({QStringLiteral("next"), TR("A következő elem címe"), true});
    for (const char *l : {"a", "b", "c"}) out.push_back({QStringLiteral("title_") + QLatin1String(l), TR("%1 lejátszó: az elem címe").arg(QString(QLatin1String(l)).toUpper()), true});
    return out;
}

static QString labelIn(const QVector<ConsoleControl::Choice> &v, const QString &id)
{
    for (const ConsoleControl::Choice &c : v)
        if (c.id == id) return c.label;
    return id;
}
QString ConsoleControl::actionLabel(const QString &id) { return labelIn(actions(), id); }
QString ConsoleControl::stateLabel(const QString &id) { return labelIn(states(), id); }
QString ConsoleControl::whenLabel(const QString &w)
{
    return w == QLatin1String("hold") ? TR("nyit és zár") : w == QLatin1String("off") ? TR("kikapcsolódik") : TR("bekapcsolódik");
}
QString ConsoleControl::howLabel(const QString &h)
{
    return h == QLatin1String("text") ? TR("szöveg") : h == QLatin1String("blink") ? TR("villog") : TR("világít");
}

ConsoleControl::ConsoleControl(QObject *parent) : QObject(parent)
{
    client_ = new EmberClient(this);
    load();
    connect(client_, &EmberClient::valueChanged, this, &ConsoleControl::onValue);
    connect(client_, &EmberClient::triggered, this, &ConsoleControl::onTrigger);
    connect(client_, &EmberClient::treeChanged, this, [this] {
        baseline();
        emit statusChanged();
    });
    connect(client_, &EmberClient::stateChanged, this, [this] {
        const EmberClient::State s = client_->state();
        if (s == EmberClient::Reading) {
            sent_.fill({});
        } else if (s == EmberClient::Ready) {
            baseline();
            const QString name = client_->deviceName().isEmpty() ? host_ : client_->deviceName();
            note(TR("Kapcsolódva: %1").arg(name), TR("%1 jel beolvasva, semmi nem indult el").arg(client_->parameterCount()), 1);
            elog::info(kArea, TR("Kapcsolódva: %1 (%2 jel)").arg(name).arg(client_->parameterCount()));
            lost_ = false;
        } else if (s == EmberClient::Waiting) {
            state_.fill(-1);
            sent_.fill({});
            if (!lost_) {                                       // újrapróbálkozásonként nem ismételjük
                lost_ = true;
                note(TR("Nincs kapcsolat: %1").arg(client_->error()), TR("Semmi nem állt le; újrapróbálkozás 5 másodpercenként"), 2);
                elog::warning(kArea, TR("Nincs kapcsolat a pulttal (%1): %2").arg(host_, client_->error()));
            }
        }
        emit statusChanged();
    });
    feed_.setInterval(100);
    connect(&feed_, &QTimer::timeout, this, [this] {
        ++blink_;
        sendFeedback(false);
    });
    feed_.start();
    if (enabled_ && !host_.isEmpty()) client_->open(host_, port_);
}

ConsoleControl::~ConsoleControl()
{
    client_->disconnect(this);
    lampsOff();                                                 // a kapcsolat zárása megvárja, hogy kiérjen
}

// ---------------------------------------------------------------- Beállítások

void ConsoleControl::load()
{
    QSettings s;
    enabled_ = s.value(QStringLiteral("console/enabled"), false).toBool();
    host_ = s.value(QStringLiteral("console/host")).toString();
    port_ = std::clamp(s.value(QStringLiteral("console/port"), 9000).toInt(), 1, 65535);
    dryRun_ = s.value(QStringLiteral("console/dryRun"), false).toBool();
    faderEnds_ = s.value(QStringLiteral("console/faderEnds"), true).toBool();
    Profile p;
    if (fromJson(QJsonDocument::fromJson(s.value(QStringLiteral("console/profile")).toByteArray()).object(), &p, nullptr)) p_ = p;
    state_ = QVector<int>(p_.bindings.size(), -1);
    sent_ = QVector<QVariant>(p_.feedbacks.size());
    wantedChanged();
}

void ConsoleControl::save()
{
    QSettings().setValue(QStringLiteral("console/profile"), QJsonDocument(toJson(p_)).toJson(QJsonDocument::Compact));
}

void ConsoleControl::setConnection(bool enabled, const QString &host, int port)
{
    const bool same = enabled == enabled_ && host.trimmed() == host_ && port == port_;
    if (same && (!enabled || client_->state() != EmberClient::Off)) return;
    lampsOff();
    enabled_ = enabled;
    host_ = host.trimmed();
    port_ = port;
    QSettings s;
    s.setValue(QStringLiteral("console/enabled"), enabled_);
    s.setValue(QStringLiteral("console/host"), host_);
    s.setValue(QStringLiteral("console/port"), port_);
    lost_ = false;
    state_.fill(-1);
    sent_.fill({});
    if (enabled_ && !host_.isEmpty()) client_->open(host_, port_);
    else client_->close();
    emit statusChanged();
}

void ConsoleControl::setDryRun(bool on)
{
    if (on == dryRun_) return;
    dryRun_ = on;
    QSettings().setValue(QStringLiteral("console/dryRun"), on);
    note(on ? TR("Próbaüzem be") : TR("Próbaüzem ki"), on ? TR("A jelek csak a naplóba kerülnek") : TR("A jelek élesben működnek"));
    emit statusChanged();
}

void ConsoleControl::setFaderEnds(bool on)
{
    faderEnds_ = on;
    QSettings().setValue(QStringLiteral("console/faderEnds"), on);
}

void ConsoleControl::setProfile(const Profile &p)
{
    // Az elengedett lámpák ne maradjanak égve.
    for (int n = 0; n < p_.feedbacks.size(); ++n) {
        const Feedback &f = p_.feedbacks[n];
        const bool kept = std::any_of(p.feedbacks.begin(), p.feedbacks.end(), [&](const Feedback &o) { return o.key == f.key; });
        if (!kept && sent_.value(n).isValid()) client_->write(f.key, f.how == QLatin1String("text") ? QVariant(QString()) : QVariant(false));
    }
    p_ = p;
    state_ = QVector<int>(p_.bindings.size(), -1);
    sent_ = QVector<QVariant>(p_.feedbacks.size());
    save();
    wantedChanged();
    baseline();
    emit profileChanged();
}

void ConsoleControl::wantedChanged()
{
    QSet<QString> k;
    for (const Binding &b : std::as_const(p_.bindings)) k.insert(b.key);
    for (const Feedback &f : std::as_const(p_.feedbacks)) k.insert(f.key);
    client_->setWanted(k);
}

QJsonObject ConsoleControl::toJson(const Profile &p)
{
    QJsonArray b, f;
    for (const Binding &x : p.bindings) {
        QJsonObject o{{"signal", x.key}, {"label", x.label}, {"when", x.when}, {"action", x.action}};
        if (x.invert) o.insert("invert", true);
        if (!std::isnan(x.above)) o.insert("above", x.above);
        b.append(o);
    }
    for (const Feedback &x : p.feedbacks) f.append(QJsonObject{{"state", x.state}, {"how", x.how}, {"signal", x.key}, {"label", x.label}});
    return {{"format", "eter-console-profile"}, {"version", 1}, {"protocol", "ember+"}, {"name", p.name}, {"bindings", b}, {"feedbacks", f}};
}

bool ConsoleControl::fromJson(const QJsonObject &o, Profile *p, QString *error)
{
    auto fail = [error](const QString &e) {
        if (error) *error = e;
        return false;
    };
    if (o.value("format").toString() != QLatin1String("eter-console-profile")) return fail(TR("Ez nem Éter pultprofil."));
    if (o.value("version").toInt() > 1) return fail(TR("A profilt az Éter újabb változata mentette."));
    QSet<QString> acts, sts;
    for (const Choice &c : actions()) acts.insert(c.id);
    for (const Choice &c : states()) sts.insert(c.id);
    Profile out;
    out.name = o.value("name").toString().left(80);
    for (const QJsonValue &v : o.value("bindings").toArray()) {
        const QJsonObject x = v.toObject();
        Binding b;
        b.key = x.value("signal").toString().left(500);
        b.label = x.value("label").toString().left(200);
        b.action = x.value("action").toString();
        b.when = isFader(b.action) ? QStringLiteral("hold") : x.value("when").toString() == QLatin1String("off") ? QStringLiteral("off") : QStringLiteral("on");
        b.invert = x.value("invert").toBool();
        if (x.value("above").isDouble()) b.above = x.value("above").toDouble();
        if (!b.key.isEmpty() && acts.contains(b.action) && out.bindings.size() < kMaxRows) out.bindings << b;
    }
    for (const QJsonValue &v : o.value("feedbacks").toArray()) {
        const QJsonObject x = v.toObject();
        Feedback f;
        f.state = x.value("state").toString();
        f.key = x.value("signal").toString().left(500);
        f.label = x.value("label").toString().left(200);
        f.how = x.value("how").toString();
        for (const Choice &c : states())
            if (c.id == f.state) f.how = c.other ? QStringLiteral("text") : f.how == QLatin1String("blink") ? QStringLiteral("blink") : QStringLiteral("steady");
        if (!f.key.isEmpty() && sts.contains(f.state) && out.feedbacks.size() < kMaxRows) out.feedbacks << f;
    }
    if (const QString why = checked(out); !why.isEmpty()) return fail(why);
    *p = out;
    return true;
}

QString ConsoleControl::checked(const Profile &p)
{
    // Ugyanaz a jel nem lehet egyszerre lámpa és gomb: az Éter a saját jelzésére indítana el valamit.
    QSet<QString> lamps;
    for (const Feedback &f : p.feedbacks) {
        if (lamps.contains(f.key)) return TR("„%1”: egy jelre csak egy visszajelzés kerülhet.").arg(f.label);
        lamps.insert(f.key);
    }
    for (const Binding &b : p.bindings)
        if (lamps.contains(b.key)) return TR("„%1”: ugyanaz a jel nem lehet vezérlés és visszajelzés is.").arg(b.label);
    return {};
}

QString ConsoleControl::statusText() const
{
    if (!enabled_) return TR("Kikapcsolva");
    if (host_.isEmpty()) return TR("Add meg a pult címét");
    switch (client_->state()) {
    case EmberClient::Ready:
        return client_->truncated() ? TR("Kapcsolódva · %1 jel (a pultnak több is van)").arg(client_->parameterCount())
                                    : TR("Kapcsolódva · %1 jel").arg(client_->parameterCount());
    case EmberClient::Reading: return TR("Kapcsolódva · a jelek beolvasása… %1").arg(client_->parameterCount());
    case EmberClient::Connecting: return client_->error().isEmpty() ? TR("Kapcsolódás…") : TR("Nincs kapcsolat: %1").arg(client_->error());
    case EmberClient::Waiting: return TR("Nincs kapcsolat: %1").arg(client_->error());
    default: return TR("Kikapcsolva");
    }
}

// ---------------------------------------------------------------- A pult → az Éter

int ConsoleControl::activeOf(const Binding &b, const ember::Item *i, int was)
{
    if (!i || !i->value.isValid() || !i->reallyOnline() || i->type == ember::TTrigger) return -1;
    bool on = false;
    const QVariant &v = i->value;
    if (v.typeId() == QMetaType::Bool) {
        on = v.toBool();
    } else if (v.typeId() == QMetaType::LongLong || v.typeId() == QMetaType::Double) {
        const double f = i->type != ember::TEnum && i->factor > 1 ? i->factor : 1.0;
        const double x = v.toDouble() / f;
        const double lo = i->minimum.isValid() ? i->minimum.toDouble() / f : 0.0, hi = i->maximum.isValid() ? i->maximum.toDouble() / f : lo;
        const double span = std::isfinite(hi - lo) && hi > lo ? hi - lo : 0.0;
        const bool level = i->type == ember::TReal || (i->type == ember::TInteger && span > 8);
        // Szintnél a tartomány alsó 5 %-a fölött nyitott; kapcsolónál (0/1, felsorolás) a nulla fölött.
        const double limit = !std::isnan(b.above) ? b.above : level ? lo + span * 0.05 : 0.0;
        // A határon remegő fader ne kapcsolgasson.
        const double slack = level ? span * 0.01 : 0.0;
        on = was == 1 ? x > limit - slack : x > limit;
    } else {
        const QString s = v.toString().trimmed().toLower();
        on = !s.isEmpty() && s != QLatin1String("0") && s != QLatin1String("off") && s != QLatin1String("false");
    }
    return on != b.invert ? 1 : 0;
}

int ConsoleControl::activeNow(const Binding &b) const
{
    if (!client_->connected()) return -1;
    return activeOf(b, client_->find(b.key), -1);
}

// Az eddig ismeretlen jelek mostani állása a kiindulópont: ettől semmi nem indul el.
void ConsoleControl::baseline()
{
    if (!client_->connected()) return;
    for (int n = 0; n < p_.bindings.size(); ++n)
        if (state_[n] < 0) state_[n] = activeOf(p_.bindings[n], client_->find(p_.bindings[n].key), -1);
}

void ConsoleControl::onValue(const ember::Item *i, const QVariant &before)
{
    if (!i->readable()) return;
    QString key;                                                // csak akkor kell, ha változás volt
    bool bound = false;
    for (int n = 0; n < p_.bindings.size(); ++n) {
        const Binding &b = p_.bindings[n];
        if (key.isEmpty()) key = EmberClient::keyOf(i);
        if (b.key != key) continue;
        bound = true;
        const int was = state_[n], now = activeOf(b, i, was);
        state_[n] = now;
        if (was < 0 || now < 0 || now == was) continue;
        act(b, now == 1, QStringLiteral("%1: %2").arg(EmberClient::labelOf(i), ember::valueText(i)));
    }
    if (bound || !before.isValid() || client_->state() != EmberClient::Ready) return;
    // A nem használt gombok a naplóban halványan: így derül ki, melyik jel mit ad. A szintek nem: azok elárasztanák.
    if (i->type != ember::TBoolean && i->type != ember::TEnum) return;
    for (const Feedback &f : std::as_const(p_.feedbacks))
        if (f.key == key || (key.isEmpty() && f.key == EmberClient::keyOf(i))) return;     // a saját lámpánk visszhangja
    note(QStringLiteral("%1: %2").arg(EmberClient::labelOf(i), ember::valueText(i)), TR("nincs hozzárendelve"), -1);
}

void ConsoleControl::onTrigger(const ember::Item *i)
{
    const QString key = EmberClient::keyOf(i);
    bool bound = false;
    const QVector<Binding> all = p_.bindings;
    for (const Binding &b : all)
        if (b.key == key && !isFader(b.action)) {
            bound = true;
            act(b, true, EmberClient::labelOf(i));
        }
    if (!bound) note(EmberClient::labelOf(i), TR("nincs hozzárendelve"), -1);
}

void ConsoleControl::act(const Binding &b, bool on, const QString &what)
{
    const bool fader = b.when == QLatin1String("hold");
    if (!fader && on != (b.when != QLatin1String("off"))) return;
    QString did = actionLabel(b.action);
    if (fader) did += on ? TR(" → nyit") : TR(" → zár");
    if (holds_ > 0) {
        note(what, TR("nem hajtódott végre: a hozzárendelő ablak figyel"), -1);
        return;
    }
    if (dryRun_) {
        note(what, TR("próbaüzem: %1").arg(did), -1);
        return;
    }
    note(what, did, 1);
    if (fader) emit faderStart(b.action, on);
    else emit buttonPressed(b.action);
}

void ConsoleControl::hold(bool on) { holds_ = std::max(0, holds_ + (on ? 1 : -1)); }

// ---------------------------------------------------------------- Az Éter → a pult

QString ConsoleControl::nowText(const Feedback &f) const
{
    if (!stateValue) return {};
    const QVariant v = stateValue(f.state);
    return f.how == QLatin1String("text") ? v.toString() : v.toBool() ? (f.how == QLatin1String("blink") ? TR("villog") : TR("be")) : TR("ki");
}

void ConsoleControl::sendFeedback(bool all)
{
    if (!client_->connected() || !stateValue || p_.feedbacks.isEmpty()) return;
    for (int n = 0; n < p_.feedbacks.size(); ++n) {
        const Feedback &f = p_.feedbacks[n];
        QVariant v = stateValue(f.state);
        if (f.how == QLatin1String("text")) v = v.toString().left(64);
        else v = v.toBool() && (f.how != QLatin1String("blink") || (blink_ / 5) % 2 == 0);
        if (!all && sent_[n].isValid() && sent_[n] == v) continue;
        if (client_->write(f.key, v)) sent_[n] = v;
    }
}

void ConsoleControl::lampsOff()
{
    if (!client_->connected()) return;
    for (int n = 0; n < p_.feedbacks.size(); ++n)
        if (sent_[n].isValid()) client_->write(p_.feedbacks[n].key, p_.feedbacks[n].how == QLatin1String("text") ? QVariant(QString()) : QVariant(false));
    sent_.fill({});
}

// ---------------------------------------------------------------- Napló

void ConsoleControl::note(const QString &what, const QString &did, int level)
{
    log_.push_back({eter::wallNow(), what, did, level});
    if (log_.size() > kLog) log_.remove(0, log_.size() - kLog);
    emit logged();
}

void ConsoleControl::clearLog()
{
    log_.clear();
    emit logged();
}
