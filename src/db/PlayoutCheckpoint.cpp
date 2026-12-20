#include "PlayoutCheckpoint.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

namespace eter {
namespace {
constexpr qint64 maxBytes = 256 * 1024;

QJsonArray encode(const QueueIdentity &id)
{
    return {id.entry, id.item, id.playlist, id.fixedAt};
}

QueueIdentity decode(const QJsonValue &value)
{
    const QJsonArray fields = value.toArray();
    if (fields.size() != 4) return {};
    const QueueIdentity id{fields[0].toInt(), fields[1].toInt(), fields[2].toInt(), fields[3].toInteger()};
    return id.entry > 0 && id.item > 0 && id.playlist > 0 ? id : QueueIdentity{};
}
} // namespace

PlayoutCheckpoint PlayoutCheckpoint::read(const QString &path)
{
    PlayoutCheckpoint result;
    QFile file(path);
    if (!file.exists()) return result;
    // An unreadable or unknown checkpoint must not silently allow a normal automatic startup.
    result.interrupted = true;
    if (!file.open(QIODevice::ReadOnly) || file.size() > maxBytes) return result;
    const auto data = QJsonDocument::fromJson(file.read(maxBytes + 1)).object();
    if (data.value("version").toInt() != 1 || !data.value("interrupted").isBool()
        || data.value("written").toInteger() <= 0 || !data.value("deferred").isArray()) return result;
    const auto readMarkers = [&](const QString &key, QVector<QueueIdentity> &markers) {
        const auto rows = data.value(key).toArray();
        if (rows.size() > maxDeferred) return false;
        for (const auto &value : rows) {
            const auto id = decode(value);
            if (!id.entry || id.fixedAt <= 0) return false;
            markers.push_back(id);
        }
        return true;
    };
    if (!readMarkers(QStringLiteral("deferred"), result.deferred)
        || !readMarkers(QStringLiteral("pendingFixed"), result.pendingFixed)) return result;
    result.valid = true;
    result.interrupted = data.value("interrupted").toBool();
    result.writtenAt = data.value("written").toInteger();
    result.mode = data.value("mode").toInt();
    result.active = decode(data.value("active"));
    result.next = decode(data.value("next"));
    result.revision = QByteArray::fromHex(data.value("revision").toString().toLatin1());
    result.nextRevision = QByteArray::fromHex(data.value("nextRevision").toString().toLatin1());
    result.position = data.value("position").toInteger(-1);
    result.mediaBytes = data.value("bytes").toInteger(-1);
    result.mediaModified = data.value("modified").toInteger(-1);
    result.mediaPath = data.value("media").toString();
    result.protectedRecording = data.value("protected").toBool();
    return result;
}

bool PlayoutCheckpoint::write(const QString &path) const
{
    if (deferred.size() > maxDeferred || pendingFixed.size() > maxDeferred) return false;
    QJsonArray held, pending;
    for (const auto &marker : deferred) held.append(encode(marker));
    for (const auto &marker : pendingFixed) pending.append(encode(marker));
    const QJsonObject data{{"version", 1}, {"interrupted", interrupted}, {"written", writtenAt}, {"mode", mode},
        {"active", encode(active)}, {"next", encode(next)}, {"revision", QString::fromLatin1(revision.toHex())},
        {"nextRevision", QString::fromLatin1(nextRevision.toHex())}, {"position", position}, {"bytes", mediaBytes},
        {"modified", mediaModified}, {"media", mediaPath}, {"protected", protectedRecording}, {"deferred", held}, {"pendingFixed", pending}};
    const auto bytes = QJsonDocument(data).toJson(QJsonDocument::Compact);
    QSaveFile file(path);
    return bytes.size() <= maxBytes && file.open(QIODevice::WriteOnly)
        && file.write(bytes) == bytes.size() && file.commit();
}

} // namespace eter
