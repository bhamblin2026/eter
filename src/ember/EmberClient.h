// Ember+ kliens („consumer”): hálózaton elérhető keverőpult jeleinek olvasása és írása. Saját megvalósítás a Lawo nyilvános
// leírása alapján (Ember+ Documentation: BER, Glow DTD, S101 keretezés). A pult maga sorolja fel a jeleit (fa); a kliens
// végigkérdezi, és utána a változásokról magától értesül. Minden a felület szálán fut: a forgalom kicsi.
#pragma once

#include <QByteArray>
#include <QElapsedTimer>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariant>
#include <QVector>
#include <map>
#include <memory>

class QTcpSocket;

namespace ember {

enum ParamType { TNone = 0, TInteger = 1, TReal = 2, TString = 3, TBoolean = 4, TTrigger = 5, TEnum = 6, TOctets = 7 };

struct Item {
    int number = 0;
    bool param = false;                 // jel (paraméter); különben mappa (node)
    Item *parent = nullptr;
    std::map<int, std::unique_ptr<Item>> children;
    QString identifier, description;
    QVariant value;                     // qint64, double, QString, bool, QByteArray; érvénytelen: még nem ismert
    int type = TNone;                   // amit a pult mond, ennek híján az érték fajtája
    int access = 1;                     // 1 olvasható, 2 írható, 3 mindkettő
    QVariant minimum, maximum;
    QStringList enums;
    int factor = 0;                     // egész érték osztója a kijelzéshez (például dB × 32)
    int stream = -1, streamFormat = -1, streamOffset = 0;
    bool online = true, asked = false, subscribed = false;

    QString name() const { return description.isEmpty() ? identifier : description; }
    bool reallyOnline() const { for (const Item *i = this; i; i = i->parent) if (!i->online) return false; return true; }
    bool readable() const { return access & 1; }
    bool writable() const { return access & 2; }
};

// Külön is tesztelhető részek
QByteArray frame(const QByteArray &payload);                    // S101: BOF, védett bájtok, CRC, EOF
quint16 crc(const QByteArray &data);
QByteArray encodeReal(double v);
double decodeReal(const uchar *p, qsizetype n);
QString valueText(const Item *i);                               // „igen”, „−6,0”, „ki” …

} // namespace ember

class EmberClient : public QObject {
    Q_OBJECT
public:
    enum State { Off, Connecting, Reading, Ready, Waiting };    // Waiting: megszakadt, újrapróbálkozás
    explicit EmberClient(QObject *parent = nullptr);
    ~EmberClient() override;

    void open(const QString &host, int port);
    void close();
    State state() const { return state_; }
    bool connected() const { return state_ == Reading || state_ == Ready; }
    QString error() const { return error_; }
    qint64 downMs() const { return down_.isValid() ? down_.elapsed() : 0; }     // mióta nincs kapcsolat
    void setRetryMs(int ms) { retryMs_ = ms; }

    const ember::Item *root() const { return root_.get(); }
    int parameterCount() const { return params_; }
    bool truncated() const { return truncated_; }               // a jelek száma elérte a korlátot
    QString deviceName() const;
    // A kulcs az azonosítókból áll („Faders/Fader_3/On”): a pult sorszámai kapcsolatonként változhatnak, az azonosítói nem.
    const ember::Item *find(const QString &key) const;
    static QString keyOf(const ember::Item *i);
    static QString labelOf(const ember::Item *i);               // a megjelenített név, a legfelső szint nélkül: „Fader 3 / On”
    void setWanted(const QSet<QString> &keys);                  // ezekhez vezető mappák olvasása előbb; ha folyam, feliratkozás
    bool write(const QString &key, const QVariant &v);          // a jel fajtájára alakítva; hamis: nincs ilyen, vagy nem írható

signals:
    void stateChanged();
    void treeChanged();                                         // új jelek, nevek (ritkítva)
    void valueChanged(const ember::Item *item, const QVariant &before);
    void triggered(const ember::Item *item);                    // „trigger” fajtájú jel

private:
    struct Tlv;
    static bool next(const uchar *&p, const uchar *end, Tlv *t, int depth = 0);
    void setState(State s, const QString &error = QString());
    void dropped(const QString &why);
    void newSocket();
    static void goodbye(QTcpSocket *s, bool wait);
    void onData();
    void onFrame(const QByteArray &f);
    void message(const QByteArray &ber);
    void element(ember::Item *parent, const Tlv &t, int depth);
    void contents(ember::Item *i, const Tlv &set);
    void collection(ember::Item *parent, const Tlv &t, int depth);
    void streams(const Tlv &t);
    void setValue(ember::Item *i, const QVariant &v);
    ember::Item *child(ember::Item *parent, int number, bool param, bool create);
    void ask(ember::Item *i);
    void pump();
    void sendBer(const QByteArray &ber);
    void sendCommand(ember::Item *i, int command);
    QByteArray wrapPath(const ember::Item *i, const QByteArray &contents, const QByteArray &childElement) const;
    void subscribeWanted();

    QTcpSocket *sock_ = nullptr;
    QString host_, error_;
    int port_ = 9000, retryMs_ = 5000;
    State state_ = Off;
    std::unique_ptr<ember::Item> root_;
    int params_ = 0, items_ = 0;
    bool truncated_ = false;
    QByteArray in_, multi_;
    bool inFrame_ = false, escape_ = false;
    qint64 rawLeft_ = -1;                                       // a védelem nélküli keretből hátralévő bájtok
    QVector<ember::Item *> queue_;
    QHash<ember::Item *, qint64> flying_;                       // elküldött kérdés → mikor
    QSet<QString> wanted_;
    QHash<int, QVector<ember::Item *>> byStream_;
    QElapsedTimer clock_, down_;
    qint64 lastRx_ = 0, lastPing_ = 0, lastNew_ = 0;
    QTimer retry_, tick_, tree_;
};
