#include "core/StationTime.h"
#include "core/Diag.h"

#include "core/CrashReport.h"
#include "core/ErrorLog.h"
#include "i18n.h"

#include "core/Secrets.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHash>
#include <QLocale>
#include <QSet>
#include <QMutex>
#include <QRegularExpression>
#include <QScreen>
#include <QSettings>
#include <QStandardPaths>
#include <QStorageInfo>
#include <QSysInfo>
#include <QThread>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <mutex>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#include <dbghelp.h>
#include <psapi.h>
#include <tlhelp32.h>
#else
#include <cerrno>
#include <csignal>
#include <cxxabi.h>
#include <execinfo.h>
#include <pthread.h>
#include <sys/resource.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach/mach.h>
#include <sys/sysctl.h>
#endif
#endif

#ifndef ETER_VERSION
#define ETER_VERSION "?"
#endif

namespace diag {

namespace {

Config g_cfg;
QMutex g_cfgMutex;
std::atomic<bool> g_running{false};
std::atomic<qint64> g_beatMs{0};               // a fő szál utolsó életjele (monoton idő, ms)
QTimer *g_beatTimer = nullptr;
std::thread g_thread;
std::mutex g_waitMx;
std::condition_variable g_waitCv;

// Hangszál számlálói (zár nélkül).
std::atomic<int> g_underruns{0}, g_lateCycles{0};
std::atomic<int> g_devEvents[4] = {};
// SQL számlálók (részletes szinthez).
std::atomic<int> g_sqlCount{0};
std::atomic<qint64> g_sqlMainMs{0};

qint64 monoMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool onMainThread()
{
    QCoreApplication *app = QCoreApplication::instance();
    return app && QThread::currentThread() == app->thread();
}

QString secText(qint64 ms) { return QLocale().toString(double(ms) / 1000.0, 'f', 1); }

// ---------------------------------------------------------------- a fő szál hívási lánca

#ifdef _WIN32
HANDLE g_mainThread = nullptr;

QString moduleOffset(DWORD64 pc)
{
    HMODULE mod = nullptr;
    char name[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCSTR>(pc), &mod))
        GetModuleFileNameA(mod, name, MAX_PATH);
    const char *base = std::strrchr(name, '\\');
    return QStringLiteral("%1+0x%2").arg(QString::fromLocal8Bit(base ? base + 1 : name))
        .arg(QString::number(qulonglong(pc - reinterpret_cast<DWORD64>(mod)), 16));
}

QStringList mainStack()
{
    QStringList out;
    if (!g_mainThread) return out;
#if defined(_M_X64) || defined(__x86_64__)
    DWORD64 pcs[48];
    int n = 0;
    // A felfüggesztett szál alatt semmi nem foglal memóriát (a halom zárja nála lehet).
    if (SuspendThread(g_mainThread) == DWORD(-1)) return out;
    CONTEXT ctx;
    std::memset(&ctx, 0, sizeof ctx);
    ctx.ContextFlags = CONTEXT_FULL;
    if (GetThreadContext(g_mainThread, &ctx)) {
        for (n = 0; n < 48 && ctx.Rip; ++n) {
            pcs[n] = ctx.Rip;
            DWORD64 imageBase = 0;
            PRUNTIME_FUNCTION f = RtlLookupFunctionEntry(ctx.Rip, &imageBase, nullptr);
            if (!f) {           // levélfüggvény: a visszatérési cím a verem tetején
                if (!ctx.Rsp) break;
                ctx.Rip = *reinterpret_cast<DWORD64 *>(ctx.Rsp);
                ctx.Rsp += 8;
            } else {
                PVOID handlerData = nullptr;
                DWORD64 establisher = 0;
                RtlVirtualUnwind(UNW_FLAG_NHANDLER, imageBase, ctx.Rip, f, &ctx, &handlerData, &establisher, nullptr);
            }
        }
    }
    ResumeThread(g_mainThread);
    for (int i = 0; i < n; ++i) out << QStringLiteral("#%1 %2").arg(i, 2, 10, QLatin1Char('0')).arg(moduleOffset(pcs[i]));
#else
    out << QStringLiteral("(a hívási lánc ezen a processzoron nem olvasható ki; a memóriakép tartalmazza)");
#endif
    return out;
}

QString writeMiniDump()
{
    using Fn = BOOL(WINAPI *)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE, PMINIDUMP_EXCEPTION_INFORMATION, PMINIDUMP_USER_STREAM_INFORMATION,
                              PMINIDUMP_CALLBACK_INFORMATION);
    static HMODULE lib = LoadLibraryW(L"dbghelp.dll");
    if (!lib) return QString();
    auto fn = reinterpret_cast<Fn>(reinterpret_cast<void *>(GetProcAddress(lib, "MiniDumpWriteDump")));
    if (!fn) return QString();
    QDir().mkpath(dumpsDir());
    const QString path = QDir(dumpsDir()).filePath(QStringLiteral("eter-%1.dmp").arg(eter::wallNow().toString(QStringLiteral("yyyyMMdd-HHmmss"))));
    HANDLE f = CreateFileW(reinterpret_cast<LPCWSTR>(QDir::toNativeSeparators(path).utf16()), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                           FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) return QString();
    const auto type = MINIDUMP_TYPE(MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules | MiniDumpWithIndirectlyReferencedMemory
                                    | MiniDumpScanMemory);
    const BOOL ok = fn(GetCurrentProcess(), GetCurrentProcessId(), f, type, nullptr, nullptr, nullptr);
    CloseHandle(f);
    if (!ok) {
        QFile::remove(path);
        return QString();
    }
    return path;
}
#else
pthread_t g_mainThread;
void *g_frames[64];
std::atomic<int> g_nframes{-1};
std::atomic<bool> g_wantSample{false};

