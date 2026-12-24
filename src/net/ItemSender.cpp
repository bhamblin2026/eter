#include "net/ItemSender.h"
#include "i18n.h"

#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>
#include <QVersionNumber>

QVector<ItemSender::Target> ItemSender::loadTargets()
{
    QVector<Target> out;
    for (const QJsonValue &v : QJsonDocument::fromJson(QSettings().value(QStringLiteral("transmit/targets")).toByteArray()).array()) {
        const QJsonObject o = v.toObject();
        Target t;
        t.name = o.value("name").toString();
        t.host = o.value("host").toString();
        t.user = o.value("user").toString();
        t.port = quint16(o.value("port").toInt(remote::kDefaultPort));
        t.salt = QByteArray::fromBase64(o.value("salt").toString().toLatin1());
        t.key = QByteArray::fromBase64(o.value("key").toString().toLatin1());
        if (!t.host.isEmpty()) out << t;
    }
    return out;
}

void ItemSender::saveTargets(const QVector<Target> &targets)
{
    QJsonArray a;
    for (const Target &t : targets)
        a.append(QJsonObject{{"name", t.name}, {"host", t.host}, {"user", t.user}, {"port", t.port},
                             {"salt", QString::fromLatin1(t.salt.toBase64())}, {"key", QString::fromLatin1(t.key.toBase64())}});
    QSettings().setValue(QStringLiteral("transmit/targets"), QJsonDocument(a).toJson(QJsonDocument::Compact));
}

ItemSender::ItemSender(QObject *parent) : QObject(parent), client_(new remote::Client(this))
{
    client_->setRole(QStringLiteral("sender"));
    connect(client_, &remote::Client::loggedIn, this, [this](const QString &version) {
        if (QVersionNumber::fromString(version) < QVersionNumber(0, 126, 0)) {
            disconnectNow();
            emit failed(TR("A másik gépen régebbi Éter fut (%1). A küldéshez legalább 0.126.0 kell ott is.").arg(version));
        } else if (!client_->can(QStringLiteral("upload"))) {
            disconnectNow();
            emit failed(TR("Ennek a felhasználónak nincs feltöltési joga a másik gépen."));
        }
    });
    connect(client_, &remote::Client::message, this, [this](const QJsonObject &m) {
        const QString t = m.value("t").toString();
        if (t == QLatin1String("categories")) {
            QVector<Category> cats;
            for (const QJsonValue &v : m.value("categories").toArray()) cats << remote::categoryFromJson(v.toObject());
            ready_ = true;
            emit connected(cats);
        } else if (t == QLatin1String("ack")) {
            if (auto f = waiting_.take(m.value("id").toInt())) f(m);
        }
    });
    auto down = [this](const QString &why) {
        ready_ = false;
        waiting_.clear();
        queue_.clear();
        file_.reset();
        emit failed(why);
    };
    connect(client_, &remote::Client::failed, this, down);
    connect(client_, &remote::Client::lost, this, [down](const QString &why) { down(TR("A kapcsolat megszakadt: %1").arg(why)); });
}

void ItemSender::connectTo(const Target &t, const QString &password)
{
    ready_ = false;
    client_->setKeyCache(password.isEmpty() ? t.salt : QByteArray(), password.isEmpty() ? t.key : QByteArray());
    client_->connectTo(t.host, t.port, t.user, password);
}

void ItemSender::disconnectNow()
{
    ready_ = false;
    waiting_.clear();
    queue_.clear();
    file_.reset();
    client_->disconnectFromHost();
}

void ItemSender::op(const QString &name, QJsonObject args, std::function<void(const QJsonObject &)> done, const QByteArray &blob)
{
    if (const int id = client_->sendOp(name, std::move(args), blob)) waiting_.insert(id, std::move(done));
}

void ItemSender::send(const QVector<itempack::Worker::Entry> &entries, int categoryId, itempack::Conflict conflict)
{
    if (!ready_ || busy() || entries.isEmpty()) return;
    queue_ = entries;
    total_ = int(entries.size());
    category_ = categoryId;
    conflict_ = conflict;
    doneBytes_ = allBytes_ = 0;
    for (const auto &e : entries) allBytes_ += QFileInfo(e.path).size();
    next();
}

void ItemSender::cancel()
{
    if (!busy()) return;
    if (token_) client_->sendOp(QStringLiteral("uploadCancel"), QJsonObject{{"upload", token_}});
    token_ = 0;
    waiting_.clear();
    queue_.clear();
    file_.reset();
}

void ItemSender::itemFailed(const QString &why)
{
    if (queue_.isEmpty()) return;
    if (token_) client_->sendOp(QStringLiteral("uploadCancel"), QJsonObject{{"upload", token_}});
    const auto e = queue_.takeFirst();
    doneBytes_ += QFileInfo(e.path).size();
    emit itemDone(e.data.value("title").toString(), itempack::Failed, why);
    next();
}

void ItemSender::next()
{
    token_ = 0;
    sent_ = 0;
    file_.reset();
    if (queue_.isEmpty()) {
        emit progress(total_, total_, QString(), allBytes_, allBytes_);
        emit finished();
        return;
    }
    const auto &e = queue_.first();
    file_ = std::make_unique<QFile>(e.path);
    if (!file_->open(QIODevice::ReadOnly)) return itemFailed(TR("a fájl nem olvasható"));
    emit progress(total_ - int(queue_.size()), total_, e.data.value("title").toString(), doneBytes_, allBytes_);
    op(QStringLiteral("uploadBegin"), QJsonObject{{"name", QFileInfo(e.path).fileName()}, {"size", file_->size()}, {"category", category_},
                                                  {"pack", e.data}, {"conflict", int(conflict_)}},
       [this](const QJsonObject &a) {
           if (queue_.isEmpty()) return;
           if (a.value("ok").toBool() && a.contains("outcome")) {           // ott már megvan, és ki kell hagyni: a fájl el sem indul
               const auto e = queue_.takeFirst();
               doneBytes_ += QFileInfo(e.path).size();
               emit itemDone(e.data.value("title").toString(), a.value("outcome").toInt(), QString());
               return next();
           }
           if (!a.value("ok").toBool()) return itemFailed(a.value("error").toString());
           token_ = a.value("upload").toInt();
           chunk();
       });
}

void ItemSender::chunk()
{
    if (queue_.isEmpty() || !file_) return;
    const QString title = queue_.first().data.value("title").toString();
    if (sent_ >= file_->size()) {
        op(QStringLiteral("uploadEnd"), QJsonObject{{"upload", token_}}, [this, title](const QJsonObject &a) {
            if (queue_.isEmpty()) return;
            token_ = 0;
            if (!a.value("ok").toBool()) return itemFailed(a.value("error").toString());
            const auto e = queue_.takeFirst();
            doneBytes_ += QFileInfo(e.path).size();
            emit itemDone(title, a.value("outcome").toInt(), QString());
            next();
        });
        return;
    }
    const QByteArray data = file_->read(512 * 1024);
    if (data.isEmpty()) return itemFailed(TR("a fájl olvasása megszakadt"));
    const qint64 offset = sent_;
    sent_ += data.size();
    op(QStringLiteral("uploadChunk"), QJsonObject{{"upload", token_}, {"offset", offset}}, [this, title](const QJsonObject &a) {
        if (queue_.isEmpty()) return;
        if (!a.value("ok").toBool()) {
            token_ = 0;                                                      // a fogadó már eldobta
            return itemFailed(a.value("error").toString());
        }
        emit progress(total_ - int(queue_.size()), total_, title, doneBytes_ + sent_, allBytes_);
        chunk();
    }, data);
}
