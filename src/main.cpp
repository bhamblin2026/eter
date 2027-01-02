#include "core/Station.h"
#include "core/NowPlaying.h"
#include "sched/Scheduler.h"
#include "ui/LibraryTree.h"
#include "core/CrashReport.h"
#include "core/Unattended.h"
#include "core/Diag.h"
#include "core/VolumeEnvelope.h"
#include "audio/Engine.h"
#include "db/Database.h"
#include "ui/Library.h"
#include "ui/Shortcuts.h"
Q_GUI_EXPORT bool qt_sendShortcutOverrideEvent(QObject *o, ulong timestamp, int k, Qt::KeyboardModifiers mods,
                                              const QString &text = QString(), bool autorep = false, ushort count = 1);
#include "core/Secrets.h"
#include <QToolBar>
#include <QShortcut>
#include <QMenuBar>
#include <QTreeWidgetItemIterator>
#include <QTreeWidget>
#include "ui/ListImportDialog.h"
#include "ui/CommandPalette.h"
#include "ui/SettingsTransfer.h"
#include "audio/TalkRecorder.h"
#include "ui/StudioClock.h"
#include <QHBoxLayout>
#include "net/RemoteControl.h"
#include <sodium.h>
#include <QCryptographicHash>
#include "ui/MainWindow.h"
#include "ui/ArtistGroupsDialog.h"
#include "ui/FirstStartWizard.h"
#include "ui/PresenterView.h"
#include "ui/Splash.h"
#include "ui/Workspaces.h"
#include "core/BadFiles.h"
#include "stream/StreamManager.h"
#include "ui/StreamPage.h"
#include "ui/MixEditorPage.h"
#include "ui/QuickVtDialog.h"
#include "ui/TransOutEdit.h"
#include "ui/SchedulerPage.h"
#include "ui/AdsPage.h"
#include "ui/RemoteLogDialog.h"
#include "ui/AdReportDialog.h"
#include "sched/AdPlanner.h"
#include "ui/SettingsDialog.h"
#include "core/Autostart.h"
#include "core/ExternalEditor.h"
#include "net/UpdateCheck.h"
#include <QListWidget>
#include "net/Webhooks.h"
#include "ui/InfoWindow.h"
#include "core/ErrorLog.h"
#include "core/ScreenGuard.h"
#include <QSqlError>
#include <QSqlQuery>
#include "ui/MixPreview.h"
#include "midi/MidiControl.h"
#include "ui/PlayerWidget.h"
#include "ui/ChannelMixer.h"
#include <QElapsedTimer>
#include <QCheckBox>
#include <QStyle>
#include <QFontInfo>
#include <QScreen>
#include "ui/Theme.h"

#include <QApplication>
#include "ui/MiniMix.h"
#include "ui/TimedEventsPage.h"
#include <QKeyEvent>
#include <QSettings>
#include <QFile>
#include <QScrollArea>
#include <QDockWidget>
#include "core/ArtistSplit.h"
#include "db/ServerSync.h"
#include "db/DbMigrate.h"
#include "db/Dialect.h"
#include "ui/ServerConfigDialog.h"
#include "ui/UiCustom.h"
#include "ui/UiCustomEditor.h"
#include "db/DbMode.h"
#include "net/ArtistInfo.h"
#include "ui/DateText.h"
#include "ui/CartwallPanel.h"
#include "core/Vocal.h"
#include <QHeaderView>
#include <QMimeData>
#include <QDropEvent>
#include "i18n.h"
#include "core/TagSync.h"
#include "audio/FileTags.h"
#include "ui/TagRereadDialog.h"
#include <QGroupBox>
#include <QSpinBox>
#include <QLineEdit>
#include "ui/ItemEditor.h"
#include "ui/CartwallPanel.h"
#include "ui/PlaylistTable.h"
#include "ui/PlaylistEditorPage.h"
#include <QTableView>
#include <QCommandLineParser>
#include <QDateTime>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollBar>
#include <QToolButton>
#include "ui/Widgets.h"
#include "ui/SchedulerWeights.h"
#include <QDir>
#include <QDoubleSpinBox>
#include <QFileInfo>
#include <QMessageBox>
#include <QSqlQuery>
#include <QStandardPaths>
#include <QTableWidget>
#include <QCursor>
#include <QAbstractButton>
#include <random>
#include <QPointer>
#include <QContextMenuEvent>
#include <QWheelEvent>
#include <QElapsedTimer>
#include <QLockFile>
#include "ui/RemoteEditor.h"
#include "core/MusicKey.h"
#include "core/Vocal.h"
#include "ui/ChannelMixer.h"
#include "ui/MixdownPage.h"
#include "core/LibraryAnalyzer.h"
#include "ui/BackupSync.h"
#include "ui/BackupWindow.h"
#include "net/WebSync.h"
#include "net/StreamFetcher.h"
#include <QRegularExpression>
#include "net/Remote.h"
#include <QTabWidget>
#include <QProcess>
#include <QRandomGenerator>
#include <QElapsedTimer>
#include "audio/Analysis.h"
#include <QTemporaryDir>
#include <QNetworkProxy>
#include <QTimer>
#include <QSessionManager>
#include <QEventLoop>
#include <QProcessEnvironment>
#include <QThread>
#include "audio/ProgramLogger.h"
#include <QStatusBar>
#include <QStackedWidget>

#include <array>
#include <chrono>
#include <cstdio>
#include <memory>
#include <QMenu>
#include <QPlainTextEdit>
#include <QJsonDocument>
#include <QJsonArray>
#include <thread>

// Hangmotor önteszt felület nélkül: betöltés, lejátszás, pozicionálás,
// fájlvég, kiúsztatás és két csatorna keverése egy kimenetre.
static int selfTest(const QString &file, const QString &backend)
{
    using namespace std::chrono_literals;
    using eter::Engine;
    int failures = 0;
    auto check = [&](bool ok, const char *what) {
        std::printf("%s  %s\n", ok ? "OK  " : "HIBA", what);
        if (!ok) ++failures;
    };

    Engine engine;
    std::string err;
    check(engine.init(backend.toStdString(), &err), "hangrendszer indul");
    std::printf("      háttérrendszer: %s\n", engine.backendName().c_str());
    {   // a platform saját hangrendszere benne van-e az automatikus sorrendben (a CI hangkártya nélkül is ellenőrzi)
        const std::vector<std::string> real = Engine::autoBackends();
        std::string all;
        for (const std::string &b : real) all += (all.empty() ? "" : ", ") + b;
        std::printf("      automatikus sorrend: %s\n", all.c_str());
#if defined(_WIN32)
        const char *own = "WASAPI";
#elif defined(__APPLE__)
        const char *own = "Core Audio";
#else
        const char *own = "PulseAudio";
#endif
        if (real.empty() || real.front() != own) {
            std::printf("HIBA: a platform hangrendszere (%s) hiányzik az automatikus sorrendből\n", own);
            return 1;
        }
    }
    for (const auto &d : engine.devices())
        std::printf("      kimenet: %s%s\n", d.name.c_str(), d.isDefault ? " (alapértelmezett)" : "");
    for (int ch = 0; ch < Engine::ChannelCount; ++ch)
        check(engine.setRoute(static_cast<Engine::Channel>(ch), {}, &err), "csatorna kimenetre kötve");

    // Frissen megnyitott kimenet (főleg alvó állapotból) akár 1 mp késéssel kezd adatot kérni.
    std::this_thread::sleep_for(1500ms);

    auto &a = engine.source(Engine::Player1);
    auto &b = engine.source(Engine::Player2);
    check(a.load(file.toStdString(), &err), "fájl betöltése az 1-es lejátszóba");
    check(b.load(file.toStdString(), &err), "fájl betöltése a 2-es lejátszóba");
    if (failures) {
        std::printf("      %s\n", err.c_str());
        return 1;
    }

    std::vector<float> peaks;
    int64_t total = 0;
    std::atomic<bool> cancel{false};
    check(eter::scanPeaks(file.toStdString(), 1200, peaks, total, cancel), "hullámforma elkészül");
    std::printf("      hossz: %.2f s (konténer szerint %.2f s)\n", total / 48000.0, a.duration() / 48000.0);
    a.setDuration(total);
    b.setDuration(total);

    float l, r;
    a.play();
    std::this_thread::sleep_for(1500ms);
    const double pos = a.position() / 48000.0;
    std::printf("      1,5 s után a pozíció: %.2f s\n", pos);
    check(pos > 1.2 && pos < 1.8, "a lejátszás valós időben halad");
    a.takePeaks(l, r);
    check(l > 0.f || r > 0.f, "van jel a szintmérőn");

    // Két csatorna egyszerre ugyanazon a kimeneten
    b.play();
    std::this_thread::sleep_for(500ms);
    b.takePeaks(l, r);
    check(a.playing() && b.playing() && (l > 0.f || r > 0.f), "két lejátszó együtt szól egy kimeneten");

    b.fadeOutAndStop(400);
    std::this_thread::sleep_for(900ms);
    check(!b.playing() && b.takeFinished(), "kiúsztatás után megáll");

    const int64_t target = std::max<int64_t>(0, total - 48000);
    a.seek(target);
    std::this_thread::sleep_for(300ms);
    const double after = a.position() / 48000.0;
    std::printf("      pozicionálás %.2f s-re, 0,3 s múlva: %.2f s\n", target / 48000.0, after);
    check(after >= target / 48000.0 && after < target / 48000.0 + 0.6, "pozicionálás pontos");
    std::this_thread::sleep_for(1500ms);
    check(!a.playing() && a.takeFinished(), "a fájl végén megáll és jelez");
    std::printf("      végpozíció: %.2f s\n", a.position() / 48000.0);
    check(std::llabs(a.position() - total) < 4800, "a végpozíció egyezik a hosszal");

    a.stop();
    std::this_thread::sleep_for(100ms);
    check(a.position() == 0, "stop után az elejére áll");

    // Útválasztás váltása: külön eszközre, majd vissza közösre
    const auto devs = engine.devices();
    if (!devs.empty()) {
        check(engine.setRoute(Engine::Player2, devs.front().name, &err), "2-es lejátszó átkötése névvel megadott kimenetre");
        check(engine.setRoute(Engine::Player2, {}, &err), "visszakötés az alapértelmezettre");
    }
    if (devs.size() >= 2) {
        // Két külön kimenet egyszerre: mindkét lejátszó a sajátján halad.
        check(engine.setRoute(Engine::Player1, devs[0].name, &err), "1-es lejátszó az első kimeneten");
        check(engine.setRoute(Engine::Player2, devs[1].name, &err), "2-es lejátszó a második kimeneten");
        b.stop();
        std::this_thread::sleep_for(1500ms);
        a.play();
        b.play();
        std::this_thread::sleep_for(1000ms);
        const double pa = a.position() / 48000.0, pb = b.position() / 48000.0;
        std::printf("      1 s után: 1-es %.2f s, 2-es %.2f s\n", pa, pb);
        check(pa > 0.7 && pa < 1.3 && pb > 0.7 && pb < 1.3, "két külön kimenet egyszerre szól");
        a.stop();
        b.stop();
        check(engine.setRoute(Engine::Player1, {}, &err) && engine.setRoute(Engine::Player2, {}, &err),
              "vissza az alapértelmezett kimenetre");
    }
    check(!engine.setRoute(Engine::Pfl, "nem létező kimenet", &err), "nem létező kimenet hibát ad");
    check(engine.setRoute(Engine::Pfl, {}, &err), "hiba után újra beköthető");

    engine.shutdown();
    std::printf("%s\n", failures ? "ÖNTESZT SIKERTELEN" : "ÖNTESZT RENDBEN");
    return failures ? 1 : 0;
}

// Szerkesztő oldali forgatókönyv: csatlakozás, majd sorban: átrendezés, mix mentése (a Mix editoron át),
// ráfektetés, törlés; végül a playouttól visszakapott állapot.
static void runEditorTest(RemoteEditorWindow &editor)
{
    auto step = std::make_shared<int>(0);
    QObject::connect(editor.client(), &remote::Client::failed, &editor, [](const QString &why) {
        std::printf("szerkesztő: nem sikerült: %s\n", qPrintable(why));
        std::fflush(stdout);
        QApplication::exit(2);
    });
    QObject::connect(editor.client(), &remote::Client::loggedIn, &editor, [](const QString &v) {
        std::printf("szerkesztő: belépve (playout %s)\n", qPrintable(v));
    });
    QObject::connect(&editor, &RemoteEditorWindow::opAnswered, &editor, [](int id, bool ok, const QString &err) {
        std::printf("szerkesztő: válasz #%d: %s %s\n", id, ok ? "rendben" : "elutasítva", qPrintable(err));
        std::fflush(stdout);
    });
    auto idOf = [&editor](const QString &title) {
        QSqlQuery q;
        q.prepare("SELECT e.id FROM playlist_entries e JOIN items i ON i.id = e.item_id WHERE i.title = ? ORDER BY e.id LIMIT 1");
        q.addBindValue(title);
        q.exec();
        Q_UNUSED(editor);
        return q.next() ? q.value(0).toInt() : 0;
    };
    QObject::connect(&editor, &RemoteEditorWindow::stateApplied, &editor, [&editor, step, idOf] {
        if (*step != 0) return;
        *step = 1;
        std::printf("szerkesztő: állapot: %s\n", qPrintable(editor.debugState()));
        {
            QSqlQuery q("SELECT file_path FROM items WHERE title = 'a'");
            if (q.next()) std::printf("szerkesztő: „a” fájlja itt: %s (megvan: %d)\n", qPrintable(q.value(0).toString()),
                                      QFileInfo::exists(q.value(0).toString()));
        }
        const int a = idOf("a"), b = idOf("hirek"), c = idOf("b"), d = idOf("c");
        QTimer::singleShot(500, &editor, [&editor, d, c] {
            std::printf("szerkesztő: „c” áthelyezése „b” elé\n");
            editor.requestMove(d, c);
        });
        QTimer::singleShot(1800, &editor, [&editor, a, b] {
            std::printf("szerkesztő: egyedi mix a → hirek, 5,0 mp (a Mix editoron át)\n");
            editor.mixPage()->quickSetMix(a, b, 5000);
        });
        QTimer::singleShot(3100, &editor, [&editor, b] {
            std::printf("szerkesztő: „hirek” ráfektetése\n");
            editor.requestOverlay(b, true);
        });
        QTimer::singleShot(4400, &editor, [&editor, c] {
            std::printf("szerkesztő: „b” törlése\n");
            editor.requestRemove(c);
        });
        QTimer::singleShot(5700, &editor, [&editor, a] {
            std::printf("szerkesztő: a lejátszott/szóló elem áthelyezése (el kell utasítani)\n");
            editor.requestMove(a, 0);
        });
        QTimer::singleShot(7500, &editor, [&editor] {
            std::printf("szerkesztő: végső állapot: %s\n", qPrintable(editor.debugState()));
            std::printf("szerkesztő: figyelmeztetés: %s\n", editor.warningText().isEmpty() ? "nincs" : qPrintable(editor.warningText()));
            editor.grab().save("editor.png");
            std::fflush(stdout);
            QApplication::exit(0);
        });
    });
}

// Szerkesztő mód, második forgatókönyv: beszúrás a hangtárból, fájl és voice track feltöltése, jogok.
static void runEditorTest2(RemoteEditorWindow &editor)
{
    auto step = std::make_shared<int>(0);
    QObject::connect(editor.client(), &remote::Client::failed, &editor, [](const QString &why) {
        std::printf("szerkesztő: nem sikerült: %s\n", qPrintable(why));
        std::fflush(stdout);
        QApplication::exit(2);
    });
    QObject::connect(editor.client(), &remote::Client::loggedIn, &editor, [&editor](const QString &) {
        std::printf("szerkesztő: belépve, jogok: [%s]\n", qPrintable(editor.client()->perms().join(',')));
        std::fflush(stdout);
    });
    QObject::connect(&editor, &RemoteEditorWindow::opAnswered, &editor, [](int id, bool ok, const QString &err) {
        std::printf("szerkesztő: válasz #%d: %s %s\n", id, ok ? "rendben" : "elutasítva", qPrintable(err));
        std::fflush(stdout);
    });
    auto entryOf = [](const QString &title) {
        QSqlQuery q;
        q.prepare("SELECT e.id FROM playlist_entries e JOIN items i ON i.id = e.item_id WHERE i.title = ? ORDER BY e.id LIMIT 1");
        q.addBindValue(title);
        q.exec();
        return q.next() ? q.value(0).toInt() : 0;
    };
    auto itemOf = [](const QString &title) {
        QSqlQuery q;
        q.prepare("SELECT id FROM items WHERE title = ?");
        q.addBindValue(title);
        q.exec();
        return q.next() ? q.value(0).toInt() : 0;
    };
    QObject::connect(&editor, &RemoteEditorWindow::stateApplied, &editor, [&editor, step, entryOf, itemOf] {
        if (*step != 0) return;
        *step = 1;
        std::printf("szerkesztő: állapot: %s\n", qPrintable(editor.debugState()));
        std::fflush(stdout);
        QTimer::singleShot(400, &editor, [&editor, entryOf, itemOf] {
            std::printf("szerkesztő: „c” beszúrása a hangtárból „hirek” elé\n");
            editor.requestInsert({itemOf("c")}, entryOf("hirek"));
        });
        QTimer::singleShot(1200, &editor, [&editor, entryOf] {
            std::printf("szerkesztő: „b” áthelyezése a végére (sorrend joga kell)\n");
            editor.requestMove(entryOf("b"), 0);
        });
        QTimer::singleShot(2000, &editor, [&editor] {
            const QString f = qEnvironmentVariable("ETER_EDITOR_UPLOAD");
            if (f.isEmpty()) return;
            int cat = 0;
            QSqlQuery q("SELECT id FROM categories WHERE kind = 'music' LIMIT 1");
            if (q.next()) cat = q.value(0).toInt();
            std::printf("szerkesztő: feltöltés: %s\n", qPrintable(QFileInfo(f).fileName()));
            std::fflush(stdout);
            editor.uploadFile(f, cat, false, QString(), [&editor](int id) {
                std::printf("szerkesztő: feltöltve, új elem: %d\n", id);
                std::fflush(stdout);
                if (id) editor.requestInsert({id}, 0);
            });
        });
        QTimer::singleShot(2200, &editor, [&editor] {
            const QString f = qEnvironmentVariable("ETER_EDITOR_VT");
            if (f.isEmpty()) return;
            std::printf("szerkesztő: voice track feltöltése: %s\n", qPrintable(QFileInfo(f).fileName()));
            editor.uploadFile(f, 0, true, QStringLiteral("Teszt VT"), [](int id) {
                std::printf("szerkesztő: voice track feltöltve, új elem: %d\n", id);
                QSqlQuery q;
                q.prepare("SELECT i.title, c.kind, i.file_path FROM items i JOIN categories c ON c.id = i.category_id WHERE i.id = ?");
                q.addBindValue(id);
                q.exec();
                if (q.next()) std::printf("szerkesztő: a tükörben: %s (%s) %s\n", qPrintable(q.value(0).toString()), qPrintable(q.value(1).toString()),
                                          qPrintable(q.value(2).toString()));
                std::fflush(stdout);
            });
        });
        QTimer::singleShot(qEnvironmentVariableIsSet("ETER_EDITOR_END") ? qEnvironmentVariableIntValue("ETER_EDITOR_END") : 9000, &editor, [&editor] {
            std::printf("szerkesztő: végső állapot: %s\n", qPrintable(editor.debugState()));
            editor.grab().save("editor2.png");
            std::fflush(stdout);
            QApplication::exit(0);
        });
    });
}

// Az eseménykezelésben keletkező C++ kivétel nem zárja be a programot: a hibanaplóba kerül, és az esemény elvész.
class EterApplication : public QApplication {
public:
    using QApplication::QApplication;
    bool notify(QObject *receiver, QEvent *event) override
    {
        try {
            return QApplication::notify(receiver, event);
        } catch (const std::exception &ex) {
            elog::error(QStringLiteral("Felület"), TR("Kivétel az eseménykezelésben (%1, esemény %2): %3")
                                                       .arg(QString::fromLatin1(receiver ? receiver->metaObject()->className() : "?"))
                                                       .arg(int(event ? event->type() : 0))
                                                       .arg(QString::fromLocal8Bit(ex.what())));
        } catch (...) {
            elog::error(QStringLiteral("Felület"), TR("Ismeretlen kivétel az eseménykezelésben (%1, esemény %2)")
                                                       .arg(QString::fromLatin1(receiver ? receiver->metaObject()->className() : "?"))
                                                       .arg(int(event ? event->type() : 0)));
        }
        return false;
    }
};

int main(int argc, char **argv)
{
    // Figyelő folyamat (váratlan leállás utáni újraindítás): felület nélkül, semmi más nem indul el.
    if (argc > 1 && std::strcmp(argv[1], "--watch") == 0) return unattended::watcher(argc, argv);
    // Alapból X11 (Wayland alatt XWayland) – ott a rendszer rajzolja az ablakkeretet;
    // ha az nem érhető el, natív Wayland. A QT_QPA_PLATFORM változóval felülbírálható.
#ifdef Q_OS_LINUX
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "xcb;wayland");
#endif
    // Az önteszthez nem kell kijelző: felület nélküli alkalmazásként fut.
    bool headless = false;
    for (int i = 1; i < argc; ++i)
        if (QByteArray(argv[i]).startsWith("--selftest")) headless = true;
    station::select(argc, argv);               // melyik állomás beállításfájlja (az alapállomásé: „Eter”)
    // A felület mérete (Beállítások → Megjelenés): a Qt méretezése az alkalmazás létrehozása előtt.
    if (!headless && qEnvironmentVariableIsEmpty("QT_SCALE_FACTOR")) {
        const int pct = QSettings(QSettings::NativeFormat, QSettings::UserScope, QStringLiteral("Eter"), station::settingsApp(station::current()))
                            .value(QStringLiteral("ui/scale"), 100).toInt();
        // 100 % alatt (1-nél kisebb szorzó) a Qt hibásan rajzol (elcsúszott, levágott elemek): ott nincs méretezés.
        if (pct > 100 && pct <= 200) qputenv("QT_SCALE_FACTOR", QByteArray::number(pct / 100.0, 'f', 2));
    }
    elog::startupMark("start");
    std::unique_ptr<QCoreApplication> holder(headless ? new QCoreApplication(argc, argv)
                                                      : new EterApplication(argc, argv));
    QCoreApplication &app = *holder;
    elog::startupMark("a Qt indítása");
    QApplication::setOrganizationName("Eter");
    QApplication::setApplicationName(station::settingsApp(station::current()));
    if (!headless) QApplication::setApplicationDisplayName(QStringLiteral("Éter"));
    QApplication::setApplicationVersion(ETER_VERSION);
    if (qEnvironmentVariableIsSet("ETER_SRVVER_TEST")) {   // fejlesztéshez: a szerververzió-ellenőrzés
        for (const char *v : {"10.1.48-MariaDB-0ubuntu0.18.04.1", "5.5.5-10.1.48-MariaDB", "5.5.68-MariaDB", "10.4.34-MariaDB",
                              "10.5.0-MariaDB", "10.11.14-MariaDB-0ubuntu0.24.04.1", "11.4.2-MariaDB", "8.0.12", "8.0.13",
                              "8.4.3", "5.7.44-log", "9.1.0", ""})
            std::printf("%-36s %s\n", v, sqlsrv::versionProblem(QString::fromLatin1(v)).isEmpty() ? "jó" : "RÉGI");
        return 0;
    }
    if (!headless) QApplication::setDesktopFileName("eter");
    // Hibanapló a program mappájában (logs/eter-ÉÉÉÉ-HH-NN.txt): hibák, figyelmeztetések, váratlan kilépés, összeomlás.
    if (!headless) {
        QString role = QStringLiteral("playout");
        for (int i = 1; i < argc; ++i) {
            const QByteArray a(argv[i]);
            if (a == "--editor") role = QStringLiteral("editor");
            else if (a == "--backup") role = QStringLiteral("backup");
            else if (a.startsWith("--") && a.endsWith("test")) role = QStringLiteral("test");
        }
        elog::init(role);
    } else {
        QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
        if (dir.isEmpty()) dir = QDir::homePath();
        crash::install(QDir(dir).filePath(QStringLiteral("crash.log")));
    }
    // Az előző összeomlást okozó hangfájl a kihagyandók közé (hogy ne omoljon össze újra és újra ugyanattól).
    badfiles::init();
    // Importált beállítások (Eszközök → Beállítások importálása): az előző futás készítette elő.
    if (!headless)
        if (const int n = settingsx::applyPending(); n > 0)
            elog::info(QStringLiteral("Indítás"), QStringLiteral("Importált beállítások betöltve: %1 kulcs").arg(n));

    // A felület nyelve: alapból angol, a Beállításokban váltható (újraindítás után érvényes).
    // A fejlesztői forgatókönyvek a magyar feliratokra hivatkoznak, ezért azok magyarul futnak.
    {
        bool testRun = false;
        for (int i = 1; i < argc; ++i)
            if (QByteArray(argv[i]).startsWith("--") && QByteArray(argv[i]).contains("test")) testRun = true;
        QString lang = qEnvironmentVariable("ETER_LANG");
        if (lang.isEmpty()) lang = testRun ? QStringLiteral("hu") : QSettings().value("ui/language", QStringLiteral("en")).toString();
        i18n::setLanguage(lang);
        if (qEnvironmentVariableIsSet("ETER_I18N_TEST")) {
            // Fejlesztői ellenőrzés: a nyelvlista, a nevek, a külső fájl hatása. Kilép.
            QStringList names;
            for (const QString &c : i18n::languages()) names << c + QStringLiteral("=") + i18n::languageName(c);
            fprintf(stderr, "LANGS %s\n", qPrintable(names.join(QLatin1Char(' '))));
            fprintf(stderr, "CUR %s locale=%s\n", qPrintable(i18n::language()), qPrintable(i18n::locale().name()));
            for (const QString &k : qEnvironmentVariable("ETER_I18N_TEST").split(QLatin1Char('|')))
                fprintf(stderr, "TR [%s] -> [%s]\n", qPrintable(QString(k).replace(QLatin1Char('\n'), QStringLiteral("<NL>"))),
                        qPrintable(i18n::text(k.toUtf8().constData()).replace(QLatin1Char('\n'), QStringLiteral("<NL>"))));
            fflush(stderr);
            std::_Exit(0);
        }
    }

    if (qEnvironmentVariable("ETER_SECRETS_TEST") == QLatin1String("seed")) {
        // Fejlesztéshez: régi, sima szövegű jelszavak a beállításokban (a következő indítás titkosítja őket).
        QSettings s;
        s.setValue("sql/password", "sqltitok");
        s.setValue("web/key", "webtitok");
        s.setValue("nowplaying/icecastPassword", "icetitok");
        s.setValue("backup/key", QByteArray("YmFja3VwdGl0b2s="));
        s.setValue("remote/key", QByteArray("a2V5dGl0b2s="));
        s.setValue("stream/encoders", QByteArray(R"([{"id":"e1","name":"Fo","host":"h","port":8000,"password":"streamtitok"}])"));
        s.setValue("remote/users", QByteArray(R"([{"name":"Anna","salt":"c2FsdA==","key":"YW5uYXRpdG9r","perms":["order"]}])"));
        s.setValue("remoteEditor/stations", QByteArray(R"([{"name":"S","host":"10.0.0.1","port":7399,"user":"u","salt":"c2FsdA==","key":"c3RhdGlvbg=="}])"));
        s.setValue("webhooks/list", QByteArray(R"([{"id":"w1","name":"D","url":"https://discord.com/api/webhooks/123/ABCDEFGHIJKLMNOPQRSTUVWX","headers":"Authorization: hooktitok","enabled":true},{"id":"w2","name":"Sima","url":"http://pelda.hu/hook","enabled":true}])"));
        s.setValue("presenter/pin", QString::fromLatin1(QCryptographicHash::hash("eter-presenter:4321", QCryptographicHash::Sha256).toHex()));
        return 0;
    }
    secrets::migrate();                                    // a tárolt jelszavak titkosítása (a régi, sima szövegűeké is)
    if (!headless) settingsx::cleanOldBackups();
    if (const QString what = qEnvironmentVariable("ETER_SECRETS_TEST"); !what.isEmpty()) {
        const auto show = [](const char *w) {
            const auto np = NowPlaying::loadConfig();
            const auto users = remote::loadUsers();
            const auto st = RemoteTarget::saved();
            StreamManager sm;
            Webhooks wh;
            QStringList u, h, e;
            for (const auto &x : users) u << x.name + QLatin1Char('=') + QString::fromLatin1(x.key);
            for (const auto &x : wh.hooks()) h << x.url + QLatin1Char('/') + x.headers + (x.enabled ? QStringLiteral("/be") : QStringLiteral("/ki"));
            for (const auto *x : sm.encoders()) e << x->config().password;
            std::printf("%s: sql=%s web=%s ice=%s backup=%s users=%s station=%s stream=%s hooks=%s pin4321=%d pin1111=%d\n", w,
                        qPrintable(sqlsrv::Config::load().password), qPrintable(WebSync::loadConfig().key), qPrintable(np.icecastPassword),
                        BackupWindow::loadConfig().key.constData(), qPrintable(u.join(' ')), st.isEmpty() ? "-" : st.first().key.constData(),
                        qPrintable(e.join(' ')), qPrintable(h.join(' ')), PresenterView::checkPin("4321"), PresenterView::checkPin("1111"));
        };
        show("olvasva");
        // Mentés és újraolvasás a program saját útján.
        sqlsrv::Config::load().save();
        WebSync::saveConfig(WebSync::loadConfig());
        NowPlaying::saveConfig(NowPlaying::loadConfig());
        BackupWindow::saveConfig(BackupWindow::loadConfig());
        remote::saveUsers(remote::loadUsers());
        { StreamManager sm; sm.save(); Webhooks w; w.setHooks(w.hooks()); }
        show("visszamentve");
        const QJsonObject bare = settingsx::exportSettings(settingsx::groups(), false), full = settingsx::exportSettings(settingsx::groups(), true);
        const auto count = [](const QJsonObject &o) {
            const QByteArray t = QJsonDocument(o).toJson(QJsonDocument::Compact);
            QByteArray dec;
            for (const QJsonValue &v : o.value("settings").toObject()) {      // a kódolt bájtsorok kibontva
                QByteArray r = QByteArray::fromBase64(v.toObject().value("$qvariant").toString().toLatin1());
                dec += r;
            }
            int n = 0;
            for (const char *x : {"sqltitok", "webtitok", "icetitok", "YmFja3VwdGl0b2s", "a2V5dGl0b2s", "streamtitok", "YW5uYXRpdG9r", "c3RhdGlvbg", "ABCDEFGHIJKLMNOPQRSTUVWX", "hooktitok"})
                n += (t.contains(x) || dec.contains(x));
            return QStringLiteral("%1 titok, titkosított érték: %2").arg(n).arg(t.contains("eter1:") || dec.contains("eter1:"));
        };
        std::printf("mentés jelszó nélkül: %s · jelszóval: %s (10 titok van)\n", qPrintable(count(bare)), qPrintable(count(full)));
        std::printf("hibajelentés beállításai: %s\n", diag::settingsTextForTest().contains("titok") ? "TITOK (hiba)" : "tiszta");
        settingsx::importSettings(bare, settingsx::groups());
        show("jelszó nélküli mentés vissza ugyanide");
        if (what == QLatin1String("wipe")) {
            QSettings().clear();
            settingsx::importSettings(bare, settingsx::groups());
            show("üres gépre jelszó nélkül");
            QSettings().clear();
            settingsx::importSettings(full, settingsx::groups());
            show("üres gépre jelszóval");
        }
        QSettings().sync();
        return 0;
    }

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Éter – rádiós adáslebonyolító"));
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption backendOpt("backend", QStringLiteral("Hangrendszer: pulseaudio, alsa, jack (Linux), wasapi, dsound (Windows), coreaudio (macOS) vagy null."), "név");
    QCommandLineOption selfTestOpt("selftest", QStringLiteral("Hangmotor önteszt a megadott hangfájllal."), "fájl");
    QCommandLineOption shotOpt("screenshot", QStringLiteral("Képernyőkép mentése és kilépés (fejlesztéshez)."), "png");
    QCommandLineOption iconOpt("write-icon", QStringLiteral("Az alkalmazásikon mentése PNG-be."), "png");
    QCommandLineOption uiTestOpt("uitest", QStringLiteral("Felületi forgatókönyv futtatása (fejlesztéshez)."));
    QCommandLineOption stationOpt("station", QStringLiteral("Melyik állomással induljon (az azonosítója; lásd Beállítások → Állomások)."), "azonosító");
    QCommandLineOption dbOpt("db", QStringLiteral("Az adatbázisfájl helye (alapból ~/.local/share/eter/library.sqlite)."), "fájl");
    QCommandLineOption importTestOpt("importtest", QStringLiteral("Importálás kipróbálása a megadott mappával (fejlesztéshez)."), "mappa");
    QCommandLineOption plTestOpt("pltest", QStringLiteral("Playlist szerkesztő forgatókönyv (fejlesztéshez)."));
    QCommandLineOption cartTestOpt("carttest", QStringLiteral("Cartwall forgatókönyv (fejlesztéshez)."));
    QCommandLineOption editTestOpt("edittest", QStringLiteral("Elemszerkesztő forgatókönyv (fejlesztéshez)."));
    QCommandLineOption nextTestOpt("nexttest", QStringLiteral("Asszisztált váltás forgatókönyv (fejlesztéshez)."));
    QCommandLineOption eventTestOpt("eventtest", QStringLiteral("Időzítések forgatókönyve (fejlesztéshez)."));
    QCommandLineOption backupOpt("backup", QStringLiteral("Tartalék playout: a fő playout tükrözése, és az adás átvétele, ha a fő gép eltűnik."));
    QCommandLineOption editorOpt("editor", QStringLiteral("Szerkesztő mód: egy másik gépen futó playout playlistjének szerkesztése a hálózaton át."));
    QCommandLineOption flowTestOpt("flowtest", QStringLiteral("Ütemező: energia, tempó, napszak (fejlesztéshez)."));
    QCommandLineOption bpmOpt("bpm", QStringLiteral("A megadott fájlok tempójának becslése (fejlesztéshez)."));
    QCommandLineOption loggerTestOpt("loggertest", QStringLiteral("Adásrögzítés forgatókönyv (fejlesztéshez)."));
    QCommandLineOption fixTestOpt("fixtest", QStringLiteral("Pontos időre igazítás forgatókönyv (fejlesztéshez)."));
    QCommandLineOption fileTestOpt("filetest", QStringLiteral("Hiányzó fájlok forgatókönyv (fejlesztéshez)."));
    QCommandLineOption clickTestOpt("clicktest", QStringLiteral("Mix editor kattintás és nem zenei elem forgatókönyv (fejlesztéshez)."));
    QCommandLineOption countTestOpt("counttest", QStringLiteral("Visszaszámláló forgatókönyv (fejlesztéshez)."));
    QCommandLineOption serveTestOpt("servetest", QStringLiteral("Távoli szerkesztés: playout oldali forgatókönyv (fejlesztéshez)."));
    QCommandLineOption overlayTestOpt("overlaytest", QStringLiteral("Ráfektetés forgatókönyv (fejlesztéshez)."));
    QCommandLineOption lookTestOpt("looktest", QStringLiteral("A playlist megjelenése (fejlesztéshez)."));
    QCommandLineOption mixTestOpt("mixtest", QStringLiteral("Mix forgatókönyv (fejlesztéshez)."));
    QCommandLineOption recTestOpt("rectest", QStringLiteral("Felvétel forgatókönyv (fejlesztéshez)."));
    QCommandLineOption schedTestOpt("schedtest", QStringLiteral("Ütemező forgatókönyv (fejlesztéshez)."));
    QCommandLineOption fillTestOpt("filltest", QStringLiteral("Kitöltés a fix pontig hosszú számokkal (fejlesztéshez)."));
    QCommandLineOption freshTestOpt("freshtest", QStringLiteral("Frissen importált elem a playlistbe adás közben (fejlesztéshez)."));
    QCommandLineOption envTestOpt("envtest", QStringLiteral("Hangerőgörbe a Mix editorban és az elemszerkesztőben (fejlesztéshez)."));
    QCommandLineOption dbTestOpt("dbtest", QStringLiteral("Adatbázis export és import (fejlesztéshez)."));
    QCommandLineOption threeTestOpt("threetest", QStringLiteral("Három lejátszó: zene → jingle → zene, automatikus mix (fejlesztéshez)."));
    QCommandLineOption fakeTimeOpt("fake-time", QStringLiteral("A program órája ettől az időponttól indul (fejlesztéshez)."), "ÓÓ:pp:mm");
    parser.addOptions({backendOpt, dbOpt, stationOpt, selfTestOpt, shotOpt, iconOpt, uiTestOpt, importTestOpt, schedTestOpt, fakeTimeOpt, mixTestOpt, recTestOpt, plTestOpt, cartTestOpt, editTestOpt, nextTestOpt, eventTestOpt, lookTestOpt, overlayTestOpt, editorOpt, serveTestOpt, countTestOpt, clickTestOpt, fileTestOpt, fixTestOpt, loggerTestOpt, bpmOpt, flowTestOpt, backupOpt, threeTestOpt, dbTestOpt, envTestOpt, freshTestOpt, fillTestOpt});
    parser.addPositionalArgument("fájlok", QStringLiteral("Induláskor importálandó hangfájlok vagy mappák."), "[fájlok…]");
    parser.process(app);

    if (parser.isSet(iconOpt))
    {
        // ETER_ICON_SIZE: más méret (a macOS .icns-hez 1024 px is kell).
        const int sz = std::clamp(qEnvironmentVariableIsSet("ETER_ICON_SIZE") ? qEnvironmentVariableIntValue("ETER_ICON_SIZE") : 256, 16, 1024);
        return theme::appIcon().pixmap(sz, sz).save(parser.value(iconOpt)) ? 0 : 1;
    }
    if (parser.isSet(bpmOpt)) {
        std::atomic<bool> never{false};
        for (const QString &f : parser.positionalArguments()) {
            QElapsedTimer t;
            t.start();
            const double bpm = eter::estimateBpm(f.toStdString(), never);
            std::printf("%-28s %6.1f BPM  (%lld ms)\n", qPrintable(QFileInfo(f).fileName()), bpm, static_cast<long long>(t.elapsed()));
        }
        return 0;
    }
    if (parser.isSet(selfTestOpt))
        return selfTest(parser.value(selfTestOpt), parser.isSet(backendOpt) ? parser.value(backendOpt) : "null");

    elog::startupMark("napló, beállítások, nyelv");
    theme::apply(*static_cast<QApplication *>(holder.get()));
    elog::startupMark("téma és betűk");
    // Indítóképernyő minél előbb (a téma után, mert azzal rajzol): a playout indulásakor, a fejlesztői
    // forgatókönyveknél, a szerkesztő és a tartalék módnál nem.
    if (!parser.isSet(backupOpt) && !parser.isSet(editorOpt) && !parser.isSet(iconOpt) && !parser.isSet(bpmOpt)) {
        bool testRun = false;
        for (int i = 1; i < argc; ++i)
            if (QByteArray(argv[i]).startsWith("--") && QByteArray(argv[i]).contains("test")) testRun = true;
        for (const QString &k : QProcessEnvironment::systemEnvironment().keys())
            if (k.startsWith(QLatin1String("ETER_")) && (k.contains(QLatin1String("TEST")) || k.contains(QLatin1String("SHOT")))) testRun = true;
        if (parser.isSet(shotOpt) || parser.isSet(uiTestOpt)) testRun = true;
        const QString splashDb = parser.isSet(dbOpt) ? parser.value(dbOpt) : QStringLiteral("library.sqlite");
        if (!testRun && !qEnvironmentVariableIsSet("ETER_NO_SPLASH")) Splash::start(QFileInfo(splashDb).fileName());
    }
    if (qEnvironmentVariableIsSet("ETER_SCHEME")) {
        // Fejlesztéshez: színséma indításkor (a képernyőképekhez), pl. builtin:light.
        const theme::Scheme sc = theme::scheme(qEnvironmentVariable("ETER_SCHEME"));
        if (!sc.id.isEmpty()) theme::setCurrentColors(sc.colors, sc.id);
    }
    QtStreamInput::install();   // külső hangstreamek (http/https) a lejátszókban
    // A távoli szerkesztés közvetlenül az IP-címre csatlakozik: proxy sosem kell (és így nem is keresünk).
    QNetworkProxy::setApplicationProxy(QNetworkProxy::NoProxy);
    QNetworkProxyFactory::setUseSystemConfiguration(false);
    if (parser.isSet(fakeTimeOpt)) {
        const QDateTime real = QDateTime::currentDateTime();
        const QDateTime fake(real.date(), QTime::fromString(parser.value(fakeTimeOpt), "HH:mm:ss"));
        if (fake.isValid()) eter::setClockOffsetMs(real.msecsTo(fake));
    }
    if (parser.isSet(editorOpt) && qEnvironmentVariableIsSet("ETER_MAPTEST")) {
        // Útvonal-megfeleltetés próbája: a playout útvonala → a szerkesztő gépen (fejlesztéshez).
        const QStringList cases = qEnvironmentVariable("ETER_MAPTEST").split(QLatin1Char('|'));
        for (int i = 0; i + 2 < cases.size(); i += 3) {
            QString problem;
            const QString root = RemoteEditorWindow::localFolder(cases[i + 1], &problem);
            std::printf("%s  [%s → %s]\n   = %s\n%s", qPrintable(cases[i + 2]), qPrintable(cases[i]), qPrintable(cases[i + 1]),
                        qPrintable(RemoteEditorWindow::mapWith(cases[i + 2], cases[i], root)),
                        problem.isEmpty() ? "" : qPrintable(QStringLiteral("   ! %1\n").arg(problem)));
        }
        return 0;
    }
    if (parser.isSet(backupOpt)) {
        // Tartalék mód: készenlétben a fő gép tükre; átvételkor ugyanebben a folyamatban egy rendes főablak indul a másolattal.
        const QString replica = parser.isSet(dbOpt) ? parser.value(dbOpt)
            : station::dataDir() + "/backup-replica.sqlite";
        QDir().mkpath(QFileInfo(replica).absolutePath());
        static QLockFile lock(replica + QStringLiteral(".lock"));
        lock.setStaleLockTime(0);
        if (!lock.tryLock(10000)) {                         // a visszaadás utáni újraindulásnál az előző még kiléphet
            QMessageBox::warning(nullptr, QStringLiteral("Éter"), TR("A tartalék playout már fut ezen a gépen."));
            return 1;
        }
        auto *standby = new BackupWindow(replica);
        standby->show();
        standby->start(qEnvironmentVariable("ETER_BACKUP_PASS"));
        static std::unique_ptr<Database> takenDb;
        static std::unique_ptr<MainWindow> takenWindow;
        const QString backend = parser.value(backendOpt);
        QStringList relaunch{QStringLiteral("--backup")};
        if (parser.isSet(dbOpt)) relaunch << QStringLiteral("--db") << parser.value(dbOpt);
        if (parser.isSet(backendOpt)) relaunch << QStringLiteral("--backend") << backend;
        QObject::connect(standby, &BackupWindow::takeoverRequested, standby, [standby, replica, backend, relaunch] {
            const QJsonObject state = standby->lastState();
            qint64 pos = 0;
            const int entry = standby->playingEntry(&pos);
            const BackupConfig cfg = standby->config();
            const bool newPrefs = standby->prefsChanged();
            standby->stop();
            standby->hide();
            standby->deleteLater();
            // A hangfájlok helyi másolatai; a fő gép beállításaival a téma is frissül.
            if (cfg.files) backupsync::AudioCopy::relocate(replica, cfg.folder);
            if (newPrefs) theme::apply(*qApp);
            takenDb = std::make_unique<Database>();
            QString err;
            if (!takenDb->open(replica, &err)) {
                QMessageBox::critical(nullptr, QStringLiteral("Éter"), TR("A másolat nem nyitható meg:\n%1\n\n%2").arg(replica, err));
                return;
            }
            if (!state.isEmpty()) BackupWindow::applyLiveState(*takenDb, state);
            takenWindow = std::make_unique<MainWindow>(takenDb.get(), backend);
            takenWindow->show();
            takenWindow->takeOver(entry, pos);
            takenWindow->watchOrigin(cfg.host, cfg.port, cfg.user, cfg.salt, cfg.key, relaunch);
            std::printf("tartalék: adásban: %s\n", qPrintable(takenWindow->debugState()));
            std::fflush(stdout);
            if (qEnvironmentVariableIsSet("ETER_BACKUP_WATCH")) {
                auto *t = new QTimer(takenWindow.get());
                QObject::connect(t, &QTimer::timeout, [] {
                    if (takenWindow) std::printf("tartalék: %s\n", qPrintable(takenWindow->debugState()));
                    std::fflush(stdout);
                });
                t->start(1000);
            }
        });
        if (qEnvironmentVariableIsSet("ETER_BACKUP_WATCH")) {
            // Fejlesztéshez: a készenlét állapota másodpercenként, és kilépés a megadott idő után.
            auto *t = new QTimer(standby);
            auto last = std::make_shared<QString>();
            QObject::connect(t, &QTimer::timeout, standby, [standby, last] {
                QString s = standby->debugText();
                s.replace(QRegularExpression(QStringLiteral("\\d+[,.]\\d mp")), QStringLiteral("…"));
                s.replace(QRegularExpression(QStringLiteral("\\d+ mp")), QStringLiteral("…"));
                if (s != *last) std::printf("tartalék: %s\n", qPrintable(standby->debugText()));
                *last = s;
                std::fflush(stdout);
            });
            t->start(500);
            QTimer::singleShot(qEnvironmentVariableIntValue("ETER_BACKUP_WATCH") * 1000, [] {
                if (takenWindow) {
                    takenWindow->grab().save("backup-onair.png");
                    std::printf("tartalék: végső állapot: %s\n", qPrintable(takenWindow->debugState()));
                }
                std::fflush(stdout);
                QApplication::exit(0);
            });
            if (qEnvironmentVariableIsSet("ETER_BACKUP_SHOT"))
                QTimer::singleShot(qEnvironmentVariableIntValue("ETER_BACKUP_SHOT") * 1000, standby, [standby] { standby->grab().save("backup-standby.png"); });
            if (qEnvironmentVariableIsSet("ETER_BACKUP_HANDBACK"))
                QTimer::singleShot(qEnvironmentVariableIntValue("ETER_BACKUP_HANDBACK") * 1000, [] {
                    if (!takenWindow) return;
                    std::printf("tartalék: visszaadás\n");
                    std::fflush(stdout);
                    // A megerősítő kérdés a tesztben magától igent kap (ETER_BACKUP_THINK: ennyi ezredmásodperc múlva).
                    QTimer::singleShot(std::max(300, qEnvironmentVariableIntValue("ETER_BACKUP_THINK")), [] {
                        for (QWidget *w : QApplication::topLevelWidgets())
                            if (auto *box = qobject_cast<QMessageBox *>(w))
                                if (auto *yes = box->button(QMessageBox::Yes)) yes->click();
                    });
                    takenWindow->handBack();
                });
        }
        const int rc = QCoreApplication::exec();
        takenWindow.reset();
        takenDb.reset();
        return rc;
    }
    if (parser.isSet(editorOpt)) {
        // Szerkesztő mód: nincs saját adás és saját adatbázis; a playout adatainak tükre egy ideiglenes fájlban.
        QTemporaryDir tmp;
        Database mirror;
        QString err;
        if (!tmp.isValid() || !mirror.open(tmp.filePath(QStringLiteral("mirror.sqlite")), &err)) {
            QMessageBox::critical(nullptr, QStringLiteral("Éter"), TR("A szerkesztő nem indítható: %1").arg(err));
            return 1;
        }
        eter::Engine engine;                           // az előhallgatáshoz, ezen a gépen
        std::string aerr;
        if (engine.init(parser.value(backendOpt).toStdString(), &aerr)) engine.setRoute(eter::Engine::Pfl, {}, &aerr);
        RemoteEditorWindow editor(&mirror, &engine);
        editor.show();
        const QString testHost = qEnvironmentVariable("ETER_EDITOR_HOST");
        if (!testHost.isEmpty()) {
            RemoteTarget t;
            t.host = testHost;
            t.port = quint16(qEnvironmentVariableIntValue("ETER_EDITOR_PORT"));
            t.user = qEnvironmentVariable("ETER_EDITOR_USER");
            t.password = qEnvironmentVariable("ETER_EDITOR_PASS");
            t.pathFrom = qEnvironmentVariable("ETER_EDITOR_FROM");
            t.pathTo = qEnvironmentVariable("ETER_EDITOR_TO");
            editor.connectTo(t);
            if (qEnvironmentVariableIsSet("ETER_SYNC126_TEST"))
                QTimer::singleShot(300, &editor, [&editor, &parser] {
                    editor.sync126Test(qEnvironmentVariable("ETER_SYNC126_TEST"), parser.positionalArguments());
                    QCoreApplication::exit(0);
                });
            if (qEnvironmentVariableIsSet("ETER_SYNC129_TEST"))
                QTimer::singleShot(300, &editor, [&editor] {
                    editor.sync129Test(qEnvironmentVariable("ETER_SYNC129_TEST"));
                    QCoreApplication::exit(0);
                });
            if (qEnvironmentVariableIsSet("ETER_SYNC128_TEST"))
                QTimer::singleShot(300, &editor, [&editor] {
                    editor.sync128Test(qEnvironmentVariable("ETER_SYNC128_TEST"));
                    QCoreApplication::exit(0);
                });
            if (qEnvironmentVariableIsSet("ETER_SYNC127_TEST"))
                QTimer::singleShot(300, &editor, [&editor] {
                    editor.sync127Test(qEnvironmentVariable("ETER_SYNC127_TEST"));
                    QCoreApplication::exit(0);
                });
            if (qEnvironmentVariableIsSet("ETER_EDITOR_TEST")) runEditorTest(editor);
            if (qEnvironmentVariableIsSet("ETER_EDITOR_TEST2")) runEditorTest2(editor);
            if (qEnvironmentVariableIsSet("ETER_EDITOR_CLOSE"))      // az ablak bezárása (fejlesztéshez): ki kell lépnie
                QTimer::singleShot(qEnvironmentVariableIntValue("ETER_EDITOR_CLOSE") * 1000, &editor, [&editor] {
                    std::printf("szerkesztő: bezárás\n");
                    std::fflush(stdout);
                    editor.close();
                });
            if (qEnvironmentVariableIsSet("ETER_EDITOR_WATCH")) {
                // Figyelő szerkesztő: kiírja a kapcsolat és a playlist változásait, majd a megadott idő után kilép.
                QObject::connect(editor.client(), &remote::Client::loggedIn, &editor, [](const QString &) { std::printf("figyelő: belépve\n"); std::fflush(stdout); });
                QObject::connect(editor.client(), &remote::Client::lost, &editor, [](const QString &r) { std::printf("figyelő: megszakadt (%s)\n", qPrintable(r)); std::fflush(stdout); });
                auto last = std::make_shared<QString>();
                QObject::connect(&editor, &RemoteEditorWindow::stateApplied, &editor, [&editor, last] {
                    const QString st = editor.debugState();
                    if (st != *last) std::printf("figyelő: %s\n", qPrintable(st));
                    *last = st;
                    std::fflush(stdout);
                });
                QTimer::singleShot(qEnvironmentVariableIntValue("ETER_EDITOR_WATCH") * 1000, [] { QApplication::exit(0); });
            }
        } else if (qEnvironmentVariableIsSet("ETER_EDITOR_SHOT")) {
            // A csatlakozási ablak képe (fejlesztéshez).
            auto *dlg = new RemoteConnectDialog(&editor);
            dlg->show();
            QTimer::singleShot(800, &editor, [dlg] {
                dlg->grab().save(qEnvironmentVariable("ETER_EDITOR_SHOT"));
                QApplication::exit(0);
            });
        } else {
            QTimer::singleShot(0, &editor, [&editor] {
                RemoteConnectDialog dlg(&editor);
                if (dlg.exec() == QDialog::Accepted) editor.connectTo(dlg.target());
            });
        }
        const int rc = QCoreApplication::exec();
        engine.shutdown();
        return rc;
    }
    Database db;
    QString dbErr;
    const QString dbPath = parser.isSet(dbOpt)
        ? parser.value(dbOpt)
        : station::dataDir() + "/library.sqlite";
    // Egy adatbázissal egyszerre csak egy példány futhat: két példány ugyanazt a playlistet játszaná
    // egymáshoz képest eltolva (visszhangszerűen), és egymás mentéseit írná felül.
    QDir().mkpath(QFileInfo(dbPath).absolutePath());
    // Külső szerver mód: nincs helyi adatbázisfájl; a példányzár a szerver és az adatbázis neve szerinti fájlon van.
    const bool serverMode = dbmode::serverSelected();
    sqlsrv::Config serverCfg = dbmode::serverConfig();
    const QString lockBase = serverMode
        ? QFileInfo(dbPath).absolutePath() + QStringLiteral("/server-") + QString::number(qHash(dbmode::serverLabel(serverCfg)), 16)
        : dbPath;
    QLockFile instanceLock(lockBase + QStringLiteral(".lock"));
    instanceLock.setStaleLockTime(0);                 // csak egy ténylegesen futó folyamat zárol (összeomlás után nem ragad be)
    // Újraindításkor (például adatbázis-import után) megvárja, amíg az előző példány kilép.
    if (!instanceLock.tryLock(qEnvironmentVariableIsSet("ETER_RELAUNCH") ? 20000 : 200)) {
        qint64 pid = 0;
        QString host, app;
        instanceLock.getLockInfo(&pid, &host, &app);
        std::fprintf(stderr, "Az Éter már fut ezzel az adatbázissal (folyamat: %lld)\n", static_cast<long long>(pid));
        Splash::finish();
        QMessageBox::warning(nullptr, QStringLiteral("Éter"),
                             TR("Az Éter már fut ezzel az adatbázissal (folyamat: %1).\n\nKét példány ugyanazt a playlistet "
                                "játszaná egyszerre, ezért ez a példány nem indul el.").arg(pid));
        return 1;
    }
    elog::startupMark("a program előkészítése");
    // Felügyelet nélküli indulás: az előző futás rendesen ért-e véget; sok váratlan leállás után karbantartási mód.
    bool guarded = !headless;
    for (const QString &a : QCoreApplication::arguments())
        if (a.startsWith(QStringLiteral("--")) && a.endsWith(QStringLiteral("test"))) guarded = false;
    struct RunGuard { ~RunGuard() { unattended::end(); } } runGuard;   // a korai, szabályos kilépés sem leállás
    if (guarded) {
        const unattended::Verdict v = unattended::begin(lockBase, badfiles::peekNewlyAdded(), QDateTime::currentMSecsSinceEpoch());
        if (v.maintenance)
            elog::warning(QStringLiteral("Karbantartás"), TR("A program %1 percen belül %2-szor állt le váratlanul: karbantartási módban indul.")
                                                             .arg(v.minutes).arg(v.count));
    }
    // Külső SQL szerver: ha a szerveren egy másik gép újabb adatot hagyott, az lesz az importálandó adatbázis.
    const bool sqlActive = !serverMode && sqlsrv::startupCheck(dbPath, !qEnvironmentVariableIsSet("ETER_SQL_NONINTERACTIVE"));
    if (!serverMode) {
        const bool pending = QFile::exists(dbPath + QStringLiteral(".import"));
        const QString importErr = MainWindow::applyPendingImport(dbPath);
        if (!importErr.isEmpty())
            QMessageBox::warning(nullptr, QStringLiteral("Éter"), TR("Az adatbázis importálása nem sikerült: %1\n\nA program a korábbi adatbázissal indul.").arg(importErr));
        else if (pending)
            std::fprintf(stderr, "Importált adatbázis a helyén: %s\n", qPrintable(dbPath));
    }
    elog::startupMark("SQL szerver ellenőrzése");
    // Egy kérdés után az indítóképernyő újra megjelenik: a folytatásban még jöhet az adatbázis hosszú frissítése.
    const auto splashAgain = [&] {
        if (qEnvironmentVariableIsSet("ETER_NO_SPLASH")) return;
        Splash::start(serverMode ? dbmode::serverLabel(serverCfg) : QFileInfo(dbPath).fileName());
        Splash::skipTo("SQL szerver ellenőrzése");
    };
    if (serverMode) {
        // Külső szerver mód: a szerver az egyetlen adatbázis. Ha nem érhető el, nincs helyi tartalék: újra lehet próbálni.
        for (;;) {
            if (db.openServer(serverCfg, &dbErr)) break;
            Splash::finish();
            if (qEnvironmentVariableIsSet("ETER_DB_SERVER_NOWAIT")) {
                std::fprintf(stderr, "Az adatbázis-szerver nem érhető el: %s\n", qPrintable(dbErr));
                return 1;
            }
            QMessageBox box(QMessageBox::Critical, QStringLiteral("Éter"), TR("Az adatbázis-szerver nem érhető el"), QMessageBox::NoButton);
            box.setInformativeText(TR("Az Éter külső szerver módban fut, és nem tud csatlakozni ide: %1.\n\n%2").arg(dbmode::serverLabel(serverCfg), dbErr));
            QPushButton *retry = box.addButton(TR("Újra"), QMessageBox::AcceptRole);
            QPushButton *cfgBtn = box.addButton(TR("Beállítások…"), QMessageBox::ActionRole);
            QPushButton *local = box.addButton(TR("Váltás helyi adatbázisra"), QMessageBox::ActionRole);
            box.addButton(TR("Kilépés"), QMessageBox::RejectRole);
            box.exec();
            if (box.clickedButton() == cfgBtn) {
                if (serverdlg::edit(nullptr)) serverCfg = dbmode::serverConfig();
                splashAgain();
                continue;
            }
            if (box.clickedButton() == local) {
                dbmode::setServerSelected(false);
                QProcess::startDetached(QCoreApplication::applicationFilePath(), QCoreApplication::arguments().mid(1));
                return 0;
            }
            if (box.clickedButton() != retry) return 1;
            splashAgain();
        }
    }
    // Szerver mód: egyszerre egy gép írhat. Ha egy másik gép él (friss jelzés), át lehet venni, vagy csak olvasva indulni.
    bool serverWriter = true;
    if (serverMode) {
        const Database::WriterInfo wi = db.writerInfo();
        const qint64 staleSec = qEnvironmentVariableIsSet("ETER_WRITER_STALE") ? qEnvironmentVariableIntValue("ETER_WRITER_STALE") : 20;
        if (!wi.id.isEmpty() && wi.id != sqlsrv::clientId() && wi.age < staleSec) {
            const QString how = qEnvironmentVariable("ETER_DB_WRITER");
            if (how == QLatin1String("take")) {
                serverWriter = true;
            } else if (how == QLatin1String("read")) {
                serverWriter = false;
            } else {
                Splash::finish();
                QMessageBox box(QMessageBox::Question, QStringLiteral("Éter"), TR("Egy másik gép használja az adatbázist"), QMessageBox::NoButton);
                box.setInformativeText(TR("A(z) „%1” gép most is ezt az adatbázist használja (utolsó jelzése %2 mp-e). Egyszerre csak egy gép "
                                          "írhat bele.\n\nHa átveszed, az a gép csak olvas tovább (az adása megy, de nem naplóz). Csak olvasva "
                                          "a hangtár és az ütemezés látható, a változtatások nem mentődnek.").arg(wi.name).arg(wi.age));
                QPushButton *take = box.addButton(TR("Átveszem"), QMessageBox::AcceptRole);
                QPushButton *read = box.addButton(TR("Csak olvasva indulok"), QMessageBox::ActionRole);
                box.addButton(TR("Kilépés"), QMessageBox::RejectRole);
                box.exec();
                if (box.clickedButton() == take) serverWriter = true;
                else if (box.clickedButton() == read) serverWriter = false;
                else return 1;
            }
        }
        // A kapcsolat nélkül sorba állt adásnapló-írások (ha a program kapcsolat nélkül állt le) a gépen maradnak.
        dialect::setQueueFile(lockBase + QStringLiteral("-sor.json"));
        if (serverWriter) {
            db.claimWriter();
            if (dialect::queuedWrites() > 0) {
                QString qe;
                const int n = dialect::replayQueue(QSqlDatabase::database(), &qe);
                std::fprintf(stderr, "Sorban maradt írások lefutottak: %d\n", n);
            }
            db.serverHousekeeping();
        } else {
            dialect::setReadOnly(true);
        }
    }
    bool opened = serverMode || db.open(dbPath, &dbErr);
    if (!opened && db.migration().backupFailed && !qEnvironmentVariableIsSet("ETER_SQL_NONINTERACTIVE")) {
        // A frissítés előtti mentés nem sikerült (például megtelt a lemez): a felhasználó dönt.
        Splash::finish();
        QMessageBox box(QMessageBox::Warning, QStringLiteral("Éter"), TR("Az adatbázis frissítése előtti mentés nem sikerült"), QMessageBox::NoButton);
        box.setInformativeText(dbErr);
        QPushButton *go = box.addButton(TR("Frissítés mentés nélkül"), QMessageBox::DestructiveRole);
        QPushButton *quit = box.addButton(TR("Kilépés"), QMessageBox::RejectRole);
        box.setDefaultButton(quit);
        box.exec();
        if (box.clickedButton() != go) return 1;
        db.setMigrateWithoutBackup(true);
        splashAgain();
        opened = db.open(dbPath, &dbErr);
    }
    if (!opened) {
        Splash::finish();
        QMessageBox::critical(nullptr, QStringLiteral("Éter"),
                              TR("Az adatbázis nem nyitható meg:\n%1\n\n%2").arg(dbPath, dbErr));
        return 1;
    }
    // A fejlesztői forgatókönyvek a Mix editor mentett átmeneteivel dolgoznak; az automatikus mixet az
    // ETER_MIX=auto kapcsolja be nekik (a valódi indításnál az adatbázis beállítása számít).
    {
        bool testRun = false;
        for (int i = 1; i < argc; ++i)
            if (QByteArray(argv[i]).startsWith("--") && QByteArray(argv[i]).contains("test")) testRun = true;
        if (testRun && db.setting("mix_mode").isEmpty())
            db.setSetting("mix_mode", qEnvironmentVariable("ETER_MIX", "editor"));
        // A háttérelemzés ne írja át a forgatókönyvek adatait (ETER_ANALYZE=1 bekapcsolja nekik).
        if (testRun && !qEnvironmentVariableIsSet("ETER_ANALYZE")) qputenv("ETER_ANALYZE", "0");
    }
    if (qEnvironmentVariableIsSet("ETER_ENC_TEST") && qEnvironmentVariableIsSet("ETER_ENC_CONFIG")) {
        // Fejlesztéshez: stream enkóderek a megadott JSON tömbből (lásd lent, ETER_ENC_TEST).
        QSettings().setValue(QStringLiteral("stream/encoders"), qEnvironmentVariable("ETER_ENC_CONFIG").toUtf8());
        if (qEnvironmentVariableIsSet("ETER_ENC_LIMIT")) QSettings().setValue(QStringLiteral("stream/uploadLimit"), qEnvironmentVariableIntValue("ETER_ENC_LIMIT"));
        if (qEnvironmentVariableIsSet("ETER_ENC_PFL")) QSettings().setValue(QStringLiteral("audio/pfl"), qEnvironmentVariable("ETER_ENC_PFL"));
    }
    if (qEnvironmentVariableIsSet("ETER_STRIP")) QSettings().setValue(QStringLiteral("ui/playerStrip"), qEnvironmentVariable("ETER_STRIP") != QLatin1String("0"));
    elog::startupMark("adatbázis megnyitása");
    // Felhasználónkénti munkaterek: ha a munkatér egy másik gépen változott, a főablak már az újjal épül fel.
    Workspaces::instance().init(&db);
    if (Workspaces::instance().prepareStartup()) {
        uic::Manager::instance().reload();
        theme::reloadSettings();
    }
    MainWindow window(&db, parser.value(backendOpt));
    elog::startupMark("főablak összeállítása");
    ServerSync serverSync(dbPath);
    window.setServerSync(&serverSync);
    if (sqlActive) serverSync.start();
    if (serverMode) window.startServerMode(serverWriter);
    window.show();
    window.startWorkspaces();
    window.openStartSpace();
    screenguard::install();
    if (guarded) {
        // Jelzőfájl frissítése, rendes kilépés és gépleállítás, kérésre a figyelő folyamat.
        auto *beat = new QTimer(&window);
        QObject::connect(beat, &QTimer::timeout, &window, [] { unattended::heartbeat(); });
        beat->start(10000);
        QObject::connect(qApp, &QCoreApplication::aboutToQuit, [] { unattended::end(); });
        QObject::connect(qApp, &QGuiApplication::commitDataRequest, qApp, [](QSessionManager &) { unattended::sessionEnding(); });
        unattended::installSignals();
        unattended::startWatcher(autostart::target(), QCoreApplication::arguments().mid(1));
    }
    if (QSettings().value(QStringLiteral("ui/fullscreen"), false).toBool()) window.setFullScreen(true);
    QTimer::singleShot(0, &window, [] {
        elog::startupDone();
        // Diagnosztika (őrszem, mérések): az indulás után, hogy a hosszú indulási lépések ne számítsanak fagyásnak.
        diag::start();
        QObject::connect(qApp, &QCoreApplication::aboutToQuit, [] { diag::stop(); });
    });
    if (qEnvironmentVariableIsSet("ETER_DIAG")) {
        // Hibakereséshez: a képernyő, a méretezés és a betűk adatai, majd a főbb elemek helye (a terminálba).
        QTimer::singleShot(3000, &window, [&window] {
            QScreen *sc = window.screen();
            std::printf("platform=%s stílus=%s QT_SCALE_FACTOR=%s ui/scale=%d\n", qPrintable(QGuiApplication::platformName()),
                        qPrintable(QApplication::style()->name()), qgetenv("QT_SCALE_FACTOR").constData(), theme::uiScalePercent());
            if (sc)
                std::printf("képernyő=%s %dx%d dpr=%.2f logikai dpi=%.1f fizikai dpi=%.1f\n", qPrintable(sc->name()), sc->geometry().width(),
                            sc->geometry().height(), sc->devicePixelRatio(), sc->logicalDotsPerInch(), sc->physicalDotsPerInch());
            const QFont f = QApplication::font();
            std::printf("betű=%s px=%d pt=%.1f talált=%s\n", qPrintable(f.family()), f.pixelSize(), f.pointSizeF(),
                        qPrintable(QFontInfo(f).family()));
            std::printf("ablak=%dx%d maximalizált=%d séma=%s\n", window.width(), window.height(), int(window.isMaximized()),
                        qPrintable(theme::currentSchemeId()));
            for (QWidget *w : window.findChildren<QWidget *>()) {
                if (w->objectName().isEmpty() || !w->isVisible()) continue;
                const QRect g(w->mapTo(&window, QPoint(0, 0)), w->size());
                std::printf("  %-22s %4d,%4d %4dx%-4d hint %dx%d min %dx%d\n", qPrintable(w->objectName()), g.x(), g.y(), g.width(), g.height(),
                            w->sizeHint().width(), w->sizeHint().height(), w->minimumSizeHint().width(), w->minimumSizeHint().height());
            }
            std::fflush(stdout);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_SETTINGS_TEST")) {
        // Fejlesztéshez: a beállítások exportálása és visszatöltése (XDG_CONFIG_HOME egy próbamappára állítva).
        QSettings s;
        s.setValue("window/testState", QByteArray("\x01\x02\xff state", 10));
        s.setValue("window/testSize", QSize(640, 480));
        s.setValue("sql/password", "titok");
        s.setValue("midi/testMap", QStringList{"a", "b"});
        s.setValue("ui/testNum", 42);
        int n = 0, ns = 0;
        const QJsonObject plain = settingsx::exportSettings(settingsx::groups(), false, &n);
        const QJsonObject all = settingsx::exportSettings(settingsx::groups(), true, &ns);
        std::printf("export: %d kulcs (jelszóval %d), jelszó a sima exportban: %s\n", n, ns,
                    plain.value("settings").toObject().contains("sql/password") ? "IGEN (hiba)" : "nincs");
        QStringList cnt;
        const QHash<QString, int> by = settingsx::countByGroup(all);
        for (const QString &g : settingsx::groups()) cnt << QStringLiteral("%1=%2").arg(g).arg(by.value(g));
        std::printf("csoportok: %s\n", qPrintable(cnt.join(' ')));
        s.clear();
        s.sync();
        const int back = settingsx::importSettings(all, {"ui", "midi", "net"});
        std::printf("vissza (ui, midi, net): %d kulcs; state=%s size=%dx%d map=%s num=%d jelszó=%s window/testSize a felülethez: %s\n", back,
                    s.value("window/testState").toByteArray().toHex().constData(), s.value("window/testSize").toSize().width(),
                    s.value("window/testSize").toSize().height(), qPrintable(s.value("midi/testMap").toStringList().join(',')),
                    s.value("ui/testNum").toInt(), qPrintable(s.value("sql/password").toString()), qPrintable(settingsx::groupOf("window/testSize")));
        std::fflush(stdout);
        return 0;
    }
    if (qEnvironmentVariableIsSet("ETER_RCTL_UNIT")) {
        // Fejlesztéshez: a távoli parancsok ellenőrzése (XDG_CONFIG_HOME egy próbamappára állítva).
        if (sodium_init() < 0) return 1;
        unsigned char pk[crypto_sign_PUBLICKEYBYTES], sk[crypto_sign_SECRETKEYBYTES], pk2[crypto_sign_PUBLICKEYBYTES], sk2[crypto_sign_SECRETKEYBYTES];
        crypto_sign_keypair(pk, sk);
        crypto_sign_keypair(pk2, sk2);
        auto b64u = [](const QByteArray &b) { return QString::fromLatin1(b.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)); };
        const QByteArray pub(reinterpret_cast<char *>(pk), sizeof pk), pub2(reinterpret_cast<char *>(pk2), sizeof pk2);
        const QString id = QString::fromLatin1(QCryptographicHash::hash(pub, QCryptographicHash::Sha256).toHex().left(12));
        const QString id2 = QString::fromLatin1(QCryptographicHash::hash(pub2, QCryptographicHash::Sha256).toHex().left(12));
        QJsonArray devs{QJsonObject{{"id", id}, {"name", "Teljes"}, {"pub", b64u(pub)}, {"rights", 15}},
                        QJsonObject{{"id", id2}, {"name", "Csak néz"}, {"pub", b64u(pub2)}, {"rights", 1}}};
        QSettings().setValue("remotectl/devices", QJsonDocument(devs).toJson(QJsonDocument::Compact));
        QSettings().setValue("remotectl/perMinute", 5);
        RemoteControl rc;
        int executed = 0;
        rc.execute = [&](const remotectl::Device &, const QString &cmd, const QJsonObject &) {
            ++executed;
            return remotectl::Result{true, cmd, {}};
        };
        qint64 seq = QDateTime::currentMSecsSinceEpoch();
        auto make = [&](const QString &dev, const QString &cmd, const QJsonObject &args, qint64 s, qint64 ts) {
            return QString::fromUtf8(QJsonDocument(QJsonObject{{"v", 1}, {"dev", dev}, {"seq", double(s)}, {"ts", double(ts)}, {"cmd", cmd}, {"args", args}})
                                         .toJson(QJsonDocument::Compact));
        };
        auto signWith = [&](const unsigned char *key, const QString &payload) {
            const QByteArray msg = "ETR1 cmd\n" + payload.toUtf8();
            QByteArray sig(crypto_sign_BYTES, 0);
            crypto_sign_detached(reinterpret_cast<unsigned char *>(sig.data()), nullptr, reinterpret_cast<const unsigned char *>(msg.constData()),
                                 quint64(msg.size()), key);
            return b64u(sig);
        };
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        auto run = [&](const char *what, const QString &payload, const QString &sig) {
            const int before = executed;
            const remotectl::Result r = rc.handleForTest(payload, sig);
            std::printf("%-44s %s  %s\n", what, executed > before ? "VÉGREHAJTVA" : "elutasítva ", qPrintable(r.msg));
        };
        QString p = make(id, "undo", {}, ++seq, now);
        run("érvényes parancs (playlist)", p, signWith(sk, p));
        run("ugyanaz még egyszer (visszajátszás)", p, signWith(sk, p));
        QString p2 = make(id, "undo", {}, ++seq, now);
        run("módosított payload, régi aláírás", p2.replace("undo", "next"), signWith(sk, p));
        p = make(id, "undo", {}, ++seq, now);
        run("idegen kulccsal aláírva", p, signWith(sk2, p));
        p = make(id, "undo", {}, ++seq, now - 60000);
        run("60 mp-es régi parancs", p, signWith(sk, p));
        p = make(id, "next", {}, ++seq, now);
        run("élő parancs, Távoli élő ki", p, signWith(sk, p));
        rc.setLive(true);
        p = make(id, "next", {}, ++seq, now);
        run("élő parancs, Távoli élő be", p, signWith(sk, p));
        p = make(id2, "next", {}, ++seq, now);
        run("élő parancs, csak nézési joggal", p, signWith(sk2, p));
        p = make(id, "add", QJsonObject{{"item", 5}, {"where", "end"}, {"path", "/etc/passwd"}}, ++seq, now);
        run("fölösleges argumentum", p, signWith(sk, p));
        p = make(id, "add", QJsonObject{{"item", -3}, {"where", "end"}}, ++seq, now);
        run("hibás argumentum (negatív azonosító)", p, signWith(sk, p));
        p = make(id, "format_disk", {}, ++seq, now);
        run("ismeretlen parancs", p, signWith(sk, p));
        p = make(id, "mode", QJsonObject{{"kind", "assist"}, {"confirm", false}}, ++seq, now);
        run("üzemmód: Live Assist", p, signWith(sk, p));
        p = make(id, "mode", QJsonObject{{"kind", "turbo"}, {"confirm", false}}, ++seq, now);
        run("üzemmód: ismeretlen mód", p, signWith(sk, p));
        p = make(id, "mode", QJsonObject{{"kind", "auto"}}, ++seq, now);
        run("üzemmód: hiányzó confirm", p, signWith(sk, p));
        p = make(id2, "mode", QJsonObject{{"kind", "auto"}, {"confirm", true}}, ++seq, now);
        run("üzemmód: csak nézési joggal", p, signWith(sk2, p));
        p = make("000000000000", "next", {}, ++seq, now);
        run("ismeretlen eszköz", p, signWith(sk, p));
        QString big = make(id, "search", QJsonObject{{"q", QString(5000, 'a')}, {"id", "x"}}, ++seq, now);
        run("túl hosszú parancs", big, signWith(sk, big));
        for (int i = 0; i < 4; ++i) {
            p = make(id, "undo", {}, ++seq, now);
            run("sorozat (percenkénti korlát: 5)", p, signWith(sk, p));
        }
        std::fflush(stdout);
        return 0;
    }
    if (qEnvironmentVariableIsSet("ETER_INTRO_TEST")) {
        // Fejlesztéshez: az intró felismerése (ETER_INTRO_TEST = fájlok „;”-vel elválasztva).
        std::atomic<bool> cancel{false};
        for (const QString &f : qEnvironmentVariable("ETER_INTRO_TEST").split(';', Qt::SkipEmptyParts)) {
            std::string dbg;
            const int64_t ms = eter::estimateIntroMs(f.toStdString(), 0, cancel, &dbg);
            std::printf("%s: %s → %.2f mp\n", qPrintable(QFileInfo(f).fileName()), dbg.c_str(), ms / 1000.0);
        }
        std::fflush(stdout);
        return 0;
    }
    if (qEnvironmentVariableIsSet("ETER_MIXDOWN_TEST")) {
        // Fejlesztéshez: a mixdown. A fájlok sorban (a „vt” nevű a 2. átmenet voice trackje), az átmenetek, majd
        // kikeverés MP3-ba és WAV-ba (44,1 kHz), a hosszuk, és képek (ETER_MIXDOWN_TEST = a mappa).
        const QString dir = qEnvironmentVariable("ETER_MIXDOWN_TEST");
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int jingles = db.addCategory(QStringLiteral("Szignál"), "jingle", "#ff8f85");
        QVector<int> ids;
        QString vt;
        for (const QString &f : parser.positionalArguments()) {
            if (QFileInfo(f).completeBaseName() == QLatin1String("vt")) {
                vt = QFileInfo(f).absoluteFilePath();
                continue;
            }
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = QFileInfo(f).completeBaseName().startsWith(QLatin1String("jingle")) ? jingles : music;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QFileInfo(f).completeBaseName();
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        MixdownPage *md = window.mixdownPage();
        md->addItems(ids);
        QTimer::singleShot(3000, &window, [&window, md, vt, dir] {
            if (!vt.isEmpty()) {
                md->setVoiceTrack(1, vt, QStringLiteral("VT teszt"));
            }
            std::printf("automatikus:\n%s\n", qPrintable(md->debugState()));
            md->moveClip(2, md->startOf(2) - 3000);   // a 3. elem 3 mp-cel korábban (kézzel)
            std::printf("kézi igazítás után:\n%s\n", qPrintable(md->debugState()));
            const qint64 expect = md->totalMs();
            QElapsedTimer t;
            t.start();
            QString err;
            const bool a = md->exportTo(dir + "/mixdown-teszt.mp3", true, 192, 16, 48000, true, true, &err);
            const qint64 tMp3 = t.restart();
            const bool b = md->exportTo(dir + "/mixdown-teszt.wav", false, 320, 24, 44100, false, false, &err);
            const qint64 tWav = t.elapsed();
            for (const QString &f : {dir + "/mixdown-teszt.mp3", dir + "/mixdown-teszt.wav"}) {
                eter::Decoder dec;
                dec.open(f.toStdString());
                std::vector<float> buf(4096 * 2);
                int64_t n = 0;
                for (int r; (r = dec.read(buf.data(), 4096)) > 0;) n += r;
                std::printf("%s: %lld ms (várt %lld ms)\n", qPrintable(QFileInfo(f).fileName()), (long long)(n * 1000 / eter::kRate), (long long)expect);
            }
            std::printf("MP3 %s %lld ms alatt · WAV %s %lld ms alatt %s\n", a ? "kész" : "HIBA", (long long)tMp3, b ? "kész" : "HIBA",
                        (long long)tWav, qPrintable(err));
            std::fflush(stdout);
            for (QToolButton *bt : window.findChildren<QToolButton *>())
                if (bt->text() == TR("Mixdown")) bt->click();
            md->select(1);
            QTimer::singleShot(800, &window, [&window, md, dir] {
                // Hangerőgörbe egérrel: a görbe mód bekapcsolása, kattintás az 1. elem sávjára (új pont), húzás lefelé.
                for (QPushButton *b : md->findChildren<QPushButton *>())
                    if (b->text() == TR("Hangerőgörbe")) b->setChecked(true);
                QWidget *tl = md->findChild<QWidget *>("mdTimeline");
                auto mouse = [tl](QEvent::Type type, QPointF pt, Qt::MouseButton b, Qt::MouseButtons bs) {
                    QMouseEvent ev(type, pt, tl->mapToGlobal(pt), b, bs, Qt::NoModifier);
                    QApplication::sendEvent(tl, &ev);
                };
                const double y = 22 + 30;   // az 1. sáv teteje közelében (0 dB körül)
                mouse(QEvent::MouseButtonPress, {20, y}, Qt::LeftButton, Qt::LeftButton);
                mouse(QEvent::MouseButtonRelease, {20, y}, Qt::LeftButton, Qt::NoButton);
                mouse(QEvent::MouseButtonPress, {40, y}, Qt::LeftButton, Qt::LeftButton);
                mouse(QEvent::MouseMove, {40, y + 40}, Qt::NoButton, Qt::LeftButton);
                mouse(QEvent::MouseButtonRelease, {40, y + 40}, Qt::LeftButton, Qt::NoButton);
                std::printf("egérrel rajzolt görbe az 1. elemen: %s\n", qPrintable(env::toString(md->entries()[0].env)));
                // Behúzás az idővonalra: a szignál a 2. sávra, 20 mp-hez; egy voice track a 3. elem elé
                const int jingle = md->entries()[2].item.id;
                md->dropItems({jingle}, 20000, 1);
                std::printf("behúzás után:\n%s\n", qPrintable(md->debugState()));
                {
                    // Voice track a lejátszási pozícióra (az 1. elem közepére kattintva), majd törlése: az elem marad.
                    const int n0 = md->entries().size();
                    md->select(1);
                    md->setPlayhead(md->startOf(1) + 30000);
                    const QString vtFile = qEnvironmentVariable("ETER_MIXDOWN_VT");
                    if (!vtFile.isEmpty()) {
                        md->placeVoice(vtFile, QStringLiteral("teszt VT"));
                        const int i = md->selected();
                        const auto &e = md->entries()[i];
                        const qint64 a = i + 1 < md->entries().size() ? md->startOf(i + 1) : md->startOf(i) + e.end - e.cueIn;
                        std::printf("VT a(z) %d. elemnél, kezdete %lld ms (várt %lld ms), kijelölve: %d\n", i, (long long)(a + e.vtOffsetMs),
                                    (long long)(md->startOf(1) + 30000), int(md->vtSelected()));
                        md->deleteSelection();
                        std::printf("törlés után: elemek %d (előtte %d), VT maradt: %d\n", int(md->entries().size()), n0,
                                    int(!md->entries()[i].vtPath.isEmpty()));
                    }
                }
                window.grab().save(dir + "/mixdown.png");
                // Pontos görbe a mérhetőséghez: 6–14 mp között −20 dB az 1. elemen, a mixdown WAV-ban mérve
                MixdownPage::Entry e0 = md->entries()[0];
                Q_UNUSED(e0);
                md->select(0);
                while (!md->entries()[0].env.isEmpty()) md->envRemove(0, 0);
                md->envAdd(0, 5000, 0);
                md->envAdd(0, 6000, -20);
                md->envAdd(0, 14000, -20);
                md->envAdd(0, 15000, 0);
                QString err;
                md->exportTo(dir + "/env.wav", false, 320, 16, 48000, false, false, &err);
                eter::Decoder dec;
                dec.open((dir + "/env.wav").toStdString());
                std::vector<float> all;
                std::vector<float> buf(4800 * 2);
                for (int r; (r = dec.read(buf.data(), 4800)) > 0 && all.size() < size_t(eter::kRate) * 2 * 30;)
                    all.insert(all.end(), buf.begin(), buf.begin() + r * 2);
                auto rms = [&all](double a, double b) {
                    double s = 0;
                    size_t n = 0;
                    for (size_t i = size_t(a * eter::kRate) * 2; i < size_t(b * eter::kRate) * 2 && i < all.size(); ++i, ++n) s += double(all[i]) * all[i];
                    return 10 * std::log10(s / std::max<size_t>(1, n));
                };
                std::printf("görbe a kész fájlban: 1–4 mp %.1f dB · 8–12 mp %.1f dB · 18–22 mp %.1f dB\n", rms(1, 4), rms(8, 12), rms(18, 22));
                QApplication::exit(0);
            });
        });
    }
    if (qEnvironmentVariableIsSet("ETER_STREAMDLG_SHOT")) {
        // Fejlesztéshez: az „Élő stream” ablak képe a kapcsolat ellenőrzése után (ETER_STREAMDLG_URL).
        db.addCategory(QStringLiteral("Átvétel"), "other", "#3fd0b5");
        QTimer::singleShot(800, &window, [&window] {
            QTimer::singleShot(400, &window, [] {
                auto *dlg = qobject_cast<QDialog *>(QApplication::activeModalWidget());
                if (!dlg) { QApplication::exit(1); return; }
                const QList<QLineEdit *> edits = dlg->findChildren<QLineEdit *>();
                if (edits.size() >= 3) {
                    edits[0]->setText(QStringLiteral("Partnerrádió – esti műsor"));
                    edits[1]->setText(QStringLiteral("Partnerrádió"));
                    edits[2]->setText(qEnvironmentVariable("ETER_STREAMDLG_URL"));
                }
                for (QPushButton *b : dlg->findChildren<QPushButton *>())
                    if (b->text() == TR("Kapcsolat ellenőrzése")) b->click();
                QTimer::singleShot(5000, dlg, [dlg] {
                    dlg->grab().save(qEnvironmentVariable("ETER_STREAMDLG_SHOT"));
                    for (QLabel *l : dlg->findChildren<QLabel *>()) std::printf("címke: %s\n", qPrintable(l->text()));
                    dlg->reject();
                    QApplication::exit(0);
                });
            });
            window.library()->editStream(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_STREAM_TEST")) {
        // Fejlesztéshez: élő stream a playlistben. Sorrend: az első fájl, a stream (ETER_STREAM_TEST = URL,
        // ETER_STREAM_LEN = tervezett hossz ms), a többi fájl; automata mód. Félmásodpercenként kiírja, mi szól, és a
        // stream állapotát; ETER_STREAM_SECS után kilép (ETER_STREAM_SHOT: kép a főablakról közben).
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int relay = db.addCategory(QStringLiteral("Átvétel"), "other", "#3fd0b5");
        QVector<int> ids;
        int n = 0;
        for (const QString &f : parser.positionalArguments()) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = music;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QStringLiteral("Dal %1").arg(++n);
            it.artist = QStringLiteral("Előadó %1").arg(n);
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        Item st;
        st.categoryId = relay;
        st.path = qEnvironmentVariable("ETER_STREAM_TEST");
        st.title = QStringLiteral("Partnerrádió");
        st.artist = QStringLiteral("Élő");
        st.durationMs = qEnvironmentVariableIsSet("ETER_STREAM_LEN") ? qEnvironmentVariableIntValue("ETER_STREAM_LEN") : 15000;
        const int streamId = db.addItem(st);
        db.notifyItemsChanged();
        QVector<int> order = ids.mid(0, 1);
        order << streamId << ids.mid(1);
        window.appendItems(order);
        QTimer::singleShot(1000, &window, [&window] {
            window.setMode(MainWindow::Auto);
            window.next();
        });
        auto *e = window.engine();
        auto *t = new QTimer(&window);
        auto clock = std::make_shared<QElapsedTimer>();
        clock->start();
        QObject::connect(t, &QTimer::timeout, &window, [e, clock] {
            const eter::Engine::Channel ch[3] = {eter::Engine::Player1, eter::Engine::Player2, eter::Engine::Player3};
            QStringList parts;
            for (int i = 0; i < 3; ++i) {
                auto &s = e->source(ch[i]);
                if (!s.loaded()) continue;
                QString name = s.isStream() ? QStringLiteral("STREAM") : QFileInfo(QString::fromStdString(s.path())).completeBaseName();
                QString line = QStringLiteral("%1%2 %3s").arg(QChar('A' + i)).arg(s.playing() ? "▶" : "·").arg(s.position() / double(eter::kRate), 0, 'f', 1);
                if (s.isStream()) line += QStringLiteral(" [%1 | %2]").arg(QString::fromStdString(s.streamState()), QString::fromStdString(s.streamTitle()));
                parts << QStringLiteral("%1 %2").arg(name, line);
            }
            std::printf("[%6.1f] %s\n", clock->elapsed() / 1000.0, qPrintable(parts.join(QStringLiteral("  |  "))));
            std::fflush(stdout);
        });
        t->start(500);
        if (qEnvironmentVariableIsSet("ETER_STREAM_SHOT"))
            QTimer::singleShot(qEnvironmentVariableIntValue("ETER_STREAM_SHOT_AT") * 1000, &window, [&window] {
                window.grab().save(qEnvironmentVariable("ETER_STREAM_SHOT"));
            });
        QTimer::singleShot(qEnvironmentVariableIntValue("ETER_STREAM_SECS") * 1000, &window, [] { QApplication::exit(0); });
    }
    if (qEnvironmentVariableIsSet("ETER_TPL_TEST")) {
        // Fejlesztéshez: mix sablonok. A Beállítások → Automatikus mix lapon új sablon (ETER_TEMPLATE_NAME), a „Dance”
        // kategóriához rendelve; a beállítások kategóriánként; képek: a beállítás lap és a Kategóriák ablak.
        const QString dir = qEnvironmentVariable("ETER_TPL_TEST");
        const int pop = db.addCategory(QStringLiteral("Pop"), "music", "#5cb0ff");
        const int dance = db.addCategory(QStringLiteral("Dance"), "music", "#f472b6");
        window.resize(1400, 860);
        QTimer::singleShot(500, &window, [&window, &db, dir, pop, dance] {
            auto *dlg = new SettingsDialog(&window);
            dlg->resize(860, 900);
            dlg->show();
            dlg->showPage(TR("Automatikus mix"));
            // Az űrlapon hosszabb átfedés és lágyabb intró, majd mentés új sablonként.
            QDoubleSpinBox *maxOv = nullptr;
            for (auto *sp : dlg->findChildren<QDoubleSpinBox *>())
                if (sp->toolTip().startsWith(TR("Semmilyen esetben"))) maxOv = sp;
            if (maxOv) maxOv->setValue(16);
            if (auto *b = dlg->findChild<QPushButton *>("mixTemplateNew")) b->click();
            setCategoryMixTemplate(&db, dance, loadMixTemplates(&db).value(0).id);
            emit db.categoriesChanged();
            // Az alapbeállítás marad (8 mp); vissza az alapra és alkalmazás nélkül.
            MixSettingsCache cache;
            std::printf("sablonok: %d · Pop: átfedés %d ms (sablon %d) · Dance: átfedés %d ms (sablon %d)\n",
                        int(loadMixTemplates(&db).size()), cache.get(&db, pop).smart.maxOverlapMs, cache.get(&db, pop).templateId,
                        cache.get(&db, dance).smart.maxOverlapMs, cache.get(&db, dance).templateId);
            if (auto *sel = dlg->findChild<QComboBox *>("mixTemplate")) {
                sel->setCurrentIndex(1);
                emit sel->activated(1);
                std::printf("szerkesztett: %s\n", qPrintable(sel->currentText()));
            }
            QApplication::processEvents();
            if (auto *area = dlg->findChild<QScrollArea *>()) area->verticalScrollBar()->setValue(0);
            dlg->grab().save(dir + "/settings_template.png");
            dlg->close();
            window.library()->openCategories();
            QApplication::processEvents();
            for (QWidget *w : QApplication::topLevelWidgets())
                if (w->windowTitle() == TR("Kategóriák") && w->isVisible()) {
                    w->resize(760, 420);
                    QApplication::processEvents();
                    w->grab().save(dir + "/categories.png");
                }
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_INFO_TEST")) {
        // Fejlesztéshez: az Infó ablak állapotai (MusicBrainz-utánzat: ETER_MB_URL, ETER_WD_URL, ETER_WP_URL).
        const QString dir = qEnvironmentVariable("ETER_INFO_TEST");
        const int music = db.addCategory(QStringLiteral("80-as évek"), "music", "#5cb0ff");
        const QStringList pairs{QStringLiteral("Duran Duran|Girls on Film"), QStringLiteral("Ismeretlen Zenekar|Valami"),
                                QStringLiteral("Adele|Hello")};
        const QStringList fs = parser.positionalArguments();
        QVector<int> ids;
        for (int k = 0; k < pairs.size() && k < fs.size(); ++k) {
            eter::Decoder dec;
            if (!dec.open(fs[k].toStdString())) continue;
            Item it;
            it.categoryId = music;
            it.path = QFileInfo(fs[k]).absoluteFilePath();
            it.artist = pairs[k].section(QLatin1Char('|'), 0, 0);
            it.title = pairs[k].section(QLatin1Char('|'), 1);
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.setItemVocal({ids.value(0)}, vocal::Group);
        db.setSetting("adb_enabled", "0");
        db.setSetting("mb_enabled", "1");
        db.setSetting("wiki_enabled", "1");
        db.setSetting("adb_mode", "2");     // kézi mód: az Infó ablak maga kéri az adatokat
        db.notifyItemsChanged();
        if (ArtistInfoService *info = window.artistInfo()) info->reload();
        window.resize(1500, 900);
        auto select = [&window](const QString &title) {
            auto *view = window.library()->findChild<QTableView *>();
            for (int r = 0; r < view->model()->rowCount(); ++r)
                if (view->model()->index(r, 0).data().toString() == title) {
                    view->setCurrentIndex(view->model()->index(r, 0));
                    view->selectRow(r);
                }
            QApplication::processEvents();
        };
        auto grabInfo = [&window, dir](const QString &name) {
            QApplication::processEvents();
            InfoWindow *w = window.infoWindow(false);
            if (!w) return;
            w->grab().save(dir + "/" + name + ".png");
            std::printf("%-10s elem=%d állapot=%s cím=%s\n", qPrintable(name), w->shownItemId(), qPrintable(w->stateName()),
                        qPrintable(w->windowTitle()));
        };
        QTimer::singleShot(400, &window, [&window, ids, select, grabInfo] {
            window.appendItems({ids.value(0)}, 0);
            if (auto *b = window.library()->findChild<QPushButton *>("infoBtn")) b->click();
            InfoWindow *w = window.infoWindow(false);
            std::printf("ablak: %s, gomb aktív: %d\n", w && w->isVisible() ? "nyitva" : "zárva",
                        window.library()->findChild<QPushButton *>("infoBtn")->property("active").toBool());
            w->resize(420, 760);
            select(QStringLiteral("Girls on Film"));
            grabInfo(QStringLiteral("1_loading"));
        });
        QTimer::singleShot(7000, &window, [&window, dir, select, grabInfo] {
            grabInfo(QStringLiteral("2_data"));
            window.grab().save(dir + "/main.png");
            select(QStringLiteral("Valami"));
            QTimer::singleShot(4000, &window, [&window, dir, select, grabInfo] {
                grabInfo(QStringLiteral("3_notfound"));
                InfoWindow *w = window.infoWindow(false);
                if (auto *b = w->findChild<QToolButton *>("infoOnAir")) b->click();
                grabInfo(QStringLiteral("4_onair"));
                if (auto *b = w->findChild<QToolButton *>("infoSelected")) b->click();
                window.artistInfo()->setSettings([&] {
                    ArtistInfoService::Settings s = window.artistInfo()->settings();
                    s.mbEnabled = false;
                    s.enabled = false;
                    return s;
                }());
                select(QStringLiteral("Hello"));
                grabInfo(QStringLiteral("5_off"));
                select(QStringLiteral("Girls on Film"));
                grabInfo(QStringLiteral("6_data_off"));
                if (auto *c = w->findChild<QCheckBox *>("infoOnTop")) c->setChecked(true);
                std::printf("mindig felül: %d, látható: %d\n", int(w->windowFlags().testFlag(Qt::WindowStaysOnTopHint)), int(w->isVisible()));
                w->close();
                std::printf("bezárva: gomb aktív=%d, nyitva mentve=%d\n",
                            window.library()->findChild<QPushButton *>("infoBtn")->property("active").toBool(),
                            QSettings().value("ui/info/open").toBool());
                QApplication::exit(0);
            });
        });
    }
    if (qEnvironmentVariableIsSet("ETER_ADB_TEST")) {
        // Fejlesztéshez: előadói adatok (TheAudioDB-utánzat: ETER_ADB_URL). ETER_ADB_TEST = a képek mappája;
        // ETER_ADB_KEY, ETER_ADB_MODE (0 automatikus, 1 betöltéskor, 2 kézzel), ETER_ADB_WAIT mp.
        const QString dir = qEnvironmentVariable("ETER_ADB_TEST");
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        QStringList names{QStringLiteral("Coldplay"), QStringLiteral("Adele"), QStringLiteral("Simon & Garfunkel"),
                          QStringLiteral("David Guetta feat. Sia"), QStringLiteral("Ismeretlen Zenekar")};
        QStringList titles;
        if (qEnvironmentVariableIsSet("ETER_ADB_ITEMS")) {
            // „Előadó|Cím;Előadó|Cím…”
            names.clear();
            for (const QString &pair : qEnvironmentVariable("ETER_ADB_ITEMS").split(QLatin1Char(';'))) {
                names << pair.section(QLatin1Char('|'), 0, 0);
                titles << pair.section(QLatin1Char('|'), 1);
            }
        }
        const QStringList fs = parser.positionalArguments();
        QVector<int> ids;
        for (int k = 0; k < names.size() && !fs.isEmpty(); ++k) {
            eter::Decoder dec;
            if (!dec.open(fs[k % fs.size()].toStdString())) continue;
            Item it;
            it.categoryId = music;
            if (k >= fs.size()) break;
            it.path = QFileInfo(fs[k]).absoluteFilePath();
            it.title = k < titles.size() ? titles[k] : k == 0 ? QStringLiteral("Yellow") : QStringLiteral("Dal %1").arg(k + 1);
            it.artist = names[k];
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.setItemVocal({ids.value(1)}, vocal::Male);   // kézzel beállított ének: nem írhatja felül (Adele „Female” lenne)
        db.setSetting("adb_enabled", qEnvironmentVariable("ETER_ADB_ON", "1"));
        db.setSetting("mb_enabled", qEnvironmentVariable("ETER_MB_ON", "0"));
        db.setSetting("adb_key", qEnvironmentVariable("ETER_ADB_KEY", "123"));
        db.setSetting("adb_mode", qEnvironmentVariable("ETER_ADB_MODE", "0"));
        db.notifyItemsChanged();
        if (ArtistInfoService *info = window.artistInfo()) info->reload();
        window.resize(1500, 900);
        QTimer::singleShot(300, &window, [&window, ids] {
            window.appendItems({ids.value(0)}, 0);
            if (qEnvironmentVariable("ETER_ADB_MODE") == QLatin1String("2"))
                window.artistInfo()->requestItems(ids, true);
        });
        const int wait = qEnvironmentVariableIsSet("ETER_ADB_WAIT") ? qEnvironmentVariableIntValue("ETER_ADB_WAIT") : 14;
        QTimer::singleShot(wait * 1000, &window, [&window, &db, dir] {
            for (const Item &it : db.items()) {
                QSqlQuery q;
                q.prepare("SELECT album, COALESCE(year, 0) FROM items WHERE id = ?");
                q.addBindValue(it.id);
                q.exec();
                q.next();
                const ArtistData d = window.artistInfo()->artist(it.artist);
                std::printf("%-24s ének=%-10s album=%-11s év=%-4d  adat: %s%s%s\n", qPrintable(it.artist), qPrintable(vocal::name(it.vocal)),
                            qPrintable(q.value(0).toString()), q.value(1).toInt(), !d.known ? "nincs lekérve" : d.found ? "megvan" : "nem található",
                            d.found ? qPrintable(QStringLiteral(" · ") + d.facts()) : "", d.imageFile.isEmpty() ? "" : " · fotó");
            }
            std::printf("állapot: %s\n", qPrintable(window.artistInfo()->statusText()));
            window.grab().save(dir + "/main.png");
            QToolButton *b = nullptr;
            for (QToolButton *t : window.findChildren<QToolButton *>("bioButton"))
                if (t->isVisible()) b = t;
            if (b) {
                b->click();
                QApplication::processEvents();
                const auto pops = window.findChildren<QFrame *>("bioPopup");
                std::printf("életrajz ablak: %d\n", int(pops.size()));
                for (QFrame *w : pops) {
                    w->grab().save(dir + "/bio.png");
                    w->close();
                }
            }
            auto *dlg = new SettingsDialog(&window);
            dlg->resize(860, 700);
            dlg->show();
            dlg->showPage(TR("Előadói adatok"));
            QApplication::processEvents();
            dlg->grab().save(dir + "/settings.png");
            dlg->close();
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_SQL_TEST")) {
        // Fejlesztéshez: külső SQL szerver. ETER_SQL_TEST = a képek mappája. ETER_SQL_FILL=1: hangtár a fájlokból;
        // ETER_SQL_SETUP="host:port:user:pass:db": a Beállítások SQL oldalán kitölti és feltölti; ETER_SQL_EDIT=szöveg:
        // az első elem címe erre változik; ETER_SQL_WAIT: ennyi mp után kilép.
        const QString dir = qEnvironmentVariable("ETER_SQL_TEST");
        if (qEnvironmentVariableIsSet("ETER_SQL_FILL")) {
            const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
            int n = 0;
            for (const QString &f : parser.positionalArguments()) {
                eter::Decoder dec;
                if (!dec.open(f.toStdString())) continue;
                Item it;
                it.categoryId = music;
                it.path = QFileInfo(f).absoluteFilePath();
                it.title = QStringLiteral("Dal %1").arg(++n);
                it.artist = QStringLiteral("Előadó %1").arg(n);
                it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
                db.addItem(it);
            }
            db.setSetting("teszt_kulcs", QStringLiteral("árvíztűrő tükörfúrógép"));
        }
        auto dump = [&db](const char *when) {
            QStringList t;
            for (const Item &it : db.items()) t << it.title;
            std::printf("[%s] helyi hangtár: %s · teszt_kulcs=%s\n", when, qPrintable(t.join(", ")), qPrintable(db.setting("teszt_kulcs")));
        };
        dump("indulás");
        window.resize(1400, 860);
        QTimer::singleShot(600, &window, [&window, &db, dir, dump] {
            if (qEnvironmentVariableIsSet("ETER_SQL_SETUP")) {
                const QStringList p = qEnvironmentVariable("ETER_SQL_SETUP").split(QLatin1Char(':'));
                auto *dlg = new SettingsDialog(&window);
                dlg->resize(860, 820);
                dlg->show();
                dlg->showPage(TR("SQL szerver"));
                const char *names[] = {"sqlHost", "sqlPort", "sqlUser", "sqlPassword", "sqlDatabase"};
                for (int i = 0; i < 5 && i < p.size(); ++i) {
                    if (auto *e = dlg->findChild<QLineEdit *>(names[i])) {
                        e->setText(p[i]);
                        emit e->editingFinished();
                    } else if (auto *sp = dlg->findChild<QSpinBox *>(names[i])) {
                        sp->setValue(p[i].toInt());
                        emit sp->editingFinished();
                    }
                }
                if (qEnvironmentVariableIsSet("ETER_SQL_NOVERIFY"))
                    if (auto *c = dlg->findChild<QCheckBox *>("sqlNoVerify")) c->setChecked(true);
                if (auto *b = dlg->findChild<QPushButton *>("sqlTest")) b->click();
                if (auto *r = dlg->findChild<QLabel *>("sqlTestResult")) std::printf("teszt: %s\n", qPrintable(r->text()));
                std::fflush(stdout);
                if (qEnvironmentVariableIsSet("ETER_SQL_TESTONLY")) {
                    dlg->grab().save(dir + "/settings_sql.png");
                    QApplication::exit(0);
                    return;
                }
                if (auto *b = dlg->findChild<QPushButton *>("sqlUpload")) b->click();
                if (auto *r = dlg->findChild<QLabel *>("sqlTestResult")) std::printf("feltöltés: %s\n", qPrintable(r->text()));
                QTimer::singleShot(1500, dlg, [dlg, dir] {
                    dlg->grab().save(dir + "/settings_sql.png");
                    if (auto *st = dlg->findChild<QLabel *>("sqlState")) std::printf("állapot: %s\n", qPrintable(st->text()));
                    dlg->close();
                });
            }
            if (qEnvironmentVariableIsSet("ETER_SQL_CLICK")) {
                // A Beállítások SQL oldalának egy gombja (sqlDownload, sqlDisconnect, …).
                QTimer::singleShot(1500, &window, [&window] {
                    auto *dlg = new SettingsDialog(&window);
                    dlg->show();
                    if (auto *b = dlg->findChild<QPushButton *>(qEnvironmentVariable("ETER_SQL_CLICK"))) b->click();
                    if (auto *r = dlg->findChild<QLabel *>("sqlTestResult")) std::printf("gomb után: %s\n", qPrintable(r->text()));
                    if (auto *st = dlg->findChild<QLabel *>("sqlState")) std::printf("állapot: %s\n", qPrintable(st->text()));
                    dlg->close();
                });
            }
            if (qEnvironmentVariableIsSet("ETER_SQL_EDIT")) {
                QTimer::singleShot(2500, &window, [&db] {
                    QSqlQuery q;
                    q.prepare("UPDATE items SET title = ? WHERE id = (SELECT MIN(id) FROM items)");
                    q.addBindValue(qEnvironmentVariable("ETER_SQL_EDIT"));
                    q.exec();
                    db.setSetting("teszt_kulcs", qEnvironmentVariable("ETER_SQL_EDIT") + QStringLiteral(" beállítás"));
                    db.notifyItemsChanged();
                    std::printf("módosítva: az első elem címe „%s”\n", qPrintable(qEnvironmentVariable("ETER_SQL_EDIT")));
                });
            }
            const int wait = qEnvironmentVariableIsSet("ETER_SQL_WAIT") ? qEnvironmentVariableIntValue("ETER_SQL_WAIT") : 9;
            QTimer::singleShot(wait * 1000, &window, [&window, dump, dir] {
                dump("vége");
                if (ServerSync *s = window.serverSync()) std::printf("szinkron: %s\n", qPrintable(s->statusText()));
                window.grab().save(dir + "/main.png");
                QApplication::exit(0);
            });
        });
    }
    if (qEnvironmentVariableIsSet("ETER_ELOG_TEST")) {
        // Fejlesztéshez: a hibanapló végigpróbálása (Qt-figyelmeztetés, SQL-hiba, párbeszédablak, kivétel az
        // eseménykezelésben, betöltési hiba, ismétlődő üzenet; ETER_ELOG_TEST=crash: összeomlás, =hang: lefagyás).
        const QString what = qEnvironmentVariable("ETER_ELOG_TEST");
        QTimer::singleShot(600, &window, [&window, &db, what] {
            if (what == QLatin1String("crash")) {
                eter::Decoder dec;
                dec.open("/teszt/eset/hibas-fajl.mp3");
                volatile int *p = nullptr;
                *p = 42;
            }
            if (what == QLatin1String("hang")) {
                std::printf("vár a leállításra\n");
                std::fflush(stdout);
                return;     // a hívó kill -9-cel állítja le
            }
            qWarning("Teszt: Qt-figyelmeztetés");
            for (int i = 0; i < 5; ++i) qWarning("Teszt: ismétlődő figyelmeztetés");
            {
                QSqlQuery q;
                q.prepare(QStringLiteral("SELECT nincs_ilyen_oszlop FROM items"));
                if (!q.exec()) qWarning("SQL hiba: %s\n  %s", qPrintable(q.lastError().text()), qPrintable(q.lastQuery()));
            }
            struct Thrower : QObject {
                bool event(QEvent *e) override
                {
                    if (e->type() == QEvent::User) throw std::runtime_error("teszt kivétel");
                    return QObject::event(e);
                }
            };
            auto *t = new Thrower;
            QCoreApplication::postEvent(t, new QEvent(QEvent::User));
            QApplication::processEvents();
            std::printf("a kivétel után is fut\n");
            Item it;
            it.title = QStringLiteral("Hiányzó szám");
            it.path = QStringLiteral("/nincs/ilyen/fajl.mp3");
            it.categoryId = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
            const int id = db.addItem(it);
            window.appendItems({id});
            QApplication::processEvents();
            QTimer::singleShot(200, [] {
                for (QWidget *w : QApplication::topLevelWidgets())
                    if (auto *b = qobject_cast<QMessageBox *>(w)) b->accept();
            });
            QMessageBox::warning(&window, QStringLiteral("Teszt"), QStringLiteral("Teszt párbeszédablak: valami nem sikerült."));
            std::printf("napló: %s\n", qPrintable(elog::currentFile()));
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_MIDI_TEST")) {
        // Fejlesztéshez: MIDI-vezérlés egy FIFO-n át (ETER_MIDI_DEVICE = a FIFO útvonala): tanítás és végrehajtás.
        const QString dir = qEnvironmentVariable("ETER_MIDI_TEST");
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        QVector<int> ids;
        int k = 0;
        for (const QString &f : parser.positionalArguments()) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = music;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QStringLiteral("Dal %1").arg(++k);
            it.artist = QStringLiteral("Előadó");
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        window.resize(1500, 900);
        QTimer::singleShot(500, &window, [&window, ids] { window.appendItems(ids); });
        QTimer::singleShot(1500, &window, [&window, dir] {
            auto *dlg = new SettingsDialog(&window);
            dlg->resize(900, 900);
            dlg->show();
            dlg->showPage(TR("MIDI"));
            MidiControl *mc = window.midiControl();
            auto *dev = dlg->findChild<QComboBox *>("midiDevice");
            QStringList names;
            for (int i = 0; i < dev->count(); ++i) names << dev->itemText(i);
            std::printf("eszközök: %s\n", qPrintable(names.join(" | ")));
            dev->setCurrentIndex(dev->count() - 1);
            emit dev->activated(dev->count() - 1);
            QApplication::processEvents();
            std::printf("állapot: %s\n", qPrintable(mc->statusText()));
            auto fifo = std::make_shared<QFile>(qEnvironmentVariable("ETER_MIDI_DEVICE"));
            if (!fifo->open(QIODevice::WriteOnly | QIODevice::Unbuffered)) std::printf("FIFO nem nyitható\n");
            auto send = [fifo](std::initializer_list<int> bytes) {
                QByteArray b;
                for (int x : bytes) b.append(char(x));
                fifo->write(b);
                fifo->flush();
                QElapsedTimer t;
                t.start();
                while (t.elapsed() < 250) QApplication::processEvents(QEventLoop::AllEvents, 20);
            };
            auto learn = [dlg](const char *action) {
                if (auto *b = dlg->findChild<QPushButton *>(QStringLiteral("midiLearn_") + QLatin1String(action))) b->click();
                QApplication::processEvents();
            };
            auto mon = [dlg](const char *what) {
                std::printf("%-28s %s | %s\n", what, qPrintable(dlg->findChild<QLabel *>("mono") ? dlg->findChild<QLabel *>("midiStatus")->text() : QString()),
                            qPrintable(dlg->findChild<QLabel *>("midiLearnNote")->text()));
            };
            learn("play_a");
            mon("tanítás indul");
            dlg->grab().save(dir + "/learning.png");
            send({0x99, 36, 100, 0x89, 36, 0});
            mon("A: hang 36");
            learn("vol_out");
            send({0xB0, 7, 64});
            mon("KI hangerő: CC 7");
            learn("fstart_b");
            send({0xB0, 8, 0});
            mon("B fader-indítás: CC 8");
            learn("vol_b");
            send({0xB0, 8, 0});
            mon("B hangerő: CC 8");
            learn("play_c");
            send({0xB0, 20, 127, 0xB0, 20, 0});
            mon("C: CC-gomb 20");
            learn("next");
            send({0x99, 36, 100});
            mon("Következő: hang 36 (A-tól)");
            learn("play_a");
            send({0x99, 37, 90});
            mon("A: hang 37");
            learn("vol_a");
            send({0x90, 40, 100});
            mon("hangerő hanggal (nem fogadja)");
            learn("vol_a");     // megszakítás
            std::printf("tanítás: '%s'\n", qPrintable(mc->learning()));
            QStringList b;
            for (const MidiControl::Action &a : MidiControl::actions())
                if (!mc->binding(a.id).isEmpty()) b << a.id + "=" + mc->binding(a.id);
            std::printf("hozzárendelések: %s\n", qPrintable(b.join(", ")));
            dlg->grab().save(dir + "/bindings.png");
            // Végrehajtás
            auto st = [&window](const char *what) {
                std::printf("%-30s A=%s B=%s C=%s · KI=%.1f dB B-fader=%.1f dB · monitor: %s\n", what,
                            window.playerWidget(0)->isPlaying() ? "szól" : "áll", window.playerWidget(1)->isPlaying() ? "szól" : "áll",
                            window.playerWidget(2)->isPlaying() ? "szól" : "áll", window.mixer()->db(5), window.mixer()->db(1),
                            "");
            };
            st("kezdet");
            send({0x99, 37, 100});
            st("hang 37 → A indul");
            send({0x89, 37, 0, 0x99, 37, 100});
            st("hang 37 újra → A leáll");
            send({0xB0, 7, 127});
            st("CC 7 = 127 → KI 0 dB");
            send({0xB0, 7, 0});
            st("CC 7 = 0 → KI −∞");
            send({0xB0, 7, 100, 90});       // futó státusz: a második érték 90
            st("CC 7 = 100, 90 (futó státusz)");
            send({0xB0, 8, 100});
            st("CC 8 fel → B indul + hangerő");
            send({0xB0, 8, 1});
            st("CC 8 le → B leáll");
            for (int i = 0; i < window.rowCountForTest(); ++i)
                std::printf("  sor %d: lejátszó %d, állapot %d\n", i, window.rowPlayerForTest(i), window.rowStateForTest(i));
            send({0xB0, 20, 127});
            st("CC 20 → C indul");
            send({0xB0, 20, 0, 0xF8, 0xF0, 1, 2, 3, 0xF7, 0xB0, 20, 127});
            st("SysEx/órajel között CC 20 → C leáll");
            std::printf("monitor: %s\n", qPrintable(dlg->findChild<QLabel *>("mono")->text()));
            fifo->close();
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_MIXPV_SHOT")) {
        // Fejlesztéshez: az automatikus mix előnézete minden példa átmenettel, és egy-két érték változtatása.
        const QString dir = qEnvironmentVariable("ETER_MIXPV_SHOT");
        window.resize(1500, 900);
        QTimer::singleShot(600, &window, [&window, dir] {
            auto *dlg = new SettingsDialog(&window);
            dlg->resize(900, 980);
            dlg->show();
            dlg->showPage(TR("Automatikus mix"));
            QApplication::processEvents();
            auto *combo = dlg->findChild<QComboBox *>("mixPreviewScenario");
            auto *pv = dlg->findChild<MixPreview *>("mixPreview");
            for (int i = 0; i < combo->count(); ++i) {
                combo->setCurrentIndex(i);
                QApplication::processEvents();
                pv->grab().save(QStringLiteral("%1/pv%2.png").arg(dir).arg(i));
                std::printf("%d %s\n   %s\n", i, qPrintable(combo->itemText(i)), qPrintable(pv->summary()));
            }
            combo->setCurrentIndex(0);
            QApplication::processEvents();
            dlg->grab().save(dir + "/page.png");
            // Leghosszabb átfedés 2 mp-re: az előnézet azonnal követi.
            for (auto *sp : dlg->findChildren<QDoubleSpinBox *>())
                if (sp->toolTip() == TR("Semmilyen esetben nem szól tovább együtt a két szám")) sp->setValue(2.0);
            QApplication::processEvents();
            pv->grab().save(dir + "/pv_max2.png");
            std::printf("max 2 mp: %s\n", qPrintable(pv->summary()));
            if (auto *c = dlg->findChild<QCheckBox *>("smartMixOn")) c->setChecked(false);
            QApplication::processEvents();
            pv->grab().save(dir + "/pv_simple.png");
            std::printf("egyszerű: %s\n", qPrintable(pv->summary()));
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_THEME_SHOT")) {
        // Fejlesztéshez: a Megjelenés oldal és a főablak saját színekkel (ETER_THEME_ACCENT, ETER_THEME_A).
        const QString dir = qEnvironmentVariable("ETER_THEME_SHOT");
        std::printf("QT_SCALE_FACTOR=%s, méret %d %%\n", qgetenv("QT_SCALE_FACTOR").constData(), theme::uiScalePercent());
        window.resize(1500, 900);
        QTimer::singleShot(700, &window, [&window, dir] {
            if (qEnvironmentVariableIsSet("ETER_THEME_ACCENT")) {
                QSettings().setValue("ui/accent", qEnvironmentVariable("ETER_THEME_ACCENT"));
                QSettings().setValue("ui/player0", qEnvironmentVariable("ETER_THEME_A", "#f472b6"));
                theme::reapply();
            }
            QApplication::processEvents();
            window.grab().save(dir + "/main.png");
            auto *dlg = new SettingsDialog(&window);
            dlg->resize(860, 900);
            dlg->show();
            dlg->showPage(TR("Megjelenés"));
            QApplication::processEvents();
            dlg->grab().save(dir + "/settings_look.png");
            std::printf("kiemelő: %s, A: %s\n", qPrintable(theme::amber.name()), qPrintable(theme::playerColor(0).name()));
            if (!qEnvironmentVariableIsSet("ETER_THEME_EDIT")) {
                QApplication::exit(0);
                return;
            }
            // A témaszerkesztő végigjárása: séma választása, egy szín átírása, mentés név szerint, export, törlés, import.
            auto *combo = dlg->findChild<QComboBox *>("colorScheme");
            auto click = [dlg](const char *name) {
                if (auto *b = dlg->findChild<QPushButton *>(name)) {
                    std::printf("  [%s] %s\n", name, b->isEnabled() ? "kattintás" : "tiltva");
                    if (b->isEnabled()) b->click();
                }
                QApplication::processEvents();
            };
            auto state = [combo](const char *what) {
                QStringList items;
                for (int i = 0; i < combo->count(); ++i)
                    if (!combo->itemText(i).isEmpty()) items << combo->itemText(i);
                std::printf("%s: séma=%s (%s), módosítva=%d, háttér=%s, panel=%s | %s\n", what, qPrintable(theme::currentSchemeId()),
                            qPrintable(combo->currentText()), int(theme::currentModified()), qPrintable(theme::bg.name()),
                            qPrintable(theme::panel.name()), qPrintable(items.join(", ")));
            };
            state("kezdet");
            const int mid = combo->findData(QStringLiteral("builtin:midnight"));
            combo->setCurrentIndex(mid);
            emit combo->activated(mid);
            QApplication::processEvents();
            state("Éjkék");
            window.grab().save(dir + "/main_midnight.png");
            qputenv("ETER_PICK_COLOR", "#203050");
            click("color_panel");
            state("panel átírva");
            qputenv("ETER_SCHEME_NAME", "Stúdió éjjel");
            click("schemeSaveAs");
            state("mentve");
            dlg->grab().save(dir + "/settings_saved.png");
            qputenv("ETER_PICK_COLOR", "#e8eaed");
            click("color_bg");
            state("rossz kontraszt");
            if (auto *w = dlg->findChild<QLabel *>("contrastWarn")) std::printf("  figyelmeztetés: %s\n", qPrintable(w->text()));
            dlg->grab().save(dir + "/settings_contrast.png");
            click("schemeRevert");
            state("visszaállítva");
            const QString file = dir + "/studio.json";
            qputenv("ETER_SCHEME_FILE", file.toUtf8());
            click("schemeExport");
            QFile f(file);
            if (f.open(QIODevice::ReadOnly)) std::printf("%s\n", f.readAll().constData());
            qputenv("ETER_AUTOCONFIRM", "1");
            qputenv("ETER_SCHEME_NAME", "Éjszakai");
            click("schemeRename");
            state("átnevezve");
            click("schemeDelete");
            state("törölve");
            click("schemeImport");
            state("importálva");
            click("schemeImport");
            state("újra importálva (nincs másolat)");
            const QString bad = dir + "/bad.json";
            QFile bf(bad);
            if (bf.open(QIODevice::WriteOnly)) bf.write("{\"format\":\"valami\"}");
            bf.close();
            qputenv("ETER_SCHEME_FILE", bad.toUtf8());
            click("schemeImport");
            const int light = combo->findData(QStringLiteral("builtin:light"));
            combo->setCurrentIndex(light);
            emit combo->activated(light);
            QApplication::processEvents();
            state("Világos");
            dlg->grab().save(dir + "/settings_light.png");
            window.grab().save(dir + "/main_light.png");
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_V033_SHOT")) {
        // Fejlesztéshez (0.33): „Jegyzet” és sweeper az órasémában, heti rácsok időszakokkal, előadók szétválasztása.
        const QString dir = qEnvironmentVariable("ETER_V033_SHOT");
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int jingle = db.addCategory(QStringLiteral("Sweeper"), "jingle", "#f0a040");
        const QStringList fs = parser.positionalArguments();
        const QStringList artistsList{QStringLiteral("Alpha and Beta"), QStringLiteral("Beta"), QStringLiteral("Gamma & Delta"),
                                      QStringLiteral("Delta"), QStringLiteral("Epsilon feat. Alpha"), QStringLiteral("Zeta"),
                                      QStringLiteral("AC/DC"), QStringLiteral("Eta")};
        for (int k = 0; k < artistsList.size() + 2 && !fs.isEmpty(); ++k) {
            const QString f = fs[k % fs.size()];
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            const bool sw = k >= artistsList.size();
            it.categoryId = sw ? jingle : music;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = sw ? QStringLiteral("Sweeper %1").arg(k - artistsList.size() + 1) : QStringLiteral("Dal %1").arg(k + 1);
            it.artist = sw ? QString() : artistsList[k];
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            db.addItem(it);
        }
        for (const QString &a : artistsList)
            std::printf("előadó „%s” → %s\n", qPrintable(a), qPrintable(artists::split(a, artists::defaultSeparators()).join(" | ")));
        const int clockA = db.addClock(QStringLiteral("Reggel"), "#5cb0ff");
        const int clockB = db.addClock(QStringLiteral("Nyár"), "#f5a524");
        auto slot = [&db](int clock, const QString &type, int cat, int count, const QString &note = {}, int sweeper = 0) {
            ClockSlot s;
            s.clockId = clock;
            s.type = type;
            s.categoryId = cat;
            s.count = count;
            s.note = note;
            s.sweeperCategoryId = sweeper;
            s.sweeperDuckDb = -8;
            db.addSlot(s);
        };
        slot(clockA, "note", 0, 1, QStringLiteral("Időjárás élőben a stúdióból"));
        slot(clockA, "category", music, 3, {}, jingle);
        slot(clockA, "note", 0, 1, QStringLiteral("Nyereményjáték: a 3. telefonáló nyer"));
        slot(clockA, "category", music, 2, {}, jingle);
        slot(clockB, "note", 0, 1, QStringLiteral("Nyári műsor"));
        slot(clockB, "category", music, 2);
        for (int d = 0; d < 7; ++d)
            for (int h = 0; h < 24; ++h) db.setGrid(1, d, h, clockA);
        const int summer = db.addWeekGrid(QStringLiteral("Nyári"), 1);
        for (int d = 0; d < 7; ++d)
            for (int h = 0; h < 24; ++h) db.setGrid(summer, d, h, clockB);
        const QDate today = QDate::currentDate();
        std::printf("rácsok: %d; ma érvényes: %d; séma most: %d\n", int(db.weekGrids().size()), db.gridFor(today),
                    db.clockAt(today, 10));
        WeekGridPeriod p;
        p.gridId = summer;
        p.from = today.addDays(3);
        p.to = today.addDays(10);
        const int pid = db.addWeekGridPeriod(p);
        std::printf("időszak (+3…+10 nap): ma %d, +5 napon %d, +11 napon %d\n", db.gridFor(today), db.gridFor(today.addDays(5)),
                    db.gridFor(today.addDays(11)));
        WeekGridPeriod y;
        y.gridId = summer;
        y.from = QDate(2000, 12, 20);
        y.to = QDate(2000, 1, 6);
        y.yearly = true;
        std::printf("évente dec. 20 – jan. 6: dec. 25 %d, jan. 3 %d, márc. 1 %d\n", y.contains(QDate(2027, 12, 25)),
                    y.contains(QDate(2028, 1, 3)), y.contains(QDate(2028, 3, 1)));
        db.setActiveWeekGrid(summer);
        std::printf("kézi váltás után: ma %d, +5 napon %d\n", db.gridFor(today), db.gridFor(today.addDays(5)));
        db.setActiveWeekGrid(1);
        db.deleteWeekGridPeriod(pid);
        WeekGridPeriod later = p;
        later.from = today.addDays(30);
        later.to = today.addDays(60);
        db.addWeekGridPeriod(later);
        db.setSetting("generate_ahead_hours", "2");
        db.setSetting("artist_separation_min", "0");
        db.notifyItemsChanged();
        window.schedulerPage()->refreshAll();
        window.resize(1500, 900);
        QTimer::singleShot(800, &window, [&window, &db, dir] {
            window.schedulerPage()->generateNow();
            std::printf("generálás: %s\n", qPrintable(window.schedulerPage()->generateInfo()));
            for (const Entry &e : db.pendingEntries())
                std::printf("  %s%-12s %-18s%s%s\n", e.overlay ? "  ↝ " : "", qPrintable(e.item.title), qPrintable(e.item.artist),
                            e.overlay ? qPrintable(QStringLiteral(" (ráfektetve, %1 dB)").arg(e.overlayDuckDb)) : "",
                            e.note.isEmpty() ? "" : qPrintable(QStringLiteral("   [jegyzet: %1]").arg(e.note)));
            if (qEnvironmentVariableIsSet("ETER_GENDLG_SHOT")) {
                // A generálás párbeszéde: holnap 6–9 óra (a párbeszéd maga tölti ki és fogadja el).
                for (auto *b : window.schedulerPage()->findChildren<QPushButton *>())
                    if (b->text() == TR("Playlistek generálása")) { b->click(); break; }
                std::printf("párbeszéd után: %s\n", qPrintable(window.schedulerPage()->generateInfo()));
                QMap<int, int> perHour;
                for (const Entry &e : db.pendingEntries()) ++perHour[e.playlistKey];
                for (auto it = perHour.begin(); it != perHour.end(); ++it) std::printf("  óra %d: %d sor\n", it.key(), it.value());
            }
        });
        QTimer::singleShot(1600, &window, [&window, dir] {
            window.grab().save(dir + "/playlist_notes.png");
            if (qEnvironmentVariableIsSet("ETER_GRAB_TABS")) {
                // Fejlesztéshez: minden fül képe (a színsémák ellenőrzéséhez).
                if (auto *row = window.findChild<QWidget *>("tabRow")) {
                    int k = 0;
                    for (auto *b : row->findChildren<QToolButton *>()) {
                        if (!b->isVisible() || !b->isCheckable()) continue;
                        b->click();
                        QApplication::processEvents();
                        QWidget *top = &window;
                        for (QWidget *t : QApplication::topLevelWidgets())
                            if (t != &window && t->isVisible() && t->isWindow() && t->width() > 400) top = t;
                        top->grab().save(QStringLiteral("%1/tab%2.png").arg(dir).arg(++k));
                        if (top != &window) top->hide();
                    }
                    for (auto *b : row->findChildren<QToolButton *>())
                        if (b->isCheckable() && b->isVisible()) { b->click(); break; }
                    QApplication::processEvents();
                }
            }
            for (auto *b : window.findChildren<QToolButton *>())
                if (b->text() == TR("Ütemező") && b->isVisible()) { b->click(); break; }
            QApplication::processEvents();
            auto *sched = window.schedulerPage();
            for (auto *c : sched->findChildren<QComboBox *>())
                if (const int i = c->findText(QStringLiteral("Reggel")); i >= 0 && c->objectName() != QLatin1String("weekGridSelect")) {
                    c->setCurrentIndex(i);
                    emit c->activated(i);
                    break;
                }
            QApplication::processEvents();
            QTableWidget *slotsT = nullptr;
            for (auto *t : sched->findChildren<QTableWidget *>())
                if (t->columnCount() == 5) slotsT = t;
            if (slotsT) {
                slotsT->selectRow(1);
                QApplication::processEvents();
            }
            sched->window()->grab().save(dir + "/scheduler_sweeper.png");
            if (slotsT) {
                slotsT->selectRow(0);
                QApplication::processEvents();
            }
            sched->window()->grab().save(dir + "/scheduler_note.png");
            if (auto *sel = sched->findChild<QComboBox *>("weekGridSelect")) {
                QStringList names;
                for (int i = 0; i < sel->count(); ++i) names << sel->itemText(i);
                std::printf("rácsválasztó: %s\n", qPrintable(names.join(" | ")));
            }
            qputenv("ETER_PERIODS_SHOT", (dir + "/periods.png").toUtf8());
            if (auto *b = sched->findChild<QPushButton *>("weekGridPeriods")) b->click();
            QTimer::singleShot(300, qApp, [] { QApplication::exit(0); });
        });
    }
    if (qEnvironmentVariableIsSet("ETER_UI32_SHOT")) {
        // Fejlesztéshez (0.32): a jobb oldali nézetváltó (hangtár / lejátszott / cartwall), a Lapok beállítás, az oszlopok
        // szélessége (ETER_UI32_PHASE=2: a mentett szélességek visszatöltése) és az órasema sorainak húzása.
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int jingle = db.addCategory(QStringLiteral("Jingle"), "jingle", "#f0a040");
        int n = 0;
        for (const QString &f : parser.positionalArguments()) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = n % 3 == 2 ? jingle : music;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QStringLiteral("Dal %1").arg(++n);
            it.artist = QStringLiteral("Előadó %1").arg(n);
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            db.addItem(it);
        }
        const int clock = db.addClock(QStringLiteral("Reggel"), "#5cb0ff");
        for (int k = 0; k < 4; ++k) {
            ClockSlot sl;
            sl.clockId = clock;
            sl.categoryId = k == 1 ? jingle : music;
            sl.count = k + 1;
            db.addSlot(sl);
        }
        db.notifyItemsChanged();
        window.resize(1500, 900);
        QTimer::singleShot(900, &window, [&window, &db, clock] {
            const QString dir = qEnvironmentVariable("ETER_UI32_SHOT");
            const bool phase2 = qEnvironmentVariable("ETER_UI32_PHASE") == QLatin1String("2");
            auto *lib = window.library();
            auto *view = lib->findChild<QTableView *>();
            auto widths = [view] {
                QStringList w;
                for (int c = 0; c < view->horizontalHeader()->count(); ++c)
                    w << (view->isColumnHidden(c) ? QStringLiteral("-") : QString::number(view->columnWidth(c)));
                return w.join(' ');
            };
            std::printf("hangtár oszlopok: %s (nézet %d px)\n", qPrintable(widths()), view->viewport()->width());
            if (phase2) {
                std::printf("mentve: %s\n", qPrintable(QSettings().value("ui/columns/library").toStringList().join(' ')));
                QApplication::exit(0);
                return;
            }
            window.grab().save(dir + "/main_library.png");
            if (auto *mode = lib->findChild<ViewTabs *>("libraryView")) {
                QStringList items;
                for (auto *b : mode->findChildren<QToolButton *>()) items << b->text();
                std::printf("nézetváltó: %s\n", qPrintable(items.join(" | ")));
                emit mode->activated(2);
            }
            QApplication::processEvents();
            window.grab().save(dir + "/main_cartwall.png");
            std::printf("right_view = %s\n", qPrintable(db.setting("right_view")));
            if (auto *cv = window.findChild<ViewTabs *>("cartView")) {
                cv->setCurrent(0);
                emit cv->activated(0);
            }
            QApplication::processEvents();
            // Oszlop húzása: a Kategória (2) szélesebb lesz, a Cím és az Előadó osztozik a maradékon.
            view->horizontalHeader()->resizeSection(2, 260);
            QApplication::processEvents();
            std::printf("húzás után:  %s\n", qPrintable(widths()));
            window.resize(1200, 900);
            QApplication::processEvents();
            std::printf("kisebb ablak: %s (nézet %d px)\n", qPrintable(widths()), view->viewport()->width());
            window.grab().save(dir + "/main_columns.png");
            // Lapok elrejtése: Mix és Mixdown.
            MainWindow::setHiddenTabs({QStringLiteral("mix"), QStringLiteral("mixdown")});
            window.applyTabVisibility();
            QApplication::processEvents();
            window.grab().save(dir + "/main_hidden_tabs.png");
            auto *dlg = new SettingsDialog(&window);
            dlg->resize(820, 760);
            dlg->show();
            dlg->showPage(TR("Lapok"));
            QApplication::processEvents();
            dlg->grab().save(dir + "/settings_tabs.png");
            dlg->showPage(TR("Automatikus mix"));
            QApplication::processEvents();
            if (auto *cue = dlg->findChild<QDoubleSpinBox *>("autoCueThreshold")) {
                std::printf("kezdőpont küszöbe: %.0f dB\n", cue->value());
                for (QWidget *w = cue->parentWidget(); w; w = w->parentWidget())
                    if (auto *sa = qobject_cast<QScrollArea *>(w)) { sa->ensureWidgetVisible(cue, 50, 200); break; }
            }
            QApplication::processEvents();
            dlg->grab().save(dir + "/settings_cue.png");
            dlg->close();
            // Az óraséma: a 4. sor húzása az 1. elé.
            MainWindow::setHiddenTabs({});
            window.applyTabVisibility();
            for (auto *b : window.findChildren<QToolButton *>())
                if (b->text() == TR("Ütemező") && b->isVisible()) { b->click(); break; }
            QApplication::processEvents();
            auto *sched = window.schedulerPage();
            sched->refreshAll();
            QApplication::processEvents();
            auto *slotsT = sched->findChildren<QTableWidget *>().value(1);
            for (auto *t : sched->findChildren<QTableWidget *>())
                if (t->columnCount() == 5) slotsT = t;
            auto order = [&db, clock] {
                QStringList o;
                for (const ClockSlot &s : db.clockSlots(clock)) o << QStringLiteral("%1×%2").arg(s.count).arg(s.label);
                return o.join(", ");
            };
            std::printf("sorrend előtte: %s (táblában %d sor)\n", qPrintable(order()), slotsT->rowCount());
            slotsT->selectRow(3);
            QMimeData mime;
            mime.setData(QStringLiteral("application/x-qabstractitemmodeldatalist"), QByteArray("x"));
            const QRect r0 = slotsT->visualRect(slotsT->model()->index(0, 1));
            const QPointF at(r0.center().x(), r0.top() + 3);
            QDragEnterEvent enter(at.toPoint(), Qt::MoveAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(slotsT->viewport(), &enter);
            std::printf("húzás belépés elfogadva: %d\n", enter.isAccepted());
            QDropEvent drop(at, Qt::MoveAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(slotsT->viewport(), &drop);
            QApplication::processEvents();
            QTimer::singleShot(100, &window, [order, slotsT, dir] {
                std::printf("sorrend utána:  %s (kijelölt sor %d)\n", qPrintable(order()), slotsT->currentRow());
                slotsT->window()->grab().save(dir + "/scheduler_drag.png");
                QTimer::singleShot(700, qApp, [] { QApplication::exit(0); });
            });
        });
    }
    if (qEnvironmentVariableIsSet("ETER_LIBLOG_SHOT")) {
        // Fejlesztéshez: a hangtár (a ma adásba ment dalok piros háttérrel) és a „Lejátszott elemek” lista képe.
        // A fájlok zeneként kerülnek a hangtárba; az 1., 3. és 4. „szólt” (adásnapló-bejegyzés), a 2. tegnap.
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        QVector<int> ids;
        int n = 0;
        for (const QString &f : parser.positionalArguments()) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = music;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QStringLiteral("Dal %1").arg(++n);
            it.artist = QStringLiteral("Előadó %1").arg(n);
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        for (int k : {0, 2, 3}) {
            if (k >= ids.size()) continue;
            const int log = db.logStart(db.item(ids[k]), 0, 1, "auto");
            if (k != 3) db.logEnd(log, "mixed");
        }
        if (ids.size() > 1) {
            QSqlQuery q;
            q.exec(QStringLiteral("UPDATE items SET last_played_at = %1 WHERE id = %2")
                       .arg(QDateTime::currentSecsSinceEpoch() - 86400 - 3600).arg(ids[1]));
        }
        db.notifyItemsChanged();
        QTimer::singleShot(800, &window, [&window] {
            const QString dir = qEnvironmentVariable("ETER_LIBLOG_SHOT");
            LibraryPanel *lib = window.library();
            lib->grab().save(dir + "/library.png");
            if (auto *mode = lib->findChild<ViewTabs *>("libraryView")) {
                mode->setCurrent(1);
                emit mode->activated(1);
            }
            QApplication::processEvents();
            lib->grab().save(dir + "/playlog.png");
            if (auto *t = lib->findChild<QTableWidget *>("playLog"))
                for (int r = 0; r < t->rowCount(); ++r)
                    std::printf("napló %d: %s | %s | %s\n", r, qPrintable(t->item(r, 0)->text()), qPrintable(t->item(r, 1)->text()),
                                qPrintable(t->item(r, 4)->text()));
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_PRESENTER_SHOT")) {
        // Fejlesztéshez: a műsorvezetői nézet képe (ETER_PRESENTER_SHOT = a képek mappája; a parancssorban a hangfájlok:
        // az első három a playlistbe, a többi a cartwallra).
        const QStringList fs = parser.positionalArguments();
        const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        QVector<int> ids;
        for (int k = 0; k < std::min<int>(3, fs.size()); ++k) {
            Item it;
            it.categoryId = cat;
            it.path = QFileInfo(fs[k]).absoluteFilePath();
            it.title = QStringList{QStringLiteral("Nyári dal"), QStringLiteral("Őszi ballada"), QStringLiteral("Téli este")}.value(k);
            it.artist = QStringList{QStringLiteral("Előadó Egy"), QStringLiteral("Előadó Kettő"), QStringLiteral("Előadó Három")}.value(k);
            it.durationMs = 25000;
            it.introMs = k == 0 ? 6000 : 4000;
            ids << db.addItem(it);
            db.setItemMarkers(ids.last(), 0, it.introMs, 0);
        }
        db.notifyItemsChanged();
        db.setSetting("notes_text", QStringLiteral("16:45 – köszöntő, mai vendég: Kiss Anna\n16:52 – időjárás\nPályázat: holnap éjfélig"));
        window.appendItems(ids);
        const QVector<Entry> entries = db.pendingEntries();
        if (entries.size() > 2) db.setEntryNote(entries[2].id, QStringLiteral("időjárás, majd a pályázat"));
        window.reloadPlaylistForTest();
        CartwallPanel *cw = window.cartwall();
        for (int i = 3; i < fs.size(); ++i) cw->assignPaths(i - 3, {QFileInfo(fs[i]).absoluteFilePath()});
        window.resize(1440, 900);
        window.setMode(MainWindow::Auto);
        QTimer::singleShot(500, &window, [&window] { window.next(); });
        QTimer::singleShot(2500, &window, [&window] {
            const QString dir = qEnvironmentVariable("ETER_PRESENTER_SHOT");
            window.setPresenterMode(true);
            QApplication::processEvents();
            window.presenterView()->refresh();
            QApplication::processEvents();
            window.grab().save(dir + "/presenter.png");
            window.setMic(true);
            QTimer::singleShot(1200, &window, [&window, dir] {
                window.presenterView()->refresh();
                QApplication::processEvents();
                window.grab().save(dir + "/presenter-mic.png");
                window.setMic(false);
                PresenterView::setPin(QStringLiteral("1234"));
                QSettings().setValue(QStringLiteral("presenter/locked"), true);
                std::printf("zárolt: %s, jó PIN: %s, rossz PIN: %s\n", PresenterView::locked() ? "igen" : "nem",
                            PresenterView::checkPin(QStringLiteral("1234")) ? "elfogad" : "elutasít",
                            PresenterView::checkPin(QStringLiteral("0000")) ? "elfogad" : "elutasít");
                QSettings().setValue(QStringLiteral("presenter/locked"), false);
                window.setPresenterMode(false);
                std::printf("vissza a teljes nézetbe: %s\n", window.presenterMode() ? "nem" : "igen");
                std::fflush(stdout);
                QApplication::exit(0);
            });
        });
    }
    if (qEnvironmentVariableIsSet("ETER_CLEAN_TEST")) {
        // Fejlesztéshez: a letisztult főablak be- és kikapcsolása futás közben. ETER_CLEAN_TEST = a képek mappája.
        QTimer::singleShot(600, &window, [&window] {
            const QString dir = qEnvironmentVariable("ETER_CLEAN_TEST");
            window.resize(1440, 900);
            auto report = [&window](const char *what) {
                QWidget *sw = window.findChild<QWidget *>("modeSwitch");
                QWidget *ctl = window.dock(QStringLiteral("control"));
                bool inCtl = false;
                for (QWidget *w = sw; w; w = w->parentWidget())
                    if (w == ctl) inCtl = true;
                auto *rail = window.findChild<QToolBar *>("sideRail");
                std::printf("%s: menüsor=%d ☰=%d kapcsolók az Adásvezérlésben=%d sáv=%d zárolva=%d\n", what, window.menuBar()->isVisible(),
                            window.findChild<QToolButton *>("burgerBtn")->isVisible(), inCtl, rail && rail->isVisible(), window.layoutLocked());
            };
            report("klasszikus");
            window.setCleanUi(true);
            QApplication::processEvents();
            report("letisztult");
            {
                QStringList keys;
                QShortcut *altA = nullptr;
                for (QShortcut *sc : window.findChildren<QShortcut *>())
                    if (sc->key().toString().startsWith(QLatin1String("Alt+")) && sc->key().count() == 1) {
                        keys << sc->key().toString();
                        if (!altA) altA = sc;
                    }
                keys.sort();
                std::printf("Alt-gyorsbillentyűk: %s\n", qPrintable(keys.join(QLatin1Char(' '))));
                if (altA) {
                    emit altA->activated();
                    QApplication::processEvents();
                    int open = 0;
                    for (QMenu *m : window.findChildren<QMenu *>())
                        if (m->isVisible()) ++open;
                    std::printf("%s után nyitott menü: %d\n", qPrintable(altA->key().toString()), open);
                    for (QMenu *m : window.findChildren<QMenu *>()) m->hide();
                }
                window.dock(QStringLiteral("control"))->hide();
                QApplication::processEvents();
                QApplication::processEvents();
                report("Adásvezérlés bezárva");
                window.dock(QStringLiteral("control"))->show();
                QApplication::processEvents();
                QApplication::processEvents();
                report("Adásvezérlés vissza");
            }
            window.grab().save(dir + "/clean-on.png");
            auto *bm = window.findChild<QToolButton *>("burgerBtn")->menu();
            emit bm->aboutToShow();
            std::printf("☰ menü: %d menü\n", int(bm->actions().size()));
            window.setCleanUi(false);
            QApplication::processEvents();
            report("vissza klasszikusra");
            window.grab().save(dir + "/clean-off.png");
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_LOGSCHED_TEST")) {
        // Fejlesztéshez: az adásrögzítés heti időrendje (hétfő 6–7 óra) az óra határain, eltolt órával.
        const QString dir = qEnvironmentVariable("ETER_LOGSCHED_TEST");
        QDate monday = QDate::currentDate();
        while (monday.dayOfWeek() != 1) monday = monday.addDays(1);
        ProgramLogger::Config c;
        c.enabled = true;
        c.folder = dir;
        c.kbps = 128;
        c.keepDays = 0;
        c.weekly = true;
        c.hours[6] = true;
        auto at = [monday](int h, int m, int sec) { return QDateTime(monday, QTime(h, m, sec)); };
        std::printf("activeAt 5:59 %d, 6:00 %d, 6:59 %d, 7:00 %d\n", c.activeAt(at(5, 59, 0)), c.activeAt(at(6, 0, 0)), c.activeAt(at(6, 59, 0)), c.activeAt(at(7, 0, 0)));
        std::printf("nextStart 7:30 → %s, slotEnd 6:10 → %s\n", qPrintable(c.nextStart(at(7, 30, 0)).toString("ddd HH:mm")), qPrintable(c.slotEnd(at(6, 10, 0)).toString("HH:mm")));
        std::printf("hoursString roundtrip %d\n", ProgramLogger::Config::parseHours(ProgramLogger::Config::hoursString(c.hours)) == c.hours);
        std::vector<float> buf(size_t(eter::kRate) / 2 * 2, 0.0f);
        for (size_t i = 0; i < buf.size(); i += 2) buf[i] = buf[i + 1] = 0.2f * float(std::sin(i * 0.02));
        auto runFrom = [&](const QDateTime &start, int halfSeconds) {
            ProgramLogger lg;
            lg.configure(c);
            QThread::msleep(100);
            for (int k = 0; k < halfSeconds; ++k) {
                eter::setClockOffsetMs(QDateTime::currentDateTime().msecsTo(start.addMSecs(500LL * k)));
                lg.feed(buf.data(), eter::kRate / 2);
                QThread::msleep(60);
            }
        };
        runFrom(at(5, 59, 57), 12);      // 3 mp kimarad, utána 3 mp a 6 órás fájlba
        runFrom(at(6, 59, 57), 12);      // 3 mp a 6 órás fájlba, a 7 órás már nem készül
        eter::setClockOffsetMs(0);
        for (int h : {5, 6, 7}) {
            const QFileInfo fi(QDir(dir).filePath(ProgramLogger::fileNameFor(at(h, 0, 0))));
            std::printf("%02d00: %s %lld bájt\n", h, fi.exists() ? "van" : "nincs", fi.exists() ? fi.size() : 0LL);
        }
        return 0;
    }
    if (qEnvironmentVariableIsSet("ETER_CLOCK_SHOT")) {
        // Fejlesztéshez: a stúdióóra képe (több méretben, sötét és világos sémán).
        QTimer::singleShot(500, &window, [] {
            const QString base = qEnvironmentVariable("ETER_CLOCK_SHOT");
            for (const QString &id : {QStringLiteral("builtin:eter"), QStringLiteral("builtin:light"), QStringLiteral("builtin:contrast")}) {
                const theme::Scheme sc = theme::scheme(id);
                theme::setCurrentColors(sc.colors, sc.id);
                QWidget host;
                host.setStyleSheet(QStringLiteral("QWidget { background: %1; }").arg(theme::c("#1b1e24").name()));
                auto *l = new QHBoxLayout(&host);
                for (int sz : {300, 160}) {
                    auto *c = new StudioClock;
                    c->setFixedSize(sz, sz);
                    c->setTime(QTime(22, 30, 48));
                    l->addWidget(c);
                }
                host.resize(520, 330);
                host.show();
                QApplication::processEvents();
                host.grab().save(base + "-" + id.mid(8) + ".png");
            }
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_EDITOR_SHOT")) {
        // Fejlesztéshez: az elemszerkesztő képe (ETER_EDITOR_SHOT=<png>, ETER_EDITOR_TAB=<fül száma>).
        const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        QVector<int> ids;
        for (const QString &f : parser.positionalArguments()) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = cat;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QStringLiteral("Egy meglehetősen hosszú című dal");
            it.artist = QStringLiteral("Előadó");
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
            if (qEnvironmentVariableIsSet("ETER_EDITOR_MARKERS")) {
                db.setItemMarkers(ids.last(), 500, 1500, 3500);
                db.setItemEnds(ids.last(), 4500, 1000);
            }
        }
        db.notifyItemsChanged();
        window.appendItems(ids);
        QTimer::singleShot(600, &window, [&window, &db, ids] {
            ItemEditorDialog *ed = window.openItemEditor(ids.first());
            if (auto *t = ed->findChild<QTabWidget *>("editorTabs")) t->setCurrentIndex(qEnvironmentVariable("ETER_EDITOR_TAB").toInt());
            QTimer::singleShot(800, ed, [ed, &db] {
                if (qEnvironmentVariableIsSet("ETER_EDITOR_SAVE")) {
                    // A Mix in és a Cue out mentése az elemszerkesztőből.
                    ed->setMarkerSeconds(MarkerWave::MixIn, 1.2);
                    ed->setMarkerSeconds(MarkerWave::CueOut, 4.0);
                    const bool ok = ed->save();
                    const Item it = db.item(ed->itemId());
                    std::printf("mentés: %d · cue out %lld · mix in %lld (várt 4000 / 1200)\n", ok, static_cast<long long>(it.cueOutMs), static_cast<long long>(it.mixInMs));
                    ed->setMarkerSeconds(MarkerWave::MixIn, 0.3);   // a kezdőpont (0,5) előtt: elutasítja
                    std::printf("mix in a kezdőpont előtt: %s\n", ed->save() ? "elmentette (HIBA)" : "elutasítva");
                }
                ed->grab().save(qEnvironmentVariable("ETER_EDITOR_SHOT"));
                QApplication::exit(0);
            });
        });
    }
    if (qEnvironmentVariableIsSet("ETER_REQTHROTTLE_TEST")) {
        // Fejlesztéshez: a kérésáradat elleni védelem (3 kérés / 30 mp, riasztás 10 kérésnél).
        const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        QVector<int> ids;
        int n = 0;
        for (const QString &f : parser.positionalArguments()) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = cat;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QStringLiteral("T%1").arg(n++);
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        WebSync::Config c;
        c.enabled = true;
        c.url = QStringLiteral("http://127.0.0.1:9/");
        c.key = QStringLiteral("k");
        c.requests = true;
        c.approve = false;
        c.throttle = true;
        c.batch = 3;
        c.holdSecs = 30;
        c.alertCount = 10;
        WebSync::saveConfig(c);
        window.configureWeb();
        QTimer::singleShot(2500, &window, [&window, &db, ids] {
            auto counts = [&](const char *what) {
                std::printf("%-28s sorban:%d tartva:%d függő:%d elutasítva:%d riasztás:%d\n", what, int(db.webRequests({"queued"}).size()),
                            int(db.webRequests({"hold"}).size()), int(db.webRequests({"pending"}).size()), int(db.webRequests({"rejected"}).size()),
                            window.requestAlert());
            };
            int remote = 1;
            auto inject = [&](int k) {
                QVector<std::pair<int, int>> v;
                for (int i = 0; i < k; ++i, ++remote) v.push_back({remote, ids[remote % ids.size()]});
                window.injectRequestsForTest(v);
            };
            inject(8);
            counts("8 kérés (3 fér be)");
            window.ageAutoQueuedForTest(31);
            window.releaseHeldForTest();
            counts("30 mp múlva (még 3)");
            window.ageAutoQueuedForTest(31);
            window.releaseHeldForTest();
            counts("újabb 30 mp (a maradék)");
            inject(4);
            counts("4 újabb (10. kérésnél riaszt)");
            window.ageAutoQueuedForTest(31);
            window.releaseHeldForTest();
            counts("riasztásnál nincs feldolgozás");
            window.clearRequestAlertForTest();
            window.releaseHeldForTest();
            counts("riasztás törölve");
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_MIXIN_TEST")) {
        // Fejlesztéshez: Mix in pont. A: outro 3000 ms; B: mix in 1000 ms (a kezdőpont 0) → B 2000 ms-nál indul, A 3000 ms-tól halkul.
        const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        QVector<int> ids;
        int n = 0;
        for (const QString &f : parser.positionalArguments()) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = cat;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QStringLiteral("T%1").arg(n++);
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        const qint64 mixIn = qEnvironmentVariable("ETER_MIXIN_TEST").toLongLong() > 1 ? qEnvironmentVariable("ETER_MIXIN_TEST").toLongLong() : 1000;
        if (ids.size() >= 2) {
            db.setItemMarkers(ids[0], 0, 0, 3000);
            db.setItemEnds(ids[1], 0, qEnvironmentVariable("ETER_MIXIN_TEST") == "0" ? 0 : mixIn);
        }
        db.notifyItemsChanged();
        window.setModeKind(2);
        if (qEnvironmentVariableIsSet("ETER_MIXIN_MANUALMIX")) window.setAutoMix(false);
        window.appendItems(ids);
        QTimer::singleShot(800, &window, [&window] {
            window.next();
            auto *t = new QTimer(&window);
            auto *tick = new int(0);
            QObject::connect(t, &QTimer::timeout, &window, [&window, t, tick] {
                std::printf("%4d ms  A: %-22s B: %s\n", *tick * 250, qPrintable(window.playerStatusForTest(0)), qPrintable(window.playerStatusForTest(1)));
                if (++*tick > 20) QApplication::exit(0);
            });
            t->start(250);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_OUTPROC_TEST")) {
        // Fejlesztéshez: kiegyenlítés a kimeneten (ETER_OUTPROC_TEST = a fokozat 0..3). A fájlok lejátszása közben
        // másodpercenként kiírja a kimenet mért hangosságát és az AGC erősítését; a hangszál idejét is méri a hívásból.
        const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        QVector<int> ids;
        int n = 0;
        for (const QString &f : parser.positionalArguments()) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = cat;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QStringLiteral("T%1").arg(n++);
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        window.setModeKind(2);
        window.appendItems(ids);
        window.setOutputPreset(window.outputDeviceOf(eter::Engine::Player1), qEnvironmentVariableIntValue("ETER_OUTPROC_TEST"));
        QTimer::singleShot(800, &window, [&window] {
            window.next();
            auto *t = new QTimer(&window);
            auto *tick = new int(0);
            QObject::connect(t, &QTimer::timeout, &window, [&window, t, tick] {
                const auto m = window.engine()->outputProcMeters(window.outputDeviceOf(eter::Engine::Player1).toStdString());
                std::printf("%d s: aktív=%d  %.1f LUFS  AGC %.1f dB  limiter %.1f dB  csúcs %.1f dB\n", *tick, m.active, m.lufs, m.gainDb, m.limGrDb, m.peakDb);
                std::fflush(stdout);
                if (++*tick > 6) QApplication::exit(0);
            });
            t->start(1000);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_NAV_TEST")) {
        // Fejlesztéshez: billentyűzetes navigáció – a panelváltó műveletek és a körbejárás sorrendje.
        QTimer::singleShot(1500, &window, [&window] {
            window.show();
            window.activateWindow();
            auto step = [&window](const char *id) {
                window.runControlForTest(QString::fromLatin1(id));
                QApplication::processEvents();
                std::printf("%-16s → fókusz: %s\n", id, qPrintable(window.focusNameForTest()));
            };
            step("focus_playlist");
            step("focus_next_pane");
            step("focus_next_pane");
            step("focus_next_pane");
            step("focus_prev_pane");
            step("focus_search");
            step("view_played");
            step("focus_next_pane");
            step("view_cart");
            step("view_library");
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_WEIGHT_TEST")) {
        // Fejlesztéshez: súlyozott kategóriaválasztás és beszórás. ETER_WEIGHT_TEST=1: 40/20/20/20 arány; =2: ugyanez + 15%
        // beszórás; =3: a beszórás időablaka a mai napon kívül esik (nem érvényes); =4: egy kategória üres (újraosztás).
        const int mode = qEnvironmentVariable("ETER_WEIGHT_TEST").toInt();
        QMap<int, QString> names;
        QVector<int> cats;
        for (const char *n : {"Holland", "Polka", "Country", "Oldies", "Karacsonyi"}) {
            const int c = db.addCategory(QString::fromLatin1(n), "music", "#5cb0ff");
            cats << c;
            names[c] = QString::fromLatin1(n);
            if (mode == 4 && QString::fromLatin1(n) == QLatin1String("Polka")) continue;      // üres kategória
            for (int i = 0; i < 80; ++i) {
                Item it;
                it.categoryId = c;
                it.path = QStringLiteral("/tmp/none/%1_%2.mp3").arg(n).arg(i);
                it.title = QStringLiteral("%1 %2").arg(QString::fromLatin1(n)).arg(i);
                it.artist = QStringLiteral("A%1_%2").arg(c).arg(i);
                it.durationMs = 180000;
                db.addItem(it);
            }
        }
        db.notifyItemsChanged();
        const int clock = db.addClock(QStringLiteral("W"), "#5cb0ff");
        ClockSlot m;
        m.clockId = clock;
        m.type = "category";
        m.categoryId = cats[0];
        m.count = 20;
        m.weights = {{cats[0], 40}, {cats[1], 20}, {cats[2], 20}, {cats[3], 20}};
        if (mode == 0) m.weights.clear();
        db.addSlot(m);
        if (mode >= 2) {
            ClockInject r;
            r.categoryId = cats[4];
            r.percent = 15;
            const QDate d = eter::now().date().addDays(1);
            if (mode == 3) { r.fromMd = d.addDays(10).toString("MM-dd"); r.toMd = d.addDays(20).toString("MM-dd"); }
            else { r.fromMd = d.addDays(-3).toString("MM-dd"); r.toMd = d.addDays(3).toString("MM-dd"); }
            db.setClockInjects(clock, {r});
        }
        for (int d = 0; d < 7; ++d)
            for (int h = 0; h < 24; ++h) db.setGrid(d, h, clock);
        db.setSetting("artist_separation_min", "0");
        db.setSetting("title_separation_min", "0");
        QTimer::singleShot(300, &window, [&db, names, cats, clock] {
            Scheduler sch(&db);
            const QDateTime from(eter::now().date().addDays(1), QTime(0, 0));
            sch.generate(from, 24, true);
            QMap<int, int> count;
            int total = 0;
            for (const Entry &e : db.pendingEntries()) { ++count[e.item.categoryId]; ++total; }
            std::printf("összesen %d elem; óraséma-szabályok: %d\n", total, int(db.clockInjects(clock).size()));
            for (int c : cats)
                std::printf("  %-11s %4d  %5.1f%%\n", qPrintable(names[c]), count[c], total ? 100.0 * count[c] / total : 0.0);
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_WEIGHTUI_SHOT")) {
        // Fejlesztéshez: az Arányok és a Beszórás ablak képe (a megadott előtaggal: <előtag>_weights.png, <előtag>_inject.png).
        const QString prefix = qEnvironmentVariable("ETER_WEIGHTUI_SHOT");
        QVector<int> cats;
        for (const char *n : {"Holland", "Polka", "Country", "Oldies", "Karácsonyi"}) cats << db.addCategory(QString::fromLatin1(n), "music", "#5cb0ff");
        const int clock = db.addClock(QStringLiteral("W"), "#5cb0ff");
        ClockInject r1, r2;
        r1.categoryId = cats[4]; r1.percent = 15; r1.fromMd = "12-01"; r1.toMd = "12-26";
        r2.categoryId = cats[1]; r2.percent = 5;
        db.setClockInjects(clock, {r1, r2});
        QTimer::singleShot(600, &window, [&window, &db, cats, clock, prefix] {
            QTimer::singleShot(500, &window, [prefix] {
                if (QWidget *w = QApplication::activeModalWidget()) { w->grab().save(prefix + "_weights.png"); w->close(); }
            });
            QVector<QPair<int, int>> w{{cats[0], 40}, {cats[1], 20}, {cats[2], 20}, {cats[3], 20}};
            int primary = cats[0];
            editSlotWeights(&window, &db, w, primary);
            QTimer::singleShot(500, &window, [prefix] {
                if (QWidget *w = QApplication::activeModalWidget()) { w->grab().save(prefix + "_inject.png"); w->close(); }
            });
            std::printf("szabályok az adatbázisban: %d\n", int(db.clockInjects(clock).size())); std::fflush(stdout);
            editClockInjects(&window, &db, clock);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_LOADTO_TEST")) {
        // Fejlesztéshez: „Betöltés a lejátszóba” és a Kiadás gomb (manuális módban).
        const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        QVector<int> ids;
        int n = 0;
        for (const QString &f : parser.positionalArguments()) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = cat;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QStringLiteral("T%1").arg(n++);
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        window.setModeKind(0);
        window.appendItems(ids);
        auto waitLoop = [](int ms) { QEventLoop l; QTimer::singleShot(ms, &l, &QEventLoop::quit); l.exec(); };
        auto dump = [&window](const char *what) {
            std::printf("%s:", what);
            for (int i = 0; i < window.rowCountForTest(); ++i)
                std::printf(" [%s p%d s%d]", qPrintable(window.rowTitleForTest(i)), window.rowPlayerForTest(i), window.rowStateForTest(i));
            std::printf("  betöltve: A%d B%d C%d\n", window.playerLoadedForTest(0), window.playerLoadedForTest(1), window.playerLoadedForTest(2));
        };
        QTimer::singleShot(800, &window, [&window, dump, waitLoop] {
            dump("kezdet");
            window.next();
            QApplication::processEvents();
            waitLoop(600);
            dump("A indult");
            window.stopPlayerForTest(0);   // a régi fader-lehúzás: csak megáll
            waitLoop(200);
            dump("A megállítva");
            window.ejectClickForTest(0);
            dump("A kiadás");
            window.loadRowIntoForTest(4, 0);
            dump("sor4 → A");
            window.loadRowIntoForTest(4, 1);
            dump("sor4 → B");
            window.loadRowIntoForTest(3, 0);
            dump("sor3 → A");
            window.ejectClickForTest(1);
            dump("B kiadás");
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_PLAYMAP_TEST")) {
        // Fejlesztéshez: elemfajta → lejátszó hozzárendelés és a lejátszott elemek automatikus eltűnése (a fájlok: 5 mp-es wavok).
        const int mcat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int jcat = db.addCategory(QStringLiteral("Jingle"), "jingle", "#f5a524");
        QVector<int> ids;
        int n = 0;
        for (const QString &f : parser.positionalArguments()) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            const bool jingle = (n % 2) == 1;
            it.categoryId = jingle ? jcat : mcat;
            it.kind = jingle ? QStringLiteral("jingle") : QStringLiteral("music");
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QStringLiteral("%1-%2").arg(jingle ? "J" : "M").arg(n++);
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        db.setSetting("player_map", "1");
        db.setSetting("player_map_music", "1");
        db.setSetting("player_map_jingle", "0");
        if (qEnvironmentVariableIsSet("ETER_PLAYMAP_REMOVE")) {
            db.setSetting("remove_played", "1");
            db.setSetting("keep_played", "0");
        }
        window.reloadMixSettings();
        window.appendItems(ids);
        QTimer::singleShot(500, &window, [&window] {
            for (int i = 0; i < window.rowCountForTest(); ++i)
                std::printf("sor %d: lejátszó %d, állapot %d\n", i, window.rowPlayerForTest(i), window.rowStateForTest(i));
        });
        window.setMode(MainWindow::Auto);
        QTimer::singleShot(9000, &window, [&window] {
            std::printf("9 mp után: %d sor\n", window.rowCountForTest());
            for (int i = 0; i < window.rowCountForTest(); ++i)
                std::printf("sor %d: lejátszó %d, állapot %d\n", i, window.rowPlayerForTest(i), window.rowStateForTest(i));
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_ADS_TEST")) {
        // Fejlesztéshez: reklám-ütemező. Két kampány (az egyik minden órában 2, a másik 1 adással), blokkhelyek :10 és
        // :40-kor (holnap 9 órakor saját: :20), generálás holnap 8–10 órára, a blokkok és a teljesülés kiírása; képek.
        const QString dir = qEnvironmentVariable("ETER_ADS_TEST");
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int adCat = db.addCategory(QStringLiteral("Reklám"), "ad", "#f5a524");
        const int jCat = db.addCategory(QStringLiteral("Jingle"), "jingle", "#c9a7ff");
        auto add = [&](const QString &f, int cat, const QString &kind, const QString &title, qint64 ms) {
            Item it;
            it.categoryId = cat;
            it.kind = kind;
            it.path = f;
            it.title = title;
            it.durationMs = ms;
            return db.addItem(it);
        };
        const QStringList files = parser.positionalArguments();
        int n = 0;
        for (int i = 0; i < 40; ++i) add(QStringLiteral("/tmp/eter-ads-song%1.wav").arg(i), music, "music", QStringLiteral("Dal %1").arg(i + 1), 180000 + i * 3000);
        const int s1 = add(QStringLiteral("/tmp/eter-ad1.wav"), adCat, "ad", QStringLiteral("Téli vásár – A"), 30000);
        const int s2 = add(QStringLiteral("/tmp/eter-ad2.wav"), adCat, "ad", QStringLiteral("Téli vásár – B"), 30000);
        const int s3 = add(QStringLiteral("/tmp/eter-ad3.wav"), adCat, "ad", QStringLiteral("Autószalon"), 25000);
        const int intro = add(QStringLiteral("/tmp/eter-adin.wav"), jCat, "jingle", QStringLiteral("Reklám – intró"), 4000);
        Q_UNUSED(n);
        AdSettings as = AdSettings::load(&db);
        as.introItem = qEnvironmentVariableIsSet("ETER_ADS_USER") ? 0 : intro;
        as.hardFixed = qEnvironmentVariableIsSet("ETER_ADS_USER");
        as.save(&db);
        AdCampaign a;
        a.name = QStringLiteral("Téli vásár");
        a.client = QStringLiteral("Plaza");
        a.startDate = QDate::currentDate();
        a.endDate = QDate::currentDate().addDays(10);
        a.minGapMin = 20;
        a.grid = QByteArray(168, '2');
        a.spots = {s1, s2};
        if (qEnvironmentVariableIsSet("ETER_ADS_SECTOR")) a.sector = QStringLiteral("Bank");
        const int ca = db.saveAdCampaign(a);
        AdCampaign b = a;
        b.name = QStringLiteral("Autószalon");
        b.client = QStringLiteral("Kovács Autó");
        b.color = QStringLiteral("#5cb0ff");
        b.position = 1;
        b.grid = QByteArray(168, qEnvironmentVariableIsSet("ETER_ADS_USER") ? '2' : '1');
        b.spots = {s3};
        if (qEnvironmentVariableIsSet("ETER_ADS_SECTOR")) b.sector = QStringLiteral(" bank");
        const int cb = db.saveAdCampaign(b);
        if (qEnvironmentVariableIsSet("ETER_ADS_EMPTY")) {
            a.id = ca;
            a.grid = QByteArray(168, '0');
            db.saveAdCampaign(a);
            b.id = cb;
            b.grid = QByteArray(168, '0');
            db.saveAdCampaign(b);
        }
        const bool many = qEnvironmentVariableIsSet("ETER_ADS_MANY");
        if (many) {
            for (int k = 0; k < 12; ++k) {
                AdCampaign m = a;
                m.name = QStringLiteral("K%1").arg(k + 1);
                m.client = QStringLiteral("Ügyfél %1").arg(k + 1);
                m.grid = QByteArray(168, '1');
                m.spots = {k % 2 ? s1 : s3};
                db.saveAdCampaign(m);
            }
            a.grid = QByteArray(168, '0');
            a.id = ca;
            db.saveAdCampaign(a);
            b.grid = QByteArray(168, '0');
            b.id = cb;
            db.saveAdCampaign(b);
            AdSettings as2 = AdSettings::load(&db);
            as2.maxSpots = 4;
            as2.save(&db);
        }
        {
            QHash<int, QVector<int>> all;
            for (int h = 0; h < 24; ++h) all[h] = qEnvironmentVariableIsSet("ETER_ADS_MANY") ? QVector<int>{15, 30, 45} : qEnvironmentVariableIsSet("ETER_ADS_USER") ? QVector<int>{5, 58} : QVector<int>{10, 40};
            db.setAdPlaces(0, all);
        }
        const QDate tomorrow = QDate::currentDate().addDays(1);
        QHash<int, QVector<int>> own = db.adPlaces(0);
        if (!qEnvironmentVariableIsSet("ETER_ADS_USER")) own[9] = {20};
        db.setAdPlaces(tomorrow.dayOfWeek(), own, true);
        // Egy egyszerű óraséma: zene, kitöltés.
        const int clock = db.addClock(QStringLiteral("Teszt"), "#5cb0ff");
        ClockSlot sl;
        sl.clockId = clock;
        sl.type = QStringLiteral("fill");
        sl.categoryId = music;
        db.addSlot(sl);
        if (qEnvironmentVariableIsSet("ETER_ADS_CLOCKSLOT")) {
            // Reklámblokk elemek az órasémában: 1. blokkhely (a perce szerint), 2. blokkhely visszaidőzítve, 3. nincs.
            ClockSlot ad1;
            ad1.clockId = clock;
            ad1.type = QStringLiteral("ads");
            ad1.count = 1;
            db.addSlot(ad1);
            db.addSlot(sl);
            ClockSlot ad2 = ad1;
            ad2.count = 2;
            ad2.backtime = qEnvironmentVariableIntValue("ETER_ADS_CLOCKSLOT") != 2;
            ad2.trans.fixedMode = QStringLiteral("soft");
            db.addSlot(ad2);
            ClockSlot ad3 = ad1;
            ad3.count = 3;
            db.addSlot(ad3);
            for (const ClockSlot &x : db.clockSlots(clock)) std::printf("slot %d %s count=%d back=%d mode=%s\n", x.position, qPrintable(x.type), x.count, int(x.backtime), qPrintable(x.trans.fixedMode));
            QTimer::singleShot(150, &window, [&window, dir] {
                SchedulerPage *sp = window.schedulerPage();
                if (!sp) return;
                sp->refreshAll();
                sp->setParent(nullptr);
                sp->setFixedSize(1500, 900);
                sp->show();
                QApplication::processEvents();
                for (QTableWidget *tw : sp->findChildren<QTableWidget *>())
                    if (tw->columnCount() == 7) tw->setCurrentCell(3, 0);
                QApplication::processEvents();
                sp->grab().save(dir + "/sched-ads.png");
            });
        }
        for (int d = 0; d < 7; ++d)
            for (int h = 0; h < 24; ++h) db.setGrid(d, h, clock);
        Scheduler sch(&db);
        QVector<QDateTime> hrs;
        for (int h = 8; h <= 10; ++h) hrs << QDateTime(tomorrow, QTime(h, 0));
        const GenerateResult r = sch.generateHours(hrs, QDateTime::currentDateTime(), true);
        std::printf("órák %d, elemek %d, reklámblokk %d, nem fért el %d\n", r.hours, r.entries, r.adBlocks, r.adUnplaced);
        for (const QDateTime &hr : hrs) {
            const int pl = db.playlistFor(hr.date(), hr.time().hour());
            qint64 t = 0;
            QString line;
            QVector<int> ids;
            QVector<Entry> es;
            for (const Entry &e : db.pendingEntries())
                if (e.playlistId == pl) es << e;
            for (const Entry &e : es) ids << e.id;
            const QHash<int, int> camp = db.adEntryCampaigns(ids);
            QString lastGroup;
            for (const Entry &e : es) {
                if (e.groupId && e.groupName != lastGroup) line += QStringLiteral("\n   [%1 @%2:%3]").arg(e.groupName).arg(t / 60000).arg(t / 1000 % 60, 2, 10, QLatin1Char('0'));
                lastGroup = e.groupId ? e.groupName : QString();
                if (e.groupId) line += QStringLiteral(" %1%2").arg(e.item.title, camp.contains(e.id) ? QStringLiteral("(k%1)").arg(camp.value(e.id)) : QString());
                t += e.item.airMs();
            }
            for (const Entry &e : es)
                if (e.note.contains(QStringLiteral("REKLÁMBLOKK"))) line += QStringLiteral("\n   felirat: ") + e.note.simplified();
            std::printf("%02d óra: %d elem, %d mp összesen%s\n", hr.time().hour(), int(es.size()), int(t / 1000), qPrintable(line));
        }
        // Teljesülés: az első reklámsor adásba kerül.
        {
            const int pl = db.playlistFor(tomorrow, 8);
            for (const Entry &e : db.pendingEntries())
                if (e.playlistId == pl)
                if (db.adEntryCampaigns({e.id}).contains(e.id)) {
                    db.logStart(e.item, e.id, 1, QStringLiteral("auto"));
                    break;
                }
            const QHash<int, int> cnt = db.adPlayedCounts(0, std::numeric_limits<qint64>::max());
            std::printf("lement: Téli vásár %d, Autószalon %d\n", cnt.value(ca), cnt.value(cb));
        }
        window.resize(1500, 1400);
        QTimer::singleShot(400, &window, [&window, dir, &db, tomorrow] {
            // Riportok: ütemezett (a playlistből), majd a sorok archiválása (tisztítás) után ugyanaz.
            {
                AdReportDialog dlg(&db, tomorrow);
                dlg.setForTest(0, 0, true, tomorrow, tomorrow);
                std::printf("ütemezett riport (kampány ideje): %d részletsor\n%s\n", dlg.detailRowsForTest(), qPrintable(dlg.summaryForTest()));
                dlg.setForTest(0, 0, false, tomorrow, tomorrow);
                const int before = dlg.detailRowsForTest();
                dlg.show();
                QApplication::processEvents();
                dlg.grab().save(dir + QStringLiteral("/ads-report.png"));
                {
                    QSqlQuery sq;
                    sq.exec("SELECT status, COUNT(*) FROM playlist_entries WHERE id IN (SELECT entry_id FROM ad_entries) GROUP BY status");
                    while (sq.next()) std::printf("  reklámsorok állapota a tisztítás előtt: %s = %d\n", qPrintable(sq.value(0).toString()), sq.value(1).toInt());
                }
                db.purgeSchedulerEntriesBefore(Scheduler::keyOf(QDateTime(tomorrow.addDays(2), QTime(0, 0))));
                dlg.setForTest(0, 0, false, tomorrow, tomorrow);
                std::printf("ütemezett riport a tisztítás előtt %d, után %d sor (az archívumból); aznapra nincs aktív sor a playlistben: %d\n", before,
                            dlg.detailRowsForTest(), int(db.adBlocksOn(tomorrow).isEmpty()));
                dlg.setForTest(1, 0, false, tomorrow, tomorrow);
                std::printf("adásigazolás (1 nap): %d sor\n", dlg.detailRowsForTest());
                dlg.setForTest(1, 0, true, tomorrow, tomorrow);
                std::printf("adásigazolás (kampány ideje): %d sor\n%s\n", dlg.detailRowsForTest(), qPrintable(dlg.summaryForTest()));
            }
            window.reloadPlaylistForTest();
            QApplication::processEvents();
            window.showPage(7);
            auto *page = window.findChild<AdsPage *>();
            QApplication::processEvents();
            page->reload();
            page->selectCampaignForTest(0);
            QApplication::processEvents();
            window.grab().save(dir + QStringLiteral("/ads-campaigns.png"));
            page->showViewForTest(1);
            QApplication::processEvents();
            window.grab().save(dir + QStringLiteral("/ads-places.png"));
            window.showPage(0);
            QApplication::processEvents();
            window.grab().save(dir + QStringLiteral("/ads-playlist.png"));
            QApplication::exit(0);
        });
    }

    if (qEnvironmentVariableIsSet("ETER_LINE_TEST")) {
        // Fejlesztéshez: vonalbemenet-elem (az alapértelmezett bemenet, 3 mp tervezett hossz), utána egy fájl, automata módban.
        auto QTest_wait = [](int ms) { QElapsedTimer t; t.start(); while (t.elapsed() < ms) QApplication::processEvents(QEventLoop::AllEvents, 10); };
        const int news = db.addCategory(QStringLiteral("Hírek"), "news", "#ff8f85");
        Item line;
        line.categoryId = news;
        line.kind = QStringLiteral("news");
        line.path = QStringLiteral("line:");
        line.title = QStringLiteral("Műhold");
        line.durationMs = 3000;
        QVector<int> ids{db.addItem(line)};
        for (const QString &f : parser.positionalArguments()) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = news;
            it.kind = QStringLiteral("news");
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QFileInfo(f).completeBaseName();
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        window.appendItems(ids);
        if (qEnvironmentVariableIsSet("ETER_LINE_SHOT")) {
            QTimer::singleShot(400, &window, [&window] {
                QTimer::singleShot(700, [] {
                    if (QWidget *w = QApplication::activeModalWidget()) {
                        w->grab().save(qEnvironmentVariable("ETER_LINE_SHOT"));
                        w->close();
                    }
                    QApplication::exit(0);
                });
                window.library()->editLine(0);
            });
            return app.exec();
        }
        QTimer::singleShot(500, &window, [&window, QTest_wait] {
            std::printf("bemenetek: %d\n", int(window.engine()->captureDevices().size()));
            std::printf("A lejátszó: %s, sor: %d\n", qPrintable(window.playerPathForTest(0)), window.rowStateForTest(0));
            std::string err;
            const bool other = window.engine()->openInput("", &err);
            std::printf("más is megnyithatja a bemenetet: %d (%s)\n", int(other), err.c_str());
            window.setModeKind(1);
            const auto &a = window.engine()->source(eter::Engine::Player1);
            const auto &b = window.engine()->source(eter::Engine::Player2);
            for (int i = 0; i < 16; ++i) {
                QTest_wait(500);
                std::printf("%.1f mp: A %s szól %d poz %.2f/%.2f · B szól %d poz %.2f · sorok %d %d\n", (i + 1) * 0.5,
                            a.isLine() ? "vonal" : "-", int(a.playing()), a.position() / 48000.0, a.duration() / 48000.0,
                            int(b.playing()), b.position() / 48000.0, window.rowStateForTest(0), window.rowStateForTest(1));
            }
            QTest_wait(500);
            const bool after = window.engine()->openInput("", &err);
            std::printf("a vonal vége után a bemenet szabad: %d\n", int(after));
            QApplication::exit(0);
        });
    }

    if (qEnvironmentVariableIsSet("ETER_WATCH_TEST")) {
        // Fejlesztéshez: figyelt mappa. <dir>/voz_2026-12-13.wav (rövid), <dir>/long.wav és <dir>/short.wav a cseréhez.
        auto QTest_wait = [](int ms) { QElapsedTimer t; t.start(); while (t.elapsed() < ms) QApplication::processEvents(QEventLoop::AllEvents, 10); };
        const QString dir = QDir(qEnvironmentVariable("ETER_WATCH_TEST")).absolutePath();
        const QString watch = dir + QStringLiteral("/watch");
        const int news = db.addCategory(QStringLiteral("Hírek"), "news", "#ff8f85");
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        auto add = [&](const QString &f, int cat, const QString &kind) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) return 0;
            Item it;
            it.categoryId = cat;
            it.kind = kind;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QFileInfo(f).completeBaseName();
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            return db.addItem(it);
        };
        const int voz = add(watch + QStringLiteral("/voz_2026-12-13.wav"), news, QStringLiteral("news"));
        QVector<int> ids{voz};
        for (const QString &f : parser.positionalArguments()) ids << add(f, music, QStringLiteral("music"));
        // A kézi mix pont a vége előtt 1 mp-cel: a hossz változásával együtt kell mozdulnia.
        {
            QSqlQuery q;
            q.prepare("UPDATE items SET mix_out_ms = duration_ms - 1000 WHERE id = ?");
            q.addBindValue(voz);
            q.exec();
        }
        db.notifyItemsChanged();
        window.appendItems(ids);
        auto old = [](const QString &p) {      // a fájl „régen” készült: nem kell kivárni az íródását
            QFile f(p);
            if (f.open(QIODevice::ReadWrite)) f.setFileTime(QDateTime::currentDateTime().addSecs(-120), QFileDevice::FileModificationTime);
        };
        auto show = [&db, &window, voz](const char *step) {
            const Item it = db.item(voz);
            std::printf("%s: %s, %lld ms, mix pont %lld ms, A lejátszó: %s, sor: %d\n", step, qPrintable(QFileInfo(it.path).fileName()),
                        (long long)it.durationMs, (long long)it.userMixOutMs, qPrintable(QFileInfo(window.playerPathForTest(0)).fileName()),
                        window.rowStateForTest(0));
        };
        QTimer::singleShot(500, &window, [&window, QTest_wait, dir, watch, old, show] {
            QSettings().setValue(QStringLiteral("watch/folders"), QStringList{watch});
            window.reloadWatchedFolders();
            QTest_wait(1500);
            show("kezdetben");
            // 1) ugyanaz a fájlnév, hosszabb tartalom
            QFile::remove(watch + QStringLiteral("/voz_2026-12-13.wav"));
            QFile::copy(dir + QStringLiteral("/long.wav"), watch + QStringLiteral("/voz_2026-12-13.wav"));
            old(watch + QStringLiteral("/voz_2026-12-13.wav"));
            window.scanWatchedFoldersNow();
            QTest_wait(2500);
            show("tartalomcsere után");
            // 2) a még íródó fájl (friss módosítási idő) várjon
            QFile::remove(watch + QStringLiteral("/voz_2026-12-13.wav"));
            QFile::copy(dir + QStringLiteral("/short.wav"), watch + QStringLiteral("/voz_2026-12-14.wav"));
            QFile f(watch + QStringLiteral("/voz_2026-12-14.wav"));
            if (f.open(QIODevice::ReadWrite)) f.setFileTime(QDateTime::currentDateTime(), QFileDevice::FileModificationTime);
            f.close();
            QFile::copy(dir + QStringLiteral("/long.wav"), watch + QStringLiteral("/hirek_2026-12-14.wav"));   // más név: nem párosul
            old(watch + QStringLiteral("/hirek_2026-12-14.wav"));
            window.scanWatchedFoldersNow();
            QTest_wait(2500);
            show("új nevű, még íródó fájl");
            // 3) a fájl elkészült
            old(watch + QStringLiteral("/voz_2026-12-14.wav"));
            window.scanWatchedFoldersNow();
            QTest_wait(2500);
            show("új nevű fájl kész");
            QApplication::exit(0);
        });
    }

    if (qEnvironmentVariableIsSet("ETER_OUTRO_TEST")) {
        // Fejlesztéshez: egy jingle saját outro jelölővel (2 mp), utána egy szám: mikor indul valójában a következő?
        // A fájlok: jingle, szám, szám. ETER_OUTRO_KIND=music: az első elem is zene.
        const int mus = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int jin = db.addCategory(QStringLiteral("Jingle"), "jingle", "#c9a7ff");
        QVector<int> ids;
        int n = 0;
        for (const QString &f : parser.positionalArguments()) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            const bool first = n++ == 0;
            const bool asMusic = qEnvironmentVariable("ETER_OUTRO_KIND") == QLatin1String("music");
            it.categoryId = first && !asMusic ? jin : mus;
            it.kind = first && !asMusic ? QStringLiteral("jingle") : QStringLiteral("music");
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QFileInfo(f).completeBaseName();
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            const int id = db.addItem(it);
            if (first) db.setItemMarkers(id, 0, 0, 2000);
            ids << id;
        }
        db.notifyItemsChanged();
        window.appendItems(ids);
        window.setModeKind(1);
        auto *clock = new QElapsedTimer;
        auto *poll = new QTimer(&window);
        auto *started = new qint64(-1);
        poll->setInterval(40);
        QObject::connect(poll, &QTimer::timeout, &window, [&window, clock, started] {
            const bool p1 = window.engine()->source(eter::Engine::Player1).playing();
            const bool p2 = window.engine()->source(eter::Engine::Player2).playing();
            if (p2 && *started < 0) {
                *started = clock->elapsed();
                std::printf("a második elem indulása az első indulásától: %lld ms (az első pozíciója: %lld ms)\n", (long long)*started,
                            (long long)(window.engine()->source(eter::Engine::Player1).position() * 1000 / eter::kRate));
            }
            (void)p1;
        });
        QTimer::singleShot(600, &window, [&window, clock, poll] {
            clock->start();
            poll->start();
            window.next();
        });
        QTimer::singleShot(9000, &window, [started] {
            if (*started < 0) std::printf("a második elem nem indult\n");
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_STOPAFTER_TEST")) {
        auto QTest_wait = [](int ms) { QElapsedTimer t; t.start(); while (t.elapsed() < ms) QApplication::processEvents(QEventLoop::AllEvents, 10); };
        // Fejlesztéshez: „Megállás ez után” (stop jel a playlist sorain) automata módban, a crossfade jel, képek.
        const QString dir = qEnvironmentVariable("ETER_STOPAFTER_TEST");
        const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        QVector<int> ids;
        for (const QString &f : parser.positionalArguments()) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = cat;
            it.kind = QStringLiteral("music");
        it.artist = QStringLiteral("Teszt");
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QFileInfo(f).completeBaseName();
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        window.resize(1800, 900);
        window.appendItems(ids);
        window.setModeKind(1);
        auto playing = [&window] {
            int n = 0;
            for (auto ch : {eter::Engine::Player1, eter::Engine::Player2, eter::Engine::Player3})
                if (window.engine()->source(ch).playing()) ++n;
            return n;
        };
        QTimer::singleShot(600, &window, [&window, dir, QTest_wait] {
            if (qEnvironmentVariableIsSet("ETER_SWITCH_SCHEME")) {    // élő sémaváltás (a kódban rajzolt ikonok is váltanak?)
                const theme::Scheme sc = theme::scheme(qEnvironmentVariable("ETER_SWITCH_SCHEME"));
                theme::setCurrentColors(sc.colors, sc.id);
                QApplication::processEvents();
            }
            const int r0 = window.rowIdForTest(0), r1 = window.rowIdForTest(1);
            window.toggleStopAfterForTest(r0);
            std::printf("stop jel az első soron: %d, a másodikon: %d\n", window.stopAfterForTest(r0), window.stopAfterForTest(r1));
            // valódi kattintás a második sor stop jelére, majd a crossfade jelére
            QTableWidget *tw = nullptr;
            for (QWidget *w : window.findChildren<QWidget *>())
                if (qstrcmp(w->metaObject()->className(), "PlaylistTable") == 0) tw = static_cast<QTableWidget *>(w);
            auto click = [tw, QTest_wait](int vrow, int fromRight) {
                QWidget *vp = tw->viewport();
                const QPoint pt(vp->width() - fromRight, tw->rowViewportPosition(vrow) + tw->rowHeight(vrow) / 2);
                QCursor::setPos(vp->mapToGlobal(pt));
                QMouseEvent pr(QEvent::MouseButtonPress, pt, vp->mapToGlobal(pt), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(vp, &pr);
                QMouseEvent rl(QEvent::MouseButtonRelease, pt, vp->mapToGlobal(pt), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(vp, &rl);
                QApplication::processEvents();
                QTest_wait(50);
            };
            int v1 = -1, seen = 0;
            for (int v = 0; v < tw->rowCount(); ++v)
                if (tw->rowHeight(v) >= 40 && ++seen == 2) { v1 = v; break; }
            click(v1, 47);
            std::printf("kattintás a (megszűnt) stop gombra nem kapcsol: %d\n", !window.stopAfterForTest(r1));
            click(v1, 47);
            std::printf("második kattintás sem kapcsol: %d\n", !window.stopAfterForTest(r1));
            click(v1, 17);
            std::printf("kattintás a crossfade jelre: mini mix nyitva: %d\n", window.miniOpen());
            window.toggleMiniForTest(r1);
            QApplication::processEvents();
            window.toggleMiniForTest(r1);
            QApplication::processEvents();
            auto tableShot = [&window](const QString &path) {
                for (QWidget *w : window.findChildren<QWidget *>())
                    if (qstrcmp(w->metaObject()->className(), "PlaylistTable") == 0 && w->isVisible()) w->grab().save(path);
            };
            window.grab().save(dir + "/stop-normal.png");
            tableShot(dir + "/table-normal.png");
            window.toggleMiniForTest(r1);
            for (int v : {1, 2}) {
                window.setPlaylistViewForTest(v);
                QApplication::processEvents();
                window.grab().save(dir + QStringLiteral("/stop-view%1.png").arg(v));
                tableShot(dir + QStringLiteral("/table-view%1.png").arg(v));
            }
            window.setPlaylistViewForTest(0);
            window.next();
        });
        // az első 5 mp-es elem véget ér (~5,6 mp), az őrszem 4 mp után indítana: 12 mp-nél sem szólhat semmi
        QTimer::singleShot(12500, &window, [&window, playing] {
            std::printf("az első elem után megállt: %d (szóló lejátszók: %d)\n", playing() == 0, playing());
            std::printf("a jel elfogyott (egyszeri): %d\n", !window.stopAfterForTest(window.rowIdForTest(0)));
            window.next();
        });
        QTimer::singleShot(14000, &window, [&window, playing, dir] {
            std::printf("Következő után szól: %d\n", playing() > 0);
            window.grab().save(dir + "/playing.png");
        });
        // a második elem után (jel nélkül) magától megy tovább a harmadikra
        QTimer::singleShot(20500, &window, [&window, playing] {
            std::printf("a második után magától tovább: %d\n%s\n", playing() > 0, qPrintable(window.rowSummaryForTest().join(QLatin1Char(' '))));
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_SHORTCUT_TEST")) {
        // Fejlesztéshez: testreszabható gyorsbillentyűk. Valódi (ablakrendszeri) billentyűleütésekkel ellenőriz.
        QTimer::singleShot(700, &window, [&window] {
            Shortcuts &sc = Shortcuts::instance();
            int bad = 0;
            for (const Shortcuts::Def &d : Shortcuts::defs())
                if (!sc.conflict(d.id, sc.key(d.id)).isEmpty()) {
                    ++bad;
                    std::printf("  alap ütközés: %s / %s\n", qPrintable(d.id), qPrintable(sc.conflict(d.id, sc.key(d.id))));
                }
            std::printf("alapértékek ütközés nélkül: %d (%d művelet)\n", bad == 0, int(Shortcuts::defs().size()));
            std::printf("ütközés Ctrl+K a Előhallgatásra: %s\n", qPrintable(sc.conflict(QStringLiteral("pfl"), QStringLiteral("Ctrl+K"))));
            auto counter = [&window](const QString &text) {
                auto n = std::make_shared<int>(0);
                for (QAction *a : window.findChildren<QAction *>())
                    if (a->text().section(QLatin1Char('\t'), 0, 0) == text) QObject::connect(a, &QAction::triggered, &window, [n] { ++*n; });
                return n;
            };
            // Mint a QTest: előbb a gyorsbillentyűk (ShortcutOverride + a Qt billentyűtérképe), aztán a fókuszban lévő elem.
            auto press = [&window](int key, Qt::KeyboardModifiers mods = Qt::NoModifier) {
                QWidget *target = QApplication::focusWidget() ? QApplication::focusWidget() : &window;
                const QString text = (key >= Qt::Key_Space && key < 0x7f && !(mods & Qt::ControlModifier)) ? QString(QChar(key)) : QString();
                if (!qt_sendShortcutOverrideEvent(target, 0, key, mods, text, false, 1)) {
                    QKeyEvent ev(QEvent::KeyPress, key, mods, text);
                    QApplication::sendEvent(target, &ev);
                }
                QKeyEvent rel(QEvent::KeyRelease, key, mods, text);
                QApplication::sendEvent(target, &rel);
                QApplication::processEvents();
            };
            window.activateWindow();
            window.setFocus();
            QApplication::processEvents();
            auto pfl = counter(TR("Előhallgatás indítása / leállítása"));
            press(Qt::Key_P, Qt::ControlModifier);
            std::printf("Ctrl+P (alap) → Előhallgatás: %d\n", *pfl);
            sc.setKey(QStringLiteral("pfl"), QStringLiteral("F2"));
            press(Qt::Key_P, Qt::ControlModifier);
            press(Qt::Key_F2);
            std::printf("F2-re állítva: Ctrl+P már nem, F2 igen: %d\n", *pfl == 2);
            window.setCleanUi(true);
            QApplication::processEvents();
            press(Qt::Key_F2);
            std::printf("letisztult nézetben (rejtett menüsor) is működik: %d\n", *pfl == 3);
            window.setCleanUi(false);
            auto next = counter(TR("Következő"));
            sc.setKey(QStringLiteral("next"), QStringLiteral("F12"));
            press(Qt::Key_F12);
            std::printf("Következő F12-re állítva: %d\n", *next == 1);
            auto cart1 = counter(TR("%1. gomb (a látható falon)").arg(1));
            press(Qt::Key_1);
            std::printf("„1” → cartwall 1. gomb: %d\n", *cart1 == 1);
            if (auto *search = window.findChild<QLineEdit *>(QStringLiteral("librarySearch"))) {
                search->setFocus();
                QApplication::processEvents();
                press(Qt::Key_1);
                std::printf("szövegmezőben az „1” gépelés marad: %d (mező: „%s”)\n", *cart1 == 1, qPrintable(search->text()));
            }
            const QString file = QDir::tempPath() + QStringLiteral("/eter-sc-test.json");
            QString err;
            sc.exportTo(file, &err);
            sc.resetAll();
            std::printf("alaphelyzet után Előhallgatás: %s\n", qPrintable(sc.key(QStringLiteral("pfl"))));
            sc.importFrom(file, &err);
            std::printf("import után Előhallgatás: %s, Következő: %s\n", qPrintable(sc.key(QStringLiteral("pfl"))),
                        qPrintable(sc.key(QStringLiteral("next"))));
            sc.setKey(QStringLiteral("presenter_exit"), QString());
            std::printf("a műsorvezetői kijárat nem törölhető: %s\n", qPrintable(sc.key(QStringLiteral("presenter_exit"))));
            sc.resetAll();
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_ITEMSHARE_TEST")) {
        // Fejlesztéshez: a hangtár egy példányban marad a memóriában lejátszás (markPlayed) után is.
        const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        int first = 0;
        for (int k = 0; k < 50; ++k) {
            Item it;
            it.categoryId = cat;
            it.path = QStringLiteral("/x/s%1.mp3").arg(k);
            it.title = QStringLiteral("Dal %1").arg(k);
            it.durationMs = 1000;
            const int id = db.addItem(it);
            if (!first) first = id;
        }
        LibraryModel model(&db);
        const void *before = model.allItems().constData();
        const void *cache = db.items().constData();
        std::printf("közös a gyorsítótárral: %d\n", before == cache);
        db.setItemLastPlayed(first, 1000);
        model.markPlayed(first, 1000);
        std::printf("markPlayed után ugyanaz a példány (nincs másolat): %d\n", model.allItems().constData() == before);
        // A beépített szűrők száma egy menetben ugyanaz, mint kulcsonként.
        {
            const QHash<QString, int> all = model.smartCounts();
            int bad = 0;
            for (const QString &k : LibraryModel::smartKeys())
                if (!k.isEmpty() && k != QLatin1String("dup") && all.value(k, -1) != model.smartCount(k)) {
                    ++bad;
                    std::printf("  eltér: %s %d / %d\n", qPrintable(k), all.value(k, -1), model.smartCount(k));
                }
            std::printf("szűrőszámok egyeznek: %d\n", bad == 0);
        }
        // Rendezés az Utoljára szólt oszlop szerint: lejátszás után a sor a helyére kerül, a kijelölés vele megy.
        model.sort(4, Qt::AscendingOrder);
        const int target = model.itemAt(0)->id;
        QPersistentModelIndex sel(model.index(0, 0));
        model.markPlayed(target, 2000000000);
        std::printf("lejátszott elem a lista végén: %d, a kijelölés követte: %d\n",
                    model.itemAt(model.rowCount() - 1)->id == target, sel.isValid() && model.itemAt(sel.row())->id == target);
        // Cartwall: a rácsból kilógó gomb nem látszik (műsorvezetői gyorsgombok is ezt használják).
        {
            QVector<Cart> bySlot(CartwallPanel::kSlots);
            for (int k = 0; k < 6; ++k) bySlot[k].slot = k;
            const auto pl = CartwallPanel::placement(bySlot, 2, 2);
            int shown = 0;
            for (int k = 0; k < 6; ++k) shown += pl[k].placed ? 1 : 0;
            std::printf("2×2 rácsban látható a 6 gombból: %d\n", shown);
        }
        return 0;
    }
    if (qEnvironmentVariableIsSet("ETER_LIBTREE_TEST")) {
        // Fejlesztéshez: a hangtár kategóriafája. ETER_LIBTREE_TEST = a képek mappája. Szűrés típusra és kategóriára,
        // ráhúzás további kategóriaként és áthelyezésként, keskeny panel (a fa lenyíló gomb mögé kerül).
        const int pop = db.addCategory(QStringLiteral("Pop"), "music", "#5cb0ff");
        const int rock = db.addCategory(QStringLiteral("Rock"), "music", "#7aa7ff");
        const int unnepi = db.addCategory(QStringLiteral("Ünnepi"), "music", "#f5a524");
        const int ids = db.addCategory(QStringLiteral("Állomás ID"), "jingle", "#a371f7");
        db.addCategory(QStringLiteral("Hírek"), "news", "#45d483");
        QVector<int> items;
        const char *titles[] = {"A nyár dala", "Ébredés", "Fényben", "Hazafelé", "Ide süt a nap", "Késő este", "Lépések", "Messze"};
        for (int k = 0; k < 8; ++k) {
            Item it;
            it.categoryId = k < 5 ? pop : rock;
            it.path = QStringLiteral("/x/dal%1.mp3").arg(k);
            it.title = QString::fromUtf8(titles[k]);
            it.artist = QStringLiteral("Előadó %1").arg(k % 3 + 1);
            it.durationMs = 200000 + k * 7000;
            items << db.addItem(it);
        }
        for (int k = 0; k < 2; ++k) {
            Item it;
            it.categoryId = ids;
            it.path = QStringLiteral("/x/id%1.mp3").arg(k);
            it.title = QStringLiteral("ID %1").arg(k + 1);
            it.durationMs = 6000;
            items << db.addItem(it);
        }
        db.addItemsToCategory({items[7]}, unnepi);
        QTimer::singleShot(600, &window, [&window, items, pop, rock, unnepi] {
            const QString dir = qEnvironmentVariable("ETER_LIBTREE_TEST");
            LibraryPanel *lib = window.library();
            QTreeWidget *tree = lib->treeWidget();
            auto rows = [lib] { return lib->findChild<QTableView *>()->model()->rowCount(); };
            auto treeText = [tree] {
                QStringList out;
                for (QTreeWidgetItemIterator it(tree); *it; ++it)
                    out << QStringLiteral("%1%2 [%3]").arg((*it)->parent() ? QStringLiteral("  ") : QString(), (*it)->text(0), (*it)->text(1));
                return out.join(QLatin1String(" | "));
            };
            window.resize(1400, 860);
            QApplication::processEvents();
            QTimer::singleShot(300, &window, [&window, lib, tree, rows, treeText, items, pop, rock, unnepi, dir] {
                std::printf("fa: %s\n", qPrintable(treeText()));
                std::printf("minden: %d sor\n", rows());
                lib->selectCategoryNode(0, QStringLiteral("music"));
                std::printf("Zene típus: %d sor, kijelölve: %s\n", rows(), qPrintable(tree->currentItem() ? tree->currentItem()->text(0) : QString("-")));
                lib->selectCategoryNode(unnepi);
                std::printf("Ünnepi: %d sor\n", rows());
                lib->dropForTest({items[0], items[1]}, unnepi, false);
                QApplication::processEvents();
                std::printf("ráhúzás (további): Ünnepi %d sor; Dal0 fő=%s\n", rows(), window.database()->item(items[0]).categoryId == pop ? "Pop" : "más");
                lib->dropForTest({items[2]}, rock, true);
                QApplication::processEvents();
                QTimer::singleShot(400, &window, [&window, lib, tree, rows, treeText, items, rock, dir] {
                    std::printf("áthelyezés után Dal2 fő=%s\n", window.database()->item(items[2]).categoryId == rock ? "Rock" : "más");
                    std::printf("fa: %s\n", qPrintable(treeText()));
                    window.grab().save(dir + "/libtree-wide.png");
                    lib->grab().save(dir + "/libtree-panel.png");
                    lib->selectCategoryNode(0);
                    std::printf("minden újra: %d sor\n", rows());
                    auto *crumb = lib->findChild<QToolButton *>("libraryCrumb");
                    std::printf("széles: fa látszik=%d, gomb=%d\n", tree->isVisible(), crumb->isVisible());
                    lib->setMinimumWidth(0);
                    lib->setMaximumWidth(460);
                    QApplication::processEvents();
                    QTimer::singleShot(300, &window, [&window, lib, tree, crumb, dir] {
                        std::printf("keskeny (%d px): fa látszik=%d, gomb=%d (%s)\n", lib->width(), tree->isVisible(), crumb->isVisible(),
                                    qPrintable(crumb->text()));
                        lib->grab().save(dir + "/libtree-narrow.png");
                        crumb->click();
                        QApplication::processEvents();
                        auto *pop = lib->findChild<QFrame *>("libraryTreePopup");
                        std::printf("lenyíló: %d, a fa benne: %d\n", pop && pop->isVisible(), tree->parentWidget() == pop);
                        if (pop) pop->grab().save(dir + "/libtree-popup.png");
                        if (pop) pop->hide();
                        QApplication::processEvents();
                        std::printf("bezárás után a fa a helyén: %d\n", tree->parentWidget() && tree->parentWidget()->objectName() == "librarySplit");
                        QApplication::exit(0);
                    });
                });
            });
        });
    }
    if (qEnvironmentVariableIsSet("ETER_CARTGRID_TEST")) {
        // Fejlesztéshez: cartwall rácsméret, gombonkénti szín és méret. ETER_CARTGRID_TEST = a képek mappája;
        // a hangfájlok a parancssorban.
        const QStringList fs = parser.positionalArguments();
        CartwallPanel *cw = window.cartwall();
        if (auto *stack = qobject_cast<QStackedWidget *>(cw->parentWidget())) stack->setCurrentWidget(cw);
        for (int i = 0; i < fs.size(); ++i) cw->assignPaths(i, {QFileInfo(fs[i]).absoluteFilePath()});
        const int wall = cw->currentWall();
        QTimer::singleShot(600, &window, [&window, cw, wall] {
            const QString dir = qEnvironmentVariable("ETER_CARTGRID_TEST");
            cw->setCartSpan(0, 2, 2);
            cw->setCartColor(1, QStringLiteral("#e5484d"));
            cw->setCartSpan(2, 2, 1);
            cw->setWallGrid(wall, 4, 3);
            std::printf("4×3: %s\n", qPrintable(cw->debugState()));
            window.resize(1400, 860);
            QApplication::processEvents();
            cw->grab().save(dir + "/grid-4x3.png");
            cw->setWallGrid(wall, 3, 2);
            std::printf("3×2: %s\n", qPrintable(cw->debugState()));
            QApplication::processEvents();
            cw->grab().save(dir + "/grid-3x2.png");
            cw->setWallGrid(wall, 6, 4);
            cw->selectWall(wall);   // újratöltés az adatbázisból
            std::printf("6×4 (újratöltve): %s\n", qPrintable(cw->debugState()));
            QApplication::processEvents();
            cw->grab().save(dir + "/grid-6x4.png");
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_CART_SHOT")) {
        // Fejlesztéshez: képek a cartwallról (lejátszás közben a körbefutó mutató) és a mini mixerről (az adásban lévő
        // lejátszó betűjele). Az első fájl szól a playlistben; a többi a cartwall 1., 2., … gombjára kerül, és 0,6 mp-es
        // eltolással indulnak. ETER_CART_SHOT = a képek mappája.
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const QStringList fs = parser.positionalArguments();
        QVector<int> ids;
        for (const QString &f : fs.mid(0, 1)) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = music;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QFileInfo(f).completeBaseName();
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        window.appendItems(ids);
        CartwallPanel *cw = window.cartwall();
        for (int i = 1; i < fs.size(); ++i) cw->assignPaths(i - 1, {QFileInfo(fs[i]).absoluteFilePath()});
        if (auto *stack = qobject_cast<QStackedWidget *>(cw->parentWidget())) stack->setCurrentWidget(cw);
        QTimer::singleShot(1000, &window, [&window] {
            window.setMode(MainWindow::Auto);
            window.next();
        });
        for (int i = 1; i < fs.size(); ++i)
            QTimer::singleShot(1200 + (i - 1) * 600, &window, [cw, i] { cw->trigger(i - 1); });
        QTimer::singleShot(1200 + (fs.size() - 1) * 600 + 400, &window, [&window, cw] {
            const QString dir = qEnvironmentVariable("ETER_CART_SHOT");
            cw->grab().save(dir + "/cartwall.png");
            window.mixer()->grab().save(dir + "/mixer.png");
            window.grab().save(dir + "/main.png");
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_MIXER_TEST")) {
        // Fejlesztéshez: a mini mixer. Az első fájl szól; a szóló lejátszó csúcsszintje 0 dB, −12 dB és némítva,
        // majd a fő kimenet −6 dB-en; a végén kép a főablakról (ETER_MIXER_TEST = a kép útvonala).
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        QVector<int> ids;
        for (const QString &f : parser.positionalArguments()) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = music;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QFileInfo(f).completeBaseName();
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        window.appendItems(ids);
        ChannelMixer *mx = window.mixer();
        mx->confirmMute = nullptr;   // a tesztben nincs kérdés
        mx->resetAll();
        QTimer::singleShot(1500, &window, [&window] {
            window.setMode(MainWindow::Auto);
            window.next();
        });
        auto steps = std::make_shared<int>(0);
        auto *t = new QTimer(&window);
        QObject::connect(t, &QTimer::timeout, &window, [&window, mx, steps, t] {
            auto &src = window.engine()->source(eter::Engine::Player1);
            float l = 0, r = 0;
            src.takePeaks(l, r);   // (a mixer is ebből olvas; a teszt a saját mintáját nézi)
            static float acc = 0;
            static int n = 0;
            acc = std::max(acc, std::max(l, r));
            if (++n < 30) return;
            const char *what[] = {"0 dB", "A −12 dB", "A némítva", "KI −6 dB"};
            if (*steps < 4)
                std::printf("%-10s csúcs %6.1f dBFS · %s\n", what[*steps], acc > 1e-5f ? 20 * std::log10(acc) : -100.0,
                            qPrintable(mx->debugText()));
            acc = 0;
            n = 0;
            ++*steps;
            if (*steps == 1) mx->setDb(ChannelMixer::A, -12);
            if (*steps == 2) mx->setMuted(ChannelMixer::A, true);
            if (*steps == 3) { mx->setMuted(ChannelMixer::A, false); mx->setDb(ChannelMixer::A, 0); mx->setDb(ChannelMixer::Out, -6); }
            if (*steps == 4) {
                mx->setDb(ChannelMixer::C, -3);
                window.grab().save(qEnvironmentVariable("ETER_MIXER_TEST"));
            }
            if (*steps == 5) {
                t->stop();
                QApplication::exit(0);
            }
            std::fflush(stdout);
        });
        QTimer::singleShot(2600, &window, [t] { t->start(30); });
    }
    if (qEnvironmentVariableIsSet("ETER_WEB_TEST")) {
        // Fejlesztéshez: kapcsolat a WordPress-oldallal (ETER_WEB_URL, ETER_WEB_KEY). A fájlok zenék az „Előadó N”
        // előadóval; az első négy az ütemező soraként a playlistben, és szól. 5 mp-enként az állapot; a végén
        // (ETER_WEB_SECS) a kérések táblája, és kép a főablakról és a Kérések ablakról (ETER_WEB_TEST = a képek mappája).
        // ETER_WEB_APPROVE=1: jóváhagyásos mód; ETER_WEB_APPROVE_AT: ennyi mp-nél az első várakozó jóváhagyása.
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int jingles = db.addCategory(QStringLiteral("Jingle"), "jingle", "#b99cff");
        QVector<int> ids;
        int n = 0;
        for (const QString &f : parser.positionalArguments()) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            const bool jingle = QFileInfo(f).completeBaseName().startsWith(QLatin1String("jingle"));
            it.categoryId = jingle ? jingles : music;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = jingle ? QStringLiteral("Állomásazonosító") : QStringLiteral("Dal %1").arg(++n);
            it.artist = jingle ? QString() : QStringLiteral("Előadó %1").arg(n);
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        window.appendItems(ids.mid(0, 4), -1, 0, {}, QStringLiteral("scheduler"));
        WebSync::Config c;
        c.enabled = true;
        c.url = qEnvironmentVariable("ETER_WEB_URL");
        c.key = qEnvironmentVariable("ETER_WEB_KEY");
        c.requests = true;
        c.approve = qEnvironmentVariable("ETER_WEB_APPROVE") == QLatin1String("1");
        WebSync::saveConfig(c);
        window.configureWeb();
        QTimer::singleShot(1000, &window, [&window] {
            window.setMode(MainWindow::Auto);
            window.next();
        });
        auto *t = new QTimer(&window);
        QObject::connect(t, &QTimer::timeout, &window, [&window] {
            std::printf("[%s] web: %s\n  sorok: %s\n", qPrintable(QTime::currentTime().toString("HH:mm:ss")),
                        qPrintable(window.webSync()->status()), qPrintable(window.debugState()));
            std::fflush(stdout);
        });
        t->start(5000);
        const int approveAt = qEnvironmentVariableIntValue("ETER_WEB_APPROVE_AT");
        if (approveAt > 0)
            QTimer::singleShot(approveAt * 1000, &window, [&window, &db] {
                window.openRequestsDialog();
                const auto pending = db.webRequests({QStringLiteral("pending")});
                std::printf("jóváhagyásra vár: %d\n", int(pending.size()));
                if (!pending.isEmpty()) window.approveRequest(pending.first().id);
            });
        const int secs = qEnvironmentVariableIsSet("ETER_WEB_SECS") ? qEnvironmentVariableIntValue("ETER_WEB_SECS") : 40;
        QTimer::singleShot(secs * 1000, &window, [&window, &db] {
            for (const WebRequest &r : db.webRequests())
                std::printf("kérés #%d (távoli %d): %s – %s · %s · sor %d\n", r.id, r.remoteId, qPrintable(r.artist),
                            qPrintable(r.title), qPrintable(r.status), r.entryId);
            const QString dir = qEnvironmentVariable("ETER_WEB_TEST");
            window.grab().save(dir + "/web-main.png");
            window.openRequestsDialog();
            QTimer::singleShot(500, &window, [dir, &window] {
                for (QWidget *w : QApplication::topLevelWidgets())
                    if (w->isVisible() && w->windowTitle() == TR("Számkérések")) w->grab().save(dir + "/web-requests.png");
                auto *dlg = new SettingsDialog(&window);
                dlg->showPage(TR("Weboldal"));
                dlg->resize(820, 820);
                dlg->show();
                QApplication::processEvents();
                dlg->grab().save(dir + "/web-settings.png");
                QApplication::exit(0);
            });
        });
    }
    if (qEnvironmentVariableIsSet("ETER_DOCK_PERSIST")) {
        // Fejlesztéshez: az elrendezés megmarad-e (ETER_DOCK_PERSIST=hide:<kulcs> elrejti és kilép; =print kiírja).
        QTimer::singleShot(1200, &window, [&window] {
            const QString arg = qEnvironmentVariable("ETER_DOCK_PERSIST");
            if (arg.startsWith(QLatin1String("hide:"))) {
                window.dock(arg.mid(5))->close();
                window.dock("cart")->setFloating(true);
            }
            QStringList out;
            for (const char *k : {"player", "strip", "control", "clock", "mixer", "playlist", "library", "cart"})
                if (QDockWidget *d = window.dock(QString::fromLatin1(k)))
                    out << QStringLiteral("%1:%2%3").arg(QString::fromLatin1(k), d->isVisible() ? "L" : "-", d->isFloating() ? "F" : "");
            std::printf("panelek: %s\n", qPrintable(out.join(' ')));
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_DOCK_TEST")) {
        // Fejlesztéshez: a dokkolható panelek (oldalváltás, lebegő ablak, teljes méret, zárolás, mentett elrendezés).
        const QString dir = qEnvironmentVariable("ETER_DOCK_TEST");
        auto shot = [&window, dir](const QString &name) {
            QApplication::processEvents();
            window.grab().save(dir + "/" + name + ".png");
        };
        auto vis = [&window] {
            QStringList out;
            for (const char *k : {"player", "strip", "control", "clock", "mixer", "playlist", "library", "cart", "requests"})
                if (QDockWidget *d = window.dock(QString::fromLatin1(k)))
                    out << QStringLiteral("%1:%2%3").arg(QString::fromLatin1(k), d->isVisible() ? "L" : "-", d->isFloating() ? "F" : "");
            return out.join(' ');
        };
        window.resize(1600, 1000);
        QTimer::singleShot(1500, &window, [&window, shot, vis] {
            std::printf("kezdet: %s\n", qPrintable(vis()));
            shot("1-alap");
            {
                std::unique_ptr<QMenu> pm(window.createPopupMenu());
                QStringList items;
                for (QAction *a : pm->actions())
                    items << (a->isSeparator() ? QStringLiteral("|") : a->text() + (a->isChecked() ? "✓" : "") + (a->shortcut().isEmpty() ? "" : " [" + a->shortcut().toString() + "]"));
                std::printf("jobb gombos menü: %s\n", qPrintable(items.join(" · ")));
                pm->ensurePolished();
                pm->adjustSize();
                pm->grab().save(qEnvironmentVariable("ETER_DOCK_TEST") + "/0-menu.png");
            }
            window.showPage(4);
            std::printf("időzítések oldal: %s\n", qPrintable(vis()));
            shot("2-idozitesek");
            window.showPage(0);
            std::printf("vissza az Adásra: %s\n", qPrintable(vis()));
            window.dock("cart")->setFloating(true);
            window.dock("cart")->resize(520, 420);
            window.dock("cart")->show();
            QApplication::processEvents();
            window.dock("cart")->grab().save(qEnvironmentVariable("ETER_DOCK_TEST") + "/3-cart-lebego.png");
            std::printf("cartwall lebegő: %s\n", qPrintable(vis()));
            shot("3-alap-cart-nelkul");
            window.showPage(4);
            std::printf("időzítések (a lebegő marad): %s\n", qPrintable(vis()));
            window.showPage(0);
            window.dock("cart")->setFloating(false);
            window.saveNamedLayout(QStringLiteral("Teszt elrendezés"));
            QMetaObject::invokeMethod(window.dock("playlist")->titleBarWidget(), "maximizeRequested");
            std::printf("teljes méret: %s\n", qPrintable(vis()));
            shot("4-playlist-teljes");
            QMetaObject::invokeMethod(window.dock("playlist")->titleBarWidget(), "maximizeRequested");
            std::printf("vissza: %s\n", qPrintable(vis()));
            window.setLayoutLocked(true);
            std::printf("zárolva: mozgatható=%d\n", int(window.dock("playlist")->features() & QDockWidget::DockWidgetMovable));
            shot("5-zarolva");
            window.setLayoutLocked(false);
            window.dock("mixer")->close();
            window.dock("strip")->close();
            std::printf("keverő és sáv bezárva: %s\n", qPrintable(vis()));
            const bool loaded = window.loadNamedLayout(QStringLiteral("Teszt elrendezés"));
            std::printf("betöltés: %d · %s\n", loaded, qPrintable(vis()));
            std::printf("mentett elrendezések: %s\n", qPrintable(MainWindow::namedLayouts().join(", ")));
            window.resetLayout();
            std::printf("alaphelyzet: %s\n", qPrintable(vis()));
            // Önálló panelek ki és be: kikapcsolva az eredeti elrendezés, fejléc nélkül; visszakapcsolva a saját.
            window.dock("cart")->setFloating(true);
            window.dock("mixer")->close();
            std::printf("saját elrendezés: %s\n", qPrintable(vis()));
            window.setDockingEnabled(false);
            QApplication::processEvents();
            std::printf("fix: %s · fejléc=%d · mozgatható=%d\n", qPrintable(vis()), window.dock("playlist")->titleBarWidget()->sizeHint().height(),
                        int(window.dock("playlist")->features() & QDockWidget::DockWidgetMovable));
            shot("6-fix");
            window.showPage(4);
            window.showPage(0);
            std::printf("fix, oldalváltás után: %s\n", qPrintable(vis()));
            window.setDockingEnabled(true);
            QApplication::processEvents();
            std::printf("vissza önálló: %s · fejléc=%d · mozgatható=%d\n", qPrintable(vis()), window.dock("playlist")->titleBarWidget()->sizeHint().height(),
                        int(window.dock("playlist")->features() & QDockWidget::DockWidgetMovable));
            if (qEnvironmentVariableIsSet("ETER_DOCK_FIX_END")) window.setDockingEnabled(false);
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_ENC_TEST")) {
        // Fejlesztéshez: stream enkóderek (ETER_ENC_CONFIG: a beállításuk JSON tömbként, autoStart-tal). A fájlok zenék,
        // sorban szólnak; 3 mp-enként az enkóderek állapota. A végén (ETER_ENC_SECS) kép a Stream fülről
        // (ETER_ENC_TEST = a képek mappája), és az enkóderek eseménynaplója.
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        QVector<int> ids;
        int n = 0;
        for (const QString &f : parser.positionalArguments()) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = music;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QStringLiteral("Dal %1").arg(++n);
            it.artist = QStringLiteral("Előadó %1").arg(n);
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        if (!ids.isEmpty()) {
            window.appendItems(ids, -1, 0, {}, QStringLiteral("scheduler"));
            QTimer::singleShot(800, &window, [&window] {
                window.setMode(MainWindow::Auto);
                window.next();
            });
        }
        window.showStreamPage();
        if (qEnvironmentVariableIsSet("ETER_ENC_MONITOR"))
            QTimer::singleShot(4000, &window, [&window] {
                if (auto *b = window.findChild<QPushButton *>("streamMonitor")) {
                    b->click();
                    std::printf("belehallgatás: %d, motor: %d\n", b->isChecked(), window.findChild<QPushButton *>("streamMonitor")->isChecked());
                }
            });
        auto *t = new QTimer(&window);
        QObject::connect(t, &QTimer::timeout, &window, [&window] {
            for (stream::Encoder *e : window.streams()->encoders()) {
                const stream::Status st = e->status();
                std::printf("[%s] %s: %s · %lld bájt · hallgató %d · csúcs %.2f · %.1f LUFS, AGC %.1f, komp %.1f, lim %.1f, TP %.1f · %s\n",
                            qPrintable(QTime::currentTime().toString("HH:mm:ss")), qPrintable(e->config().name),
                            qPrintable(stream::stateLabel(st.state)), (long long)st.bytes, st.listeners, double(std::max(st.peakL, st.peakR)),
                            double(st.proc.shortTermLufs), double(st.proc.agcGainDb), double(st.proc.compGrDb), double(st.proc.limGrDb),
                            double(st.proc.truePeakDb), qPrintable(st.message));
            }
            std::fflush(stdout);
        });
        t->start(3000);
        if (qEnvironmentVariableIsSet("ETER_ENC_STOP_AT"))
            QTimer::singleShot(qEnvironmentVariableIntValue("ETER_ENC_STOP_AT") * 1000, &window, [&window] {
                std::printf("-- mind leállítva\n");
                window.streams()->stopAll();
            });
        if (qEnvironmentVariableIsSet("ETER_ENC_START_AT"))
            QTimer::singleShot(qEnvironmentVariableIntValue("ETER_ENC_START_AT") * 1000, &window, [&window] {
                std::printf("-- mind indítva\n");
                window.streams()->startAll();
            });
        const int secs = qEnvironmentVariableIsSet("ETER_ENC_SECS") ? qEnvironmentVariableIntValue("ETER_ENC_SECS") : 30;
        QTimer::singleShot(secs * 1000, &window, [&window] {
            const QString dir = qEnvironmentVariable("ETER_ENC_TEST");
            window.resize(1600, 980);
            window.showStreamPage();
            if (auto *sp = window.findChild<StreamPage *>())
                if (qEnvironmentVariableIsSet("ETER_ENC_SELECT")) sp->selectEncoder(qEnvironmentVariable("ETER_ENC_SELECT"));
            if (auto *f = window.findChild<QWidget *>("streamTarget")) {
                // a hangfeldolgozás blokkja látsszon a képen
                for (QWidget *p = f->parentWidget(); p; p = p->parentWidget())
                    if (auto *sa = qobject_cast<QScrollArea *>(p)) { sa->ensureWidgetVisible(f, 0, 200); break; }
            }
            QApplication::processEvents();
            window.grab().save(dir + "/stream-page.png");
            for (stream::Encoder *e : window.streams()->encoders())
                std::printf("== %s napló:\n%s\n", qPrintable(e->config().name), qPrintable(e->events().join(QLatin1Char('\n'))));
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_SMARTMIX_TEST")) {
        // Fejlesztéshez: okos automatikus mix adásban. A megadott fájlok zeneként, sorban; minden szám 26 mp-re ugrik,
        // és kiírja, a kimenő szám hol tart, amikor a következő elindul, és hol áll meg.
        // A „jingle”, „ad”, „news” kezdetű fájlok ilyen (nem zenei) kategóriába kerülnek. ETER_SMARTMIX_NOJUMP=1: nincs
        // ugrás 26 mp-re. ETER_SMARTMIX_SET="kulcs=érték,…": beállítások (például smart_hidden_track=0).
        db.setSetting("mix_mode", "auto");
        for (const QString &kv : qEnvironmentVariable("ETER_SMARTMIX_SET").split(QLatin1Char(','), Qt::SkipEmptyParts))
            db.setSetting(kv.section(QLatin1Char('='), 0, 0), kv.section(QLatin1Char('='), 1));
        window.reloadMixSettings();
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int jingle = db.addCategory(QStringLiteral("Jingle"), "jingle", "#b99cff");
        const int ad = db.addCategory(QStringLiteral("Reklám"), "ad", "#ff7a7a");
        const int news = db.addCategory(QStringLiteral("Hírek"), "news", "#7ad1ff");
        QVector<int> ids;
        for (const QString &f : parser.positionalArguments()) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            const QString base = QFileInfo(f).completeBaseName();
            it.categoryId = base.startsWith(QLatin1String("jingle")) ? jingle : base.startsWith(QLatin1String("ad")) ? ad
                          : base.startsWith(QLatin1String("news")) ? news : music;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QFileInfo(f).completeBaseName();
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        window.setAutoMix(true);
        window.appendItems(ids);
        if (qEnvironmentVariableIsSet("ETER_SMARTMIX_SHOT")) {
            // Képek: a Mix editor sávja az okos mix tervével, és a Beállítások „Automatikus mix” lapja.
            QTimer::singleShot(1200, &window, [&window, &db] {
                const QVector<Entry> en = db.pendingEntries();
                window.mixPage()->window()->show();   // (a „Mix editor” feliratú gomb a mód-kapcsoló is)
                window.mixPage()->selectEntries(en[0].id, en[1].id);
            });
            QTimer::singleShot(1800, &window, [&window] {
                const QString dir = qEnvironmentVariable("ETER_SMARTMIX_SHOT");
                window.mixPage()->window()->grab().save(dir + "/smart-mixeditor.png");
                std::printf("Mix editor: %s\n", qPrintable(window.mixPage()->smartPlanText()));
                auto *dlg = new SettingsDialog(&window);
                dlg->resize(860, 900);
                dlg->show();
                dlg->showPage(TR("Automatikus mix"));
                QTimer::singleShot(600, dlg, [dlg, dir] {
                    dlg->grab().save(dir + "/smart-settings.png");
                    dlg->close();
                    QApplication::exit(0);
                });
            });
            return app.exec();
        }
        QTimer::singleShot(2000, &window, [&window] {   // a hullámformák beolvasása után
            window.setMode(MainWindow::Auto);
            window.next();
        });
        auto *e = window.engine();
        struct St { bool playing = false; QString path; bool jumped = false; };
        auto st = std::make_shared<std::array<St, 3>>();
        auto *sampler = new QTimer(&window);
        QObject::connect(sampler, &QTimer::timeout, &window, [e, st, &window] {
            const eter::Engine::Channel ch[3] = {eter::Engine::Player1, eter::Engine::Player2, eter::Engine::Player3};
            for (int i = 0; i < 3; ++i) {
                auto &src = e->source(ch[i]);
                St &s = (*st)[i];
                const bool now = src.playing();
                const QString path = QFileInfo(QString::fromStdString(src.path())).completeBaseName();
                if (now && !s.playing) {
                    QString others;
                    for (int j = 0; j < 3; ++j)
                        if (j != i && e->source(ch[j]).playing())
                            others += QStringLiteral(" · %1 itt tart: %2 mp").arg(QFileInfo(QString::fromStdString(e->source(ch[j]).path())).completeBaseName())
                                          .arg(e->source(ch[j]).position() / double(eter::kRate), 0, 'f', 2);
                    static QElapsedTimer clock;
                    if (!clock.isValid()) clock.start();
                    std::printf("[%7.2f] indul: %s (%.2f mp-től)%s\n", clock.elapsed() / 1000.0, qPrintable(path),
                                src.position() / double(eter::kRate), qPrintable(others));
                    s.jumped = false;
                }
                if (!now && s.playing) std::printf("megállt: %s (%.2f mp-nél)\n", qPrintable(s.path), src.position() / double(eter::kRate));
                if (now && !s.jumped && src.position() > eter::kRate && !qEnvironmentVariableIsSet("ETER_SMARTMIX_NOJUMP")) {
                    s.jumped = true;
                    src.seek(26LL * eter::kRate);
                }
                if (now) s.path = path;
                s.playing = now;
            }
            std::fflush(stdout);
        });
        sampler->start(20);
        QTimer::singleShot(qEnvironmentVariableIntValue("ETER_SMARTMIX_SECS") * 1000 + 2500, &window, [] { QApplication::exit(0); });
    }
    if (qEnvironmentVariableIsSet("ETER_PANELS_TEST")) {
        // Fejlesztéshez: az Infó és a Jegyzetek panel bekapcsolása (Ctrl+I, Ablakok menü), kép róluk.
        QTimer::singleShot(1200, &window, [&window, &db] {
            window.toggleInfoWindow();
            if (QDockWidget *n = window.dock("notes")) {
                n->show();
                n->raise();
            }
            QApplication::processEvents();
            auto st = [&window](const char *k) {
                QDockWidget *d = window.dock(k);
                return d ? QStringLiteral("%1: %2%3").arg(k, d->isHidden() ? "rejtve" : "látszik", d->isFloating() ? " (lebeg)" : "") : QString(k) + ": nincs";
            };
            std::printf("%s · %s\n", qPrintable(st("info")), qPrintable(st("notes")));
            if (auto *e = window.dock("notes")->findChild<QPlainTextEdit *>("notesEdit")) {
                e->setPlainText(QStringLiteral("Teendők:\n– 15:00 hírek után hirdetés\n– Péter hívja vissza: 06 30 …"));
            }
            QTimer::singleShot(1500, &window, [&window, &db] {
                std::printf("mentve: %s\n", qPrintable(db.setting("notes_text").left(20)));
                window.resize(1600, 1000);
                window.grab().save(qEnvironmentVariable("ETER_PANELS_TEST") + "/panelek.png");
                window.dock("info")->raise();
                QApplication::processEvents();
                window.grab().save(qEnvironmentVariable("ETER_PANELS_TEST") + "/info-panel.png");
                std::fflush(stdout);
                QApplication::exit(0);
            });
        });
    }
    if (qEnvironmentVariableIsSet("ETER_HOOK_TEST")) {
        // Fejlesztéshez: webhookok és a Mikrofon gomb. ETER_HOOK_TEST = egy helyi HTTP szerver portja (a kéréseket ő
        // naplózza); ETER_HOOK_SHOT = a képek mappája. Az ETER_TRANS_TEST playlistjével együtt futtatandó.
        const QString base = QStringLiteral("http://127.0.0.1:%1").arg(qEnvironmentVariable("ETER_HOOK_TEST"));
        auto hook = [&](Webhooks::Event e, const QString &name, const QString &method, const QString &url, const QString &body) {
            Webhooks::Hook h = Webhooks::newHook(e);
            h.name = name;
            h.method = method;
            h.url = url;
            if (!body.isNull()) h.body = body;
            h.other = true;
            return h;
        };
        window.webhooks()->setHooks({
            hook(Webhooks::Track, QStringLiteral("Discord bot"), "POST", base + "/discord",
                 QStringLiteral("{\"content\": \"Most szól: %artist% – %title%\", \"next\": \"%next_title%\", \"kind\": \"%kind%\"}")),
            hook(Webhooks::Track, QStringLiteral("OBS felirat"), "GET", base + "/obs?t=%title%&a=%artist%&d=%duration_s%", QString()),
            hook(Webhooks::MicOn, QStringLiteral("ON AIR lámpa be"), "GET", base + "/relay/0?turn=on", QString()),
            hook(Webhooks::MicOff, QStringLiteral("ON AIR lámpa ki"), "GET", base + "/relay/0?turn=off", QString()),
            hook(Webhooks::Stop, QStringLiteral("Adás leállt"), "POST", base + "/stop", QString()),
            hook(Webhooks::Track, QStringLiteral("Elérhetetlen"), "GET", QStringLiteral("http://127.0.0.1:9/x"), QString()),
        });
        QTimer::singleShot(4000, &window, [&window] {
            window.activateWindow();
            QApplication::setActiveWindow(&window);
            QKeyEvent k(QEvent::KeyPress, Qt::Key_F8, Qt::NoModifier);
            QApplication::sendEvent(&window, &k);
            std::printf("F8 után: mikrofon %s\n", window.micOn() ? "be" : "ki");
            std::fflush(stdout);
        });
        QTimer::singleShot(5000, &window, [&window] {
            if (const QString dir = qEnvironmentVariable("ETER_HOOK_SHOT"); !dir.isEmpty()) window.grab().save(dir + "/mic-on.png");
        });
        QTimer::singleShot(7000, &window, [&window] {
            QKeyEvent k(QEvent::KeyPress, Qt::Key_F8, Qt::NoModifier);
            QApplication::sendEvent(&window, &k);
            std::printf("újra F8: mikrofon %s\n", window.micOn() ? "be" : "ki");
            for (QPushButton *b : window.findChildren<QPushButton *>())
                if (b->text() == TR("Stop") && b->property("danger").toBool()) b->click();
            std::fflush(stdout);
        });
        QTimer::singleShot(12500, &window, [&window, &db] {
            for (const Webhooks::LogEntry &e : window.webhooks()->log())
                std::printf("napló: %s · %s · %s · %s\n", qPrintable(e.name), qPrintable(e.what), qPrintable(e.result), e.ok ? "ok" : "HIBA");
            for (const LogRow &r : db.log(5)) std::printf("adásnapló: %s %s\n", qPrintable(r.kind), qPrintable(r.title));
            const QString dir = qEnvironmentVariable("ETER_HOOK_SHOT");
            if (!dir.isEmpty()) {
                auto *dlg = new SettingsDialog(&window);
                dlg->resize(1180, 820);
                dlg->show();
                dlg->showPage(TR("Webhookok"));
                QApplication::processEvents();
                if (auto *l = dlg->findChild<QListWidget *>("webhookList")) l->setCurrentRow(0);
                QApplication::processEvents();
                dlg->grab().save(dir + "/webhooks.png");
                dlg->showPage(TR("Mikrofon"));
                QApplication::processEvents();
                dlg->grab().save(dir + "/mic-settings.png");
                dlg->close();
            }
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_IMPORT_TEST")) {
        // Fejlesztéshez: nagy mappa importálása közben a fő szál nem akadhat meg. ETER_IMPORT_TEST = a mappa; 20 ms-onként
        // méri a fő szál legnagyobb kiesését, és kiírja az importálás menetét.
        auto *gap = new QElapsedTimer;
        gap->start();
        auto *worst = new qint64(0);
        auto *beat = new QTimer(&window);
        QObject::connect(beat, &QTimer::timeout, &window, [gap, worst] {
            *worst = std::max(*worst, gap->restart());
        });
        beat->start(20);
        QTimer::singleShot(1500, &window, [&window, &db, worst] {
            const int cat = db.addCategory(QStringLiteral("Import"), "music", "#5cb0ff");
            auto *lib = window.findChild<LibraryPanel *>();
            *worst = 0;
            lib->importPaths({qEnvironmentVariable("ETER_IMPORT_TEST")});
            auto *dlg = window.findChild<ImportDialog *>();
            auto *t0 = new QElapsedTimer;
            t0->start();
            auto *poll = new QTimer(&window);
            auto *started = new bool(false);
            QObject::connect(poll, &QTimer::timeout, &window, [&window, &db, dlg, poll, t0, worst, started, cat] {
                QPointer<ImportDialog> d = window.findChild<ImportDialog *>();
                auto *summary = d ? d->findChild<QLabel *>() : nullptr;
                std::printf("%6.1f s · fő szál legnagyobb kiesése %lld ms · %s\n", t0->elapsed() / 1000.0, (long long)*worst,
                            summary ? qPrintable(summary->text()) : "kész");
                std::fflush(stdout);
                *worst = 0;
                if (d && !*started) {
                    auto *combo = d->findChild<QComboBox *>();
                    QPushButton *go = nullptr;
                    for (QPushButton *b : d->findChildren<QPushButton *>())
                        if (b->text() == TR("Importálás")) go = b;
                    if (combo && go) {
                        combo->setCurrentIndex(combo->findData(cat));
                        if (go->isEnabled()) {
                            go->click();
                            *started = true;
                        }
                    }
                }
                if (!d && *started) {
                    std::printf("hangtár: %d elem\n", int(db.items().size()));
                    std::fflush(stdout);
                    poll->stop();
                    QApplication::exit(0);
                }
            });
            poll->start(500);
            Q_UNUSED(dlg);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_MULTI_TEST")) {
        // Fejlesztéshez: több kijelölt sor húzása és törlése a playlistben (az ETER_TRANS_TEST playlistjével).
        QTimer::singleShot(5000, &window, [&window] {
            PlaylistTable *table = nullptr;
            for (PlaylistTable *t : window.findChildren<PlaylistTable *>())
                if (!table || t->rowCount() > table->rowCount()) table = t;
            QVector<int> items;
            for (int v = 0; v < table->rowCount(); ++v)
                if (table->rowHeight(v) == 48) items << v;
            if (items.size() < 10) {
                std::printf("ETER_MULTI_TEST: kevés a sor (%d); az ETER_TRANS_TEST playlistjével kell futtatni.\n", int(items.size()));
                QApplication::exit(1);
                return;
            }
            auto pick = [&](std::initializer_list<int> which) {
                table->clearSelection();
                QItemSelection sel;
                for (int k : which) sel.select(table->model()->index(items[k], 0), table->model()->index(items[k], table->columnCount() - 1));
                table->setCurrentCell(items[*which.begin()], 0);
                table->selectionModel()->select(sel, QItemSelectionModel::Select);
                QApplication::processEvents();
            };
            auto dump = [&](const char *what) {
                std::printf("%s:\n%s\n", what, qPrintable(window.rowSummaryForTest().mid(0, 10).join("\n")));
            };
            dump("előtte");
            pick({5, 7, 8});                                  // három várakozó sor
            emit table->rowMoved(items[5], items[2]);         // húzás a 3. sor elé
            QApplication::processEvents();
            dump("a három sor áthúzva a 3. elé");
            pick({0, 3, 4});                                  // az adásban lévő + kettő
            QKeyEvent del(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier);
            QApplication::sendEvent(table, &del);
            QApplication::processEvents();
            dump("törlés (az adásban lévő marad)");
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_CUEKEY_TEST")) {
        // Fejlesztéshez: a jelölők billentyűs léptetése az elemszerkesztőben (az ETER_TRANS_TEST playlistjével).
        QTimer::singleShot(4000, &window, [&window] {
            QSqlQuery q("SELECT id FROM items WHERE title = 'Dal0' LIMIT 1");
            const int id = q.next() ? q.value(0).toInt() : 0;
            ItemEditorDialog *dlg = window.openItemEditor(id);
            if (!dlg) { std::printf("nincs szerkesztő\n"); QApplication::exit(1); return; }
            auto wait = std::make_shared<QTimer>();
            QObject::connect(wait.get(), &QTimer::timeout, dlg, [dlg, wait] {
                if (!dlg->waveReady()) return;
                wait->stop();
                auto spins = dlg->findChildren<QDoubleSpinBox *>();
                auto dump = [&](const char *what) {
                    QStringList v;
                    for (QDoubleSpinBox *s : spins) if (s->decimals() == 2) v << s->text();
                    std::printf("%-28s %s\n", what, qPrintable(v.join("  ")));
                };
                auto key = [&](int k, Qt::KeyboardModifiers m = Qt::NoModifier) {
                    QKeyEvent e(QEvent::KeyPress, k, m);
                    QApplication::sendEvent(dlg, &e);
                    QApplication::processEvents();
                };
                dlg->setFocus();
                dump("kezdet");
                key(Qt::Key_Right); dump("cue in +0,1");
                key(Qt::Key_Right, Qt::ShiftModifier); dump("cue in +1");
                key(Qt::Key_2); key(Qt::Key_Right, Qt::ShiftModifier); key(Qt::Key_Right, Qt::ShiftModifier); dump("2: intró +2");
                key(Qt::Key_Left, Qt::AltModifier); dump("intró -10 ms");
                key(Qt::Key_3); key(Qt::Key_Left, Qt::ShiftModifier); dump("3: outro -1");
                for (QDoubleSpinBox *s : spins) if (s->decimals() == 2) {   // begépelés: 1:02.5 és 7,25
                    s->findChild<QLineEdit *>()->setText("0:03.5"); s->interpretText(); break;
                }
                dump("cue in = 0:03.5 begépelve");
                dlg->grab().save(qEnvironmentVariable("ETER_CUEKEY_TEST"));
                std::fflush(stdout);
                QApplication::exit(0);
            });
            wait->start(200);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_LIBTOOLS_TEST")) {
        // Fejlesztéshez: a hangtár szűrői, javításai és a duplikátumok összevonása (az ETER_TRANS_TEST adataival).
        // ETER_LIBTOOLS_TEST = a képek mappája.
        QTimer::singleShot(4500, &window, [&window] {
            const QString dir = qEnvironmentVariable("ETER_LIBTOOLS_TEST");
            Database *db = window.database();
            LibraryPanel *lib = window.library();
            auto fix = [](bool (*f)(QString &, QString &), QString t, QString a) {
                const bool ch = f(t, a);
                std::printf("  %-6s → „%s” / „%s”\n", ch ? "javít" : "marad", qPrintable(a), qPrintable(t));
            };
            std::printf("javítások:\n");
            fix(fixSplitArtist, QStringLiteral("01-Infernal - Self Control"), QString());
            fix(fixSplitArtist, QStringLiteral("Calvin_Harris_-_Feel_So_Close"), QString());
            fix(fixCapitals, QStringLiteral("I WANT TO BREAK FREE (live)"), QStringLiteral("QUEEN"));
            fix(fixCapitals, QStringLiteral("Lovers in the Night"), QStringLiteral("McCartney"));
            fix(fixSpaces, QStringLiteral("  Houdini  (Extended) "), QStringLiteral("Dua  Lipa"));
            std::printf("kulcs: %s | %s\n", qPrintable(duplicateKey("The Tears For Fears", "Shout (U.S. Remix) [12\"]").replace(QChar(0x1f), '|')),
                        qPrintable(duplicateKey("Tears for Fears", "SHOUT feat. Someone").replace(QChar(0x1f), '|')));
            // Egy név szerinti duplikátum (más fájl), egy előadó nélküli elem, és egy intró-javaslat.
            if (db->items().isEmpty() || !qEnvironmentVariableIsSet("ETER_TRANS_TEST")) {
                std::printf("ETER_LIBTOOLS_TEST: üres a hangtár; az ETER_TRANS_TEST mappájával kell futtatni.\n");
                QApplication::exit(1);
                return;
            }
            Item it = db->items().first();
            it.path = dir + "/masolat.mp3";
            QFile::copy(qEnvironmentVariable("ETER_TRANS_TEST") + "/jingle.mp3", it.path);
            it.title = QStringLiteral("dal0 (Radio Edit)");
            it.artist = QStringLiteral("DAL0");
            const int dupId = db->addItem(it);
            db->setItemAutoIntro(db->items()[2].id, 7300, false);
            db->notifyItemsChanged();
            QApplication::processEvents();
            std::printf("szűrők:\n");
            for (const QString &k : LibraryModel::smartKeys()) {
                lib->setSmartFilter(k);
                QApplication::processEvents();
                auto *view = lib->findChild<QTableView *>();
                std::printf("  %-38s %d\n", qPrintable(LibraryModel::smartName(k)), view->model()->rowCount());
            }
            lib->setSmartFilter(QStringLiteral("dup"));
            QApplication::processEvents();
            auto *view = lib->findChild<QTableView *>();
            view->selectAll();
            QApplication::processEvents();
            lib->grab().save(dir + "/lib-dup.png");
            auto *dlg = new DuplicatesDialog(db, &window);
            dlg->show();
            QApplication::processEvents();
            std::printf("duplikátum csoportok (hossz is): %d\n", dlg->groupCount());
            dlg->findChild<QCheckBox *>(QString(), Qt::FindChildrenRecursively);
            for (QCheckBox *c : dlg->findChildren<QCheckBox *>()) if (c->text().contains("±3")) c->setChecked(false);
            QApplication::processEvents();
            std::printf("duplikátum csoportok (hossz nélkül): %d\n", dlg->groupCount());
            dlg->grab().save(dir + "/duplicates.png");
            const int before = db->items().size();
            dlg->mergeNow();
            QApplication::processEvents();
            QSqlQuery q("SELECT COUNT(DISTINCT item_id), COUNT(*) FROM playlist_entries");
            q.next();
            std::printf("összevonás: %d → %d elem; playlist: %d különböző elem, %d sor; a másolat (%d) megvan-e: %s\n", before,
                        int(db->items().size()), q.value(0).toInt(), q.value(1).toInt(), dupId, db->item(dupId).id ? "igen" : "nem");
            std::printf("playlist:\n%s\n", qPrintable(window.rowSummaryForTest().mid(0, 6).join("\n")));
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_PALETTE_TEST")) {
        // Fejlesztéshez: a parancskereső (az ETER_TRANS_TEST adataival). ETER_PALETTE_TEST = a képek mappája.
        QTimer::singleShot(4500, &window, [&window] {
            const QString dir = qEnvironmentVariable("ETER_PALETTE_TEST");
            CommandPalette *pal = window.openCommandPalette();
            QApplication::processEvents();
            std::printf("üres: %d találat\n", pal->resultCount());
            pal->grab().save(dir + "/palette-empty.png");
            for (const char *q : {"dal3", ">stream", ">beall", "#", "oldal mix"}) {
                pal->setQuery(QString::fromUtf8(q));
                QApplication::processEvents();
                std::printf("„%s”: %d találat\n", q, pal->resultCount());
            }
            pal->setQuery(QStringLiteral("dal3"));
            QApplication::processEvents();
            pal->grab().save(dir + "/palette-dal.png");
            pal->activateCurrent(1);   // Alt+Enter: következőnek
            QApplication::processEvents();
            std::printf("playlist:\n%s\n", qPrintable(window.rowSummaryForTest().mid(0, 5).join("\n")));
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_UNDO_TEST")) {
        // Fejlesztéshez: visszavonás a playlistben (az ETER_TRANS_TEST playlistjével).
        QTimer::singleShot(5000, &window, [&window] {
            PlaylistTable *table = nullptr;
            for (PlaylistTable *t : window.findChildren<PlaylistTable *>())
                if (!table || t->rowCount() > table->rowCount()) table = t;
            auto items = [&] {
                QVector<int> v;
                for (int r = 0; r < table->rowCount(); ++r)
                    if (table->rowHeight(r) == 48) v << r;
                return v;
            };
            auto pick = [&](std::initializer_list<int> which) {
                const QVector<int> it = items();
                table->clearSelection();
                QItemSelection sel;
                for (int k : which) sel.select(table->model()->index(it[k], 0), table->model()->index(it[k], table->columnCount() - 1));
                table->setCurrentCell(it[*which.begin()], 0);
                table->selectionModel()->select(sel, QItemSelectionModel::Select);
                QApplication::processEvents();
            };
            auto dump = [&](const char *what) {
                std::printf("%s (visszavonható: %d): %s\n", what, window.undoCount(), qPrintable(window.rowSummaryForTest().mid(0, 9).join(" ")));
            };
            if (items().size() < 9) {
                std::printf("ETER_UNDO_TEST: kevés a sor (%d); az ETER_TRANS_TEST playlistjével kell futtatni.\n", int(items().size()));
                QApplication::exit(1);
                return;
            }
            dump("előtte");
            pick({5, 7});
            emit table->rowMoved(items()[5], items()[2]);
            QApplication::processEvents();
            dump("két sor áthúzva");
            pick({3, 4});
            QKeyEvent del(QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier);
            QApplication::sendEvent(table, &del);
            QApplication::processEvents();
            dump("két sor törölve");
            window.undoPlaylist();
            dump("visszavonás");
            window.undoPlaylist();
            dump("visszavonás");
            window.redoPlaylist();
            dump("újra");
            window.redoPlaylist();
            dump("újra");
            window.undoPlaylist();
            window.undoPlaylist();
            dump("2× visszavonás");
            QSqlQuery q("SELECT COUNT(*) FROM playlist_entries");
            q.next();
            std::printf("sorok az adatbázisban: %d\n", q.value(0).toInt());
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_PARK_TEST")) {
        // Fejlesztéshez: kihagyás a helyén (Shift+Delete), visszaállítás, Ctrl+Z, a beállítás megfordítása (az ETER_TRANS_TEST
        // playlistjével), és a kis- és nagybetűk cseréje.
        QTimer::singleShot(5000, &window, [&window, &db] {
            for (const QString &c : {QStringLiteral("the BEST of “queen” (live)"), QStringLiteral("rock-n-roll / i know")})
                std::printf("eset: %s | %s | %s | %s\n", qPrintable(changeCase(c, 0)), qPrintable(changeCase(c, 1)),
                            qPrintable(changeCase(c, 2)), qPrintable(changeCase(c, 3)));
            PlaylistTable *table = nullptr;
            for (PlaylistTable *t : window.findChildren<PlaylistTable *>())
                if (!table || t->rowCount() > table->rowCount()) table = t;
            auto items = [&] {
                QVector<int> v;
                for (int r = 0; r < table->rowCount(); ++r)
                    if (table->rowHeight(r) == 48) v << r;
                return v;
            };
            auto pick = [&](std::initializer_list<int> which) {
                const QVector<int> it = items();
                table->clearSelection();
                QItemSelection sel;
                for (int k : which) sel.select(table->model()->index(it[k], 0), table->model()->index(it[k], table->columnCount() - 1));
                table->setCurrentCell(it[*which.begin()], 0);
                table->selectionModel()->select(sel, QItemSelectionModel::Select);
                QApplication::processEvents();
            };
            auto key = [&](Qt::KeyboardModifiers m) {
                QKeyEvent del(QEvent::KeyPress, Qt::Key_Delete, m);
                QApplication::sendEvent(table, &del);
                QApplication::processEvents();
            };
            auto dump = [&](const char *what) {
                window.refreshTableForTest();
                std::printf("%s: %s\n   kezdés: %s\n", what, qPrintable(window.rowSummaryForTest().mid(0, 9).join(" ")),
                            qPrintable(window.startTimesForTest()));
            };
            {
                // A színválasztó: beépített, egyéni, majd másik egyéni (az előző helyére), majd újra beépített.
                QComboBox combo;
                fillColorCombo(&combo);
                for (const char *hex : {"#45d483", "#123456", "#abcdef", "#5CB0FF"}) {
                    setComboColor(&combo, QString::fromLatin1(hex));
                    QStringList items;
                    for (int i = 0; i < combo.count(); ++i) items << (combo.itemData(i).toString().isEmpty() ? QStringLiteral("—") : combo.itemData(i).toString());
                    std::printf("szín %s → %s | %s\n", hex, qPrintable(combo.currentData().toString()), qPrintable(items.mid(7).join(' ')));
                }
            }
            QSettings().remove("playlist/deleteMode");
            {
                // A hangtárban átírt cím (például kis- és nagybetű javítás) a playlistben is megjelenik.
                QSqlQuery u("UPDATE items SET title = UPPER(title) WHERE title IN ('Dal2', 'Dal1')");
                db.notifyItemsChanged();
                QElapsedTimer w;
                w.start();
                while (w.elapsed() < 700) QApplication::processEvents(QEventLoop::AllEvents, 50);
                dump("CÍM ÁTÍRVA (Dal1, Dal2 → nagybetű)");
                QSqlQuery b("UPDATE items SET title = 'Dal' || SUBSTR(title, 4) WHERE title IN ('DAL2', 'DAL1')");
                db.notifyItemsChanged();
                w.restart();
                while (w.elapsed() < 700) QApplication::processEvents(QEventLoop::AllEvents, 50);
            }
            dump("előtte");
            pick({3, 4});
            key(Qt::ShiftModifier);
            dump("Shift+Delete (3–4.)");
            QSqlQuery q("SELECT COUNT(*) FROM playlist_entries WHERE parked = 1");
            q.next();
            std::printf("kihagyott sor az adatbázisban: %d\n", q.value(0).toInt());
            window.undoPlaylist();
            dump("Ctrl+Z");
            window.redoPlaylist();
            dump("újra");
            pick({3});
            window.parkSelectedForTest(false);
            dump("visszaállítás (3.)");
            QSettings().setValue("playlist/deleteMode", "park");
            pick({5});
            key(Qt::NoModifier);
            dump("park módban Delete (5.)");
            pick({5});
            key(Qt::ShiftModifier);
            dump("park módban Shift+Delete (5.)");
            QSettings().remove("playlist/deleteMode");
            pick({6});
            key(Qt::NoModifier);
            dump("alap módban Delete (6.)");
            window.reloadPlaylistForTest();
            dump("újratöltés az adatbázisból");
            // A kész Dal1 kihagyása (kiveszi a lejátszóból), majd kétszer Következő: a kihagyott sorok elhaladnak.
            pick({2});
            key(Qt::ShiftModifier);
            dump("a kész Dal1 kihagyva");
            window.next();
            QApplication::processEvents();
            window.next();
            QApplication::processEvents();
            dump("2× Következő");
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_SELBAR_TEST")) {
        // Fejlesztéshez: a playlist kijelölési sávja (az ETER_TRANS_TEST playlistjével). ETER_SELBAR_TEST = a képek mappája.
        QTimer::singleShot(5000, &window, [&window] {
            const QString dir = qEnvironmentVariable("ETER_SELBAR_TEST");
            PlaylistTable *table = nullptr;
            for (PlaylistTable *t : window.findChildren<PlaylistTable *>())
                if (!table || t->rowCount() > table->rowCount()) table = t;
            QWidget *bar = window.findChild<QWidget *>(QStringLiteral("selectionBar"));
            QWidget *panel = bar->parentWidget();
            QVector<int> it;
            for (int r = 0; r < table->rowCount(); ++r)
                if (table->rowHeight(r) == 48) it << r;
            QItemSelection sel;
            for (int k : {0, 3, 5, 6}) sel.select(table->model()->index(it[k], 0), table->model()->index(it[k], table->columnCount() - 1));
            table->setFocus();
            table->selectionModel()->select(sel, QItemSelectionModel::ClearAndSelect);
            QApplication::processEvents();
            std::printf("4 sor kijelölve: sáv látszik: %s\n", bar->isVisible() ? "igen" : "nem");
            panel->setFixedWidth(900); QApplication::processEvents(); QApplication::processEvents(); panel->grab().save(dir + "/selbar-wide.png");
            panel->setFixedWidth(440);
            QApplication::processEvents();
            QApplication::processEvents();
            panel->grab().save(dir + "/selbar-narrow.png");
            panel->setMinimumWidth(0);
            panel->setMaximumWidth(QWIDGETSIZE_MAX);
            QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
            QApplication::sendEvent(table, &esc);
            QApplication::processEvents();
            std::printf("Esc után: %d kijelölt, sáv: %s\n", int(table->selectionModel()->selectedRows().size()), bar->isVisible() ? "látszik" : "rejtve");
            QKeyEvent all(QEvent::KeyPress, Qt::Key_A, Qt::ControlModifier);
            QApplication::sendEvent(table, &all);
            QApplication::processEvents();
            std::printf("Ctrl+A: %d kijelölt (várakozó)\n", int(table->selectionModel()->selectedRows().size()));
            std::printf("előtte: %s\n", qPrintable(window.rowSummaryForTest().mid(0, 9).join(" ")));
            table->selectionModel()->select(QItemSelection(table->model()->index(it[6], 0), table->model()->index(it[7], table->columnCount() - 1)),
                                            QItemSelectionModel::ClearAndSelect);
            QApplication::processEvents();
            for (QPushButton *b : bar->findChildren<QPushButton *>())
                if (b->toolTip() == TR("A kijelölt sorok az adásban lévő elem után kerülnek, a mostani sorrendjükben")) b->click();
            QApplication::processEvents();
            std::printf("Következőnek (7–8.): %s\n", qPrintable(window.rowSummaryForTest().mid(0, 9).join(" ")));
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_DIAGREPORT_SHOT")) {
        QTimer::singleShot(3000, &window, [&window] {
            QTimer::singleShot(1200, &window, [] {
                for (QWidget *w : QApplication::topLevelWidgets())
                    if (w->isVisible() && qobject_cast<QDialog *>(w)) w->grab().save(qEnvironmentVariable("ETER_DIAGREPORT_SHOT"));
                QApplication::exit(0);
            });
            showDiagReport(&window, &window);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_SETTINGS_SHOT")) {
        // Fejlesztéshez: a Beállítások ablak egy lapja képként (ETER_SHOT_TAB: a lap neve).
        QTimer::singleShot(3000, &window, [&window] {
            auto *dlg = new SettingsDialog(&window);
            dlg->resize(1080, qEnvironmentVariableIntValue("ETER_SHOT_H") > 0 ? qEnvironmentVariableIntValue("ETER_SHOT_H") : 720);
            dlg->show();
            dlg->showPage(qEnvironmentVariable("ETER_SHOT_TAB", TR("Általános és hang")));
            QTimer::singleShot(800, dlg, [dlg] {
                dlg->grab().save(qEnvironmentVariable("ETER_SETTINGS_SHOT"));
                QApplication::exit(0);
            });
        });
    }
    if (qEnvironmentVariableIsSet("ETER_RCTL_TEST")) {
        // Fejlesztéshez: távoli vezérlés végponttól végpontig. A kód a code.txt-be, az ellenőrző szám a check.txt-be
        // kerül; az Éter magától jóváhagyja a párosítást, és bekapcsolja a Távoli élőt. ETER_RCTL_SECONDS után kilép.
        if (qEnvironmentVariableIsSet("ETER_RCTL_FILL")) {
            // A felület képeihez: a megadott fájlok a hangtárba és a playlistbe, néhány cart, és az első elem elindul.
            const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
            QVector<int> ids;
            const QStringList names{QStringLiteral("Üvegváros|Szél Anna"), QStringLiteral("Hajnali vonat|Kormorán Híd"),
                                    QStringLiteral("Lassú folyó|Holdkomp"), QStringLiteral("Csendes utca|Rézkulcs"),
                                    QStringLiteral("Papírsárkány|Napfolt"), QStringLiteral("Esti fény|Délibáb")};
            int k = 0;
            for (const QString &f : parser.positionalArguments()) {
                eter::Decoder dec;
                if (!dec.open(f.toStdString())) continue;
                Item it;
                it.categoryId = cat;
                it.path = QFileInfo(f).absoluteFilePath();
                const QStringList ta = names.value(k++ % names.size()).split(QLatin1Char('|'));
                it.title = ta.value(0);
                it.artist = ta.value(1);
                it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
                ids << db.addItem(it);
            }
            db.notifyItemsChanged();
            db.setSetting(QStringLiteral("station_name"), QStringLiteral("RÁDIÓ 1"));
            // ETER_RCTL_REPEAT: hányszor kerüljön a playlistbe (hosszú lista); ETER_RCTL_ITEMS: ennyi további elem a hangtárba.
            const int extraItems = qEnvironmentVariableIntValue("ETER_RCTL_ITEMS");
            for (int i = 0; i < extraItems && !ids.isEmpty(); ++i) {
                Item it = db.item(ids[i % ids.size()]);
                it.id = 0;
                it.title += QStringLiteral(" %1").arg(i + 1);
                const QString link = QDir::tempPath() + QStringLiteral("/eter-rctl-%1.wav").arg(i);     // a hangtárban egy fájl egyszer szerepel
                QFile::link(it.path, link);
                it.path = link;
                db.addItem(it);
            }
            if (extraItems) db.notifyItemsChanged();
            QVector<int> list;
            const int repeat = std::max(2, qEnvironmentVariableIntValue("ETER_RCTL_REPEAT"));
            for (int i = 0; i < repeat; ++i) list += ids;
            window.appendItems(list);
            int wall = db.cartwalls().isEmpty() ? db.addCartwall(QStringLiteral("Jinglek"), QStringLiteral("#f5a524")) : db.cartwalls().first().id;
            const char *labels[] = {"Station ID", "Időjárás", "Hírek intro", "Reklám ki", "Taps", "Sweeper"};
            const char *colors[] = {"#f5a524", "#5cb0ff", "#45d483", "#ff8f85", "#b99cff", "#3fd0b5"};
            for (int i = 0; i < 6 && !ids.isEmpty(); ++i) {
                Cart c;
                c.slot = i;
                c.itemId = ids[i % ids.size()];
                c.label = QString::fromUtf8(labels[i]);
                c.color = QString::fromLatin1(colors[i]);
                c.durationMs = 5000;
                db.setCart(wall, c);
            }
            QTimer::singleShot(1500, &window, [&window] { window.next(); });
        }
        QTimer::singleShot(4000, &window, [&window] {
            const QString dir = qEnvironmentVariable("ETER_RCTL_TEST");
            RemoteControl *rc = window.remoteControl();
            auto writeFile = [dir](const QString &name, const QString &text) {
                QFile f(dir + "/" + name);
                if (f.open(QIODevice::WriteOnly)) f.write(text.toUtf8());
            };
            QObject::connect(rc, &RemoteControl::pairingChanged, &window, [rc, writeFile] {
                if (rc->pairing().state == remotectl::Pairing::Requested) {
                    writeFile("check.txt", rc->pairing().check);
                    QTimer::singleShot(1500, rc, [rc] { rc->approvePairing(true); });
                }
                if (rc->pairing().state == remotectl::Pairing::Done) {
                    rc->setLive(!qEnvironmentVariableIsSet("ETER_RCTL_NOLIVE"));
                    std::printf("párosítva, Távoli élő bekapcsolva\n");
                    std::fflush(stdout);
                }
            });
            QObject::connect(rc, &RemoteControl::commandDone, &window, [dir](const QString &, const QString &what, bool) {
                if (!what.contains(QStringLiteral("5 mp"))) return;
                QTimer::singleShot(1200, [dir] {
                    for (QWidget *w : QApplication::topLevelWidgets())
                        if (w->objectName() == QLatin1String("remoteStopDialog") && w->isVisible()) w->grab().save(dir + "/stop.png");
                });
            });
            QString err;
            const QString code = rc->openPairing(QStringLiteral("Teszt PC"),
                                                 qEnvironmentVariableIsSet("ETER_RCTL_RIGHTS") ? qEnvironmentVariableIntValue("ETER_RCTL_RIGHTS")
                                                                                               : remotectl::View | remotectl::Playlist | remotectl::Live | remotectl::Stop, &err);
            std::printf("kód: %s %s\n", qPrintable(code), qPrintable(err));
            std::fflush(stdout);
            writeFile("code.txt", code);
            const int secs = qEnvironmentVariableIntValue("ETER_RCTL_SECONDS");
            QTimer::singleShot((secs > 0 ? secs : 60) * 1000, &window, [&window, rc, dir] {
                auto *dlg = new SettingsDialog(&window);
                dlg->resize(1080, 760);
                dlg->show();
                dlg->showPage(TR("Távoli vezérlés (böngésző)"));
                QApplication::processEvents();
                QTimer::singleShot(600, dlg, [dlg, rc, dir, &window] {
                    dlg->grab().save(dir + "/settings.png");
                    window.grab().save(dir + "/main.png");
                    std::printf("napló:\n");
                    const auto log = rc->log();
                    for (int i = log.size() - 1; i >= 0; --i)
                        std::printf("  %s %-10s %s %s\n", qPrintable(log[i].at.toString("HH:mm:ss")), qPrintable(log[i].device),
                                    log[i].ok ? "  " : "✕ ", qPrintable(log[i].what));
                    std::printf("playlist: %s\n", qPrintable(window.rowSummaryForTest().mid(0, 8).join(" ")));
                    std::fflush(stdout);
                    QApplication::exit(0);
                });
            });
        });
    }
    if (qEnvironmentVariableIsSet("ETER_DBL_TEST")) {
        // Fejlesztéshez: a playlist dupla kattintása „jelölés következőnek” beállítással (az ETER_TRANS_TEST playlistjével).
        QTimer::singleShot(5000, &window, [&window] {
            QSettings().setValue("playlist/doubleClick", "next");
            std::printf("előtte:\n%s\n", qPrintable(window.rowSummaryForTest().mid(0, 12).join("\n")));
            PlaylistTable *table = nullptr;
            for (PlaylistTable *t : window.findChildren<PlaylistTable *>())
                if (!table || t->rowCount() > table->rowCount()) table = t;
            // a hatodik látható elemsor
            int hit = -1, n = 0;
            for (int v = 0; v < table->rowCount() && hit < 0; ++v)
                if (table->rowHeight(v) > 30 && ++n == 6) hit = v;
            std::printf("dupla kattintás a %d. sorra (%d sor)\n", hit, table->rowCount());
            for (int v = 0; v < std::min(8, table->rowCount()); ++v) std::printf("  sor %d: %d px\n", v, table->rowHeight(v));
            emit table->cellDoubleClicked(hit, 0);
            QApplication::processEvents();
            std::printf("utána:\n%s\n", qPrintable(window.rowSummaryForTest().mid(0, 12).join("\n")));
            QSettings().setValue("playlist/doubleClick", "load");
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_UPDATE_SHOT")) {
        // Fejlesztéshez: a frissítés jelzése és ablaka (ETER_UPDATE_URL: helyi tesztszerver, ETER_UPDATE_DELAY_MS).
        QTimer::singleShot(4000, &window, [&window] {
            const QString dir = qEnvironmentVariable("ETER_UPDATE_SHOT");
            UpdateCheck *uc = window.updateCheck();
            std::printf("frissítés: %s %s\n", uc && uc->hasUpdate() ? "van" : "nincs", uc ? qPrintable(uc->latest().version) : "");
            window.grab().save(dir + "/update-statusbar.png");
            window.showUpdateDialog();
            QApplication::processEvents();
            if (auto *d = window.findChild<QDialog *>("updateDialog")) d->grab().save(dir + "/update-dialog.png");
            auto *dlg = new SettingsDialog(&window);
            dlg->resize(1000, 900);
            dlg->show();
            QApplication::processEvents();
            if (qEnvironmentVariableIsSet("ETER_SHOT_TALK"))               // a beszédfelvétel beállításai (Adásrögzítés lap)
                if (auto *nav = dlg->findChild<QListWidget *>("settingsNav"))
                    for (int t = 0; t < nav->count(); ++t)
                        if (nav->item(t)->text() == QStringLiteral("Logger") || nav->item(t)->text() == QStringLiteral("Recording")) nav->setCurrentRow(t);
            QApplication::processEvents();
            if (auto *box = dlg->findChild<QCheckBox *>(qEnvironmentVariableIsSet("ETER_SHOT_TALK") ? "talkEnabled" : "updateEnabled")) {
                // a lap aljáig görgetve
                for (QScrollArea *sa : dlg->findChildren<QScrollArea *>())
                    if (sa->isVisible()) sa->ensureWidgetVisible(box);
            }
            QApplication::processEvents();
            dlg->grab().save(dir + "/update-settings.png");
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_PAGESIZE_TEST")) {
        // Fejlesztéshez: a lejátszó panel magassága az Ütemező fülre és vissza váltás után sem változik (a váltások között
        // az eseményhurok fut, mint kattintásnál).
        QTimer::singleShot(1500, &window, [&window] {
            const QStringList wh = qEnvironmentVariable("ETER_PAGESIZE_TEST").split('x');
            if (wh.size() == 2) window.resize(wh[0].toInt(), wh[1].toInt());
        });
        QTimer::singleShot(2000, &window, [&window] {
            // Mintha a felső és az alsó panelsor közti elválasztót felhúznák: a playlist magasabb, a lejátszó a legkisebb.
            QDockWidget *pl = window.dock("playlist");
            window.resizeDocks({pl}, {2000}, Qt::Vertical);
        });
        auto report = [&window](const char *what) {
            QString s;
            for (const char *k : {"player", "strip", "control", "clock", "playlist", "library", "cart"})
                if (QDockWidget *d = window.dock(k); d && d->isVisible()) s += QStringLiteral(" %1=%2").arg(k).arg(d->height());
            std::printf("%s:%s\n", what, qPrintable(s));
            std::fflush(stdout);
        };
        QTimer::singleShot(2500, &window, [report] { report("előtte"); });
        for (int i = 0; i < 3; ++i) {
            QTimer::singleShot(3000 + i * 1200, &window, [&window] { window.showPage(1); });
            QTimer::singleShot(3600 + i * 1200, &window, [&window, report, i] {
                window.showPage(0);
                QTimer::singleShot(300, &window, [report, i] { report(qPrintable(QStringLiteral("%1. oda-vissza után").arg(i + 1))); });
            });
        }
        QTimer::singleShot(7500, &window, [] { QApplication::exit(0); });
    }
    if (qEnvironmentVariableIsSet("ETER_DOCKRIGHT_TEST")) {
        // Fejlesztéshez: a playlist panel a jobb szélre dokkolva (teljes magasság), a ⌂ gomb és a Home billentyű.
        QTimer::singleShot(1500, &window, [&window] {
            window.resize(1600, 1000);
            QDockWidget *pl = window.dock("playlist");
            window.addDockWidget(Qt::RightDockWidgetArea, pl);
            window.resizeDocks({pl}, {560}, Qt::Horizontal);
            QApplication::processEvents();
            QTimer::singleShot(600, &window, [&window, pl] {
                std::printf("playlist: terület=%d y=%d magasság=%d szélesség=%d · sarok: %d · központi: %s\n", int(window.dockWidgetArea(pl)), pl->geometry().y(), pl->height(), pl->width(),
                            int(window.corner(Qt::TopRightCorner)), window.centralWidget()->isVisible() ? "látszik" : "rejtve");
                auto *table = pl->findChild<QTableWidget *>();
                table->verticalScrollBar()->setValue(table->verticalScrollBar()->maximum());
                QApplication::processEvents();
                std::printf("legörgetve: %d\n", table->verticalScrollBar()->value());
                if (auto *home = pl->findChild<QAbstractButton *>("playlistHome")) home->click();
                QApplication::processEvents();
                std::printf("⌂ után: %d\n", table->verticalScrollBar()->value());
                table->verticalScrollBar()->setValue(table->verticalScrollBar()->maximum());
                QKeyEvent k(QEvent::KeyPress, Qt::Key_Home, Qt::NoModifier);
                QApplication::sendEvent(table, &k);
                QApplication::processEvents();
                std::printf("Home után: %d\n", table->verticalScrollBar()->value());
                window.grab().save(qEnvironmentVariable("ETER_DOCKRIGHT_TEST") + "/playlist-jobbra.png");
                std::fflush(stdout);
                QApplication::exit(0);
            });
        });
    }
    if (qEnvironmentVariableIsSet("ETER_ADJUST_TEST")) {
        // Fejlesztéshez: a pontos időre igazítás a zenei folyam szabályaival (tempó ±8%, hangnem: csak illő). 13:50-kor
        // egy 6 perces szám (120 BPM, 8A), 14:00-kor fix station ID, utána egy 120 BPM, 8A szám: 4 perc hiányzik.
        // Jelöltek: illő (122 BPM, 8A/9A) 3:10, 3:40, 4:05; csak tempó illik (121 BPM, 3B) 4:00; semmi (90 BPM, 8A) 4:00.
        // ETER_ADJUST_HARD=1: az illő 4:05 nélkül (az illők közül egyik sem ad elfogadható időt).
        const QString dir = qEnvironmentVariable("ETER_ADJUST_TEST");
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int ids = db.addCategory(QStringLiteral("Station ID"), "jingle", "#a371f7");
        int n = 0;
        auto add = [&](int cat, const QString &title, double bpm, const char *key, qint64 ms) {
            Item it;
            it.categoryId = cat;
            it.path = dir + QStringLiteral("/a%1.mp3").arg(n++);
            QFile::link(dir + QStringLiteral("/len%1.mp3").arg(ms), it.path);
            it.title = title;
            it.artist = title;
            it.bpm = bpm;
            it.musicKey = mkey::parse(QString::fromLatin1(key));
            it.durationMs = ms + 3000;     // airMs = a hossz − 3 mp alapértelmezett kiúszás
            return db.addItem(it);
        };
        const int prev = add(music, "Előző", 120, "8A", 360000);
        const int next = add(music, "Következő", 120, "8A", 200000);
        add(music, "Illő 3:10", 122, "8A", 190000);
        add(music, "Illő 3:40", 122, "9A", 220000);
        if (!qEnvironmentVariableIsSet("ETER_ADJUST_HARD")) add(music, "Illő 4:05", 122, "8A", 245000);
        add(music, "Csak tempó 4:00", 121, "3B", 240000);
        add(music, "Semmi 4:00", 90, "8A", 240000);
        const int sid = add(ids, "Station ID", 0, "", 5000);
        db.setSetting("rule_bpm_jump_pct", "8");
        db.setSetting("rule_key", "2");
        db.setSetting("artist_separation_min", "0");
        db.setSetting("title_separation_min", "0");
        db.setSetting("fix_fill_category", QString::number(music));
        const QDate today = eter::now().date();
        const int p13 = db.playlistFor(today, 13), p14 = db.playlistFor(today, 14);
        db.addEntry(p13, prev, "scheduler", -1);
        if (qEnvironmentVariableIsSet("ETER_ADJUST_APPLY")) {
            // Túlcsordulás: most indul 5 db 4 perces szám, a fix Station ID 10 perc múlva van (10 perc a többlet).
            // Elvárt: a terv kivesz elemeket, és azok „kihagyva” (4) állapotú sorként a listában maradnak.
            const QDateTime t0 = eter::now();
            const int pl = db.playlistFor(t0.date(), t0.time().hour());
            const QTime ft = t0.addSecs(600).time();
            const int songs = qEnvironmentVariableIntValue("ETER_ADJUST_COUNT") > 0 ? qEnvironmentVariableIntValue("ETER_ADJUST_COUNT") : 5;
            // ETER_ADJUST_JINGLES=1: minden szám után egy jingle, a második után egy reklám is (ennek maradnia kell).
            const bool jingles = qEnvironmentVariableIsSet("ETER_ADJUST_JINGLES");
            const int adCat = jingles ? db.addCategory(QStringLiteral("Reklám"), "ad", "#f5a524") : 0;
            for (int i = 0; i < songs; ++i) {
                db.addEntry(pl, add(music, QStringLiteral("Szám %1").arg(i + 1), 100, "1A", 243000), "scheduler", -1);
                if (jingles) db.addEntry(pl, add(ids, QStringLiteral("Jingle %1").arg(i + 1), 0, "", 5000), "scheduler", -1);
                if (jingles && i == 1) db.addEntry(pl, add(adCat, QStringLiteral("Reklám"), 0, "", 5000), "scheduler", -1);
            }
            db.addEntry(pl, sid, "scheduler", ft.minute() * 60 + ft.second());
            db.addEntry(pl, next, "scheduler", -1);
            // ETER_ADJUST_LIB=N: N további szám a hangtárban; ETER_ADJUST_TAIL=N: N szám a fix pont utáni órákban
            // (a nagy lista sebességének méréséhez).
            for (int i = 0; i < qEnvironmentVariableIntValue("ETER_ADJUST_LIB"); ++i)
                add(music, QStringLiteral("Tár %1").arg(i), 100 + i % 40, i % 2 ? "8A" : "9A", 180000 + (i * 7919) % 120000);
            for (int i = 0; i < qEnvironmentVariableIntValue("ETER_ADJUST_TAIL"); ++i) {
                const QDateTime h = t0.addSecs(3600 * (1 + i / 15));
                db.addEntry(db.playlistFor(h.date(), h.time().hour()), add(music, QStringLiteral("Utána %1").arg(i), 100, "1A", 240000), "scheduler", -1);
            }
            db.notifyItemsChanged();
            window.reloadPlaylistForTest();
            QTimer::singleShot(1500, &window, [&window] {
                QElapsedTimer et;
                et.start();
                std::printf("%s\n", qPrintable(window.adjustReportForTest().left(300)));
                std::printf("terv: %lld ms\n", (long long)et.restart());
                std::printf("%s\n", qPrintable((qEnvironmentVariableIsSet("ETER_ADJUST_SKIPALL") ? window.skipUntilFixForTest()
                                                                                            : window.applyAdjustForTest()).left(300)));
                std::printf("igazítás: %lld ms\n", (long long)et.restart());
                {
                    QStringList before, after;
                    for (int i = 0; i < window.rowCountForTest(); ++i)
                        if (window.rowStateForTest(i) != 4) before << window.rowTitleForTest(i);
                    window.reloadPlaylistForTest();
                    for (int i = 0; i < window.rowCountForTest(); ++i)
                        if (window.rowStateForTest(i) != 4) after << window.rowTitleForTest(i);
                    // az újratöltés csak a várakozó sorokat hozza: a lista vége egyezzen
                    std::printf("sorrend az adatbázisban: %s\n", before.mid(before.size() - after.size()) == after ? "egyezik" : "ELTÉR");
                    if (before.mid(before.size() - after.size()) != after)
                        std::printf("  előtte: %s\n  utána: %s\n", qPrintable(before.mid(0, 14).join(", ")), qPrintable(after.mid(0, 14).join(", ")));
                }
                std::fflush(stdout);
                QApplication::exit(0);
            });
        } else {
        db.addEntry(p14, sid, "scheduler", 0);
        db.addEntry(p14, next, "scheduler", -1);
        db.notifyItemsChanged();
        window.reloadPlaylistForTest();
        QTimer::singleShot(1500, &window, [&window] {
            std::printf("%s\n", qPrintable(window.adjustReportForTest()));
            std::fflush(stdout);
            QApplication::exit(0);
        });
        }
    }
    if (qEnvironmentVariableIsSet("ETER_SWEEP_TEST")) {
        // Fejlesztéshez: sweeper csak intróra. ETER_SWEEP_TEST = a song.mp3 és a jingle.mp3 mappája. Hat hely, mindegyik
        // előtt sweeper; a páros dalnak 8 mp intrója van, a páratlannak nincs. ETER_SWEEP_OFF=1: a szabály kikapcsolva.
        const QString dir = qEnvironmentVariable("ETER_SWEEP_TEST");
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int sweepers = db.addCategory(QStringLiteral("Sweeper"), "jingle", "#f5a524");
        for (int i = 0; i < 6; ++i) {
            Item it;
            it.categoryId = music;
            it.path = dir + QStringLiteral("/dal%1.mp3").arg(i);
            QFile::link(dir + "/song.mp3", it.path);
            it.title = QStringLiteral("Dal %1 (%2)").arg(i + 1).arg(i % 2 ? QStringLiteral("intró nélkül") : QStringLiteral("8 mp intró"));
            it.artist = QStringLiteral("Előadó %1").arg(i + 1);
            it.durationMs = 180000;
            const int id = db.addItem(it);
            if (i % 2 == 0) db.setItemIntro(id, 8000);
        }
        for (int i = 0; i < 3; ++i) {
            Item it;
            it.categoryId = sweepers;
            it.path = dir + QStringLiteral("/sw%1.mp3").arg(i);
            QFile::link(dir + "/jingle.mp3", it.path);
            it.title = QStringLiteral("Sweeper %1").arg(i + 1);
            it.durationMs = 4000;
            db.addItem(it);
        }
        const int clock = db.addClock(QStringLiteral("Óra"), "#f5a524");
        for (int i = 0; i < 6; ++i) {
            ClockSlot s;
            s.clockId = clock;
            s.type = "category";
            s.categoryId = music;
            s.sweeperCategoryId = sweepers;
            db.addSlot(s);
        }
        for (int d = 0; d < 7; ++d)
            for (int h = 0; h < 24; ++h) db.setGrid(d, h, clock);
        db.setSetting("artist_separation_min", "0");
        db.setSetting("title_separation_min", "0");
        db.setSetting("generate_ahead_hours", "1");
        if (qEnvironmentVariableIsSet("ETER_SWEEP_OFF")) db.setSetting("sweeper_intro_only", "0");
        db.notifyItemsChanged();
        QTimer::singleShot(1500, &window, [&db] {
            QStringList out;
            for (const Entry &e : db.pendingEntries()) {
                if (out.size() >= 12) break;
                out << (e.overlay ? QStringLiteral("  ↝ %1 (ráfektetve)").arg(e.item.title) : QStringLiteral("%1").arg(e.item.title));
            }
            std::printf("%s\n", qPrintable(out.join("\n")));
            std::fflush(stdout);
            if (!qEnvironmentVariableIsSet("ETER_SWEEP_SWITCH")) {
                QApplication::exit(0);
                return;
            }
            // A szabály menet közben bekapcsolva: a lejátszás előtti őr önállóvá teszi az intró nélküli számok sweeperét.
            db.setSetting("sweeper_intro_only", "1");
            QTimer::singleShot(1500, qApp, [&db] {
                std::printf("-- bekapcsolás után:\n");
                int n = 0;
                for (const Entry &e : db.pendingEntries()) {
                    if (++n > 12) break;
                    std::printf("%s\n", qPrintable(e.overlay ? QStringLiteral("  ↝ %1 (ráfektetve)").arg(e.item.title) : e.item.title));
                }
                std::fflush(stdout);
                QApplication::exit(0);
            });
        });
    }
    if (qEnvironmentVariableIsSet("ETER_WIZARD_TEST")) {
        // Fejlesztéshez: az első beállítás varázsló lépései képként (ETER_WIZARD_TEST = mappa), majd a befejezés.
        QTimer::singleShot(800, &window, [&window, &db] {
            const QString dir = qEnvironmentVariable("ETER_WIZARD_TEST");
            std::printf("indításkor futna: %s\n", FirstStartWizard::shouldRunAtStart(&db) ? "igen" : "nem");
            auto *w = new FirstStartWizard(&window, &db, &window);
            FirstStartWizard::State st = w->state();
            st.players = 2;
            st.folders = {QStringLiteral("/zene/pop"), QStringLiteral("/zene/arculat")};
            st.loggerOn = true;
            st.loggerForever = true;
            w->setStateForTest(st);
            w->show();
            for (int i = 0; i < 6; ++i) {
                w->goForTest(i);
                QApplication::processEvents();
                w->grab().save(dir + QStringLiteral("/wizard-%1.png").arg(i + 1));
            }
            std::printf("%s\n", qPrintable(w->summaryForTest()));
            st.folders.clear();
            w->setStateForTest(st);
            w->finishForTest();
            std::printf("lejátszók: %d, kategóriák: %d, logger: %s/%d, varázsló kész: %s, indításkor újra: %s\n", window.playerCount(),
                        int(db.categories().size()), QSettings().value("logger/enabled").toBool() ? "be" : "ki",
                        QSettings().value("logger/days").toInt(), QSettings().value("wizard/done").toBool() ? "igen" : "nem",
                        FirstStartWizard::shouldRunAtStart(&db) ? "igen" : "nem");
            std::fflush(stdout);
            QApplication::exit(0);
        });
        return app.exec();
    }
    if (qEnvironmentVariableIsSet("ETER_PLAYERS2_TEST")) {
        // Fejlesztéshez: kétlejátszós mód (ETER_PLAYERS2_TEST = mappa, benne Dal0..Dal4.mp3).
        const QString dir = qEnvironmentVariable("ETER_PLAYERS2_TEST");
        const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        QVector<int> ids;
        for (int k = 0; k < 5; ++k) {
            Item it;
            it.categoryId = cat;
            it.path = dir + QStringLiteral("/Dal%1.mp3").arg(k);
            it.title = QStringLiteral("Dal%1").arg(k);
            it.durationMs = 25000;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        window.setPlayerCount(3);
        window.appendItems(ids);
        window.setMode(MainWindow::Assist);
        auto show = [&window](const char *what) {
            QStringList ps;
            for (int i = 0; i < 3; ++i) {
                PlayerWidget *p = window.playerWidget(i);
                ps << QStringLiteral("%1:%2%3").arg(QChar('A' + i))
                          .arg(p->isLoaded() ? QFileInfo(p->path()).completeBaseName() : QStringLiteral("–"))
                          .arg(p->isPlaying() ? QStringLiteral("▶") : QString());
            }
            std::printf("%-30s %s | mixer: %s\n", what, qPrintable(ps.join(QStringLiteral("  "))), qPrintable(window.mixer()->debugText()));
            std::fflush(stdout);
        };
        QTimer::singleShot(800, &window, [&window, show] {
            show("3 lejátszó, betöltve:");
            window.setPlayerCount(2);
            show("2-re váltva:");
            window.next();
        });
        QTimer::singleShot(2000, &window, [&window, show] { show("next (A szól):"); window.next(); });
        QTimer::singleShot(6000, &window, [&window, show] { show("next (B szól, A kiúszott):"); window.next(); });
        QTimer::singleShot(10000, &window, [&window, show] { show("next (újra A):"); window.setPlayerCount(3); });
        QTimer::singleShot(10600, &window, [&window, show] {
            show("3-ra vissza:");
            std::printf("beállítás: %d\n", QSettings().value("players/count").toInt());
            QApplication::exit(0);
        });
        return app.exec();
    }
    if (qEnvironmentVariableIsSet("ETER_ASSISTMIX_TEST")) {
        // Fejlesztéshez: asszisztált módban a kézzel beállított átmenet magától indul, a többi elem vár.
        // ETER_ASSISTMIX_TEST = mappa, benne Dal0..Dal2.mp3 (25 mp-esek); ETER_ASSISTMIX_OFF: a beállítás kikapcsolva.
        const QString dir = qEnvironmentVariable("ETER_ASSISTMIX_TEST");
        const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        QVector<int> ids;
        for (int k = 0; k < 3; ++k) {
            Item it;
            it.categoryId = cat;
            it.path = dir + QStringLiteral("/Dal%1.mp3").arg(k);
            it.title = QStringLiteral("Dal%1").arg(k);
            it.durationMs = 25000;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        window.appendItems(ids);
        const QVector<Entry> entries = db.pendingEntries();
        Transition t;
        t.fromEntryId = entries[0].id;
        t.toEntryId = entries[1].id;
        t.mixOutMs = 3000;
        t.outEndMs = 5000;
        t.fadeOutMs = 2000;
        db.saveTransition(t);
        db.setSetting("assist_auto_transitions", qEnvironmentVariableIsSet("ETER_ASSISTMIX_OFF") ? "0" : "1");
        window.reloadMixSettings();
        if (qEnvironmentVariableIsSet("ETER_ASSISTMIX_EDITOR")) window.setAutoMixForTest(false);   // a mentett átmenet érvényes
        window.reloadPlaylistForTest();
        window.setMode(MainWindow::Assist);
        QTimer::singleShot(500, &window, [&window] { window.next(); });
        for (int ms : {2000, 4500, 8000, 27000, 31000})
            QTimer::singleShot(ms, &window, [&window, ms] {
                std::printf("%5.1f mp: %s\n", ms / 1000.0, qPrintable(window.playersForTest()));
                std::fflush(stdout);
            });
        QTimer::singleShot(31500, &window, [] { QApplication::exit(0); });
        return app.exec();
    }
    if (qEnvironmentVariableIsSet("ETER_MICFADER_TEST")) {
        // Fejlesztéshez: a mikrofon MIDI-fadere (tanítás, majd fel- és lehúzás).
        QTimer::singleShot(500, &window, [&window] {
            MidiControl *mc = window.midiControl();
            auto cc = [mc, &window](int value, const char *what) {
                mc->inject(midi::Message{0xB0, 9, uint8_t(value)});
                QApplication::processEvents();
                std::printf("%-26s mikrofon: %s\n", what, window.micOn() ? "BE" : "ki");
            };
            mc->startLearn(QStringLiteral("fstart_mic"));
            cc(0, "tanítás (lent)");
            std::printf("hozzárendelés: %s\n", qPrintable(MidiControl::describe(mc->binding(QStringLiteral("fstart_mic")))));
            cc(3, "kicsit (a küszöb alatt)");
            cc(40, "felhúzva");
            cc(127, "teljesen fent");
            cc(2, "lehúzva");
            cc(90, "újra fel");
            mc->setBinding(QStringLiteral("fstart_mic"), QString());
            QApplication::exit(0);
        });
        return app.exec();
    }
    if (qEnvironmentVariableIsSet("ETER_MULTICAT_TEST")) {
        // Fejlesztéshez: egy elem több kategóriában (további kategóriák).
        const int zene = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int unnepi = db.addCategory(QStringLiteral("Ünnepi"), "music", "#f5a524");
        QVector<int> ids;
        for (int k = 0; k < 4; ++k) {
            Item it;
            it.categoryId = zene;
            it.path = QStringLiteral("/x/dal%1.mp3").arg(k);
            it.title = QStringLiteral("Dal%1").arg(k);
            it.durationMs = 200000;
            ids << db.addItem(it);
        }
        auto inCat = [&db](int cat) {
            QStringList t;
            for (const Item &it : db.items())
                if (it.inCategory(cat)) t << it.title;
            return t.join(QLatin1Char(','));
        };
        db.addItemsToCategory({ids[1], ids[2]}, unnepi);
        db.addItemsToCategory({ids[1]}, unnepi);           // kétszer: nem duplikál
        db.addItemsToCategory({ids[0]}, zene);             // a fő kategóriájába: semmi
        std::printf("Zene: %s | Ünnepi: %s | Dal1 további: %d | számláló: %d\n", qPrintable(inCat(zene)), qPrintable(inCat(unnepi)),
                    int(db.item(ids[1]).extraCategories.size()), db.extraCategoryCounts().value(unnepi));
        LibraryModel model(&db);
        model.setFilter(unnepi, QString());
        std::printf("hangtár szűrő (Ünnepi): %d sor\n", model.rowCount());
        db.setItemsCategory({ids[2]}, unnepi);              // fő kategória lesz: a további kategóriából kikerül
        std::printf("Dal2 fő: Ünnepi, további: %d\n", int(db.item(ids[2]).extraCategories.size()));
        db.removeItemsFromCategory({ids[1]}, unnepi);
        std::printf("kivétel után Ünnepi: %s\n", qPrintable(inCat(unnepi)));
        db.setItemExtraCategories(ids[3], {unnepi, zene});
        std::printf("Dal3 (szerkesztő): további: %d (a fő Zene kimarad)\n", int(db.item(ids[3]).extraCategories.size()));
        db.setItemsCategory({ids[2]}, zene);
        std::printf("törlés: %s\n", db.deleteCategory(unnepi) ? "ok" : "nem sikerült");
        std::printf("kategória törlése után Dal3 további: %d\n", int(db.item(ids[3]).extraCategories.size()));
        return 0;
    }
    if (qEnvironmentVariableIsSet("ETER_ITEMSCACHE_TEST")) {
        // Fejlesztéshez: a hangtár gyorsítótára (Database::items) a saját és a más kapcsolat változását is észreveszi.
        const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        Item it;
        it.categoryId = cat;
        it.title = QStringLiteral("Első");
        it.path = QStringLiteral("/x/elso.mp3");
        it.durationMs = 1000;
        const int id = db.addItem(it);
        auto title = [&db, id] {
            for (const Item &x : db.items()) if (x.id == id) return x.title;
            return QStringLiteral("?");
        };
        std::printf("kezdet: %s\n", qPrintable(title()));
        std::printf("újra (gyorsítótárból): %s\n", qPrintable(title()));
        db.setItemTitleArtist(id, QStringLiteral("Második"), QStringLiteral("Valaki"));
        std::printf("saját kapcsolat módosítása után: %s\n", qPrintable(title()));
        {
            QSqlDatabase other = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), QStringLiteral("masik"));
            other.setDatabaseName(dbPath);
            other.open();
            QSqlQuery q(other);
            q.exec(QStringLiteral("UPDATE items SET title = 'Harmadik' WHERE id = %1").arg(id));
        }
        QSqlDatabase::removeDatabase(QStringLiteral("masik"));
        std::printf("másik kapcsolat módosítása után: %s\n", qPrintable(title()));
        return 0;
    }
    if (qEnvironmentVariableIsSet("ETER_GROUPS_TEST")) {
        // Fejlesztéshez: előadócsoportok. Az elválasztás és a MusicBrainz-javaslat (ETER_MB_URL = kamu szerver).
        const QString g = QStringLiteral("Queen; Freddie Mercury; Brian May\n# megjegyzés\nWham!; George Michael\nBrian May; Smile");
        const QString sp = artists::defaultSeparators();
        for (const char *a : {"Queen", "Freddie Mercury", "freddie mercury feat. David Bowie", "Smile", "George Michael", "Wham!", "Ismeretlen"})
            std::printf("„%s” → %s\n", a, qPrintable(artists::split(QString::fromUtf8(a), sp, g).join(" | ")));
        std::printf("csoportok nélkül: %s\n", qPrintable(artists::split("Freddie Mercury", sp).join(" | ")));
        auto *dlg = new ArtistGroupsDialog(&db, nullptr);
        dlg->setTextForTest(QStringLiteral("Test Band\nMásik; Valaki"));
        QTimer::singleShot(100, dlg, [dlg] { dlg->suggestForTest(); });
        QTimer::singleShot(4500, [dlg] {
            std::printf("szöveg:\n%s\nállapot: %s\n", qPrintable(dlg->textForTest()), qPrintable(dlg->statusForTest()));
            std::fflush(stdout);
            QApplication::exit(0);
        });
        return app.exec();
    }
    if (qEnvironmentVariableIsSet("ETER_NOTE_TEST")) {
        // Fejlesztéshez: jegyzetsor műveletei (ETER_NOTE_TEST = mappa, benne Dal0..Dal4.mp3).
        const QString dir = qEnvironmentVariable("ETER_NOTE_TEST");
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        QVector<int> songs;
        for (int k = 0; k < 5; ++k) {
            Item it;
            it.categoryId = music;
            it.path = dir + QStringLiteral("/Dal%1.mp3").arg(k);
            it.title = QStringLiteral("Dal%1").arg(k + 1);
            it.durationMs = 20000;
            songs << db.addItem(it);
        }
        db.notifyItemsChanged();
        const QDateTime now = eter::now().addSecs(3600);
        int key = 0;
        const int pl = db.playlistFor(now.date(), now.time().hour(), &key);
        for (int id : songs) db.addEntry(pl, id, "manual", -1);
        window.reloadPlaylistForTest();
        QTimer::singleShot(500, &window, [&window] {
            std::printf("%s\n", qPrintable(window.noteTestForTest()));
            std::fflush(stdout);
            QApplication::exit(0);
        });
        return app.exec();
    }
    if (qEnvironmentVariableIsSet("ETER_GAP2_TEST")) {
        // Fejlesztéshez: két fix elem egymás után, köztük hiány (mint egy negyedóránkénti azonosító), kitöltés bekapcsolva.
        // ETER_GAP2_TEST = mappa (song1.mp3, jingle.wav). A fix elemek +25 mp és +95 mp; a kitöltésnek még az első fix
        // elem lejátszása előtt be kell tennie a számokat a második elé.
        const QString dir = qEnvironmentVariable("ETER_GAP2_TEST");
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int jingles = db.addCategory(QStringLiteral("Jingle"), "jingle", "#f5a524");
        static QTemporaryDir copies;
        QVector<int> songs;
        for (int k = 0; k < 8; ++k) {
            Item it;
            it.categoryId = music;
            it.path = copies.filePath(QStringLiteral("s%1.mp3").arg(k));
            QFile::link(dir + "/song1.mp3", it.path);
            it.title = QStringLiteral("Dal%1").arg(k + 1);
            it.artist = QStringLiteral("Előadó %1").arg(k + 1);
            eter::Decoder dec;
            if (dec.open(it.path.toStdString())) it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            songs << db.addItem(it);
        }
        Item j;
        j.categoryId = jingles;
        j.path = dir + "/jingle.wav";
        j.title = "Sweeper";
        j.durationMs = 3000;
        const int jid = db.addItem(j);
        db.notifyItemsChanged();
        db.setSetting("fix_gap_fill", "1");
        db.setSetting("fix_fill_category", QString::number(music));
        const QDateTime now = eter::now();
        int key = 0;
        const QDateTime at = now.addSecs(95);
        const int pl = db.playlistFor(at.date(), at.time().hour(), &key);
        auto off = [](const QDateTime &t) { return t.time().minute() * 60 + t.time().second(); };
        db.addEntry(pl, jid, "manual", off(now.addSecs(25)));
        db.addEntry(pl, jid, "manual", off(at));
        window.reloadPlaylistForTest();
        window.setMode(MainWindow::Auto);
        for (int s : {5, 12, 20, 40}) QTimer::singleShot(s * 1000, &window, [&window, s] {
            std::printf("+%d mp: %s\n  %s\n", s, qPrintable(window.rowSummaryForTest().join(" ")), qPrintable(window.fixDebug()));
            std::fflush(stdout);
        });
        QTimer::singleShot(41000, [] { QApplication::exit(0); });
        return app.exec();
    }
    if (qEnvironmentVariableIsSet("ETER_REQFIT_TEST")) {
        // Fejlesztéshez: a weboldali kérés a fix idejű elem előtt csak akkor kap helyet, ha végig elfér. Lista: S1 3 perc,
        // S2 3 perc, FIX1 (+9 perc), S3, FIX2 (+16 perc), S4. Kérések: 2 és 4 perces (az elején elfér, a mögötte álló számokat a fix pont igazítása veszi ki), 12 perces (FIX2 alá).
        const int music = db.addCategory(QStringLiteral("Music"), "music", "#5cb0ff");
        const int jingles = db.addCategory(QStringLiteral("Jingle"), "jingle", "#f5a524");
        auto add = [&db](int cat, const QString &title, int secs) {
            Item it;
            it.categoryId = cat;
            it.path = QStringLiteral("%1/%2.mp3").arg(qEnvironmentVariable("ETER_REQFIT_TEST"), title);
            it.title = title;
            it.durationMs = secs * 1000;
            return db.addItem(it);
        };
        const int s1 = add(music, "S1", 180), s2 = add(music, "S2", 180), f1 = add(jingles, "FIX1", 10), s3 = add(music, "S3", 240),
                  f2 = add(jingles, "FIX2", 10), s4 = add(music, "S4", 180);
        const int r2 = add(music, "Kerés2perc", 120), r4 = add(music, "Kerés4perc", 240), r12 = add(music, "Kerés12perc", 720);
        const QDateTime t0 = eter::now();
        int key = 0;
        const QDateTime tp = t0.addSecs(17 * 60);               // a fix időpontok ugyanabba az órába essenek
        const int pl = db.playlistFor(tp.date(), tp.time().hour(), &key);
        auto off = [&t0](int s) { const QTime t = t0.addSecs(s).time(); return t.minute() * 60 + t.second(); };
        if (qEnvironmentVariableIsSet("ETER_REQFIT_JINGLE")) db.addEntry(pl, add(jingles, "J0", 8), QStringLiteral("manual"));   // nem fix jingle elöl: a kérés mögé kerül
        db.addEntry(pl, s1, QStringLiteral("manual"));
        db.addEntry(pl, s2, QStringLiteral("manual"));
        db.addEntry(pl, f1, QStringLiteral("manual"), off(9 * 60));
        db.addEntry(pl, s3, QStringLiteral("manual"));
        db.addEntry(pl, f2, QStringLiteral("manual"), off(16 * 60));
        db.addEntry(pl, s4, QStringLiteral("manual"));
        window.reloadPlaylistForTest();
        QTimer::singleShot(1500, &window, [&window, r2, r4, r12] {
            window.refreshTableForTest();
            std::printf("%s\n", qPrintable(window.rowSummaryForTest().join(" ")));
            for (int id : {r2, r4, r12}) {
                bool moved = false;
                const int at = window.requestIndexForTest(id, &moved);
                std::printf("kérés %d → index %d, áthelyezve: %d\n", id, at, moved);
            }
            QApplication::exit(0);
        });
        return app.exec();
    }
    if (qEnvironmentVariableIsSet("ETER_TALK_TEST")) {
        // Fejlesztéshez: a beszédfelvétel állapotgépe szintetikus hanggal (a mappa az env értéke).
        const QString dir = qEnvironmentVariable("ETER_TALK_TEST");
        TalkRecorder::Config c;
        c.enabled = true;
        c.folder = dir;
        TalkRecorder rec;
        rec.configure(c);
        auto feedSecs = [&](double secs, bool tone, bool gate, bool startNow = false) {
            const int chunk = eter::kRate / 10;
            for (int n = 0; n < int(secs * 10); ++n) {
                std::vector<float> b(size_t(chunk) * 2, 0.0f);
                if (tone)
                    for (int i = 0; i < chunk; ++i) b[size_t(i) * 2] = b[size_t(i) * 2 + 1] = 0.2f * std::sin(float(i) * 0.05f);
                rec.feed(b.data(), chunk, gate, startNow && n == 0);
            }
        };
        feedSecs(2, false, true);      // csend: nem indul
        feedSecs(3, true, true);       // beszéd 3 mp: felvétel #1
        feedSecs(5, false, true);      // 4 mp csend után lezár
        feedSecs(1, true, true);       // 1 mp: túl rövid, eldobódik
        feedSecs(5, false, true);
        feedSecs(3, true, false);      // feltétel nem teljesül (zene szól): nem indul
        feedSecs(2, false, false);
        feedSecs(4, true, true);       // #2: 4 mp, majd a feltétel megszűnik
        feedSecs(2, true, false);      // 1,5 mp után lezár
        feedSecs(1, false, false);
        feedSecs(1, false, true, true);   // F8: csendben is indul (a mikrofon bekapcsolása)
        feedSecs(3, true, true);          // majd beszéd: #3, egy fájlban a csenddel
        feedSecs(6, false, true);
        std::printf("felvételek: %d\n", rec.segmentsToday());
        return 0;                      // a destruktor lezárja és kiírja a fájlokat
    }
    if (qEnvironmentVariableIsSet("ETER_AUTOSAVE_TEST")) {
        // Fejlesztéshez: automatikus beállítás-mentés (változatlan → nincs új fájl; forgatás; jelszó nem kerül bele).
        QSettings s;
        s.setValue("audio/outputDevice", "teszt");
        s.setValue("web/password", "titok");
        settingsx::setAutoKeep(5);
        QString f1, f2;
        bool same = false;
        settingsx::autoSaveNow(&f1, nullptr, &same);
        std::printf("1. mentés: új=%d\n", same ? 0 : 1);
        settingsx::autoSaveNow(&f2, nullptr, &same);
        std::printf("2. mentés (nem változott): új=%d, ugyanaz a fájl=%d\n", same ? 0 : 1, f1 == f2);
        s.setValue("ui/windowGeometry", QByteArray("abc"));
        settingsx::autoSaveNow(&f2, nullptr, &same);
        std::printf("3. mentés (csak ablakméret változott): új=%d\n", same ? 0 : 1);
        for (int i = 0; i < 8; ++i) {
            s.setValue("audio/outputDevice", QStringLiteral("teszt%1").arg(i));
            settingsx::autoSaveNow();
        }
        const auto list = settingsx::autoBackups();
        std::printf("forgatás: %d mentés maradt (keep=5)\n", int(list.size()));
        QFile f(list.first().path);
        f.open(QIODevice::ReadOnly);
        const QByteArray raw = f.readAll();
        std::printf("a legújabb tartalmazza a jelszót: %d, az eszközt: %d\n", raw.contains("titok") ? 1 : 0, raw.contains("teszt7") ? 1 : 0);
        return 0;
    }
    if (qEnvironmentVariableIsSet("ETER_TEMPVT_TEST")) {
        // Fejlesztéshez: az egyszer használatos gyors voice track törlése lejátszás után. A: lejátszott, megjelölt → törlődik
        // (fájl, hangtári elem, playlist-sor); B: megjelölt, de még vár a playlistben → marad; C: lejátszott, de nincs megjelölve → marad.
        const QString dir = station::dataDir() + QStringLiteral("/voicetracks");
        QDir().mkpath(dir);
        const int cat = db.voiceTrackCategory();
        auto add = [&](const QString &name) {
            Item it;
            it.categoryId = cat;
            it.path = dir + "/" + name + ".wav";
            QFile f(it.path);
            f.open(QIODevice::WriteOnly);
            f.write("x");
            it.title = name;
            it.durationMs = 3000;
            return db.addItem(it);
        };
        const int a = add("A"), b = add("B"), c = add("C");
        int key = 0;
        const int pl = db.playlistFor(eter::now().date(), eter::now().time().hour(), &key);
        const int ea = db.addEntry(pl, a, QStringLiteral("manual")).id;
        db.addEntry(pl, b, QStringLiteral("manual"));
        const int ec = db.addEntry(pl, c, QStringLiteral("manual")).id;
        db.setEntryStatus(ea, "played");
        db.setEntryStatus(ec, "played");
        db.setItemLastPlayed(a, QDateTime::currentSecsSinceEpoch());
        db.setItemLastPlayed(c, QDateTime::currentSecsSinceEpoch());
        QSettings().setValue("quickvt/temp", QStringList{QString::number(a), QString::number(b)});
        window.reloadPlaylistForTest();
        QTimer::singleShot(1500, &window, [&window, &db, a, b, c, dir] {
            window.cleanupTempVoiceTracksForTest();
            for (auto [n, id] : {std::pair{"A", a}, std::pair{"B", b}, std::pair{"C", c}})
                std::printf("%s: elem=%d fájl=%d\n", n, db.item(id).id ? 1 : 0, QFile::exists(dir + "/" + n + ".wav") ? 1 : 0);
            std::printf("lista: %s\n", qPrintable(QSettings().value("quickvt/temp").toStringList().join(",")));
            QApplication::exit(0);
        });
        return app.exec();
    }
    if (qEnvironmentVariableIsSet("ETER_LISTIMP_TEST")) {
        // Fejlesztéshez: lista-importálás. ETER_LISTIMP_TEST = mappa, benne list.csv (StationPlaylist-export, D:\\MP3-DATA
        // útvonalakkal). A fájlok üresen létrejönnek, a sorok fele már a hangtárban van; elvárt: jelölőpontok, ének, energia.
        const QString dir = qEnvironmentVariable("ETER_LISTIMP_TEST");
        const int cm = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        auto *dlg = new ListImportDialog(&db, nullptr);
        if (!dlg->load(dir + "/list.csv")) return 1;
        dlg->setPathMap(QStringLiteral("D:\\MP3-DATA"), dir + "/zene");
        const listimp::Table t = dlg->table();
        std::printf("formátum=%s elválasztó=%c fejléc=%d sorok=%d oszlopok=%d\n", qPrintable(t.format), t.delimiter.toLatin1(), t.hasHeader,
                    int(t.rows.size()), int(t.header.size()));
        const listimp::Options o = dlg->options();
        for (int i = 0; i < o.map.size(); ++i)
            if (o.map[i]) std::printf("  oszlop %s → %s\n", qPrintable(t.header[i]), qPrintable(listimp::fieldName(o.map[i])));
        std::printf("intro a cue-tól: %d\n", o.introFromCue);
        const QVector<listimp::Record> recs = listimp::records(t, o);
        int n = 0;
        for (const listimp::Record &r : recs) {
            QDir().mkpath(QFileInfo(r.path).absolutePath());
            QFile f(r.path);
            if (!f.exists() && n != 3) { f.open(QIODevice::WriteOnly); f.write("x"); }     // a 4. sor fájlja hiányzik
            if (f.exists()) {
                Item it;
                it.categoryId = cm;
                it.path = r.path;
                it.title = "régi";
                it.durationMs = r.durationMs;
                db.addItem(it);
            }
            if (++n >= 6) break;
        }
        auto *panel = new LibraryPanel(&db);
        panel->importList(recs.mid(0, 6), true);
        for (const listimp::Record &r : recs.mid(0, 6)) {
            const int id = db.itemIdByPath(r.path);
            if (!id) { std::printf("nincs: %s\n", qPrintable(r.title)); continue; }
            const Item it = db.item(id);
            std::printf("%s | %s | cue=%lld intro=%lld mix=%lld ének=%d energia=%d dur=%lld utoljára=%lld\n", qPrintable(it.artist), qPrintable(it.title),
                        (long long)it.cueInMs, (long long)it.introMs, (long long)it.userMixOutMs, it.vocal, it.energy, (long long)it.durationMs,
                        (long long)it.lastPlayedAt);
        }
        return 0;
    }
    if (qEnvironmentVariableIsSet("ETER_TRIM_TEST")) {
        // Csend levágása a hangtárból: egy zene és egy jingle, mindkettő csendes eleje-vége (wav a megadott mappában:
        // music.wav, jingle.wav). Elvárt: kezdőpont az első hangnál; csak a jingle outro-ja kerül a hallható végre.
        const QString dir = qEnvironmentVariable("ETER_TRIM_TEST");
        const int cm = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int cj = db.addCategory(QStringLiteral("Jingle"), "jingle", "#a371f7");
        auto add = [&](int cat, const QString &name) {
            Item it;
            it.categoryId = cat;
            it.path = dir + "/" + name;
            it.title = name;
            it.durationMs = 7000;
            return db.addItem(it);
        };
        const int music = add(cm, "music.wav"), jingle = add(cj, "jingle.wav");
        const int manual = add(cm, "music2.wav");                // ugyanaz a hang másolata, kézzel megadott cue outtal
        db.setItemEnds(manual, 6000, 0);
        auto *panel = new LibraryPanel(&db);
        panel->trimSilence({music});
        panel->trimSilence({jingle});
        panel->trimSilence({manual});
        QTimer::singleShot(3500, &window, [&db, music, jingle, manual] {
            for (int id : {music, jingle, manual}) {
                const Item it = db.item(id);
                std::printf("%s%s: kezdőpont=%lld outro=%lld cue out=%lld\n", qPrintable(it.title), id == manual ? " (kézi cue out 6000)" : "",
                            (long long)it.cueInMs, (long long)it.userMixOutMs, (long long)it.cueOutMs);
            }
            QApplication::exit(0);
        });
        return app.exec();
    }
    if (qEnvironmentVariableIsSet("ETER_TRANS_TEST")) {
        // Fejlesztéshez: az óraséma átmenetei. ETER_TRANS_TEST = mappa: song.mp3 (zene, 8 mp intróval jelölve), jingle.mp3.
        // Séma: ID (be: kiúsztatja), dal, jingle (ki: intróra), dal, jingle (be: az előző végére), dal, jingle (egymás után
        // be és ki), dal. Automata mód; 100 ms-onként kiírja, ha a szóló elemek köre változik.
        const QString dir = qEnvironmentVariable("ETER_TRANS_TEST");
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int jingles = db.addCategory(QStringLiteral("Jingle"), "jingle", "#f5a524");
        auto add = [&](int cat, const QString &file, const QString &title, qint64 intro) {
            Item it;
            it.categoryId = cat;
            it.path = dir + "/" + title + ".mp3";
            QFile::link(dir + "/" + file, it.path);
            it.title = title;
            it.artist = title;
            eter::Decoder dec;
            if (dec.open(it.path.toStdString())) it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            const int id = db.addItem(it);
            if (intro > 0) db.setItemIntro(id, intro);
            return id;
        };
        const int clock = db.addClock(QStringLiteral("Óra"), "#f5a524");
        auto slot = [&](int itemId, const QString &in, const QString &out) {
            ClockSlot s;
            s.clockId = clock;
            s.type = "item";
            s.itemId = itemId;
            s.trans.in = in;
            s.trans.out = out;
            db.addSlot(s);
        };
        slot(add(music, "song.mp3", "Dal0", 8000), "auto", "auto");
        slot(add(jingles, "jingle.mp3", "J-kiusztat", 0), "cut", "auto");
        slot(add(music, "song.mp3", "Dal1", 8000), "auto", "auto");
        // ETER_ITEMTRANS=item: az intróra fekvés az elem saját beállítása, =cat: a Jingle kategóriáé (az óraséma automatikus).
        const QString itemTrans = qEnvironmentVariable("ETER_ITEMTRANS");
        {
            const int jid = add(jingles, "jingle.mp3", "J-introra", 0);
            ClockTrans over;
            over.out = QStringLiteral("intro");
            if (itemTrans == QLatin1String("item")) db.setItemTrans({jid}, over);
            if (itemTrans == QLatin1String("cat")) {
                setCategoryTrans(&db, jingles, over);
                emit db.categoriesChanged();            // mint a Kategóriák ablak mentésekor
            }
            slot(jid, "auto", itemTrans.isEmpty() ? "intro" : "auto");
            if (qEnvironmentVariableIsSet("ETER_ITEMTRANS_SHOT")) {
                // Az elemszerkesztő és a Kategóriák ablak képe (a „Utána” sorral).
                QTimer::singleShot(1500, &window, [&window, &db, jid, jingles] {
                    auto *ed = new ItemEditorDialog(&db, window.engine(), jid, &window);
                    ed->resize(1000, 760);
                    ed->show();
                    auto *cd = new CategoriesDialog(&db, &window);
                    cd->show();
                    for (QListWidget *l : cd->findChildren<QListWidget *>())
                        for (int i = 0; i < l->count(); ++i)
                            if (l->item(i)->data(Qt::UserRole).toInt() == jingles) l->setCurrentRow(i);
                    QTimer::singleShot(1200, &window, [ed, cd] {
                        const QString base = qEnvironmentVariable("ETER_ITEMTRANS_SHOT");
                        ed->grab().save(base + "-editor.png");
                        cd->grab().save(base + "-categories.png");
                        QApplication::exit(0);
                    });
                });
            }
        }
        slot(add(music, "song.mp3", "Dal2", 8000), "auto", "auto");
        slot(add(jingles, "jingle.mp3", "J-vegere", 0), "outro", "auto");
        slot(add(music, "song.mp3", "Dal3", 8000), "auto", "auto");
        slot(add(jingles, "jingle.mp3", "J-egymasutan", 0), "after", "after");
        slot(add(music, "song.mp3", "Dal4", 8000), "auto", "auto");
        for (int d = 0; d < 7; ++d)
            for (int h = 0; h < 24; ++h) db.setGrid(d, h, clock);
        db.setSetting("artist_separation_min", "0");
        db.setSetting("title_separation_min", "0");
        db.setSetting("generate_ahead_hours", "1");
        db.notifyItemsChanged();
        if (qEnvironmentVariableIsSet("ETER_TRANS_SHOT")) {
            QTimer::singleShot(2500, &window, [&window] {
                window.grab().save(qEnvironmentVariable("ETER_TRANS_SHOT") + "/trans-playlist.png");
                if (qEnvironmentVariableIsSet("ETER_HIDEPLAYERS")) window.setHidePlayersOnPages(qEnvironmentVariable("ETER_HIDEPLAYERS") == "1");
                for (QToolButton *b : window.findChildren<QToolButton *>())
                    if (b->text() == TR("Ütemező")) b->click();
                window.schedulerPage()->refreshAll();
                QWidget *page = window.schedulerPage()->window();
                page->resize(1500, 950);
                for (QTableWidget *tw : window.schedulerPage()->findChildren<QTableWidget *>())
                    if (tw->columnCount() == 6) tw->setCurrentCell(3, 0);
                QApplication::processEvents();
                QTimer::singleShot(500, qApp, [page] {
                    page->grab().save(qEnvironmentVariable("ETER_TRANS_SHOT") + "/trans-scheduler.png");
                    if (auto *sc = page->findChild<QScrollArea *>("slotFormScroll"))
                        sc->widget()->grab().save(qEnvironmentVariable("ETER_TRANS_SHOT") + "/trans-form.png");
                    QApplication::exit(0);
                });
            });
        }
        if (qEnvironmentVariableIsSet("ETER_VIEW_SHOT")) {
            // A playlist három nézete képként (normál, tömör, kártya), miután a lejátszás elindult.
            window.setMode(MainWindow::Auto);
            QTimer::singleShot(2500, &window, [&window] { window.next(); });
            QTimer::singleShot(6000, &window, [&window] {
                for (int k = 0; k < 3; ++k) {
                    window.setPlaylistView(k);
                    QApplication::processEvents();
                    window.grab().save(qEnvironmentVariable("ETER_VIEW_SHOT") + QStringLiteral("/view%1.png").arg(k));
                }
                QApplication::exit(0);
            });
        }
        if (qEnvironmentVariableIsSet("ETER_QUICKVT_TEST")) {
            // Gyors voice track: adás közben felvétel (ETER_QUICKVT_FAKE: szinusz), mentés a szóló elem után; utána a
            // playlist és a lejátszók figyelése, amíg a voice track el nem hangzik.
            qputenv("ETER_QUICKVT_FAKE", "1");
            window.setMode(MainWindow::Auto);
            QTimer::singleShot(2500, &window, [&window] { window.next(); });
            QTimer::singleShot(6000, &window, [&window] {
                QuickVtDialog *dlg = window.openQuickVt();
                dlg->startRecordingForTest();
                QTimer::singleShot(800, &window, [&window, dlg] {
                    dlg->stopRecordingForTest();
                    std::printf("felvétel után: %s\n", qPrintable(dlg->statusForTest()));
                    if (qEnvironmentVariableIsSet("ETER_QUICKVT_SHOT")) {
                        dlg->resize(dlg->sizeHint());
                        dlg->grab().save(qEnvironmentVariable("ETER_QUICKVT_SHOT"));
                    }
                    std::printf("előtte: %s\n", qPrintable(window.rowSummaryForTest().join(' ')));
                    dlg->setPlaceForTest(QuickVtDialog::AfterOnAir);
                    dlg->saveForTest();
                    QApplication::processEvents();
                    std::printf("utána:  %s\n", qPrintable(window.rowSummaryForTest().join(' ')));
                });
            });
            auto *t = new QTimer(&window);
            auto *last = new QString;
            auto *n = new int(0);
            QObject::connect(t, &QTimer::timeout, &window, [&window, t, last, n] {
                const QString now = window.playersForTest();
                const QString key = QString(now).remove(QRegularExpression(QStringLiteral("@[0-9.]+")));
                if (key != *last) {
                    std::printf("%s  %s\n", qPrintable(eter::now().toString("HH:mm:ss.zzz")), qPrintable(now));
                    *last = key;
                }
                if (++*n >= 900) QApplication::exit(0);
            });
            t->start(100);
            return app.exec();
        }
        if (qEnvironmentVariableIsSet("ETER_AUTOSAVE_TEST")) {
            // A Mix editor automatikus mentése: módosítás → 1,5 mp múlva mentve; módosítás és azonnali átmenetváltás → mentve;
            // kikapcsolva nem ment.
            QTimer::singleShot(1500, &window, [&window, &db] {
                for (QToolButton *b : window.findChildren<QToolButton *>())
                    if (b->text() == QStringLiteral("Mix editor")) b->click();
                MixEditorPage *page = window.mixPage();
                auto saved = [&db](int entry) { const Transition t = db.transition(entry); return t.toEntryId ? t.mixOutMs : -1; };
                page->setAutoSaveForTest(true);
                page->selectPair(2);
                const int e1 = page->activeToEntryForTest();
                page->nudgeMixForTest(-2000);
                std::printf("1) módosítás után azonnal: %lld\n", (long long)saved(e1));
                QTimer::singleShot(2500, &window, [&window, page, saved, e1] {
                    std::printf("   2,5 mp múlva: %lld\n", (long long)saved(e1));
                    page->selectPair(3);
                    const int e2 = page->activeToEntryForTest();
                    page->nudgeMixForTest(-1500);
                    page->selectPair(4);
                    std::printf("2) módosítás, majd azonnal másik átmenet: %lld\n", (long long)saved(e2));
                    page->setAutoSaveForTest(false);
                    const int e3 = page->activeToEntryForTest();
                    page->nudgeMixForTest(-1000);
                    QTimer::singleShot(2500, &window, [saved, e3] {
                        std::printf("3) kikapcsolva, 2,5 mp múlva: %lld\n", (long long)saved(e3));
                        QApplication::exit(0);
                    });
                });
            });
            return app.exec();
        }
        window.setMode(MainWindow::Auto);
        QTimer::singleShot(2500, &window, [&window] { window.next(); });
        auto *t = new QTimer(&window);
        auto *last = new QString;
        auto *n = new int(0);
        QObject::connect(t, &QTimer::timeout, &window, [&window, t, last, n] {
            const QString now = window.playersForTest();
            const QString key = QString(now).remove(QRegularExpression(QStringLiteral("@[0-9.]+")));
            if (key != *last) {
                std::printf("%s  %s\n", qPrintable(eter::now().toString("HH:mm:ss.zzz")), qPrintable(now));
                std::fflush(stdout);
                *last = key;
            }
            if (++*n >= qEnvironmentVariable("ETER_TRANS_STEPS", "1300").toInt()) {
                t->stop();
                QApplication::exit(0);
            }
        });
        t->start(100);
    }
    if (qEnvironmentVariableIsSet("ETER_TIMED_TEST")) {
        // Fejlesztéshez: időzített esemény az óra elején, az óraséma fix elemével egy időben (GitHub-hibajelentés).
        // ETER_TIMED_TEST = mappa: song.mp3 (zene), time.mp3 (időbemondás), id.mp3 (station ID), jingle.mp3.
        // Az óraséma: station ID fix 00:00, egy jingle, zene. Az esemény: time.mp3 a következő egész órakor,
        // „Következőként” (ETER_TIMED_ACTION=start: „Azonnal indul”). Automata mód; két másodpercenként a lista.
        const QString dir = qEnvironmentVariable("ETER_TIMED_TEST");
        auto add = [&db, &dir](int cat, const QString &file, const QString &title, int n) {
            int id = 0;
            for (int i = 0; i < n; ++i) {
                Item it;
                it.categoryId = cat;
                it.path = i ? dir + QStringLiteral("/%1-%2.mp3").arg(QFileInfo(file).completeBaseName()).arg(i) : dir + "/" + file;
                if (i) QFile::link(dir + "/" + file, it.path);
                it.title = n > 1 ? QStringLiteral("%1 %2").arg(title).arg(i + 1) : title;
                it.artist = QStringLiteral("Teszt");
                eter::Decoder dec;
                if (dec.open(it.path.toStdString())) it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
                const int got = db.addItem(it);
                if (!id) id = got;
            }
            return id;
        };
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int jingles = db.addCategory(QStringLiteral("Jingle"), "jingle", "#f5a524");
        const int ids = db.addCategory(QStringLiteral("Station ID"), "jingle", "#a371f7");
        add(music, "song.mp3", "Dal", 8);
        add(jingles, "jingle.mp3", "Jingle", 3);
        const int stationId = add(ids, "id.mp3", "Station ID", 1);
        const int timeItem = add(ids, "time.mp3", "Pontos idő", 1);
        const int clock = db.addClock(QStringLiteral("Óra"), "#f5a524");
        ClockSlot a;
        a.clockId = clock;
        a.type = "item";
        a.itemId = stationId;
        a.fixedOffsetS = 0;
        db.addSlot(a);
        ClockSlot b;
        b.clockId = clock;
        b.type = "category";
        b.categoryId = jingles;
        db.addSlot(b);
        ClockSlot c;
        c.clockId = clock;
        c.type = "fill";
        c.categoryId = music;
        db.addSlot(c);
        for (int d = 0; d < 7; ++d)
            for (int h = 0; h < 24; ++h) db.setGrid(d, h, clock);
        db.setSetting("artist_separation_min", "0");
        db.setSetting("title_separation_min", "0");
        db.setSetting("generate_ahead_hours", "2");
        TimedEvent ev;
        ev.itemId = timeItem;
        ev.action = qEnvironmentVariable("ETER_TIMED_ACTION", "next");
        ev.timeS = (eter::now().time().hour() + 1) % 24 * 3600;
        ev.weekdays = 127;
        db.saveTimedEvent(ev);
        db.notifyItemsChanged();
        window.setMode(MainWindow::Auto);
        QTimer::singleShot(1500, &window, [&window] { window.next(); });
        auto *t = new QTimer(&window);
        auto *n = new int(0);
        QObject::connect(t, &QTimer::timeout, &window, [&window, &db, t, n] {
            QStringList rows = window.rowSummaryForTest();
            while (rows.size() > 8) rows.removeLast();
            std::printf("%s  %s\n", qPrintable(eter::now().toString("HH:mm:ss")), qPrintable(rows.join("  ")));
            std::fflush(stdout);
            if (++*n >= qEnvironmentVariable("ETER_TIMED_STEPS", "26").toInt()) {
                t->stop();
                std::printf("adásnapló:\n");
                QVector<LogRow> log = db.log(30);
                std::reverse(log.begin(), log.end());
                for (const LogRow &l : log)
                    std::printf("  %s  %s (%s)\n", qPrintable(eter::local(l.startedAt).toString("HH:mm:ss")), qPrintable(l.title), qPrintable(l.endReason));
                std::fflush(stdout);
                QApplication::exit(0);
            }
        });
        t->start(2000);
    }
    if (qEnvironmentVariableIsSet("ETER_SOAK_TEST")) {
        // Fejlesztéshez: hosszú futás sok fix idejű elemmel (GitHub-hibajelentés: a fix elemek körül megáll, vagy két
        // lejátszó szól egyszerre). ETER_SOAK_TEST = mappa: song*.mp3, jingle*.mp3, uur.mp3, news.mp3. Az óraséma:
        // kétpercenként fix elem (óra eleje: uur, tízpercenként news, különben jingle), köztük zene „amennyi elfér”.
        // Negyedmásodpercenként figyeli: csend (semmi sem szól), két nem kiúszó lejátszó, és a végén a nyitva maradt
        // naplósorok és az újra lejátszott sorok. ETER_SOAK_SECS: a futás hossza (alap 900).
        const QString dir = qEnvironmentVariable("ETER_SOAK_TEST");
        auto add = [&db, &dir](int cat, const QString &file, const QString &title, const QString &artist) {
            Item it;
            it.categoryId = cat;
            it.path = dir + "/" + file;
            it.title = title;
            it.artist = artist;
            // ETER_SOAK_FADE0: a zenék kiúsztatása 0 („a saját végéig szól”), mint a hibajelentésben
            if (qEnvironmentVariableIsSet("ETER_SOAK_FADE0") && file.startsWith(QLatin1String("song"))) it.fadeOutMs = 0;
            eter::Decoder dec;
            if (dec.open(it.path.toStdString())) it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            return db.addItem(it);
        };
        const int music = db.addCategory(QStringLiteral("Music"), "music", "#5cb0ff");
        const int jingles = db.addCategory(QStringLiteral("Jingle"), "jingle", "#f5a524");
        const int newsCat = db.addCategory(QStringLiteral("News"), "news", "#e5484d");
        for (int i = 1; i <= 12; ++i) add(music, QStringLiteral("song%1.mp3").arg(i), QStringLiteral("Song %1").arg(i), QStringLiteral("Artist %1").arg(i));
        int jingle[3];
        for (int i = 0; i < 3; ++i) jingle[i] = add(jingles, QStringLiteral("jingle%1.mp3").arg(i + 1), QStringLiteral("Jingle %1").arg(i + 1), {});
        const int uur = qEnvironmentVariableIsSet("ETER_SOAK_BED")
                            ? add(db.addCategory(QStringLiteral("Bed"), "other", "#e5484d"), "bed.mp3", "Bed", {})   // alapzene az óra elején
                            : add(jingles, "uur.mp3", "Uur", {});
        const int news = add(newsCat, "news.mp3", "News", {});
        if (qEnvironmentVariableIsSet("ETER_SOAK_TIMED"))
            for (int h = 0; h < 24; ++h) {
                // óránként időzített jingle „következőként”, az óra elejére (mint a hibajelentésben)
                TimedEvent te;
                te.itemId = jingle[0] > 0 ? jingle[0] : 0;
                te.action = QStringLiteral("next");
                te.timeS = h * 3600;
                te.weekdays = 127;
                db.saveTimedEvent(te);
            }
        const int clock = db.addClock(QStringLiteral("Soak"), "#f5a524");
        const int step = qEnvironmentVariableIntValue("ETER_SOAK_STEP") > 0 ? qEnvironmentVariableIntValue("ETER_SOAK_STEP") : 120;
        for (int k = 0; k * step < 3600; ++k) {
            ClockSlot f;
            f.clockId = clock;
            f.type = "item";
            f.itemId = k == 0 ? uur : (k * step) % 600 == 0 ? news : jingle[k % 3];
            f.fixedOffsetS = k * step;
            db.addSlot(f);
            ClockSlot m;
            m.clockId = clock;
            m.type = "category";
            m.categoryId = music;
            m.count = 5;
            m.upToFit = true;
            db.addSlot(m);
        }
        for (int d = 0; d < 7; ++d)
            for (int h = 0; h < 24; ++h) db.setGrid(d, h, clock);
        db.setSetting("artist_separation_min", "0");
        db.setSetting("title_separation_min", "0");
        db.setSetting("generate_ahead_hours", "2");
        if (qEnvironmentVariableIsSet("ETER_SOAK_POLICY")) db.setSetting("fixed_time_policy", qEnvironmentVariable("ETER_SOAK_POLICY"));
        db.notifyItemsChanged();
        window.schedulerPage()->refreshAll();
        if (qEnvironmentVariableIsSet("ETER_SOAK_ZOMBIE")) {
            // Régi, elkésett fix sor (mint a hibajelentés „Uur 02 Uur” sora): két órával korábbi fix időponttal várakozik.
            const QDateTime old = eter::now().addSecs(-7200);
            int key = 0;
            const int pl = db.playlistFor(old.date(), old.time().hour(), &key);
            db.addEntry(pl, news, QStringLiteral("manual"), old.time().minute() * 60);
            std::printf("zombi sor: News, fix %s\n", qPrintable(old.toString("HH:mm")));
        }
        window.setMode(MainWindow::Auto);
        QTimer::singleShot(2500, &window, [&window] { window.next(); });
        struct Watch {
            qint64 quietSince = 0, doubleSince = 0;
            int stalls = 0, doubles = 0, ticks = 0;
            QString lastPlayers;
        };
        auto w = std::make_shared<Watch>();
        auto *t = new QTimer(&window);
        const int secs = qEnvironmentVariableIntValue("ETER_SOAK_SECS") > 0 ? qEnvironmentVariableIntValue("ETER_SOAK_SECS") : 900;
        QObject::connect(t, &QTimer::timeout, &window, [&window, &db, t, w, secs] {
            const qint64 ms = QDateTime::currentMSecsSinceEpoch();
            const QString players = window.playersForTest();
            const QStringList on = players.isEmpty() ? QStringList() : players.split(QStringLiteral(" + "));
            int active = 0;
            for (const QString &p : on) if (!p.endsWith(QStringLiteral("↓"))) ++active;
            if (players != w->lastPlayers && ++w->ticks % 1 == 0 && qEnvironmentVariableIsSet("ETER_SOAK_VERBOSE"))
                std::printf("%s  %s\n", qPrintable(eter::now().toString("HH:mm:ss")), qPrintable(players));
            w->lastPlayers = players;
            if (w->ticks > 12 && on.isEmpty()) {
                if (!w->quietSince) w->quietSince = ms;
                if (ms - w->quietSince > 6500) {
                    ++w->stalls;
                    std::printf("!! CSEND %s  %s\n   fix: %s\n   %s\n", qPrintable(eter::now().toString("HH:mm:ss")), qPrintable(window.statusBar()->currentMessage()),
                                qPrintable(window.fixDebug()), qPrintable(window.debugState().left(900)));
                    w->quietSince = 0;
                    window.next();                       // mint a felhasználó: újraindítja
                }
            } else {
                w->quietSince = 0;
            }
            if (active >= 2) {
                if (!w->doubleSince) w->doubleSince = ms;
                if (ms - w->doubleSince > 1500) {
                    ++w->doubles;
                    std::printf("!! KÉT LEJÁTSZÓ %s  %s\n   %s\n", qPrintable(eter::now().toString("HH:mm:ss")), qPrintable(players),
                                qPrintable(window.debugState().left(900)));
                    w->doubleSince = ms + 600000;
                }
            } else {
                w->doubleSince = 0;
            }
            ++w->ticks;
            if (w->ticks * 250 >= secs * 1000) {
                t->stop();
                QSqlQuery q("SELECT COUNT(*) FROM play_log WHERE ended_at IS NULL");
                q.next();
                const int open = q.value(0).toInt();
                QSqlQuery d("SELECT COUNT(*) FROM (SELECT entry_id FROM play_log WHERE entry_id IS NOT NULL GROUP BY entry_id HAVING COUNT(*) > 1)");
                d.next();
                QSqlQuery n("SELECT COUNT(*) FROM play_log");
                n.next();
                // Átfedés: a zene még 8 mp-nél tovább szólt, miután a következő elindult (kiúsztatás nélkül a fix elem alatt).
                QSqlQuery o("SELECT a.title, a.ended_at - b.started_at FROM play_log a JOIN play_log b ON b.id = (SELECT MIN(id) FROM play_log WHERE id > a.id) "
                            "WHERE a.ended_at IS NOT NULL AND a.ended_at - b.started_at > 8 AND a.title LIKE 'Song%'");
                int overlaps = 0;
                while (o.next()) ++overlaps;
                QSqlQuery sh("SELECT COUNT(*) FROM play_log WHERE title LIKE 'Song%' AND ended_at IS NOT NULL AND ended_at - started_at < 25");
                sh.next();
                QSqlQuery z("SELECT COUNT(*) FROM play_log WHERE title = 'News' AND started_at < (SELECT MIN(started_at) + 60 FROM play_log)");
                z.next();
                std::printf("ÖSSZESEN: %d naplósor, csend %d, két lejátszó %d, nyitott naplósor %d (a végén szólók is), újra lejátszott sor %d\n"
                            "  átfedés (zene >8 mp a következő alatt) %d, 25 mp-nél rövidebben szólt zene %d, News az első percben %d\n",
                            n.value(0).toInt(), w->stalls, w->doubles, open, d.value(0).toInt(), overlaps, sh.value(0).toInt(), z.value(0).toInt());
                QSqlQuery l("SELECT started_at, ended_at, title, player, COALESCE(end_reason, '-'), entry_id FROM play_log ORDER BY id");
                while (l.next())
                    std::printf("  %s  %s  %-8s P%d %-9s #%d\n", qPrintable(eter::local(l.value(0).toLongLong()).toString("HH:mm:ss")),
                                l.value(1).isNull() ? "--:--:--" : qPrintable(eter::local(l.value(1).toLongLong()).toString("HH:mm:ss")),
                                qPrintable(l.value(2).toString()), l.value(3).toInt(), qPrintable(l.value(4).toString()), l.value(5).toInt());
                std::fflush(stdout);
                QApplication::exit(0);
            }
            std::fflush(stdout);
        });
        t->start(250);
        if (qEnvironmentVariableIsSet("ETER_SOAK_RACE")) {
            // A hibajelentés oka: a felület szála foglalt (pl. óraváltáskor az ütemező dolgozik), közben a hangszálon
            // véget ér a szóló elem, és mielőtt a 30 ms-os ütem feldolgozná, egy playlist-frissítés (reconcile) kiüríti
            // a lejátszót. Itt szándékosan előidézi: a szám vége előtt 1,5 mp-re megállítja a felületet, majd frissít.
            auto *r = new QTimer(&window);
            auto done = std::make_shared<int>(0);
            QObject::connect(r, &QTimer::timeout, &window, [&window, done, r] {
                const qint64 left = window.onAirLeftMsForTest();
                if (left < 0 || left > 600 || left < 100) return;
                std::printf("-- felület megállítva %lld ms-ra a(z) %s vége előtt (%s)\n", static_cast<long long>(left + 900),
                            qPrintable(window.playersForTest()), qPrintable(eter::now().toString("HH:mm:ss")));
                QThread::msleep(static_cast<unsigned long>(left + 900));
                window.reconcileForTest();
                std::fflush(stdout);
                if (++*done >= qEnvironmentVariableIntValue("ETER_SOAK_RACE")) r->stop();
            });
            r->start(40);
        }
        if (qEnvironmentVariableIsSet("ETER_SOAK_DROP")) {
            // Az őrszem próbája: ismeretlen okból elveszett lejátszás (a lejátszó jelzés nélkül kiürül).
            QTimer::singleShot(qEnvironmentVariableIntValue("ETER_SOAK_DROP") * 1000, &window, [&window] {
                std::printf("-- a szóló lejátszó jelzés nélkül kiürítve: %s (%s)\n", qPrintable(window.playersForTest()),
                            qPrintable(eter::now().toString("HH:mm:ss")));
                window.dropOnAirForTest();
                std::fflush(stdout);
            });
        }
    }
    if (qEnvironmentVariableIsSet("ETER_BROKEN_TEST")) {
        // Fejlesztéshez: sérült hangfájlok (GitHub-hibajelentés). A mappában: song1.mp3, song2.mp3, broken-short.mp3
        // (megnyílik, de szinte nincs benne hang), broken-junk.mp3 (nem nyitható meg). Elvárt: a két sérült sor kimarad,
        // az elemek kikapcsolnak, a jó számok szólnak, és az ütemező a kikapcsoltakat nem választja.
        const QString dir = qEnvironmentVariable("ETER_BROKEN_TEST");
        const int cat = db.addCategory(QStringLiteral("Music"), "music", "#5cb0ff");
        QVector<int> ids;
        for (const char *f : {"song1.mp3", "broken-short.mp3", "broken-junk.mp3", "song2.mp3"}) {
            Item it;
            it.categoryId = cat;
            it.path = dir + "/" + QString::fromLatin1(f);
            it.title = QString::fromLatin1(f).section('.', 0, 0);
            it.artist = QStringLiteral("Test");
            it.durationMs = 200000;               // a hangtár szerint rendes hosszú (mint a hibajelentésben)
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        window.setMode(MainWindow::Auto);
        QTimer::singleShot(1500, &window, [&window, ids] { window.appendItems(ids); });
        QTimer::singleShot(5000, &window, [&window] { std::printf("5 mp: %s\n   %s\n", qPrintable(window.playersForTest()), qPrintable(window.rowSummaryForTest().join(" "))); });
        QTimer::singleShot(9000, &window, [&window, &db, cat] {
            std::printf("9 mp: %s\n   %s\n", qPrintable(window.playersForTest()), qPrintable(window.rowSummaryForTest().join(" ")));
            for (const Item &it : db.items())
                std::printf("  elem %-13s %s  %s\n", qPrintable(it.title), it.enabled ? "be " : "KI ", qPrintable(it.disabledReason));
            // Az ütemező: egy kategóriás óraséma, a kikapcsolt elemek nem kerülhetnek be.
            const int clock = db.addClock(QStringLiteral("B"), "#5cb0ff");
            ClockSlot m;
            m.clockId = clock;
            m.type = "category";
            m.categoryId = cat;
            m.count = 30;
            db.addSlot(m);
            for (int d = 0; d < 7; ++d)
                for (int h = 0; h < 24; ++h) db.setGrid(d, h, clock);
            db.setSetting("artist_separation_min", "0");
            db.setSetting("title_separation_min", "0");
            Scheduler sch(&db);
            sch.generate(eter::now().addSecs(3600), 2, true);
            int bad = 0, n = 0;
            for (const Entry &e : db.pendingEntries())
                if (e.item.title.startsWith(QLatin1String("broken"))) ++bad; else ++n;
            std::printf("ütemező: %d jó, %d kikapcsolt elem került be\n", n, bad);
            if (qEnvironmentVariableIsSet("ETER_BROKEN_GRAB")) {
                if (LibraryPanel *lib = window.library()) {
                    lib->showDisabledForTest();
                    QApplication::processEvents();
                    lib->grab().save(qEnvironmentVariable("ETER_BROKEN_GRAB"));
                }
            }
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_SAMEFIX_TEST")) {
        // Fejlesztéshez: két fix elem ugyanarra az időre (időzített jingle „következőként” és az óraséma fix eleme, egy
        // alapzene), előttük egy zene, amely ETER_SAMEFIX_GAP mp-cel a fix idő előtt ér véget. Elvárt: a jingle
        // (legfeljebb 20 mp-cel korábban), és csak utána az alapzene.
        const QString dir = qEnvironmentVariable("ETER_SAMEFIX_TEST");
        const int gap = qEnvironmentVariableIntValue("ETER_SAMEFIX_GAP");
        const int music = db.addCategory(QStringLiteral("Music"), "music", "#5cb0ff");
        const int jingles = db.addCategory(QStringLiteral("Jingle"), "jingle", "#f5a524");
        const int other = db.addCategory(QStringLiteral("Bed"), "other", "#e5484d");
        auto add = [&db, &dir](int cat, const QString &file, const QString &title) {
            Item it;
            it.categoryId = cat;
            it.path = dir + "/" + file;
            it.title = title;
            eter::Decoder dec;
            if (dec.open(it.path.toStdString())) it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            return db.addItem(it);
        };
        const int a = add(music, "song9.mp3", "A-37s"), j = add(jingles, "jingle1.mp3", "J-4s"), bed = add(other, "song2.mp3", "Bed-48s"),
                  e = add(music, "song1.mp3", "E-41s");
        db.notifyItemsChanged();
        const QDateTime t0 = eter::now().addSecs(3);
        int key = 0;
        const int pl = db.playlistFor(t0.date(), t0.time().hour(), &key);
        const QTime fx = t0.addSecs(37 + gap).time();
        const bool timed = qEnvironmentVariableIsSet("ETER_SAMEFIX_TIMED");
        db.addEntry(pl, a, QStringLiteral("manual"));
        if (timed) {
            // valódi időzített esemény („következőként”), az alapzene az óraséma fix eleme
            TimedEvent te;
            te.itemId = j;
            te.action = QStringLiteral("next");
            te.timeS = QTime(0, 0).secsTo(fx);
            te.weekdays = 127;
            db.saveTimedEvent(te);
        } else {
            db.addEntry(pl, j, QStringLiteral("manual"), fx.minute() * 60 + fx.second());
        }
        db.addEntry(pl, bed, QString::fromLatin1(timed ? "scheduler" : "manual"), fx.minute() * 60 + fx.second());
        db.addEntry(pl, e, QString::fromLatin1(timed ? "scheduler" : "manual"));
        window.reloadPlaylistForTest();
        window.setMode(MainWindow::Auto);
        QTimer::singleShot(3000 - QTime::currentTime().msec() % 1000, &window, [&window] { window.next(); });
        auto *t = new QTimer(&window);
        auto last = std::make_shared<QString>();
        QObject::connect(t, &QTimer::timeout, &window, [&window, last] {
            const QString p = window.playersForTest();
            if (p != *last && !p.contains(QLatin1Char('@')) ) {}
            QString shape = p;
            shape.remove(QRegularExpression(QStringLiteral("@[0-9.]+")));
            if (shape != *last) {
                *last = shape;
                std::printf("%s  %s\n", qPrintable(eter::now().toString("HH:mm:ss.zzz")), qPrintable(p));
                std::fflush(stdout);
            }
        });
        t->start(50);
        QTimer::singleShot((37 + gap + 25) * 1000, &window, [fx] {
            std::printf("fix idő: %s\n", qPrintable(fx.toString("HH:mm:ss")));
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_DOUBLE_TEST")) {
        // Fejlesztéshez (GitHub: kétszer szóló jingle, egy naplósorral): a zene a jingle alatt a saját végéig szól
        // (kiúsztatás 0, mix pont 4 mp-cel a vége előtt), a jingle 4 mp-es, így a kettő egyszerre ér véget. Közben a
        // felület 3 mp-re megáll (mint egy lassú gépen óraváltáskor a generálás alatt).
        const QString dir = qEnvironmentVariable("ETER_DOUBLE_TEST");
        const int music = db.addCategory(QStringLiteral("Music"), "music", "#5cb0ff");
        const int jingles = db.addCategory(QStringLiteral("Jingle"), "jingle", "#f5a524");
        auto add = [&db, &dir](int cat, const QString &file, const QString &title) {
            Item it;
            it.categoryId = cat;
            it.path = dir + "/" + file;
            it.title = title;
            eter::Decoder dec;
            if (dec.open(it.path.toStdString())) it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            return db.addItem(it);
        };
        const int a = add(music, "song9.mp3", "A-37s"), j = add(jingles, "jingle1.mp3", "J-4s"), c = add(music, "song1.mp3", "C-41s");
        db.setItemMixDefaults(a, 33000, 0, QString(), -1);
        db.notifyItemsChanged();
        window.setAutoMixForTest(false);
        window.setMode(MainWindow::Auto);
        QTimer::singleShot(1000, &window, [&window, a, j, c] { window.appendItems({a, j, c}); });
        QTimer::singleShot(3000, &window, [&window] { if (window.playersForTest().isEmpty()) window.next(); });
        auto *t = new QTimer(&window);
        auto last = std::make_shared<QString>();
        auto blocked = std::make_shared<bool>(false);
        QObject::connect(t, &QTimer::timeout, &window, [&window, last, blocked] {
            const QString p = window.playersForTest();
            if (!*blocked && p.contains(QLatin1String("J-4s@3"))) {
                *blocked = true;
                std::printf("-- felület megáll 3 mp-re: %s\n", qPrintable(p));
                QThread::msleep(3000);
            }
            QString shape = p;
            shape.remove(QRegularExpression(QStringLiteral("@[0-9.]+")));
            if (shape != *last) {
                *last = shape;
                std::printf("%s  %s\n", qPrintable(QTime::currentTime().toString("HH:mm:ss.zzz")), qPrintable(p));
            }
            std::fflush(stdout);
        });
        t->start(40);
        QTimer::singleShot(52000, &window, [] {
            QSqlQuery l("SELECT title, started_at, ended_at, end_reason FROM play_log ORDER BY id");
            while (l.next())
                std::printf("  napló: %-6s %llds  %s\n", qPrintable(l.value(0).toString()),
                            l.value(2).isNull() ? -1LL : l.value(2).toLongLong() - l.value(1).toLongLong(), qPrintable(l.value(3).toString()));
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_FIXCUT_TEST")) {
        // Fejlesztéshez (GitHub #22): fix elem egy szóló zene közepén, a zene kiúsztatása 0 („a saját végéig szól”);
        // utána egy zene, amely csak 9 mp-ig szólhatna a következő fix elem előtt. Fájlok: song*.mp3, jingle1.mp3.
        const QString dir = qEnvironmentVariable("ETER_FIXCUT_TEST");
        const int music = db.addCategory(QStringLiteral("Music"), "music", "#5cb0ff");
        const int jingles = db.addCategory(QStringLiteral("Jingle"), "jingle", "#f5a524");
        auto add = [&db, &dir](int cat, const QString &file, const QString &title) {
            Item it;
            it.categoryId = cat;
            it.path = dir + "/" + file;
            it.title = title;
            it.fadeOutMs = file.startsWith(QLatin1String("song")) ? 0 : -1;
            eter::Decoder dec;
            if (dec.open(it.path.toStdString())) it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            const int id = db.addItem(it);
            if (it.fadeOutMs == 0) db.setItemMixDefaults(id, -1, 0, QString(), -1);   // kiúsztatás: 0
            return id;
        };
        const int a = add(music, "song8.mp3", "A-60s"), c = add(music, "song9.mp3", "C-37s"), d = add(music, "song1.mp3", "D-41s"),
                  e = add(music, "song2.mp3", "E-48s");
        const int j1 = add(jingles, "jingle1.mp3", "J1-fix"), j2 = add(jingles, "jingle2.mp3", "J2-fix");
        db.notifyItemsChanged();
        if (qEnvironmentVariableIsSet("ETER_FIXCUT_EDITOR")) window.setAutoMixForTest(false);   // mentett/elem szerinti átmenetek
        const QDateTime t0 = eter::now().addSecs(3);
        int key = 0;
        const int pl = db.playlistFor(t0.date(), t0.time().hour(), &key);
        auto off = [&t0](int s) { const QTime t = t0.addSecs(s).time(); return t.minute() * 60 + t.second(); };
        db.addEntry(pl, a, QStringLiteral("manual"));
        db.addEntry(pl, j1, QStringLiteral("manual"), off(25));
        db.addEntry(pl, c, QStringLiteral("manual"));
        db.addEntry(pl, d, QStringLiteral("manual"));
        db.addEntry(pl, j2, QStringLiteral("manual"), off(75));
        db.addEntry(pl, e, QStringLiteral("manual"));
        window.reloadPlaylistForTest();
        window.setMode(MainWindow::Auto);
        QTimer::singleShot(3000 - QTime::currentTime().msec() % 1000, &window, [&window] { window.next(); });
        for (int at : {27, 33, 45})
            QTimer::singleShot(3000 + at * 1000, &window, [&window, at] {
                std::printf("+%d mp: %s\n", at, qPrintable(window.playersForTest()));
                std::fflush(stdout);
            });
        QTimer::singleShot(105000, &window, [t0] {
            std::printf("t0 = %s (A indul); J1 fix +25 mp, J2 fix +75 mp\n", qPrintable(t0.toString("HH:mm:ss")));
            QSqlQuery l("SELECT started_at, ended_at, title, player, COALESCE(end_reason, '-') FROM play_log ORDER BY id");
            qint64 base = -1;
            while (l.next()) {
                if (base < 0) base = l.value(0).toLongLong();
                std::printf("  +%3lld .. %s  %-7s P%d %s\n", l.value(0).toLongLong() - base,
                            l.value(1).isNull() ? "  -" : qPrintable(QStringLiteral("+%1").arg(l.value(1).toLongLong() - base, 3)),
                            qPrintable(l.value(2).toString()), l.value(3).toInt(), qPrintable(l.value(4).toString()));
            }
            QSqlQuery s("SELECT i.title, e.status FROM playlist_entries e JOIN items i ON i.id = e.item_id ORDER BY e.position");
            while (s.next()) std::printf("  sor %-7s %s\n", qPrintable(s.value(0).toString()), qPrintable(s.value(1).toString()));
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_CATPATH_TEST")) {
        // Fejlesztéshez: lista-import kategória-útvonallal (CSV oszlop és M3U #EXTGRP).
        const QString dir = qEnvironmentVariable("ETER_CATPATH_TEST");
        QString err;
        const int mix = db.addCategory(QStringLiteral("THE MIX"), "music", "#5cb0ff");
        const int e80 = db.addCategory(QStringLiteral("80s"), "music", "#5cb0ff", &err, mix);
        db.addCategory(QStringLiteral("Rock"), "music", "#5cb0ff", &err, e80);
        const int e90 = db.addCategory(QStringLiteral("90s"), "music", "#5cb0ff", &err, mix);
        db.addCategory(QStringLiteral("Rock"), "music", "#5cb0ff", &err, e90);
        db.addCategory(QStringLiteral("Jingle"), "jingle", "#3ddc84");
        for (int i = 0; i < 6; ++i) {           // már a hangtárban vannak: az import csak frissít (nincs importáló ablak)
            Item it;
            it.categoryId = mix;
            it.path = QStringLiteral("%1/c%2.wav").arg(dir).arg(i);
            it.title = QStringLiteral("c%1").arg(i);
            it.durationMs = 5000;
            db.addItem(it);
        }
        db.notifyItemsChanged();
        for (const QString &q : {QStringLiteral("80s/Rock"), QStringLiteral("90s\\Rock"), QStringLiteral("THE MIX › 80s"),
                                 QStringLiteral("rock"), QStringLiteral("jingle"), QStringLiteral("Nincs ilyen")})
            std::printf("keresés „%s” → %s\n", qPrintable(q), qPrintable(db.categoryPath(db.categoryByPath(q))));
        QFile csv(dir + "/lista.csv");
        csv.open(QIODevice::WriteOnly);
        csv.write(QStringLiteral("Path;Artist;Title;Category\n%1/c0.wav;A;Egy;80s/Rock\n%1/c1.wav;B;Kettő;THE MIX/90s/Rock\n"
                                 "%1/c2.wav;C;Három;80s/Rock/Ballada\n%1/c3.wav;D;Négy;Ismeretlen/Valami\n").arg(dir).toUtf8());
        csv.close();
        QFile m3u(dir + "/lista.m3u");
        m3u.open(QIODevice::WriteOnly);
        m3u.write(QStringLiteral("#EXTM3U\n#EXTINF:5,E - Öt\n#EXTGRP:90s/Rock\n%1/c4.wav\n#EXTGRP:Jingle\n%1/c5.wav\n").arg(dir).toUtf8());
        m3u.close();
        QTimer::singleShot(600, &window, [&window, &db, dir] {
            MainWindow *w = &window;
            auto load = [w, dir](const QString &name) {
                QFile f(dir + "/" + name);
                f.open(QIODevice::ReadOnly);
                const listimp::Table t = listimp::parse(f.readAll(), name);
                listimp::Options o;
                o.map = listimp::autoMap(t);
                w->library()->importList(listimp::records(t, o), true);
            };
            std::fflush(stdout);
            load(QStringLiteral("lista.csv"));
            QTimer::singleShot(2500, &window, [&db, dir, load] {
                load(QStringLiteral("lista.m3u"));
                QTimer::singleShot(2500, qApp, [&db, dir] {
                    for (int i = 0; i < 6; ++i) {
                        const Item it = db.item(db.itemIdByPath(QStringLiteral("%1/c%2.wav").arg(dir).arg(i)));
                        std::printf("c%d.wav (%s) → %s\n", i, qPrintable(it.title), qPrintable(it.categoryName));
                    }
                    std::fflush(stdout);
                    QApplication::exit(0);
                });
            });
        });
    }
    if (qEnvironmentVariableIsSet("ETER_INTROLEN_TEST")) {
        // Fejlesztéshez: az intró hossza a kezdőponttól (playlist, szerkesztő). Az ETER_TRANS_TEST playlistjével.
        QTimer::singleShot(3000, &window, [&window, &db] {
            const QString dir = qEnvironmentVariable("ETER_INTROLEN_TEST");
            Item it;
            it.title = QStringLiteral("Intró próba");
            it.artist = QStringLiteral("Teszt");
            it.path = qEnvironmentVariable("ETER_INTROLEN_FILE");
            it.durationMs = 185000;
            it.kind = QStringLiteral("music");
            it.categoryId = db.items().first().categoryId;
            const int id = db.addItem(it);
            db.setItemMarkers(id, 8000, 15000, 0);
            window.appendItems({id}, 0);
            QTimer::singleShot(1500, &window, [&window, &db, dir, id] {
                window.resize(1440, 900);
                window.grab().save(dir + QStringLiteral("/intro-main.png"));
                auto *ed = new ItemEditorDialog(&db, window.engine(), id, &window);
                ed->resize(1100, 760);
                ed->show();
                QTimer::singleShot(800, &window, [ed, dir] {
                    ed->grab().save(dir + QStringLiteral("/intro-editor.png"));
                    QApplication::exit(0);
                });
            });
        });
    }
    if (qEnvironmentVariableIsSet("ETER_DIAG_TEST")) {
        // Fejlesztéshez: a diagnosztika próbája (fagyás a fő szálon, lassú lekérdezés, késve induló elem, hibajelentés).
        QTimer::singleShot(3000, &window, [&db] {
            std::printf("%s\n", qPrintable(diag::selfTest()));
            DbQuery q;
            q.exec(QStringLiteral("WITH RECURSIVE c(x) AS (SELECT 1 UNION ALL SELECT x + 1 FROM c WHERE x < 3000000) SELECT COUNT(*) FROM c"));
            diag::itemStarted(QStringLiteral("Teszt – Késő dal"), 4200, 0);
            diag::itemStarted(QStringLiteral("Hírek"), 0, 25000);
            for (int i = 0; i < 5; ++i) diag::audioUnderrun();
            diag::audioDeviceEvent(1);
            diag::netTimed(QStringLiteral("Weboldal · sync"), 4500, true);
            Q_UNUSED(db);
        });
        QTimer::singleShot(qEnvironmentVariableIntValue("ETER_DIAG_EXIT") > 0 ? qEnvironmentVariableIntValue("ETER_DIAG_EXIT") : 7000, &window, [] {
            diag::ReportOptions o;
            o.days = 1;
            o.extraSummary = QStringLiteral("(teszt)");
            QString err;
            const QString zip = qEnvironmentVariable("ETER_DIAG_TEST");
            std::printf("jelentés: %d %s\n", int(diag::writeReport(zip, o, &err)), qPrintable(err));
            for (const diag::ReportPart &p : diag::reportParts(o)) std::printf("  %s %lld\n", qPrintable(p.name), (long long)p.bytes);
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_FIXAUTO_TEST")) {
        QTimer::singleShot(3000, &window, [&window] {
            std::printf("%s\n", qPrintable(window.fixAutoTestReport()));
            bool midi = false;
            for (const MidiControl::Action &a : MidiControl::actions()) midi = midi || a.id == QLatin1String("fix_auto");
            std::printf("MIDI-művelet: %d, gyorsbillentyű: %s\n", int(midi), qPrintable(Shortcuts::def(QStringLiteral("fix_auto")).label));
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_ADEXP_TEST")) {
        QTimer::singleShot(4000, &window, [&window, &db] {
            AdCampaign c;
            c.name = QStringLiteral("Teszt");
            c.startDate = QDate::currentDate().addDays(-1);
            c.endDate = QDate::currentDate().addDays(30);
            const int id = db.saveAdCampaign(c);
            window.devAdExpireTest(id);
            // a riport állapota
            for (const auto &r : db.adScheduled(QDate::currentDate().addDays(-1), QDate::currentDate().addDays(1)))
                std::printf("riport: %s\n", qPrintable(r.status));
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_MINW_TEST")) {
        // Fejlesztéshez: a szerkesztőablak és az Ütemező legkisebb szélessége (a legszélesebb elemekkel), képek a mappába.
        QTimer::singleShot(6000, &window, [&window, &db] {
            const QString dir = qEnvironmentVariable("ETER_MINW_TEST");
            auto offenders = [](QWidget *root) {
                QList<QPair<int, QString>> l;
                for (QWidget *w : root->findChildren<QWidget *>()) {
                    if (!w->isVisible()) continue;
                    if (!qobject_cast<QLabel *>(w) && !qobject_cast<QAbstractButton *>(w) && !qobject_cast<QComboBox *>(w)
                        && !qobject_cast<QLineEdit *>(w) && !qobject_cast<QAbstractSpinBox *>(w))
                        continue;
                    const int mw = w->minimumSizeHint().width();
                    QString t = w->metaObject()->className() + QStringLiteral(" ") + w->objectName();
                    if (auto *b = qobject_cast<QAbstractButton *>(w)) t += QStringLiteral(" „") + b->text() + QStringLiteral("”");
                    if (auto *lb = qobject_cast<QLabel *>(w)) t += QStringLiteral(" „") + lb->text().left(40) + QStringLiteral("”");
                    l << qMakePair(mw, t);
                }
                std::sort(l.begin(), l.end(), [](auto &a, auto &b) { return a.first > b.first; });
                for (int i = 0; i < qMin<int>(8, l.size()); ++i) std::printf("    %d %s\n", l[i].first, qPrintable(l[i].second));
            };
            std::printf("elemek: %d\n", int(db.items().size()));
            if (!db.items().isEmpty()) {
                auto *dlg = new ItemEditorDialog(&db, window.engine(), db.items().first().id, &window);
                dlg->show();
                QApplication::processEvents();
                std::printf("szerkesztő: legkisebb %dx%d, méret %dx%d\n", dlg->minimumSizeHint().width(), dlg->minimumSizeHint().height(),
                            dlg->width(), dlg->height());
                offenders(dlg);
                dlg->grab().save(dir + QStringLiteral("/editor.png"));
                dlg->close();
            }
            const QSize ws(qEnvironmentVariableIntValue("ETER_MINW_W") > 0 ? qEnvironmentVariableIntValue("ETER_MINW_W") : 1916,
                           qEnvironmentVariableIntValue("ETER_MINW_H") > 0 ? qEnvironmentVariableIntValue("ETER_MINW_H") : 1000);
            window.resize(ws);
            window.showPage(1);
            std::printf("főablak: legkisebb %dx%d, méret %dx%d\n", window.minimumSize().width(), window.minimumSize().height(), window.width(), window.height());
            QTimer::singleShot(800, &window, [&window, dir, offenders] {
                SchedulerPage *sp = nullptr;
                for (QWidget *w : QApplication::allWidgets())
                    if (auto *p = qobject_cast<SchedulerPage *>(w)) sp = p;
                std::printf("ütemező: %s\n", sp ? "megvan" : "nincs");
                if (sp) {
                    std::printf("ütemező: legkisebb %d, méret %d\n", sp->minimumSizeHint().width(), sp->width());
                    offenders(sp);
                    std::printf("ütemező a főablakban: látható=%d, szélesség %d, %s\n", sp->isVisible(), sp->width(),
                                sp->isVisible() && sp->width() < sp->minimumSizeHint().width() ? "SZŰK (levágva)" : "elfér");
                    if (!sp->isVisible()) {
                        sp->resize(1900, 560);
                        sp->show();
                    }
                    QApplication::processEvents();
                    std::printf("ütemező látható=%d %dx%d\n", sp->isVisible(), sp->width(), sp->height());
                    sp->grab().save(dir + QStringLiteral("/scheduler-page.png"));
                    // A szabályok ablaka (Fix időpontok, Soft fix pontok).
                    if (auto *body = sp->findChild<QWidget *>(QStringLiteral("rulesBody"))) {
                        QWidget *dlg = body->window();
                        dlg->resize(960, 900);
                        dlg->show();
                        QApplication::processEvents();
                        body->resize(920, body->sizeHint().height());
                        body->grab().save(dir + QStringLiteral("/rules.png"));
                        dlg->hide();
                    }
                }
                window.grab().save(dir + QStringLiteral("/scheduler.png"));
                std::fflush(stdout);
                QApplication::exit(0);
            });
        });
    }
    if (qEnvironmentVariableIsSet("ETER_UIC_TEST")) {
        // Fejlesztéshez: a felület testreszabása (profilok, rejtés, ikon, szerkesztő), képek az ETER_UIC_TEST mappába.
        QTimer::singleShot(2500, &window, [&window] {
            const QString dir = qEnvironmentVariable("ETER_UIC_TEST");
            uic::Manager &m = uic::Manager::instance();
            auto shot = [&](const char *name) {
                QApplication::processEvents();
                window.grab().save(dir + QLatin1Char('/') + QLatin1String(name) + QStringLiteral(".png"));
            };
            QMap<QString, int> groups;
            for (const uic::Entry &e : m.entries()) ++groups[e.group];
            std::printf("elemek: %d\n", int(m.entries().size()));
            for (auto it = groups.cbegin(); it != groups.cend(); ++it) std::printf("  %s: %d\n", qPrintable(it.key()), it.value());
            shot("1-teljes");
            m.setCurrent(QStringLiteral("simple"));
            auto vis = [&](const char *key) {
                const QList<QWidget *> ws = m.widgetsOf(QString::fromLatin1(key));
                return ws.isEmpty() ? -1 : int(ws.first()->isVisible());
            };
            std::printf("egyszerű: CUE látszik=%d, Lista ürítése=%d, Kiúsztatás=%d, Ütemező fül=%d\n", vis("player.cue"), vis("playlist.clear"),
                        vis("player.fade"), vis("tab.scheduler"));
            shot("2-egyszeru");
            // A program megjelenítené: a profil szerint rejtve marad; a profil visszaállítva a program szándéka szerint.
            QWidget *clear = m.widgetsOf(QStringLiteral("playlist.clear")).value(0);
            if (clear) clear->setVisible(true);
            std::printf("a program megjelenítené: Lista ürítése látszik=%d\n", vis("playlist.clear"));
            m.setCurrent(QStringLiteral("full"));
            std::printf("teljes: Lista ürítése=%d, CUE=%d\n", vis("playlist.clear"), vis("player.cue"));
            // Saját profil: ikon, csak ikon, felirat
            const QString id = m.createProfile(QStringLiteral("Teszt"), QStringLiteral("simple"));
            m.setCurrent(id);
            m.setHidden(QStringLiteral("playlist.clear"), false);
            m.setIcon(QStringLiteral("playlist.clear"), QStringLiteral("builtin:clear"));
            m.setStyle(QStringLiteral("playlist.clear"), 1);
            m.setIcon(QStringLiteral("playlist.delete"), QStringLiteral("builtin:trash"));
            m.setText(QStringLiteral("playlist.delete"), QStringLiteral("Ki vele"));
            auto *cb = qobject_cast<QAbstractButton *>(m.widgetsOf(QStringLiteral("playlist.clear")).value(0));
            auto *db = qobject_cast<QAbstractButton *>(m.widgetsOf(QStringLiteral("playlist.delete")).value(0));
            std::printf("saját: ürítés felirat=„%s” ikon=%d tipp=%d; törlés felirat=„%s” ikon=%d\n", cb ? qPrintable(cb->text()) : "-",
                        cb && !cb->icon().isNull(), cb && cb->toolTip().contains(QStringLiteral("Lista ürítése")), db ? qPrintable(db->text()) : "-",
                        db && !db->icon().isNull());
            shot("3-sajat");
            const QString file = dir + QStringLiteral("/teszt.eterui.json");
            QString err;
            std::printf("export: %d\n", m.exportProfile(id, file, &err));
            const QString imp = m.importProfile(file, &err);
            m.setCurrent(imp);
            std::printf("import: %s, név=%s, ürítés rejtve=%d, törlés felirat=„%s”\n", qPrintable(imp), qPrintable(m.profileName(imp)),
                        m.isHidden(QStringLiteral("playlist.clear")), qPrintable(m.text(QStringLiteral("playlist.delete"))));
            m.setCurrent(QStringLiteral("simple"));
            std::printf("szerkesztő nyitása\n");
            std::fflush(stdout);
            window.openUiCustomizer();
            std::printf("szerkesztő nyitva\n");
            std::fflush(stdout);
            QTimer::singleShot(600, &window, [&window, dir] {
                auto shot = [&](const char *name) {
                    QApplication::processEvents();
                    window.grab().save(dir + QLatin1Char('/') + QLatin1String(name) + QStringLiteral(".png"));
                };
                shot("4-szerkeszto");
                uic::Manager &m = uic::Manager::instance();
                std::printf("szerkesztés: CUE látszik (halványan)=%d\n", int(m.widgetsOf(QStringLiteral("player.cue")).value(0)->isVisible()));
                // Kattintás a Kiúsztatás gombra szerkesztés közben: elrejti (és nem úsztat ki).
                if (QWidget *fade = m.widgetsOf(QStringLiteral("player.fade")).value(0)) {
                    QMouseEvent press(QEvent::MouseButtonPress, QPointF(5, 5), fade->mapToGlobal(QPointF(5, 5)), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                    QApplication::sendEvent(fade, &press);
                    std::printf("kattintás után a Kiúsztatás rejtve=%d\n", int(m.isHidden(QStringLiteral("player.fade"))));
                    QApplication::sendEvent(fade, &press);
                    std::printf("újra kattintva rejtve=%d\n", int(m.isHidden(QStringLiteral("player.fade"))));
                }
                qputenv("ETER_UIC_SHOT", dir.toUtf8());
                uic::editButton(&window, QStringLiteral("playlist.clear"));
                window.closeUiCustomizer();
                std::printf("bezárva: CUE látszik=%d\n", int(m.widgetsOf(QStringLiteral("player.cue")).value(0)->isVisible()));
                m.setCurrent(QStringLiteral("full"));
                std::fflush(stdout);
                QApplication::exit(0);
            });
        });
    }
    if (qEnvironmentVariableIsSet("ETER_OFFLINE_TEST")) {
        // Fejlesztéshez (szerver mód): kétmásodpercenként egy adásnapló-bejegyzés és az állapot (kapcsolat, sorban álló írások).
        static Item it;
        it.categoryId = db.addCategory(QStringLiteral("Offline"), "music", "#5cb0ff");
        it.title = QStringLiteral("Offline teszt");
        it.kind = QStringLiteral("music");
        it.artist = QStringLiteral("Teszt");
        it.path = QStringLiteral("/tmp/offline.wav");
        it.durationMs = 1000;
        it.id = db.addItem(it);
        auto *t = new QTimer(&app);
        QObject::connect(t, &QTimer::timeout, &app, [&db] {
            const int id = db.logStart(it, -1, 1, QStringLiteral("auto"));
            QElapsedTimer et;
            et.start();
            const int n = int(db.items().size());
            std::printf("offline=%d sor=%d logId=%d elemek=%d (%lld ms)\n", dialect::offline(), dialect::queuedWrites(), id, n, static_cast<long long>(et.elapsed()));
            std::fflush(stdout);
        });
        t->start(2000);
    }
    if (qEnvironmentVariableIsSet("ETER_MIG_TEST")) {
        // Fejlesztéshez: helyi SQLite → szerver → új SQLite fájl, táblánkénti sorszámok összevetése.
        QTimer::singleShot(6000, &app, [&db] {
            sqlsrv::Config cfg;
            const QStringList f = qEnvironmentVariable("ETER_MIG_TEST").split(';');
            if (f.size() >= 5) {
                cfg.host = f[0];
                cfg.port = f[1].toInt();
                cfg.user = f[2];
                cfg.password = f[3];
                cfg.database = f[4];
                cfg.verifyCert = false;
            }
            QString err;
            const int cat = db.addCategory(QStringLiteral("Mig árvíztűrő ő"), "music", "#5cb0ff");
            for (int k = 0; k < 5; ++k) {
                Item it;
                it.categoryId = cat;
                it.title = QStringLiteral("Cím %1 – ünnep ő").arg(k);
                it.artist = QStringLiteral("Előadó");
                it.path = QStringLiteral("/tmp/mig/%1.wav").arg(k);
                it.durationMs = 1000 * (k + 1);
                it.bpm = 120.5 + k;
                db.addItem(it);
            }
            if (qEnvironmentVariableIsSet("ETER_MIG_LONGPATH")) {
                // Hibás sor a végén (a szerveren túl hosszú elérési út): a feltöltésnek egészében el kell maradnia.
                Item bad;
                bad.categoryId = cat;
                bad.title = QStringLiteral("Hosszú");
                bad.path = QStringLiteral("/tmp/") + QString(800, QLatin1Char('x'));
                bad.durationMs = 1000;
                db.addItem(bad);
            }
            const QString out = QStringLiteral("/tmp/mig_out.sqlite");
            const bool a = dbmig::toServer(db.path(), cfg, nullptr, &err);
            std::printf("fel: %d %s\n", a, qPrintable(err));
            err.clear();
            const bool b = a && dbmig::fromServer(cfg, out, nullptr, &err);
            std::printf("le: %d %s\n", b, qPrintable(err));
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_TAGS_TEST")) {
        // Fejlesztéshez: a fájlcímkék olvasása (ID3, FLAC), az átvétel (üres mezők / felülírás), az elemszerkesztő panelje.
        const QString dir = qEnvironmentVariable("ETER_TAGS_TEST");
        db.setSetting("auto_generate", "0");
        const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        QVector<int> ids;
        for (const QString &name : {QStringLiteral("t0.mp3"), QStringLiteral("t1.mp3"), QStringLiteral("t2.flac")}) {
            const QString path = dir + "/" + name;
            eter::Decoder dec;
            if (dec.open(path.toStdString()))
                std::printf("%s dekóder: cím „%s” album „%s” év %d\n", qPrintable(name), dec.title().c_str(), dec.album().c_str(), dec.year());
            eter::FileTags t;
            const bool ok = eter::readFileTags(path.toStdString(), t, true);
            std::printf("%s címkék: ok=%d formátum=%s db=%zu borító=%zu bájt (%s) év=%d bpm=%s kulcs=%s\n", qPrintable(name), ok, t.format.c_str(), t.all.size(),
                        t.cover.size(), t.coverFormat.c_str(), t.year, t.bpm.c_str(), t.key.c_str());
            Item it;
            it.categoryId = cat;
            it.path = path;
            it.title = QFileInfo(path).completeBaseName();
            it.durationMs = 5000;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        auto dump = [&db, &ids](const char *when) {
            for (int id : ids) {
                const Item it = db.item(id);
                QString album;
                int year = 0;
                db.itemExtra(id, &album, &year);
                std::printf("%-14s %-8s cím „%s” előadó „%s” album „%s” év %d műfaj „%s” bpm %.1f hangnem %d\n", when, qPrintable(QFileInfo(it.path).fileName()),
                            qPrintable(it.title), qPrintable(it.artist), qPrintable(album), year, qPrintable(it.genre), it.bpm, it.musicKey);
            }
        };
        dump("import után");
        QStringList sum;
        int n = TagRereadDialog::runNow(&db, ids, tagsync::Fields(), false, &sum);
        std::printf("üres mezők: %d elem frissült: %s\n", n, qPrintable(sum.join(QStringLiteral(" | "))));
        dump("üres mezők");
        db.updateItemDetails(ids[0], cat, QStringLiteral("Régi cím"), QStringLiteral("Régi előadó"), QStringLiteral("Régi album"), 1999);
        sum.clear();
        n = TagRereadDialog::runNow(&db, ids, tagsync::Fields(), false, &sum);
        std::printf("üres mezők, megvan: %d elem frissült (várt 0)\n", n);
        dump("megőrizve");
        tagsync::Fields only;
        only.title = only.artist = only.genre = only.bpm = only.key = false;       // csak album + év
        sum.clear();
        n = TagRereadDialog::runNow(&db, ids, only, true, &sum);
        std::printf("felülírás (album, év): %d elem: %s\n", n, qPrintable(sum.join(QStringLiteral(" | "))));
        dump("felülírás");
        window.appendItems(ids);
        QTimer::singleShot(600, &window, [&window, ids] {
            ItemEditorDialog *ed = window.openItemEditor(ids.first());
            for (QGroupBox *g : ed->findChildren<QGroupBox *>())
                if (g->isCheckable()) g->setChecked(true);
            QTimer::singleShot(800, ed, [ed] {
                const QString shot = qEnvironmentVariable("ETER_TAGS_SHOT");
                if (!shot.isEmpty()) ed->grab().save(shot);
                // Az „Átvétel” gomb: a kipipált sorok az űrlapba kerülnek.
                for (QPushButton *b : ed->findChildren<QPushButton *>())
                    if (b->text() == TR("Kijelöltek átvétele")) b->click();
                std::printf("űrlap átvétel után: cím „%s”\n", qPrintable(ed->findChild<QLineEdit *>() ? ed->findChild<QLineEdit *>()->text() : QString()));
                std::fflush(stdout);
                QApplication::exit(0);
            });
        });
    }
    if (qEnvironmentVariableIsSet("ETER_SUBCAT_TEST")) {
        // Fejlesztéshez: alkategóriák. Fa (útvonal, mélység, ág elemszáma), körbe tétel tiltása, a hangtár szűrője az
        // egész ágra, az ütemező az egész ágból / csak a saját elemekből, törlés a szülőbe.
        const QString dir = qEnvironmentVariable("ETER_SUBCAT_TEST");
        db.setSetting("auto_generate", "0");
        QString err;
        const int mix = db.addCategory(QStringLiteral("THE MIX"), "music", "#5cb0ff");
        const int e80 = db.addCategory(QStringLiteral("80s"), "music", "#5cb0ff", &err, mix);
        const int rock = db.addCategory(QStringLiteral("Rock"), "music", "#5cb0ff", &err, e80);
        const int ball = db.addCategory(QStringLiteral("Balladák"), "jingle", "#c58cff", &err, rock);   // a típus a szülőé lesz
        const int e90 = db.addCategory(QStringLiteral("90s"), "music", "#5cb0ff", &err, mix);
        const int rock90 = db.addCategory(QStringLiteral("Rock"), "music", "#5cb0ff", &err, e90);       // ugyanaz a név más szülő alatt
        const int dup = db.addCategory(QStringLiteral("Rock"), "music", "#5cb0ff", &err, e80);
        std::printf("azonos név más szülő alatt: %s; ugyanott még egyszer: %s\n", rock90 ? "megy" : "NEM", dup ? "MEGY (HIBA)" : "elutasítva");
        int n = 0;
        auto add = [&](int cat, const QString &title) {
            Item it;
            it.categoryId = cat;
            it.path = QStringLiteral("%1/c%2.wav").arg(dir).arg(n++);
            it.title = title;
            it.durationMs = 200000;
            return db.addItem(it);
        };
        add(mix, "Mix 1");
        add(e80, "80s 1");
        add(e80, "80s 2");
        add(rock, "Rock 1");
        add(ball, "Ballada 1");
        add(e90, "90s 1");
        db.notifyItemsChanged();
        for (const Category &c : db.categories())
            std::printf("  %s%s [%s] saját %d, ág %d\n", QString(c.depth * 2, QLatin1Char(' ')).toUtf8().constData(), qPrintable(c.label()),
                        qPrintable(c.kind), c.itemCount, c.branchCount);
        std::printf("körbe tétel (80s a Rock alá): %s\n", db.setCategoryParent(e80, rock, &err) ? "MEGY (HIBA)" : "elutasítva");
        QStringList br;
        for (int id : db.categoryBranch(e80)) br << db.categoryPath(id);
        br.sort();
        std::printf("a 80s ága: %s\n", qPrintable(br.join(QStringLiteral(", "))));
        std::printf("elem kategórianeve: %s\n", qPrintable(db.item(db.itemIdByPath(QStringLiteral("%1/c4.wav").arg(dir))).categoryName));
        // ütemező: egész ág / csak saját
        auto gen = [&](bool own) {
            const int clock = db.addClock(own ? QStringLiteral("Saját") : QStringLiteral("Ág"), "#5cb0ff");
            ClockSlot sl;
            sl.clockId = clock;
            sl.type = QStringLiteral("category");
            sl.categoryId = e80;
            sl.count = 12;
            sl.ownOnly = own;
            db.addSlot(sl);
            const QDateTime h(eter::now().date().addDays(own ? 3 : 2), QTime(10, 0));
            const int wd = h.date().dayOfWeek() - 1;
            db.setGrid(wd, 10, clock);
            Scheduler sch(&db);
            sch.generateHours({h}, eter::now(), true);
            QSet<QString> got;
            for (const Entry &e : db.pendingEntries())
                if (e.playlistKey == Scheduler::keyOf(h)) got.insert(e.item.title);
            QStringList l(got.begin(), got.end());
            l.sort();
            std::printf("óraséma (%s): %s\n", own ? "csak a saját elemei" : "egész ág", qPrintable(l.join(QStringLiteral(", "))));
            for (const ClockSlot &x : db.clockSlots(clock)) std::printf("  forrás: %s\n", qPrintable(x.label));
        };
        gen(false);
        gen(true);
        // hangtár szűrője
        QTimer::singleShot(600, &window, [&window, &db, e80, rock, dir] {
            Q_UNUSED(dir);
            LibraryPanel *lib = window.library();
            lib->selectCategoryNode(e80, QString());
            QApplication::processEvents();
            auto *view = lib->findChild<QTableView *>();
            std::printf("hangtár, 80s (ág): %d sor\n", view ? view->model()->rowCount() : -1);
            if (auto *tree = lib->findChild<LibraryTree *>()) {
                tree->setBranchMode(false);
                QApplication::processEvents();
                std::printf("hangtár, 80s (csak saját): %d sor\n", view ? view->model()->rowCount() : -1);
                tree->setBranchMode(true);
            }
            // törlés a szülőbe: a Rock elemei és a Balladák a 80s alá
            QString err;
            const bool ok = db.deleteCategory(rock, &err, true);
            std::printf("Rock törlése a szülőbe: %s %s\n", ok ? "kész" : "HIBA", qPrintable(err));
            for (const Category &c : db.categories())
                if (c.kind == QLatin1String("music"))
                    std::printf("  %s saját %d, ág %d\n", qPrintable(c.label()), c.itemCount, c.branchCount);
            if (qEnvironmentVariableIsSet("ETER_SUBCAT_SHOT")) {
                const QString out = qEnvironmentVariable("ETER_SUBCAT_SHOT");
                auto *dlg = new CategoriesDialog(&db, &window);
                dlg->resize(900, 540);
                dlg->show();
                QApplication::processEvents();
                dlg->grab().save(out + "/cats.png");
                dlg->close();
                lib->setParent(nullptr);
                lib->resize(1100, 600);
                lib->show();
                lib->selectCategoryNode(e80, QString());
                QApplication::processEvents();
                lib->grab().save(out + "/lib.png");
            }
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_DAYEDIT_TEST")) {
        // Fejlesztéshez: Playlist szerkesztő → Generált napok. Holnap 6–8 óra generálása, áthúzás órák között,
        // beszúrás a hangtárból, törlés; a végén az adatbázis sorrendje egyezik-e a főablakéval és a szerkesztőével.
        const QString dir = qEnvironmentVariable("ETER_DAYEDIT_TEST");
        db.setSetting("auto_generate", "0");
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        QVector<int> songs;
        for (int i = 0; i < 40; ++i) {
            Item it;
            it.categoryId = music;
            it.path = QStringLiteral("%1/s%2.wav").arg(dir).arg(i);
            it.title = QStringLiteral("Szám %1").arg(i);
            it.artist = QStringLiteral("Előadó %1").arg(i);
            it.durationMs = 200000 + i * 1000;
            songs << db.addItem(it);
        }
        {
            const int other = db.addCategory(QStringLiteral("Beszúrás"), "jingle", "#f5a524");
            Item it;
            it.categoryId = other;
            it.path = dir + QStringLiteral("/s0.wav");
            it.path = QStringLiteral("%1/extra.wav").arg(dir);
            it.title = QStringLiteral("Beszúrt elem");
            it.durationMs = 10000;
            songs << db.addItem(it);
        }
        const int clock = db.addClock(QStringLiteral("Reggeli"), "#5cb0ff");
        ClockSlot sl;
        sl.clockId = clock;
        sl.type = QStringLiteral("fill");
        sl.categoryId = music;
        db.addSlot(sl);
        for (int d = 0; d < 7; ++d)
            for (int h : {6, 7, 8}) db.setGrid(d, h, clock);
        db.notifyItemsChanged();
        QTimer::singleShot(800, &window, [&window, &db, songs] {
            PlaylistEditorPage *pe = window.playlistPage();
            const QDate tomorrow = eter::now().date().addDays(1);
            pe->showDay(tomorrow);
            auto dump = [pe](const char *what) {
                const QStringList l = pe->dayLinesForTest();
                std::printf("== %s (%d sor)\n", what, int(l.size()));
                for (int i = 0; i < l.size(); ++i)
                    if ((i >= 12 && i < 18) || (i >= 28 && i < 33) || (i >= 46 && i < 51)) std::printf("  %3d %s\n", i, qPrintable(l[i].left(100)));
            };
            auto rowOf = [pe](const QString &needle, int from = 0) {
                const QStringList l = pe->dayLinesForTest();
                for (int i = from; i < l.size(); ++i)
                    if (l[i].contains(needle)) return i;
                return -1;
            };
            dump("indulás");
            pe->dayGenerateMissingForTest();
            QApplication::processEvents();
            dump("generálás után");
            // a 08 óra első sorát a 07 óra elejére
            const int h7 = rowOf(QStringLiteral("07:00 –")), h8 = rowOf(QStringLiteral("08:00 –"));
            const QString moved = pe->dayLinesForTest().value(h8 + 1).section(QStringLiteral(" | "), 1, 1);
            pe->dayDropForTest(h8 + 1, h7 + 1);
            QApplication::processEvents();
            const int at = rowOf(moved);
            std::printf("áthúzva: %s → sor %d (a 07 óra első sora: %d)\n", qPrintable(moved), at, rowOf(QStringLiteral("07:00 –")) + 1);
            // beszúrás: a 08 óra fejlécére ejtve = a 07 óra végére
            pe->dayInsertForTest({songs.last()}, rowOf(QStringLiteral("08:00 –")));
            QApplication::processEvents();
            const int ins = rowOf(QStringLiteral("Beszúrt elem"));
            std::printf("beszúrva: sor %d, közvetlenül a 08 fejléc előtt: %s\n", ins, ins + 1 == rowOf(QStringLiteral("08:00 –")) ? "igen" : "NEM");
            // törlés: a 06 óra első sora
            int delRow = rowOf(QStringLiteral("06:00 –")) + 1;
            while (pe->dayLinesForTest().value(delRow).contains(QStringLiteral("⊘"))) ++delRow;
            const QString gone = pe->dayLinesForTest().value(delRow).section(QStringLiteral(" | "), 1, 1);
            pe->dayRemoveForTest(delRow);
            QApplication::processEvents();
            std::printf("törölve: %s → %s\n", qPrintable(gone), rowOf(gone) < 0 ? "eltűnt" : "MÉG OTT");
            dump("szerkesztés után");
            const QStringList before = pe->dayLinesForTest();
            window.reloadPlaylistForTest();
            pe->showDay(tomorrow);
            QApplication::processEvents();
            QStringList a = before, b = pe->dayLinesForTest();
            for (QString &x : a) x = x.section(QStringLiteral(" | "), 1, 1);
            for (QString &x : b) x = x.section(QStringLiteral(" | "), 1, 1);
            std::printf("adatbázisból újratöltve a sorrend: %s\n", a == b ? "egyezik" : "ELTÉR");
            // a fő playlistben is ott van-e (a 07 óra első eleme)
            QStringList main;
            for (int i = 0; i < window.rowCountForTest(); ++i) main << window.rowTitleForTest(i);
            std::printf("a fő playlistben: %s %s\n", qPrintable(moved), main.contains(moved) ? "megvan" : "NINCS");
            if (qEnvironmentVariableIsSet("ETER_DAYEDIT_SHOT")) {
                window.resize(1500, 900);
                window.showPage(3);
                QApplication::processEvents();
                pe->setParent(nullptr);
                pe->resize(1500, 850);
                pe->show();
                QApplication::processEvents();
                pe->grab().save(qEnvironmentVariable("ETER_DAYEDIT_SHOT"));
            }
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_ARTISTW_TEST")) {
        // Fejlesztéshez: egy hosszú előadónév (megtalált előadói adatokkal) ne szélesítse ki a lejátszó panelt.
        QTimer::singleShot(800, &window, [&window] {
            PlayerWidget *p = window.playerWidget(0);
            auto minW = [p] { return p->minimumSizeHint().width(); };
            const int before = minW();
            p->setMeta(QStringLiteral("6IXER PARTY"), QStringLiteral("BIGXTHAPLUG, SNOOP DOGG, RO$AMA, MURDAGANG PB, YUNG HOOD, 600 ENT., "
                                                                    "ANOTHER VERY LONG FEATURED ARTIST NAME, AND ONE MORE"));
            for (QLabel *l : p->findChildren<QLabel *>())
                if (l->objectName() == QLatin1String("muted") && l->text().startsWith(QLatin1String("BIGX")))
                    l->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Preferred);   // mint megtalált előadónál
            QApplication::processEvents();
            std::printf("lejátszó legkisebb szélessége: %d → %d px\n", before, minW());
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_CUEOUT_EDITOR")) {
        // Fejlesztéshez: az elemszerkesztő „Csend levágása” gombja a cue outot is beállítja. A mappában: music.wav, jingle.wav.
        const QString dir = qEnvironmentVariable("ETER_CUEOUT_EDITOR");
        const int cm = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int cj = db.addCategory(QStringLiteral("Jingle"), "jingle", "#f5a524");
        auto add = [&db, &dir](int cat, const QString &file) {
            Item it;
            it.categoryId = cat;
            it.path = dir + "/" + file;
            it.title = file;
            eter::Decoder dec;
            if (dec.open(it.path.toStdString())) it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            return db.addItem(it);
        };
        const int m = add(cm, "music.wav"), j = add(cj, "jingle.wav");
        db.notifyItemsChanged();
        auto run = [&window](int id, int delay) {
            QTimer::singleShot(delay, &window, [&window, id] {
                ItemEditorDialog *dlg = window.openItemEditor(id);
                QTimer::singleShot(2000, dlg, [dlg, id] {
                    dlg->trimSilence();
                    std::printf("szerkesztő[%d]: kezdőpont %lld, outro %lld, cue out %lld ms\n", id, (long long)dlg->wave()->marker(MarkerWave::CueIn),
                                (long long)dlg->wave()->marker(MarkerWave::Outro), (long long)dlg->wave()->marker(MarkerWave::CueOut));
                    std::fflush(stdout);
                    dlg->deleteLater();
                });
            });
        };
        run(m, 500);
        run(j, 4000);
        QTimer::singleShot(7500, &window, [] { QApplication::exit(0); });
    }
    if (qEnvironmentVariableIsSet("ETER_TRIM_TEST")) {
        // Fejlesztéshez (GitHub): az eleji csend levágása minden elemnél, és az elemszerkesztő nagyítása, finom
        // húzása, „Csend levágása” gombja. A mappában: lead3.mp3 (3 mp csend + hang), jlead.mp3 (0,8 mp csend +
        // 2 mp jingle + 1,5 mp csend), song1.mp3.
        const QString dir = qEnvironmentVariable("ETER_TRIM_TEST");
        const int music = db.addCategory(QStringLiteral("Music"), "music", "#5cb0ff");
        const int jingles = db.addCategory(QStringLiteral("Jingle"), "jingle", "#f5a524");
        auto add = [&db, &dir](int cat, const QString &file, const QString &title) {
            Item it;
            it.categoryId = cat;
            it.path = dir + "/" + file;
            it.title = title;
            eter::Decoder dec;
            if (dec.open(it.path.toStdString())) it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            return db.addItem(it);
        };
        const int jl = add(jingles, "jlead.mp3", "Jingle-lead"), l3 = add(music, "lead3.mp3", "Lead3"), s1 = add(music, "song1.mp3", "Song1");
        db.notifyItemsChanged();
        window.setMode(MainWindow::Auto);
        QTimer::singleShot(1000, &window, [&window, jl, l3, s1] { window.appendItems({jl, l3, s1}); });
        QTimer::singleShot(4000, &window, [&window] {
            std::printf("betöltve: %s · %s\n", qPrintable(window.rowSummaryForTest().join(" ")), qPrintable(window.playersForTest()));
            window.next();
        });
        for (int at : {4300, 4800, 5300, 6300, 7300, 8000, 8500})
            QTimer::singleShot(at, &window, [&window, at] { std::printf("%.1f mp: %s\n", at / 1000.0, qPrintable(window.playersForTest())); });
        QTimer::singleShot(9000, &window, [&window, jl] {
            ItemEditorDialog *dlg = window.openItemEditor(jl);
            QTimer::singleShot(2500, dlg, [dlg] {
                dlg->trimSilence();
                dlg->wave()->zoomBy(4.0, dlg->wave()->marker(MarkerWave::CueIn));
                QApplication::processEvents();
                const QPointF h = dlg->wave()->markerPos(MarkerWave::CueIn);
                // húzás 30 képponttal jobbra, Shift nélkül, majd Shifttel még 30-cal
                auto drag = [dlg](QPointF from, double dx, Qt::KeyboardModifiers mods) {
                    QWidget *w = dlg->wave();
                    QMouseEvent press(QEvent::MouseButtonPress, from, w->mapToGlobal(from), Qt::LeftButton, Qt::LeftButton, mods);
                    QApplication::sendEvent(w, &press);
                    const QPointF to = from + QPointF(dx, 0);
                    QMouseEvent move(QEvent::MouseMove, to, w->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, mods);
                    QApplication::sendEvent(w, &move);
                    QMouseEvent rel(QEvent::MouseButtonRelease, to, w->mapToGlobal(to), Qt::LeftButton, Qt::NoButton, mods);
                    QApplication::sendEvent(w, &rel);
                    QApplication::processEvents();
                };
                const qint64 before = dlg->wave()->marker(MarkerWave::CueIn);
                drag(QPointF(h.x() + 10, h.y()), 30, Qt::NoModifier);
                const qint64 mid = dlg->wave()->marker(MarkerWave::CueIn);
                drag(QPointF(dlg->wave()->markerPos(MarkerWave::CueIn).x() + 10, h.y()), 30, Qt::ShiftModifier);
                const qint64 after = dlg->wave()->marker(MarkerWave::CueIn);
                std::printf("szerkesztő: csend levágva → kezdőpont %lld ms, outro %lld ms; ×4 nagyítva; húzás +30 px: %lld ms, Shifttel +30 px: %lld ms\n",
                            static_cast<long long>(before), static_cast<long long>(dlg->wave()->marker(MarkerWave::Outro)),
                            static_cast<long long>(mid), static_cast<long long>(after));
                if (qEnvironmentVariableIsSet("ETER_TRIM_GRAB")) {
                    dlg->resize(980, 640);
                    QApplication::processEvents();
                    dlg->grab().save(qEnvironmentVariable("ETER_TRIM_GRAB"));
                }
                std::fflush(stdout);
                QApplication::exit(0);
            });
        });
    }
    if (qEnvironmentVariableIsSet("ETER_EXT_TEST")) {
        // Fejlesztéshez: külső playlistek. ETER_EXT_TEST = a tesztmappa (pl/ a playlistek, zene/ a hangfájlok, base.mp3
        // a tartalék séma eleme). A heti rácsban 13–18 óra „Külső playlist”, a többi „Zenei óra”. Indítás után a
        // playlist óránként, majd megérkezik a 16 órás fájl (eddig a tartalékból szólt), végül képek.
        const QString dir = qEnvironmentVariable("ETER_EXT_TEST");
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        for (int i = 0; i < 30; ++i) {
            Item it;
            it.categoryId = music;
            it.path = dir + QStringLiteral("/base.mp3");
            if (i) {
                const QString alias = dir + QStringLiteral("/tartalek%1.mp3").arg(i);
                QFile::link(dir + QStringLiteral("/base.mp3"), alias);
                it.path = alias;
            }
            it.title = QStringLiteral("Tartalék %1").arg(i);
            it.artist = QStringLiteral("Éter");
            it.durationMs = 200000;
            db.addItem(it);
        }
        const int clock = db.addClock(QStringLiteral("Zenei óra"), "#f5a524");
        ClockSlot cs;
        cs.clockId = clock;
        cs.type = "fill";
        cs.categoryId = music;
        db.addSlot(cs);
        db.setSetting("ext_enabled", "1");
        db.setSetting("ext_dir", dir + QStringLiteral("/pl"));
        db.setSetting("ext_path_map", QString::fromUtf8(QJsonDocument(QJsonArray{QJsonArray{QStringLiteral("C:\\Users\\letoltes\\Desktop\\zene"), dir + QStringLiteral("/zene")}}).toJson(QJsonDocument::Compact)));
        const int extClock = window.externalPlaylists()->clockId(true);
        for (int d = 0; d < 7; ++d)
            for (int h = 0; h < 24; ++h) db.setGrid(d, h, h >= 13 && h <= 18 ? extClock : clock);
        db.setSetting("generate_ahead_hours", qEnvironmentVariable("ETER_EXT_AHEAD", "3"));
        db.setSetting("artist_separation_min", "0");
        db.setSetting("title_separation_min", "0");
        db.notifyItemsChanged();
        window.schedulerPage()->refreshAll();
        auto dump = [&db](const char *what) {
            std::printf("== %s (%s)\n", what, qPrintable(eter::now().toString("HH:mm")));
            QMap<int, QStringList> byHour;
            QMap<int, int> count;
            for (const Entry &e : db.pendingEntries()) {
                ++count[e.playlistKey];
                if (!e.note.isEmpty() || e.fixedStartS >= 0)
                    byHour[e.playlistKey] << QStringLiteral("%1%2 %3").arg(e.fixedStartS >= 0 ? "[FIX] " : "", e.item.title, e.note.isEmpty() ? QString() : "{" + e.note + "}");
            }
            for (auto it = count.cbegin(); it != count.cend(); ++it)
                std::printf("  %02d:00  %2d elem  %s\n", it.key() % 100, it.value(), qPrintable(byHour.value(it.key()).join(" | ")));
            std::fflush(stdout);
        };
        QTimer::singleShot(1500, &window, [&window, &db, dir, dump] {
            dump("indulás után");
            QFile::copy(qEnvironmentVariable("ETER_EXT_SRC") + "/nov.30-16.M3U", dir + "/pl/nov.27-16.M3U");
            const QVector<ExtReport> rep = window.runExternalNow();
            dump("a 16 órás fájl megérkezett (Beolvasás most)");
            for (const ExtReport &r : rep)
                std::printf("  jelentés: %s %02d:00 össz %d, hangtár %d, új %d, hiányzik %d %s\n", qPrintable(r.file), r.key % 100, r.total,
                            r.fromLibrary, r.added, r.missing, qPrintable(r.error));
            std::fflush(stdout);
            {
                // Egész napos fájl (holnap): órákra bontva.
                QString err;
                window.importExternalFile(dir + "/pl/nov.28-00.M3U", &err);
                QMap<int, int> n;
                QMap<int, QString> first;
                for (const Entry &e : db.pendingEntries())
                    if (e.playlistKey / 100 != eter::now().date().toString("yyyyMMdd").toInt()) {
                        ++n[e.playlistKey % 100];
                        if (e.fixedStartS >= 0) first[e.playlistKey % 100] = e.item.title;
                    }
                QStringList parts;
                for (auto it = n.cbegin(); it != n.cend(); ++it) parts << QStringLiteral("%1h:%2(%3)").arg(it.key()).arg(it.value()).arg(first.value(it.key()));
                std::printf("egész napos fájl: %s %s\n", qPrintable(parts.join(' ')), qPrintable(err));
                std::fflush(stdout);
            }
            const QString shots = qEnvironmentVariable("ETER_EXT_SHOTS");
            if (!shots.isEmpty()) {
                window.resize(1600, 1000);
                window.grab().save(shots + "/ext-adas.png");

                window.openSettingsPage(TR("Külső playlistek"));
                QTimer::singleShot(600, &window, [&window, shots] {
                    for (QWidget *w : QApplication::topLevelWidgets())
                        if (w->isVisible() && w->windowTitle() == TR("Beállítások")) {
                            w->resize(980, 1250);
                            QApplication::processEvents();
                            w->grab().save(shots + "/ext-beallitas.png");
                            w->close();
                        }
                    window.showPage(1);
                    QTimer::singleShot(600, &window, [&window, shots] {
                        for (QWidget *w : QApplication::topLevelWidgets())
                            if (w->isVisible() && w != &window && w->findChild<SchedulerPage *>()) w->grab().save(shots + "/ext-utemezo.png");
                        if (window.schedulerPage()->isVisible() && window.schedulerPage()->window() == &window) window.grab().save(shots + "/ext-utemezo.png");
                        QApplication::exit(0);
                    });
                });
                return;
            }
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_RMIC_TEST")) {
        // Fejlesztéshez: távoli mikrofon; a mappa „cmd” fájlja soronként egy parancs. „rec 1/0”: az adás jele a rec.raw-ba (f32, sztereó).
        const QString dir = qEnvironmentVariable("ETER_RMIC_TEST");
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        QVector<int> ids;
        for (const QString &f : parser.positionalArguments()) {
            Item it;
            it.categoryId = music;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QFileInfo(f).completeBaseName();
            it.artist = QStringLiteral("Előadó");
            eter::Decoder dec;
            if (dec.open(it.path.toStdString())) it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        window.appendItems(ids);
        auto *t = new QTimer(&window);
        auto rec = std::make_shared<std::unique_ptr<QFile>>();
        QObject::connect(t, &QTimer::timeout, &window, [&window, dir, rec] {
            if (*rec) {
                std::vector<float> b(48000 * 2);
                const int n = window.engineForTest().readProgram(b.data(), 48000);
                (*rec)->write(reinterpret_cast<const char *>(b.data()), qint64(n) * 8);
            }
            QFile f(dir + QStringLiteral("/cmd"));
            if (!f.exists() || !f.open(QIODevice::ReadOnly)) return;
            const QStringList lines = QString::fromUtf8(f.readAll()).split(QLatin1Char('\n'), Qt::SkipEmptyParts);
            f.close();
            f.remove();
            QString out;
            for (const QString &l : lines) {
                if (l == QLatin1String("quit")) return QApplication::exit(0);
                if (l == QLatin1String("rec 1")) {
                    window.engineForTest().setProgramTap(true);
                    *rec = std::make_unique<QFile>(dir + QStringLiteral("/rec.raw"));
                    (*rec)->open(QIODevice::WriteOnly);
                    out += QStringLiteral("rec\n");
                } else if (l == QLatin1String("rec 0")) {
                    rec->reset();
                    out += QStringLiteral("rec\n");
                } else {
                    out += window.remoteMicTest(l) + QLatin1Char('\n');
                }
            }
            QFile o(dir + QStringLiteral("/out.tmp"));
            o.open(QIODevice::WriteOnly);
            o.write(out.toUtf8());
            o.close();
            QFile::rename(dir + QStringLiteral("/out.tmp"), dir + QStringLiteral("/out"));
        });
        t->start(30);
    }
    if (qEnvironmentVariableIsSet("ETER_STRETCH_TEST"))
        QTimer::singleShot(600, &window, [&window] {
            window.stretchTest(qEnvironmentVariable("ETER_STRETCH_TEST"));
            QCoreApplication::exit(0);
        });
    if (qEnvironmentVariableIsSet("ETER_FIXFILL_TEST")) {
        // A fix pont előtti kitöltés szabálya (0.137.1): „kitöltés, rövidítés és csere” mellett a fix pont előtti dal végigszól; amelyből csak
        // egy töredék szólna, nem kerülhet be, és 15 mp-nél hosszabb csend sem maradhat. A mappa: ide írja a próbahangokat.
        // Véletlen (mindig ugyanolyan) listák; a kilépési kód a hibás órák száma. Futtatás: scripts/check_fix_fill.sh.
        QTimer::singleShot(300, &window, [&window, &db] {
            const QString dir = qEnvironmentVariable("ETER_FIXFILL_TEST");
            auto wav = [&dir](int n, int ms) {
                const quint32 len = quint32(ms) * 8;
                QByteArray h("RIFF");
                auto u4 = [&h](quint32 x) { for (int i = 0; i < 4; ++i) h.append(char(x >> (8 * i))); };
                auto u2 = [&h](quint16 x) { for (int i = 0; i < 2; ++i) h.append(char(x >> (8 * i))); };
                u4(36 + len); h += "WAVEfmt "; u4(16); u2(1); u2(1); u4(8000); u4(8000); u2(1); u2(8); h += "data"; u4(len);
                QByteArray d(int(len), 0);
                for (quint32 i = 0; i < len; ++i) d[int(i)] = char((i / 12) % 2 ? 190 : 66);
                const QString path = QStringLiteral("%1/%2.wav").arg(dir).arg(n);
                QFile f(path);
                if (f.open(QIODevice::WriteOnly)) f.write(h + d);
                return path;
            };
            std::mt19937 rnd(7);
            for (const auto &[k, v] : {std::pair{"auto_generate", "0"}, {"fix_adjust", "both"}, {"fix_gap_fill", "1"}, {"title_separation_min", "30"}})
                db.setSetting(QLatin1String(k), QLatin1String(v));
            const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff"), jingle = db.addCategory(QStringLiteral("ID"), "jingle", "#4bd07f");
            db.setSetting("fix_fill_category", QString::number(music));
            QVector<int> songs, ms;
            for (int i = 0; i <= 60; ++i) {
                Item it;
                it.categoryId = i < 60 ? music : jingle;
                it.title = QStringLiteral("Dal %1").arg(i);
                it.artist = QStringLiteral("E%1").arg(i);
                it.durationMs = i < 60 ? 122000 + int(rnd() % 150000) : 7000;
                it.path = wav(i, int(it.durationMs));
                songs << db.addItem(it);
                ms << int(it.durationMs);
            }
            const int id = songs.takeLast();
            db.notifyItemsChanged();
            int bad = 0;
            const int hours = 30;
            window.setMode(MainWindow::Auto);
            for (int k = 0; k < hours; ++k) {
                const QDate day = QDate(2027, 1, 8).addDays(k);
                eter::setClockOffsetMs(eter::wallNow().msecsTo(eter::at(day, QTime(10, 12))));
                window.clearPlaylistForTest();
                QVector<int> list = songs;
                for (int i = int(list.size()) - 1; i > 0; --i) list.swapItemsAt(i, int(rnd() % quint32(i + 1)));
                const qint64 goal = 28 * 60000 + int(rnd() % 200000) - 100000;
                qint64 t = 0;
                QVector<int> before;
                for (int s : std::as_const(list)) {
                    if (t + 90000 >= goal) break;
                    before << s;
                    t += ms[int(songs.indexOf(s))];
                }
                const int pl = db.playlistFor(day, 10);
                for (int s : before) db.addEntry(pl, s, "scheduler");
                const Entry e = db.addEntry(pl, id, "scheduler", 2400);
                ClockTrans hard;
                hard.fixedMode = QStringLiteral("hard");
                db.setEntryTrans(e.id, hard);
                emit window.schedulerPage()->generated({});
                const auto [play, air] = window.fixFillForTest(id);
                const bool ok = air > 0 && play * 100 >= air * 70 && play <= air + 15000;
                bad += !ok;
                if (!ok) printf("HIBA %s: %.0f mp szól el a %.0f mp-ből\n", qPrintable(day.toString(Qt::ISODate)), double(play) / 1000, double(air) / 1000);
            }
            printf("fix pont előtti kitöltés: %d óra, hibás: %d\n", hours, bad);
            fflush(stdout);
            QCoreApplication::exit(bad);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_AUTOSWAP_TEST")) {
        // A 0.166.1-ben javított hiba őre: az automatika fix pontonként legfeljebb KÉT ütemezett dalt cserélhet le (többszöri újraszámolás
        // után is), és ha később hiány lesz, a kivett dalokat veszi vissza. A kitöltő elemek itt szándékosan hosszúak (kb. 5 perc).
        // A kilépési kód a hibák száma. Futtatás: scripts/check_fix_fill.sh (a kitöltési teszttel együtt).
        QTimer::singleShot(300, &window, [&window, &db] {
            const QString dir = qEnvironmentVariable("ETER_AUTOSWAP_TEST");
            std::mt19937 rnd(11);
            int files = 0;
            for (const auto &[k, v] : {std::pair{"auto_generate", "0"}, {"fix_adjust", "both"}, {"fix_gap_fill", "1"}, {"title_separation_min", "30"}})
                db.setSetting(QLatin1String(k), QLatin1String(v));
            const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff"), fill = db.addCategory(QStringLiteral("Fill"), "music", "#b78cff"),
                      jingle = db.addCategory(QStringLiteral("ID"), "jingle", "#4bd07f");
            db.setSetting("fix_fill_category", QString::number(fill));
            QHash<int, int> lengths;
            auto add = [&](int category, int ms) {
                Item it;
                it.categoryId = category;
                it.title = QStringLiteral("Elem %1").arg(files);
                it.artist = QStringLiteral("E%1").arg(files);
                it.durationMs = ms;
                it.path = QStringLiteral("%1/%2.wav").arg(dir).arg(files++);
                const quint32 len = quint32(ms) * 8;
                QByteArray h("RIFF");
                auto u4 = [&h](quint32 x) { for (int i = 0; i < 4; ++i) h.append(char(x >> (8 * i))); };
                auto u2 = [&h](quint16 x) { for (int i = 0; i < 2; ++i) h.append(char(x >> (8 * i))); };
                u4(36 + len); h += "WAVEfmt "; u4(16); u2(1); u2(1); u4(8000); u4(8000); u2(1); u2(8); h += "data"; u4(len);
                QFile f(it.path);
                if (f.open(QIODevice::WriteOnly)) f.write(h + QByteArray(int(len), char(128)));
                const int id = db.addItem(it);
                lengths.insert(id, ms);
                return id;
            };
            QVector<int> songs, fixedSongs, jingles;
            for (int i = 0; i < 16; ++i) songs << add(music, 130000 + int(rnd() % 90000));
            for (int i = 0; i < 7; ++i) fixedSongs << add(music, i < 2 ? 200000 : 180000);
            for (int i = 0; i < 6; ++i) add(fill, 280000 + int(rnd() % 40000));
            for (int i = 0; i < 7; ++i) jingles << add(jingle, 1000 + int(rnd() % 7000));
            const int ad = add(jingle, 131000);
            db.notifyItemsChanged();
            window.setMode(MainWindow::Auto);
            int bad = 0, day = 0;
            auto prepare = [&](const QVector<int> &list) {
                const QDate date = QDate(2027, 1, 8).addDays(day++);
                eter::setClockOffsetMs(eter::wallNow().msecsTo(eter::at(date, QTime(9, 44))));
                window.clearPlaylistForTest();
                const int pl = db.playlistFor(date, 9);
                for (int s = 0; s < list.size(); ++s) {
                    db.addEntry(pl, jingles[s % 6], "scheduler");
                    db.addEntry(pl, list[s], "scheduler");
                }
                const Entry e = db.addEntry(pl, ad, "scheduler", 57 * 60 + 51);
                ClockTrans hard;
                hard.fixedMode = QStringLiteral("hard");
                db.setEntryTrans(e.id, hard);
                emit window.schedulerPage()->generated({});
            };
            // hány ütemezett (és nem kézzel törölt) dal hiányzik az adásba kerülők közül
            auto missing = [](const QVector<int> &planned, const QVector<std::pair<int, int>> &rows, const QSet<int> &deleted) {
                int n = 0;
                for (int s : planned)
                    n += !deleted.contains(s) && std::none_of(rows.begin(), rows.end(), [s](const auto &r) { return r.second == s; });
                return n;
            };
            const int hours = 30;
            for (int k = 0; k < hours; ++k) {
                // a lista a 9:57:51-es fix pontig legfeljebb három perccel rövidebb vagy hosszabb: ehhez legfeljebb két csere kellhet
                const qint64 goal = (13 * 60 + 51) * 1000 + (qint64(rnd() % 360000) - 180000);
                QVector<int> list;
                qint64 t = 0;
                for (int n = 0; t + 90000 < goal && n < songs.size(); ++n) {
                    list << songs[n];
                    t += lengths.value(songs[n]) + lengths.value(jingles[n % 6]);
                }
                prepare(list);
                auto rows = window.autoSwapForTest(ad).first;
                const int first = missing(list, rows, {});
                QSet<int> deleted;                       // a műsorvezető töröl egy még nem szóló dalt
                for (int i = 2; i < rows.size(); ++i)
                    if (list.contains(rows[i].second)) {
                        deleted << rows[i].second;
                        window.removeRowsForTest({rows[i].first});
                        break;
                    }
                const int second = missing(list, window.autoSwapForTest(ad).first, deleted);
                if (first > 2 || second > 2) {
                    ++bad;
                    printf("HIBA %d. óra: %d, törlés után %d ütemezett dal cserélődött le (legfeljebb 2 lehet)\n", k + 1, first, second);
                }
            }
            // túllógás, majd törlés: a kivett dalok jöjjenek vissza
            prepare(fixedSongs);
            auto rows = window.autoSwapForTest(ad).first;
            const int removed = missing(fixedSongs, rows, {});
            QSet<int> deleted;
            for (int i = 2; i < rows.size() && deleted.size() < removed; ++i)
                if (fixedSongs.contains(rows[i].second)) {
                    deleted << rows[i].second;
                    window.removeRowsForTest({rows[i].first});
                }
            const auto [after, diff] = window.autoSwapForTest(ad);
            const int still = missing(fixedSongs, after, deleted);
            if (removed < 1 || still != 0 || std::llabs(diff) > 20000) {
                ++bad;
                printf("HIBA visszavétel: kivett %d, törlés után még hiányzik %d, eltérés %lld mp\n", removed, still, (long long)(diff / 1000));
            }
            printf("automatikus csere korlátja: %d óra és a visszavétel, hibás: %d\n", hours, bad);
            fflush(stdout);
            QCoreApplication::exit(bad);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_DST_TEST"))
        QTimer::singleShot(600, &window, [&window] {
            window.dstTest(qEnvironmentVariable("ETER_DST_TEST"));
            QCoreApplication::exit(0);
        });
    if (qEnvironmentVariableIsSet("ETER_AHEAD_TEST")) {
        // Fejlesztéshez: az „Előre N óra” automatikus generálás az idő múlásával. Kézi generálás az aktuális és a
        // következő órára (mint a párbeszédből), majd az óra 65 percenként előreugrik; minden lépés után a playlist
        // óránkénti elemszáma. ETER_AHEAD_CLEAR: az első ugrás előtt a lista ürítése (a generált órák bent maradnak).
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        for (int i = 0; i < 80; ++i) {
            Item it;
            it.categoryId = music;
            it.path = qEnvironmentVariable("ETER_AHEAD_TEST") + QStringLiteral("/a.mp3");
            it.title = QStringLiteral("Szám %1").arg(i);
            it.artist = QStringLiteral("Előadó %1").arg(i);
            it.durationMs = 180000;
            db.addItem(it);
        }
        const int clock = db.addClock(QStringLiteral("Óra"), "#f5a524");
        ClockSlot cs;
        cs.clockId = clock;
        cs.type = "fill";
        cs.categoryId = music;
        db.addSlot(cs);
        for (int d = 0; d < 7; ++d)
            for (int h = 0; h < 24; ++h) db.setGrid(d, h, clock);
        db.setSetting("generate_ahead_hours", qEnvironmentVariable("ETER_AHEAD_HOURS", "2"));
        db.setSetting("artist_separation_min", "0");
        db.setSetting("title_separation_min", "0");
        db.notifyItemsChanged();
        auto hist = [&db] {
            QMap<int, int> m;
            for (const Entry &e : db.pendingEntries()) ++m[e.playlistKey % 100];
            QStringList out;
            for (auto it = m.cbegin(); it != m.cend(); ++it) out << QStringLiteral("%1h:%2").arg(it.key()).arg(it.value());
            return QStringLiteral("%1 · %2").arg(eter::now().toString("HH:mm"), out.join(QLatin1Char(' ')));
        };
        auto *step = new int(0);
        QTimer::singleShot(600, &window, [&window, &db, hist] {
            Scheduler sch(&db);
            const QDateTime now = eter::now();
            sch.generateHours({now, now.addSecs(3600)}, now, true);
            window.reloadPlaylistForTest();
            std::printf("kézi generálás: %s\n", qPrintable(hist()));
            std::fflush(stdout);
        });
        auto *t = new QTimer(&window);
        QObject::connect(t, &QTimer::timeout, &window, [&window, &db, hist, step, t] {
            if (*step == 0 && qEnvironmentVariableIsSet("ETER_AHEAD_CLEAR")) window.clearListForTest();
            if (*step == 0 && qEnvironmentVariableIsSet("ETER_AHEAD_PLAY")) {
                // Mintha a lejátszás az óra elé szaladt volna (Asszisztált mód): minden eddigi elem lejátszva.
                for (const Entry &e : db.pendingEntries()) db.setEntryStatus(e.id, "played");
                window.reloadPlaylistForTest();
            }
            if (*step > 0) std::printf("ugrás %d után: %s\n", *step, qPrintable(hist()));
            std::fflush(stdout);
            if (++*step > 4) {
                t->stop();
                QApplication::exit(0);
                return;
            }
            // Ürítés után előbb csak 2 perc telik el (a következő percenkénti ellenőrzés), utána órányi ugrások.
            const int jumpMin = (*step == 1 && (qEnvironmentVariableIsSet("ETER_AHEAD_CLEAR") || qEnvironmentVariableIsSet("ETER_AHEAD_PLAY"))) ? 2 : 65;
            eter::setClockOffsetMs(eter::now().msecsTo(QDateTime::currentDateTime()) * -1 + jumpMin * 60000);
        });
        t->start(1500);
    }
    if (qEnvironmentVariableIsSet("ETER_AUTOSTART_TEST")) {
        // Fejlesztéshez: indítás a rendszerrel be, a bejegyzés tartalma, majd ki.
        QString err;
        const bool ok = autostart::setEnabled(true, &err);
        std::printf("be: %s, enabled=%d, cél=%s\n", ok ? "ok" : qPrintable(err), autostart::enabled(), qPrintable(autostart::target()));
        const bool off = autostart::setEnabled(false, &err);
        std::printf("ki: %s, enabled=%d\n", off ? "ok" : qPrintable(err), autostart::enabled());
        return 0;
    }
    if (qEnvironmentVariableIsSet("ETER_EXTED_TEST")) {
        // Fejlesztéshez: külső szerkesztő (ETER_EXTED_PROG, ETER_EXTED_ARGS) egy elem fájljára; a bezárás után a hossz.
        const QString f = qEnvironmentVariable("ETER_EXTED_TEST");
        QSettings().setValue("tools/externalEditor", qEnvironmentVariable("ETER_EXTED_PROG"));
        QSettings().setValue("tools/externalEditorArgs", qEnvironmentVariable("ETER_EXTED_ARGS", QStringLiteral("%f")));
        const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        eter::Decoder dec;
        Item it;
        it.categoryId = cat;
        it.path = QFileInfo(f).absoluteFilePath();
        it.title = QFileInfo(f).completeBaseName();
        if (dec.open(f.toStdString())) it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
        const int id = db.addItem(it);
        std::printf("előtte: %lld ms\n", static_cast<long long>(it.durationMs));
        QString err;
        const bool ok = exted::open(&db, id, &window, [&db, id](const QString &changed) {
            std::printf("bezárva: %s, utána: %lld ms\n", changed.isEmpty() ? "nem változott" : qPrintable(changed),
                        static_cast<long long>(db.item(id).durationMs));
            std::fflush(stdout);
            QApplication::quit();
        }, &err);
        if (!ok) std::printf("hiba: %s\n", qPrintable(err));
    }
    if (qEnvironmentVariableIsSet("ETER_SLOT_TEST")) {
        // Fejlesztéshez (0.117.0): órasémák sorai – kijelölés, másolás, beillesztés másik sémába, kettőzés, törlés; a
        // „Kihagyható” beállítás útja a generált sorokig; az Auto igazítás követi az üzemmódot. Fájlok: néhány zene.
        const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        for (const QString &f : parser.positionalArguments()) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = cat;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QFileInfo(f).completeBaseName();
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            db.addItem(it);
        }
        db.notifyItemsChanged();
        const QString dir = qEnvironmentVariable("ETER_SLOT_TEST");
        const int a = db.addClock(QStringLiteral("Első"), "#5cb0ff"), b = db.addClock(QStringLiteral("Második"), "#f5a524");
        for (int k = 0; k < 3; ++k) {
            ClockSlot s;
            s.clockId = a;
            s.categoryId = cat;
            s.count = k + 1;
            s.trans.drop = k;
            if (k == 2) s.weights = {{cat, 100}};
            db.addSlot(s);
        }
        ClockSlot note;
        note.clockId = b;
        note.type = QStringLiteral("note");
        note.note = QStringLiteral("jegyzet");
        db.addSlot(note);
        window.schedulerPage()->refreshAll();
        QTimer::singleShot(1500, &window, [&window, &db, a, b, dir] {
            auto *page = window.schedulerPage();
            auto *t = page->findChild<QTableWidget *>("slotTable");
            auto list = [&db](int clock) {
                QStringList l;
                for (const ClockSlot &s : db.clockSlots(clock))
                    l << QStringLiteral("%1×%2/%3%4").arg(s.type).arg(s.count).arg(s.trans.drop).arg(s.weights.isEmpty() ? "" : "w");
                return l.join(QStringLiteral(", "));
            };
            auto shortcut = [t](const QKeySequence &k) {
                for (QShortcut *s : t->findChildren<QShortcut *>())
                    if (s->key() == k) emit s->activated();
            };
            auto pick = [page](int clock) {
                for (QComboBox *c : page->findChildren<QComboBox *>())
                    if (const int i = c->findText(clock == 1 ? QStringLiteral("Első") : QStringLiteral("Második")); i >= 0) {
                        c->setCurrentIndex(i);
                        emit c->activated(i);
                    }
            };
            pick(1);
            std::printf("kiindulás: %s\n", qPrintable(list(a)));
            t->selectRow(1);
            t->selectionModel()->select(t->model()->index(2, 0), QItemSelectionModel::Select | QItemSelectionModel::Rows);
            shortcut(QKeySequence(Qt::CTRL | Qt::Key_D));
            std::printf("kettőzve (2–3.): %s\n", qPrintable(list(a)));
            t->selectRow(0);
            t->selectionModel()->select(t->model()->index(1, 0), QItemSelectionModel::Select | QItemSelectionModel::Rows);
            shortcut(QKeySequence::Copy);
            pick(2);
            shortcut(QKeySequence::Paste);
            std::printf("beillesztve a másodikba: %s\n", qPrintable(list(b)));
            pick(1);
            t->selectRow(0);
            shortcut(QKeySequence::Delete);
            std::printf("törölve az első: %s\n", qPrintable(list(a)));
            window.showPage(1);
            page->window()->resize(1700, 950);
            for (int k = 0; k < 20; ++k) QApplication::processEvents();
            page->window()->grab().save(dir + "/slots.png");
            for (int follow : {1, 0}) {
                db.setSetting("fix_auto_follow", QString::number(follow));
                for (int k : {0, 1, 2, 1}) {
                    window.setModeKind(k);
                    std::printf("követi=%d mód=%s → igazítás=%d\n", follow, qPrintable(MainWindow::modeName(k)), window.fixAutoEnabled());
                }
            }
            db.setSetting("fix_auto_follow", "1");
            window.setModeKind(2);
            window.setFixAutoEnabled(false, "teszt");
            std::printf("kézi KI automatában: %d", window.fixAutoEnabled());
            window.setModeKind(1);
            window.setModeKind(2);
            std::printf(", módváltás után: %d\n", window.fixAutoEnabled());
            const QDate d = QDate::currentDate().addDays(1);
            for (int h = 0; h < 24; ++h) for (int w = 0; w < 7; ++w) db.setGrid(w, h, a);
            Scheduler s(&db);
            s.generate(QDateTime(d, QTime(3, 0)), 1, true);
            QStringList out;
            for (const Entry &e : db.pendingEntries()) out << QStringLiteral("%1[%2]").arg(e.item.title, e.trans.toString());
            std::printf("generálva: %s\n", qPrintable(out.join(", ")));
            ClockTrans x;
            x.fixedMode = "soft"; x.softEarlyMin = 3; x.drop = 1; x.filler = true;
            const ClockTrans y = ClockTrans::fromString(x.toString());
            ClockTrans z;
            z.fixedMode = "soft"; z.drop = 2;
            const ClockTrans v = ClockTrans::fromString(z.toString());
            std::printf("%s → %d/%d drop=%d filler=%d; %s → %d/%d drop=%d\n", qPrintable(x.toString()), y.softWindowMin, y.softEarlyMin, y.drop, y.filler,
                        qPrintable(z.toString()), v.softWindowMin, v.softEarlyMin, v.drop);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_SYS123_TEST")) {   // fejlesztéshez (0.123.0): munkaterek, vészhelyzet, Rendszer oldal, színek
        const QString dir = qEnvironmentVariable("ETER_SYS123_TEST");
        db.setSetting("station_name", QStringLiteral("RÁDIÓ 1"));
        QTimer::singleShot(1200, &window, [&window, &db, files = parser.positionalArguments()] {
            const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff"), ad = db.addCategory(QStringLiteral("Reklám"), "ad", "#ff8fc7");
            QVector<int> ids;
            int k = 0;
            for (const QString &f : files) {
                Item it;
                it.categoryId = ++k == 3 ? ad : cat;
                it.path = f;
                it.title = QStringLiteral("Dal %1").arg(k);
                it.artist = QStringLiteral("Előadó %1").arg(k);
                it.durationMs = 180000;
                ids << db.addItem(it);
            }
            db.notifyItemsChanged();
            window.applyStationStyle();
            window.appendItems(ids);
            window.next();
        });
        QTimer::singleShot(4000, &window, [&window, dir] {
            window.sys123Test(dir);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_XFER125_TEST")) {   // fejlesztéshez (0.125.0): törlés, csomag, küldés, monitor
        QTimer::singleShot(2500, &window, [&window, files = parser.positionalArguments()] {
            window.xfer125Test(qEnvironmentVariable("ETER_XFER125_TEST"), files);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_PROD124_TEST")) {   // fejlesztéshez (0.124.0): Produkció, Reklámszerkesztő, felvevő, elemenkénti hangerő
        QTimer::singleShot(2500, &window, [&window, files = parser.positionalArguments()] {
            window.prod124Test(qEnvironmentVariable("ETER_PROD124_TEST"), files);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_SYS122_TEST")) {
        // Fejlesztéshez (0.122.0): stream újrapróbálás és értesítés webhookkal, külön előhallgatás-feldolgozás, frissítési jelentés.
        const QString dir = qEnvironmentVariable("ETER_SYS122_TEST");
        const QStringList files = parser.positionalArguments();
        QTimer::singleShot(1500, &window, [&window, dir, files] {
            window.sys122Test(dir, files);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_LOG121_TEST")) {
        // Fejlesztéshez (0.121.0): óra másolása/beillesztése/törlése, múltbeli nap, ismétlődések, HARD ki, léptetés, csere,
        // igazítás visszavonása, ismételhető javaslat, érvényesség, jingle-halmozódás, hiányzó reklám.
        const QString dir = qEnvironmentVariable("ETER_LOG121_TEST");
        const QStringList files = parser.positionalArguments();
        QTimer::singleShot(1500, &window, [&window, &db, dir, files] {
            window.log121Test(dir, files);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_LIB120_TEST")) {
        // Fejlesztéshez (0.120.0): NexGen-kategóriák, önálló másolat, hangcsere, megjegyzés, befejezés, rotáció, módosítás
        // ideje, ürítés, „Mentés és új elem”. Fájlok: legalább három.
        const QString dir = qEnvironmentVariable("ETER_LIB120_TEST");
        const QStringList files = parser.positionalArguments();
        QTimer::singleShot(1500, &window, [&window, &db, dir, files] {
            auto wait = [](int ms) {
                QEventLoop l;
                QTimer::singleShot(ms, &l, &QEventLoop::quit);
                l.exec();
            };
            std::printf("új kategória: %d, másodszor: %d\n", db.addNexgenCategories(), db.addNexgenCategories());
            int songs = 0, temp = 0;
            for (const Category &c : db.categories()) {
                if (c.name == QLatin1String("Songs")) songs = c.id;
                if (c.name == QLatin1String("Temp")) temp = c.id;
            }
            auto dur = [](const QString &f) {
                eter::Decoder d;
                return d.open(f.toStdString()) ? qint64(d.durationFrames() * 1000 / eter::kRate) : 0;
            };
            Item it;
            it.categoryId = songs;
            it.path = files.value(0);
            it.title = QStringLiteral("Eredeti");
            it.artist = QStringLiteral("Előadó");
            it.durationMs = dur(it.path);
            const int id = db.addItem(it);
            db.setItemMarkers(id, 500, 3000, 0);
            db.setItemNotes(id, QStringLiteral("csak este"), 2, 24);
            db.notifyItemsChanged();
            auto show = [&](const char *what, int i) {
                const Item x = db.item(i);
                std::printf("%s: #%d %s [%s] %s %lld ms cue=%lld intro=%lld megj=„%s” bef=%d rot=%d mód=%s\n", what, i, qPrintable(x.title), qPrintable(x.categoryName),
                            qPrintable(QFileInfo(x.path).fileName()), (long long)x.durationMs, (long long)x.cueInMs, (long long)x.introMs, qPrintable(x.comment),
                            x.ending, x.restHours, x.modifiedAt > 0 ? "van" : "nincs");
                std::fflush(stdout);
            };
            show("felvéve", id);
            const QVector<int> copies = window.library()->copyItems({id}, temp);
            for (int c : copies) show("másolat", c);
            std::printf("hangcsere: %d; foglalt fájllal: %d\n", window.library()->replaceAudio(id, files.value(1)), window.library()->replaceAudio(id, db.item(copies.value(0)).path));
            show("csere után", id);
            ItemEditorDialog *ed = window.openItemEditor(id);
            ed->resize(1000, 700);
            wait(1200);
            ed->grab().save(dir + "/szerk1.png");
            if (auto *t = ed->findChild<QTabWidget *>()) {
                t->setCurrentIndex(1); wait(150); ed->grab().save(dir + "/szerk2.png");
                t->setCurrentIndex(2); wait(150); ed->grab().save(dir + "/szerk3.png");
            }
            ed->clearFields();
            std::printf("ürítés után mentés: %d\n", ed->save());
            show("ürítve", id);
            ed->addAnother({files.value(2), files.value(3)});
            wait(800);
            ItemEditorDialog *e2 = nullptr;
            for (int k = 0; k < 3; ++k) {
                e2 = nullptr;
                for (ItemEditorDialog *d : window.findChildren<ItemEditorDialog *>()) if (d->isVisible()) e2 = d;
                std::printf("nyitott szerkesztő: %s\n", e2 ? qPrintable(db.item(e2->itemId()).title) : "nincs");
                std::fflush(stdout);
                if (!e2) break;
                e2->close();
                QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);   // a beágyazott hurok nem törölné
                wait(700);
            }
            // Befejezés és rotáció az automatikában.
            {
                eter::SmartMixSettings sm;
                eter::MixProfile p;
                (void)p;
                std::printf("befejezés átadva: %d %d\n", eter::withEnding(sm, 1).ending, eter::withEnding(sm, 2).ending);
            }
            for (int c : copies) QFile::remove(db.item(c).path);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_UI119_TEST")) {
        // Fejlesztéshez (0.119.0): vége-figyelmeztetés, folyamatsáv színei, tényleges idők, cartwall feltöltése és a
        // hiányzó fájl jelzése, NexGen elrendezés, teljes képernyő, állomás kiemelőszíne, dátumok, listabetűk.
        const QString dir = qEnvironmentVariable("ETER_UI119_TEST");
        const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff"), jin = db.addCategory(QStringLiteral("Jingle"), "jingle", "#f5a524");
        QVector<int> ids, jids;
        int k = 0;
        for (const QString &f : parser.positionalArguments()) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = k < 3 ? cat : jin;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QStringLiteral("%1 %2").arg(k < 3 ? "Szám" : "Jingle").arg(QChar('Z' - k));
            it.artist = QStringLiteral("Előadó");
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            (k < 3 ? ids : jids) << db.addItem(it);
            ++k;
        }
        db.notifyItemsChanged();
        window.appendItems(ids);
        QTimer::singleShot(2000, &window, [&window, &db, dir, jin, cat, jids, ids] {
            auto wait = [](int ms) {
                QEventLoop l;
                QTimer::singleShot(ms, &l, &QEventLoop::quit);
                l.exec();
            };
            auto shot = [&](const char *n) { window.grab().save(dir + QLatin1Char('/') + QLatin1String(n)); };
            window.resize(1700, 950);
            CartwallPanel *cw = window.cartwall();
            auto carts = [&](const char *what) { std::printf("%s: %s\n", what, qPrintable(cw->debugState())); std::fflush(stdout); };
            const int wall = cw->currentWall();
            cw->fillFromCategory(wall, jin, "title", true);
            carts("feltöltve");
            QFile::rename(db.item(jids.first()).path, db.item(jids.first()).path + ".elvitt");
            db.setItemExtraCategories(ids.first(), {jin});
            db.notifyItemsChanged();
            wait(500);
            carts("követi");
            int missing = 0;
            for (CartButton *b : cw->findChildren<CartButton *>()) missing += b->missing();
            std::printf("hiányzó fájlú gomb: %d\n", missing);
            cw->fillFromCategory(wall, jin, "new", false);
            carts("legújabb elöl");
            cw->sortWall(wall, true);
            carts("kategória szerint");
            wait(300);
            cw->window()->raise();
            for (QDockWidget *d : window.findChildren<QDockWidget *>()) if (d->isAncestorOf(cw)) d->raise();
            QSettings().setValue("ui/playlistLength", "both");
            window.applyLengthMode();
            QSettings().setValue("clock/bg", "#12304a");
            QSettings().setValue("ui/progress/played", "#c07cff");
            QSettings().setValue("ui/endWarn/period", 0);
            db.setSetting("station_name", "WMRN");
            db.setSetting("station_accent", "#2fb7a8");
            theme::reapply();
            window.applyClockStyle();
            window.setModeKind(0);
            window.next();
            wait(1500);
            shot("alap.png");
            cw->grab().save(dir + "/cart.png");
            window.applyNexGenLayout();
            wait(600);
            shot("nexgen.png");
            window.setFullScreen(true);
            wait(300);
            std::printf("teljes képernyő: %d, mentve: %d\n", window.isFullScreen(), QSettings().value("ui/fullscreen").toBool());
            window.setFullScreen(false);
            wait(300);
            std::printf("vissza: %d\n", window.isFullScreen());
            while (window.onAirLeftMs() > 6000) wait(200);
            shot("vege.png");
            window.setPresenterMode(true);
            wait(400);
            shot("vege-presenter.png");
            window.setPresenterMode(false);
            window.next();
            wait(5000);
            for (const char *f : {"lang", "us", "uslong", "iso", "os"}) {
                QSettings().setValue("ui/dateFormat", f);
                const QDateTime t(QDate(2026, 12, 22), QTime(9, 5, 7));
                std::printf("%s: %s | %s | %s\n", f, qPrintable(datetext::dateTime(t, true)), qPrintable(datetext::shortDateTime(t)), qPrintable(MainWindow::formatDateLong(t.date())));
            }
            QSettings().setValue("ui/libraryFontPx", 18);
            QSettings().setValue("ui/cartFontPx", 20);
            window.applyListFonts();
            for (QDockWidget *d : window.findChildren<QDockWidget *>()) if (d->isAncestorOf(window.library())) d->raise();
            wait(300);
            for (QTableWidget *t : window.findChildren<QTableWidget *>())
                for (int r = 0; r < t->rowCount(); ++r)
                    if (t->item(r, 0) && t->item(r, 0)->toolTip().contains(TR("Tényleges kezdés: %1").left(10)))
                        std::printf("buborék: %s\n", qPrintable(t->item(r, 0)->toolTip().section('\n', 1)));
            shot("betuk.png");
            QFile::rename(db.item(jids.first()).path + ".elvitt", db.item(jids.first()).path);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_UIFIX_TEST")) {
        // Fejlesztéshez (0.118.0): intró-kiemelés az intró után, borító és betűk nagy panelen, a fejléc menügombja, a
        // hangtár oszlopai újraindítás után. ETER_UIFIX_PHOTO: előadói kép. Másodszorra futtatva csak az oszlopokat írja ki.
        const QString dir = qEnvironmentVariable("ETER_UIFIX_TEST");
        auto cols = [&window](const char *what) {
            auto *v = window.library()->findChild<QTableView *>("libraryView");
            if (!v) for (QTableView *t : window.library()->findChildren<QTableView *>()) if (t->horizontalHeader()->property("eterColumns") == QStringLiteral("library")) v = t;
            auto *h = v->horizontalHeader();
            QStringList w;
            for (int k = 0; k < h->count(); ++k) w << QStringLiteral("%1:%2").arg(h->logicalIndex(k)).arg(h->sectionSize(h->logicalIndex(k)));
            std::printf("%s: %s | rendezés %d %d | látható szélesség %d\n", what, qPrintable(w.join(' ')), h->sortIndicatorSection(), int(h->sortIndicatorOrder()), v->viewport()->width());
            std::fflush(stdout);
            return h;
        };
        const bool second = db.itemCount() > 0;
        if (!second) {
            const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
            QVector<int> ids;
            for (const QString &f : parser.positionalArguments()) {
                eter::Decoder dec;
                if (!dec.open(f.toStdString())) continue;
                Item it;
                it.categoryId = cat;
                it.path = QFileInfo(f).absoluteFilePath();
                it.title = QStringLiteral("Insomnia (Radio Edit)");
                it.artist = QStringLiteral("Faithless");
                it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
                it.introMs = 5000;
                ids << db.addItem(it);
                db.setItemIntro(ids.last(), 5000);
            }
            db.notifyItemsChanged();
            if (ArtistInfoService *info = ArtistInfoService::instance(); info && qEnvironmentVariableIsSet("ETER_UIFIX_PHOTO")) {
                db.setSetting("adb_enabled", "1");
                info->reload();
                QDir().mkpath(info->imageDir());
                QFile::copy(qEnvironmentVariable("ETER_UIFIX_PHOTO"), info->imageDir() + QStringLiteral("/teszt.jpg"));
                db.setOnlineMeta(ArtistInfoService::keyFor(info->primaryName(QStringLiteral("Faithless"))), true,
                                 QStringLiteral("{\"id\":\"teszt\",\"name\":\"Faithless\",\"country\":\"London, United Kingdom\",\"genre\":\"Electronic\",\"formed\":1995}"));
            }
            window.appendItems(ids);
        }
        QTimer::singleShot(2000, &window, [&window, cols, dir, second] {
            auto wait = [](int ms) {
                QEventLoop l;
                QTimer::singleShot(ms, &l, &QEventLoop::quit);
                l.exec();
            };
            window.resize(1700, 950);
            wait(300);
            auto *h = cols(second ? "újraindítva" : "alap");
            if (second) return QApplication::exit(0);
            h->resizeSection(0, h->sectionSize(0) + 180);
            h->moveSection(h->visualIndex(6), 2);
            h->setSortIndicator(3, Qt::DescendingOrder);
            wait(600);
            cols("beállítva");
            window.next();
            wait(2500);
            window.grab().save(dir + "/intro-kozben.png");
            wait(4500);
            window.grab().save(dir + "/intro-utan.png");
            QDockWidget *ctl = nullptr, *player = nullptr, *mixer = nullptr;
            for (QDockWidget *d : window.findChildren<QDockWidget *>()) {
                if (d->windowTitle() == TR("Adásvezérlés")) ctl = d;
                if (d->windowTitle() == TR("Lejátszó")) player = d;
                if (d->windowTitle() == TR("Keverő")) mixer = d;
            }
            for (PlayerWidget *p : window.findChildren<PlayerWidget *>())
                std::printf("lejátszó legkisebb magassága nagy betűkkel: %d (most %d)\n", p->minimumSizeHint().height(), p->height());
            if (ctl) ctl->hide();
            if (mixer) mixer->hide();
            if (player) window.resizeDocks({player}, {480}, Qt::Vertical);
            wait(500);
            window.grab().save(dir + "/nagy.png");
            if (player) window.resizeDocks({player}, {150}, Qt::Vertical);
            wait(500);
            window.grab().save(dir + "/kicsi.png");
            QSettings().setValue("ui/modeGuard", "playing");
            window.requestModeKind(window.modeKind() == 0 ? 2 : 0, "teszt");
            wait(200);
            window.grab().copy(0, 0, 1700, 80).save(dir + "/biztos.png");
            wait(5200);
            window.setCleanUi(false, false);
            for (int w : {1920, 1300}) {
                window.resize(w, 900);
                wait(500);
                window.grab().copy(0, 0, w, 80).save(dir + QStringLiteral("/klasszikus%1.png").arg(w));
            }
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_MODE_TEST")) {
        // Fejlesztéshez (0.116.0): a három üzemmód és a módváltás védelme. Fájlok: egy hosszú (ez szól), utána bármi.
        const QString dir = qEnvironmentVariable("ETER_MODE_TEST");
        const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        QVector<int> ids;
        for (const QString &f : parser.positionalArguments()) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = cat;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QFileInfo(f).completeBaseName();
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        window.appendItems(ids);
        window.setModeKind(2);
        window.resize(qEnvironmentVariableIsSet("ETER_MODE_W") ? qEnvironmentVariableIntValue("ETER_MODE_W") : 1920, 1000);
        auto wait = [](int ms) { QElapsedTimer t; t.start(); while (t.elapsed() < ms) QApplication::processEvents(QEventLoop::AllEvents, 10); };
        auto buttons = [&window] {
            QStringList l;
            for (QToolButton *b : window.findChildren<QToolButton *>())
                if (b->parentWidget() && b->parentWidget()->objectName() == QLatin1String("modeSwitch") && b->isVisible())
                    l << (b->isChecked() ? QStringLiteral("[%1]") : QStringLiteral("%1")).arg(b->text());
            return l.join(QStringLiteral(" "));
        };
        auto step = [&](const char *what, int kind) {
            QString why;
            const bool asks = window.modeGuardAsks(&why);
            const bool ok = window.requestModeKind(kind, QStringLiteral("teszt"));
            std::printf("%-46s kérdez=%d (%s) → váltott=%d, mód=%s | %s\n", what, asks, qPrintable(why), ok,
                        qPrintable(MainWindow::modeName(window.modeKind())), qPrintable(buttons()));
            std::fflush(stdout);
        };
        QTimer::singleShot(1500, &window, [&window, &db, step, wait, dir] {
            step("áll: Automata → Manuális", 0);
            step("áll: Manuális → Live Assist", 1);
            step("áll: Live Assist → Automata", 2);
            window.next();
            wait(2500);
            step("szól, ráér: Automata → Live Assist", 1);
            step("vissza: Automata", 2);
            QSettings().setValue("ui/modeGuard", "playing");
            step("„mindig”, 1. nyomás: Manuális", 0);
            step("azonnal újra (dupla kattintás)", 0);
            window.grab().save(dir + "/mode-armed.png");
            wait(900);
            step("0,9 mp múlva újra", 0);
            step("1. nyomás: Automata", 2);
            wait(5400);
            step("lejárt után újra 1. nyomás", 2);
            wait(900);
            step("másik gomb (Live Assist) közben", 1);
            wait(900);
            step("Live Assist megerősítve", 1);
            QSettings().setValue("ui/modeGuard", "critical");
            window.engine();
            window.grab().save(dir + "/mode-main.png");
            window.setPresenterMode(true);
            wait(600);
            window.requestModeKind(0, QStringLiteral("teszt"));
            wait(400);
            window.grab().save(dir + "/mode-presenter.png");
            std::printf("műsorvezetői nézet után: %s\n", qPrintable(MainWindow::modeName(window.modeKind())));
            window.setPresenterMode(false);
            window.setModeKind(2);
            window.next();                              // a rövid elem: 20 mp-en belül vége
            wait(3500);
            step("rövid elem szól: Manuális", 0);
            wait(900);
            step("megerősítve", 0);
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_STATION_SHOT")) {
        // Fejlesztéshez (0.115.0): állomásazonosító, NexGen séma, alacsony gombok, dátumformátum. A megadott fájlok a
        // playlistre kerülnek; az első szól, és ETER_STATION_SHOT_MS (alap 7000) ms múlva kép a főablakról.
        db.setSetting("station_name", qEnvironmentVariable("ETER_STATION_NAME", QStringLiteral("WMRN")));
        if (qEnvironmentVariableIsSet("ETER_STATION_SCHEME")) {
            const theme::Scheme sc = theme::scheme(qEnvironmentVariable("ETER_STATION_SCHEME"));
            if (!sc.id.isEmpty()) theme::setCurrentColors(sc.colors, sc.id);
        }
        {
            const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
            QVector<int> ids;
            for (const QString &f : parser.positionalArguments()) {
                eter::Decoder dec;
                if (!dec.open(f.toStdString())) continue;
                Item it;
                it.categoryId = cat;
                it.kind = QStringLiteral("music");
                it.artist = QStringLiteral("Teszt");
                it.path = QFileInfo(f).absoluteFilePath();
                it.title = QFileInfo(f).completeBaseName();
                it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
                ids << db.addItem(it);
            }
            db.notifyItemsChanged();
            window.appendItems(ids);
            window.setModeKind(2);
        }
        window.applyStationStyle();
        window.applyClockStyle();
        window.applyControlSize();
        QTimer::singleShot(1500, &window, [&window] { window.next(); });
        const int ms = qEnvironmentVariableIsSet("ETER_STATION_SHOT_MS") ? qEnvironmentVariableIntValue("ETER_STATION_SHOT_MS") : 7000;
        QTimer::singleShot(ms, &window, [&window] {
            window.resize(1600, 900);
            QApplication::processEvents();
            window.grab().save(qEnvironmentVariable("ETER_STATION_SHOT") + "/station-main.png");
            if (qEnvironmentVariableIsSet("ETER_STATION_SETTINGS")) {
                auto *dlg = new SettingsDialog(&window);
                dlg->resize(1100, 860);
                dlg->show();
                for (const QString &page : qEnvironmentVariable("ETER_STATION_SETTINGS").split(QLatin1Char(','))) {
                    dlg->showPage(page);
                    QApplication::processEvents();
                    dlg->grab().save(qEnvironmentVariable("ETER_STATION_SHOT") + "/settings-" + QString::number(qHash(page) % 1000) + ".png");
                    std::printf("kép: %s → settings-%u.png\n", qPrintable(page), unsigned(qHash(page) % 1000));
                }
            }
            QApplication::quit();
        });
    }
    if (qEnvironmentVariableIsSet("ETER_FLOW_SHOT")) {
        // Fejlesztéshez: a megadott fájlok zeneként, véletlen tempóval (110–132) és hangnemmel; séma: 3 zene + kitöltés,
        // tempó-szabály 8 %, hangnem-szabály ETER_FLOW_KEY (alap: 1). Generálás, összegzés, képek a playlistről és az ütemezőről.
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        QRandomGenerator rng(11);
        QVector<int> ids;
        for (const QString &f : parser.positionalArguments()) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = music;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QStringLiteral("Szám %1").arg(ids.size() + 1);
            it.artist = QStringLiteral("Előadó %1").arg(ids.size() + 1);
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            it.bpm = 110 + rng.bounded(23);
            it.musicKey = 1 + rng.bounded(24);
            it.vocal = ids.size() % 6 == 5 ? 0 : 1 + rng.bounded(5);
            ids << db.addItem(it);
            if (it.vocal) db.setItemVocal({ids.last()}, it.vocal);
        }
        const int clock = db.addClock(QStringLiteral("Folyam"), "#f5a524");
        ClockSlot s;
        s.clockId = clock;
        s.type = "fill";
        s.categoryId = music;
        if (qEnvironmentVariableIsSet("ETER_FLOW_SOFTSLOT")) {      // a szlot SOFT fix pontként (a szlot-szerkesztő képéhez)
            s.type = "ads";
            s.fixedOffsetS = 1200;
            s.trans.fixedMode = QStringLiteral("soft");
            s.trans.softEarlyMin = ClockTrans::kSoftAny;
            s.trans.softWindowMin = 1;
        }
        db.addSlot(s);
        for (int d = 0; d < 7; ++d)
            for (int h = 0; h < 24; ++h) db.setGrid(d, h, clock);
        db.setSetting("artist_separation_min", "0");
        db.setSetting("title_separation_min", "60");
        db.setSetting("rule_bpm_jump_pct", "8");
        db.setSetting("rule_key", qEnvironmentVariable("ETER_FLOW_KEY", "1"));
        db.setSetting("rule_vocal_max", qEnvironmentVariable("ETER_FLOW_VOCAL", "2"));
        db.setSetting("generate_ahead_hours", "2");
        db.notifyItemsChanged();
        window.schedulerPage()->refreshAll();
        QTimer::singleShot(800, &window, [&window, &db] {
            window.schedulerPage()->generateNow();
            std::printf("generálás: %s\n", qPrintable(window.schedulerPage()->generateInfo()));
            // Egy szándékosan rossz átmenet: egy messzi tempójú és hangnemű szám a 3. helyre.
            Item odd = db.items().first();
            db.setItemFlow({odd.id}, -1, 175, -1);
            db.setItemKey({odd.id}, mkey::make(6, false));
            window.appendItems({odd.id}, 3);
            // És egy túl hosszú női sorozat (3 egymás után, a szabály 2).
            const QVector<Item> all = db.items();
            QVector<int> fem;
            for (int k = 1; k < all.size() && fem.size() < 3; ++k) fem << all[k].id;
            db.setItemVocal(fem, vocal::Female);
            window.appendItems(fem, 5);
            std::fflush(stdout);
        });
        QTimer::singleShot(2500, &window, [&window] {
            const QString dir = qEnvironmentVariable("ETER_FLOW_SHOT");
            window.grab().save(dir + "/flow-playlist.png");
        });
        QTimer::singleShot(3500, &window, [&window] {
            // Az Ütemező fülre kattintva külön ablakban nyílik meg.
            for (QToolButton *b : window.findChildren<QToolButton *>())
                if (b->text() == TR("Ütemező")) b->click();
            QWidget *page = window.schedulerPage()->window();
            std::printf("ütemező ablak: %s, külön: %s, cím: %s\n", page->isVisible() ? "látszik" : "rejtve",
                        page != &window ? "igen" : "nem", qPrintable(page->windowTitle()));
            if (qEnvironmentVariableIsSet("ETER_FLOW_SOFTSLOT"))
                for (QTableWidget *t : window.schedulerPage()->findChildren<QTableWidget *>())
                    if (t->columnCount() == 7 && t->rowCount() > 0) t->setCurrentCell(0, 1);
            QApplication::processEvents();
            page->grab().save(qEnvironmentVariable("ETER_FLOW_SHOT") + "/flow-scheduler.png");
            if (auto *c = window.schedulerPage()->findChild<QComboBox *>("slotSoftEarly"))
                std::printf("szlot soft: korábban=%s (%s), később=%s\n", qPrintable(c->currentText()), c->isVisible() ? "látszik" : "rejtve",
                            qPrintable(window.schedulerPage()->findChild<QComboBox *>("slotSoftWindow")->currentText()));
            if (auto *t = window.schedulerPage()->findChild<QAbstractButton *>("rulesToggle")) {
                QWidget *body = window.schedulerPage()->findChild<QWidget *>("rulesBody");
                std::printf("szabályok: %s\n", body && body->isVisible() ? "nyitva" : "csukva");
                t->click();
                QApplication::processEvents();
                std::printf("kattintás után: %s\n", body && body->isVisible() ? "nyitva" : "csukva");
                page->grab().save(qEnvironmentVariable("ETER_FLOW_SHOT") + "/flow-scheduler-open.png");
                if (QWidget *dlg = window.schedulerPage()->findChild<QWidget *>("rulesDialog"))
                    if (qEnvironmentVariableIsSet("ETER_RULES_H")) dlg->resize(dlg->width(), qEnvironmentVariableIntValue("ETER_RULES_H"));
                if (QWidget *dlg = window.schedulerPage()->findChild<QWidget *>("rulesDialog")) {
                    // ETER_RULES_FOCUS=<objectName>: a szabályok ablakát az adott vezérlőhöz görgeti.
                    if (qEnvironmentVariableIsSet("ETER_RULES_FOCUS"))
                        if (QWidget *w = dlg->findChild<QWidget *>(qEnvironmentVariable("ETER_RULES_FOCUS")))
                            for (QScrollArea *sa : dlg->findChildren<QScrollArea *>())
                                if (sa->widget() && sa->widget()->isAncestorOf(w)) sa->ensureWidgetVisible(w, 50, 250);
                    QApplication::processEvents();
                    dlg->grab().save(qEnvironmentVariable("ETER_FLOW_SHOT") + "/flow-rules.png");
                }
            }
            QApplication::exit(0);
        });
    }
    if (qEnvironmentVariableIsSet("ETER_ANALYZE_WATCH")) {
        // Fejlesztéshez: a háttérelemzés állapota másodpercenként; ha kész, kiírja az eredményt és kilép.
        // A megadott fájlokat (címkékkel együtt) zeneként veszi fel.
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        for (const QString &f : parser.positionalArguments()) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = music;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QFileInfo(f).completeBaseName();
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            it.musicKey = mkey::parse(QString::fromStdString(dec.keyTag()));
            it.bpm = mkey::parseBpm(QString::fromStdString(dec.bpmTag()));
            db.addItem(it);
        }
        db.notifyItemsChanged();
        auto *t = new QTimer(&window);
        QObject::connect(t, &QTimer::timeout, &window, [&window, &db] {
            LibraryAnalyzer *an = window.analyzer();
            std::printf("elemzés: %s\n", qPrintable(an->status()));
            std::fflush(stdout);
            if (an->total() > 0 && an->pending() == 0 && !an->working()) {
                for (const Item &it : db.items())
                    std::printf("  %-28s  BPM %6.1f  hangnem %-4s %-4s  (ver %d)\n", qPrintable(QFileInfo(it.path).fileName()), it.bpm,
                                qPrintable(mkey::camelot(it.musicKey)), qPrintable(mkey::traditional(it.musicKey)), it.analysisVer);
                const QString shots = qEnvironmentVariable("ETER_ANALYZE_SHOT");
                if (shots.isEmpty()) {
                    QApplication::exit(0);
                    return;
                }
                static bool once = false;
                if (once) return;
                once = true;
                db.notifyItemsChanged();
                QTimer::singleShot(800, &window, [&window, &db, shots] {
                    window.grab().save(shots + "/library.png");
                    auto *dlg = new SettingsDialog(&window);
                    dlg->resize(820, 760);
                    dlg->show();
                    dlg->showPage(TR("Elemzés"));
                    QTimer::singleShot(800, dlg, [&window, &db, dlg, shots] {
                        dlg->grab().save(shots + "/settings.png");
                        dlg->close();
                        auto *ed = new ItemEditorDialog(&db, window.engine(), db.items().first().id, &window);
                        ed->resize(1000, 640);
                        ed->show();
                        QTimer::singleShot(1500, ed, [ed, shots] {
                            ed->grab().save(shots + "/editor.png");
                            QApplication::exit(0);
                        });
                    });
                });
            }
        });
        t->start(1000);
    }
    if (qEnvironmentVariableIsSet("ETER_WATCH_STATE")) {
        // Fejlesztéshez: az állapot másodpercenként, kilépés a megadott idő után.
        auto *t = new QTimer(&window);
        QObject::connect(t, &QTimer::timeout, &window, [&window] {
            std::printf("fő: %s\n", qPrintable(window.debugState()));
            std::fflush(stdout);
        });
        t->start(1000);
        QTimer::singleShot(qEnvironmentVariableIntValue("ETER_WATCH_STATE") * 1000, [] { QApplication::exit(0); });
    }
    const QStringList files = parser.positionalArguments();
    if (!files.isEmpty() && !parser.isSet(uiTestOpt) && !parser.isSet(schedTestOpt) && !parser.isSet(mixTestOpt) && !parser.isSet(recTestOpt) && !parser.isSet(plTestOpt) && !parser.isSet(cartTestOpt) && !parser.isSet(editTestOpt) && !parser.isSet(eventTestOpt) && !parser.isSet(lookTestOpt) && !parser.isSet(nextTestOpt) && !parser.isSet(overlayTestOpt) && !parser.isSet(serveTestOpt) && !parser.isSet(countTestOpt) && !parser.isSet(clickTestOpt) && !parser.isSet(fileTestOpt) && !parser.isSet(fixTestOpt) && !parser.isSet(loggerTestOpt) && !parser.isSet(threeTestOpt) && !parser.isSet(dbTestOpt) && !parser.isSet(envTestOpt) && !parser.isSet(freshTestOpt) && !parser.isSet(fillTestOpt) && !qEnvironmentVariableIsSet("ETER_ANALYZE_WATCH") && !qEnvironmentVariableIsSet("ETER_FLOW_SHOT") && !qEnvironmentVariableIsSet("ETER_SMARTMIX_TEST") && !qEnvironmentVariableIsSet("ETER_MIXER_TEST") && !qEnvironmentVariableIsSet("ETER_MIXDOWN_TEST") && !qEnvironmentVariableIsSet("ETER_WEB_TEST") && !qEnvironmentVariableIsSet("ETER_CART_SHOT") && !qEnvironmentVariableIsSet("ETER_CARTGRID_TEST") && !qEnvironmentVariableIsSet("ETER_LIBTREE_TEST") && !qEnvironmentVariableIsSet("ETER_ITEMSHARE_TEST") && !qEnvironmentVariableIsSet("ETER_SHORTCUT_TEST") && !qEnvironmentVariableIsSet("ETER_STOPAFTER_TEST") && !qEnvironmentVariableIsSet("ETER_OUTRO_TEST") && !qEnvironmentVariableIsSet("ETER_ADS_SECTOR") && !qEnvironmentVariableIsSet("ETER_ADS_CLOCKSLOT") && !qEnvironmentVariableIsSet("ETER_ADS_EMPTY") && !qEnvironmentVariableIsSet("ETER_CUEOUT_EDITOR") && !qEnvironmentVariableIsSet("ETER_ARTISTW_TEST") && !qEnvironmentVariableIsSet("ETER_DAYEDIT_TEST") && !qEnvironmentVariableIsSet("ETER_SUBCAT_TEST") && !qEnvironmentVariableIsSet("ETER_CATPATH_TEST") && !qEnvironmentVariableIsSet("ETER_WATCH_TEST") && !qEnvironmentVariableIsSet("ETER_LINE_TEST") && !qEnvironmentVariableIsSet("ETER_ADS_TEST") && !qEnvironmentVariableIsSet("ETER_PLAYMAP_TEST") && !qEnvironmentVariableIsSet("ETER_LOADTO_TEST") && !qEnvironmentVariableIsSet("ETER_MIXIN_TEST") && !qEnvironmentVariableIsSet("ETER_WEIGHTUI_SHOT") && !qEnvironmentVariableIsSet("ETER_WEIGHT_TEST") && !qEnvironmentVariableIsSet("ETER_NAV_TEST") && !qEnvironmentVariableIsSet("ETER_OUTPROC_TEST") && !qEnvironmentVariableIsSet("ETER_REQTHROTTLE_TEST") && !qEnvironmentVariableIsSet("ETER_EDITOR_SHOT") && !qEnvironmentVariableIsSet("ETER_LOGSCHED_TEST") && !qEnvironmentVariableIsSet("ETER_CLEAN_TEST") && !qEnvironmentVariableIsSet("ETER_PRESENTER_SHOT") && !qEnvironmentVariableIsSet("ETER_LIBLOG_SHOT") && !qEnvironmentVariableIsSet("ETER_UI32_SHOT") && !qEnvironmentVariableIsSet("ETER_V033_SHOT") && !qEnvironmentVariableIsSet("ETER_THEME_SHOT") && !qEnvironmentVariableIsSet("ETER_SQL_TEST") && !qEnvironmentVariableIsSet("ETER_ADB_TEST") && !qEnvironmentVariableIsSet("ETER_INFO_TEST") && !qEnvironmentVariableIsSet("ETER_MIXPV_SHOT") && !qEnvironmentVariableIsSet("ETER_MIDI_TEST") && !qEnvironmentVariableIsSet("ETER_ELOG_TEST") && !qEnvironmentVariableIsSet("ETER_TPL_TEST") && !qEnvironmentVariableIsSet("ETER_STREAM_TEST") && !qEnvironmentVariableIsSet("ETER_ENC_TEST") && !qEnvironmentVariableIsSet("ETER_STREAMDLG_SHOT")) window.library()->importPaths(files);

    if (parser.isSet(importTestOpt)) {
        // Az importáló ablak teljes útja: mappa, kategóriaválasztás, beolvasás.
        if (db.categories().isEmpty()) db.addCategory(QStringLiteral("Importált"), "music", "#45d483");
        window.library()->importPaths({parser.value(importTestOpt)}, [&db](const QVector<int> &ids) {
            std::printf("visszaadott elemek: %d\n", int(ids.size()));
            for (const Item &it : db.items())
                std::printf("  %-28s | %-14s | %-10s | %lld ms\n", qPrintable(it.title), qPrintable(it.artist),
                            qPrintable(it.categoryName), static_cast<long long>(it.durationMs));
            QTimer::singleShot(200, [] { QApplication::exit(0); });
        });
        QTimer::singleShot(500, &window, [] {
            for (QWidget *w : QApplication::topLevelWidgets()) {
                auto *dlg = qobject_cast<ImportDialog *>(w);
                if (!dlg) continue;
                QPushButton *go = nullptr;
                for (QPushButton *b : dlg->findChildren<QPushButton *>())
                    if (b->text() == QStringLiteral("Importálás")) go = b;
                std::printf("ablak: %s | gomb kategória nélkül: %s\n", qPrintable(dlg->findChild<QLabel *>()->text()),
                            go && go->isEnabled() ? "engedélyezve (HIBA)" : "tiltva");
                auto *combo = dlg->findChild<QComboBox *>();
                combo->setCurrentIndex(1);
                if (go) go->click();
            }
        });
    }
    if (qEnvironmentVariableIsSet("ETER_SCHEDPERF")) {
        // Mérés: ETER_SCHEDPERF=N elemű (kitalált) zenei hangtár, 15 helyes óraséma minden órára, majd a következő
        // ETER_SCHEDPERF_HOURS (alap: 2) óra generálása, a futási idővel. Utána kilép.
        const int n = qEnvironmentVariableIntValue("ETER_SCHEDPERF");
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int jingle = db.addCategory(QStringLiteral("Jingle"), "jingle", "#b99cff");
        QElapsedTimer et;
        et.start();
        db.beginBatch();
        auto *rng = QRandomGenerator::global();
        const qint64 nowS = QDateTime::currentSecsSinceEpoch();
        for (int i = 0; i < n; ++i) {
            Item it;
            const bool isJingle = i % 200 == 0;
            it.categoryId = isJingle ? jingle : music;
            it.path = QStringLiteral("/tmp/perf/%1.mp3").arg(i);
            it.title = QStringLiteral("Szám %1").arg(i);
            it.artist = QStringLiteral("Előadó %1").arg(i % std::max(1, n / 8));
            it.durationMs = isJingle ? 8000 : 170000 + rng->bounded(130000);
            const int id = db.addItem(it);
            if (i % 2 == 0) {
                DbQuery q;
                q.prepare("UPDATE items SET last_played_at = ? WHERE id = ?");
                q.addBindValue(nowS - rng->bounded(14 * 86400));
                q.addBindValue(id);
                q.exec();
            }
        }
        db.endBatch();
        db.notifyItemsChanged();
        const int clock = db.addClock(QStringLiteral("Mérés"), "#f5a524");
        for (int k = 0; k < 15; ++k) {
            ClockSlot s;
            s.clockId = clock;
            s.type = "category";
            s.categoryId = k % 4 == 0 ? jingle : music;
            db.addSlot(s);
        }
        for (int d = 0; d < 7; ++d)
            for (int h = 0; h < 24; ++h) db.setGrid(d, h, clock);
        std::printf("hangtár: %d elem (%d betöltve, írás %lld), %lld ms\n", n, int(db.items().size()), static_cast<long long>(dialect::itemWriteCount()), static_cast<long long>(et.elapsed()));
        const int hours = qEnvironmentVariableIsSet("ETER_SCHEDPERF_HOURS") ? qEnvironmentVariableIntValue("ETER_SCHEDPERF_HOURS") : 2;
        Scheduler sch(&db);
        QVector<QDateTime> list;
        const QDateTime now = QDateTime::currentDateTime();
        for (int h = 1; h <= hours; ++h) list << now.addSecs(3600 * h);
        et.restart();
        const GenerateResult r = sch.generateHours(list, now, false);
        std::printf("generálás: %d óra, %d elem, %lld ms\n", r.hours, r.entries, static_cast<long long>(et.elapsed()));
        // A percenkénti ellenőrzés, amikor minden óra kész (24 óra előre; az első hívás elkészíti a többit).
        sch.generate(now, 24, false);
        et.restart();
        const GenerateResult r2 = sch.generate(now, 24, false);
        std::printf("percenkénti ellenőrzés (minden kész): %d új óra, %d kész, %lld ms\n", r2.hours, r2.alreadyDone, static_cast<long long>(et.elapsed()));
        // A hangtár-nézet teljes újratöltése (a régi „elemek változtak” jelzésre), és egy elem frissítése.
        {
            LibraryModel m(&db);
            m.itemAt(0);
            et.restart();
            m.reload();
            m.itemAt(0);
            std::printf("hangtár-nézet újratöltése: %lld ms\n", static_cast<long long>(et.elapsed()));
            et.restart();
            m.refreshItem(db.items().at(n / 2).id);
            std::printf("egy elem frissítése a nézetben: %lld ms\n", static_cast<long long>(et.elapsed()));
        }
        std::fflush(stdout);
        return 0;
    }
    if (parser.isSet(schedTestOpt)) {
        // Ütemező forgatókönyv: zene / jingle / hírek kategória, séma fix :00 hírekkel, generálás, automata adás.
        auto ensureCat = [&db](const QString &name, const QString &kind, const QString &color) {
            for (const Category &c : db.categories())
                if (c.name == name) return c.id;
            return db.addCategory(name, kind, color);
        };
        const int music = ensureCat(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int jingle = ensureCat(QStringLiteral("Jingle"), "jingle", "#b99cff");
        const int news = ensureCat(QStringLiteral("Hírek"), "news", "#45d483");
        int newsItem = 0;
        for (const QString &f : files) {
            if (db.itemIdByPath(f)) continue;
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            const QString base = QFileInfo(f).completeBaseName();
            Item it;
            it.categoryId = base.startsWith("hirek") ? news : base.startsWith("jingle") ? jingle : music;
            it.path = f;
            it.title = QString::fromStdString(dec.title());
            if (it.title.isEmpty()) it.title = base;
            it.artist = QString::fromStdString(dec.artist());
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            const int id = db.addItem(it);
            if (it.categoryId == news) newsItem = id;
        }
        db.notifyItemsChanged();
        if (db.clocks().isEmpty()) {
            const int clock = db.addClock(QStringLiteral("Teszt óra"), "#f5a524");
            ClockSlot s;
            s.clockId = clock;
            s.type = "item"; s.itemId = newsItem; s.fixedOffsetS = 0;
            db.addSlot(s);
            s = ClockSlot(); s.clockId = clock; s.type = "category"; s.categoryId = jingle;
            db.addSlot(s);
            s = ClockSlot(); s.clockId = clock; s.type = "fill"; s.categoryId = music;
            db.addSlot(s);
            for (int d = 0; d < 7; ++d)
                for (int h = 0; h < 24; ++h) db.setGrid(d, h, clock);
        }
        auto report = [&window](const char *when) {
            const QStringList parts = window.debugState().split("  ");
            QStringList shown;
            for (const QString &p : parts)
                if (!p.endsWith("=pending")) shown << p;
            std::printf("%s  %-22s %s  (+%d várakozó)\n", qPrintable(eter::now().toString("HH:mm:ss")), when,
                        qPrintable(shown.join("  ")), int(parts.size() - shown.size()));
        };
        window.schedulerPage()->generateNow();
        if (qEnvironmentVariableIsSet("ETER_TEST_UNDERRUN")) {
            // A folyó órából csak az első elem marad: a műsor a fix időpont előtt elfogy.
            QSqlQuery q;
            q.exec("DELETE FROM playlist_entries WHERE position > 1 AND playlist_id = "
                   "(SELECT id FROM playlists ORDER BY air_date, hour LIMIT 1)");
            emit window.schedulerPage()->generated({});
        }
        if (qEnvironmentVariableIsSet("ETER_TEST_WAIT")) db.setSetting("fixed_time_policy", "wait");
        report("generálás után");
        window.setMode(MainWindow::Auto);
        QTimer::singleShot(1000, &window, [=, &window] { window.next(); });
        for (int ms : {2000, 20000, 29000, 31500, 36000, 40000, 50000})
            QTimer::singleShot(ms, &window, [=] { report(""); });
        QTimer::singleShot(51000, &window, [=, &db] {
            for (const LogRow &l : db.log(8))
                std::printf("  napló: %s  %-14s %2lld mp  %s\n", qPrintable(eter::local(l.startedAt).addMSecs(eter::now().msecsTo(QDateTime::currentDateTime()) * -1).toString("HH:mm:ss")),
                            qPrintable(l.title), static_cast<long long>(l.endedAt ? l.endedAt - l.startedAt : -1), qPrintable(l.endReason));
            QApplication::exit(0);
        });
    }
    if (parser.isSet(mixTestOpt)) {
        // Mix forgatókönyv: egyedi átmenet, számhoz mentett alapértelmezés, előhallgatás, majd adás.
        const int cat = db.categories().isEmpty() ? db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff")
                                                  : db.categories().first().id;
        QVector<int> ids;
        for (const QString &f : files) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = cat;
            it.path = f;
            it.title = QString::fromStdString(dec.title());
            if (it.title.isEmpty()) it.title = QFileInfo(f).completeBaseName();
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        window.appendItems(ids);
        const QVector<Entry> entries = db.pendingEntries();
        if (entries.size() >= 3) {
            Transition t;
            t.fromEntryId = entries[0].id;
            t.toEntryId = entries[1].id;
            t.mixOutMs = 3000; t.fadeOutMs = 1500; t.fadeOutCurve = "scurve";
            t.cueInMs = 2000; t.fadeInMs = 1000; t.startLevelDb = -12;
            db.saveTransition(t);
            if (qEnvironmentVariableIsSet("ETER_TEST_VT") && ids.size() >= 4) {
                // Voice track az első átmenetre (a negyedik fájl), és intro a második számra.
                t.vtItemId = ids[3];
                t.vtOffsetMs = qEnvironmentVariable("ETER_TEST_VT").toInt();
                t.vtDuckDb = -12;
                db.saveTransition(t);
                db.setItemIntro(ids[1], 4000);
                QSqlQuery q;
                q.exec(QStringLiteral("DELETE FROM playlist_entries WHERE item_id = %1").arg(ids[3]));
                emit window.schedulerPage()->generated({});
            }
            if (qEnvironmentVariableIsSet("ETER_TEST_END")) {
                // A kimenő elem a mix pont után még tovább szól: vége a megadott ponton.
                t.outEndMs = qEnvironmentVariable("ETER_TEST_END").toInt();
                db.saveTransition(t);
            }
            db.setItemMixDefaults(ids[1], 5000, 1000, "linear", 0);
            db.setItemCueIn(ids[2], 1000);
            emit window.mixPage()->mixSaved({ids[0], ids[1], ids[2]});
        }
        auto &pfl1 = window.engine()->source(eter::Engine::Pfl);
        auto &pfl2 = window.engine()->source(eter::Engine::Pfl2);
        auto &pfl4 = window.engine()->source(eter::Engine::Pfl4);
        auto &pfl3 = window.engine()->source(eter::Engine::Pfl3);
        auto &vtAir = window.engine()->source(eter::Engine::Vt);
        auto report = [&window, &pfl1, &pfl2, &pfl3, &pfl4, &vtAir](const char *when) {
            std::printf("%-24s %s | előh.: %s@%.1f + %s@%.1f + %s@%.1f + VT %s@%.1f | adás VT: %s@%.1f\n", when, qPrintable(window.debugState()),
                        pfl1.playing() ? "szól" : "áll", pfl1.position() / 48000.0, pfl2.playing() ? "szól" : "áll", pfl2.position() / 48000.0,
                        pfl4.playing() ? "szól" : "áll", pfl4.position() / 48000.0,
                        pfl3.playing() ? "szól" : "áll", pfl3.position() / 48000.0, vtAir.playing() ? "szól" : "áll", vtAir.position() / 48000.0);
        };
        auto clickPreview = [&window] {
            for (QPushButton *b : window.mixPage()->findChildren<QPushButton *>())
                if (b->text() == QStringLiteral("Előhallgatás") || b->text() == QStringLiteral("Leállítás")) { b->click(); return; }
        };
        for (QToolButton *b : window.findChildren<QToolButton *>())
            if (b->text() == QStringLiteral("Mix editor")) b->click();
        window.mixPage()->selectPair(0);          // a fent közvetlenül az adatbázisba írt értékek betöltése
        report("betöltés után");
        if (qEnvironmentVariableIsSet("ETER_TEST_TRIPLE")) {
            // Hármas nézet: az elemek szélének húzása egérrel, majd mentés.
            for (QPushButton *b : window.mixPage()->findChildren<QPushButton *>())
                if (b->text() == QStringLiteral("3 elem") && !b->isChecked()) b->click();
            QApplication::processEvents();
            MixTimeline *tl = window.mixPage()->timeline();
            auto show = [tl](const char *when) {
                std::printf("%-34s", when);
                for (int j = 0; j < tl->transitions(); ++j) {
                    const MixParams &p = tl->params(j);
                    std::printf(" | %d→%d: mix %.1f, kiúsztatás %.1f, kezdőpont %.1f", j + 1, j + 2, p.mixOutMs / 1000.0, p.fadeOutMs / 1000.0, p.cueInMs / 1000.0);
                }
                std::printf(" | 1. elem vége %.1f, 2. elem vége %.1f | 2. elem adásban: %.1f mp\n", tl->outEndTrack(0) / 1000.0,
                            tl->outEndTrack(1) / 1000.0, (tl->clipEnd(1) - tl->clipStart(1)) / 1000.0);
            };
            auto drag = [tl](MixTimeline::Handle h, int j, int dx) {
                const QPointF from = tl->handlePos(h, j), to = from + QPointF(dx, 0);
                QMouseEvent press(QEvent::MouseButtonPress, from, tl->mapToGlobal(from), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(tl, &press);
                QMouseEvent move(QEvent::MouseMove, to, tl->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(tl, &move);
                QMouseEvent release(QEvent::MouseButtonRelease, to, tl->mapToGlobal(to), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(tl, &release);
            };
            std::printf("idővonal: %d átmenet, szélesség %d px, ablak %lld mp\n", tl->transitions(), tl->width(), static_cast<long long>(tl->windowMs() / 1000));
            if (auto *bar = window.mixPage()->findChild<QScrollBar *>("mixScroll")) {
                const long long before = tl->viewStart();
                std::printf("görgetősáv: %.1f … %.1f mp, lap %.1f mp, most %.1f mp\n", bar->minimum() / 100.0, bar->maximum() / 100.0,
                            bar->pageStep() / 100.0, bar->value() / 100.0);
                bar->setValue(bar->maximum());
                std::printf("  a végére húzva: a nézet bal széle %.1f mp (előtte %.1f)\n", tl->viewStart() / 1000.0, before / 1000.0);
                bar->setValue(bar->minimum());
                std::printf("  az elejére húzva: %.1f mp\n", tl->viewStart() / 1000.0);
                tl->recenter();
                std::printf("  középre igazítva: sáv %.1f mp, nézet %.1f mp\n", bar->value() / 100.0, tl->viewStart() / 1000.0);
            }
            {
                // Nagyítás a görgővel: a kurzor alatti időpont a helyén marad.
                const QPointF at(tl->width() * 0.8, tl->height() / 2.0);
                const long long before = tl->msAt(at.x());
                for (int dy : {120, 120, -120, -120}) {
                    QWheelEvent wheel(at, tl->mapToGlobal(at), QPoint(), QPoint(0, dy), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
                    QApplication::sendEvent(tl, &wheel);
                    std::printf("görgő %+d: ablak %lld mp, a kurzor alatt %.2f mp (előtte %.2f)\n", dy, static_cast<long long>(tl->windowMs() / 1000),
                                tl->msAt(at.x()) / 1000.0, before / 1000.0);
                }
            }
            show("kiinduló állapot");
            const int px = std::max(1, int(tl->width() * 1000 / tl->windowMs()));        // 1 mp ennyi képpont
            drag(MixTimeline::TrimLeft, 0, px);
            show("2. elem bal széle +1 mp");
            drag(MixTimeline::TrimRight, 1, -px);
            show("2. elem jobb széle −1 mp");
            drag(MixTimeline::Block, 0, -px / 2);
            show("2. elem teste −0,5 mp");
            drag(MixTimeline::FadeOutEnd, 1, px / 2);
            show("2→3 kiúsztatás kezdete +0,5 mp");
            drag(MixTimeline::Block, 0, -2 * px);
            show("2. elem teste −2 mp (csúsztatás)");
            drag(MixTimeline::Block, 1, -2 * px);
            show("3. elem teste −2 mp (csúsztatás)");
            drag(MixTimeline::TrimRight, 0, px);
            show("1. elem jobb széle +1 mp");
            drag(MixTimeline::FadeOutEnd, 0, px / 2);
            show("1. elem kiúsztatás kezdete +0,5 mp");
            for (QPushButton *b : window.mixPage()->findChildren<QPushButton *>())
                if (b->text() == QStringLiteral("Mentés")) b->click();
            QSqlQuery q("SELECT from_entry_id, to_entry_id, mix_out_ms, fade_out_ms, cue_in_ms, out_end_ms FROM transitions ORDER BY to_entry_id");
            while (q.next())
                std::printf("  mentve: %d→%d sor: mix %d ms, vége %d ms, kiúsztatás %d ms, kezdőpont %d ms\n", q.value(0).toInt(), q.value(1).toInt(),
                            q.value(2).toInt(), q.value(5).toInt(), q.value(3).toInt(), q.value(4).toInt());
        }
        QTimer::singleShot(300, &window, clickPreview);
        QTimer::singleShot(2300, &window, [=] { report("előhallgatás 2,0 mp"); });
        QTimer::singleShot(4300, &window, [=] { report("előhallgatás 4,0 mp"); });
        QTimer::singleShot(4500, &window, clickPreview);
        QTimer::singleShot(4800, &window, [=, &window] { report("előhallgatás leállítva"); window.setMode(MainWindow::Auto); window.next(); });
        for (int ms : {2000, 3500, 5200, 7000, 8500, 11000})
            QTimer::singleShot(4800 + ms, &window, [=] { report(qPrintable(QStringLiteral("adás +%1 mp").arg(ms / 1000.0, 0, 'f', 1))); });
        QTimer::singleShot(17500, &window, [=, &db] {
            for (const LogRow &l : db.log(5))
                std::printf("  napló: %-12s %2lld mp  %s\n", qPrintable(l.title), static_cast<long long>(l.endedAt ? l.endedAt - l.startedAt : -1), qPrintable(l.endReason));
            QApplication::exit(0);
        });
    }
    if (parser.isSet(plTestOpt)) {
        // Playlist szerkesztő: összeállítás, mentés playlist kategóriába, beillesztés blokként, kinyitás, áthúzás, adás.
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int jingle = db.addCategory(QStringLiteral("Szignálok"), "jingle", "#f2c94c");
        const int plCat = db.addCategory(QStringLiteral("Reggeli blokkok"), "playlist", "#7c5cff");
        QVector<int> ids;
        for (const QString &f : files) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = QFileInfo(f).suffix() == "wav" ? jingle : music;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QString::fromStdString(dec.title());
            if (it.title.isEmpty()) it.title = QFileInfo(f).completeBaseName();
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        PlaylistTable *table = window.playlistTable();
        auto show = [table](const char *when) {
            std::printf("%s\n", when);
            for (int r = 0; r < table->rowCount(); ++r)
                std::printf("    %-9s | %-40s | %-8s | %-14s | %5s | %s\n", qPrintable(table->item(r, 0)->text()), qPrintable(table->item(r, 1)->text()),
                            qPrintable(table->item(r, 2)->text()), qPrintable(table->item(r, 3)->text()), qPrintable(table->item(r, 4)->text()),
                            qPrintable(table->item(r, 5)->text()));
        };
        std::printf("kategóriák a hangtár szűrőjében: %d, playlist kategória: %d (id %d)\n", int(db.itemCategories().size()),
                    int(db.playlistCategories().size()), plCat);
        window.appendItems({ids[0]});                              // egy sima sor a blokk elé
        for (QToolButton *b : window.findChildren<QToolButton *>())
            if (b->text() == QStringLiteral("Playlist szerkesztő")) b->click();
        PlaylistEditorPage *ed = window.playlistPage();
        ed->newPlaylist();
        ed->addItems({ids[1], ids[2], ids[3]});
        ed->addItems({ids[4]}, 1);                                 // beszúrás a második helyre
        std::printf("mentés név nélkül: %d\n", ed->save());
        ed->setName(QStringLiteral("Reggeli nyitó"));
        const bool saved = ed->save();
        std::printf("mentés: %d, azonosító %d, %d elem, módosítva: %d\n", saved, ed->currentId(), ed->itemCount(), ed->dirty());
        for (const SavedPlaylist &p : db.savedPlaylists())
            std::printf("  mentve: %s · %s · %d elem · %lld ms\n", qPrintable(p.name), qPrintable(p.categoryName), p.count, static_cast<long long>(p.durationMs));
        for (const Category &c : db.categories())
            if (c.kind == "playlist") std::printf("  kategória: %s, benne %d playlist\n", qPrintable(c.name), c.itemCount);
        for (QPushButton *b : ed->findChildren<QPushButton *>())
            if (b->text() == QStringLiteral("Beillesztés a fő playlistbe")) b->click();
        window.appendItems({ids[5]});                              // egy sima sor a blokk után
        if (!qEnvironmentVariableIsSet("ETER_PL_STAY")) {
        for (QToolButton *b : window.findChildren<QToolButton *>())
            if (b->text() == QStringLiteral("Adás")) b->click();
        show("beillesztés után (becsukva):");
        int group = 0;
        {
            QSqlQuery q("SELECT DISTINCT group_id, group_name FROM playlist_entries WHERE group_id IS NOT NULL");
            while (q.next()) { group = q.value(0).toInt(); std::printf("  adatbázis: blokk %d „%s”\n", group, qPrintable(q.value(1).toString())); }
        }
        window.toggleGroup(group);
        show("kinyitva:");
        emit table->rowMoved(7, 4);                                // az utolsó sima sor a blokk két eleme közé
        show("sima sor a blokk belsejébe húzva (a blokk tagja lesz):");
        emit table->rowMoved(4, 2);                                // a blokk fejléce elé
        show("ugyanaz a sor a blokk fejléce elé húzva (kikerül a blokkból):");
        emit table->rowMoved(2, table->rowCount());                // vissza a lista végére
        show("és vissza a lista végére (nem lesz a blokk tagja):");
        window.toggleGroup(group);
        emit table->rowMoved(2, table->rowCount());                // a becsukott blokk a fejlécénél fogva a végére
        show("a becsukott blokk a végére húzva:");
        emit table->rowMoved(3, 2);                                // és vissza a közepére
        show("a blokk visszahúzva a második helyre:");
        if (qEnvironmentVariableIsSet("ETER_PL_OPEN")) window.toggleGroup(group);
        window.setMode(MainWindow::Auto);
        QTimer::singleShot(500, &window, [&window] { window.next(); });
        auto report = [&window, show](const char *when) { std::printf("%-12s %s\n", when, qPrintable(window.debugState())); show(""); };
        QTimer::singleShot(2500, &window, [=] { report("adás +2 mp"); });
        QTimer::singleShot(16000, &window, [=] { report("adás +15,5 mp"); });
        QTimer::singleShot(16500, &window, [table] {
            // A fejléc törlése: a blokk még várakozó elemei eltűnnek, az adásban lévő marad.
            for (int r = 0; r < table->rowCount(); ++r)
                if (table->item(r, 3)->text() == QStringLiteral("Playlist blokk")) { table->setCurrentCell(r, 0); break; }
            emit table->deletePressed();
        });
        QTimer::singleShot(17000, &window, [=] { report("blokk törölve"); QApplication::exit(0); });
        }
    }
    if (parser.isSet(cartTestOpt)) {
        // Cartwall: gombok feltöltése a hangtárból és fájlból, második fal más színnel, indítás és leállítás.
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int jingle = db.addCategory(QStringLiteral("Szignálok"), "jingle", "#f2c94c");
        QVector<int> ids;
        QStringList loose;                                         // ezek nem kerülnek a hangtárba: tallózott fájlok
        for (const QString &f : files) {
            if (QFileInfo(f).suffix() == "wav") { loose << QFileInfo(f).absoluteFilePath(); continue; }
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = music;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QString::fromStdString(dec.title());
            if (it.title.isEmpty()) it.title = QFileInfo(f).completeBaseName();
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        Q_UNUSED(jingle);
        db.notifyItemsChanged();
        window.appendItems({ids[0]});
        CartwallPanel *cw = window.cartwall();
        auto report = [&window, cw](const char *when) {
            float l = 0, r = 0;
            for (int c = eter::Engine::Cart1; c <= eter::Engine::CartLast; ++c) {
                auto &s = window.engine()->source(static_cast<eter::Engine::Channel>(c));
                if (s.playing()) { l += 1; r = std::max<float>(r, s.position() / 48000.0f); }
            }
            std::printf("%-26s %s | szóló hangok: %d (leghosszabb %.1f mp) | %s\n", when, qPrintable(cw->debugState()), int(l), r,
                        qPrintable(window.debugState()));
        };
        {
            // A cartwall kimenete: alapból az 1-es lejátszót követi, de külön eszközre is állítható.
            auto routes = [&window](const char *when) {
                auto *e = window.engine();
                std::printf("%-34s beállítás „%s” | lejátszó 1: „%s” | cart 1: „%s” | cart 8: „%s”\n", when, qPrintable(window.routeOf(MainWindow::kCartRoute)),
                            e->route(eter::Engine::Player1).c_str(), e->route(eter::Engine::Cart1).c_str(), e->route(eter::Engine::CartLast).c_str());
            };
            const QStringList devs = window.deviceNames();
            std::printf("kimenetek: %s\n", qPrintable(devs.join(" | ")));
            routes("induláskor");
            if (devs.size() >= 2) {
                window.changeRoute(0, devs[0]);
                routes("lejátszó 1 az első eszközre");
                window.changeRoute(MainWindow::kCartRoute, devs[1]);
                routes("cartwall a második eszközre");
                window.changeRoute(0, QString());
                routes("lejátszó 1 vissza (cart marad)");
                std::printf("nem létező eszköz: %d\n", window.changeRoute(MainWindow::kCartRoute, QStringLiteral("nincs ilyen")));
                routes("hiba után");
                if (!qEnvironmentVariableIsSet("ETER_CART_KEEP")) {
                    window.changeRoute(MainWindow::kCartRoute, QStringLiteral("@player1"));
                    routes("cartwall újra követi");
                }
            }
        }
        window.showRight(2);
        std::printf("bal oldal: %s\n", window.playlistTable()->isVisible() ? "playlist" : cw->isVisible() ? "cartwall" : "?");
        cw->assignPaths(0, loose);                                  // tallózott fájlok az 1. helytől
        cw->assignItems(4, {ids[1], ids[2]});                       // hangtárelemek az 5. helytől
        report("első fal feltöltve");
        const int second = cw->addWall(QStringLiteral("Műsor"), QStringLiteral("#45d483"));
        cw->assignItems(0, {ids[0]});
        cw->assignPaths(1, {loose.first(), files.last() + ".nincs"});
        report("második fal");
        cw->setWallColor(second, QStringLiteral("#b99cff"));
        const int first = db.cartwalls().first().id;
        cw->selectWall(first);
        report("vissza az elsőre");
        {
            QSqlQuery q("SELECT wall_id, slot, item_id, file_path, label, duration_ms FROM carts ORDER BY wall_id, slot");
            while (q.next())
                std::printf("  adatbázis: fal %d, hely %d, elem %s, fájl %s, felirat „%s”, %d ms\n", q.value(0).toInt(), q.value(1).toInt() + 1,
                            q.value(2).isNull() ? "–" : qPrintable(q.value(2).toString()),
                            q.value(3).isNull() ? "–" : qPrintable(QFileInfo(q.value(3).toString()).fileName()), qPrintable(q.value(4).toString()),
                            q.value(5).toInt());
        }
        window.setMode(MainWindow::Assist);
        QTimer::singleShot(500, &window, [&window] { window.next(); });             // közben a playlist is szól
        QTimer::singleShot(1000, &window, [cw] { cw->trigger(4); cw->trigger(0); }); // két cart egyszerre
        QTimer::singleShot(2000, &window, [=] { report("két cart szól"); });
        QTimer::singleShot(2200, &window, [cw] { cw->trigger(4); });                 // újabb kattintás: leáll
        QTimer::singleShot(2700, &window, [=] { report("az 5. leállítva"); });
        QTimer::singleShot(2800, &window, [cw, second] { cw->selectWall(second); cw->trigger(0); });
        QTimer::singleShot(3800, &window, [=] { report("másik falon is szól"); });
        QTimer::singleShot(4000, &window, [cw] { cw->stopAll(); });
        QTimer::singleShot(4600, &window, [=] { report("mind leállítva"); });
        QTimer::singleShot(4700, &window, [cw, first] { cw->selectWall(first); cw->trigger(1); });   // rövid hang: magától ér véget
        QTimer::singleShot(4700 + 9000, &window, [=] { report("rövid cart lejárt"); QApplication::exit(0); });
    }
    if (parser.isSet(editTestOpt)) {
        // Elem szerkesztője: adatok és jelölőpontok mentése, húzás egérrel, előhallgatás, hatás a playlistre.
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int other = db.addCategory(QStringLiteral("Retró"), "music", "#45d483");
        QVector<int> ids;
        for (const QString &f : files) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = music;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QString::fromStdString(dec.title());
            if (it.title.isEmpty()) it.title = QFileInfo(f).completeBaseName();
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        window.appendItems(ids);
        auto dump = [&db](const char *when, int id) {
            QSqlQuery q(QStringLiteral("SELECT title, artist, album, year, category_id, cue_in_ms, intro_ms, mix_out_ms, auto_mix_out_ms, duration_ms FROM items WHERE id = %1").arg(id));
            if (q.next())
                std::printf("%-28s cím „%s”, előadó „%s”, album „%s”, év %s, kategória %d | kezdőpont %d, intro %s, outro %s (auto %s), hossz %d\n", when,
                            qPrintable(q.value(0).toString()), qPrintable(q.value(1).toString()), qPrintable(q.value(2).toString()),
                            q.value(3).isNull() ? "–" : qPrintable(q.value(3).toString()), q.value(4).toInt(), q.value(5).toInt(),
                            q.value(6).isNull() ? "–" : qPrintable(q.value(6).toString()), q.value(7).isNull() ? "–" : qPrintable(q.value(7).toString()),
                            q.value(8).isNull() ? "–" : qPrintable(q.value(8).toString()), q.value(9).toInt());
        };
        const int id = ids[1];
        dump("megnyitás előtt", id);
        ItemEditorDialog *ed = window.openItemEditor(id);
        QTimer::singleShot(1500, &window, [=, &window, &db] {
            std::printf("hullámforma kész: %d\n", ed->waveReady());
            ed->setTitleText(QStringLiteral("Hajnali vonat (rádió változat)"));
            for (QLineEdit *e : ed->findChildren<QLineEdit *>())
                if (e->text().isEmpty()) { e->setText(QStringLiteral("Vasúti dalok")); break; }
            for (QSpinBox *s : ed->findChildren<QSpinBox *>()) s->setValue(1998);
            for (QComboBox *c : ed->findChildren<QComboBox *>()) c->setCurrentIndex(c->findData(other));
            ed->setMarkerSeconds(MarkerWave::CueIn, 1.5);
            ed->setMarkerSeconds(MarkerWave::Intro, 1.0);
            std::printf("mentés hibás introval: %d\n", ed->save());
            ed->setMarkerSeconds(MarkerWave::Intro, 6.0);
            // Az outro jelölő húzása egérrel a hullámformán: a hossz 75%-ára.
            MarkerWave *w = ed->wave();
            const QPointF from = w->markerPos(MarkerWave::Outro) + QPointF(-20, 0), to(w->width() * 0.75, from.y());
            QMouseEvent press(QEvent::MouseButtonPress, from, w->mapToGlobal(from), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(w, &press);
            QMouseEvent move(QEvent::MouseMove, to, w->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(w, &move);
            QMouseEvent release(QEvent::MouseButtonRelease, to, w->mapToGlobal(to), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(w, &release);
            std::printf("outro húzás után: %.1f mp\n", w->marker(MarkerWave::Outro) / 1000.0);
            std::printf("mentés: %d\n", ed->save());
            dump("mentés után", id);
            std::printf("playlist: %s\n", qPrintable(window.debugState()));
            ed->playFrom(5000);
        });
        QTimer::singleShot(2700, &window, [=, &window] {
            auto &pfl = window.engine()->source(eter::Engine::Pfl);
            std::printf("előhallgatás 5 mp-től: %s @ %.1f mp, a szerkesztő szerint szól: %d\n", pfl.playing() ? "szól" : "áll", pfl.position() / 48000.0, ed->previewing());
            for (QPushButton *b : ed->findChildren<QPushButton *>())
                if (b->text().startsWith(QStringLiteral("Ide:"))) { b->click(); break; }   // kezdőpont a lejátszási pozícióra
            std::printf("kezdőpont a lejátszási pozícióra: %.1f mp\n", ed->wave()->marker(MarkerWave::CueIn) / 1000.0);
            ed->setMarkerSeconds(MarkerWave::CueIn, 1.5);
            ed->setMarkerSeconds(MarkerWave::Outro, 0);                                    // vissza automatikusra
            std::printf("mentés (outro automatikus): %d\n", ed->save());
        });
        QTimer::singleShot(3200, &window, [=, &window] {
            dump("outro automatikus", id);
            if (qEnvironmentVariableIsSet("ETER_EDIT_STAY")) return;
            if (qEnvironmentVariableIsSet("ETER_EDIT_QUIT")) {
                // Kilépés nyitott, előhallgató szerkesztővel: a bontás nem nyúlhat a leállított hangmotorhoz.
                std::printf("kilépés nyitott szerkesztővel\n");
                QApplication::exit(0);
                return;
            }
            ed->close();
            QTimer::singleShot(300, &window, [&window] {
                auto &pfl = window.engine()->source(eter::Engine::Pfl);
                std::printf("bezárás után az előhallgatás: %s\n", pfl.playing() ? "szól" : "áll");
                QApplication::exit(0);
            });
        });
    }
    if (parser.isSet(overlayTestOpt)) {
        // Ráfektetés: A → C átmenet, közöttük B a saját csatornáján; mindhárom egyszerre szólhat.
        // ETER_OVL_PHASE: auto (alap), assist, dissolve, early (kézi váltás a tervezett mix pont előtt).
        const QString phase = qEnvironmentVariableIsSet("ETER_OVL_PHASE") ? qEnvironmentVariable("ETER_OVL_PHASE") : QStringLiteral("auto");
        const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int jcat = db.addCategory(QStringLiteral("Szignál"), "jingle", "#f2c94c");
        QVector<int> ids;
        for (const QString &f : files) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = ids.size() == 1 ? jcat : cat;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QFileInfo(f).completeBaseName();
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        window.appendItems(ids);                       // A, B, C, D …
        const QVector<Entry> en = db.pendingEntries();
        if (en.size() < 4) { std::printf("kevés fájl\n"); return 1; }
        const int A = en[0].id, B = en[1].id, C = en[2].id;
        const bool drag = phase == "drag" || phase == "dragdissolve";
        if (!drag) {
            Transition t;
            t.fromEntryId = A;
            t.toEntryId = C;
            t.mixOutMs = 6000;
            t.outEndMs = 8000;
            t.fadeOutMs = 2000;
            t.fadeOutCurve = "scurve";
            db.saveTransition(t);
            emit window.mixPage()->mixSaved({});
            const qint64 offset = phase == "assist" ? 1500 : -1000;
            std::printf("ráfektetés: %d\n", window.setRowOverlay(B, true, offset, -6));
        } else {
            // A Mix editor hármas nézete: a harmadik elem (C) húzása a második (B) eleje elé, valódi egéreseményekkel.
            Transition ab;
            ab.fromEntryId = A;
            ab.toEntryId = B;
            ab.mixOutMs = 6000;
            ab.outEndMs = 9000;
            ab.fadeOutMs = 2000;
            ab.fadeOutCurve = "scurve";
            db.saveTransition(ab);
            emit window.mixPage()->mixSaved({});
            for (QToolButton *b : window.findChildren<QToolButton *>())
                if (b->text() == QStringLiteral("Mix editor")) b->click();
            for (QPushButton *b : window.mixPage()->findChildren<QPushButton *>())
                if (b->text() == QStringLiteral("3 elem") && !b->isChecked()) b->click();
            window.mixPage()->selectEntries(A, B);
            // A hullámformák (és velük az automatikus mix pontok) betöltése
            for (QElapsedTimer w; !w.isValid() || w.elapsed() < 2500;) {
                if (!w.isValid()) w.start();
                QApplication::processEvents(QEventLoop::AllEvents, 50);
                std::this_thread::sleep_for(std::chrono::milliseconds(20));
            }
            MixTimeline *tl = window.mixPage()->timeline();
            const double pxPerMs = tl->width() / double(tl->windowMs());
            const QPointF from = tl->handlePos(MixTimeline::Block, 1);
            const double dx = (tl->clipStart(2) - tl->clipStart(1) + 1500) * pxPerMs;   // C 1,5 mp-cel B eleje elé
            const QPointF to = from - QPointF(dx, 0);
            std::printf("húzás előtt: B kezd %lld ms, C kezd %lld ms (ablak %lld ms, %d px)\n", static_cast<long long>(tl->clipStart(1)),
                        static_cast<long long>(tl->clipStart(2)), static_cast<long long>(tl->windowMs()), tl->width());
            QMouseEvent press(QEvent::MouseButtonPress, from, tl->mapToGlobal(from), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(tl, &press);
            for (int k = 1; k <= 8; ++k) {
                const QPointF at = from + (to - from) * (k / 8.0);
                QMouseEvent move(QEvent::MouseMove, at, tl->mapToGlobal(at), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(tl, &move);
            }
            std::printf("húzás közben: ráfektetésre vár: %d\n", tl->overlayPending());
            tl->grab().save("ovl_drag.png");
            QMouseEvent release(QEvent::MouseButtonRelease, to, tl->mapToGlobal(to), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
            QApplication::sendEvent(tl, &release);
            for (int k = 0; k < 5; ++k) QApplication::processEvents();
            QSqlQuery q;
            q.prepare("SELECT overlay_offset_ms, overlay_duck_db FROM playlist_entries WHERE id = ?");
            q.addBindValue(B);
            q.exec();
            q.next();
            std::printf("B a húzás után: eltolás %s ms\n", q.value(0).isNull() ? "nincs" : qPrintable(q.value(0).toString()));
            const Transition ac = db.transition(C);
            std::printf("új átmenet: %d → %d, mix pont %lld ms\n", ac.fromEntryId == A ? 1 : 0, ac.toEntryId == C ? 3 : 0,
                        static_cast<long long>(ac.mixOutMs));
            std::printf("szerkesztett pár: %d sáv, ráfektetett: %s\n", tl->transitions() + 1,
                        tl->hasOverlay() ? qPrintable(tl->params(0).ovlTitle) : "nincs");
            QApplication::processEvents();
            window.grab().save("ovl_editor.png");
            if (phase == "dragdissolve") {
                for (QPushButton *b : window.mixPage()->findChildren<QPushButton *>())
                    if (b->text() == QStringLiteral("Önálló elemként")) b->click();
                for (int k = 0; k < 5; ++k) QApplication::processEvents();
                q.exec();
                q.next();
                std::printf("feloldás után B eltolás: %s · átmenet A→C: %d · nézet: %d elem\n", q.value(0).isNull() ? "nincs" : "van",
                            db.transition(C).fromEntryId == A, tl->transitions() + 1);
                std::printf("  %s\n", qPrintable(window.debugState()));
                QApplication::exit(0);
                return 0;
            }
            for (QToolButton *b : window.findChildren<QToolButton *>())
                if (b->text() == QStringLiteral("Adás")) b->click();
        }
        if (phase == "load") {
            // Kézi betöltés a 2-es lejátszóba: a ráfektetés megszűnik, az elem a lejátszóban marad.
            window.loadRowInto(B, 1);
            QSqlQuery q;
            q.prepare("SELECT overlay_offset_ms FROM playlist_entries WHERE id = ?");
            q.addBindValue(B);
            q.exec();
            q.next();
            std::printf("kézi betöltés után: ráfektetés %s · %s\n", q.value(0).isNull() ? "nincs" : "van", qPrintable(window.debugState()));
            return 0;
        }
        if (phase == "dissolve") {
            std::printf("feloldás: %d\n", window.setRowOverlay(B, false));
            QSqlQuery q("SELECT COUNT(*) FROM transitions");
            q.next();
            std::printf("átmenetek a feloldás után: %d\n", q.value(0).toInt());
        }
        std::printf("indulás előtt  %s\n", qPrintable(window.debugState()));
        window.setMode(phase == "assist" || phase == "early" ? MainWindow::Assist : MainWindow::Auto);
        auto *e = window.engine();
        struct Stat { int maxTogether = 0; double ovlStart = -1, cStart = -1, ovlEnd = -1; qint64 t0 = 0; } ;
        auto st = std::make_shared<Stat>();
        QTimer::singleShot(300, &window, [&window, st] {
            st->t0 = QDateTime::currentMSecsSinceEpoch();
            window.next();
        });
        if (phase == "assist") QTimer::singleShot(300 + 3000, &window, [&window] { std::printf("  kézi Következő\n"); window.next(); });
        if (phase == "early") {
            // Kézi váltás jóval a mix pont előtt: a mix pont előtt induló ráfektetett elem C-vel együtt indul.
            // Utána a már lejátszott elem nem fektethető rá újra.
            QTimer::singleShot(300 + 1500, &window, [&window] { window.next(); });
            QTimer::singleShot(300 + 6500, &window, [&window, B] { std::printf("  újra ráfektetés lejátszás után: %d\n", window.setRowOverlay(B, true, 0, 0)); });
        }
        QTimer::singleShot(150, &window, [&window] {
            window.expandStandbyTransition();         // A → C, a ráfektetett elemmel
            QTimer::singleShot(100, &window, [&window] { window.grab().save("ovl_pending.png"); });
        });
        QTimer::singleShot(300 + 7000, &window, [&window] { window.grab().save("ovl_live.png"); });
        auto *sampler = new QTimer(&window);
        QObject::connect(sampler, &QTimer::timeout, &window, [e, st, &window] {
            if (!st->t0) return;
            const double t = (QDateTime::currentMSecsSinceEpoch() - st->t0) / 1000.0;
            const bool p1 = e->source(eter::Engine::Player1).playing(), p2 = e->source(eter::Engine::Player2).playing();
            const bool p3 = e->source(eter::Engine::Player3).playing();
            const bool o1 = e->source(eter::Engine::Ovl1).playing(), o2 = e->source(eter::Engine::Ovl2).playing();
            const int n = int(p1) + int(p2) + int(p3) + int(o1) + int(o2);
            st->maxTogether = std::max(st->maxTogether, n);
            if ((o1 || o2) && st->ovlStart < 0) st->ovlStart = t;
            if (st->ovlStart >= 0 && !o1 && !o2 && st->ovlEnd < 0) st->ovlEnd = t;
            if ((p2 || p3) && st->cStart < 0) st->cStart = t;
            static int k = 0;
            if (++k % 10 == 0)
                std::printf("  %5.2f s  P1 %d  P2 %d  P3 %d  RÁF %d%d  (%d szól)  %s\n", t, p1, p2, p3, o1, o2, n, qPrintable(window.debugState()));
        });
        sampler->start(50);
        QTimer::singleShot(300 + 12500, &window, [st, &db] {
            std::printf("legtöbb egyszerre szóló: %d\n", st->maxTogether);
            std::printf("C indul: %.2f s · ráfektetett indul: %.2f s · véget ér: %.2f s\n", st->cStart, st->ovlStart, st->ovlEnd);
            QSqlQuery q("SELECT title, player, end_reason FROM play_log ORDER BY id");
            while (q.next()) std::printf("  napló: %s · lejátszó %d · %s\n", qPrintable(q.value(0).toString()), q.value(1).toInt(), qPrintable(q.value(2).toString()));
            QApplication::exit(0);
        });
    }
    if (parser.isSet(flowTestOpt)) {
        // 150 kitalált zeneszám (a fájlok nem kellenek a generáláshoz), séma: 3 szám 4–5 energiával, majd kitöltés.
        // ETER_FLOW_RULES=0: szabályok nélkül (összehasonlításhoz).
        const bool rules = qEnvironmentVariable("ETER_FLOW_RULES", "1") != QLatin1String("0");
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        QRandomGenerator rng(7);
        for (int i = 0; i < 150; ++i) {
            Item it;
            it.categoryId = music;
            it.path = QStringLiteral("/nincs/szam%1.mp3").arg(i);
            it.title = QStringLiteral("Szám %1").arg(i);
            it.artist = QStringLiteral("Előadó %1").arg(i % 45);
            it.durationMs = 170000 + rng.bounded(80000);
            it.genre = i % 8 == 0 ? QString() : QStringList{"Pop", "Rock", "Dance", "House"}.value(i % 3 == 0 ? 0 : rng.bounded(4));   // sok Pop, minden 8. műfaj nélküli
            const int id = db.addItem(it);
            const int energy = i % 10 == 0 ? 0 : 1 + rng.bounded(5);
            const int parts = i % 6 == 0 ? (1 << 4) : 0;              // minden hatodik csak este szólhat
            db.setItemFlow({id}, energy, 80 + rng.bounded(80), parts);
            if (i % 12 != 0) db.setItemKey({id}, 1 + rng.bounded(24));   // minden 12. hangneme ismeretlen
            // Ének: a hangtár fele női (mint egy vokális house-válogatásban), a többi vegyesen; minden 10. ismeretlen.
            if (i % 10 != 0) {
                const int r = rng.bounded(10);
                db.setItemVocal({id}, r < 5 ? vocal::Female : r < 7 ? vocal::Male : r < 8 ? vocal::Group : r < 9 ? vocal::Mixed : vocal::Instrumental);
            }
        }
        const int clock = db.addClock(QStringLiteral("Folyam"), "#f5a524");
        ClockSlot s;
        s.clockId = clock;
        s.type = "category";
        s.categoryId = music;
        s.count = 3;
        s.energyMin = 4;
        s.energyMax = 5;
        db.addSlot(s);
        s = ClockSlot();
        s.clockId = clock;
        s.type = "fill";
        s.categoryId = music;
        db.addSlot(s);
        for (int d = 0; d < 7; ++d)
            for (int h = 0; h < 24; ++h) db.setGrid(d, h, clock);
        db.setSetting("artist_separation_min", "20");
        db.setSetting("title_separation_min", "180");
        db.setSetting("rule_slow_max", rules ? "1" : "0");
        db.setSetting("rule_energy_jump", rules ? "2" : "0");
        db.setSetting("rule_bpm_jump_pct", rules ? "25" : "0");
        db.setSetting("rule_key", rules ? qEnvironmentVariable("ETER_FLOW_KEY", "2") : QStringLiteral("0"));
        db.setSetting("rule_vocal_max", rules ? qEnvironmentVariable("ETER_FLOW_VOCAL", "2") : QStringLiteral("0"));
        db.setSetting("rule_genre_max", rules ? qEnvironmentVariable("ETER_FLOW_GENRE", "2") : QStringLiteral("0"));
        Scheduler sched(&db);
        const QDateTime from(eter::now().date(), QTime(16, 0));
        const GenerateResult r = sched.generate(from, 6, true);           // 16–22: a 19 órás napszakhatáron át
        const QVector<int> starts = Scheduler::daypartStarts(&db);
        int slowPairs = 0, bigJumps = 0, bpmJumps = 0, wrongPart = 0, wrongBand = 0, n = 0, keyMiss = 0, keyKnown = 0;
        int prevKey = 0, inHour = 0;
        Item prev;
        for (const Entry &e : db.pendingEntries()) {
            const Item &it = e.item;
            if (e.playlistKey != prevKey) { prevKey = e.playlistKey; inHour = 0; }
            const int part = Scheduler::daypartOf(e.playlistKey % 100, starts);
            if (it.dayparts && !(it.dayparts & (1 << part))) ++wrongPart;
            if (inHour < 3 && it.energy > 0 && it.energy < 4) ++wrongBand;
            if (prev.id) {
                if (prev.energy > 0 && prev.energy <= 2 && it.energy > 0 && it.energy <= 2) ++slowPairs;
                if (prev.energy > 0 && it.energy > 0 && std::abs(prev.energy - it.energy) > 2) ++bigJumps;
                double ratio = it.bpm / prev.bpm;
                if (ratio < 0.75) ratio *= 2;
                if (ratio > 1.5) ratio /= 2;
                if (std::abs(ratio - 1) > 0.25) ++bpmJumps;
                if (mkey::valid(prev.musicKey) && mkey::valid(it.musicKey)) {
                    ++keyKnown;
                    if (!mkey::compatible(prev.musicKey, it.musicKey)) ++keyMiss;
                }
            }
            prev = it;
            ++inHour;
            ++n;
        }
        std::printf("szabályok %s: %d óra, %d elem, lazítás %d | két lassú egymás után: %d, 2-nél nagyobb energiaugrás: %d, "
                    "25%%-nál nagyobb tempóváltás: %d, rossz napszak: %d, a 4–5-ös helyen kisebb energia: %d\n",
                    rules ? "be" : "ki", r.hours, n, r.relaxed, slowPairs, bigJumps, bpmJumps, wrongPart, wrongBand);
        std::printf("hangnem-szabály %s: nem illő átmenet %d / %d (ismert hangnemű pár)\n",
                    qPrintable(db.setting("rule_key")), keyMiss, keyKnown);
        const QVector<Entry> entries = db.pendingEntries();
        const FlowStats fs = Scheduler::flowStats(entries, 0, 0, 2);
        int longest = 0, vt = 0, vr = 0;
        for (const Entry &e : entries)
            if (e.item.kind == QLatin1String("music") && vocal::counts(e.item.vocal)) {
                vr = e.item.vocal == vt ? vr + 1 : 1;
                vt = e.item.vocal;
                longest = std::max(longest, vr);
            }
        std::printf("ének-szabály %s: 2-nél hosszabb azonos sorozatban %d / %d szám · leghosszabb sorozat %d · lazítás: folyam %d\n",
                    qPrintable(db.setting("rule_vocal_max")), fs.vocalKnown - fs.vocalOk, fs.vocalKnown, longest, r.relaxedBy[1]);
        {
            const FlowStats gs = Scheduler::flowStats(entries, 0, 0, 0, qEnvironmentVariableIntValue("ETER_FLOW_GENRE") > 0 || !qEnvironmentVariableIsSet("ETER_FLOW_GENRE") ? 2 : 0);
            int gLong = 0;
            genres::Run gr;
            for (const Entry &e : entries)
                if (e.item.kind == QLatin1String("music")) gLong = std::max(gLong, gr.add(Scheduler::genreKeys(e.item)));
            std::printf("műfaj-szabály %s: 2-nél hosszabb azonos sorozatban %d / %d szám · leghosszabb sorozat %d\n",
                        qPrintable(db.setting("rule_genre_max")), gs.genreKnown - gs.genreOk, gs.genreKnown, gLong);
        }
        return 0;
    }
    if (parser.isSet(loggerTestOpt)) {
        // ETER_LOG_DIR mappába rögzít ETER_LOG_SECS másodpercig. ETER_LOG_PFL: csak előhallgatás szól (a felvétel néma kell legyen).
        const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        QVector<int> ids;
        for (const QString &f : files) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = cat;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QFileInfo(f).completeBaseName();
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        window.appendItems(ids);
        {
            QSettings st;
            st.setValue("logger/enabled", true);
            st.setValue("logger/folder", qEnvironmentVariable("ETER_LOG_DIR"));
            st.setValue("logger/kbps", 128);
            st.setValue("logger/days", 30);
        }
        window.configureLogger();
        const bool pflOnly = qEnvironmentVariableIsSet("ETER_LOG_PFL");
        window.setMode(MainWindow::Auto);
        QTimer::singleShot(200, &window, [&window, pflOnly, files] {
            if (pflOnly) {
                auto &pfl = window.engine()->source(eter::Engine::Pfl);
                pfl.load(QFileInfo(files.first()).absoluteFilePath().toStdString());
                pfl.play();
            } else {
                window.next();
            }
        });
        auto *t = new QTimer(&window);
        QObject::connect(t, &QTimer::timeout, &window, [&window] {
            std::printf("  %s\n", qPrintable(window.loggerStatus()));
            std::fflush(stdout);
        });
        t->start(2000);
        QTimer::singleShot(qEnvironmentVariableIntValue("ETER_LOG_SECS") * 1000, [] {
            QSettings().remove("logger");
            QApplication::exit(0);
        });
    }
    if (parser.isSet(fixTestOpt)) {
        // Fájlok: zene (a hírek.wav kivételével); a playlist: az első ETER_FIX_N zene, utána a hírek fix időpontra
        // (ETER_FIX_AT mp múlva). ETER_FIX_ADJUST: manual / fill / both. ETER_FIX_SHOT: a párbeszédablak képe.
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int news = db.addCategory(QStringLiteral("Hírek"), "news", "#e5484d");
        QVector<int> songs;
        int newsId = 0;
        for (const QString &f : files) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            const bool isNews = QFileInfo(f).completeBaseName() == QLatin1String("hirek");
            // „tolt*” fájl: a töltelék kategóriába (ETER_OVR_TEST), nem kerül a playlistre.
            const bool isFiller = QFileInfo(f).completeBaseName().startsWith(QLatin1String("tolt"));
            static int fillerCat = 0, adCat = 0;
            // „rek*” fájl: reklám kategóriába (a „Reklám nem marad ki” próbájához), a playlistre kerül.
            if (QFileInfo(f).completeBaseName().startsWith(QLatin1String("rek")) && !adCat)
                adCat = db.addCategory(QStringLiteral("Reklám"), "ad", "#e5484d");
            if (isFiller && !fillerCat) fillerCat = db.addCategory(QStringLiteral("Töltelék"), "music", "#9fd0ff");
            it.categoryId = isNews ? news : isFiller ? fillerCat : QFileInfo(f).completeBaseName().startsWith(QLatin1String("rek")) ? adCat : music;
            if (isFiller) {
                it.path = QFileInfo(f).absoluteFilePath();
                it.title = QFileInfo(f).completeBaseName();
                it.artist = QStringLiteral("Töltelék");
                it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
                db.addItem(it);
                db.setSetting("hard_filler_category", QString::number(fillerCat));
                continue;
            }
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = isNews ? QStringLiteral("Hírek") : QFileInfo(f).completeBaseName();
            it.artist = isNews ? QString() : QStringLiteral("Előadó %1").arg(songs.size() + 1);
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            const int id = db.addItem(it);
            if (isNews) newsId = id; else songs << id;
        }
        db.notifyItemsChanged();
        const int n = std::clamp(qEnvironmentVariableIntValue("ETER_FIX_N"), 1, int(songs.size()));
        // ETER_FIX_SCHED: mintha az ütemező tette volna be őket (így kivehetők, cserélhetők).
        window.appendItems(songs.mid(0, n), -1, 0, {}, qEnvironmentVariableIsSet("ETER_FIX_SCHED") ? QStringLiteral("scheduler") : QStringLiteral("manual"));
        // ETER_FIX_DROP: „sor:érték” párok vesszővel (0 = az első sor; 1 = soha nem marad ki, 2 = elsőként marad ki).
        if (qEnvironmentVariableIsSet("ETER_FIX_DROP")) {
            const QVector<Entry> es = db.pendingEntries();
            for (const QString &pair : qEnvironmentVariable("ETER_FIX_DROP").split(QLatin1Char(','))) {
                ClockTrans tr;
                tr.drop = pair.section(QLatin1Char(':'), 1).toInt();
                if (const int i = pair.section(QLatin1Char(':'), 0, 0).toInt(); i < es.size()) db.setEntryTrans(es[i].id, tr);
            }
        }
        const QDateTime now = eter::now();
        const QDateTime at = now.addSecs(qEnvironmentVariableIntValue("ETER_FIX_AT"));
        int key = 0;
        const int pl = db.playlistFor(at.date(), at.time().hour(), &key);
        const Entry newsEntry = db.addEntry(pl, newsId, "manual", at.time().minute() * 60 + at.time().second());
        // ETER_FIX_SOFT: a fix pont SOFT (értéke a szlot saját ablaka percben, „gen”: az általános); ETER_SOFT_WIN: az
        // általános ablak, ETER_SOFT_HOW: none / shorten / hard; ETER_FIX_MASTER=0: a főkapcsoló kikapcsolva.
        if (qEnvironmentVariableIsSet("ETER_FIX_SOFT")) {
            ClockTrans tr;
            tr.fixedMode = QStringLiteral("soft");
            const QString v = qEnvironmentVariable("ETER_FIX_SOFT");
            tr.softWindowMin = v == QLatin1String("gen") ? -1 : v.toInt();
            tr.softEarlyMin = qEnvironmentVariableIsSet("ETER_FIX_SOFT_EARLY") ? qEnvironmentVariableIntValue("ETER_FIX_SOFT_EARLY") : tr.softWindowMin;
            db.setEntryTrans(newsEntry.id, tr);
        }
        if (qEnvironmentVariableIsSet("ETER_SOFT_WIN")) db.setSetting("soft_window_min", qEnvironmentVariable("ETER_SOFT_WIN"));
        if (qEnvironmentVariableIsSet("ETER_SOFT_EARLY")) db.setSetting("soft_early_min", qEnvironmentVariable("ETER_SOFT_EARLY"));
        if (qEnvironmentVariableIsSet("ETER_SOFT_LATE")) db.setSetting("soft_late_min", qEnvironmentVariable("ETER_SOFT_LATE"));
        if (qEnvironmentVariableIsSet("ETER_SOFT_HOW")) db.setSetting("soft_adjust", qEnvironmentVariable("ETER_SOFT_HOW"));
        if (qEnvironmentVariableIsSet("ETER_FIX_MASTER")) db.setSetting("fix_auto_enabled", qEnvironmentVariable("ETER_FIX_MASTER"));
        emit window.schedulerPage()->generated({});
        // ETER_FIX_TAIL: minden szám még egyszer a fix pont után (mintha 24 órára előre le lenne generálva a lista).
        if (qEnvironmentVariableIsSet("ETER_FIX_TAIL")) window.appendItems(songs, -1, 0, {}, QStringLiteral("scheduler"));
        db.setSetting("fix_adjust", qEnvironmentVariable("ETER_FIX_ADJUST", "manual"));
        db.setSetting("fix_gap_fill", qEnvironmentVariable("ETER_FIX_GAP", "0"));
        if (qEnvironmentVariableIsSet("ETER_FIX_CLOCKFILL")) {
            // Külön „12 Inch” kategória (a számok másolata) és séma a fix pont előtti órára; a séma saját kitöltési
            // beállítása ETER_FIX_CLOCKFILL („-1”: a séma kitöltő kategóriája, „cat”: a 12 Inch kategória, „”: általános).
            const int twelve = db.addCategory(QStringLiteral("12 Inch"), "music", "#f5a524");
            for (int k = 0; k < songs.size(); ++k) {
                Item it = db.item(songs[k]);
                it.id = 0;
                it.categoryId = twelve;
                static QTemporaryDir copies;   // a fájlútvonal egyedi a hangtárban
                const QString to = copies.filePath(QStringLiteral("12in-%1.%2").arg(k + 1).arg(QFileInfo(it.path).suffix()));
                QFile::link(it.path, to);
                it.path = to;
                it.title = QStringLiteral("12in-%1").arg(k + 1);
                it.artist = QStringLiteral("Twelve %1").arg(k + 1);
                db.addItem(it);
            }
            db.notifyItemsChanged();
            const int clock = db.addClock(QStringLiteral("12 Inch"), "#f5a524");
            ClockSlot slot;
            slot.clockId = clock;
            slot.type = QStringLiteral("fill");
            slot.categoryId = twelve;
            db.addSlot(slot);
            const QDateTime before = at.addSecs(-1);
            db.setGrid(before.date().dayOfWeek() - 1, before.time().hour(), clock);
            QString v = qEnvironmentVariable("ETER_FIX_CLOCKFILL");
            if (v == QLatin1String("cat")) v = QString::number(twelve);
            db.setSetting(QStringLiteral("fix_fill_category_clock_%1").arg(clock), v);
            db.setSetting("fix_fill_category", QString::number(music));
        }
        window.setMode(MainWindow::Auto);
        if (qEnvironmentVariableIsSet("ETER_OVR_TEST")) {
            // Túllógás a HARD pont előtt, valós időben: ETER_HARD_KEEP (%), ETER_HARD_EARLY (mp), ETER_HARD_OFF=1.
            // Másodpercenként az előrejelzés (ha változott), a végén a napló.
            if (qEnvironmentVariableIsSet("ETER_HARD_KEEP")) db.setSetting("hard_keep_pct", qEnvironmentVariable("ETER_HARD_KEEP"));
            if (qEnvironmentVariableIsSet("ETER_HARD_EARLY")) db.setSetting("hard_early_s", qEnvironmentVariable("ETER_HARD_EARLY"));
            if (qEnvironmentVariableIsSet("ETER_HARD_OFF")) db.setSetting("hard_overrun", "0");
            if (qEnvironmentVariableIsSet("ETER_ADS_DROP")) db.setSetting("ads_never_drop", "0");
            QTimer::singleShot(800, &window, [&window] { window.next(); });
            const QDateTime t0 = QDateTime::currentDateTime();
            auto last = std::make_shared<QString>();
            auto *t = new QTimer(&window);
            QObject::connect(t, &QTimer::timeout, &window, [&window, last, t0] {
                const QString f = window.overrunForecastForTest();
                QStringList st;
                for (const QString &p : window.debugState().split(QStringLiteral("  ")))
                    if (p.contains(QLatin1Char('='))) st << p;
                const QString line = f + QStringLiteral(" | ") + st.join(QLatin1Char(' '));
                if (line != *last) {
                    std::printf("%5.1fs  %s\n", t0.msecsTo(QDateTime::currentDateTime()) / 1000.0, qPrintable(line));
                    std::fflush(stdout);
                    *last = line;
                }
            });
            t->start(500);
            if (qEnvironmentVariableIsSet("ETER_OVR_SHOT"))
                QTimer::singleShot(qEnvironmentVariableIntValue("ETER_OVR_SHOT_MS") > 0 ? qEnvironmentVariableIntValue("ETER_OVR_SHOT_MS") : 3000, &window, [&window] {
                    window.resize(1500, 800);
                    QApplication::processEvents();
                    window.grab().save(qEnvironmentVariable("ETER_OVR_SHOT"));
                });
            QTimer::singleShot(qEnvironmentVariableIntValue("ETER_FIX_EXIT") - 100, &window, [&db] {
                for (const LogRow &l : db.log(12))
                    std::printf("  napló: %-10s %3lld mp  %s\n", qPrintable(l.title), static_cast<long long>(l.endedAt ? l.endedAt - l.startedAt : -1),
                                qPrintable(l.endReason));
            });
        }
        auto report = [&window](const char *when) {
            std::printf("%-22s %s\n  sorok: %s\n", when, qPrintable(window.fixDebug()), qPrintable(window.debugState()));
            std::fflush(stdout);
        };
        QTimer::singleShot(1500, &window, [report] { report("kezdetben"); });
        QTimer::singleShot(2500, &window, [&window] {
            if (qEnvironmentVariableIsSet("ETER_FIX_SHOT")) {
                window.grab().save(qEnvironmentVariable("ETER_FIX_SHOT") + "-main.png");
                window.openFixDialog();
            }
        });
        QTimer::singleShot(3500, &window, [&window, report] {
            for (QWidget *w : QApplication::topLevelWidgets())
                if (w->isVisible() && w->windowTitle().contains(QStringLiteral("fix időponthoz"))) {
                    w->grab().save(qEnvironmentVariable("ETER_FIX_SHOT") + "-dialog.png");
                    for (QPushButton *b : w->findChildren<QPushButton *>())
                        if (b->property("accent").toBool() && qEnvironmentVariableIsSet("ETER_FIX_APPLY")) {
                            std::printf("párbeszédablak: %s\n", qPrintable(b->text()));
                            b->click();
                        }
                }
            report("3,5 mp után");
        });
        const int deletes = qEnvironmentVariableIntValue("ETER_FIX_DELETE");
        if (deletes > 0) {
            // A fix pont előtti utolsó elem törlése 8 mp-enként (mintha kézzel törölnék), és az állapot utána.
            auto *t = new QTimer(&window);
            auto count = std::make_shared<int>(0);
            QObject::connect(t, &QTimer::timeout, &window, [&window, count, deletes, t] {
                std::printf("%d. törlés előtt: %s\n", *count + 1, qPrintable(window.fixDebug()));
                if (*count >= deletes) {
                    t->stop();
                    QApplication::exit(0);
                    return;
                }
                std::printf("   törölve: %s\n", qPrintable(window.deleteBeforeFixForTest()));
                ++*count;
                std::fflush(stdout);
            });
            t->start(8000);
        } else {
            const int exitMs = qEnvironmentVariableIntValue("ETER_FIX_EXIT") > 0 ? qEnvironmentVariableIntValue("ETER_FIX_EXIT") : 5000;
            if (exitMs > 5000) QTimer::singleShot(exitMs - 300, &window, [report] { report("a végén"); });
            QTimer::singleShot(exitMs, [] { QApplication::exit(0); });
        }
    }
    if (parser.isSet(fileTestOpt)) {
        // A fájlok másolata egy ideiglenes mappában; a 3. fájlt eltüntetjük, majd visszatesszük.
        static QTemporaryDir dir;
        const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        QVector<int> ids;
        QStringList copies;
        for (int n = 0; n < files.size(); ++n) {
            const QString to = dir.filePath(QStringLiteral("%1_%2").arg(n).arg(QFileInfo(files[n]).fileName()));
            QFile::copy(files[n], to);
            copies << to;
            eter::Decoder dec;
            if (!dec.open(to.toStdString())) continue;
            Item it;
            it.categoryId = cat;
            it.path = to;
            it.title = QFileInfo(files[n]).completeBaseName();
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        window.appendItems(ids);
        const QString victim = copies.value(2), parked = victim + QStringLiteral(".el");
        auto show = [&window](const char *when) {
            std::printf("%-34s hiányzik: [%s]\n", when, qPrintable(window.missingTitles().join(", ")));
            std::fflush(stdout);
        };
        QTimer::singleShot(2500, &window, [&window, show, victim, parked] {
            show("indulás után");
            QFile::rename(victim, parked);
            window.checkFilesNow();
        });
        QTimer::singleShot(4000, &window, [&window, show] {
            show("a 3. fájl eltávolítva");
            window.showMissingFiles();
        });
        QTimer::singleShot(5000, &window, [&window] {
            window.grab().save("missing-main.png");
            for (QWidget *w : QApplication::topLevelWidgets())
                if (w->isVisible() && w->windowTitle().contains(QStringLiteral("Hiányzó"))) w->grab().save("missing-dialog.png");
            window.scanLibraryFiles();
        });
        QTimer::singleShot(6500, &window, [&window, show, victim, parked] {
            for (QWidget *w : QApplication::topLevelWidgets())
                if (w->isVisible() && w->windowTitle().contains(QStringLiteral("hangtárban"))) {
                    w->grab().save("missing-library.png");
                    if (auto *l = w->findChild<QLabel *>()) std::printf("hangtár: %s\n", qPrintable(l->text()));
                }
            QFile::rename(parked, victim);
            window.checkFilesNow();
        });
        QTimer::singleShot(8000, &window, [show] {
            show("visszatéve");
            QApplication::exit(0);
        });
    }
    if (parser.isSet(clickTestOpt)) {
        // 1. fájl zene, 2. fájl szignál (nem zene), 3. fájl zene. Mix editor: a szignál alapból nem halkul;
        // kattintás a sávokban előhallgatást indít onnan, húzás nem. ETER_CLICK_AIR: utána adás automata módban.
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int jingle = db.addCategory(QStringLiteral("Szignál"), "jingle", "#ffb020");
        QVector<int> ids;
        for (int n = 0; n < files.size(); ++n) {
            eter::Decoder dec;
            if (!dec.open(files[n].toStdString())) continue;
            Item it;
            it.categoryId = n == 1 ? jingle : music;
            it.path = QFileInfo(files[n]).absoluteFilePath();
            it.title = QFileInfo(files[n]).completeBaseName();
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        window.appendItems(ids);
        auto &e = *window.engine();
        const eter::Engine::Channel chs[3] = {eter::Engine::Pfl, eter::Engine::Pfl2, eter::Engine::Pfl4};
        auto sources = [&e, chs] {
            QString s;
            for (int k = 0; k < 3; ++k) {
                auto &src = e.source(chs[k]);
                s += QStringLiteral(" %1:%2@%3").arg(k + 1).arg(src.playing() ? "szól" : "áll").arg(src.position() / 48000.0, 0, 'f', 1);
            }
            return s;
        };
        if (!qEnvironmentVariableIsSet("ETER_CLICK_AIR")) QTimer::singleShot(400, &window, [&window, sources] {
            for (QToolButton *b : window.findChildren<QToolButton *>())
                if (b->text() == QStringLiteral("Mix editor")) b->click();
            MixEditorPage *page = window.mixPage();
            for (QPushButton *b : page->findChildren<QPushButton *>())
                if (b->text() == QStringLiteral("3 elem") && !b->isChecked()) b->click();
            page->selectPair(0);
            QApplication::processEvents();
            MixTimeline *tl = page->timeline();
            for (int j = 0; j < tl->transitions(); ++j) {
                const MixParams &p = tl->params(j);
                std::printf("%d→%d: mix %.1f, kiúsztatás %.1f, a kimenő vége %.1f (hossza %.1f)\n", j + 1, j + 2, p.mixOutMs / 1000.0,
                            p.fadeOutMs / 1000.0, tl->outEndTrack(j) / 1000.0, tl->clipEnd(j) / 1000.0 - tl->clipStart(j) / 1000.0);
            }
            auto mouse = [tl](QPointF from, QPointF to) {
                QMouseEvent press(QEvent::MouseButtonPress, from, tl->mapToGlobal(from), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(tl, &press);
                if (to != from) {
                    QMouseEvent move(QEvent::MouseMove, to, tl->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
                    QApplication::sendEvent(tl, &move);
                }
                QMouseEvent release(QEvent::MouseButtonRelease, to, tl->mapToGlobal(to), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(tl, &release);
            };
            auto steps = std::make_shared<QVector<std::function<void()>>>();
            // a) kattintás a 2. sávban (a szignál), a közepén
            steps->append([tl, mouse, sources] {
                const qint64 t = (tl->clipStart(1) + tl->clipEnd(1)) / 2;
                const QPointF at(tl->xAt(t), tl->laneRect(1).center().y());
                std::printf("kattintás a 2. sávban, %.1f mp-nél:", t / 1000.0);
                mouse(at, at);
                std::printf("%s\n", qPrintable(sources()));
            });
            steps->append([sources, tl] { std::printf("  0,6 mp múlva:%s  lejátszófej: %.1f mp\n", qPrintable(sources()), tl->playhead() / 1000.0); });
            // b) kattintás az 1. sáv elején (üres hely is számít)
            steps->append([tl, mouse, sources] {
                const qint64 t = tl->clipStart(0) + 1000;
                const QPointF at(tl->xAt(t), tl->laneRect(0).top() + 8);
                std::printf("kattintás az 1. sávban, %.1f mp-nél:", t / 1000.0);
                mouse(at, at);
                std::printf("%s\n", qPrintable(sources()));
            });
            steps->append([sources, tl] { std::printf("  0,6 mp múlva:%s  lejátszófej: %.1f mp\n", qPrintable(sources()), tl->playhead() / 1000.0); });
            // c) a gomb továbbra is működik: leállít, majd indít
            steps->append([page, sources] {
                for (QPushButton *b : page->findChildren<QPushButton *>())
                    if (b->text() == QStringLiteral("Leállítás")) b->click();
                std::printf("gomb (leállítás):%s\n", qPrintable(sources()));
            });
            steps->append([page, sources] {
                for (QPushButton *b : page->findChildren<QPushButton *>())
                    if (b->text() == QStringLiteral("Előhallgatás")) b->click();
                std::printf("gomb (előhallgatás):%s\n", qPrintable(sources()));
            });
            steps->append([page, sources] {
                std::printf("  0,6 mp múlva:%s\n", qPrintable(sources()));
                for (QPushButton *b : page->findChildren<QPushButton *>())
                    if (b->text() == QStringLiteral("Leállítás")) b->click();
            });
            // d) húzás: a mix pont változik, előhallgatás nem indul
            steps->append([tl, mouse, sources] {
                const double before = tl->params(0).mixOutMs / 1000.0;
                const QPointF from = tl->handlePos(MixTimeline::Block, 0);
                mouse(from, from + QPointF(-40, 0));
                std::printf("húzás: mix %.1f → %.1f mp;%s\n", before, tl->params(0).mixOutMs / 1000.0, qPrintable(sources()));
            });
            // e) 2 képpontos remegés még kattintás
            steps->append([tl, mouse, sources] {
                const double before = tl->params(0).mixOutMs / 1000.0;
                const QPointF from = tl->handlePos(MixTimeline::Block, 0);
                mouse(from, from + QPointF(2, 1));
                std::printf("remegő kattintás az elemen: mix %.1f → %.1f mp;%s\n", before, tl->params(0).mixOutMs / 1000.0, qPrintable(sources()));
            });
            steps->append([sources] { std::printf("  0,6 mp múlva:%s\n", qPrintable(sources())); QApplication::exit(0); });
            auto *run = new QTimer(tl);
            auto idx = std::make_shared<int>(0);
            QObject::connect(run, &QTimer::timeout, tl, [steps, idx, run] {
                if (*idx < steps->size()) (*steps)[(*idx)++]();
                else run->stop();
            });
            run->start(600);
        });
        if (qEnvironmentVariableIsSet("ETER_CLICK_AIR")) {
            // Adás: a szignál a mix pontnál nem halkul, a 3. elem alatta indul.
            window.setMode(MainWindow::Auto);
            QTimer::singleShot(300, &window, [&window] { window.next(); });
            auto *sampler = new QTimer(&window);
            auto t0 = std::make_shared<qint64>(QDateTime::currentMSecsSinceEpoch());
            QObject::connect(sampler, &QTimer::timeout, &window, [&window, t0] {
                auto &e = *window.engine();
                std::printf("  %5.1f s  %s  halkul: P1 %d, P2 %d\n", (QDateTime::currentMSecsSinceEpoch() - *t0) / 1000.0, qPrintable(window.debugState()),
                            e.source(eter::Engine::Player1).fading(), e.source(eter::Engine::Player2).fading());
                std::fflush(stdout);
            });
            sampler->start(1000);
            QTimer::singleShot(qEnvironmentVariableIntValue("ETER_CLICK_AIR") * 1000, [] { QApplication::exit(0); });
        }
    }
    if (parser.isSet(countTestOpt)) {
        // Visszaszámláló: az első elem (12 mp) utolsó 10 másodperce. ETER_COUNT_AUTO: automata mód, mix ponttal 8 mp-nél.
        const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        QVector<int> ids;
        for (const QString &f : files) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = cat;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QFileInfo(f).completeBaseName();
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        window.appendItems(ids);
        const bool autoMode = !qEnvironmentVariable("ETER_COUNT_AUTO").isEmpty();
        if (autoMode) {
            const QVector<Entry> en = db.pendingEntries();
            Transition t;
            t.fromEntryId = en[0].id;
            t.toEntryId = en[1].id;
            t.mixOutMs = 8000;
            t.outEndMs = 10000;
            t.fadeOutMs = 2000;
            t.fadeOutCurve = "scurve";
            db.saveTransition(t);
            emit window.mixPage()->mixSaved({});
        }
        window.setMode(autoMode ? MainWindow::Auto : MainWindow::Assist);
        auto t0 = std::make_shared<qint64>(0);
        QTimer::singleShot(300, &window, [&window, t0] {
            *t0 = QDateTime::currentMSecsSinceEpoch();
            window.next();
        });
        auto last = std::make_shared<QString>(QStringLiteral("-"));
        auto *sampler = new QTimer(&window);
        QObject::connect(sampler, &QTimer::timeout, &window, [&window, t0, last] {
            if (!*t0) return;
            const QString now = window.countdownText();
            if (now != *last) {
                std::printf("  %5.2f s  %s\n", (QDateTime::currentMSecsSinceEpoch() - *t0) / 1000.0,
                            now.isEmpty() ? "(nincs visszaszámláló)" : qPrintable(now));
                std::fflush(stdout);
                *last = now;
            }
        });
        sampler->start(20);
        QTimer::singleShot(300 + 5000, &window, [&window] {
            window.grab().save("countdown.png");
            // A visszaszámláló helyén kattintva az alatta lévő elem kapja meg (nem kattintható).
            for (QWidget *w : window.findChildren<QWidget *>())
                if (w->accessibleName() == QLatin1String("countdown")) {
                    const QPoint g = w->mapToGlobal(w->rect().center());
                    QWidget *under = QApplication::widgetAt(g);
                    std::printf("  a visszaszámláló közepén lévő elem: %s (%s)\n", under ? under->metaObject()->className() : "semmi",
                                under == w ? "a visszaszámláló – HIBA" : "nem a visszaszámláló");
                    std::printf("  egéresemények átengedve: %d, fókuszálható: %d\n", w->testAttribute(Qt::WA_TransparentForMouseEvents),
                                w->focusPolicy() != Qt::NoFocus);
                }
        });
        QTimer::singleShot(300 + 14000, [] { QApplication::exit(0); });
    }
    if (parser.isSet(serveTestOpt)) {
        // Playout oldal: a, hirek, b, c, d a playlistben; távoli szerkesztés a „teszt” jelszóval; „a” szól.
        const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        QVector<int> ids;
        for (const QString &f : files) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = cat;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QFileInfo(f).completeBaseName();
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        for (int i = 0; i < qEnvironmentVariableIntValue("ETER_SERVE_MUSIC"); ++i) {
            Item it;
            it.categoryId = cat;
            it.path = QStringLiteral("/tmp/zene/szam-%1.wav").arg(i);
            it.title = QStringLiteral("Szám %1").arg(i);
            it.artist = QStringLiteral("Előadó %1").arg(i % 60);
            it.durationMs = 180000 + (i * 7919) % 90000;
            db.addItem(it);
        }
        db.notifyItemsChanged();
        window.appendItems(ids);
        for (int i = 0; i < qEnvironmentVariableIntValue("ETER_SERVE_REQUESTS"); ++i) {
            const Item it = db.item(ids.value(0) + 5 + i);
            WebRequest r;
            r.remoteId = 100 + i;
            r.itemId = it.id;
            r.title = it.title;
            r.artist = it.artist;
            r.requestedAt = QDateTime::currentSecsSinceEpoch();
            r.status = QStringLiteral("pending");
            db.addWebRequest(r);
        }
        if (const QString dir = qEnvironmentVariable("ETER_SERVE_STUDIO"); !dir.isEmpty()) {
            auto *l = new QTimer(&window);                  // a „Távoli élő” kapcsoló a stúdióban
            QObject::connect(l, &QTimer::timeout, &window, [dir, &window] { window.setRemoteLiveForTest(QFile::exists(dir + QStringLiteral("/elo")));
                if (auto *d = window.findChild<QDialog *>(QStringLiteral("remoteStopDialog")); d && d->isVisible() && QFile::remove(dir + QStringLiteral("/visszavon"))) d->reject();
            });
            if (const auto walls = db.cartwalls(); !walls.isEmpty() && !db.items().isEmpty()) {
                Cart c;
                c.slot = 0;
                c.itemId = db.items().first().id;
                c.label = QStringLiteral("Taps & nevetés");
                c.durationMs = 3000;
                db.setCart(walls.first().id, c);
            }
            l->start(100);
            // A stúdióban is dolgoznak: jelre új sor az első sémába, átállított szabály, új heti rács.
            auto *t = new QTimer(&window);
            QObject::connect(t, &QTimer::timeout, &window, [t, dir, &db, cat] {
                if (!QFile::exists(dir + QStringLiteral("/studio"))) return;
                t->stop();
                for (const Clock &c : db.clocks())
                    if (c.name == QLatin1String("Reggel")) {
                        ClockSlot s;
                        s.clockId = c.id;
                        s.type = "category";
                        s.categoryId = cat;
                        s.count = 7;
                        db.addSlot(s);
                    }
                db.setSetting("artist_separation_min", "77");
                db.setSetting("smart_max_overlap_ms", "6500");
                for (const AdCampaign &c : db.adCampaigns())
                    if (!c.spots.isEmpty())
                        for (int i = 0; i < 4; ++i) {
                            QSqlQuery q;
                            q.exec(QStringLiteral("INSERT INTO ad_plays (campaign_id, item_id, aired_at) VALUES (%1, %2, %3)").arg(c.id).arg(c.spots.first())
                                       .arg(eter::now().date().startOfDay().toSecsSinceEpoch() + 3600 * (i + 1)));
                        }
                emit db.clocksChanged();
                QFile f(dir + QStringLiteral("/studio-kesz"));
                f.open(QIODevice::WriteOnly);
            });
            t->start(100);
        }
        QSettings st;
        const QByteArray salt = remote::newSalt();
        st.setValue("remote/enabled", true);
        st.setValue("remote/port", qEnvironmentVariableIsSet("ETER_REMOTE_PORT") ? qEnvironmentVariableIntValue("ETER_REMOTE_PORT") : 7399);
        st.setValue("remote/salt", salt.toBase64());
        st.setValue("remote/key", remote::deriveKey(salt, QStringLiteral("teszt")).toBase64());
        // ETER_SERVE_USERS: „név:jelszó:jog,jog;…”; ETER_SERVE_UPLOADDIR: a feltöltések mappája.
        {
            QVector<remote::User> users;
            for (const QString &spec : qEnvironmentVariable("ETER_SERVE_USERS").split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
                const QStringList p = spec.split(QLatin1Char(':'));
                if (p.size() < 2) continue;
                remote::User u;
                u.name = p[0];
                u.salt = remote::newSalt();
                u.key = remote::deriveKey(u.salt, p[1]);
                if (p.size() > 2) u.perms = p[2].split(QLatin1Char(','), Qt::SkipEmptyParts);
                users << u;
            }
            remote::saveUsers(users);
            if (qEnvironmentVariableIsSet("ETER_SERVE_UPLOADDIR")) st.setValue("remote/uploadDir", qEnvironmentVariable("ETER_SERVE_UPLOADDIR"));
            else st.remove("remote/uploadDir");
        }
        window.configureRemote();
        std::printf("playout: %s\n", qPrintable(window.remoteStatus()));
        std::fflush(stdout);
        window.setMode(!qEnvironmentVariable("ETER_SERVE_AUTO").isEmpty() ? MainWindow::Auto : MainWindow::Assist);
        QTimer::singleShot(300, &window, [&window] { window.next(); });
        const int secs = qEnvironmentVariableIsSet("ETER_SERVE_SECS") ? qEnvironmentVariableIntValue("ETER_SERVE_SECS") : 20;
        QTimer::singleShot(secs * 1000, &window, [&window, &db] {
            if (const QString shot = qEnvironmentVariable("ETER_REMOTELOG_SHOT"); !shot.isEmpty()) {
                RemoteLogDialog dlg(&window);
                dlg.show();
                QApplication::processEvents();
                dlg.grab().save(shot);
            }
            std::printf("playout: végső állapot: %s\n", qPrintable(window.debugState()));
            QSqlQuery q("SELECT t.from_entry_id, t.to_entry_id, t.mix_out_ms FROM transitions t");
            while (q.next()) std::printf("playout: átmenet %d → %d, mix %d ms\n", q.value(0).toInt(), q.value(1).toInt(), q.value(2).toInt());
            QSqlQuery o("SELECT i.title, e.overlay_offset_ms FROM playlist_entries e JOIN items i ON i.id = e.item_id WHERE e.overlay_offset_ms IS NOT NULL");
            while (o.next()) std::printf("playout: ráfektetve: %s (%d ms)\n", qPrintable(o.value(0).toString()), o.value(1).toInt());
            QSqlQuery u("SELECT i.id, i.title, c.kind, i.file_path, i.duration_ms FROM items i JOIN categories c ON c.id = i.category_id "
                        "WHERE i.file_path LIKE '%Eter-feltoltesek%' OR i.file_path LIKE '%feltolt%'");
            while (u.next()) std::printf("playout: feltöltött elem %d: %s (%s) %s, %d ms\n", u.value(0).toInt(), qPrintable(u.value(1).toString()),
                                         qPrintable(u.value(2).toString()), qPrintable(u.value(3).toString()), u.value(4).toInt());
            Q_UNUSED(db);
            std::fflush(stdout);
            QApplication::exit(0);
        });
    }
    if (parser.isSet(fillTestOpt)) {
        // Hosszú (12 inches, 5–8,5 perces) számok a felhasználói óraséma szerint: :00 Station ID, zene, :30 Station ID,
        // zene. ETER_FILL_MODE: count (5 darab), fit (legfeljebb 5, amennyi elfér), fill (kitöltés a fix pontig).
        // Kiírja, mennyivel tér el a :30 és a következő :00 a tervezett időtől (24 óra).
        const QString mode = qEnvironmentVariable("ETER_FILL_MODE", "fill");
        const int music = db.addCategory(QStringLiteral("12 Inches"), "music", "#5cb0ff");
        const int jingle = db.addCategory(QStringLiteral("Station ID"), "jingle", "#ff9fb0");
        db.beginBatch();
        auto *rng = QRandomGenerator::global();
        for (int i = 0; i < 400; ++i) {
            Item it;
            it.categoryId = music;
            it.path = QStringLiteral("/zene/12inch-%1.mp3").arg(i);
            it.title = QStringLiteral("Mix %1").arg(i);
            it.artist = QStringLiteral("Előadó %1").arg(i % 120);
            it.durationMs = 300000 + rng->bounded(210000);
            db.addItem(it);
        }
        for (int i = 0; i < 4; ++i) {
            Item it;
            it.categoryId = jingle;
            it.path = QStringLiteral("/zene/id-%1.mp3").arg(i);
            it.title = QStringLiteral("Station ID %1").arg(i);
            it.durationMs = 60000 + i * 2000;
            db.addItem(it);
        }
        db.endBatch();
        db.notifyItemsChanged();
        const int clock = db.addClock(QStringLiteral("12Inches"), "#5cb0ff");
        for (int half = 0; half < 2; ++half) {
            ClockSlot s;
            s.clockId = clock;
            s.type = "category";
            s.categoryId = jingle;
            s.fixedOffsetS = half * 1800;
            db.addSlot(s);
            s = ClockSlot();
            s.clockId = clock;
            s.categoryId = music;
            if (mode == QLatin1String("fill")) s.type = "fill";
            else { s.type = "category"; s.count = 5; s.upToFit = mode == QLatin1String("fit"); }
            db.addSlot(s);
        }
        for (int d = 0; d < 7; ++d)
            for (int h = 0; h < 24; ++h) db.setGrid(d, h, clock);
        if (qEnvironmentVariableIsSet("ETER_FILL_TOL")) db.setSetting("fill_tolerance_s", qEnvironmentVariable("ETER_FILL_TOL"));
        if (qEnvironmentVariableIsSet("ETER_FILL_SHOT")) {
            // Az óraséma-szerkesztő: túlcsordulás-figyelmeztetés, majd a javítás gomb.
            window.resize(1440, 1000);
            window.schedulerPage()->refreshAll();
            for (QToolButton *b : window.findChildren<QToolButton *>())
                if (b->text() == TR("Ütemező")) b->click();
            QTimer::singleShot(500, &window, [&window, &db, clock] {
                window.grab().save("fill_before.png");
                for (QPushButton *b : window.schedulerPage()->findChildren<QPushButton *>())
                    if (b->text() == TR("Javítás: kitöltés a fix pontig") && b->isVisible()) {
                        std::printf("javítás gomb látszik, megnyomva\n");
                        b->click();
                    }
                QStringList types;
                for (const ClockSlot &s : db.clockSlots(clock)) types << s.type + (s.upToFit ? "/fit" : "");
                std::printf("sorok javítás után: %s\n", qPrintable(types.join(", ")));
                QTimer::singleShot(400, &window, [&window] {
                    window.grab().save("fill_after.png");
                    QApplication::exit(0);
                });
            });
            return app.exec();
        }
        Scheduler sched(&db);
        const QDateTime from(eter::now().date().addDays(1), QTime(0, 0));
        const GenerateResult res = sched.generate(from, 24, true);
        // Eltérések: a fix pontig tervezett idő és a fix pont között (pozitív: túlcsordul, negatív: üres idő marad).
        QMap<int, QVector<const Entry *>> byHour;
        const QVector<Entry> en = db.pendingEntries();
        for (const Entry &e : en) byHour[e.playlistKey] << &e;
        QVector<qint64> diffs;
        int songs = 0;
        for (auto it = byHour.begin(); it != byHour.end(); ++it) {
            qint64 t = 0;
            for (const Entry *e : it.value()) {
                if (e->fixedStartS > 0) diffs << t - qint64(e->fixedStartS) * 1000;
                if (e->fixedStartS >= 0) t = std::max(t, qint64(e->fixedStartS) * 1000);
                t += e->item.airMs();
                if (e->item.kind == QLatin1String("music")) ++songs;
            }
            diffs << t - 3600000;                          // az óra vége (a következő :00)
        }
        std::sort(diffs.begin(), diffs.end(), [](qint64 a, qint64 b) { return std::llabs(a) < std::llabs(b); });
        qint64 within15 = 0, within60 = 0, sumAbs = 0;
        for (qint64 d : diffs) {
            within15 += std::llabs(d) <= 15000;
            within60 += std::llabs(d) <= 60000;
            sumAbs += std::llabs(d);
        }
        std::printf("mód: %s · %d óra, %d zene · fix pontok: %d\n", qPrintable(mode), res.hours, songs, int(diffs.size()));
        std::printf("  ±15 mp-en belül: %lld · ±60 mp-en belül: %lld · átlagos eltérés: %.1f mp · legrosszabb: %+.1f mp\n",
                    (long long)within15, (long long)within60, diffs.isEmpty() ? 0.0 : sumAbs / 1000.0 / diffs.size(),
                    diffs.isEmpty() ? 0.0 : diffs.last() / 1000.0);
        QStringList sample;
        for (int i = 0; i < std::min<int>(8, diffs.size()); ++i) sample << QString::number(diffs[diffs.size() - 1 - i] / 1000.0, 'f', 1);
        std::printf("  a legnagyobb eltérések (mp): %s\n", qPrintable(sample.join(", ")));
        std::fflush(stdout);
        QTimer::singleShot(0, &window, [] { QApplication::exit(0); });
    }
    if (parser.isSet(freshTestOpt)) {
        // Frissen importált fájl kézzel a playlistbe, adás közben (hibakereséshez). Fájlok: az első zene (előre a
        // hangtárban, ez szól), a többit az importáló ablakon át a „Hírek” kategóriába hozza be, és a szóló elem után
        // szúrja be (ETER_IMP_HOW: append = a playlist végére, player = a C lejátszóra ejtve, alapból a szóló után).
        const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int news = db.addCategory(QStringLiteral("Hírek"), "news", "#ff8f85");
        Item first;
        first.categoryId = cat;
        first.path = QFileInfo(files[0]).absoluteFilePath();
        first.title = QStringLiteral("Zene");
        {
            eter::Decoder dec;
            if (dec.open(files[0].toStdString())) first.durationMs = dec.durationFrames() * 1000 / eter::kRate;
        }
        QVector<int> pre{db.addItem(first)};
        // ETER_IMP_PRE=n: az első n fájl előre a hangtárban és a playlistben (zene), a többi importálva.
        const int npre = std::max(1, qEnvironmentVariableIntValue("ETER_IMP_PRE"));
        for (int i = 1; i < npre && i < files.size(); ++i) {
            Item it = first;
            it.path = QFileInfo(files[i]).absoluteFilePath();
            it.title = QFileInfo(files[i]).completeBaseName();
            eter::Decoder dec;
            if (dec.open(files[i].toStdString())) it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            pre << db.addItem(it);
        }
        db.notifyItemsChanged();
        window.appendItems(pre);
        window.setMode(qEnvironmentVariable("ETER_IMP_MODE") == QLatin1String("assist") ? MainWindow::Assist : MainWindow::Auto);
        if (!qEnvironmentVariableIsSet("ETER_IMP_IDLE")) QTimer::singleShot(300, &window, [&window] { window.next(); });
        const QStringList rest = files.mid(std::max(1, qEnvironmentVariableIntValue("ETER_IMP_PRE")));
        const QString how = qEnvironmentVariable("ETER_IMP_HOW");
        QTimer::singleShot(1500, &window, [&window, rest, news, how] {
            if (qEnvironmentVariableIsSet("ETER_IMP_TAB"))
                for (QToolButton *b : window.findChildren<QToolButton *>())
                    if (b->text() == qEnvironmentVariable("ETER_IMP_TAB")) b->click();
            window.library()->importPaths(rest, [&window, how](const QVector<int> &ids) {
                std::printf("importálva: %d elem · %s\n", int(ids.size()), qPrintable(window.debugState()));
                std::fflush(stdout);
                if (how == QLatin1String("none")) return;     // kézzel (például xdotool-lal) húzza be
                if (how == QLatin1String("append")) window.appendItems(ids);
                else if (how == QLatin1String("player")) {
                    window.appendItems(ids);
                } else window.appendItems(ids, qEnvironmentVariableIsSet("ETER_IMP_AT") ? qEnvironmentVariableIntValue("ETER_IMP_AT") : 1);
                std::printf("beszúrva: %s\n", qPrintable(window.debugState()));
                std::fflush(stdout);
            });
            QTimer::singleShot(300, &window, [news] {
                for (QWidget *w : QApplication::topLevelWidgets()) {
                    auto *dlg = qobject_cast<ImportDialog *>(w);
                    if (!dlg) continue;
                    auto *combo = dlg->findChild<QComboBox *>();
                    combo->setCurrentIndex(combo->findData(news));
                    for (QPushButton *b : dlg->findChildren<QPushButton *>())
                        if (b->isEnabled() && b->text() == TR("Importálás")) b->click();
                }
            });
        });
        auto *sampler = new QTimer(&window);
        QObject::connect(sampler, &QTimer::timeout, &window, [&window] {
            static int k = 0;
            std::printf("  %4.1f s  %s\n", ++k * 0.5, qPrintable(window.debugState()));
            std::fflush(stdout);
        });
        sampler->start(500);
        QTimer::singleShot(qEnvironmentVariableIntValue("ETER_IMP_SECS") > 0 ? qEnvironmentVariableIntValue("ETER_IMP_SECS") * 1000 : 30000,
                           &window, [] { QApplication::exit(0); });
    }
    if (parser.isSet(envTestOpt)) {
        // Hangerőgörbe: (1) a Mix editorban egérrel két pont a hírek szignálon (eleje 0 dB, a többi −12 dB), mentés;
        // (2) adásban a lejátszó csúcsszintje követi-e; (3) az elemszerkesztőben egy pont törlése és mentése.
        // Fájlok: zene szignál zene.
        const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int jcat = db.addCategory(QStringLiteral("Hírek"), "news", "#ff8f85");
        QVector<int> ids;
        for (int i = 0; i < files.size(); ++i) {
            eter::Decoder dec;
            if (!dec.open(files[i].toStdString())) continue;
            Item it;
            it.categoryId = i == 1 ? jcat : cat;
            it.path = QFileInfo(files[i]).absoluteFilePath();
            it.title = i == 1 ? QStringLiteral("Hírek szignál") : QFileInfo(files[i]).completeBaseName();
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        window.appendItems(ids);
        const QVector<Entry> en = db.pendingEntries();
        QTimer::singleShot(400, &window, [&window, &db, en, ids] {
            // A Mix editor: a szignál → zene átmenet; a szignál az első sáv.
            for (QToolButton *b : window.findChildren<QToolButton *>())
                if (b->text() == TR("Mix editor")) b->click();
            window.mixPage()->selectEntries(en[1].id, en[2].id);
            QApplication::processEvents();
            MixTimeline *t = window.mixPage()->timeline();
            for (QPushButton *b : window.mixPage()->findChildren<QPushButton *>())
                if (b->text() == TR("Hangerőgörbe")) b->setChecked(true);
            QApplication::processEvents();
            auto mouse = [t](QEvent::Type type, QPointF pt, Qt::MouseButton b, Qt::MouseButtons bs) {
                QMouseEvent ev(type, pt, t->mapToGlobal(pt), b, bs, Qt::NoModifier);
                QApplication::sendEvent(t, &ev);
            };
            const QRectF lane = t->laneRect(0);
            const double y0 = lane.top() + 30;                     // a 0 dB-es vonal
            const double x1 = t->xAt(t->clipStart(0) + 1500 - t->cue(0)), x2 = t->xAt(t->clipStart(0) + 2500 - t->cue(0));
            mouse(QEvent::MouseButtonPress, {x1, y0 + 20}, Qt::LeftButton, Qt::LeftButton);   // 1. pont: a görbén marad (0 dB)
            mouse(QEvent::MouseButtonRelease, {x1, y0 + 20}, Qt::LeftButton, Qt::NoButton);
            mouse(QEvent::MouseButtonPress, {x2, y0}, Qt::LeftButton, Qt::LeftButton);         // 2. pont, lehúzva −12 dB-re
            const double yTarget = y0 + 12.0 / 40.0 * ((lane.bottom() - 8) - y0);
            mouse(QEvent::MouseMove, {x2, y0 + 10}, Qt::NoButton, Qt::LeftButton);
            mouse(QEvent::MouseMove, {x2, yTarget}, Qt::NoButton, Qt::LeftButton);
            mouse(QEvent::MouseButtonRelease, {x2, yTarget}, Qt::LeftButton, Qt::NoButton);
            // Egy harmadik pont, majd törlése jobb gombbal
            const double x3 = t->xAt(t->clipStart(0) + 3500 - t->cue(0));
            mouse(QEvent::MouseButtonPress, {x3, y0}, Qt::LeftButton, Qt::LeftButton);
            mouse(QEvent::MouseButtonRelease, {x3, y0}, Qt::LeftButton, Qt::NoButton);
            const int before = t->envelope(0).size();
            const double y3 = y0 + 12.0 / 40.0 * ((lane.bottom() - 8) - y0);
            mouse(QEvent::MouseButtonPress, {x3, y3}, Qt::RightButton, Qt::RightButton);
            std::printf("Mix editor görbe: %s (törlés előtt %d pont)\n", qPrintable(env::toString(t->envelope(0))), before);
            window.grab().save("env_mix.png");
            for (QPushButton *b : window.mixPage()->findChildren<QPushButton *>())
                if (b->text() == TR("Mentés")) b->click();
            std::printf("mentve az elemhez: „%s”\n", qPrintable(db.item(ids[1]).volumeEnv));
            QSqlQuery q("SELECT COUNT(*) FROM transitions");
            q.next();
            std::printf("mentett átmenetek (a görbe nem tesz egyedi mixet): %d\n", q.value(0).toInt());
            for (QToolButton *b : window.findChildren<QToolButton *>())
                if (b->text() == TR("Adás")) b->click();
            window.setMode(MainWindow::Auto);
            window.next();
            QTimer::singleShot(300, &window, [&window] { window.next(); });   // rögtön a szignál
        });
        // Adásban: a szignál csúcsszintje 0,5 mp-enként (a szinusz −27 dB-es).
        auto *e = window.engine();
        auto st = std::make_shared<QStringList>();
        auto *sampler = new QTimer(&window);
        QObject::connect(sampler, &QTimer::timeout, &window, [e, st, &window] {
            const QString s = window.debugState();
            for (auto ch : {eter::Engine::Player1, eter::Engine::Player2, eter::Engine::Player3}) {
                auto &src = e->source(ch);
                float l, r;
                src.takePeaks(l, r);
                if (!src.playing()) continue;
                const QString path = QString::fromStdString(src.path());
                if (!path.contains("jingle")) continue;
                const double pos = src.position() / double(eter::kRate);
                st->append(QStringLiteral("%1 s: %2 dB").arg(pos, 0, 'f', 1).arg(l > 0 ? 20 * std::log10(l) : -99, 0, 'f', 1));
            }
        });
        sampler->start(500);
        QTimer::singleShot(9000, &window, [st, &window, &db, ids] {
            std::printf("a szignál szintje adásban:\n  %s\n", qPrintable(st->join("\n  ")));
            // Elemszerkesztő: a görbe ott is látszik; a második pont törlése dupla kattintással, mentés.
            ItemEditorDialog *dlg = window.openItemEditor(ids[1]);
            QTimer::singleShot(1500, dlg, [dlg, &db, ids] {
                dlg->setEnvelopeEditing(true);
                QApplication::processEvents();
                MarkerWave *w = dlg->wave();
                std::printf("elemszerkesztő görbe: %s\n", qPrintable(env::toString(w->envelope())));
                dlg->grab().save("env_item.png");
                const QPointF pt = w->envPointPos(1);
                QMouseEvent dc(QEvent::MouseButtonDblClick, pt, w->mapToGlobal(pt), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(w, &dc);
                dlg->save();
                std::printf("az elemszerkesztőben törölve, mentve: „%s”\n", qPrintable(db.item(ids[1]).volumeEnv));
                QApplication::exit(0);
            });
        });
    }
    if (parser.isSet(dbTestOpt)) {
        // Adatbázis export és import: export → módosítás → hibás fájlok elutasítása → import előkészítése →
        // újraindulás (ETER_DBTEST_RELAUNCH: az új példány argumentumai). Az eredményt a hívó ellenőrzi.
        const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        QVector<int> ids;
        for (const QString &f : files) {
            Item it;
            it.categoryId = cat;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QFileInfo(f).completeBaseName();
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        window.appendItems(ids);
        auto count = [] {
            QSqlQuery q("SELECT COUNT(*) FROM items");
            return q.next() ? q.value(0).toInt() : -1;
        };
        const QString dir = qEnvironmentVariable("ETER_DBTEST_DIR", QDir::tempPath());
        const QString exp = dir + QStringLiteral("/export 'próba'.sqlite");
        QString err;
        const bool ok = window.exportDatabaseTo(exp, &err);
        std::printf("export: %s · %lld bájt · elemek: %d %s\n", ok ? "ok" : "HIBA", (long long)QFileInfo(exp).size(), count(), qPrintable(err));
        std::printf("összegzés: %s\n", qPrintable(window.databaseSummary().replace('\n', " | ")));
        Item extra;
        extra.categoryId = cat;
        extra.path = QStringLiteral("/nincs/ilyen.mp3");
        extra.title = QStringLiteral("csak a régiben");
        db.addItem(extra);
        std::printf("módosítás után elemek: %d\n", count());
        // Hibás fájlok
        QFile bad(dir + QStringLiteral("/nem-adatbazis.sqlite"));
        if (bad.open(QIODevice::WriteOnly)) {
            bad.write("ez csak szöveg");
            bad.close();
        }
        QString e1, e2;
        const bool r1 = window.stageDatabaseImport(bad.fileName(), &e1);
        std::printf("szövegfájl importja: %s (%s)\n", r1 ? "ELFOGADVA" : "elutasítva", qPrintable(e1.replace('\n', ' ')));
        const QString newer = dir + QStringLiteral("/ujabb.sqlite");
        QFile::copy(exp, newer);
        {
            QSqlDatabase n = QSqlDatabase::addDatabase("QSQLITE", "newer");
            n.setDatabaseName(newer);
            n.open();
            QSqlQuery(n).exec(QStringLiteral("PRAGMA user_version = 99"));
            n.close();
        }
        QSqlDatabase::removeDatabase("newer");
        const bool r2 = window.stageDatabaseImport(newer, &e2);
        std::printf("újabb séma importja: %s (%s)\n", r2 ? "ELFOGADVA" : "elutasítva", qPrintable(e2.replace('\n', ' ')));
        const QString older = qEnvironmentVariable("ETER_DBTEST_OLD");
        if (!older.isEmpty()) {
            QString e4;
            const bool r4 = window.stageDatabaseImport(older, &e4);
            std::printf("régi (0.18-as) adatbázis importja: %s %s\n", r4 ? "elfogadva" : "ELUTASÍTVA", qPrintable(e4));
            QFile::remove(db.path() + ".import");
        }
        QString backup, e3;
        const bool staged = window.stageDatabaseImport(exp, &e3, &backup);
        std::printf("import előkészítve: %s · biztonsági mentés: %s (%lld bájt) %s\n", staged ? "ok" : "HIBA",
                    qPrintable(QFileInfo(backup).fileName()), (long long)QFileInfo(backup).size(), qPrintable(e3));
        std::printf("várakozó fájl: %s\n", QFile::exists(db.path() + ".import") ? "van" : "NINCS");
        std::fflush(stdout);
        const QString again = qEnvironmentVariable("ETER_DBTEST_RELAUNCH");
        QTimer::singleShot(500, &window, [&window, again] {
            if (again.isEmpty()) QApplication::exit(0);
            else window.relaunch(QProcess::splitCommand(again));
        });
        if (qEnvironmentVariableIsSet("ETER_DBTEST_MODAL"))
            QTimer::singleShot(0, &window, [&window] {
                // Mint a valóságban: az újraindítás a nyitott (modális) Beállítások ablakból indul.
                SettingsDialog dlg(&window);
                dlg.exec();
                std::printf("a Beállítások ablak bezárult\n");
            });
    }
    if (parser.isSet(threeTestOpt)) {
        // Fájlok: zene1 jingle zene2 zene3 [vt]. Zene1 → jingle: a zene1 a mix pont után még 3 mp-ig kiúszik; a jingle
        // 2 mp után átad a zene2-nek (nem zene: teljes hangerővel szól tovább). Így egy ideig mindhárom lejátszó szól.
        // Zene2 → zene3: mentett mix 2 mp-nél és voice track; automatikus mixnél (ETER_MIX=auto) a mentett időzítés nem
        // érvényes, a voice track igen. ETER_THREE_MODE=assist: kézi indítás (Következő) a mix pontoknál.
        const bool assist = qEnvironmentVariable("ETER_THREE_MODE") == QLatin1String("assist");
        const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int jcat = db.addCategory(QStringLiteral("Szignál"), "jingle", "#f2c94c");
        const int vcat = db.addCategory(QStringLiteral("Felvezetés"), "voicetrack", "#f472b6");
        QVector<int> ids;
        int vtItem = 0;
        for (int i = 0; i < files.size(); ++i) {
            eter::Decoder dec;
            if (!dec.open(files[i].toStdString())) continue;
            Item it;
            it.categoryId = i == 1 ? jcat : i == 4 ? vcat : cat;
            it.path = QFileInfo(files[i]).absoluteFilePath();
            it.title = QFileInfo(files[i]).completeBaseName();
            it.artist = i == 1 ? QString() : QStringLiteral("Előadó %1").arg(i + 1);
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            const int id = db.addItem(it);
            if (i == 4) vtItem = id; else ids << id;
        }
        db.notifyItemsChanged();
        window.appendItems(ids);
        const QVector<Entry> en = db.pendingEntries();
        if (en.size() < 4) { std::printf("kevés fájl\n"); return 1; }
        Transition t1;
        t1.fromEntryId = en[0].id;
        t1.toEntryId = en[1].id;
        t1.mixOutMs = 5000;
        t1.outEndMs = 8000;
        t1.fadeOutMs = 3000;
        db.saveTransition(t1);
        Transition t2;
        t2.fromEntryId = en[1].id;
        t2.toEntryId = en[2].id;
        t2.mixOutMs = 2000;
        t2.fadeOutMs = 0;                                 // a jingle a saját végéig szól
        db.saveTransition(t2);
        Transition t3;
        t3.fromEntryId = en[2].id;
        t3.toEntryId = en[3].id;
        t3.mixOutMs = 2000;
        t3.fadeOutMs = 1000;
        t3.vtItemId = vtItem;
        t3.vtOffsetMs = 0;
        t3.vtDuckDb = -9;
        db.saveTransition(t3);
        emit window.mixPage()->mixSaved({});
        std::printf("átmenetek: %s · mód: %s\n", window.autoMix() ? "automatikus mix" : "Mix editor", assist ? "asszisztált" : "automata");
        if (qEnvironmentVariableIsSet("ETER_NOW_FILE")) {
            // „Most szól” kiírás: minden változásnál a fájl tartalma (és ha van, az Icecast-próbaszerver).
            NowPlaying::Config nc;
            nc.fileEnabled = true;
            nc.path = qEnvironmentVariable("ETER_NOW_FILE");
            nc.format = qEnvironmentVariable("ETER_NOW_FORMAT", QStringLiteral("%artist% - %title%"));
            const QString nm = qEnvironmentVariable("ETER_NOW_NONMUSIC");
            nc.nonMusic = nm == QLatin1String("own") ? NowPlaying::OwnTitle : nm == QLatin1String("text") ? NowPlaying::FixedText : NowPlaying::KeepLast;
            nc.nonMusicText = QStringLiteral("Éter Rádió");
            nc.idleText = QStringLiteral("Éter Rádió – szünet");
            nc.icecastEnabled = qEnvironmentVariableIsSet("ETER_NOW_ICECAST");
            nc.icecastUrl = qEnvironmentVariable("ETER_NOW_ICECAST");
            nc.icecastMount = QStringLiteral("/élő+adás");
            nc.icecastUser = QStringLiteral("source");
            nc.icecastPassword = QStringLiteral("hackme");
            NowPlaying::saveConfig(nc);
            window.configureNowPlaying();
            if (qEnvironmentVariableIsSet("ETER_NOW_SHOT"))
                QTimer::singleShot(4000, &window, [&window] {
                    auto *dlg = new SettingsDialog(&window);
                    dlg->resize(820, 860);
                    dlg->show();
                    dlg->showPage(qEnvironmentVariable("ETER_SHOT_TAB", TR("Most szól")));
                    QTimer::singleShot(1500, dlg, [dlg] {
                        dlg->grab().save(qEnvironmentVariable("ETER_NOW_SHOT"));
                        dlg->close();
                    });
                });
            QObject::connect(window.nowPlaying(), &NowPlaying::changed, &window, [nc](const QString &text) {
                QFile f(nc.path);
                const QByteArray inFile = f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
                std::printf("  MOST SZÓL: „%s” (fájlban: „%s”)\n", qPrintable(text), inFile.constData());
            });
        }
        window.setMode(assist ? MainWindow::Assist : MainWindow::Auto);
        auto *e = window.engine();
        struct Stat { int maxPlayers = 0; double threeAt = -1, vtAt = -1; qint64 t0 = 0; bool shot = false; QString threeView; };
        auto st = std::make_shared<Stat>();
        QTimer::singleShot(250, &window, [&window] {
            std::printf("indulás előtt   %s\n   %s\n   sorok: %s\n", qPrintable(window.debugState()), qPrintable(window.playerViewDebug()),
                        qPrintable(window.rowStatusDebug()));
            window.grab().save("three_pending.png");
        });
        QTimer::singleShot(300, &window, [&window, st] {
            st->t0 = QDateTime::currentMSecsSinceEpoch();
            window.next();
        });
        QTimer::singleShot(300 + 2000, &window, [&window] {
            window.grab().save("three_playing.png");
            std::printf("  2 mp: %s\n", qPrintable(window.playerViewDebug()));
        });
        if (assist) {
            QTimer::singleShot(300 + 5000, &window, [&window] { std::printf("  kézi Következő (jingle)\n"); window.next(); });
            QTimer::singleShot(300 + 7000, &window, [&window] { std::printf("  kézi Következő (zene2)\n"); window.next(); });
        }
        auto *sampler = new QTimer(&window);
        QObject::connect(sampler, &QTimer::timeout, &window, [e, st, &window] {
            if (!st->t0) return;
            const double t = (QDateTime::currentMSecsSinceEpoch() - st->t0) / 1000.0;
            int n = 0;
            for (auto ch : {eter::Engine::Player1, eter::Engine::Player2, eter::Engine::Player3}) n += e->source(ch).playing();
            st->maxPlayers = std::max(st->maxPlayers, n);
            if (n == 3 && st->threeAt < 0) {
                st->threeAt = t;
                st->threeView = window.playerViewDebug();
            }
            if (n == 3 && !st->shot && t > st->threeAt + 0.3) {
                st->shot = true;
                window.grab().save("three_live.png");
                std::printf("  három egyszerre: %s\n   %s\n   sorok: %s\n", qPrintable(window.debugState()), qPrintable(window.playerViewDebug()),
                            qPrintable(window.rowStatusDebug()));
            }
            if (e->source(eter::Engine::Vt).playing() && st->vtAt < 0) {
                st->vtAt = t;
                QTimer::singleShot(400, &window, [&window] {
                    window.grab().save("three_vt.png");
                    std::printf("  voice track szól: %s\n   %s\n", qPrintable(window.debugState()), qPrintable(window.playerViewDebug()));
                });
            }
            static int k = 0;
            if (++k % 10 == 0) std::printf("  %5.2f s  (%d lejátszó szól)  %s\n", t, n, qPrintable(window.debugState()));
        });
        sampler->start(50);
        const int endMs = qEnvironmentVariableIntValue("ETER_THREE_SECS") > 0 ? qEnvironmentVariableIntValue("ETER_THREE_SECS") * 1000 : 24000;
        QTimer::singleShot(300 + endMs, &window, [st, &db] {
            std::printf("legtöbb egyszerre szóló lejátszó: %d · először: %.2f s (%s)\n", st->maxPlayers, st->threeAt, qPrintable(st->threeView));
            std::printf("voice track indul: %.2f s\n", st->vtAt);
            QSqlQuery q("SELECT title, player, end_reason FROM play_log ORDER BY id");
            while (q.next())
                std::printf("  napló: %-8s lejátszó %d · %s\n", qPrintable(q.value(0).toString()), q.value(1).toInt(), qPrintable(q.value(2).toString()));
            Q_UNUSED(db);
            QApplication::exit(0);
        });
    }
    if (parser.isSet(nextTestOpt)) {
        // Asszisztált mód: a jobb Ctrl (Következő) elindítja a készenlétben állót, és kiúsztatja, ami szól.
        const int cat = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        QVector<int> ids;
        for (const QString &f : files) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = cat;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QFileInfo(f).completeBaseName();
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        window.appendItems(ids);
        window.setMode(MainWindow::Assist);
        auto report = [&window](const char *when) {
            auto &a = window.engine()->source(eter::Engine::Player1);
            auto &b = window.engine()->source(eter::Engine::Player2);
            std::printf("%-22s %s | P1 %s%s  P2 %s%s\n", when, qPrintable(window.debugState()), a.playing() ? "szól" : "áll", a.fading() ? " (úszik)" : "",
                        b.playing() ? "szól" : "áll", b.fading() ? " (úszik)" : "");
        };
        const bool key = qEnvironmentVariableIsSet("ETER_TEST_KEY");     // valódi billentyűleütéssel
        auto press = [&window, key] {
            if (!key) { window.next(); return; }
            QWidget *target = QApplication::focusWidget() ? QApplication::focusWidget() : &window;
            std::printf("  jobb Ctrl ide: %s (%s)\n", target->metaObject()->className(), qPrintable(target->objectName()));
            // Jobb Ctrl (X11/Wayland: evdev 105, XK_Control_R); ETER_TEST_KEY=left: a bal Ctrl (nem indíthat).
            const bool left = qEnvironmentVariable("ETER_TEST_KEY") == QLatin1String("left");
            QKeyEvent down(QEvent::KeyPress, Qt::Key_Control, Qt::ControlModifier, left ? 37 : 105, left ? 0xFFE3 : 0xFFE4, 0);
            QApplication::sendEvent(target, &down);
            QKeyEvent up(QEvent::KeyRelease, Qt::Key_Control, Qt::NoModifier, left ? 37 : 105, left ? 0xFFE3 : 0xFFE4, 0);
            QApplication::sendEvent(target, &up);
        };
        QTimer::singleShot(500, &window, press);
        QTimer::singleShot(1500, &window, [=] { report("első indítás után"); });
        QTimer::singleShot(3000, &window, press);
        QTimer::singleShot(3500, &window, [=] { report("második után 0,5 mp"); });
        QTimer::singleShot(6500, &window, [=] { report("második után 3,5 mp"); });
        QTimer::singleShot(7000, &window, press);
        QTimer::singleShot(10500, &window, [=] { report("harmadik után 3,5 mp"); QApplication::exit(0); });
    }
    if (parser.isSet(eventTestOpt)) {
        // Időzítések és a playlist követése: események a következő másodpercekre, kézi görgetés.
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int plCat = db.addCategory(QStringLiteral("Blokkok"), "playlist", "#7c5cff");
        QVector<int> ids;
        for (const QString &f : files) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = music;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QFileInfo(f).completeBaseName();
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        const int pl = db.saveSavedPlaylist(0, plCat, QStringLiteral("Hírblokk"), {ids[1], ids[2]});
        // Hosszú lista, hogy legyen mit görgetni: 30 sor.
        QVector<int> many;
        for (int i = 0; i < 30; ++i) many << ids[i % ids.size()];
        window.appendItems(many);
        const QDateTime now = eter::now();
        auto ev = [&db, now](int item, int playlist, const char *action, int inSec, bool weekly, bool enabled, int dayShift = 0) {
            TimedEvent e;
            e.itemId = item;
            e.playlistId = playlist;
            e.action = action;
            const QDateTime at = now.addSecs(inSec);
            e.timeS = at.time().hour() * 3600 + at.time().minute() * 60 + at.time().second();
            if (weekly) e.weekdays = 1 << ((at.date().addDays(dayShift).dayOfWeek() - 1));
            else e.date = at.date().addDays(dayShift);
            e.enabled = enabled;
            return db.saveTimedEvent(e);
        };
        const int e1 = ev(ids[3], 0, "next", 3, false, true);        // egyszeri, következőként
        const int e2 = ev(0, pl, "end", 5, true, true);              // hetente ma, playlist a végére
        const int e3 = ev(ids[4], 0, "start", 8, false, true);       // egyszeri, azonnal indul
        const int e4 = ev(ids[0], 0, "next", 4, false, false);       // kikapcsolt: nem fut
        const int e5 = ev(ids[0], 0, "next", 4, true, true, 1);      // hetente, de holnap: nem fut
        const int e6 = ev(ids[0], 0, "next", -120, false, true);     // két perce lett volna: kimarad
        Q_UNUSED(e2); Q_UNUSED(e4); Q_UNUSED(e5);
        PlaylistTable *table = window.playlistTable();
        auto rowsText = [&window]() {
            QString s = window.debugState();
            QStringList parts = s.split("  ");
            QStringList out;
            for (const QString &p : parts) if (!p.contains("=played") && !p.startsWith("P")) out << p;
            return out.mid(0, 6).join("  ") + QStringLiteral("  … (%1 sor)").arg(parts.size() - 2);
        };
        auto report = [&window, table, rowsText](const char *when) {
            std::printf("%-30s követés: %d | görgetés %d/%d | %s\n", when, window.following(), table->verticalScrollBar()->value(),
                        table->verticalScrollBar()->maximum(), qPrintable(rowsText()));
        };
        window.setMode(MainWindow::Assist);
        QTimer::singleShot(500, &window, [&window] { window.next(); });
        QTimer::singleShot(1500, &window, [=] { report("indulás után"); });
        QTimer::singleShot(4200, &window, [=] { report("3 mp: következőként"); });
        QTimer::singleShot(6200, &window, [=] { report("5 mp: playlist a végére"); });
        QTimer::singleShot(9500, &window, [=] { report("8 mp: azonnal indul"); });
        QTimer::singleShot(10000, &window, [=, &window, &db] {
            for (const TimedEvent &e : db.timedEvents())
                std::printf("  esemény %d: aktív %d, lefutott %s | %s | %s | %s\n", e.id, e.enabled, e.lastFiredAt ? "igen" : "nem",
                            qPrintable(TimedEventsPage::daysText(e)), qPrintable(TimedEventsPage::actionText(e.action)), qPrintable(e.label));
            std::printf("  (e1=%d e3=%d e6=%d)\n", e1, e3, e6);
            // Kézi görgetés a lista aljára: a követés kikapcsol.
            table->verticalScrollBar()->setValue(table->verticalScrollBar()->maximum());
            report("kézzel a lista aljára");
            window.next();
        });
        QTimer::singleShot(11500, &window, [=] { report("új elem indult (nem ugrik)"); });
        QTimer::singleShot(11600, &window, [=] {
            // Vissza az adásban lévő elemhez: a követés újra bekapcsol.
            table->verticalScrollBar()->setValue(0);
            report("kézzel vissza a tetejére");
        });
        QTimer::singleShot(11700, &window, [&window] { window.next(); });
        QTimer::singleShot(13000, &window, [=] { report("új elem indult (követ)"); QApplication::exit(0); });
    }
    if (parser.isSet(lookTestOpt)) {
        // Az új playlist-megjelenés: különféle elemek, blokk, következő óra, egyedi mix, lenyitott mini mix editor.
        const int music = db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff");
        const int jingle = db.addCategory(QStringLiteral("Szignálok"), "jingle", "#f2c94c");
        const int news = db.addCategory(QStringLiteral("Hírek"), "news", "#ff8f85");
        const int ads = db.addCategory(QStringLiteral("Reklám"), "ad", "#b99cff");
        const int plCat = db.addCategory(QStringLiteral("Blokkok"), "playlist", "#7c5cff");
        const char *titles[] = {"Üvegváros", "Hajnali vonat", "Lassú folyó", "Papírsárkány", "Csendes utca", "Esti fény"};
        const char *artists[] = {"Szél Anna", "Kormorán Híd", "Holdkomp", "Napfolt", "Rézkulcs", "Délibáb"};
        QVector<int> songs, others;
        int n = 0;
        for (const QString &f : files) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            const bool wav = QFileInfo(f).suffix() == "wav";
            it.categoryId = wav ? (others.size() == 0 ? jingle : others.size() == 1 ? news : ads) : music;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = wav ? (others.size() == 0 ? QStringLiteral("Állomásazonosító") : others.size() == 1 ? QStringLiteral("Hírek")
                                                                                       : QStringLiteral("Reklám – Sarki pékség"))
                           : QString::fromUtf8(titles[n % 6]);
            it.artist = wav ? QString() : QString::fromUtf8(artists[n % 6]);
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            const int id = db.addItem(it);
            if (wav) others << id; else { songs << id; ++n; }
        }
        db.setItemIntro(songs[1], 9000);
        db.notifyItemsChanged();
        const int pl = db.saveSavedPlaylist(0, plCat, QStringLiteral("Esti blokk"), {songs[2], others[0], songs[3]});
        window.appendItems({others[0], songs[0], songs[1], songs[2]});
        window.insertSavedPlaylist(pl);
        // A következő óra elemei
        const QDateTime later = eter::now().addSecs(3600);
        const int next = db.playlistFor(later.date(), later.time().hour());
        for (int id : {others[1], others[2], songs[4], songs[0]}) db.addEntry(next, id, "scheduler");
        emit window.schedulerPage()->generated({});
        // A reklám a következő órában ráfektetve a hírek → zene átmenetre (2 mp-cel a mix pont után).
        for (const Entry &e : db.pendingEntries())
            if (e.item.id == others[2]) std::printf("ráfektetés a megjelenési tesztben: %d\n", window.setRowOverlay(e.id, true, 2000, 0));
        const QVector<Entry> entries = db.pendingEntries();
        if (entries.size() >= 4) {
            Transition t;
            t.fromEntryId = entries[2].id;
            t.toEntryId = entries[3].id;
            t.mixOutMs = 8000; t.fadeOutMs = 2000; t.fadeOutCurve = "scurve"; t.outEndMs = 10000;
            t.vtItemId = others[0];
            db.saveTransition(t);
            emit window.mixPage()->mixSaved({});
        }
        window.setMode(MainWindow::Assist);
        QTimer::singleShot(300, &window, [&window] { window.next(); });
        QTimer::singleShot(900, &window, [&window] { window.next(); });
        QTimer::singleShot(1300, &window, [&window, &db] {
            if (qEnvironmentVariableIsSet("ETER_LOOK_SELECT")) {
                auto *t = window.findChild<QTableWidget *>("playlistTable");
                if (t) {
                    t->setCurrentCell(2, 0);
                    t->viewport()->grab().save("selgrab.png");
                    std::printf("kijelölve; grab mentve\n");
                }
            }
            if (qEnvironmentVariableIsSet("ETER_LOOK_CLICKALL")) {
                // Valódi egéresemények a playlisten: minden sor nyilára kattintás (nyitás, csukás), kijelölés,
                // dupla kattintás a nyílra, és a mini szerkesztő gombjai.
                auto *t = window.findChild<QTableWidget *>("playlistTable");
                if (!t) return;
                auto click = [t](QPoint pt, bool dbl) {
                    QWidget *vp = t->viewport();
                    QCursor::setPos(vp->mapToGlobal(pt));
                    for (int k = 0; k < (dbl ? 2 : 1); ++k) {
                        QMouseEvent press(QEvent::MouseButtonPress, pt, vp->mapToGlobal(pt), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                        QApplication::sendEvent(vp, &press);
                        if (k == 1) {
                            QMouseEvent dc(QEvent::MouseButtonDblClick, pt, vp->mapToGlobal(pt), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                            QApplication::sendEvent(vp, &dc);
                        }
                        QMouseEvent rel(QEvent::MouseButtonRelease, pt, vp->mapToGlobal(pt), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                        QApplication::sendEvent(vp, &rel);
                        QApplication::processEvents();
                    }
                    for (int k = 0; k < 5; ++k) QApplication::processEvents();
                };
                int clicks = 0;
                for (int round = 0; round < 3; ++round)
                    for (int v = 0; v < t->rowCount(); ++v) {
                        const QRect r = t->visualRect(t->model()->index(v, 0));
                        if (!r.isValid()) continue;
                        t->scrollTo(t->model()->index(v, 0));
                        const QRect r2 = t->visualRect(t->model()->index(v, 0));
                        if (r2.height() > 60) continue;              // a mini sora
                        click(QPoint(r2.width() / 2, r2.center().y()), false);
                        click(QPoint(t->viewport()->width() - 15, r2.center().y()), round == 1);
                        ++clicks;
                        if (MiniMixCanvas *c = window.miniCanvas()) {
                            c->update();
                            QApplication::processEvents();
                        }
                        if (v >= t->rowCount()) break;
                    }
                std::printf("kattintások: %d, mini nyitva: %d\n", clicks, window.miniOpen());
                QTimer::singleShot(3000, [] { std::printf("vége, nincs összeomlás\n"); QApplication::exit(0); });
                return;
            }
            if (qEnvironmentVariableIsSet("ETER_LOOK_NOEXPAND")) return;
            window.expandStandbyTransition();
            std::printf("mini lenyitva: %d | %s\n", window.miniOpen(), qPrintable(window.debugState()));
            if (qEnvironmentVariableIsSet("ETER_LOOK_PREVIEW")) {
                // A mini mix editor előhallgatása: a lejátszófej haladása (képek ETER_LOOK_PREVIEW mappájába).
                MiniMixCanvas *c = window.miniCanvas();
                if (!c) return;
                for (QPushButton *b : c->parentWidget()->findChildren<QPushButton *>())
                    if (b->text() == TR("▶ Átmenet")) b->click();
                const QString dir = qEnvironmentVariable("ETER_LOOK_PREVIEW");
                for (int k = 1; k <= 4; ++k)
                    QTimer::singleShot(k * 2000, &window, [c, dir, k] {
                        c->parentWidget()->grab().save(QStringLiteral("%1/minipv-%2.png").arg(dir).arg(k));
                        std::printf("%d. kép\n", k);
                        std::fflush(stdout);
                        if (k == 4) QApplication::exit(0);
                    });
                return;
            }
            if (qEnvironmentVariableIsSet("ETER_LOOK_CLICK")) {
                // Kattintás a mini mix editor hullámformáján: az előhallgatás onnan indul (és ha szól, oda ugrik).
                MiniMixCanvas *c = window.miniCanvas();
                if (!c) return;
                auto clickAt = [c](double fx, double fy) {
                    const QPointF pt(c->width() * fx, c->height() * fy);
                    QMouseEvent press(QEvent::MouseButtonPress, pt, c->mapToGlobal(pt), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                    QApplication::sendEvent(c, &press);
                    QMouseEvent rel(QEvent::MouseButtonRelease, pt, c->mapToGlobal(pt), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                    QApplication::sendEvent(c, &rel);
                    QApplication::processEvents();
                };
                const qint64 mix = c->mixMs();
                std::printf("mix pont: %lld ms; kattintás a kép 25%%-ánál (kimenő sáv), várt kezdet ≈ %lld ms\n", (long long)mix,
                            (long long)(mix - 24000 * 14 / 24 + 6000));
                clickAt(0.25, 0.3);
                QTimer::singleShot(1000, &window, [&window, c, clickAt, mix] {
                    std::printf("1 mp után: szól=%d, fej=%lld ms\n", window.mixPage()->previewOutMs() >= 0,
                                (long long)window.mixPage()->previewOutMs());
                    std::printf("kattintás a bejövő elemen (húzás nélkül), várt ≈ %lld ms; a mix pont nem változhat\n",
                                (long long)(mix - 24000 * 14 / 24 + 24000 * 3 / 4));
                    std::fflush(stdout);
                    clickAt(0.75, 0.75);
                    std::printf("kattintás elküldve\n");
                    std::fflush(stdout);
                    QTimer::singleShot(1000, &window, [&window, c, mix] {
                        std::printf("1 mp után: szól=%d, fej=%lld ms, mix pont %lld (előtte %lld)\n", window.mixPage()->previewOutMs() >= 0,
                                    (long long)window.mixPage()->previewOutMs(), (long long)c->mixMs(), (long long)mix);
                        std::fflush(stdout);
                        QApplication::exit(0);
                    });
                });
                return;
            }
            if (qEnvironmentVariableIsSet("ETER_LOOK_DRAG")) {
                // A következő elem húzása a mini szerkesztőben: 2 másodperccel korábbra.
                MiniMixCanvas *c = window.miniCanvas();
                if (!c) return;
                const qint64 before = c->mixMs();
                const double pxPerSec = c->width() / 24.0;
                const QPointF from(c->width() * 14 / 24.0 + 30, c->height() * 0.75), to = from - QPointF(2 * pxPerSec, 0);
                QMouseEvent press(QEvent::MouseButtonPress, from, c->mapToGlobal(from), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(c, &press);
                QMouseEvent move(QEvent::MouseMove, to, c->mapToGlobal(to), Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
                QApplication::sendEvent(c, &move);
                QMouseEvent release(QEvent::MouseButtonRelease, to, c->mapToGlobal(to), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
                QApplication::sendEvent(c, &release);
                QApplication::processEvents();                 // a mentés a következő eseménykörben történik
                QSqlQuery q("SELECT from_entry_id, to_entry_id, mix_out_ms, out_end_ms FROM transitions ORDER BY to_entry_id");
                std::printf("húzás: mix %lld → %lld ms\n", static_cast<long long>(before), static_cast<long long>(c->mixMs()));
                while (q.next()) std::printf("  átmenet %d→%d: mix %d, vége %d\n", q.value(0).toInt(), q.value(1).toInt(), q.value(2).toInt(), q.value(3).toInt());
                Q_UNUSED(db);
            }
        });
        if (qEnvironmentVariableIsSet("ETER_MONKEY")) {
            // Véletlen kattintások, görgetés és billentyűk az egész felületen (hibakereséshez). A felugró
            // menüket és párbeszédablakokat a következő lépés bezárja; minden lépés a szabványos hibakimenetre kerül.
            struct Monkey { std::mt19937 rng; int left; int done = 0; };
            auto mk = std::make_shared<Monkey>();
            mk->rng.seed(qEnvironmentVariable("ETER_MONKEY").toUInt());
            mk->left = qEnvironmentVariableIsSet("ETER_MONKEY_N") ? qEnvironmentVariable("ETER_MONKEY_N").toInt() : 2000;
            auto *timer = new QTimer(&window);
            QObject::connect(timer, &QTimer::timeout, &window, [mk, timer, &window] {
                auto rnd = [&](int n) { return n <= 0 ? 0 : int(mk->rng() % unsigned(n)); };
                if (mk->left-- <= 0) {
                    timer->stop();
                    std::printf("majom: %d lépés, nincs összeomlás\n", mk->done);
                    std::fflush(stdout);
                    QApplication::exit(0);
                    return;
                }
                ++mk->done;
                if (QWidget *pop = QApplication::activePopupWidget()) {
                    if (rnd(3)) { std::fprintf(stderr, "#%d popup bezárás %s\n", mk->done, pop->metaObject()->className()); pop->close(); return; }
                }
                // Nyitott felugró menü mellett ablakot nem zárunk (a felhasználó sem tudja).
                if (QWidget *modal = QApplication::activePopupWidget() ? nullptr : QApplication::activeModalWidget()) {
                    if (qobject_cast<QMessageBox *>(modal) || rnd(4) == 0) {
                        std::fprintf(stderr, "#%d modális bezárás %s\n", mk->done, modal->metaObject()->className());
                        if (auto *d = qobject_cast<QDialog *>(modal)) d->reject(); else modal->close();
                        return;
                    }
                }
                // Célpont: a legfelső modális ablak, felugró elem, vagy a főablak bármely látható része.
                QWidget *root = QApplication::activePopupWidget() ? QApplication::activePopupWidget()
                              : QApplication::activeModalWidget() ? QApplication::activeModalWidget() : static_cast<QWidget *>(&window);
                for (QWidget *w : QApplication::topLevelWidgets())
                    if (w->isVisible() && w != &window && !QApplication::activeModalWidget() && qobject_cast<QDialog *>(w) && rnd(2)) root = w;
                QList<QWidget *> all = root->findChildren<QWidget *>();
                all.push_back(root);
                QList<QWidget *> vis;
                for (QWidget *w : all)
                    if (w->isVisible() && w->width() > 2 && w->height() > 2) vis.push_back(w);
                if (vis.isEmpty()) return;
                QPointer<QWidget> picked = vis[rnd(vis.size())];
                const QPoint pick(rnd(picked->width()), rnd(picked->height()));
                const int a = rnd(100), r1 = rnd(1 << 20), r2 = rnd(1 << 20), r3 = rnd(1 << 20);
                // A lépés külön eseményként fut: ha párbeszédablakot nyit, az időzítő tovább ketyeg és bezárhatja.
                QTimer::singleShot(0, &window, [mk, picked, pick, a, r1, r2, r3] {
                if (!picked) return;
                auto rnd2 = [](int v, int n) { return n <= 0 ? 0 : v % n; };
                QWidget *w = picked;
                QPoint pt = pick;
                if (QWidget *c = w->childAt(pt)) { pt = c->mapFrom(w, pt); w = c; }
                const QPoint g = w->mapToGlobal(pt);
                QPointer<QWidget> target(w);
                std::fprintf(stderr, "#%d %s %s '%s' %d,%d\n", mk->done, a < 55 ? "kattint" : a < 65 ? "dupla" : a < 72 ? "jobb" : a < 82 ? "görget" : a < 90 ? "húz" : "billentyű",
                             w->metaObject()->className(), qPrintable(w->objectName()), pt.x(), pt.y());
                std::fflush(stderr);
                QCursor::setPos(g);
                auto mouse = [&](QEvent::Type t, Qt::MouseButton b, Qt::MouseButtons bs, QPoint p) {
                    if (!target) return;
                    QMouseEvent e(t, p, target->mapToGlobal(p), b, bs, Qt::NoModifier);
                    QApplication::sendEvent(target, &e);
                };
                if (a < 65) {
                    mouse(QEvent::MouseButtonPress, Qt::LeftButton, Qt::LeftButton, pt);
                    mouse(QEvent::MouseButtonRelease, Qt::LeftButton, Qt::NoButton, pt);
                    if (a >= 55) {
                        mouse(QEvent::MouseButtonPress, Qt::LeftButton, Qt::LeftButton, pt);
                        mouse(QEvent::MouseButtonDblClick, Qt::LeftButton, Qt::LeftButton, pt);
                        mouse(QEvent::MouseButtonRelease, Qt::LeftButton, Qt::NoButton, pt);
                    }
                } else if (a < 72) {
                    mouse(QEvent::MouseButtonPress, Qt::RightButton, Qt::RightButton, pt);
                    mouse(QEvent::MouseButtonRelease, Qt::RightButton, Qt::NoButton, pt);
                    if (target) {
                        QContextMenuEvent ce(QContextMenuEvent::Mouse, pt, target->mapToGlobal(pt));
                        QApplication::sendEvent(target, &ce);
                    }
                } else if (a < 82) {
                    if (target) {
                        QWheelEvent we(QPointF(pt), QPointF(g), QPoint(), QPoint(0, rnd2(r1, 2) ? 120 : -120), Qt::NoButton,
                                       rnd2(r2, 4) == 0 ? Qt::ShiftModifier : Qt::NoModifier, Qt::NoScrollPhase, false);
                        QApplication::sendEvent(target, &we);
                    }
                } else if (a < 90) {
                    const QPoint to = pt + QPoint(rnd2(r1, 161) - 80, rnd2(r2, 61) - 30);
                    mouse(QEvent::MouseButtonPress, Qt::LeftButton, Qt::LeftButton, pt);
                    for (int k = 1; k <= 4; ++k) mouse(QEvent::MouseMove, Qt::NoButton, Qt::LeftButton, pt + (to - pt) * k / 4);
                    mouse(QEvent::MouseButtonRelease, Qt::LeftButton, Qt::NoButton, to);
                } else {
                    static const int keys[] = {Qt::Key_Space, Qt::Key_Delete, Qt::Key_Return, Qt::Key_Escape, Qt::Key_Up, Qt::Key_Down,
                                               Qt::Key_Left, Qt::Key_Right, Qt::Key_A, Qt::Key_1, Qt::Key_Tab, Qt::Key_PageDown};
                    const int key = keys[rnd2(r3, int(std::size(keys)))];
                    QWidget *f = QApplication::focusWidget() ? QApplication::focusWidget() : target.data();
                    if (f) {
                        const QString text = key == Qt::Key_A ? QStringLiteral("a") : key == Qt::Key_1 ? QStringLiteral("1") : key == Qt::Key_Space ? QStringLiteral(" ") : QString();
                        QKeyEvent kp(QEvent::KeyPress, key, Qt::NoModifier, text);
                        QApplication::sendEvent(f, &kp);
                        QKeyEvent kr(QEvent::KeyRelease, key, Qt::NoModifier, text);
                        if (QApplication::focusWidget()) QApplication::sendEvent(QApplication::focusWidget(), &kr);
                    }
                }
                });
            });
            QTimer::singleShot(1500, timer, [timer] { timer->start(12); });
        }
        if (!parser.isSet(shotOpt) && !qEnvironmentVariableIsSet("ETER_LOOK_STAY") && !qEnvironmentVariableIsSet("ETER_LOOK_CLICK") && !qEnvironmentVariableIsSet("ETER_LOOK_CLICKALL") && !qEnvironmentVariableIsSet("ETER_MONKEY")) QTimer::singleShot(2500, &window, [] { QApplication::exit(0); });
    }
    if (parser.isSet(recTestOpt)) {
        // Felvétel a Mix editorban: indítás, néhány másodperc, leállítás; létrejött-e a voice track.
        const int cat = db.categories().isEmpty() ? db.addCategory(QStringLiteral("Zene"), "music", "#5cb0ff")
                                                  : db.categories().first().id;
        QVector<int> ids;
        for (const QString &f : files) {
            eter::Decoder dec;
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = cat;
            it.path = QFileInfo(f).absoluteFilePath();
            it.title = QFileInfo(f).completeBaseName();
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        window.appendItems(ids);
        for (QToolButton *b : window.findChildren<QToolButton *>())
            if (b->text() == QStringLiteral("Mix editor")) b->click();
        auto click = [&window](const QString &text) {
            for (QPushButton *b : window.mixPage()->findChildren<QPushButton *>())
                if (b->text() == text) { b->click(); return true; }
            return false;
        };
        QTimer::singleShot(1500, &window, [=] { std::printf("felvétel indul: %d\n", click(QStringLiteral("Felvétel"))); });
        QTimer::singleShot(9500, &window, [=] { std::printf("felvétel vége: %d\n", click(QStringLiteral("Felvétel vége"))); });
        QTimer::singleShot(10500, &window, [=, &window, &db] {
            for (const Item &it : db.items())
                if (it.kind == "voicetrack")
                    std::printf("voice track a hangtárban: %s | %lld ms | %s | fájl megvan: %d\n", qPrintable(it.title),
                                static_cast<long long>(it.durationMs), qPrintable(it.path), QFileInfo::exists(it.path));
            for (QLabel *l : window.mixPage()->findChildren<QLabel *>())
                if (l->text().contains("Voice track") || l->text().contains("voice track")) std::printf("  felirat: %s\n", qPrintable(l->text()));
            for (QDoubleSpinBox *sp : window.mixPage()->findChildren<QDoubleSpinBox *>())
                if (sp->toolTip().contains("kezdése")) std::printf("  kezdés a mix ponthoz képest: %.1f mp\n", sp->value());
            std::printf("  mentés: %d\n", click(QStringLiteral("Mentés")));
            QTimer::singleShot(300, [&db] {
                QSqlQuery q("SELECT vt_item_id, vt_offset_ms, vt_duck_db FROM transitions");
                while (q.next()) std::printf("  átmenet az adatbázisban: vt=%d kezdés=%d ms halkítás=%.1f dB\n", q.value(0).toInt(), q.value(1).toInt(), q.value(2).toDouble());
                QApplication::exit(0);
            });
        });
    }
    if (parser.isSet(uiTestOpt)) {
        // Forgatókönyv: kategória, importálás, playlist, átrendezés, automata végigjátszás.
        auto report = [&window](const char *when) { std::printf("%-30s %s\n", when, qPrintable(window.debugState())); };
        const int cat = db.categories().isEmpty() ? db.addCategory(QStringLiteral("Teszt zene"), "music", "#5cb0ff")
                                                  : db.categories().first().id;
        QVector<int> ids;
        for (const QString &f : files) {
            eter::Decoder dec;
            if (int id = db.itemIdByPath(f)) { ids << id; continue; }
            if (!dec.open(f.toStdString())) continue;
            Item it;
            it.categoryId = cat;
            it.path = f;
            it.title = QString::fromStdString(dec.title());
            if (it.title.isEmpty()) it.title = QFileInfo(f).completeBaseName();
            it.artist = QString::fromStdString(dec.artist());
            it.durationMs = dec.durationFrames() * 1000 / eter::kRate;
            ids << db.addItem(it);
        }
        db.notifyItemsChanged();
        report("indulás (előző futásból)");
        window.appendItems(ids);
        report("hozzáadás után");
        window.moveRow(3, 0);
        report("4. sor az elejére húzva");
        window.setMode(MainWindow::Auto);
        QTimer::singleShot(1500, &window, [=, &window] { window.next(); });
        QTimer::singleShot(2500, &window, [=] { report("indítás után (automata)"); });
        QTimer::singleShot(12000, &window, [=] { report("12 mp-nél"); });
        QTimer::singleShot(20000, &window, [=, &db] {
            report("20 mp-nél");
            for (const LogRow &l : db.log(10))
                std::printf("  napló: %s  %s  %lld mp  %s\n", qPrintable(eter::local(l.startedAt).toString("HH:mm:ss")),
                            qPrintable(l.title), static_cast<long long>(l.endedAt ? l.endedAt - l.startedAt : -1), qPrintable(l.endReason));
            QApplication::exit(0);
        });
    }
    if (parser.isSet(shotOpt)) {
        const QString out = parser.value(shotOpt);
        // Az első elem elindul, hogy a kép adás közbeni állapotot mutasson.
        QTimer::singleShot(600, &window, [&window] {
            QMetaObject::invokeMethod(&window, "next", Qt::DirectConnection);
        });
        if (qEnvironmentVariableIsSet("ETER_SHOT_SCHED")) {
            const QString which = qEnvironmentVariable("ETER_SHOT_SCHED");
            const QString tab = which == "mix" ? TR("Mix editor") : which == "pl" ? TR("Playlist szerkesztő")
                              : which == "live" ? TR("Adás") : which == "set" ? TR("Beállítások") : which == "ev" ? TR("Időzítések") : which == "cart" ? TR("Adás") : TR("Ütemező");
            if (which == "edit" && db.itemCount() > 0) window.openItemEditor(db.items().first().id);
            for (QToolButton *b : window.findChildren<QToolButton *>())
                if (b->text() == tab) b->click();
            if (which == "cart")
                for (QAbstractButton *b : window.findChildren<QAbstractButton *>())
                    if (b->text() == TR("Cartwall")) b->click();
        }
        QTimer::singleShot(1500, &window, [&window] {
            if (qEnvironmentVariableIsSet("ETER_SHOT_PICKER")) {
                // A voice track hangtár-választója; a megadott kategóriára váltunk, hogy a megjegyzés is próbára kerüljön.
                for (QPushButton *b : window.mixPage()->findChildren<QPushButton *>())
                    if (b->text() == QStringLiteral("Hangtár…") || b->text() == QStringLiteral("Hangtár...")) b->click();
                for (QWidget *w : QApplication::topLevelWidgets())
                    if (auto *combo = w->findChild<QComboBox *>("pickerCategory")) {
                        std::printf("választó megnyitva, kategória: %s\n", qPrintable(combo->currentText()));
                        const int want = qEnvironmentVariable("ETER_SHOT_PICKER").toInt();
                        if (want > 0) combo->setCurrentIndex(want);
                        std::printf("  beállítva: %s, sorok: %d\n", qPrintable(combo->currentText()), w->findChild<QTableView *>()->model()->rowCount());
                    }
            }
            if (qEnvironmentVariableIsSet("ETER_SHOT_SCHED")) return;
            window.library()->openCategories();
            window.library()->importPaths({QDir::currentPath()});
        });
        const int shotDelay = qEnvironmentVariableIsSet("ETER_SHOT_DELAY") ? qEnvironmentVariableIntValue("ETER_SHOT_DELAY") : 3200;
        QTimer::singleShot(shotDelay, &window, [&window, out] {
            window.grab().save(out);
            int n = 0;
            for (QWidget *w : QApplication::topLevelWidgets())
                if (w->isVisible() && w != &window && qobject_cast<QDialog *>(w)) {
                    w->grab().save(QString(out).replace(".png", QStringLiteral("-%1.png").arg(++n)));
                    if (auto *nav = w->findChild<QListWidget *>("settingsNav"))       // a Beállítások minden lapja
                        for (int t = 1; t < nav->count(); ++t) {
                            nav->setCurrentRow(t);
                            w->grab().save(QString(out).replace(".png", QStringLiteral("-%1-%2.png").arg(n).arg(t)));
                        }
                }
            QApplication::exit(0);
        });
    }
    const int exitCode = QCoreApplication::exec();
    if (!headless) settingsx::autoSaveIfDue(true);         // kilépéskor: ha változott valami és már telt el egy óra az előző mentés óta
    return exitCode;
}