void sampleHandler(int)
{
    if (!g_wantSample.exchange(false)) return;
    const int saved = errno;
    g_nframes.store(backtrace(g_frames, 64));
    errno = saved;
}

QString demangle(const char *line)
{
    QString s = QString::fromLocal8Bit(line);
#ifdef __APPLE__
    // „3   eter   0x0000000100abc  _ZN8Database5itemsEv + 26”
    const QStringList p = s.split(QLatin1Char(' '), Qt::SkipEmptyParts);
    if (p.size() >= 4) {
        int st = 0;
        char *d = abi::__cxa_demangle(p[3].toLatin1().constData(), nullptr, nullptr, &st);
        if (d && st == 0) {
            s = QStringLiteral("%1 %2").arg(p[1], QString::fromLocal8Bit(d));
        }
        std::free(d);
    }
#else
    // „./eter(_ZN8Database5itemsEv+0x1a) [0x55…]”
    const int a = s.indexOf(QLatin1Char('(')), b = s.indexOf(QLatin1Char('+'), a);
    if (a >= 0 && b > a + 1) {
        int st = 0;
        char *d = abi::__cxa_demangle(s.mid(a + 1, b - a - 1).toLatin1().constData(), nullptr, nullptr, &st);
        if (d && st == 0) s = QStringLiteral("%1 (%2)").arg(QString::fromLocal8Bit(d), QFileInfo(s.left(a)).fileName());
        std::free(d);
    }
#endif
    return s;
}

QStringList mainStack()
{
    QStringList out;
    g_nframes.store(-1);
    g_wantSample.store(true);
    if (pthread_kill(g_mainThread, SIGUSR2) != 0) return out;
    for (int i = 0; i < 100 && g_nframes.load() < 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(5));
    const int n = g_nframes.load();
    if (n <= 0) return out;
    char **sym = backtrace_symbols(g_frames, n);
    // Az első két keret a jelkezelő és a rendszer jelátadása.
    for (int i = 2; i < n; ++i) out << QStringLiteral("#%1 %2").arg(i - 2, 2, 10, QLatin1Char('0')).arg(sym ? demangle(sym[i]) : QStringLiteral("?"));
    std::free(sym);
    return out;
}

QString writeMiniDump() { return QString(); }
#endif

// ---------------------------------------------------------------- memória és erőforrás

struct Usage {
    qint64 rssMB = -1, commitMB = -1;
    int threads = -1, handles = -1;
    double cpuSec = -1;     // a folyamat összes processzorideje
};

Usage usage()
{
    Usage u;
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX pmc;
    std::memset(&pmc, 0, sizeof pmc);
    pmc.cb = sizeof pmc;
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&pmc), sizeof pmc)) {
        u.rssMB = qint64(pmc.WorkingSetSize >> 20);
        u.commitMB = qint64(pmc.PrivateUsage >> 20);
    }
    DWORD hc = 0;
    if (GetProcessHandleCount(GetCurrentProcess(), &hc)) u.handles = int(hc);
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        THREADENTRY32 te;
        te.dwSize = sizeof te;
        int n = 0;
        const DWORD pid = GetCurrentProcessId();
        if (Thread32First(snap, &te))
            do
                if (te.th32OwnerProcessID == pid) ++n;
            while (Thread32Next(snap, &te));
        CloseHandle(snap);
        u.threads = n;
    }
    FILETIME c, e, k, us;
    if (GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &us)) {
        auto toSec = [](const FILETIME &f) { return double((qint64(f.dwHighDateTime) << 32) | f.dwLowDateTime) / 1e7; };
        u.cpuSec = toSec(k) + toSec(us);
    }
#elif defined(__APPLE__)
    mach_task_basic_info info;
    mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
    if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS) {
        u.rssMB = qint64(info.resident_size >> 20);
        u.commitMB = qint64(info.virtual_size >> 20);
    }
    thread_act_array_t list;
    mach_msg_type_number_t nt = 0;
    if (task_threads(mach_task_self(), &list, &nt) == KERN_SUCCESS) {
        u.threads = int(nt);
        for (mach_msg_type_number_t i = 0; i < nt; ++i) mach_port_deallocate(mach_task_self(), list[i]);
        vm_deallocate(mach_task_self(), vm_address_t(list), nt * sizeof(thread_act_t));
    }
    rusage ru;
    if (getrusage(RUSAGE_SELF, &ru) == 0)
        u.cpuSec = ru.ru_utime.tv_sec + ru.ru_utime.tv_usec / 1e6 + ru.ru_stime.tv_sec + ru.ru_stime.tv_usec / 1e6;
