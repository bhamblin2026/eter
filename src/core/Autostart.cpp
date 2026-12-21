#include "core/Autostart.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSettings>
#include <QStandardPaths>
#include <QTextStream>

namespace autostart {
namespace {
#if defined(Q_OS_WIN)
const char *kRunKey = "HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run";
#elif defined(Q_OS_MACOS)
QString plistPath() { return QDir::homePath() + QStringLiteral("/Library/LaunchAgents/hu.eter.autostart.plist"); }
#else
QString desktopPath()
{
    QString base = qEnvironmentVariable("XDG_CONFIG_HOME");
    if (base.isEmpty()) base = QDir::homePath() + QStringLiteral("/.config");
    return base + QStringLiteral("/autostart/eter.desktop");
}
#endif
} // namespace

QString target()
{
    // AppImage-ből futva az AppImage maga (a kicsomagolt ideiglenes útvonal a következő indításkor már nem létezik).
    const QString appImage = qEnvironmentVariable("APPIMAGE");
    if (!appImage.isEmpty()) return appImage;
    return QCoreApplication::applicationFilePath();
}

bool supported()
{
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS) || defined(Q_OS_LINUX)
    return true;
#else
    return false;
#endif
}

bool enabled()
{
#if defined(Q_OS_WIN)
    QSettings run(QString::fromLatin1(kRunKey), QSettings::NativeFormat);
    const QString v = run.value(QStringLiteral("Eter")).toString();
    return !v.isEmpty() && v.contains(QDir::toNativeSeparators(target()), Qt::CaseInsensitive);
#elif defined(Q_OS_MACOS)
    QFile f(plistPath());
    return f.open(QIODevice::ReadOnly) && QString::fromUtf8(f.readAll()).contains(target());
#else
    QFile f(desktopPath());
    return f.open(QIODevice::ReadOnly) && QString::fromUtf8(f.readAll()).contains(target());
#endif
}

bool setEnabled(bool on, QString *err)
{
#if defined(Q_OS_WIN)
    QSettings run(QString::fromLatin1(kRunKey), QSettings::NativeFormat);
    if (on) run.setValue(QStringLiteral("Eter"), QStringLiteral("\"%1\"").arg(QDir::toNativeSeparators(target())));
    else run.remove(QStringLiteral("Eter"));
    run.sync();
    if (run.status() != QSettings::NoError) {
        if (err) *err = QStringLiteral("registry");
        return false;
    }
    return true;
#else
#if defined(Q_OS_MACOS)
    const QString path = plistPath();
    QString text = QStringLiteral(
                       "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
                       "<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
                       "<plist version=\"1.0\"><dict>\n"
                       "<key>Label</key><string>hu.eter.autostart</string>\n"
                       "<key>ProgramArguments</key><array><string>%1</string></array>\n"
                       "<key>RunAtLoad</key><true/>\n"
                       "</dict></plist>\n")
                       .arg(target().toHtmlEscaped());
#else
    const QString path = desktopPath();
    QString exec = target();
    exec.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    QString text = QStringLiteral("[Desktop Entry]\nType=Application\nName=Éter\nComment=Radio playout\nExec=\"%1\"\n"
                                  "Terminal=false\nX-GNOME-Autostart-enabled=true\n")
                       .arg(exec);
#endif
    if (!on) {
        if (QFile::exists(path) && !QFile::remove(path)) {
            if (err) *err = path;
            return false;
        }
        return true;
    }
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (err) *err = path;
        return false;
    }
    f.write(text.toUtf8());
    return true;
#endif
}
} // namespace autostart
