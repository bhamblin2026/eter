// Keverőpult (Beállítások → Keverőpult): a pult Ember+ jelei a program műveleteihez rendelhetők, és a program állapota
// visszajelezhető a pult lámpáira, felirataira. Gépenként tárolódik; egy gép egy pultot kezel. A hozzárendelések fájlba
// menthetők (pultprofil). Kapcsolódáskor semmi nem indul el: csak a kapcsolat alatt látott változás számít.
#pragma once

#include "ember/EmberClient.h"

#include <QDateTime>
#include <QJsonObject>
#include <functional>
#include <limits>

class ConsoleControl : public QObject {
    Q_OBJECT
public:
    // A pult egy jele → művelet. when: „hold” (nyit és zár, a fader-indításhoz), „on” (bekapcsolódik), „off” (kikapcsolódik).
    struct Binding {
        QString key, label, when = QStringLiteral("on"), action;
        bool invert = false;
        double above = std::numeric_limits<double>::quiet_NaN();   // szám: efölött számít nyitottnak; NaN: magától
    };
    // A program egy állapota → a pult egy jele. how: „steady”, „blink”, „text”.
    struct Feedback {
        QString state, how = QStringLiteral("steady"), key, label;
    };
    struct Choice {
        QString id, label;
        bool other = false;             // műveletnél: nyit és zár (fader-indítás); állapotnál: szöveg
    };
    struct Entry {
        QDateTime at;
        QString what, did;
        int level = 0;                  // 0 semleges, 1 rendben, 2 hiba, −1 halvány (nincs hozzárendelve)
    };
    struct Profile {
        QString name;
        QVector<Binding> bindings;
        QVector<Feedback> feedbacks;
    };

    explicit ConsoleControl(QObject *parent = nullptr);
    ~ConsoleControl() override;
    static QVector<Choice> actions();
    static QVector<Choice> states();
    static QString actionLabel(const QString &id);
    static QString stateLabel(const QString &id);
    static QString whenLabel(const QString &when);
    static QString howLabel(const QString &how);

    EmberClient *client() const { return client_; }
    bool enabled() const { return enabled_; }
    QString host() const { return host_; }
    int port() const { return port_; }
    void setConnection(bool enabled, const QString &host, int port);    // menti és (újra)kapcsolódik
    bool dryRun() const { return dryRun_; }
    void setDryRun(bool on);
    bool faderEnds() const { return faderEnds_; }
    void setFaderEnds(bool on);
    QString statusText() const;

    const Profile &profile() const { return p_; }
    void setProfile(const Profile &p);                          // menti
    static QJsonObject toJson(const Profile &p);
    static bool fromJson(const QJsonObject &o, Profile *p, QString *error);
    static QString checked(const Profile &p);                   // miért nem jó (üres: rendben)

    // Nyitott-e a jel: −1 nem tudni (nincs kapcsolat, nincs ilyen jel, a jel nem él).
    int activeNow(const Binding &b) const;
    QString nowText(const Feedback &f) const;

    void hold(bool on);                                         // amíg a hozzárendelő ablak figyel, semmi nem indul el

    const QVector<Entry> &log() const { return log_; }
    void clearLog();
    void note(const QString &what, const QString &did, int level = 0);

    // A főablak adja: egy állapot értéke (igen/nem vagy szöveg).
    std::function<QVariant(const QString &state)> stateValue;

signals:
    void statusChanged();
    void profileChanged();
    void logged();
    void buttonPressed(const QString &actionId);
    void faderStart(const QString &actionId, bool open);

private:
    void load();
    void save();
    void wantedChanged();
    void baseline();
    void onValue(const ember::Item *i, const QVariant &before);
    void onTrigger(const ember::Item *i);
    static int activeOf(const Binding &b, const ember::Item *i, int was);
    void act(const Binding &b, bool on, const QString &what);
    void sendFeedback(bool all);
    void lampsOff();

    EmberClient *client_ = nullptr;
    bool enabled_ = false, dryRun_ = false, faderEnds_ = true, lost_ = false;
    int port_ = 9000, holds_ = 0;
    QString host_;
    Profile p_;
    QVector<int> state_;                                        // hozzárendelésenként: −1 nem tudni, 0 zárt, 1 nyitott
    QVector<QVariant> sent_;                                    // visszajelzésenként az utoljára elküldött érték
    QVector<Entry> log_;
    QTimer feed_;
    int blink_ = 0;
};