#else
    QFile f(QStringLiteral("/proc/self/status"));
    if (f.open(QIODevice::ReadOnly)) {
        for (const QByteArray &line : f.readAll().split('\n')) {
            auto num = [&]() { return line.mid(line.indexOf(':') + 1).trimmed().split(' ').value(0).toLongLong(); };
            if (line.startsWith("VmRSS:")) u.rssMB = num() / 1024;
            else if (line.startsWith("VmSize:")) u.commitMB = num() / 1024;
            else if (line.startsWith("Threads:")) u.threads = int(num());
        }
    }
    u.handles = int(QDir(QStringLiteral("/proc/self/fd")).entryList(QDir::Files | QDir::System | QDir::NoDotAndDotDot).size());
    rusage ru;
    if (getrusage(RUSAGE_SELF, &ru) == 0)
        u.cpuSec = ru.ru_utime.tv_sec + ru.ru_utime.tv_usec / 1e6 + ru.ru_stime.tv_sec + ru.ru_stime.tv_usec / 1e6;
#endif
    return u;
}

qint64 totalRamMB()
{
#ifdef _WIN32
    MEMORYSTATUSEX m;
    m.dwLength = sizeof m;
    return GlobalMemoryStatusEx(&m) ? qint64(m.ullTotalPhys >> 20) : -1;
#elif defined(__APPLE__)
    int64_t mem = 0;
    size_t len = sizeof mem;
    return sysctlbyname("hw.memsize", &mem, &len, nullptr, 0) == 0 ? qint64(mem >> 20) : -1;
#else
    QFile f(QStringLiteral("/proc/meminfo"));
    if (f.open(QIODevice::ReadOnly))
        for (const QByteArray &line : f.readAll().split('\n'))
            if (line.startsWith("MemTotal:")) return line.mid(9).trimmed().split(' ').value(0).toLongLong() / 1024;
    return -1;
#endif
}

QString usageText(const Usage &u, double cpuPct)
{
    QStringList p;
    if (u.rssMB >= 0) p << TR("memória %1 MB").arg(u.rssMB);
    if (u.commitMB >= 0)
#ifdef _WIN32
        p << TR("lefoglalt %1 MB").arg(u.commitMB);
#else
        p << TR("virtuális %1 MB").arg(u.commitMB);
#endif
    if (u.threads >= 0) p << TR("szálak %1").arg(u.threads);
    if (u.handles >= 0)
#ifdef _WIN32
        p << TR("leírók %1").arg(u.handles);
#else
        p << TR("nyitott fájlok %1").arg(u.handles);
#endif
    if (cpuPct >= 0) p << TR("processzor %1%").arg(QLocale().toString(cpuPct, 'f', 1));
    return p.join(QStringLiteral(" · "));
}

// ---------------------------------------------------------------- az őrszem szála

