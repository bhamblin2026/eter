// Elemek küldése egy másik Éternek (Transmit) a távoli szerkesztés kapcsolatán. A fogadó gépen a távoli szerkesztés legyen
// bekapcsolva, és a felhasználónak legyen „feltöltés” joga. A fájl darabokban megy, nyugtázva; az adatok vele.
#pragma once
#include "core/ItemPackage.h"
#include "net/Remote.h"

#include <QFile>
#include <memory>

class ItemSender : public QObject {
    Q_OBJECT
public:
    struct Target {
        QString name, host, user;
        quint16 port = remote::kDefaultPort;
        QByteArray salt, key;                        // a jelszó helyett (a jelszó nem tárolódik)
        QString label() const { return name.isEmpty() ? host : QStringLiteral("%1 (%2)").arg(name, host); }
    };
    static QVector<Target> loadTargets();
    static void saveTargets(const QVector<Target> &t);

    explicit ItemSender(QObject *parent = nullptr);
    void connectTo(const Target &t, const QString &password);
    void disconnectNow();
    bool ready() const { return ready_; }
    bool busy() const { return !queue_.isEmpty(); }
    QByteArray salt() const { return client_->lastSalt(); }
    QByteArray key() const { return client_->lastKey(); }
    void send(const QVector<itempack::Worker::Entry> &entries, int categoryId, itempack::Conflict conflict);
    void cancel();

signals:
    void connected(const QVector<Category> &categories);
    void failed(const QString &why);                 // a kapcsolat nem jött létre, vagy megszakadt
    void progress(int done, int total, const QString &title, qint64 bytes, qint64 allBytes);
    void itemDone(const QString &title, int outcome, const QString &error);
    void finished();

private:
    void next();
    void chunk();
    void op(const QString &name, QJsonObject args, std::function<void(const QJsonObject &)> done, const QByteArray &blob = {});
    void itemFailed(const QString &why);
    remote::Client *client_;
    bool ready_ = false;
    QVector<itempack::Worker::Entry> queue_;
    int total_ = 0, category_ = 0, token_ = 0;
    itempack::Conflict conflict_ = itempack::NewVersion;
    std::unique_ptr<QFile> file_;
    qint64 sent_ = 0, doneBytes_ = 0, allBytes_ = 0;
    QHash<int, std::function<void(const QJsonObject &)>> waiting_;
};
