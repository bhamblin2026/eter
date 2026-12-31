#include "core/Unattended.h"


#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QSaveFile>
#include <QSettings>
#include <QThread>

#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstdio>

#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace unattended {
namespace {

QString g_base;
Verdict g_verdict;
std::atomic<bool> g_running{false};
qint64 g_quietUntil = 0;       // a munkamenet vége után nem írja vissza a jelzőfájlt
QString g_program;
QStringList g_args;
bool g_watching = false;
char g_marker[2048];           // a jelkezelőnek

QString markerPath() { return g_base + QStringLiteral("-fut"); }
QString historyPath() { return g_base + QStringLiteral("-leallasok.json"); }
QString alivePath(const QString &marker) { return marker + QStringLiteral(".el"); }

QJsonObject readJson(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.readAll()).object();
}

void writeJson(const QString &path, const QJsonObject &o)
{
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(o).toJson(QJsonDocument::Compact));
    f.commit();
}

void writeMarker(qint64 nowMs)
{
    writeJson(markerPath(), {{"pid", double(QCoreApplication::applicationPid())}, {"beat", double(nowMs)},
                             {"restart", settings().restart && !g_verdict.maintenance}});
}

void onSignal(int sig)
{
#ifdef _WIN32
    if (g_marker[0]) std::remove(g_marker);
#else
    if (g_marker[0]) (void)!unlink(g_marker);
#endif
    std::signal(sig, SIG_DFL);
    std::raise(sig);
}

} // namespace

Settings settings()
{
    const QSettings s;
    Settings out;
    out.restart = s.value(QStringLiteral("unattended/restart"), false).toBool();
    out.guard = s.value(QStringLiteral("unattended/guard"), true).toBool();
    out.crashes = std::clamp(s.value(QStringLiteral("unattended/crashes"), 3).toInt(), 2, 20);
    out.minutes = std::clamp(s.value(QStringLiteral("unattended/minutes"), 10).toInt(), 1, 120);
    return out;
}

void save(const Settings &v)
{
    QSettings s;
    s.setValue(QStringLiteral("unattended/restart"), v.restart);
    s.setValue(QStringLiteral("unattended/guard"), v.guard);
    s.setValue(QStringLiteral("unattended/crashes"), v.crashes);
    s.setValue(QStringLiteral("unattended/minutes"), v.minutes);
}

Verdict begin(const QString &base, const QString &suspectFile, qint64 nowMs)
{
    g_base = base;
    const Settings set = settings();
    const qint64 window = qint64(set.minutes) * 60 * 1000;
    QJsonArray list = readJson(historyPath()).value("list").toArray();
    if (QFile::exists(markerPath())) {
        // Az előző futás nem rendesen ért véget; az időpontja az utolsó életjel.
        qint64 at = qint64(readJson(markerPath()).value("beat").toDouble());
        if (at <= 0 || at > nowMs) at = nowMs;
        list.append(QJsonObject{{"t", double(at)}, {"file", suspectFile}});
    }
    QJsonArray kept;
    for (const QJsonValue &v : std::as_const(list)) {
        const qint64 t = qint64(v.toObject().value("t").toDouble());
        if (t > nowMs - window && t <= nowMs) kept.append(v);
    }
    while (kept.size() > 40) kept.removeFirst();
    writeJson(historyPath(), {{"list", kept}});

    Verdict out;
    out.minutes = set.minutes;
    out.count = int(kept.size());
    if (!kept.isEmpty()) {
        const QJsonObject o = kept.last().toObject();
        out.lastMs = qint64(o.value("t").toDouble());
        out.file = o.value("file").toString();
    }
    out.maintenance = set.guard && out.count >= set.crashes;
    g_verdict = out;
    g_running = true;
    g_quietUntil = 0;
    writeMarker(nowMs);
    const QByteArray native = QFile::encodeName(markerPath());
    std::snprintf(g_marker, sizeof g_marker, "%s", native.constData());
    return out;
}

void heartbeat()
{
    if (!g_running) return;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now < g_quietUntil) return;
    writeMarker(now);
}

void end()
{
    if (!g_running.exchange(false)) return;
    g_marker[0] = 0;
    QFile::remove(markerPath());
}

void forget()
{
    if (g_base.isEmpty()) return;
    QFile::remove(historyPath());
    g_verdict = Verdict{};
    heartbeat();
    if (settings().restart) setRestart(true);
}

Verdict last() { return g_verdict; }

void installSignals()
{
#ifndef _WIN32
    std::signal(SIGHUP, onSignal);
#endif
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
}

void sessionEnding()
{
    if (!g_running) return;
    QFile::remove(markerPath());
    g_quietUntil = QDateTime::currentMSecsSinceEpoch() + 60 * 1000;   // ha a kijelentkezést megszakítják, újra jelez
}

void startWatcher(const QString &program, const QStringList &args)
{
    g_program = program;
    g_args = args;
    if (g_watching || !g_running || g_verdict.maintenance || !settings().restart) return;
    const QString marker = markerPath();
#ifndef _WIN32
    // A figyelő ezen a zárolt fájlon várja meg a végünket (a zárat a rendszer a folyamattal együtt engedi el).
    const int fd = open(QFile::encodeName(alivePath(marker)).constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0 || flock(fd, LOCK_EX | LOCK_NB) != 0) return;
#endif
    QStringList a{QStringLiteral("--watch"), marker, QString::number(QCoreApplication::applicationPid()), program, QStringLiteral("--")};
    a += args;
    g_watching = QProcess::startDetached(program, a);
}

void setRestart(bool on)
{
    if (!g_running) return;
    heartbeat();                                   // a jelzőfájl „restart” mezője a beállítást követi
    if (on && !g_program.isEmpty()) startWatcher(g_program, g_args);
}

int watcher(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    const QStringList a = app.arguments();        // --watch jelző pid program -- paraméterek
    if (a.size() < 6) return 2;
    const QString marker = a.value(2), program = a.value(4);
    const qint64 pid = a.value(3).toLongLong();
#ifdef _WIN32
    if (HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, DWORD(pid))) {
        WaitForSingleObject(h, INFINITE);
        CloseHandle(h);
    }
#else
    const int fd = open(QFile::encodeName(alivePath(marker)).constData(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0) return 1;
    while (flock(fd, LOCK_EX) != 0) QThread::msleep(500);
    close(fd);
#endif
    const QJsonObject m = readJson(marker);
    // Nincs jelzőfájl: rendes kilépés. Más folyamaté: már fut egy új példány. „restart” nélkül: kikapcsolták.
    if (qint64(m.value("pid").toDouble()) != pid || !m.value("restart").toBool()) return 0;
    QThread::msleep(2000);                         // a hangeszköz és a fájlzárak felszabadulása
    qputenv("ETER_RELAUNCH", "1");
    return QProcess::startDetached(program, a.mid(6)) ? 0 : 1;
}

} // namespace unattended