void watchLoop()
{
    const qint64 started = monoMs();
    qint64 lastLoop = started;
    bool inStall = false, longLogged = false;
    qint64 stallFrom = 0;
    QStringList stallStack;
    QString dumpPath;
    qint64 nextMem = started + 60000, nextDisk = started + 30000, nextAudio = started + 60000;
    double lastCpu = -1;
    qint64 lastCpuAt = 0;
    std::deque<std::pair<qint64, qint64>> memHistory;   // (idő ms, memória MB)
    int devSeen[4] = {0, 0, 0, 0};
    while (g_running.load()) {
        {
            std::unique_lock<std::mutex> lk(g_waitMx);
            g_waitCv.wait_for(lk, std::chrono::milliseconds(100), [] { return !g_running.load(); });
        }
        if (!g_running.load()) break;
        const Config c = config();
        const qint64 now = monoMs();
        // Ha maga az őrszem sem futott (alvó gép, megállított folyamat), az nem a felület fagyása.
        const bool slept = now - lastLoop > 2000;
        lastLoop = now;
        if (slept) {
            g_beatMs.store(now);
            inStall = false;
            continue;
        }

        // --- Felület
        const qint64 age = now - g_beatMs.load();
        if (c.ui) {
            if (!inStall && age > c.uiWarnMs) {
                inStall = true;
                longLogged = false;
                stallFrom = g_beatMs.load();
                stallStack = mainStack();
                dumpPath.clear();
            }
            if (inStall && !longLogged && age > c.uiDumpMs) {
                // Hosszú fagyás: azonnal a naplóba (ha a felhasználó közben leállítja a programot, ez már megvan).
                longLogged = true;
                dumpPath = writeMiniDump();
                QStringList again = mainStack();
                QString t = TR("A felület %1 mp óta nem válaszol (a hang ettől még szólhat). A fő szál most:").arg(secText(age));
                t += QStringLiteral("\n  ") + (again.isEmpty() ? TR("(a hívási lánc nem olvasható ki)") : again.mid(0, 24).join(QStringLiteral("\n  ")));
                if (!dumpPath.isEmpty()) t += QStringLiteral("\n") + TR("Memóriakép: %1").arg(QDir::toNativeSeparators(dumpPath));
                elog::error(QStringLiteral("Felület"), t);
            }
            if (inStall && age < 300) {
                inStall = false;
                const qint64 len = now - stallFrom;
                QString t = TR("A felület %1 mp-ig nem válaszolt. A fő szál ekkor:").arg(secText(len));
                t += QStringLiteral("\n  ") + (stallStack.isEmpty() ? TR("(a hívási lánc nem olvasható ki)") : stallStack.mid(0, 24).join(QStringLiteral("\n  ")));
                if (!dumpPath.isEmpty()) t += QStringLiteral("\n") + TR("Memóriakép: %1").arg(QDir::toNativeSeparators(dumpPath));
                elog::write(len >= 5000 ? elog::Error : elog::Warning, QStringLiteral("Felület"), t);
            }
        } else {
            inStall = false;
        }

        // --- Hangeszköz eseményei (azonnal) és az akadások (percenként összegezve)
        if (c.playback) {
            for (int k = 0; k < 4; ++k) {
                const int v = g_devEvents[k].load();
                if (v == devSeen[k]) continue;
                devSeen[k] = v;
                const QString what = k == 0 ? TR("A hangkimenet leállt (az eszköz megszűnt vagy a rendszer leállította).")
                                     : k == 1 ? TR("A hangkimenet átirányult egy másik eszközre (a rendszer alapértelmezett eszköze változott).")
                                     : k == 2 ? TR("A hangkimenet megszakadt (a rendszer elvette az eszközt).")
                                              : TR("A hangkimenet folytatódott a megszakítás után.");
                elog::write(k == 3 ? elog::Info : elog::Warning, QStringLiteral("Lejátszás"), what);
            }
            if (now >= nextAudio) {
                nextAudio = now + 60000;
                const int u = g_underruns.exchange(0), l = g_lateCycles.exchange(0);
                if (u || l) {
                    QStringList p;
                    if (u) p << TR("%1 alkalommal nem volt elég hangadat (a fájl beolvasása vagy a dekódolás nem győzte)").arg(u);
                    if (l) p << TR("%1 alkalommal késett a kimeneti ciklus (a rendszer nem hívta időben a hangkimenetet)").arg(l);
                    elog::warning(QStringLiteral("Lejátszás"), TR("A hang akadhatott az elmúlt percben: %1.").arg(p.join(QStringLiteral("; "))));
                }
            }
        }

        // --- Memória és erőforrás
        if (c.memory && now >= nextMem) {
            nextMem = now + 60000;
            const Usage u = usage();
            double pct = -1;
            if (u.cpuSec >= 0 && lastCpu >= 0 && now > lastCpuAt)
                pct = (u.cpuSec - lastCpu) * 1000.0 / double(now - lastCpuAt) * 100.0 / std::max(1, QThread::idealThreadCount());
            lastCpu = u.cpuSec;
            lastCpuAt = now;
            if (c.detailed) elog::info(QStringLiteral("Memória"), usageText(u, pct));
            if (u.rssMB >= 0) {
                memHistory.push_back({now, u.rssMB});
                while (!memHistory.empty() && now - memHistory.front().first > 6 * 3600000LL) memHistory.pop_front();
                if (u.rssMB > c.memWarnMB)
                    elog::writeKeyed(elog::Warning, QStringLiteral("Memória"),
                                     TR("A program sok memóriát használ: %1").arg(usageText(u, pct)), QStringLiteral("diag:memhigh"), 3600000);
                // Folyamatos növekedés: legalább két órája nő, és óránként több mint a küszöb.
                if (memHistory.size() > 120) {
                    const auto &first = memHistory.front();
                    const auto &mid = memHistory[memHistory.size() / 2];
                    const double hours = double(now - first.first) / 3600000.0;
                    const double rate = double(u.rssMB - first.second) / hours;
                    if (hours >= 2 && rate > c.memGrowMBh && mid.second > first.second && u.rssMB > mid.second)
                        elog::writeKeyed(elog::Warning, QStringLiteral("Memória"),
                                         TR("A memóriahasználat %1 órája folyamatosan nő: %2 MB-ról %3 MB-ra (óránként kb. %4 MB). "
                                            "Ha ez napokig így marad, érdemes a programot újraindítani, és jelezni a hibát.")
                                             .arg(QLocale().toString(hours, 'f', 1)).arg(first.second).arg(u.rssMB).arg(qRound(rate)),
                                         QStringLiteral("diag:memgrow"), 6 * 3600000);
                }
            }
            if (c.detailed && c.sql) {
                const int n = g_sqlCount.exchange(0);
                const qint64 ms = g_sqlMainMs.exchange(0);
                if (n > 0) elog::info(QStringLiteral("SQL"), TR("Az elmúlt percben %1 lekérdezés; a fő szálon összesen %2 ms.").arg(n).arg(ms));
            }
        }
        if (c.memory && now >= nextDisk) {
            nextDisk = now + 10 * 60000;
            QStringList dirs{elog::directory(), QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)};
            QSet<QString> seen;
            for (const QString &d : dirs) {
                if (d.isEmpty()) continue;
                const QStorageInfo si(d);
                if (!si.isValid() || seen.contains(si.rootPath())) continue;
                seen.insert(si.rootPath());
                const qint64 freeMB = si.bytesAvailable() >> 20;
                if (freeMB >= 0 && freeMB < 1024)
                    elog::writeKeyed(elog::Warning, QStringLiteral("Memória"),
                                     TR("Kevés a szabad hely a(z) %1 meghajtón: %2 MB (napló, adatbázis, felvételek).").arg(si.rootPath()).arg(freeMB),
                                     QStringLiteral("diag:disk:") + si.rootPath(), 3600000);
            }
        }
    }
}

} // namespace

// ---------------------------------------------------------------- beállítások

Config Config::load()
{
    QSettings s;
    Config c;
    c.detailed = s.value("diag/detailed", false).toBool();
    c.ui = s.value("diag/ui", true).toBool();
    c.sql = s.value("diag/sql", true).toBool();
    c.playback = s.value("diag/playback", true).toBool();
    c.memory = s.value("diag/memory", true).toBool();
    c.network = s.value("diag/network", true).toBool();
    c.uiWarnMs = std::clamp(s.value("diag/uiWarnMs", 1000).toInt(), 300, 60000);
    c.uiDumpMs = std::clamp(s.value("diag/uiDumpMs", 15000).toInt(), 2000, 600000);
    c.sqlSlowMs = std::clamp(s.value("diag/sqlSlowMs", 300).toInt(), 20, 60000);
    c.sqlSlowMainMs = std::clamp(s.value("diag/sqlSlowMainMs", 100).toInt(), 10, 60000);
    c.lateStartMs = std::clamp(s.value("diag/lateStartMs", 1000).toInt(), 200, 600000);
    c.fixDevMs = std::clamp(s.value("diag/fixDevMs", 10000).toInt(), 1000, 3600000);
    c.memWarnMB = std::clamp(s.value("diag/memWarnMB", 1536).toInt(), 100, 1 << 20);
    c.memGrowMBh = std::clamp(s.value("diag/memGrowMBh", 100).toInt(), 5, 100000);
    c.netSlowMs = std::clamp(s.value("diag/netSlowMs", 3000).toInt(), 200, 600000);
    c.keepDays = std::clamp(s.value("diag/keepDays", 30).toInt(), 1, 3650);
    c.maxMB = std::clamp(s.value("diag/maxMB", 200).toInt(), 10, 100000);
    if (qEnvironmentVariableIsSet("ETER_DIAG_DETAILED")) c.detailed = true;
    return c;
}

void Config::save() const
{
    QSettings s;
    s.setValue("diag/detailed", detailed);
    s.setValue("diag/ui", ui);
    s.setValue("diag/sql", sql);
    s.setValue("diag/playback", playback);
    s.setValue("diag/memory", memory);
    s.setValue("diag/network", network);
    s.setValue("diag/uiWarnMs", uiWarnMs);
    s.setValue("diag/uiDumpMs", uiDumpMs);
    s.setValue("diag/sqlSlowMs", sqlSlowMs);
    s.setValue("diag/sqlSlowMainMs", sqlSlowMainMs);
    s.setValue("diag/lateStartMs", lateStartMs);
    s.setValue("diag/fixDevMs", fixDevMs);
    s.setValue("diag/memWarnMB", memWarnMB);
    s.setValue("diag/memGrowMBh", memGrowMBh);
    s.setValue("diag/netSlowMs", netSlowMs);
    s.setValue("diag/keepDays", keepDays);
    s.setValue("diag/maxMB", maxMB);
}

Config config()
{
    static bool loaded = false;
    QMutexLocker lock(&g_cfgMutex);
    if (!loaded) {
        g_cfg = Config::load();
        loaded = true;
    }
    return g_cfg;
}

void reload()
{
    const Config c = Config::load();
    QMutexLocker lock(&g_cfgMutex);
    g_cfg = c;
}

QString dumpsDir() { return QDir(elog::directory()).filePath(QStringLiteral("dumps")); }

// ---------------------------------------------------------------- indítás, leállítás

void start()
{
    if (g_running.exchange(true)) return;
    reload();
#ifdef _WIN32
    g_mainThread = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION, FALSE, GetCurrentThreadId());
#else
    g_mainThread = pthread_self();
    struct sigaction sa;
    std::memset(&sa, 0, sizeof sa);
    sa.sa_handler = sampleHandler;
    sa.sa_flags = SA_RESTART;           // a megszakított rendszerhívások folytatódnak (adatbázis, hálózat)
    sigemptyset(&sa.sa_mask);
    sigaction(SIGUSR2, &sa, nullptr);
    void *warm[2];
    backtrace(warm, 2);                 // a libgcc előre betöltődik (a jelkezelőben már ne kelljen)
#endif
    g_beatMs.store(monoMs());
    g_beatTimer = new QTimer(QCoreApplication::instance());
    g_beatTimer->setTimerType(Qt::PreciseTimer);
    g_beatTimer->setInterval(100);
    QObject::connect(g_beatTimer, &QTimer::timeout, [] { g_beatMs.store(monoMs()); });
    g_beatTimer->start();
    g_thread = std::thread(watchLoop);
    const Config c = config();
    elog::info(QStringLiteral("Diagnosztika"), TR("Diagnosztika: %1 szint; felület %2, SQL %3, lejátszás %4, memória %5, hálózat %6.")
                                                   .arg(c.detailed ? TR("részletes") : TR("alap"))
                                                   .arg(c.ui ? TR("be") : TR("ki"), c.sql ? TR("be") : TR("ki"), c.playback ? TR("be") : TR("ki"),
                                                        c.memory ? TR("be") : TR("ki"), c.network ? TR("be") : TR("ki")));
}

void stop()
{
    if (!g_running.exchange(false)) return;
    g_waitCv.notify_all();
    if (g_thread.joinable()) g_thread.join();
    if (g_beatTimer) {
        g_beatTimer->stop();
        g_beatTimer->deleteLater();
        g_beatTimer = nullptr;
    }
#ifdef _WIN32
    if (g_mainThread) CloseHandle(g_mainThread);
    g_mainThread = nullptr;
#endif
}

// ---------------------------------------------------------------- mérőpontok

static QString sqlShort(const QString &sql)
{
    QString s = sql.simplified();
    if (s.size() > 220) s = s.left(220) + QStringLiteral("…");
    return s;
}

void sqlTimed(const QString &sql, qint64 ms)
{
    const Config c = config();
    if (!c.sql) return;
    const bool main = onMainThread();
    g_sqlCount.fetch_add(1, std::memory_order_relaxed);
    if (main) g_sqlMainMs.fetch_add(ms, std::memory_order_relaxed);
    if (ms < (main ? c.sqlSlowMainMs : c.sqlSlowMs)) return;
    const QString s = sqlShort(sql);
    elog::writeKeyed(elog::Warning, QStringLiteral("SQL"),
                     (main ? TR("Lassú lekérdezés a fő szálon (a felület addig áll): %1 ms · %2")
                           : TR("Lassú lekérdezés (háttérszál): %1 ms · %2")).arg(ms).arg(s),
                     QStringLiteral("diag:sql:") + s.left(60), 60000);
}

void sqlFailed(const QString &sql, const QString &code, const QString &text)
{
    if (!config().sql) return;
    QString what;
    if (code == QLatin1String("1205")) what = TR("Zárolásra várás közben lejárt az idő (egy másik kapcsolat – például egy külső program vagy weboldal – tartja a sorokat)");
    else if (code == QLatin1String("1213")) what = TR("Holtpont: két kapcsolat egymásra várt, a szerver az egyiket visszavonta");
    else if (code == QLatin1String("2013") || code == QLatin1String("2006")) what = TR("Megszakadt a kapcsolat a szerverrel lekérdezés közben");
    else return;     // a többi SQL-hiba eddig is a naplóba került
    elog::writeKeyed(elog::Error, QStringLiteral("SQL"), TR("%1 (%2). %3 · %4").arg(what, code, text.trimmed(), sqlShort(sql)),
                     QStringLiteral("diag:sqlerr:") + code, 60000);
}

void audioUnderrun() { g_underruns.fetch_add(1, std::memory_order_relaxed); }
void audioLateCycle() { g_lateCycles.fetch_add(1, std::memory_order_relaxed); }
void audioDeviceEvent(int kind)
{
    if (kind >= 0 && kind < 4) g_devEvents[kind].fetch_add(1, std::memory_order_relaxed);
}

void itemStarted(const QString &title, qint64 lateMs, qint64 fixDevMs)
{
    const Config c = config();
    if (!c.playback) return;
    if (fixDevMs != 0 && std::llabs(fixDevMs) >= c.fixDevMs)
        elog::warning(QStringLiteral("Lejátszás"), TR("A fix időpontú „%1” %2 mp-cel %3 indult a fix időpontnál.")
                                                       .arg(title, secText(std::llabs(fixDevMs)), fixDevMs > 0 ? TR("később") : TR("korábban")));
    else if (lateMs >= c.lateStartMs)
        elog::warning(QStringLiteral("Lejátszás"), TR("Késve indult: „%1” %2 mp-cel a tervezett időpont után.").arg(title, secText(lateMs)));
}

void netTimed(const QString &what, qint64 ms, bool ok)
{
    const Config c = config();
    if (!c.network || !ok || ms < c.netSlowMs) return;
    elog::writeKeyed(elog::Warning, QStringLiteral("Hálózat"), TR("Lassú válasz: %1 · %2 mp").arg(what, secText(ms)),
                     QStringLiteral("diag:net:") + what, 10 * 60000);
}

// ---------------------------------------------------------------- összegzés

QString systemSummary()
{
    QStringList l;
    l << QStringLiteral("Éter %1").arg(QStringLiteral(ETER_VERSION));
    l << TR("Készült: %1").arg(eter::isoWall(eter::wallNow()));
    l << TR("Rendszer: %1 (%2, %3), Qt %4").arg(QSysInfo::prettyProductName(), QSysInfo::kernelVersion(), QSysInfo::currentCpuArchitecture(),
                                                 QString::fromLatin1(qVersion()));
    l << TR("Processzormagok: %1 · memória a gépben: %2 MB").arg(QThread::idealThreadCount()).arg(totalRamMB());
    l << TR("A program most: %1").arg(usageText(usage(), -1));
    if (auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance())) {
        int i = 0;
        for (QScreen *s : app->screens())
            l << TR("Kijelző %1: %2×%3, nagyítás %4, %5 Hz").arg(++i).arg(s->geometry().width()).arg(s->geometry().height())
                     .arg(s->devicePixelRatio()).arg(qRound(s->refreshRate()));
    }
    const Config c = config();
    l << TR("Diagnosztika: %1 szint").arg(c.detailed ? TR("részletes") : TR("alap"));
    l << TR("Naplók: %1").arg(QDir::toNativeSeparators(elog::directory()));
    return l.join(QLatin1Char('\n'));
}

// ---------------------------------------------------------------- hibajelentés (.zip)

namespace {

quint32 crc32(const QByteArray &data)
{
    static quint32 table[256];
    static bool init = false;
    if (!init) {
        for (quint32 i = 0; i < 256; ++i) {
            quint32 c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        init = true;
    }
    quint32 c = 0xFFFFFFFFu;
    for (char ch : data) c = table[(c ^ quint8(ch)) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

void put16(QByteArray &b, quint16 v) { b.append(char(v & 0xFF)).append(char(v >> 8)); }
void put32(QByteArray &b, quint32 v) { put16(b, quint16(v & 0xFFFF)); put16(b, quint16(v >> 16)); }

// Egyszerű ZIP-író: deflate (a Qt zlib-tömörítéséből a fejléc és a záró ellenőrzőösszeg nélkül), UTF-8 nevek.
class ZipWriter
{
public:
    explicit ZipWriter(QFile *f) : f_(f) {}
    bool add(const QString &name, const QByteArray &data)
    {
        const QByteArray nm = name.toUtf8();
        QByteArray comp = qCompress(data, 6);
        // qCompress: 4 bájt hossz + zlib (2 bájt fejléc … 4 bájt adler32)
        bool deflated = comp.size() > 10;
        QByteArray body = deflated ? comp.mid(6, comp.size() - 10) : data;
        if (!deflated || body.size() >= data.size()) {
            body = data;
            deflated = false;
        }
        const quint32 crc = crc32(data);
        const QDateTime t = eter::wallNow();
        const quint16 dosTime = quint16((t.time().hour() << 11) | (t.time().minute() << 5) | (t.time().second() / 2));
        const quint16 dosDate = quint16(((t.date().year() - 1980) << 9) | (t.date().month() << 5) | t.date().day());
        Entry e{nm, crc, quint32(body.size()), quint32(data.size()), quint32(f_->pos()), deflated, dosTime, dosDate};
        QByteArray h;
        put32(h, 0x04034b50);
        put16(h, 20);
        put16(h, 0x0800);                      // UTF-8 név
        put16(h, deflated ? 8 : 0);
        put16(h, dosTime);
        put16(h, dosDate);
        put32(h, crc);
        put32(h, e.csize);
        put32(h, e.usize);
        put16(h, quint16(nm.size()));
        put16(h, 0);
        h += nm;
        if (f_->write(h) != h.size() || f_->write(body) != body.size()) return false;
        entries_.push_back(e);
        return true;
    }
    bool finish()
    {
        const quint32 cdStart = quint32(f_->pos());
        QByteArray cd;
        for (const Entry &e : entries_) {
            put32(cd, 0x02014b50);
            put16(cd, 20);
            put16(cd, 20);
            put16(cd, 0x0800);
            put16(cd, e.deflated ? 8 : 0);
            put16(cd, e.time);
            put16(cd, e.date);
            put32(cd, e.crc);
            put32(cd, e.csize);
            put32(cd, e.usize);
            put16(cd, quint16(e.name.size()));
            put16(cd, 0);
            put16(cd, 0);
            put16(cd, 0);
            put16(cd, 0);
            put32(cd, 0);
            put32(cd, e.offset);
            cd += e.name;
        }
        QByteArray end;
        put32(end, 0x06054b50);
        put16(end, 0);
        put16(end, 0);
        put16(end, quint16(entries_.size()));
        put16(end, quint16(entries_.size()));
        put32(end, quint32(cd.size()));
        put32(end, cdStart);
        put16(end, 0);
        return f_->write(cd) == cd.size() && f_->write(end) == end.size();
    }

private:
    struct Entry {
        QByteArray name;
        quint32 crc, csize, usize, offset;
        bool deflated;
        quint16 time, date;
    };
    QFile *f_;
    QVector<Entry> entries_;
};

// A beállítások szövegként, a titkok és a címek nélkül.
QByteArray settingsText()
{
    static const QRegularExpression secret(QStringLiteral("pass|secret|token|key|apikey|url|host|user|mail|address|webhook|server/"),
                                           QRegularExpression::CaseInsensitiveOption);
    QSettings s;
    QStringList out;
    QStringList keys = s.allKeys();
    keys.sort();
    for (const QString &k : keys) {
        if (k.startsWith(QLatin1String("uiCustom/")) || k.contains(QLatin1String("geometry"), Qt::CaseInsensitive)
            || k.contains(QLatin1String("State"), Qt::CaseSensitive))
            continue;                          // ablakhelyek, elrendezés: nagyok és nem érdekesek
        QString v = s.value(k).toString();
        if ((secret.match(k).hasMatch() || secrets::keys().contains(k)) && !v.isEmpty()) v = QStringLiteral("***");
        if (v.size() > 300) v = v.left(300) + QStringLiteral("…");
        out << QStringLiteral("%1 = %2").arg(k, v);
    }
    return out.join(QLatin1Char('\n')).toUtf8();
}

// A beállított titkok és címek (jelszó, kulcs, szerver, weboldal): a naplókban is kitakarjuk őket.
QStringList secretValues()
{
    static const QRegularExpression secret(QStringLiteral("pass|secret|token|key|apikey|url|host|user|mail|address|webhook|server/"),
                                           QRegularExpression::CaseInsensitiveOption);
    QSettings s;
    QStringList out;
    for (const QString &v : secrets::plainValues()) {
        if (v.size() < 4) continue;
        out << v;
        if (const QUrl u(v); u.isValid() && u.host().size() >= 4) out << u.host();
    }
    for (const QString &k : s.allKeys()) {
        if (!secret.match(k).hasMatch() || k.startsWith(QLatin1String("uiCustom/")) || k.contains(QLatin1String("Shortcut"), Qt::CaseInsensitive))
            continue;
        const QString v = s.value(k).toString().trimmed();
        if (v.size() < 4 || v == QLatin1String("true") || v == QLatin1String("false")) continue;
        out << v;
        const QUrl u = QUrl::fromUserInput(v);
        if (u.isValid() && u.host().size() >= 4) out << u.host();
    }
    out.removeDuplicates();
    std::sort(out.begin(), out.end(), [](const QString &a, const QString &b) { return a.size() > b.size(); });
    return out;
}

QByteArray masked(const QByteArray &data, const QStringList &secrets)
{
    if (secrets.isEmpty()) return data;
    QString t = QString::fromUtf8(data);
    for (const QString &v : secrets) t.replace(v, QStringLiteral("***"));
    return t.toUtf8();
}

QFileInfoList logFiles(int days)
{
    QFileInfoList out;
    const QDate from = eter::today().addDays(-(std::max(1, days) - 1));
    for (const QFileInfo &fi : QDir(elog::directory()).entryInfoList({QStringLiteral("eter-*.txt")}, QDir::Files, QDir::Name)) {
        const QDate d = QDate::fromString(fi.completeBaseName().mid(5), Qt::ISODate);
        if (!d.isValid() || d >= from) out << fi;
    }
    return out;
}

QFileInfoList crashFiles()
{
    QFileInfoList out;
    // Az összeomlás hívási lánca a napi naplóba kerül (az a naplókkal jön); külön csak a gyanús fájl jegyzéke, és a
    // napló előtti (az indulás legelején történt) összeomlás fájlja, ha az máshol van.
    for (const QString &p : {crash::logPath(), crash::suspectFilePath()}) {
        if (p.isEmpty() || !QFileInfo::exists(p)) continue;
        const QFileInfo fi(p);
        if (fi.fileName().startsWith(QLatin1String("eter-")) && QDir(fi.absolutePath()) == QDir(elog::directory())) continue;
        out << fi;
    }
    return out;
}

QFileInfoList dumpFiles(int days)
{
    QFileInfoList out;
    const QDateTime from = eter::wallNow().addDays(-std::max(1, days));
    for (const QFileInfo &fi : QDir(dumpsDir()).entryInfoList({QStringLiteral("*.dmp")}, QDir::Files, QDir::Time))
        if (fi.lastModified() >= from) out << fi;
    return out;
}

} // namespace

QList<ReportPart> reportParts(const ReportOptions &o)
{
    QList<ReportPart> parts;
    if (o.summary) parts << ReportPart{QStringLiteral("osszegzes.txt"), 4096};
    if (o.settings) parts << ReportPart{QStringLiteral("beallitasok.txt"), settingsText().size()};
    if (o.logs)
        for (const QFileInfo &fi : logFiles(o.days)) parts << ReportPart{QStringLiteral("naplok/") + fi.fileName(), fi.size()};
    if (o.crashes)
        for (const QFileInfo &fi : crashFiles()) parts << ReportPart{QStringLiteral("osszeomlas/") + fi.fileName(), fi.size()};
    if (o.dumps)
        for (const QFileInfo &fi : dumpFiles(o.days)) parts << ReportPart{QStringLiteral("memoriakepek/") + fi.fileName(), fi.size()};
    return parts;
}

bool writeReport(const QString &zipPath, const ReportOptions &o, QString *err)
{
    QFile f(zipPath);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (err) *err = f.errorString();
        return false;
    }
    ZipWriter z(&f);
    bool ok = true;
    if (o.summary) {
        QString s = systemSummary();
        if (!o.extraSummary.isEmpty()) s += QStringLiteral("\n\n") + o.extraSummary;
        ok = ok && z.add(QStringLiteral("osszegzes.txt"), masked(s.toUtf8(), secretValues()));
    }
    if (o.settings) ok = ok && z.add(QStringLiteral("beallitasok.txt"), settingsText());
    const QStringList secrets = secretValues();
    auto addFile = [&](const QString &dir, const QFileInfo &fi, bool text) {
        QFile in(fi.absoluteFilePath());
        if (!in.open(QIODevice::ReadOnly)) return true;     // ami közben eltűnt, kimarad
        const QByteArray data = in.readAll();
        return z.add(dir + fi.fileName(), text ? masked(data, secrets) : data);
    };
    if (o.logs)
        for (const QFileInfo &fi : logFiles(o.days)) ok = ok && addFile(QStringLiteral("naplok/"), fi, true);
    if (o.crashes)
        for (const QFileInfo &fi : crashFiles()) ok = ok && addFile(QStringLiteral("osszeomlas/"), fi, true);
    if (o.dumps)
        for (const QFileInfo &fi : dumpFiles(o.days)) ok = ok && addFile(QStringLiteral("memoriakepek/"), fi, false);
    ok = ok && z.finish();
    f.close();
    if (!ok) {
        if (err) *err = TR("A fájl nem írható: %1").arg(zipPath);
        QFile::remove(zipPath);
    }
    return ok;
}

// ---------------------------------------------------------------- fejlesztői próba

QString selfTest()
{
    // A fő szál 2,5 mp-ig foglalt (egy lassú, beágyazott függvényben): az őrszemnek ezt rögzítenie kell.
    QElapsedTimer t;
    t.start();
    volatile double x = 0;
    while (t.elapsed() < 2500) x = x + 1.0;
    return QStringLiteral("blokkolás kész (%1)").arg(double(x) > 0);
}

QByteArray settingsTextForTest() { return settingsText(); }

} // namespace diag
