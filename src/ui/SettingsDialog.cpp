#include "core/Paths.h"
#include "EqDialog.h"
#include "core/Station.h"
#include "i18n.h"
#include "Widgets.h"
#include "SettingsDialog.h"
#include "SongSearchDialog.h"
#include "SchedulerPage.h"
#include "Access.h"
#include "SettingsProgram.h"
#include "RemoteLogDialog.h"
#include "net/UpdateCheck.h"
#include "core/Secrets.h"
#include <QPointer>
#include <QSignalBlocker>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QLocale>
#include <cstdio>
#include <QJsonObject>
#include <QInputDialog>
#include "db/DbMigrate.h"
#include "db/DbMode.h"
#include "db/ServerSync.h"
#include "net/ArtistInfo.h"
#include <functional>
#include <QFile>
#include <QApplication>
#include <QFontComboBox>
#include <QSqlDatabase>
#include <QProgressDialog>
#include "SettingsTransfer.h"
#include "Theme.h"
#include "MixPreview.h"
#include "midi/MidiControl.h"
#include <QToolButton>
#include <QPainter>
#include <QColorDialog>
#include <QFontDatabase>
#include <QSpinBox>
#include <QStandardPaths>
#include <QLineEdit>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include "net/Remote.h"
#include "IntroCheckDialog.h"
#include "MainWindow.h"
#include "audio/ProgramLogger.h"
#include "LoggerWeekGrid.h"
#include "audio/TalkRecorder.h"
#include "core/LoudnessScanner.h"
#include "core/NowPlaying.h"
#include "core/LibraryAnalyzer.h"
#include "core/SmartMixConfig.h"
#include "db/Database.h"
#include "Library.h"

#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QFileDialog>
#include <QListWidget>
#include <QStackedWidget>
#include <QMessageBox>
#include <QFormLayout>
#include <QHeaderView>
#include <QTableWidget>
#include <QUrl>

#include <QComboBox>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QHash>
#include <QDateTime>
#include <QLabel>
#include <QSlider>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QTimer>
#include <QVBoxLayout>
#include <QScrollArea>
#include <QListWidget>
#include "net/WebSync.h"
#include "net/StreamFetcher.h"

SettingsDialog::SettingsDialog(MainWindow *main) : QDialog(main), main_(main)
{
    setWindowTitle(TR("Beállítások"));
    setMinimumSize(900, 560);
    resize(1080, 720);

    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 14);
    outer->setSpacing(10);
    // Bal oldalt a lapok listája, mellette a kiválasztott lap (a sok lap fülként már nem fért el).
    auto *body = new QHBoxLayout;
    body->setSpacing(0);
    auto *nav = new QListWidget;
    nav->setObjectName("settingsNav");
    nav->setAccessibleName(TR("Beállítások lapjai"));
    nav->setFrameShape(QFrame::NoFrame);
    nav->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    nav->setUniformItemSizes(true);
    nav->setFixedWidth(220);
    auto *tabs = new QStackedWidget;
    tabs->setObjectName("settingsPages");
    body->addWidget(nav);
    auto *navLine = new QFrame;
    navLine->setObjectName("settingsNavLine");
    navLine->setFixedWidth(1);
    body->addWidget(navLine);
    body->addWidget(tabs, 1);
    outer->addLayout(body, 1);
    theme::rawCss(nav);
    nav->setStyleSheet(QStringLiteral("#settingsNav { background: %1; padding-top: 8px; outline: 0; border: 0; border-radius: 0; }"
                                      "#settingsNav::item { padding: 7px 16px; border-left: 3px solid transparent; color: %2; }"
                                      "#settingsNav::item:hover { background: %3; }"
                                      "#settingsNav::item:selected { background: %4; color: %5; border-left: 3px solid %6; }")
                           .arg(theme::c("#14171b").name(), theme::c("#c9ced6").name(), theme::c("#1a1e24").name(),
                                theme::c("#1d2430").name(), theme::c("#ffffff").name(), theme::c("#f5a524").name()));
    navLine->setStyleSheet(QStringLiteral("background: %1;").arg(theme::c("#23272e").name()));
    connect(nav, &QListWidget::currentRowChanged, this, [tabs](int row) {
        if (row < 0) return;
        tabs->setCurrentIndex(row);
        QSettings().setValue("ui/settingsPage", row);
    });
    // Minden lap görgethető (kisebb képernyőn vagy hosszabb lapnál ne nyomódjanak össze a sorok).
    auto newPage = [tabs, nav](const QString &title) {
        auto *scroll = new QScrollArea;
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        auto *page = new QWidget;
        page->setObjectName("settingsPage");
        auto *l = new QVBoxLayout(page);
        l->setContentsMargins(14, 14, 14, 10);
        l->setSpacing(10);
        scroll->setWidget(page);
        tabs->addWidget(scroll);
        nav->addItem(title);
        return l;
    };
    Access::tag(this, Access::System);
    QVBoxLayout *root = newPage(TR("Általános és hang"));

    // Nyelv: a program indulásakor dől el, ezért a váltás az újraindítás után érvényes.
    auto *langCaption = new QLabel(TR("NYELV"));
    langCaption->setObjectName("caption");
    root->addWidget(langCaption);
    auto *langRow = new QHBoxLayout;
    auto *language = new QComboBox;
    language->setObjectName("languageCombo");
    language->setAccessibleName(TR("A felület nyelve"));
    for (const QString &code : i18n::languages()) language->addItem(i18n::languageName(code), code);
    language->setMinimumWidth(220);
    const QString saved = QSettings().value("ui/language", QStringLiteral("en")).toString();
    language->setCurrentIndex(std::max(0, language->findData(saved)));
    auto *langNote = new QLabel;
    langNote->setObjectName("small");
    auto showNote = [langNote, language] {
        // A megjegyzés mindkét nyelven látszik, hogy annak is érthető legyen, aki épp átváltott.
        const bool pending = language->currentData().toString() != i18n::language();
        static const QHash<QString, QString> restart{
            {QStringLiteral("en"), QStringLiteral("Restart the program to apply")},
            {QStringLiteral("de"), QStringLiteral("Zum Übernehmen das Programm neu starten")},
            {QStringLiteral("nl"), QStringLiteral("Start het programma opnieuw om toe te passen")},
            {QStringLiteral("pt"), QStringLiteral("Reinicie o programa para aplicar")},
            {QStringLiteral("fr"), QStringLiteral("Redémarrez le programme pour appliquer")},
            {QStringLiteral("hu"), QStringLiteral("A váltáshoz indítsd újra a programot")}};
        const QString chosen = language->currentData().toString();
        const QString en = restart.value(QStringLiteral("en"));
        langNote->setText(pending ? restart.value(chosen, en) + QStringLiteral(" · ") + restart.value(i18n::language(), en) : QString());
    };
    langRow->addWidget(new QLabel(i18n::language() == QLatin1String("en") ? QStringLiteral("Language")
                                                                           : QStringLiteral("Language · ") + TR("Nyelv")));
    langRow->addWidget(language);
    langRow->addSpacing(16);
    langRow->addWidget(langNote);
    langRow->addStretch(1);
    auto *langFolder = new QPushButton(TR("Fordítófájlok mappája…"));
    langFolder->setToolTip(TR("Ide tehető egy translations/<kód>.json fájl: új nyelv, vagy egy beépített nyelv felülírása. Újraindítás után érvényes."));
    connect(langFolder, &QPushButton::clicked, this, [] {
        QDir().mkpath(i18n::userTranslationsDir());
        QDesktopServices::openUrl(QUrl::fromLocalFile(i18n::userTranslationsDir()));
    });
    langRow->addWidget(langFolder);
    root->addLayout(langRow);
    root->addSpacing(8);
    connect(language, &QComboBox::activated, this, [language, showNote] {
        QSettings().setValue("ui/language", language->currentData().toString());
        showNote();
    });
    showNote();

    auto *sysCaption = new QLabel(TR("HANGRENDSZER"));
    sysCaption->setObjectName("caption");
    root->addWidget(sysCaption);

    auto *sysRow = new QHBoxLayout;
    auto *backendLabel = new QLabel(TR("Háttérrendszer"));
    backend_ = new QComboBox;
    backend_->addItem(TR("Automatikus"), QString());
#ifdef Q_OS_WIN
    backend_->addItem(QStringLiteral("WASAPI"), QStringLiteral("wasapi"));
    backend_->addItem(QStringLiteral("DirectSound"), QStringLiteral("dsound"));
#elif defined(Q_OS_MACOS)
    backend_->addItem(QStringLiteral("CoreAudio"), QStringLiteral("coreaudio"));
    backend_->addItem(TR("JACK"), QStringLiteral("jack"));
#else
    backend_->addItem(TR("PulseAudio / PipeWire"), QStringLiteral("pulseaudio"));
    backend_->addItem(TR("ALSA (közvetlen)"), QStringLiteral("alsa"));
    backend_->addItem(TR("JACK"), QStringLiteral("jack"));
#endif
    backend_->setMinimumWidth(220);
    backendLabel->setBuddy(backend_);
    auto *rate = new QLabel(TR("Belső mintavétel: 48 000 Hz, sztereó"));
    rate->setObjectName("small");
    sysRow->addWidget(backendLabel);
    sysRow->addWidget(backend_);
    sysRow->addSpacing(16);
    sysRow->addWidget(rate);
    sysRow->addStretch(1);
    root->addLayout(sysRow);
    root->addSpacing(8);

    {
        // Lejátszók száma: két lejátszónál a C nem kap elemet, és eltűnik (a főablakból, a mixerből, a kimenetek közül).
        auto *cap = new QLabel(TR("LEJÁTSZÓK"));
        cap->setObjectName("caption");
        root->addWidget(cap);
        auto *pr = new QHBoxLayout;
        auto *two = new QRadioButton(TR("2 lejátszó (A, B)"));
        two->setObjectName("playersTwo");
        auto *three = new QRadioButton(TR("3 lejátszó (A, B, C)"));
        three->setObjectName("playersThree");
        (main_->playerCount() == 2 ? two : three)->setChecked(true);
        pr->addWidget(two);
        pr->addSpacing(20);
        pr->addWidget(three);
        pr->addStretch(1);
        auto *wizard = new QPushButton(TR("Első beállítás varázsló…"));
        wizard->setToolTip(TR("A stúdió beállítása lépésenként (a mostani beállításokból indul)"));
        pr->addWidget(wizard);
        root->addLayout(pr);
        connect(wizard, &QPushButton::clicked, this, [this] {
            close();
            QTimer::singleShot(0, main_, [m = main_] { m->openFirstStartWizard(); });
        });
        auto *pn = new QLabel(TR("Két lejátszónál a C eltűnik a főablakból és a mixerből, és nem kap elemet; ha egy átmenethez "
                                 "három kellene, az Éter megvárja, amíg egy lejátszó felszabadul. Ha lejátszás közben váltasz, a C "
                                 "akkor tűnik el, amikor elhallgat; a benne várakozó elem visszakerül a playlistbe."));
        pn->setObjectName("small");
        pn->setWordWrap(true);
        root->addWidget(pn);
        connect(two, &QRadioButton::toggled, this, [this](bool on) {
            main_->setPlayerCount(on ? 2 : 3);
            reload();
        });
        root->addSpacing(8);
    }

    auto *outRow = new QHBoxLayout;
    auto *outCaption = new QLabel(TR("KIMENETEK"));
    outCaption->setObjectName("caption");
    auto *refresh = new QPushButton(TR("Eszközlista frissítése"));
    outRow->addWidget(outCaption);
    outRow->addStretch(1);
    outRow->addWidget(refresh);
    root->addLayout(outRow);

    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(10);
    grid->setVerticalSpacing(8);
    grid->setColumnStretch(2, 1);
    const QString names[kRows] = {TR("A lejátszó"), TR("B lejátszó"), TR("C lejátszó"),
                                  TR("Előhallgatás (PFL)"), TR("Cartwall")};
    const char *badges[kRows] = {"badge1", "badge2", "badge3", "badgeP", "badgeP"};
    const QString letters[kRows] = {QStringLiteral("A"), QStringLiteral("B"), QStringLiteral("C"), QStringLiteral("P"), QStringLiteral("W")};
    for (int ch = 0; ch < kRows; ++ch) {
        auto *badge = new QLabel(letters[ch]);
        badge->setObjectName(badges[ch]);
        badge->setAlignment(Qt::AlignCenter);
        auto *name = new QLabel(names[ch]);
        device_[ch] = new QComboBox;
        device_[ch]->setAccessibleName(names[ch] + TR(" kimenete"));
        name->setBuddy(device_[ch]);
        test_[ch] = new QPushButton(TR("Teszthang"));
        test_[ch]->setToolTip(TR("Rövid sípoló hang ezen a kimeneten"));
        state_[ch] = new QLabel;
        state_[ch]->setObjectName("small");
        state_[ch]->setMinimumWidth(90);
        grid->addWidget(badge, ch, 0);
        grid->addWidget(name, ch, 1);
        grid->addWidget(device_[ch], ch, 2);
        grid->addWidget(test_[ch], ch, 3);
        grid->addWidget(state_[ch], ch, 4);
        {
            // Kiegyenlítés a kimeneten: külső hangprocesszor (például Stereo Tool) elé egyenletes jelet ad.
            outProc_[ch] = new QComboBox;
            outProc_[ch]->addItems({TR("Kiegyenlítés: ki"), TR("Kiegyenlítés: enyhe"), TR("Kiegyenlítés: közepes"), TR("Kiegyenlítés: erős"), TR("Külső processzor elé")});
            outProc_[ch]->setItemData(4, TR("A csúcsszintet −6 dB-re állítja (lassú szintezés és −6 dBTP limiter), kompresszor nélkül: a hangosságot és a hangzást a külső processzor adja"), Qt::ToolTipRole);
            outProc_[ch]->setAccessibleName(names[ch] + TR(" kimenetének kiegyenlítése"));
            if (ch == 3)
                outProc_[ch]->setToolTip(TR("Az előhallgatás saját feldolgozása, az adásétól függetlenül. Akkor állítható, ha az előhallgatás külön kimeneten szól."));
            else
            outProc_[ch]->setToolTip(TR("Egyenletes hangerő ezen a kimeneten (AGC, kompresszor és limiter, a kimenet saját szálán). "
                                        "Az eszközre vonatkozik: ha több csatorna ugyanoda szól, közös a beállításuk. A rögzítés és a stream "
                                        "a feldolgozatlan jelet kapja."));
            grid->addWidget(outProc_[ch], ch, 5);
            eq_[ch] = new QPushButton;
            eq_[ch]->setAccessibleName(names[ch] + TR(" kimenetének hangszínszabályzója"));
            eq_[ch]->setToolTip(TR("Ötsávos hangszínszabályzó ezen a kimeneten, a kiegyenlítés előtt. A stream és a rögzítés nem változik."));
            grid->addWidget(eq_[ch], ch, 6);
            connect(eq_[ch], &QPushButton::clicked, this, [this, ch, name = names[ch]] {
                const bool preview = ch == 3 && !main_->previewShared();
                const QString dev = main_->outputDeviceOf(channelOf(ch));
                EqDialog dlg(name, main_->outputEq(dev, preview), this);
                const stream::EqConfig before = dlg.config();
                connect(&dlg, &EqDialog::changed, this, [this, dev, preview, &dlg] { main_->setOutputEq(dev, dlg.config(), preview); });
                if (dlg.exec() != QDialog::Accepted) main_->setOutputEq(dev, before, preview);
                reload();
            });
            connect(outProc_[ch], &QComboBox::activated, this, [this, ch](int index) {
                if (ch == 3) main_->setPreviewPreset(index);
                else main_->setOutputPreset(main_->outputDeviceOf(channelOf(ch)), index);
                reload();
            });
        }

        connect(device_[ch], &QComboBox::activated, this, [this, ch](int index) {
            main_->changeRoute(channelOf(ch), device_[ch]->itemData(index).toString());
        });
        connect(test_[ch], &QPushButton::clicked, this, [this, ch] {
            const int c = channelOf(ch);
            main_->engine()->testTone(c == MainWindow::kCartRoute ? eter::Engine::Cart1 : static_cast<eter::Engine::Channel>(c));
        });
    }
    root->addLayout(grid);

    auto *note = new QLabel(TR("Mindegyik lejátszó külön hangkártyára tehető, például ha a keverőpulton saját fadert kapnak. "
        "Ha több csatorna ugyanoda szól, a program belül keveri össze őket. A voice track és a ráfektetett elemek az A "
        "lejátszó kimenetén szólnak; a cartwall alapból szintén azt követi. A „Kiegyenlítés” egyenletes hangerőt ad a kimeneten, "
        "például egy külső hangprocesszor (Stereo Tool) elé: lassú AGC a −16 LUFS célhangosságra, és (az erősebb "
        "fokozatoknál) kompresszor, plusz true-peak limiter. Az eszköz saját hangszálán fut, nem terheli a programot."));
    note->setObjectName("small");
    note->setWordWrap(true);
    root->addWidget(note);
    root->addSpacing(8);

    {
        // Bemenetek: milyen felvevő eszközöket lát a rendszer, és melyik funkció melyiket használja.
        auto *inCap = new QLabel(TR("BEMENETEK"));
        inCap->setObjectName("caption");
        root->addWidget(inCap);
        QStringList lines;
        for (const eter::DeviceInfo &d : main_->engine()->captureDevices())
            lines << QStringLiteral("• ") + QString::fromStdString(d.name) + (d.isDefault ? TR(" (alapértelmezett)") : QString());
        auto *inList = new QLabel(lines.isEmpty() ? TR("Nem található bemeneti eszköz.") : lines.join(QLatin1Char('\n')));
        inList->setObjectName("inputList");
        inList->setTextInteractionFlags(Qt::TextSelectableByMouse);
        root->addWidget(inList);
        const QString talk = QSettings().value(QStringLiteral("talk/source")).toString();
        const QString talkUse = !talk.startsWith(QLatin1String("in:")) ? TR("az adás (a program kimenete)")
                               : talk.size() == 3                      ? TR("az alapértelmezett bemenet")
                                                                       : talk.mid(3);
        auto *inNote = new QLabel(TR("A bemeneteket a funkciók külön választják: a stream-kódolók forrása a Stream oldalon, a hangbeszéd "
                                     "rögzítése a Logger oldalon (most: %1), az adásrögzítés forrása az Adásrögzítés oldalon, a gyors voice track az alapértelmezett bemenetet használja. "
                                     "A mikrofon a keverőpulton keveredik, a programon nem megy át.").arg(talkUse));
        inNote->setObjectName("small");
        inNote->setWordWrap(true);
        root->addWidget(inNote);
        root->addSpacing(8);
    }

    {
        // Monitor (stúdió hangfal) és fejhallgató: az adás kimeneteit nem érintik.
        const MainWindow::MonitorConfig cfg = MainWindow::monitorConfig();
        auto *cap = new QLabel(TR("MONITOR ÉS FEJHALLGATÓ"));
        cap->setObjectName("caption");
        root->addWidget(cap);
        auto *grid = new QGridLayout;
        grid->setHorizontalSpacing(12);
        grid->setVerticalSpacing(8);
        grid->setColumnStretch(1, 1);
        auto *dev = new QComboBox;
        dev->setObjectName("monitorDevice");
        dev->setAccessibleName(TR("Monitor kimenet"));
        dev->addItem(TR("Nincs külön monitor"), QStringLiteral("@off"));
        dev->addItem(TR("Alapértelmezett kimenet"), QString());
        for (const auto &d : main_->engine()->devices()) dev->addItem(QString::fromStdString(d.name), QString::fromStdString(d.name));
        if (cfg.on && dev->findData(cfg.device) < 0) dev->addItem(cfg.device + QStringLiteral(" (") + TR("nem található") + QLatin1Char(')'), cfg.device);
        dev->setCurrentIndex(cfg.on ? std::max(1, dev->findData(cfg.device)) : 0);
        auto *test = new QPushButton(TR("Teszthang"));
        auto *mode = new QComboBox;
        mode->setAccessibleName(TR("Mit hallgat"));
        mode->addItems({TR("Adás"), TR("Előhallgatás"), TR("Mikrofon (bemenet)")});
        mode->setCurrentIndex(cfg.mode);
        auto *input = new QComboBox;
        input->setAccessibleName(TR("A monitor bemenete"));
        input->addItem(TR("Alapértelmezett bemenet"), QString());
        for (const auto &d : main_->engine()->captureDevices()) input->addItem(QString::fromStdString(d.name), QString::fromStdString(d.name));
        input->setCurrentIndex(std::max(0, input->findData(cfg.input)));
        auto slider = [](double db, const QString &name) {
            auto *s = new QSlider(Qt::Horizontal);
            s->setRange(-60, 6);
            s->setValue(int(std::lround(db)));
            s->setMaximumWidth(260);
            s->setAccessibleName(name);
            return s;
        };
        auto *vol = slider(cfg.db, TR("A monitor hangereje")), *pvol = slider(cfg.phonesDb, TR("Az adás hangereje a fejhallgatóban"));
        auto *volText = new QLabel, *pvolText = new QLabel;
        auto *mute = new QCheckBox(TR("Bekapcsolt mikrofonnál a monitor elnémul"));
        mute->setChecked(cfg.muteOnMic);
        auto *phones = new QCheckBox(TR("A fejhallgatóban (az előhallgatás kimenetén) az adás is szól, ha nincs előhallgatás"));
        phones->setObjectName("phonesProgram");
        phones->setChecked(cfg.phones);
        auto *state = new QLabel;
        state->setObjectName("small");
        state->setWordWrap(true);
        auto *devRow = new QHBoxLayout;
        devRow->addWidget(dev, 1);
        devRow->addWidget(test);
        auto *modeRow = new QHBoxLayout;
        modeRow->addWidget(mode);
        modeRow->addWidget(input, 1);
        auto *volRow = new QHBoxLayout;
        volRow->addWidget(vol, 1);
        volRow->addWidget(volText);
        volRow->addStretch(1);
        auto *pvolRow = new QHBoxLayout;
        pvolRow->addWidget(pvol, 1);
        pvolRow->addWidget(pvolText);
        pvolRow->addStretch(1);
        grid->addWidget(new QLabel(TR("Monitor kimenet")), 0, 0);
        grid->addLayout(devRow, 0, 1);
        grid->addWidget(new QLabel(TR("Mit hallgat")), 1, 0);
        grid->addLayout(modeRow, 1, 1);
        grid->addWidget(new QLabel(TR("Hangerő")), 2, 0);
        grid->addLayout(volRow, 2, 1);
        grid->addWidget(mute, 3, 1);
        grid->addWidget(new QLabel(TR("Fejhallgató")), 4, 0);
        grid->addWidget(phones, 4, 1);
        grid->addWidget(new QLabel(TR("Az adás hangereje")), 5, 0);
        grid->addLayout(pvolRow, 5, 1);
        root->addLayout(grid);
        root->addWidget(state);
        auto *note = new QLabel(TR("A monitor és a fejhallgató kb. 60 ms késéssel követi az adást, és nem hat rá. A „Mikrofon” a hangkártya bemenetét adja a "
                                   "hangfalra: ha a mikrofon hallja a hangfalat, gerjedhet."));
        note->setObjectName("small");
        note->setWordWrap(true);
        root->addWidget(note);
        auto show = [this, dev, test, mode, input, vol, volText, mute, phones, pvol, pvolText, state] {
            const bool on = dev->currentData().toString() != QLatin1String("@off");
            for (QWidget *w : {static_cast<QWidget *>(mode), static_cast<QWidget *>(vol), static_cast<QWidget *>(mute)}) w->setEnabled(on);
            test->setEnabled(on && main_->engine()->monitorOutputOn());
            input->setVisible(mode->currentIndex() == 2);
            pvol->setEnabled(phones->isChecked());
            auto db = [](int v) { return v <= -60 ? TR("néma") : (v > 0 ? QStringLiteral("+") : QString()) + QString::number(v).replace(QLatin1Char('-'), QStringLiteral("−")) + QStringLiteral(" dB"); };
            volText->setText(db(vol->value()));
            pvolText->setText(db(pvol->value()));
            QStringList t;
            if (on && !main_->monitorError().isEmpty()) t << TR("A monitor nem szól: %1").arg(main_->monitorError());
            else if (on && main_->programOn(dev->currentData().toString()))
                t << TR("Ezen a kimeneten az adás is szól: a monitor hangereje és elnémítása arra nem hat. Külön eszközt válassz.");
            if (phones->isChecked() && main_->programOn(main_->outputDeviceOf(eter::Engine::Pfl)))
                t << TR("Az előhallgatás és az adás kimenete ugyanaz, így a fejhallgató beállításának nincs hatása.");
            state->setText(t.join(QLatin1Char('\n')));
            state->setVisible(!t.isEmpty());
        };
        auto store = [dev, mode, input, vol, mute, phones, pvol] {
            MainWindow::MonitorConfig c;
            c.on = dev->currentData().toString() != QLatin1String("@off");
            c.device = c.on ? dev->currentData().toString() : QString();
            c.mode = mode->currentIndex();
            c.input = input->currentData().toString();
            c.db = vol->value();
            c.muteOnMic = mute->isChecked();
            c.phones = phones->isChecked();
            c.phonesDb = pvol->value();
            MainWindow::setMonitorConfig(c);
        };
        for (QComboBox *c : {dev, mode, input})
            connect(c, &QComboBox::activated, this, [this, store, show] { store(); main_->applyMonitor(); show(); });
        for (QSlider *s : {vol, pvol})
            connect(s, &QSlider::valueChanged, this, [this, store, show] { store(); main_->applyMonitorLevel(); show(); });
        for (QCheckBox *c : {mute, phones})
            connect(c, &QCheckBox::toggled, this, [this, store, show] { store(); main_->applyMonitorLevel(); show(); });
        connect(test, &QPushButton::clicked, this, [this] { main_->engine()->testToneMonitor(); });
        connect(main_, &MainWindow::devicesChanged, state, show);
        show();
        root->addSpacing(8);
    }

    {
        // ReplayGain (elemek hangereje): mérés és beállítás a célhangosságra. A fájlokat nem módosítja, csak a lejátszás hangerejét.
        LoudnessScanner *ls = main_->loudness();
        const LoudnessScanner::Config cfg = ls->config();
        auto *cap = new QLabel(QStringLiteral("REPLAYGAIN"));
        cap->setObjectName("caption");
        root->addWidget(cap);
        auto *autoNew = new QCheckBox(TR("Az új elemek mérése és beállítása magától"));
        autoNew->setObjectName("loudnessNew");
        autoNew->setChecked(cfg.measureNew);
        root->addWidget(autoNew);
        auto num = [](double min, double max, double v, const QString &unit) {
            auto *s = new QDoubleSpinBox;
            s->setRange(min, max);
            s->setDecimals(1);
            s->setSingleStep(0.5);
            s->setSuffix(QLatin1Char(' ') + unit);
            s->setValue(v);
            return s;
        };
        auto *target = num(-30, 0, cfg.target, QStringLiteral("LUFS"));
        auto *peak = num(-9, 0, cfg.maxPeak, QStringLiteral("dBTP"));
        auto *row = new QHBoxLayout;
        row->addWidget(new QLabel(TR("Célhangosság")));
        row->addWidget(target);
        row->addSpacing(14);
        row->addWidget(new QLabel(TR("a csúcs legfeljebb")));
        row->addWidget(peak);
        row->addStretch(1);
        root->addLayout(row);
        auto *all = new QPushButton(TR("Az egész hangtár megmérése"));
        auto *state = new QLabel;
        state->setObjectName("small");
        auto *run = new QHBoxLayout;
        run->addWidget(all);
        run->addWidget(state, 1);
        root->addLayout(run);
        auto *note = new QLabel(TR("A fájlok nem változnak: a program a lejátszáskor állítja be a hangerőt. A mérés a háttérben fut, egyszerre egy elemen. "
                                   "Az egész hangtár megmérése után a zenék hangereje az adásban is megváltozik; a kézzel beállított hangerő marad."));
        note->setObjectName("small");
        note->setWordWrap(true);
        root->addWidget(note);
        auto show = [this, all, state] {
            LoudnessScanner *l = main_->loudness();
            if (!l) return;
            const int n = l->pending();
            all->setText(n ? TR("Leállítás") : TR("Az egész hangtár megmérése"));
            state->setText(n ? TR("mérés: még %1 elem").arg(n) : QString());
        };
        auto store = [this, autoNew, target, peak] {
            LoudnessScanner::Config c;
            c.measureNew = autoNew->isChecked();
            c.target = target->value();
            c.maxPeak = peak->value();
            LoudnessScanner::saveConfig(c);
            main_->loudness()->configure(c);
        };
        connect(autoNew, &QCheckBox::toggled, this, [store](bool on) {
            // Az „új” elem: ami a bekapcsolás után kerül a hangtárba.
            if (on) QSettings().setValue(QStringLiteral("loudness/since"), QDateTime::currentSecsSinceEpoch());
            store();
        });
        auto *later = new QTimer(this);                              // az új cél a mért elemekre is érvényes, ha megállt a léptetés
        later->setSingleShot(true);
        later->setInterval(900);
        connect(later, &QTimer::timeout, this, [this, state] {
            main_->loudness()->applyTarget();
        });
        connect(ls, &LoudnessScanner::applyProgress, state, [state](int done, int total) {
            state->setText(done < total ? TR("átszámolás: %1 / %2").arg(done).arg(total)
                                        : total ? TR("%1 mért elem hangereje az új célhoz igazítva").arg(total) : QString());
        });
        for (QDoubleSpinBox *s : {target, peak}) connect(s, &QDoubleSpinBox::valueChanged, this, [store, later] { store(); later->start(); });
        connect(all, &QPushButton::clicked, this, [this, show] {
            LoudnessScanner *l = main_->loudness();
            if (l->pending()) l->stop();
            else if (QMessageBox::question(this, TR("Az egész hangtár megmérése"),
                                           TR("A megmért elemek hangereje a célhangosságra áll be, és ez az adásban is hallható. Indulhat?")) == QMessageBox::Yes)
                l->measureLibrary();
            show();
        });
        connect(ls, &LoudnessScanner::statusChanged, all, show);
        show();
        root->addSpacing(8);
    }

    {
        // Élő stream: meddig próbál újrakapcsolódni adásban, mielőtt továbblép a következő elemre.
        auto *cap = new QLabel(TR("ÉLŐ STREAM"));
        cap->setObjectName("caption");
        root->addWidget(cap);
        auto *row = new QHBoxLayout;
        auto *giveUp = new QSpinBox;
        giveUp->setObjectName("streamGiveUp");
        giveUp->setRange(3, 120);
        giveUp->setSuffix(TR(" mp"));
        giveUp->setValue(QtStreamInput::giveUpMs() / 1000);
        row->addWidget(new QLabel(TR("Ha a stream adásban megszakad, ennyi ideig próbál újrakapcsolódni:")));
        row->addWidget(giveUp);
        row->addStretch(1);
        root->addLayout(row);
        auto *sn = new QLabel(TR("Utána a playlist következő eleme indul. Az élő streamet a hangtárban az Importálás → Élő "
                                 "stream… menüponttal lehet felvenni."));
        sn->setObjectName("small");
        sn->setWordWrap(true);
        root->addWidget(sn);
        connect(giveUp, &QSpinBox::valueChanged, this, [](int s) {
            QtStreamInput::setGiveUpMs(s * 1000);
            QSettings().setValue("stream/giveUpS", s);
        });
    }

    {
        // A beállítások automatikus mentése (gépenként): időnként egy mappába, a régebbiek forognak; Eszközök → Beállítások visszaállítása.
        auto *cap = new QLabel(TR("BEÁLLÍTÁSOK AUTOMATIKUS MENTÉSE"));
        cap->setObjectName("caption");
        root->addWidget(cap);
        auto *on = new QCheckBox(TR("A fontos beállítások (elrendezés, hangeszközök, MIDI, kapcsolatok …) automatikus mentése"));
        on->setObjectName("autosaveEnabled");
        on->setChecked(settingsx::autoEnabled());
        root->addWidget(on);
        auto *box = new QWidget;
        auto *bl = new QFormLayout(box);
        bl->setContentsMargins(26, 0, 0, 0);
        auto *aiv = new QComboBox;
        aiv->setObjectName("autosaveInterval");
        aiv->addItem(TR("óránként"), QStringLiteral("hourly"));
        aiv->addItem(TR("naponta"), QStringLiteral("daily"));
        aiv->addItem(TR("hetente"), QStringLiteral("weekly"));
        aiv->setCurrentIndex(std::max(0, aiv->findData(settingsx::autoInterval())));
        bl->addRow(TR("Mentés gyakorisága:"), aiv);
        auto *keep = new QSpinBox;
        keep->setRange(5, 100);
        keep->setValue(settingsx::autoKeep());
        keep->setToolTip(TR("Ennyi mentést őriz meg; a régebbieket törli."));
        bl->addRow(TR("Megőrzött mentések:"), keep);
        auto *dirRow = new QHBoxLayout;
        auto *dirEdit = new QLineEdit(QDir::toNativeSeparators(settingsx::autoDir()));
        dirEdit->setReadOnly(true);
        dirEdit->setAccessibleName(TR("A mentések mappája"));
        auto *dirBtn = new QPushButton(TR("Mappa…"));
        auto *dirOpen = new QPushButton(TR("Megnyitás"));
        auto *dirDef = new QPushButton(TR("Alapértelmezett"));
        dirRow->addWidget(dirEdit, 1);
        dirRow->addWidget(dirBtn);
        dirRow->addWidget(dirOpen);
        dirRow->addWidget(dirDef);
        bl->addRow(TR("Mappa:"), dirRow);
        auto *actRow = new QHBoxLayout;
        auto *saveNow = new QPushButton(TR("Mentés most"));
        auto *restore = new QPushButton(TR("Visszaállítás mentésből…"));
        auto *status = new QLabel;
        status->setObjectName("small");
        auto refreshStatus = [status] {
            const QDateTime last = settingsx::autoLast();
            status->setText(last.isValid() ? TR("utolsó mentés: %1 · %2 mentés a mappában")
                                                 .arg(i18n::locale().toString(last, QLocale::ShortFormat), QString::number(settingsx::autoBackups().size()))
                                           : TR("még nem készült mentés"));
        };
        refreshStatus();
        actRow->addWidget(saveNow);
        actRow->addWidget(restore);
        actRow->addWidget(status, 1);
        bl->addRow(QString(), actRow);
        root->addWidget(box);
        auto *note = new QLabel(TR("A jelszavak és tokenek nem kerülnek a mentésbe. A hangtár, a playlistek és az ütemező az adatbázisban vannak, "
                                   "azokat ez nem menti. Visszaállításkor a beállítások a következő indításkor töltődnek be."));
        note->setObjectName("small");
        note->setWordWrap(true);
        auto *noteWrap = new QHBoxLayout;
        noteWrap->setContentsMargins(26, 0, 0, 0);
        noteWrap->addWidget(note);
        root->addLayout(noteWrap);
        box->setEnabled(on->isChecked());
        connect(on, &QCheckBox::toggled, this, [box](bool v) {
            settingsx::setAutoEnabled(v);
            box->setEnabled(v);
        });
        connect(aiv, &QComboBox::activated, this, [aiv] { settingsx::setAutoInterval(aiv->currentData().toString()); });
        connect(keep, &QSpinBox::valueChanged, this, [](int n) { settingsx::setAutoKeep(n); });
        connect(dirBtn, &QPushButton::clicked, this, [this, dirEdit, refreshStatus] {
            const QString d = QFileDialog::getExistingDirectory(this, TR("A mentések mappája"), settingsx::autoDir());
            if (d.isEmpty()) return;
            settingsx::setAutoDir(d);
            dirEdit->setText(QDir::toNativeSeparators(d));
            refreshStatus();
        });
        connect(dirDef, &QPushButton::clicked, this, [dirEdit, refreshStatus] {
            settingsx::setAutoDir(QString());
            dirEdit->setText(QDir::toNativeSeparators(settingsx::autoDir()));
            refreshStatus();
        });
        connect(dirOpen, &QPushButton::clicked, this, [] {
            QDir().mkpath(settingsx::autoDir());
            QDesktopServices::openUrl(QUrl::fromLocalFile(settingsx::autoDir()));
        });
        connect(saveNow, &QPushButton::clicked, this, [this, status, refreshStatus] {
            QString err;
            bool same = false;
            if (!settingsx::autoSaveNow(nullptr, &err, &same)) {
                status->setText(TR("A mentés nem sikerült: %1").arg(err));
                return;
            }
            refreshStatus();
            if (same) status->setText(status->text() + TR(" · nem változott semmi az előző mentés óta"));
        });
        connect(restore, &QPushButton::clicked, this, [this] { settingsx::restoreDialog(this); });
    }

    {
        // Frissítések: új verzió keresése a GitHubon (gépenként).
        auto *cap = new QLabel(TR("FRISSÍTÉSEK"));
        cap->setObjectName("caption");
        root->addWidget(cap);
        auto *upd = new QCheckBox(TR("Új verzió keresése (indításkor és a megadott időközönként)"));
        upd->setObjectName("updateEnabled");
        upd->setChecked(UpdateCheck::enabled());
        root->addWidget(upd);
        auto *pre = new QCheckBox(TR("az előzetes (teszt) kiadásokról is szóljon"));
        pre->setChecked(UpdateCheck::includePrereleases());
        auto *preRow = new QHBoxLayout;
        preRow->setContentsMargins(26, 0, 0, 0);
        preRow->addWidget(pre);
        preRow->addStretch(1);
        root->addLayout(preRow);
        auto *ivRow = new QHBoxLayout;
        ivRow->setContentsMargins(26, 0, 0, 0);
        auto *iv = new QComboBox;
        iv->setObjectName("updateInterval");
        iv->addItem(TR("óránként"), QStringLiteral("hourly"));
        iv->addItem(TR("naponta"), QStringLiteral("daily"));
        iv->addItem(TR("hetente"), QStringLiteral("weekly"));
        iv->setCurrentIndex(std::max(0, iv->findData(UpdateCheck::interval())));
        connect(iv, &QComboBox::activated, this, [iv] { UpdateCheck::setInterval(iv->currentData().toString()); });
        ivRow->addWidget(new QLabel(TR("Keresés gyakorisága:")));
        ivRow->addWidget(iv);
        ivRow->addStretch(1);
        root->addLayout(ivRow);
        auto *nowRow = new QHBoxLayout;
        nowRow->setContentsMargins(26, 0, 0, 0);
        auto *checkNow = new QPushButton(TR("Keresés most"));
        auto *result = new QLabel;
        result->setObjectName("small");
        if (const QDateTime last = UpdateCheck::lastCheck(); last.isValid())
            result->setText(TR("utoljára ellenőrizve: %1").arg(i18n::locale().toString(last, QLocale::ShortFormat)));
        nowRow->addWidget(checkNow);
        nowRow->addWidget(result, 1);
        root->addLayout(nowRow);
        auto *skipped = new QLabel;
        skipped->setObjectName("small");
        skipped->setWordWrap(true);
        skipped->setTextInteractionFlags(Qt::TextBrowserInteraction);
        auto showSkipped = [skipped] {
            const QString v = UpdateCheck::skippedVersion();
            skipped->setText(TR("Csak a kiadás adatait kérdezi le az eter.co.hu weboldalról (tartalékként a GitHubtól), mást nem küld. Nem tölt "
                                "le és nem telepít magától: új verziónál az állapotsorban jelez, és a letöltés a böngészőben nyílik "
                                "meg.")
                             + (v.isEmpty() ? QString() : QStringLiteral(" ") + TR("Elrejtett verzió: %1 (<a href='#'>újra mutasd</a>)").arg(v)));
        };
        showSkipped();
        auto *skipWrap = new QHBoxLayout;
        skipWrap->setContentsMargins(26, 0, 0, 0);
        skipWrap->addWidget(skipped);
        root->addLayout(skipWrap);
        connect(skipped, &QLabel::linkActivated, this, [this, showSkipped] {
            UpdateCheck::setSkippedVersion(QString());
            showSkipped();
            if (main_->updateCheck()) main_->updateCheck()->checkNow(false);
        });
        connect(upd, &QCheckBox::toggled, this, [pre](bool on) {
            UpdateCheck::setEnabled(on);
            pre->setEnabled(on);
        });
        pre->setEnabled(upd->isChecked());
        connect(pre, &QCheckBox::toggled, this, [](bool on) { UpdateCheck::setIncludePrereleases(on); });
        iv->setEnabled(upd->isChecked());
        connect(upd, &QCheckBox::toggled, iv, &QWidget::setEnabled);
        connect(checkNow, &QPushButton::clicked, this, [this, result, checkNow] {
            UpdateCheck *uc = main_->updateCheck();
            if (!uc) return;
            result->setText(TR("keresés…"));
            result->setStyleSheet(QString());
            checkNow->setEnabled(false);
            QPointer<QLabel> res(result);
            QPointer<QPushButton> btn(checkNow);
            auto *conn = new QMetaObject::Connection;
            *conn = connect(uc, &UpdateCheck::checked, this, [res, btn, conn](bool ok, const QString &msg) {
                QObject::disconnect(*conn);
                delete conn;
                if (btn) btn->setEnabled(true);
                if (!res) return;
                res->setText(msg);
                res->setStyleSheet(ok ? QStringLiteral("color: #3fb950;") : QStringLiteral("color: #ff8a84;"));
            });
            uc->checkNow(true);
        });
    }

    root->addStretch(1);

    // Adásrögzítés (logger)
    addBusesPage(newPage(TR("Hangbuszok")));
    root = newPage(TR("Adásrögzítés"));
    {
        auto *cap = new QLabel(TR("ADÁSRÖGZÍTÉS (LOGGER)"));
        cap->setObjectName("caption");
        root->addWidget(cap);
        auto *about = new QLabel(TR("Az adásba szóló jelet (lejátszók, voice track, ráfektetett elemek, cartwall) vagy egy hangkártya-bemenetet "
                                    "rögzít óránként új MP3 fájlba, az előhallgatás nélkül. A megőrzési időnél régebbi fájlokat "
                                    "magától törli (csak a saját, „Eter-…” nevű fájljait)."));
        about->setObjectName("small");
        about->setWordWrap(true);
        root->addWidget(about);
        QSettings ls;
        auto *on = new QCheckBox(TR("Rögzítés bekapcsolva"));
        on->setChecked(ls.value("logger/enabled", false).toBool());
        root->addWidget(on);
        auto *g = new QGridLayout;
        g->setHorizontalSpacing(10);
        g->setVerticalSpacing(8);
        g->setColumnStretch(1, 1);
        auto *folder = new QLineEdit(ls.value("logger/folder").toString());
        folder->setObjectName("loggerFolder");
        connect(this, &SettingsDialog::storageChanged, folder, [folder] {
            folder->setText(QDir::toNativeSeparators(paths::own(paths::Logger)));
            folder->setPlaceholderText(QDir::toNativeSeparators(paths::configured(paths::Logger)));
        });
        folder->setPlaceholderText(QDir::toNativeSeparators(paths::configured(paths::Logger)));
        auto *browse = new QPushButton(TR("Tallózás…"));
        auto *openDir = new QPushButton(TR("Megnyitás"));
        g->addWidget(new QLabel(TR("Mappa")), 2, 0);
        g->addWidget(folder, 2, 1);
        g->addWidget(browse, 2, 2);
        g->addWidget(openDir, 2, 3);
        // Miről rögzítsen: a program kimenete vagy egy hangkártya-bemenet (például a processzor utáni adásjel).
        auto *source = new QComboBox;
        source->setObjectName("loggerSource");
        source->setAccessibleName(TR("Forrás"));
        source->addItem(TR("Fő kimenet (a program hangja)"), QString());
        source->addItem(TR("Bemenet: alapértelmezett"), QStringLiteral("in:"));
        for (const eter::DeviceInfo &d : main_->engine()->captureDevices())
            source->addItem(TR("Bemenet: %1").arg(QString::fromStdString(d.name)), QStringLiteral("in:") + QString::fromStdString(d.name));
        {
            const QString cur = ls.value("logger/source").toString();
            int si = source->findData(cur);
            if (si < 0) {
                source->addItem(TR("Bemenet: %1 (nem található)").arg(cur.mid(3)), cur);
                si = source->count() - 1;
            }
            source->setCurrentIndex(si);
        }
        g->addWidget(new QLabel(TR("Forrás")), 0, 0);
        g->addWidget(source, 0, 1, 1, 3);
        auto *inputBox = new QWidget;
        auto *ib = new QVBoxLayout(inputBox);
        ib->setContentsMargins(0, 0, 0, 4);
        ib->setSpacing(5);
        auto *inHelp = new QLabel(TR("Bemenetről a ténylegesen kimenő jel rögzíthető, például a keverőpultról vagy a hangprocesszorból visszavezetve. "
                                     "Ugyanazt a bemenetet a stream is használhatja; egy playlist-vonalbemenet elem viszont nem, amíg a rögzítés fogja."));
        inHelp->setObjectName("small");
        inHelp->setWordWrap(true);
        ib->addWidget(inHelp);
        auto *meterRow = new QHBoxLayout;
        auto *bars = new QVBoxLayout;
        bars->setSpacing(2);
        QProgressBar *meter[2];
        for (int c = 0; c < 2; ++c) {
            meter[c] = new QProgressBar;
            meter[c]->setObjectName(c ? "loggerMeterR" : "loggerMeterL");
            meter[c]->setRange(0, 60);
            meter[c]->setTextVisible(false);
            meter[c]->setFixedHeight(6);
            theme::rawCss(meter[c]);
            meter[c]->setStyleSheet(theme::css(QStringLiteral("QProgressBar { background: #121418; border: 0; border-radius: 3px; }"
                                                              "QProgressBar::chunk { background: #45d483; border-radius: 3px; }")));
            bars->addWidget(meter[c]);
        }
        meterRow->addLayout(bars, 1);
        auto *level = new QLabel;
        level->setObjectName("small");
        level->setMinimumWidth(110);
        meterRow->addWidget(level);
        ib->addLayout(meterRow);
        auto *shared = new QLabel;
        shared->setObjectName("small");
        shared->setWordWrap(true);
        ib->addWidget(shared);
        auto *fallback = new QCheckBox(TR("Ha a bemenet kiesik, addig a program kimenetét rögzíti (és jelzi)"));
        fallback->setObjectName("loggerFallback");
        fallback->setChecked(ls.value("logger/fallback", true).toBool());
        ib->addWidget(fallback);
        g->addWidget(inputBox, 1, 1, 1, 3);
        // A szintmérő csak addig tartja nyitva a bemenetet, amíg a lap látszik.
        auto *meterTimer = new QTimer(this);
        auto meterTick = [this, source, inputBox, level, shared, m0 = meter[0], m1 = meter[1]] {
            const QString src = source->currentData().toString();
            const bool input = src.startsWith(QLatin1String("in:"));
            inputBox->setVisible(input);
            if (!input || !source->isVisible()) {
                main_->setLoggerProbe(QString());
                return;
            }
            const QString dev = src.size() > 3 ? src.mid(3) : QStringLiteral("");
            QString err;
            if (!main_->setLoggerProbe(dev, &err)) {
                m0->setValue(0);
                m1->setValue(0);
                level->setText(TR("nem nyitható meg"));
                level->setToolTip(err);
                return;
            }
            const QPair<float, float> pk = main_->takeInputPeak(dev);
            auto db = [](float v) { return v > 0.001f ? 20.0 * std::log10(double(v)) : -60.0; };
            m0->setValue(std::clamp(int(60 + db(pk.first)), 0, 60));
            m1->setValue(std::clamp(int(60 + db(pk.second)), 0, 60));
            const double top = db(std::max(pk.first, pk.second));
            level->setText(top <= -60 ? TR("nincs jel") : TR("Szint %1 dB").arg(int(std::lround(top))));
            level->setToolTip(QString());
            const QStringList names = main_->streamsUsingInput(dev);
            shared->setVisible(!names.isEmpty());
            shared->setText(TR("Ugyanezt a bemenetet használja még: „%1” stream. A kettő nem zavarja egymást.").arg(names.join(QStringLiteral("”, „"))));
        };
        connect(meterTimer, &QTimer::timeout, this, meterTick);
        connect(source, &QComboBox::currentIndexChanged, this, meterTick);
        connect(this, &QDialog::finished, this, [this] { main_->setLoggerProbe(QString()); });
        meterTimer->start(150);
        inputBox->setVisible(source->currentData().toString().startsWith(QLatin1String("in:")));
        shared->hide();
        auto *kbps = new QComboBox;
        for (int k : {64, 96, 128, 160, 192, 256, 320}) kbps->addItem(TR("%1 kbit/s").arg(k), k);
        kbps->setCurrentIndex(std::max(0, kbps->findData(ls.value("logger/kbps", 128).toInt())));
        g->addWidget(new QLabel(TR("Minőség")), 3, 0);
        g->addWidget(kbps, 3, 1, Qt::AlignLeft);
        // Megőrzés: napokban, vagy örökre (a beállításban 0).
        auto *days = new QSpinBox;
        days->setRange(1, 3650);
        days->setSuffix(TR(" nap"));
        const int loggerDays = ls.value("logger/days", 30).toInt();
        days->setValue(loggerDays > 0 ? loggerDays : 30);
        auto *keepForever = new QCheckBox(TR("Örökre megőrzés (soha nem töröl)"));
        keepForever->setObjectName("loggerForever");
        keepForever->setChecked(loggerDays <= 0);
        days->setEnabled(!keepForever->isChecked());
        connect(keepForever, &QCheckBox::toggled, days, [days](bool on) { days->setEnabled(!on); });
        auto *keepRow = new QHBoxLayout;
        keepRow->addWidget(days);
        keepRow->addSpacing(12);
        keepRow->addWidget(keepForever);
        keepRow->addStretch(1);
        g->addWidget(new QLabel(TR("Megőrzés")), 4, 0);
        g->addLayout(keepRow, 4, 1, 1, 3);
        root->addLayout(g);

        // Mikor rögzítsen: folyamatosan, vagy csak a heti időrend óráiban (minden héten ugyanígy).
        auto *whenRow = new QHBoxLayout;
        auto *whenCap = new QLabel(TR("Mikor rögzítsen?"));
        whenCap->setStyleSheet(theme::css(QStringLiteral("font-weight: 600;")));
        whenRow->addWidget(whenCap);
        whenRow->addStretch(1);
        auto *whenSwitch = new QWidget;
        whenSwitch->setObjectName("modeSwitch");
        whenSwitch->setAttribute(Qt::WA_StyledBackground);
        auto *wl = new QHBoxLayout(whenSwitch);
        wl->setContentsMargins(2, 2, 2, 2);
        wl->setSpacing(2);
        auto *always = new QToolButton;
        always->setText(TR("Folyamatosan"));
        auto *weekly = new QToolButton;
        weekly->setText(TR("Heti időrend szerint"));
        weekly->setObjectName("loggerWeekly");
        for (QToolButton *b : {always, weekly}) {
            b->setCheckable(true);
            b->setAutoExclusive(true);
            wl->addWidget(b);
        }
        const bool isWeekly = ls.value("logger/weekly", false).toBool();
        (isWeekly ? weekly : always)->setChecked(true);
        whenRow->addWidget(whenSwitch);
        root->addLayout(whenRow);
        auto *weekBox = new QWidget;
        auto *wb = new QVBoxLayout(weekBox);
        wb->setContentsMargins(0, 0, 0, 0);
        wb->setSpacing(8);
        auto *weekHelp = new QLabel(TR("Kattints vagy húzd végig az egeret az órákon; a nap nevére kattintva az egész nap átvált. "
                                       "A narancs órákban rögzít, minden héten ugyanígy. A fájlok továbbra is óránként készülnek."));
        weekHelp->setObjectName("small");
        weekHelp->setWordWrap(true);
        wb->addWidget(weekHelp);
        auto *presets = new QHBoxLayout;
        presets->setSpacing(6);
        auto *grid = new LoggerWeekGrid;
        grid->setObjectName("loggerWeekGrid");
        grid->setHours(ProgramLogger::Config::parseHours(ls.value("logger/hours").toString()));
        auto preset = [presets, grid](const QString &text, std::function<bool(int, int)> f) {
            auto *b = new QPushButton(text);
            presets->addWidget(b);
            QObject::connect(b, &QPushButton::clicked, grid, [grid, f] {
                LoggerWeekGrid::Hours h{};
                for (int d = 0; d < 7; ++d)
                    for (int hr = 0; hr < 24; ++hr) h[size_t(d * 24 + hr)] = f(d, hr);
                grid->setHours(h);
                if (grid->changed) grid->changed();
            });
        };
        preset(TR("Hétköznap 6–10"), [](int d, int h) { return d < 5 && h >= 6 && h < 10; });
        preset(TR("Hétköznap egész nap"), [](int d, int) { return d < 5; });
        preset(TR("Hétvége egész nap"), [](int d, int) { return d >= 5; });
        preset(TR("Mind"), [](int, int) { return true; });
        preset(TR("Egyik sem"), [](int, int) { return false; });
        presets->addStretch(1);
        wb->addLayout(presets);
        wb->addWidget(grid);
        auto *weekSum = new QLabel;
        weekSum->setObjectName("small");
        weekSum->setWordWrap(true);
        wb->addWidget(weekSum);
        weekBox->setVisible(isWeekly);
        root->addWidget(weekBox);
        connect(weekly, &QToolButton::toggled, weekBox, &QWidget::setVisible);

        auto *size = new QLabel;
        size->setObjectName("small");
        root->addWidget(size);
        auto *applyRow = new QHBoxLayout;
        auto *apply = new QPushButton(TR("Alkalmazás"));
        applyRow->addWidget(apply);
        applyRow->addStretch(1);
        root->addLayout(applyRow);
        auto *status = new QLabel;
        status->setObjectName("small");
        status->setWordWrap(true);
        status->setTextInteractionFlags(Qt::TextSelectableByMouse);
        root->addWidget(status);
        auto estimate = [size, kbps, days, keepForever, weekly, grid, weekSum] {
            const int mbHour = kbps->currentData().toInt() * 1000 / 8 * 3600 / 1000000;
            if (weekly->isChecked()) {
                // Heti időrend: a heti órák számából.
                int week = 0;
                for (bool b : grid->hours()) week += b;
                const double gbHour = kbps->currentData().toInt() * 1000.0 / 8 * 3600 / 1e9;
                ProgramLogger::Config c;
                c.enabled = true;
                c.weekly = true;
                c.hours = grid->hours();
                const QDateTime now = eter::now();
                const QDateTime next = c.nextStart(now);
                const QString nowText = c.activeAt(now) ? TR("rögzít (%1-ig)").arg(c.slotEnd(now).toString(QStringLiteral("HH:mm")))
                                        : next.isValid() ? TR("nem rögzít · következő: %1").arg(MainWindow::loggerWhen(next))
                                                         : TR("nincs kijelölt óra");
                weekSum->setText(TR("Hetente %1 óra · most: %2").arg(week).arg(nowText));
                if (keepForever->isChecked())
                    size->setText(TR("Helyigény: kb. %1 MB óránként, %2 GB hetente; örök megőrzésnél a mappa folyamatosan nő.")
                                      .arg(mbHour).arg(i18n::locale().toString(gbHour * week, 'f', 1)));
                else
                    size->setText(TR("Helyigény: kb. %1 MB óránként, %2 GB a teljes megőrzési időre.")
                                      .arg(mbHour).arg(i18n::locale().toString(gbHour * week * days->value() / 7.0, 'f', 1)));
                return;
            }
            if (keepForever->isChecked()) {
                const double gbDay = kbps->currentData().toInt() * 1000.0 / 8 * 3600 * 24 / 1e9;
                size->setText(TR("Helyigény: kb. %1 MB óránként, %2 GB naponta; örök megőrzésnél a mappa folyamatosan nő.")
                                  .arg(mbHour).arg(i18n::locale().toString(gbDay, 'f', 1)));
                return;
            }
            const double gb = kbps->currentData().toInt() * 1000.0 / 8 * 3600 * 24 * days->value() / 1e9;
            size->setText(TR("Helyigény: kb. %1 MB óránként, %2 GB a teljes megőrzési időre.")
                              .arg(mbHour)
                              .arg(i18n::locale().toString(gb, 'f', 1)));
        };
        estimate();
        connect(kbps, &QComboBox::activated, this, estimate);
        connect(days, &QSpinBox::valueChanged, this, estimate);
        connect(keepForever, &QCheckBox::toggled, this, estimate);
        connect(weekly, &QToolButton::toggled, this, estimate);
        grid->changed = estimate;
        connect(browse, &QPushButton::clicked, this, [this, folder] {
            const QString d = QFileDialog::getExistingDirectory(this, TR("Az adásrögzítés mappája"),
                                                                folder->text().isEmpty() ? paths::dir(paths::Logger) : folder->text());
            if (!d.isEmpty()) folder->setText(QDir::toNativeSeparators(d));
        });
        connect(openDir, &QPushButton::clicked, this, [folder] {
            const QString d = folder->text().isEmpty() ? paths::dir(paths::Logger) : folder->text();
            QDir().mkpath(d);
            QDesktopServices::openUrl(QUrl::fromLocalFile(d));
        });
        connect(apply, &QPushButton::clicked, this, [this, on, folder, kbps, days, keepForever, status, weekly, grid, source, fallback] {
            QSettings s;
            s.setValue("logger/enabled", on->isChecked());
            s.setValue("logger/weekly", weekly->isChecked());
            s.setValue("logger/hours", ProgramLogger::Config::hoursString(grid->hours()));
            s.setValue("logger/folder", QDir::fromNativeSeparators(folder->text().trimmed()));
            s.setValue("logger/source", source->currentData().toString());
            s.setValue("logger/fallback", fallback->isChecked());
            s.setValue("logger/kbps", kbps->currentData().toInt());
            s.setValue("logger/days", keepForever->isChecked() ? 0 : days->value());
            paths::forget();
            main_->configureLogger();
            emit storageApplied();
            status->setText(TR("Állapot: %1").arg(main_->loggerStatus()));
        });
        auto *t = new QTimer(this);
        connect(t, &QTimer::timeout, this, [this, status] { status->setText(TR("Állapot: %1").arg(main_->loggerStatus())); });
        t->start(1000);
        status->setText(TR("Állapot: %1").arg(main_->loggerStatus()));

        // Beszéd automatikus felvétele: külön fájlokba, egy mappába; alapból kikapcsolva.
        root->addSpacing(14);
        auto *tcap = new QLabel(TR("BESZÉD AUTOMATIKUS FELVÉTELE"));
        tcap->setObjectName("caption");
        root->addWidget(tcap);
        auto *tabout = new QLabel(TR("Az adás hangját (vagy a mikrofon bemenetét) külön fájlokba menti, de csak amíg a kiválasztott feltétel "
                                     "teljesül (leáll a lejátszás, és/vagy be van kapcsolva a mikrofon) és tényleg hang van: a csendet nem rögzíti, a 2 másodpercnél rövidebb felvételt eldobja, "
                                     "a 30 percnél hosszabbat kettévágja. Egy beszéd egy MP3 fájl („Beszed-…”)."));
        tabout->setObjectName("small");
        tabout->setWordWrap(true);
        root->addWidget(tabout);
        QSettings ts;
        auto *ton = new QCheckBox(TR("A beszéd automatikus felvétele bekapcsolva"));
        ton->setObjectName("talkEnabled");
        ton->setChecked(ts.value("talk/enabled", false).toBool());
        root->addWidget(ton);
        auto *tg = new QGridLayout;
        tg->setHorizontalSpacing(10);
        tg->setVerticalSpacing(8);
        tg->setColumnStretch(1, 1);
        const int oldTrig = std::clamp(ts.value("talk/trigger", 2).toInt(), 0, 2);   // új telepítésen mindkettő
        auto *onStop = new QCheckBox(TR("ha leáll a lejátszás (egyik lejátszó sem szól)"));
        onStop->setObjectName("talkOnStop");
        onStop->setChecked(ts.value("talk/onStop", oldTrig != 1).toBool());
        auto *onMic = new QCheckBox(TR("ha be van kapcsolva a mikrofon (F8, MIDI-gomb vagy a Mikrofon gomb)"));
        onMic->setObjectName("talkOnMic");
        onMic->setToolTip(TR("A mikrofon bekapcsolásakor a felvétel rögtön indul, akkor is, ha még nem szól semmi, és a mikrofon kikapcsolásáig tart, amíg hang van."));
        onMic->setChecked(ts.value("talk/onMic", oldTrig != 0).toBool());
        auto *when = new QVBoxLayout;
        when->setSpacing(4);
        when->addWidget(onStop);
        when->addWidget(onMic);
        tg->addWidget(new QLabel(TR("Mikor induljon")), 0, 0, Qt::AlignTop);
        tg->addLayout(when, 0, 1, 1, 3);
        auto *srcBox = new QComboBox;
        srcBox->setObjectName("talkSource");
        srcBox->addItem(TR("Az adás (a program kimenete, a mikrofonnal együtt)"), QString());
        srcBox->addItem(TR("Bemenet: az alapértelmezett bemenet (például a mikrofon)"), QStringLiteral("in:"));
        for (const eter::DeviceInfo &d : main_->engine()->captureDevices())
            srcBox->addItem(TR("Bemenet: %1").arg(QString::fromStdString(d.name)), QStringLiteral("in:") + QString::fromStdString(d.name));
        {
            const QString cur = ts.value("talk/source").toString();
            int si = srcBox->findData(cur);
            if (si < 0) {
                srcBox->addItem(TR("Bemenet: %1 (nem található)").arg(cur.mid(3)), cur);
                si = srcBox->count() - 1;
            }
            srcBox->setCurrentIndex(si);
        }
        srcBox->setToolTip(TR("Miről rögzítsen. Bemenetről rögzítve csak a mikrofon hangja kerül a fájlba, a zene és a jingle nem. "
                              "Ha ugyanezt a bemenetet a Stream oldal is használja, válaszd inkább az adást."));
        tg->addWidget(new QLabel(TR("Miről rögzítsen")), 4, 0);
        tg->addWidget(srcBox, 4, 1, 1, 3);
        auto *tfolder = new QLineEdit(ts.value("talk/folder").toString());
        tfolder->setPlaceholderText(QDir::toNativeSeparators(paths::configured(paths::Talk)));
        tfolder->setObjectName("talkFolder");
        connect(this, &SettingsDialog::storageChanged, tfolder, [tfolder] {
            tfolder->setText(QDir::toNativeSeparators(paths::own(paths::Talk)));
            tfolder->setPlaceholderText(QDir::toNativeSeparators(paths::configured(paths::Talk)));
        });
        auto *tbrowse = new QPushButton(TR("Tallózás…"));
        auto *topen = new QPushButton(TR("Megnyitás"));
        tg->addWidget(new QLabel(TR("Mappa")), 1, 0);
        tg->addWidget(tfolder, 1, 1);
        tg->addWidget(tbrowse, 1, 2);
        tg->addWidget(topen, 1, 3);
        auto *tkbps = new QComboBox;
        for (int k : {64, 96, 128, 160, 192}) tkbps->addItem(TR("%1 kbit/s").arg(k), k);
        tkbps->setCurrentIndex(std::max(0, tkbps->findData(ts.value("talk/kbps", 128).toInt())));
        tg->addWidget(new QLabel(TR("Minőség")), 2, 0);
        tg->addWidget(tkbps, 2, 1, Qt::AlignLeft);
        auto *tdays = new QSpinBox;
        tdays->setRange(1, 3650);
        tdays->setSuffix(TR(" nap"));
        const int talkDays = ts.value("talk/days", 30).toInt();
        tdays->setValue(talkDays > 0 ? talkDays : 30);
        auto *tforever = new QCheckBox(TR("Örökre megőrzés (soha nem töröl)"));
        tforever->setObjectName("talkForever");
        tforever->setChecked(talkDays <= 0);
        tdays->setEnabled(!tforever->isChecked());
        connect(tforever, &QCheckBox::toggled, tdays, [tdays](bool on) { tdays->setEnabled(!on); });
        auto *tkeepRow = new QHBoxLayout;
        tkeepRow->addWidget(tdays);
        tkeepRow->addSpacing(12);
        tkeepRow->addWidget(tforever);
        tkeepRow->addStretch(1);
        tg->addWidget(new QLabel(TR("Megőrzés")), 3, 0);
        tg->addLayout(tkeepRow, 3, 1, 1, 3);
        root->addLayout(tg);
        auto *tapplyRow = new QHBoxLayout;
        auto *tapply = new QPushButton(TR("Alkalmazás"));
        tapplyRow->addWidget(tapply);
        tapplyRow->addStretch(1);
        root->addLayout(tapplyRow);
        auto *tstatus = new QLabel;
        tstatus->setObjectName("small");
        tstatus->setWordWrap(true);
        tstatus->setTextInteractionFlags(Qt::TextSelectableByMouse);
        root->addWidget(tstatus);
        connect(tbrowse, &QPushButton::clicked, this, [this, tfolder] {
            const QString d = QFileDialog::getExistingDirectory(this, TR("A beszédfelvételek mappája"),
                                                                tfolder->text().isEmpty() ? paths::dir(paths::Talk) : tfolder->text());
            if (!d.isEmpty()) tfolder->setText(QDir::toNativeSeparators(d));
        });
        connect(topen, &QPushButton::clicked, this, [tfolder] {
            const QString d = tfolder->text().isEmpty() ? paths::dir(paths::Talk) : tfolder->text();
            QDir().mkpath(d);
            QDesktopServices::openUrl(QUrl::fromLocalFile(d));
        });
        connect(tapply, &QPushButton::clicked, this, [this, ton, onStop, onMic, srcBox, tfolder, tkbps, tdays, tforever, tstatus] {
            QSettings s;
            s.setValue("talk/enabled", ton->isChecked());
            s.setValue("talk/onStop", onStop->isChecked());
            s.setValue("talk/onMic", onMic->isChecked());
            s.setValue("talk/source", srcBox->currentData().toString());
            s.remove("talk/trigger");
            s.setValue("talk/folder", QDir::fromNativeSeparators(tfolder->text().trimmed()));
            s.setValue("talk/kbps", tkbps->currentData().toInt());
            s.setValue("talk/days", tforever->isChecked() ? 0 : tdays->value());
            paths::forget();
            main_->configureTalk();
            emit storageApplied();
            tstatus->setText(TR("Állapot: %1").arg(main_->talkStatus()));
        });
        auto *tt = new QTimer(this);
        connect(tt, &QTimer::timeout, this, [this, tstatus] { tstatus->setText(TR("Állapot: %1").arg(main_->talkStatus())); });
        tt->start(1000);
        tstatus->setText(TR("Állapot: %1").arg(main_->talkStatus()));
        root->addStretch(1);
    }

    root = newPage(TR("Most szól"));
    {
        // „Most szól”: a szóló elem címe fájlba és/vagy közvetlenül az Icecast szerverre.
        const NowPlaying::Config cur = NowPlaying::loadConfig();
        auto *cap = new QLabel(TR("MOST SZÓL – FÁJLBA ÍRÁS"));
        cap->setObjectName("caption");
        root->addWidget(cap);
        auto *about = new QLabel(TR("Az adásban lévő elem címét egy szövegfájlba írja minden váltáskor. A stream kódoló "
                                    "(például butt, Liquidsoap, Mixxx, OBS) ebből a fájlból tudja az Icecast vagy Shoutcast "
                                    "szerverre küldeni a címet, és weboldal vagy képernyőfelirat is olvashatja."));
        about->setObjectName("small");
        about->setWordWrap(true);
        root->addWidget(about);
        auto *fileOn = new QCheckBox(TR("Kiírás fájlba"));
        fileOn->setObjectName("nowFileOn");
        fileOn->setChecked(cur.fileEnabled);
        root->addWidget(fileOn);
        auto *g = new QGridLayout;
        g->setHorizontalSpacing(10);
        g->setVerticalSpacing(8);
        g->setColumnStretch(1, 1);
        auto *path = new QLineEdit(QDir::toNativeSeparators(cur.path));
        path->setObjectName("nowPath");
        path->setPlaceholderText(QDir::toNativeSeparators(NowPlaying::defaultPath()));
        auto *browse = new QPushButton(TR("Tallózás…"));
        g->addWidget(new QLabel(TR("Fájl")), 0, 0);
        g->addWidget(path, 0, 1);
        g->addWidget(browse, 0, 2);
        auto *format = new QLineEdit(cur.format);
        format->setObjectName("nowFormat");
        g->addWidget(new QLabel(TR("Formátum")), 1, 0);
        g->addWidget(format, 1, 1, 1, 2);
        auto *fields = new QLabel(TR("Mezők: %artist% előadó · %title% cím · %category% kategória · %duration% hossz · "
                                     "%next_artist%, %next_title% a következő elem · %time% idő · \\n új sor. "
                                     "Ha egy mező üres, a mellette álló elválasztó (például „ - ”) elmarad."));
        fields->setObjectName("small");
        fields->setWordWrap(true);
        fields->setTextFormat(Qt::PlainText);
        g->addWidget(fields, 2, 1, 1, 2);
        auto *preview = new QLabel;
        preview->setObjectName("small");
        preview->setTextFormat(Qt::PlainText);
        g->addWidget(new QLabel(TR("Előnézet")), 3, 0);
        g->addWidget(preview, 3, 1, 1, 2);
        auto *nonMusic = new QComboBox;
        nonMusic->setObjectName("nowNonMusic");
        nonMusic->addItem(TR("az előző zene címe marad"), int(NowPlaying::KeepLast));
        nonMusic->addItem(TR("a saját címe (például a jingle neve)"), int(NowPlaying::OwnTitle));
        nonMusic->addItem(TR("ez a szöveg:"), int(NowPlaying::FixedText));
        nonMusic->setCurrentIndex(std::max(0, nonMusic->findData(int(cur.nonMusic))));
        auto *nonMusicText = new QLineEdit(cur.nonMusicText);
        nonMusicText->setPlaceholderText(TR("például a rádió neve"));
        auto *nmRow = new QHBoxLayout;
        nmRow->addWidget(nonMusic);
        nmRow->addWidget(nonMusicText, 1);
        g->addWidget(new QLabel(TR("Nem zenei elemnél")), 4, 0);
        g->addLayout(nmRow, 4, 1, 1, 2);
        auto *idle = new QLineEdit(cur.idleText);
        idle->setPlaceholderText(TR("üres fájl"));
        g->addWidget(new QLabel(TR("Ha semmi sem szól")), 5, 0);
        g->addWidget(idle, 5, 1, 1, 2);
        auto *bom = new QCheckBox(TR("UTF-8 BOM a fájl elején (csak ha az olvasó program ékezethibásan mutatja a címet)"));
        bom->setChecked(cur.bom);
        g->addWidget(bom, 6, 1, 1, 2);
        root->addLayout(g);

        auto *iceCap = new QLabel(TR("ICECAST – KÖZVETLEN FRISSÍTÉS"));
        iceCap->setObjectName("caption");
        root->addWidget(iceCap);
        auto *iceAbout = new QLabel(TR("Ha a kódoló nem tud fájlból címet olvasni, a program maga is elküldheti a címet az "
                                       "Icecast szervernek (admin/metadata). A felhasználó az Icecast admin felhasználója, vagy "
                                       "„source” a mount saját jelszavával. A jelszó ezen a gépen, a program beállításai között "
                                       "tárolódik."));
        iceAbout->setObjectName("small");
        iceAbout->setWordWrap(true);
        root->addWidget(iceAbout);
        auto *iceOn = new QCheckBox(TR("Cím küldése az Icecast szervernek"));
        iceOn->setObjectName("nowIceOn");
        iceOn->setChecked(cur.icecastEnabled);
        root->addWidget(iceOn);
        auto *ig = new QGridLayout;
        ig->setHorizontalSpacing(10);
        ig->setVerticalSpacing(8);
        ig->setColumnStretch(1, 1);
        ig->setColumnStretch(3, 1);
        auto *iceUrl = new QLineEdit(cur.icecastUrl);
        iceUrl->setPlaceholderText(QStringLiteral("http://localhost:8000"));
        auto *iceMount = new QLineEdit(cur.icecastMount);
        iceMount->setPlaceholderText(QStringLiteral("/stream"));
        auto *iceUser = new QLineEdit(cur.icecastUser);
        auto *icePass = new QLineEdit(cur.icecastPassword);
        icePass->setEchoMode(QLineEdit::Password);
        ig->addWidget(new QLabel(TR("Szerver")), 0, 0);
        ig->addWidget(iceUrl, 0, 1);
        ig->addWidget(new QLabel(TR("Mount")), 0, 2);
        ig->addWidget(iceMount, 0, 3);
        ig->addWidget(new QLabel(TR("Felhasználó")), 1, 0);
        ig->addWidget(iceUser, 1, 1);
        ig->addWidget(new QLabel(TR("Jelszó")), 1, 2);
        ig->addWidget(icePass, 1, 3);
        root->addLayout(ig);

        auto *applyRow = new QHBoxLayout;
        auto *apply = new QPushButton(TR("Alkalmazás"));
        apply->setObjectName("nowApply");
        applyRow->addWidget(apply);
        applyRow->addStretch(1);
        root->addLayout(applyRow);
        auto *status = new QLabel;
        status->setObjectName("small");
        status->setWordWrap(true);
        status->setTextInteractionFlags(Qt::TextSelectableByMouse);
        root->addWidget(status);
        root->addStretch(1);

        auto refresh = [=] {
            nonMusicText->setEnabled(nonMusic->currentData().toInt() == NowPlaying::FixedText);
            for (QWidget *w : std::initializer_list<QWidget *>{path, browse, format, nonMusic, idle, bom})
                w->setEnabled(fileOn->isChecked() || iceOn->isChecked());
            for (QWidget *w : std::initializer_list<QWidget *>{iceUrl, iceMount, iceUser, icePass}) w->setEnabled(iceOn->isChecked());
            NowPlaying::Track t, n;
            t.itemId = 1;
            t.title = TR("Hajnali vonat");
            t.artist = TR("Kormorán Híd");
            t.category = TR("Zene");
            t.durationMs = 241000;
            n.title = TR("Lassú folyó");
            n.artist = TR("Holdkomp");
            preview->setText(NowPlaying::render(format->text(), t, n).replace(QLatin1Char('\n'), QStringLiteral(" ⏎ ")));
        };
        refresh();
        connect(format, &QLineEdit::textChanged, this, refresh);
        connect(nonMusic, &QComboBox::currentIndexChanged, this, refresh);
        connect(fileOn, &QCheckBox::toggled, this, refresh);
        connect(iceOn, &QCheckBox::toggled, this, refresh);
        connect(browse, &QPushButton::clicked, this, [this, path] {
            const QString start = path->text().isEmpty() ? NowPlaying::defaultPath() : path->text();
            const QString f = QFileDialog::getSaveFileName(this, TR("A „Most szól” fájl"), start, TR("Szövegfájl (*.txt);;Minden fájl (*)"),
                                                           nullptr, QFileDialog::DontConfirmOverwrite);
            if (!f.isEmpty()) path->setText(QDir::toNativeSeparators(f));
        });
        connect(apply, &QPushButton::clicked, this, [=, this] {
            NowPlaying::Config c;
            c.fileEnabled = fileOn->isChecked();
            c.path = QDir::fromNativeSeparators(path->text().trimmed());
            c.format = format->text().isEmpty() ? NowPlaying::Config().format : format->text();
            c.bom = bom->isChecked();
            c.nonMusic = static_cast<NowPlaying::NonMusic>(nonMusic->currentData().toInt());
            c.nonMusicText = nonMusicText->text();
            c.idleText = idle->text();
            c.icecastEnabled = iceOn->isChecked();
            c.icecastUrl = iceUrl->text().trimmed();
            c.icecastMount = iceMount->text().trimmed();
            c.icecastUser = iceUser->text().trimmed();
            c.icecastPassword = icePass->text();
            NowPlaying::saveConfig(c);
            main_->configureNowPlaying();
            status->setText(TR("Állapot: %1").arg(main_->nowPlayingStatus()));
        });
        auto *t = new QTimer(this);
        connect(t, &QTimer::timeout, this, [this, status] { status->setText(TR("Állapot: %1").arg(main_->nowPlayingStatus())); });
        t->start(1000);
        status->setText(TR("Állapot: %1").arg(main_->nowPlayingStatus()));
    }

    root = newPage(TR("Megjelenés"));
    Access::free(root->parentWidget());         // a saját felülete: ehhez nem kell rendszergazda
    {
        // Saját színek és a felület mérete; gépenként tárolva.
        auto cap = [&](const QString &t) {
            auto *c = new QLabel(t);
            c->setObjectName("caption");
            root->addWidget(c);
        };
        auto small = [&](const QString &t) {
            auto *l = new QLabel(t);
            l->setObjectName("small");
            l->setWordWrap(true);
            root->addWidget(l);
        };
        // Színválasztó gomb: a minta a gomb ikonja, a név a felirata.
        auto swatch = [](const QColor &c) {
            QPixmap pm(28, 16);
            pm.fill(Qt::transparent);
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(theme::c("#0c0d10"));
            p.setBrush(c);
            p.drawRoundedRect(QRectF(0.5, 0.5, 27, 15), 3, 3);
            return QIcon(pm);
        };
        auto colorButton = [swatch](const QString &key, const QColor &def, const QString &name) {
            auto *b = new QPushButton;
            b->setObjectName(QStringLiteral("color_") + key);
            b->setIconSize(QSize(28, 16));
            b->setIcon(swatch(def));
            b->setText(QStringLiteral("  %1").arg(def.name().toUpper()));
            b->setAccessibleName(name);
            b->setMinimumWidth(140);
            return b;
        };
        auto setButton = [swatch](QPushButton *b, const QColor &c) {
            b->setIcon(swatch(c));
            b->setText(QStringLiteral("  %1").arg(c.name().toUpper()));
        };

        // ---- Színséma: választás, mentés név szerint, import és export ----
        cap(TR("SZÍNSÉMA"));
        small(TR("Válassz egy sémát, vagy szabd testre az alapszíneket: a változás azonnal látszik az egész programban. "
                 "A saját sémát név szerint mentheted, és fájlba exportálva másik gépre is átviheted."));
        auto *schemeRow = new QHBoxLayout;
        schemeRow->setSpacing(6);
        auto *schemeCombo = new QComboBox;
        schemeCombo->setObjectName("colorScheme");
        schemeCombo->setMinimumWidth(240);
        schemeCombo->setAccessibleName(TR("Színséma"));
        auto *modified = new QLabel;
        modified->setObjectName("small");
        modified->setWordWrap(true);
        schemeRow->addWidget(schemeCombo);
        schemeRow->addWidget(modified, 1);
        root->addLayout(schemeRow);
        auto *schemeBtns = new QHBoxLayout;
        schemeBtns->setSpacing(6);
        auto mkBtn = [&](const QString &text, const char *name) {
            auto *b = new QPushButton(text);
            b->setObjectName(QLatin1String(name));
            schemeBtns->addWidget(b);
            return b;
        };
        auto *saveBtn = mkBtn(TR("Mentés"), "schemeSave");
        auto *saveAsBtn = mkBtn(TR("Mentés másként…"), "schemeSaveAs");
        auto *renameBtn = mkBtn(TR("Átnevezés…"), "schemeRename");
        auto *deleteBtn = mkBtn(TR("Törlés"), "schemeDelete");
        schemeBtns->addStretch(1);
        auto *importBtn = mkBtn(TR("Importálás…"), "schemeImport");
        auto *exportBtn = mkBtn(TR("Exportálás…"), "schemeExport");
        root->addLayout(schemeBtns);

        // Olvashatóság: a túl halvány vagy túl sötét szöveget a program magától igazítja (a beállított színek maradnak).
        auto *autoCon = new QCheckBox(TR("Olvasható szöveg biztosítása (ajánlott)"));
        autoCon->setObjectName("autoContrast");
        autoCon->setChecked(theme::autoContrast());
        root->addWidget(autoCon);
        small(TR("Ha egy szöveg túl hasonló a hátteréhez, a program magától sötétebbre vagy világosabbra állítja; a színes "
                 "felületeken (gombok, címkék, betűjelek) a felirat a háttérhez igazodik. A választott színek maradnak; csak ha a "
                 "háttér vagy a gombok színe ütközik a szöveggel (pl. világos háttér sötét panelekkel), azok világossága igazodik."));

        cap(TR("ALAPSZÍNEK"));
        small(TR("A köztes árnyalatokat (kijelölés, sávok, halványabb keretek) a program ezekből számolja ki."));
        auto *grid = new QGridLayout;
        grid->setHorizontalSpacing(10);
        grid->setVerticalSpacing(6);
        QHash<QString, QPushButton *> roleButtons;
        QHash<QString, QLabel *> contrastBadges;     // a szöveg és a halvány szöveg kontrasztja a paneleken
        int n = 0;
        for (const theme::Role &r : theme::roles()) {
            if (r.key.startsWith(QLatin1String("player")) || r.key.startsWith(QLatin1String("meter"))) continue;
            auto *l = new QLabel(i18n::text(r.label));
            l->setToolTip(i18n::text(r.hint));
            auto *b = colorButton(r.key, r.def, i18n::text(r.label));
            b->setToolTip(i18n::text(r.hint));
            const int row = n % 5, col = (n / 5) * 3;
            grid->addWidget(l, row, col);
            grid->addWidget(b, row, col + 1);
            if (r.key == QLatin1String("text") || r.key == QLatin1String("muted")) {
                auto *badge = new QLabel;
                badge->setObjectName(r.key == QLatin1String("text") ? "contrastText" : "contrastMuted");
                theme::rawCss(badge);
                grid->addWidget(badge, row, col + 2);
                contrastBadges[r.key] = badge;
            }
            roleButtons[r.key] = b;
            ++n;
        }
        grid->setColumnMinimumWidth(2, 120);
        grid->setColumnStretch(6, 1);
        root->addLayout(grid);
        auto *contrastWarn = new QLabel;
        contrastWarn->setObjectName("contrastWarn");
        contrastWarn->setWordWrap(true);
        root->addWidget(contrastWarn);

        auto *accRow = new QHBoxLayout;
        accRow->setSpacing(6);
        auto *accLabel = new QLabel(TR("Gyors kiemelő szín:"));
        accLabel->setObjectName("small");
        accRow->addWidget(accLabel);
        const std::pair<const char *, const char *> presets[] = {
            {QT_TR_NOOP("Borostyán"), "#f5a524"}, {QT_TR_NOOP("Korall"), "#ff7a59"}, {QT_TR_NOOP("Piros"), "#e5484d"},
            {QT_TR_NOOP("Rózsaszín"), "#f472b6"}, {QT_TR_NOOP("Lila"), "#a78bfa"},   {QT_TR_NOOP("Kék"), "#5cb0ff"},
            {QT_TR_NOOP("Türkiz"), "#3fd0b5"},    {QT_TR_NOOP("Zöld"), "#45d483"},   {QT_TR_NOOP("Citrom"), "#e2d34a"}};
        QVector<QPair<QToolButton *, QColor>> presetButtons;
        for (const auto &[label, hexv] : presets) {
            auto *t = new QToolButton;
            t->setIcon(swatch(QColor(hexv)));
            t->setIconSize(QSize(28, 16));
            t->setToolTip(i18n::text(label));
            t->setAccessibleName(i18n::text(label));
            t->setAutoRaise(true);
            accRow->addWidget(t);
            presetButtons << qMakePair(t, QColor(hexv));
        }
        accRow->addStretch(1);
        root->addLayout(accRow);

        cap(TR("A LEJÁTSZÓK SZÍNEI"));
        small(TR("Az A, B és C lejátszó betűjele, a mini mixer, a hullámforma és a playlist sorainak jelölése; adás közben a lejátszó kerete és a hátralévő idő is."));
        auto *pl = new QFormLayout;
        pl->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
        for (int i = 0; i < 3; ++i) {
            const QString letter = QString(QChar('A' + i));
            const QString key = QStringLiteral("player%1").arg(i);
            auto *b = colorButton(key, theme::defaultPlayerColor(i), TR("%1 lejátszó színe").arg(letter));
            pl->addRow(TR("%1 lejátszó").arg(letter), b);
            roleButtons[key] = b;
        }
        root->addLayout(pl);

        // Szintjelzők: a keverő, a lejátszók és a mikrofon szintjelzőinek három színe.
        cap(TR("SZINTJELZŐK"));
        small(TR("A keverő, a lejátszók és a mikrofon szintjelzőinek színe: alacsony (−12 dB alatt), közepes (−12 és −3 dB "
                 "között) és csúcs (−3 dB fölött, túlvezérlés)."));
        auto *meterRow = new QHBoxLayout;
        meterRow->setSpacing(8);
        for (int i = 0; i < 3; ++i) {
            const theme::Role *role = nullptr;
            for (const theme::Role &r : theme::roles())
                if (r.key == QStringLiteral("meter%1").arg(i)) role = &r;
            if (!role) continue;
            auto *l = new QLabel(i18n::text(role->label));
            l->setToolTip(i18n::text(role->hint));
            auto *b = colorButton(role->key, role->def, i18n::text(role->label));
            b->setToolTip(i18n::text(role->hint));
            meterRow->addWidget(l);
            meterRow->addWidget(b);
            meterRow->addSpacing(8);
            roleButtons[role->key] = b;
        }
        auto *meterReset = new QPushButton(TR("Gyári"));
        meterReset->setObjectName("meterReset");
        meterReset->setToolTip(TR("A kiválasztott séma szintjelző-színei."));
        meterRow->addWidget(meterReset);
        meterRow->addStretch(1);
        root->addLayout(meterRow);
        auto *meterPreview = new QLabel;
        meterPreview->setObjectName("meterPreview");
        root->addWidget(meterPreview);

        auto *revertBtn = new QPushButton(TR("Visszaállítás"));
        revertBtn->setObjectName("schemeRevert");
        revertBtn->setToolTip(TR("A kiválasztott séma mentett színei."));
        auto *rr = new QHBoxLayout;
        rr->addWidget(revertBtn);
        rr->addStretch(1);
        root->addLayout(rr);

        // Az oldal állapota a mentett beállításokból.
        auto refresh = [=] {
            const theme::Colors cur = theme::currentColors();
            for (auto it = roleButtons.cbegin(); it != roleButtons.cend(); ++it) setButton(it.value(), cur.value(it.key()));
            const QString id = theme::currentSchemeId();
            const theme::Scheme sel = theme::scheme(id);
            {
                const QSignalBlocker block(schemeCombo);
                schemeCombo->clear();
                if (sel.id.isEmpty()) schemeCombo->addItem(TR("Mentetlen saját színek"), QString());
                bool userSep = false;
                for (const theme::Scheme &s : theme::schemes()) {
                    if (!s.builtIn && !userSep) {
                        schemeCombo->insertSeparator(schemeCombo->count());
                        userSep = true;
                    }
                    schemeCombo->addItem(swatch(s.colors.value(QStringLiteral("accent"))), s.name, s.id);
                }
                schemeCombo->setCurrentIndex(std::max(0, schemeCombo->findData(sel.id.isEmpty() ? QString() : id)));
            }
            const bool mod = theme::currentModified();
            const bool user = id.startsWith(QLatin1String("user:")) && !sel.id.isEmpty();
            modified->setText(sel.id.isEmpty() ? TR("A színek nincsenek sémaként mentve: a „Mentés másként” gombbal mentheted el őket.")
                              : mod        ? TR("Módosítva: a változtatások már látszanak, de a séma még a régi színeket tárolja.")
                                           : (sel.builtIn ? TR("Beépített séma: a változtatásait saját sémaként mentheted.") : QString()));
            saveBtn->setEnabled(user && mod);
            renameBtn->setEnabled(user);
            deleteBtn->setEnabled(user);
            revertBtn->setEnabled(mod && !sel.id.isEmpty());
            // A kontrasztcímkék a szöveg és a halvány szöveg mellett (a paneleken mérve).
            for (const auto &[key, minC] : {std::pair<const char *, double>{"text", 4.5}, {"muted", 3.2}}) {
                QLabel *badge = contrastBadges.value(QLatin1String(key));
                if (!badge) continue;
                const double cc = theme::contrast(cur.value(QLatin1String(key)), cur.value(QStringLiteral("panel")));
                const bool ok = cc >= minC;
                const QString num = QLocale().toString(cc, 'f', 1) + QStringLiteral(":1");
                badge->setText(ok ? num + QStringLiteral(" ✓") : theme::autoContrast() ? TR("%1 · igazítva").arg(num) : TR("%1 · gyenge").arg(num));
                badge->setToolTip(ok ? TR("Jól olvasható a paneleken.")
                                     : theme::autoContrast() ? TR("Túl kevés a kontraszt a paneleken: a program világosabbra vagy sötétebbre igazítja.")
                                                             : TR("Túl kevés a kontraszt a paneleken: kapcsold be az olvasható szöveg biztosítását, vagy válassz más színt."));
                const char *bgc = ok ? "#13261c" : theme::autoContrast() ? "#2d2210" : "#2e1514";
                const char *fgc = ok ? "#8ff0bb" : theme::autoContrast() ? "#ffd28a" : "#ffb3ac";
                badge->setStyleSheet(QStringLiteral("QLabel { background: %1; color: %2; border-radius: 9px; padding: 2px 8px; font-size: 12px; font-weight: 600; }")
                                         .arg(QLatin1String(bgc), QLatin1String(fgc)));
            }
            {
                // A szintjelző mintasávja
                const int w = 420, h = 12;
                QPixmap pm(w * devicePixelRatioF(), h * devicePixelRatioF());
                pm.setDevicePixelRatio(devicePixelRatioF());
                pm.fill(Qt::transparent);
                QPainter p(&pm);
                p.setRenderHint(QPainter::Antialiasing);
                p.setPen(Qt::NoPen);
                const QColor m0 = cur.value(QStringLiteral("meter0")), m1 = cur.value(QStringLiteral("meter1")), m2 = cur.value(QStringLiteral("meter2"));
                const double a = 48.0 / 60.0, b = 57.0 / 60.0;
                p.setBrush(m0);
                p.drawRoundedRect(QRectF(0, 0, w, h), 3, 3);
                p.fillRect(QRectF(w * a, 0, w * (b - a), h), m1);
                p.setBrush(m2);
                p.drawRoundedRect(QRectF(w * b, 0, w * (1 - b), h), 3, 3);
                p.fillRect(QRectF(w * b, 0, 3, h), m2);
                p.end();
                meterPreview->setPixmap(pm);
            }
            // Olvashatóság: a szöveg és a háttér, illetve a panel kontrasztja.
            const double c1 = theme::contrast(cur.value(QStringLiteral("text")), cur.value(QStringLiteral("bg")));
            const double c2 = theme::contrast(cur.value(QStringLiteral("text")), cur.value(QStringLiteral("panel")));
            const double c3 = theme::contrast(cur.value(QStringLiteral("muted")), cur.value(QStringLiteral("panel")));
            const double worst = std::min({c1, c2});
            if (theme::autoContrast())
                contrastWarn->clear();      // a program igazítja; a címkék mutatják
            else if (worst < 4.5)
                contrastWarn->setText(TR("Figyelem: a szöveg nehezen olvasható ezen a háttéren (kontraszt %1:1, legalább 4,5:1 ajánlott).")
                                          .arg(QLocale().toString(worst, 'f', 1)));
            else if (c3 < 3.0)
                contrastWarn->setText(TR("Figyelem: a halvány szöveg nehezen olvasható a paneleken (kontraszt %1:1, legalább 3:1 ajánlott).")
                                          .arg(QLocale().toString(c3, 'f', 1)));
            else
                contrastWarn->clear();
            contrastWarn->setVisible(!contrastWarn->text().isEmpty());
            contrastWarn->setStyleSheet(QStringLiteral("color: #ffb4ae;"));
        };
        auto changeRole = [refresh](const QString &key, const QColor &c) {
            theme::Colors cur = theme::currentColors();
            cur[key] = c;
            theme::setCurrentColors(cur, QString());
            refresh();
        };
        for (auto it = roleButtons.cbegin(); it != roleButtons.cend(); ++it) {
            QPushButton *b = it.value();
            const QString key = it.key();
            connect(b, &QPushButton::clicked, this, [this, b, key, changeRole] {
                const QColor cur = theme::currentColors().value(key);
                QColor c;
                if (qEnvironmentVariableIsSet("ETER_PICK_COLOR")) c = QColor(qEnvironmentVariable("ETER_PICK_COLOR"));   // tesztekhez
                else c = QColorDialog::getColor(cur, this, b->accessibleName());
                if (c.isValid()) changeRole(key, c);
            });
        }
        connect(autoCon, &QCheckBox::toggled, this, [refresh](bool on) {
            theme::setAutoContrast(on);
            refresh();
        });
        connect(meterReset, &QPushButton::clicked, this, [refresh] {
            // A kiválasztott séma (ha nincs: a gyári) szintjelző-színei
            const theme::Scheme sel = theme::scheme(theme::currentSchemeId());
            theme::Colors cur = theme::currentColors();
            for (int i = 0; i < 3; ++i) {
                const QString k = QStringLiteral("meter%1").arg(i);
                cur[k] = sel.id.isEmpty() ? theme::defaultColors().value(k) : sel.colors.value(k);
            }
            theme::setCurrentColors(cur, QString());
            refresh();
        });
        for (const auto &[t, c] : presetButtons) {
            const QColor col = c;
            connect(t, &QToolButton::clicked, this, [changeRole, col] { changeRole(QStringLiteral("accent"), col); });
        }
        connect(schemeCombo, &QComboBox::activated, this, [this, schemeCombo, refresh] {
            const QString id = schemeCombo->currentData().toString();
            const theme::Scheme s = theme::scheme(id);
            if (s.id.isEmpty() || (s.id == theme::currentSchemeId() && !theme::currentModified())) return refresh();
            if (theme::currentModified() && !qEnvironmentVariableIsSet("ETER_AUTOCONFIRM")
                && QMessageBox::question(this, TR("Színséma"), TR("A jelenlegi színek nincsenek elmentve, és a váltással elvesznek. Folytatod?"))
                       != QMessageBox::Yes)
                return refresh();
            theme::setCurrentColors(s.colors, s.id);
            refresh();
        });
        // Név bekérése (tesztekhez: ETER_SCHEME_NAME).
        auto askName = [this](const QString &title, const QString &def) {
            if (qEnvironmentVariableIsSet("ETER_SCHEME_NAME")) return qEnvironmentVariable("ETER_SCHEME_NAME").trimmed();
            bool ok = false;
            const QString n = QInputDialog::getText(this, title, TR("A séma neve:"), QLineEdit::Normal, def, &ok).trimmed();
            return ok ? n : QString();
        };
        connect(saveBtn, &QPushButton::clicked, this, [refresh] {
            const QString id = theme::currentSchemeId();
            if (!id.startsWith(QLatin1String("user:"))) return;
            theme::setCurrentColors(theme::currentColors(), theme::saveScheme(id.mid(5), theme::currentColors()));
            refresh();
        });
        connect(saveAsBtn, &QPushButton::clicked, this, [this, askName, refresh] {
            const theme::Scheme sel = theme::scheme(theme::currentSchemeId());
            const QString def = sel.builtIn || sel.id.isEmpty() ? theme::uniqueSchemeName(TR("Saját séma")) : sel.name;
            const QString name = askName(TR("Színséma mentése"), def);
            if (name.isEmpty()) return;
            if (theme::isBuiltInName(name)) {
                QMessageBox::warning(this, TR("Színséma"), TR("Ez egy beépített séma neve; válassz másikat."));
                return;
            }
            const QString id = QStringLiteral("user:") + name;
            if (!theme::scheme(id).id.isEmpty() && id != theme::currentSchemeId() && !qEnvironmentVariableIsSet("ETER_AUTOCONFIRM")
                && QMessageBox::question(this, TR("Színséma"), TR("Már van „%1” nevű séma. Felülírod?").arg(name)) != QMessageBox::Yes)
                return;
            theme::setCurrentColors(theme::currentColors(), theme::saveScheme(name, theme::currentColors()));
            refresh();
        });
        connect(renameBtn, &QPushButton::clicked, this, [this, askName, refresh] {
            const theme::Scheme sel = theme::scheme(theme::currentSchemeId());
            if (sel.builtIn || sel.id.isEmpty()) return;
            const QString name = askName(TR("Színséma átnevezése"), sel.name);
            if (name.isEmpty() || name == sel.name) return;
            if (theme::renameScheme(sel.id, name).isEmpty())
                QMessageBox::warning(this, TR("Színséma"), TR("Ilyen nevű séma már van, vagy beépített séma neve."));
            refresh();
        });
        connect(deleteBtn, &QPushButton::clicked, this, [this, refresh] {
            const theme::Scheme sel = theme::scheme(theme::currentSchemeId());
            if (sel.builtIn || sel.id.isEmpty()) return;
            if (!qEnvironmentVariableIsSet("ETER_AUTOCONFIRM")
                && QMessageBox::question(this, TR("Színséma"), TR("Törlöd a(z) „%1” sémát? A jelenlegi színek megmaradnak.").arg(sel.name))
                       != QMessageBox::Yes)
                return;
            theme::removeScheme(sel.id);
            refresh();
        });
        connect(revertBtn, &QPushButton::clicked, this, [refresh] {
            const theme::Scheme sel = theme::scheme(theme::currentSchemeId());
            if (!sel.id.isEmpty()) theme::setCurrentColors(sel.colors, sel.id);
            refresh();
        });
        connect(exportBtn, &QPushButton::clicked, this, [this] {
            const theme::Scheme sel = theme::scheme(theme::currentSchemeId());
            const QString name = sel.id.isEmpty() ? TR("Saját séma") : sel.name;
            QString path = qEnvironmentVariable("ETER_SCHEME_FILE");   // tesztekhez
            if (path.isEmpty()) {
                QString base = name;
                base.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]")), QStringLiteral("_"));
                path = QFileDialog::getSaveFileName(this, TR("Színséma exportálása"), QDir::home().filePath(base + QStringLiteral(".json")),
                                                    TR("Éter színséma (*.json)"));
            }
            if (path.isEmpty()) return;
            if (!path.endsWith(QLatin1String(".json"), Qt::CaseInsensitive)) path += QStringLiteral(".json");
            QFile f(path);
            if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)
                || f.write(QJsonDocument(theme::schemeToJson(name, theme::currentColors())).toJson(QJsonDocument::Indented)) < 0) {
                QMessageBox::warning(this, TR("Színséma"), TR("Nem sikerült menteni: %1").arg(f.errorString()));
                return;
            }
            std::printf("színséma exportálva: %s\n", qPrintable(path));
        });
        connect(importBtn, &QPushButton::clicked, this, [this, refresh] {
            QStringList paths;
            if (qEnvironmentVariableIsSet("ETER_SCHEME_FILE")) paths << qEnvironmentVariable("ETER_SCHEME_FILE");
            else paths = QFileDialog::getOpenFileNames(this, TR("Színséma importálása"), QDir::homePath(), TR("Éter színséma (*.json)"));
            QString lastId;
            QStringList errors;
            for (const QString &p : paths) {
                QFile f(p);
                QString name, err;
                theme::Colors cols;
                if (!f.open(QIODevice::ReadOnly) || f.size() > 256 * 1024) {
                    errors << QStringLiteral("%1: %2").arg(QFileInfo(p).fileName(), f.isOpen() ? TR("túl nagy fájl") : f.errorString());
                    continue;
                }
                if (!theme::schemeFromJson(f.readAll(), &name, &cols, &err)) {
                    errors << QStringLiteral("%1: %2").arg(QFileInfo(p).fileName(), err);
                    continue;
                }
                if (name.isEmpty()) name = QFileInfo(p).completeBaseName();
                // Ugyanilyen nevű és színű séma már van: nem kell kétszer.
                const theme::Scheme same = theme::scheme(QStringLiteral("user:") + name);
                if (!same.id.isEmpty() && same.colors == cols) lastId = same.id;
                else lastId = theme::saveScheme(theme::uniqueSchemeName(name), cols);
            }
            if (!lastId.isEmpty()) theme::setCurrentColors(theme::scheme(lastId).colors, lastId);
            refresh();
            if (!errors.isEmpty()) {
                if (qEnvironmentVariableIsSet("ETER_SCHEME_FILE")) std::printf("import hiba: %s\n", qPrintable(errors.join(" | ")));
                else QMessageBox::warning(this, TR("Színséma importálása"), errors.join(QLatin1Char('\n')));
            }
        });
        refresh();

        cap(TR("ELRENDEZÉS"));
        auto *clean = new QCheckBox(TR("Letisztult főablak"));
        clean->setObjectName("cleanUi");
        clean->setChecked(main_->cleanUi());
        root->addWidget(clean);
        small(TR("Egysoros fejléc: a menü a ☰ gomb alatt (Alt+betűvel is nyílik), a Beállítások a ⚙ gombon; az Átmenetek és "
                 "az Üzemmód az Adásvezérlés panelen; tömör keverő (a „Keverő ▸” gombbal kinyitható); a Számkérések, a "
                 "Jegyzetek és az Infó a jobb szélső sávból; zárolt elrendezésben a panelek címsor nélkül. Minden funkció "
                 "megmarad. Az Elrendezés menüből is átkapcsolható."));
        connect(clean, &QCheckBox::toggled, this, [this](bool on) { main_->setCleanUi(on); });

        auto *strip = new QCheckBox(TR("A, B, C lejátszó sávja a fő lejátszó alatt"));
        strip->setObjectName("playerStrip");
        strip->setChecked(MainWindow::playerStripVisible());
        root->addWidget(strip);
        small(TR("A sáv a három lejátszó állapotát (adásban, készenlétben, betöltve), a címet, a hátralévő időt és a "
                 "szóló voice tracket mutatja; kattintásra az a lejátszó látszik fölötte. Kikapcsolva a fő lejátszó "
                 "magasabb lesz. Az Ablakok menüből is ki- és bekapcsolható."));
        connect(strip, &QCheckBox::toggled, this, [this](bool on) { main_->setPlayerStripVisible(on); });

        auto *docking = new QCheckBox(TR("Önálló panelek (áthelyezhető, kiemelhető ablakok)"));
        docking->setObjectName("dockingEnabled");
        docking->setChecked(MainWindow::dockingSetting());
        root->addWidget(docking);
        small(TR("Bekapcsolva a főablak részei (lejátszó, adásvezérlés, óra, keverő, playlist, hangtár, cartwall, "
                 "számkérések) a fejlécüknél fogva áthelyezhetők, kiemelhetők önálló ablakká, és az elrendezés "
                 "menthető. Kikapcsolva minden panel fixen az eredeti elrendezésben van; a saját elrendezés megmarad, "
                 "és visszakapcsoláskor visszajön. Az Ablakok menüből is ki- és bekapcsolható."));
        connect(docking, &QCheckBox::toggled, this, [this](bool on) { main_->setDockingEnabled(on); });

        auto *hidePlayers = new QCheckBox(TR("A többi fülön a lejátszó panelek is elrejtődnek"));
        hidePlayers->setObjectName("hidePlayersOnPages");
        hidePlayers->setChecked(MainWindow::hidePlayersOnPages());
        root->addWidget(hidePlayers);
        small(TR("Alapból a többi fülön (Ütemező, Mix editor, Playlist szerkesztő, Keverés, Stream, Időzített események) a "
                 "lejátszó, a lejátszósáv, az adásvezérlés, az óra és a keverő a helyén marad, hogy szerkesztés közben is "
                 "látszódjon az adás. Bekapcsolva ezek is félrelépnek, és az oldal kitölti az ablakot; az Adás fülre "
                 "visszatérve minden visszajön. A külön ablakba kiemelt panelek maradnak."));
        connect(hidePlayers, &QCheckBox::toggled, this, [this](bool on) { main_->setHidePlayersOnPages(on); });

        // A playlist dupla kattintása és a szám végi visszaszámláló.
        auto *pf = new QFormLayout;
        pf->setHorizontalSpacing(14);
        auto *dbl = new QComboBox;
        dbl->setObjectName("playlistDoubleClick");
        dbl->addItem(TR("betöltés egy szabad lejátszóba"), "load");
        dbl->addItem(TR("jelölés következőnek"), "next");
        dbl->addItem(TR("az elem szerkesztése"), "edit");
        dbl->addItem(TR("előhallgatás"), "preview");
        dbl->addItem(TR("átmenet a következővel (lenyitás)"), "transition");
        dbl->addItem(TR("semmi"), "none");
        dbl->setCurrentIndex(std::max(0, dbl->findData(MainWindow::playlistDoubleClickAction())));
        connect(dbl, &QComboBox::activated, this, [dbl] {
            QSettings().setValue(QStringLiteral("playlist/doubleClick"), dbl->currentData().toString());
        });
        pf->addRow(TR("Dupla kattintás a playlistben"), dbl);
        auto *del = new QComboBox;
        del->setObjectName("playlistDeleteMode");
        del->addItem(TR("törli a sort (Shift+Delete: kihagyja, a helyén marad)"), "remove");
        del->addItem(TR("kihagyja, a helyén marad (Shift+Delete: törli)"), "park");
        del->setToolTip(TR("A kihagyott sor halványan a helyén marad, nem szól és nem számít a kezdési időkbe.\n"
                           "Visszaállítás: jobb gomb → Visszaállítás, vagy Ctrl+Z."));
        del->setCurrentIndex(std::max(0, del->findData(QSettings().value("playlist/deleteMode", "remove").toString())));
        connect(del, &QComboBox::activated, this, [del] {
            QSettings().setValue(QStringLiteral("playlist/deleteMode"), del->currentData().toString());
        });
        pf->addRow(TR("Delete billentyű a playlistben"), del);
        // A playlist betűje: a felbontáshoz igazítható; a sormagasságok a mérettel együtt változnak.
        auto *fontRow = new QHBoxLayout;
        auto *fam = new QFontComboBox;
        fam->setObjectName("playlistFont");
        fam->setEditable(false);
        fam->setFontFilters(QFontComboBox::ScalableFonts);
        fam->setCurrentFont(QFont(MainWindow::playlistFontFamily().isEmpty() ? QApplication::font().family() : MainWindow::playlistFontFamily()));
        auto *px = new QSpinBox;
        px->setObjectName("playlistFontPx");
        px->setRange(10, 22);
        px->setSuffix(QStringLiteral(" px"));
        px->setValue(MainWindow::playlistFontPx());
        auto *reset = new QPushButton(TR("Alapértelmezett"));
        fontRow->addWidget(fam, 1);
        fontRow->addWidget(px);
        fontRow->addWidget(reset);
        auto applyFont = [this, fam, px] {
            QSettings().setValue("playlist/fontFamily", fam->currentFont().family() == QApplication::font().family() ? QString() : fam->currentFont().family());
            QSettings().setValue("playlist/fontPx", px->value());
            main_->applyPlaylistFont();
        };
        connect(fam, &QFontComboBox::currentFontChanged, this, applyFont);
        connect(px, &QSpinBox::valueChanged, this, applyFont);
        connect(reset, &QPushButton::clicked, this, [fam, px, applyFont] {
            fam->setCurrentFont(QApplication::font());
            px->setValue(13);
            applyFont();
        });
        fam->setToolTip(TR("A playlist elemeinek betűtípusa. Alapértelmezett: az alkalmazás betűje."));
        px->setToolTip(TR("A playlist betűmérete (alapértelmezett: 13 px). A sorok magassága a mérettel együtt változik, mindhárom nézetben."));
        pf->addRow(TR("Playlist betűtípusa és mérete"), fontRow);
        auto *cd = new QComboBox;
        cd->setObjectName("countdownSec");
        cd->addItem(TR("ki"), 0);
        for (int s : {5, 10, 15, 20, 30}) cd->addItem(TR("az utolsó %1 mp-ben").arg(s), s);
        cd->setCurrentIndex(std::max(0, cd->findData(MainWindow::countdownSetting())));
        connect(cd, &QComboBox::activated, this, [this, cd] { main_->setCountdownSecs(cd->currentData().toInt()); });
        pf->addRow(TR("Visszaszámlálás a szám végén"), cd);
        root->addLayout(pf);
        small(TR("A visszaszámláló a lejátszó alján, piros sávban mutatja, mennyi van hátra az adásban lévő elemből (automata "
                 "módban a következő indulásáig)."));

        // Folyamatsáv színei és a vége-figyelmeztetés.
        auto themeColor = [this](const QString &key, const QString &title, const QColor &def) {
            auto *w = new QWidget;
            auto *l = new QHBoxLayout(w);
            l->setContentsMargins(0, 0, 0, 0);
            l->setSpacing(4);
            auto *b = new QPushButton;
            auto *x = new QPushButton(QStringLiteral("×"));
            x->setToolTip(TR("Vissza a színsémából jövő színre"));
            x->setFixedWidth(30);
            x->setStyleSheet(QStringLiteral("QPushButton { padding: 4px 0; }"));
            w->setMaximumWidth(200);
            auto refresh = [key, b] {
                const QColor c(QSettings().value(key).toString());
                if (c.isValid()) {
                    QPixmap pm(14, 14);
                    pm.fill(c);
                    b->setIcon(QIcon(pm));
                    b->setText(c.name());
                } else {
                    b->setIcon(QIcon());
                    b->setText(TR("Témából"));
                }
            };
            refresh();
            connect(b, &QPushButton::clicked, this, [=, this] {
                const QColor cur(QSettings().value(key).toString());
                const QColor c = pickCustomColor(this, cur.isValid() ? cur : def, title);
                if (!c.isValid()) return;
                QSettings().setValue(key, c.name());
                refresh();
                theme::reapply();
            });
            connect(x, &QPushButton::clicked, this, [=] {
                QSettings().remove(key);
                refresh();
                theme::reapply();
            });
            l->addWidget(b, 1);
            l->addWidget(x);
            return w;
        };
        cap(TR("FOLYAMATSÁV ÉS VÉGE-FIGYELMEZTETÉS"));
        small(TR("A lejátszók hullámformájának színei; „Témából”: a lejátszott rész a lejátszó színét kapja. A szám utolsó "
                 "másodperceiben a hátralévő idő és a sáv a figyelmeztető színnel villog: a főablakban, az A/B/C sávon, a "
                 "műsorvezetői nézetben és a böngészős távvezérlőben is."));
        auto *wf = new QFormLayout;
        wf->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
        wf->addRow(TR("Lejátszott rész"), themeColor(QStringLiteral("ui/progress/played"), TR("A folyamatsáv lejátszott része"), theme::playerColor(0)));
        wf->addRow(TR("Hátralévő rész"), themeColor(QStringLiteral("ui/progress/idle"), TR("A folyamatsáv hátralévő része"), theme::waveIdle));
        auto *warnSecs = new QComboBox;
        warnSecs->setObjectName("endWarnSecs");
        warnSecs->addItem(TR("ki"), 0);
        for (int s : {5, 10, 15, 20, 30, 45, 60}) warnSecs->addItem(TR("az utolsó %1 mp-ben").arg(s), s);
        warnSecs->setCurrentIndex(std::max(0, warnSecs->findData(theme::endWarn().secs)));
        wf->addRow(TR("Figyelmeztetés a szám végén"), warnSecs);
        auto *warnRate = new QComboBox;
        warnRate->setObjectName("endWarnRate");
        warnRate->addItem(TR("folyamatosan világít"), 0);
        warnRate->addItem(TR("lassan villog"), 1000);
        warnRate->addItem(TR("gyorsan villog"), 500);
        warnRate->setCurrentIndex(std::max(0, warnRate->findData(theme::endWarn().periodMs)));
        wf->addRow(TR("Villogás"), warnRate);
        wf->addRow(TR("Figyelmeztető szín"), themeColor(QStringLiteral("ui/endWarn/color"), TR("A vége-figyelmeztetés színe"), theme::endWarn().color));
        root->addLayout(wf);
        connect(warnSecs, &QComboBox::activated, this, [warnSecs] {
            QSettings().setValue(QStringLiteral("ui/endWarn/secs"), warnSecs->currentData().toInt());
            theme::reapply();
        });
        connect(warnRate, &QComboBox::activated, this, [warnRate] {
            QSettings().setValue(QStringLiteral("ui/endWarn/period"), warnRate->currentData().toInt());
            theme::reapply();
        });

        cap(TR("LEJÁTSZÓGOMBOK"));
        small(TR("Alacsony: a Következő gomb és a lejátszók gombjai kb. 40 %-kal alacsonyabbak (a szélességük marad), így több hely "
                 "jut a playlistnek és a hangtárnak."));
        auto *ctlSize = new QComboBox;
        ctlSize->setObjectName("controlSize");
        ctlSize->addItem(TR("Normál"), false);
        ctlSize->addItem(TR("Alacsony"), true);
        ctlSize->setCurrentIndex(theme::compactControls() ? 1 : 0);
        auto *csf = new QFormLayout;
        csf->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
        csf->addRow(TR("Magasság"), ctlSize);
        root->addLayout(csf);
        connect(ctlSize, &QComboBox::activated, this, [this, ctlSize] {
            QSettings().setValue(QStringLiteral("ui/compactControls"), ctlSize->currentData().toBool());
            theme::reapply();
            main_->applyControlSize();
        });

        cap(TR("ÜZEMMÓDVÁLTÁS"));
        small(TR("Védelem a véletlen módváltás ellen: ha rákérdez, a gomb „Biztos?” feliratra vált, és csak az 5 mp-en belüli "
                 "második nyomásra vált át (a dupla kattintás nem számít). Kockázatos: átmenet közben, 20 mp-cel a következő elem "
                 "előtt, reklám vagy élő mikrofon alatt, és egy perccel fix pont előtt. A böngészős távvezérlőre is érvényes."));
        auto *guard = new QComboBox;
        guard->setObjectName("modeGuard");
        guard->addItem(TR("csak kockázatos helyzetben (alap)"), QStringLiteral("critical"));
        guard->addItem(TR("mindig, ha szól valami"), QStringLiteral("playing"));
        guard->addItem(TR("soha"), QStringLiteral("off"));
        guard->setCurrentIndex(std::max(0, guard->findData(QSettings().value(QStringLiteral("ui/modeGuard"), QStringLiteral("critical")).toString())));
        auto *gf = new QFormLayout;
        gf->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
        gf->addRow(TR("Rákérdez"), guard);
        root->addLayout(gf);
        connect(guard, &QComboBox::activated, this, [guard] { QSettings().setValue(QStringLiteral("ui/modeGuard"), guard->currentData().toString()); });

        cap(TR("HOSSZ A PLAYLISTBEN"));
        small(TR("Teljes hossz: a kezdőponttól a végpontig (Cue In – Cue Out). Tényleges játékidő: a kezdőponttól az outro kezdetéig, "
                 "vagyis amennyi után a következő elem indul; a becsült kezdési idők is ezzel számolnak."));
        auto *lenMode = new QComboBox;
        lenMode->setObjectName("playlistLength");
        lenMode->addItem(TR("teljes hossz (alap)"), QStringLiteral("full"));
        lenMode->addItem(TR("tényleges játékidő"), QStringLiteral("run"));
        lenMode->addItem(TR("mindkettő"), QStringLiteral("both"));
        lenMode->setCurrentIndex(std::max(0, lenMode->findData(QSettings().value(QStringLiteral("ui/playlistLength"), QStringLiteral("full")).toString())));
        auto *lmf = new QFormLayout;
        lmf->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
        lmf->addRow(TR("Hossz"), lenMode);
        root->addLayout(lmf);
        connect(lenMode, &QComboBox::activated, this, [this, lenMode] {
            QSettings().setValue(QStringLiteral("ui/playlistLength"), lenMode->currentData().toString());
            main_->applyLengthMode();
        });

        cap(TR("LISTÁK"));
        small(TR("A Hangtár, a Produkció, az adásnapló és a többi lista sorai. A sorok saját jelzőszínei (például a ma már játszott számok "
                 "piros háttere) megmaradnak."));
        {
            auto *stripes = new QCheckBox(TR("Váltakozó sorháttér"));
            stripes->setObjectName("listStripes");
            stripes->setChecked(theme::listStyle().stripes);
            auto *inPlaylist = new QCheckBox(TR("A playlistben is"));
            inPlaylist->setObjectName("listStripesPlaylist");
            inPlaylist->setChecked(theme::listStyle().playlist);
            inPlaylist->setEnabled(stripes->isChecked());
            auto *row = new QHBoxLayout;
            row->addWidget(stripes);
            row->addSpacing(20);
            row->addWidget(inPlaylist);
            row->addStretch(1);
            root->addLayout(row);
            auto *g = new QGridLayout;
            g->setHorizontalSpacing(10);
            g->setVerticalSpacing(6);
            auto color = [this, g](int r, const QString &label, const char *name, QColor theme::ListStyle::*field) {
                auto *b = new QPushButton;
                b->setObjectName(QLatin1String(name));
                auto *x = new QPushButton(QStringLiteral("×"));
                x->setToolTip(TR("Vissza az alap színre"));
                x->setAccessibleName(TR("%1: vissza az alap színre").arg(label));
                x->setFixedWidth(30);
                auto show = [b, x, field] {
                    const QColor c = theme::listStyle().*field;
                    QPixmap pm(14, 14);
                    pm.fill(c.isValid() ? c : QColor(Qt::transparent));
                    b->setIcon(c.isValid() ? QIcon(pm) : QIcon());
                    b->setText(c.isValid() ? c.name() : TR("Alap"));
                    x->setEnabled(c.isValid());
                };
                show();
                auto set = [show, field](const QColor &c) {
                    theme::ListStyle s = theme::listStyle();
                    s.*field = c;
                    theme::setListStyle(s);
                    show();
                };
                connect(b, &QPushButton::clicked, this, [this, set, field, label] {
                    const QColor cur = theme::listStyle().*field;
                    if (const QColor c = QColorDialog::getColor(cur.isValid() ? cur : theme::text, this, label); c.isValid()) set(c);
                });
                connect(x, &QPushButton::clicked, this, [set] { set(QColor()); });
                auto *lab = new QLabel(label);
                lab->setBuddy(b);
                g->addWidget(lab, r, 0);
                g->addWidget(b, r, 1);
                g->addWidget(x, r, 2);
            };
            color(0, TR("Minden második sor háttere"), "listStripeColor", &theme::ListStyle::stripe);
            color(1, TR("A listák betűszíne"), "listTextColor", &theme::ListStyle::text);
            g->setColumnStretch(3, 1);
            root->addLayout(g);
            auto apply = [this, stripes, inPlaylist] {
                theme::ListStyle s = theme::listStyle();
                s.stripes = stripes->isChecked();
                s.playlist = inPlaylist->isChecked();
                inPlaylist->setEnabled(s.stripes);
                theme::setListStyle(s);
                main_->refreshPlaylistView();
            };
            connect(stripes, &QCheckBox::toggled, this, apply);
            connect(inPlaylist, &QCheckBox::toggled, this, apply);
        }

        cap(TR("ÜZEMI SZÍNEK"));
        small(TR("A playlist sorainak és az állomásállapotnak a színe állapotonként. „Alap”: a szokásos szín (a szóló és a betöltött soroknál a "
                 "lejátszóé, a többinél a kategóriáé)."));
        {
            auto *g = new QGridLayout;
            g->setHorizontalSpacing(10);
            g->setVerticalSpacing(6);
            int n = 0;
            for (const auto &[key, label] : theme::stateColorKeys()) {
                if (key == QLatin1String("played")) continue;          // külön, lent
                auto *b = new QPushButton;
                b->setObjectName(QStringLiteral("state_") + key);
                auto *x = new QPushButton(QStringLiteral("×"));
                x->setToolTip(TR("Vissza az alap színre"));
                x->setAccessibleName(TR("%1: vissza az alap színre").arg(label));
                x->setFixedWidth(30);
                auto show = [b, x, key = key] {
                    const QColor c = theme::stateColor(key.toLatin1().constData());
                    QPixmap pm(14, 14);
                    pm.fill(c.isValid() ? c : QColor(Qt::transparent));
                    b->setIcon(c.isValid() ? QIcon(pm) : QIcon());
                    b->setText(c.isValid() ? c.name() : TR("Alap"));
                    x->setEnabled(c.isValid());
                };
                show();
                connect(b, &QPushButton::clicked, this, [this, show, key = key, label = label] {
                    const QColor cur = theme::stateColor(key.toLatin1().constData());
                    const QColor c = QColorDialog::getColor(cur.isValid() ? cur : theme::amber, this, label);
                    if (!c.isValid()) return;
                    theme::setStateColor(key, c);
                    show();
                    main_->refreshPlaylistView();
                    main_->syncEmergencyUi();
                });
                connect(x, &QPushButton::clicked, this, [this, show, key = key] {
                    theme::setStateColor(key, QColor());
                    show();
                    main_->refreshPlaylistView();
                    main_->syncEmergencyUi();
                });
                auto *lab = new QLabel(label);
                lab->setBuddy(b);
                const int col = n % 2 * 4;
                g->addWidget(lab, n / 2, col);
                g->addWidget(b, n / 2, col + 1);
                g->addWidget(x, n / 2, col + 2);
                ++n;
            }
            g->setColumnMinimumWidth(3, 24);
            g->setColumnStretch(8, 1);
            root->addLayout(g);
        }

        cap(TR("LEJÁTSZOTT SOROK"));
        small(TR("A playlist lejátszott sorai alapból halványítva látszanak. Saját színnel (a NexGen sémában ciánkék) színezett "
                 "sávként maradnak olvashatók."));
        auto *played = new QComboBox;
        played->setObjectName("playedColor");
        played->addItem(TR("halványítva (alap)"), QString());
        played->addItem(TR("ciánkék"), QStringLiteral("#00d8ff"));
        played->addItem(TR("zöld"), QStringLiteral("#45d483"));
        played->addItem(TR("szürke"), QStringLiteral("#8a93a0"));
        played->setCurrentIndex(std::max(0, played->findData(QSettings().value(QStringLiteral("ui/playedColor")).toString())));
        auto *plf = new QFormLayout;
        plf->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
        plf->addRow(TR("Szín"), played);
        root->addLayout(plf);
        connect(played, &QComboBox::activated, this, [this, played] {
            const QString v = played->currentData().toString();
            if (v.isEmpty()) QSettings().remove(QStringLiteral("ui/playedColor"));
            else QSettings().setValue(QStringLiteral("ui/playedColor"), v);
            main_->refreshPlaylistView();
        });

        cap(TR("BETŰMÉRET"));
        small(TR("A program szövegeinek mérete (menük, gombok, listák, lejátszók). Azonnal érvényesül; a playlist betűje külön is állítható fent."));
        auto *fpx = new QSpinBox;
        fpx->setObjectName("uiFontPx");
        fpx->setRange(11, 22);
        fpx->setSuffix(QStringLiteral(" px"));
        fpx->setValue(theme::fontPx());
        auto *fpxReset = new QPushButton(TR("Alapértelmezett"));
        auto *fpxRow = new QHBoxLayout;
        fpxRow->addWidget(fpx);
        fpxRow->addWidget(fpxReset);
        fpxRow->addStretch(1);
        auto *ff = new QFormLayout;
        ff->addRow(TR("Betűméret"), fpxRow);
        // Elemenként: a hangtár és a cartwall betűje (0 = a program betűméretével együtt).
        for (const auto &[key, label] : {std::pair{"ui/libraryFontPx", TR("A hangtár listája")}, std::pair{"ui/cartFontPx", TR("A cartwall gombjai")}}) {
            auto *sb = new QSpinBox;
            sb->setObjectName(QLatin1String(key));
            sb->setRange(9, 30);
            sb->setSpecialValueText(TR("alap"));
            sb->setSuffix(QStringLiteral(" px"));
            sb->setValue(QSettings().value(QLatin1String(key), 9).toInt());
            ff->addRow(label, sb);
            connect(sb, &QSpinBox::valueChanged, this, [this, k = QString::fromLatin1(key)](int v) {
                if (v <= 9) QSettings().remove(k);
                else QSettings().setValue(k, v);
                main_->applyListFonts();
            });
        }
        root->addLayout(ff);
        connect(fpx, &QSpinBox::valueChanged, this, [](int v) {
            QSettings().setValue(QStringLiteral("ui/fontPx"), v);
            theme::reapply();
        });
        connect(fpxReset, &QPushButton::clicked, this, [fpx] { fpx->setValue(13); });

        auto *tips = new QCheckBox(TR("Súgó-szövegek (tooltip) megjelenítése"));
        tips->setObjectName("uiTooltips");
        tips->setToolTip(TR("Kikapcsolva a gombok fölé húzott egér nem ír ki magyarázatot."));
        tips->setChecked(QSettings().value(QStringLiteral("ui/tooltips"), true).toBool());
        root->addWidget(tips);
        connect(tips, &QCheckBox::toggled, this, [this](bool on) {
            QSettings().setValue(QStringLiteral("ui/tooltips"), on);
            if (main_) main_->setTooltipsEnabled(on);
        });

        cap(TR("A FELÜLET MÉRETE"));
        small(TR("Minden felirat, gomb és ablak ennyivel nagyobb. A program következő indításakor lép életbe."));
        auto *scale = new QComboBox;
        scale->setObjectName("uiScale");
        for (int pct : {100, 110, 125, 140, 150, 175, 200}) scale->addItem(QStringLiteral("%1 %").arg(pct), pct);
        scale->setCurrentIndex(std::max(0, scale->findData(theme::uiScalePercent())));
        auto *sf = new QFormLayout;
        sf->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
        sf->addRow(TR("Méret"), scale);
        root->addLayout(sf);
        connect(scale, &QComboBox::activated, this, [scale] { QSettings().setValue(QStringLiteral("ui/scale"), scale->currentData().toInt()); });
        root->addStretch(1);
    }

    addUsersPage(newPage(TR("Felhasználók")));
    addStationSpacePage(newPage(TR("Állomás munkatere")));
    addPresenterPage(newPage(TR("Műsorvezetői nézet")), main_->database());
    addShortcutsPage(newPage(TR("Gyorsbillentyűk")));

    root = newPage(TR("MIDI"));
    if (MidiControl *mc = MidiControl::instance()) {
        auto cap = [&](const QString &t) {
            auto *c = new QLabel(t);
            c->setObjectName("caption");
            root->addWidget(c);
        };
        auto small = [&](const QString &t) {
            auto *l = new QLabel(t);
            l->setObjectName("small");
            l->setWordWrap(true);
            root->addWidget(l);
            return l;
        };
        cap(TR("MIDI-ESZKÖZ"));
        small(TR("Egy MIDI-képes keverőpult (például RØDECaster Pro) vagy kontroller gombjaival és fadereivel kezelheted a "
                 "programot. Itt azok az eszközök látszanak, amelyeket a rendszer MIDI-eszközként ismer (Windows alatt az "
                 "Eszközkezelőben is látszanak). Ha az eszköz nem küld üzenetet, nézd meg a saját beállításaiban, hogy a "
                 "MIDI-vezérlés be van-e kapcsolva."));
        auto *devRow = new QHBoxLayout;
        devRow->setSpacing(6);
        auto *dev = new QComboBox;
        dev->setObjectName("midiDevice");
        dev->setMinimumWidth(280);
        auto *refreshDev = new QPushButton(TR("Frissítés"));
        refreshDev->setObjectName("midiRefresh");
        devRow->addWidget(dev, 1);
        devRow->addWidget(refreshDev);
        root->addLayout(devRow);
        auto *status = small(QString());
        status->setObjectName("midiStatus");
        auto *monitor = new QLabel(TR("Utolsó üzenet: —"));
        monitor->setObjectName("mono");
        monitor->setToolTip(TR("Az eszközről érkező utolsó üzenet: így látszik, hogy a gombok és faderek mit küldenek"));
        root->addWidget(monitor);

        cap(TR("VEZÉRLÉS"));
        small(TR("Tanuló mód: kattints a művelet „Tanítás” gombjára, majd nyomd meg a gombot vagy mozdítsd meg a fadert az "
                 "eszközön. Gombhoz: indítás és leállítás, következő, kiúsztatás, cartwall. Faderhez: hangerő (a fader teteje "
                 "0 dB) vagy fader-indítás (a fader felhúzására indul, lehúzására megáll a lejátszó; a mikrofon faderénél "
                 "bekapcsol, illetve kikapcsol az ON AIR). Egy fader lehet egyszerre hangerő és fader-indítás is."));
        auto *table = new QTableWidget(0, 4);
        table->setObjectName("midiBindings");
        table->setHorizontalHeaderLabels({TR("Művelet"), TR("Vezérlő"), QString(), QString()});
        table->verticalHeader()->hide();
        table->verticalHeader()->setDefaultSectionSize(34);
        table->setShowGrid(false);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionMode(QAbstractItemView::NoSelection);
        table->setFocusPolicy(Qt::NoFocus);
        table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
        table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
        table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
        table->setMinimumHeight(320);
        root->addWidget(table, 1);
        auto *learnNote = small(QString());
        learnNote->setObjectName("midiLearnNote");

        auto *opts = new QHBoxLayout;
        opts->setSpacing(8);
        auto *thrLabel = new QLabel(TR("Fader-indítás: nyitottnak számít efölött"));
        auto *thr = new QSpinBox;
        thr->setObjectName("midiFaderThreshold");
        thr->setRange(1, 50);
        thr->setSuffix(QStringLiteral(" %"));
        thr->setValue(mc->faderStartThreshold());
        auto *clearAll = new QPushButton(TR("Összes hozzárendelés törlése"));
        clearAll->setObjectName("midiClearAll");
        auto *faderEnds = new QCheckBox(TR("A fader lehúzása befejezi az elemet (betölti a következőt)"));
        faderEnds->setObjectName("midiFaderEnds");
        faderEnds->setToolTip(TR("Bekapcsolva a lehúzott fader lejátszottnak veszi az elemet, és a következő töltődik a lejátszóba. Kikapcsolva az elem megáll a kezdőpontján, és a fader újra felhúzva elölről indítja."));
        faderEnds->setChecked(QSettings().value(QStringLiteral("midi/faderEnds"), true).toBool());
        connect(faderEnds, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue(QStringLiteral("midi/faderEnds"), on); });
        opts->addWidget(thrLabel);
        opts->addWidget(thr);
        opts->addSpacing(12);
        opts->addWidget(faderEnds);
        opts->addStretch(1);
        opts->addWidget(clearAll);
        root->addLayout(opts);
        auto *outBoost = new QCheckBox(TR("A kimenet (KI) MIDI faderének teteje +6 dB (kikapcsolva 0 dB)"));
        outBoost->setObjectName("midiOutBoost");
        outBoost->setChecked(QSettings().value(QStringLiteral("midi/outBoost"), false).toBool());
        connect(outBoost, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue(QStringLiteral("midi/outBoost"), on); });
        root->addWidget(outBoost);

        auto fillDevices = [=] {
            const QSignalBlocker b(dev);
            dev->clear();
            dev->addItem(TR("Nincs (kikapcsolva)"), QString());
            bool found = mc->deviceId().isEmpty();
            for (const MidiControl::PortInfo &p : MidiControl::ports()) {
                dev->addItem(p.name, p.id);
                dev->setItemData(dev->count() - 1, p.name, Qt::UserRole + 1);
                if (p.id == mc->deviceId() || (!mc->deviceName().isEmpty() && p.name == mc->deviceName())) found = true;
            }
            if (!found) {
                dev->addItem(TR("%1 (nincs csatlakoztatva)").arg(mc->deviceName().isEmpty() ? mc->deviceId() : mc->deviceName()), mc->deviceId());
                dev->setItemData(dev->count() - 1, mc->deviceName(), Qt::UserRole + 1);
            }
            int idx = dev->findData(mc->deviceId());
            if (idx < 0 && !mc->deviceName().isEmpty()) idx = dev->findText(mc->deviceName());
            dev->setCurrentIndex(std::max(0, idx));
        };
        // A táblázat sorai egyszer készülnek; a frissítés csak a feliratokat és az állapotot írja át (a gombok a saját
        // kattintásuk közben nem törlődhetnek).
        const QVector<MidiControl::Action> acts = MidiControl::actions();
        table->setRowCount(int(acts.size()));
        QVector<QPushButton *> learnBtns, clearBtns;
        for (int r = 0; r < acts.size(); ++r) {
            const MidiControl::Action &a = acts[r];
            auto *name = new QTableWidgetItem(a.label);
            name->setToolTip(a.kind == MidiControl::Button ? TR("Gomb") : TR("Fader"));
            table->setItem(r, 0, name);
            table->setItem(r, 1, new QTableWidgetItem);
            auto *learn = new QPushButton(TR("Tanítás"));
            learn->setObjectName(QStringLiteral("midiLearn_") + a.id);
            // A „Mozdítsd meg…” felirat is elférjen (az oszlop a gomb méretéhez igazodik).
            learn->setMinimumWidth(learn->fontMetrics().horizontalAdvance(TR("Mozdítsd meg…")) + 32);
            learn->setToolTip(a.kind == MidiControl::Button ? TR("Kattints rá, majd nyomd meg a gombot az eszközön")
                                                            : TR("Kattints rá, majd mozdítsd meg a fadert az eszközön"));
            connect(learn, &QPushButton::clicked, this, [mc, learnNote, id = a.id] {
                if (mc->learning() == id) {
                    mc->cancelLearn();
                    learnNote->setText(TR("A tanítás megszakadt."));
                } else {
                    mc->startLearn(id);
                }
            });
            table->setCellWidget(r, 2, learn);
            auto *clr = new QPushButton(TR("Törlés"));
            clr->setObjectName(QStringLiteral("midiClear_") + a.id);
            connect(clr, &QPushButton::clicked, this, [mc, id = a.id] { mc->setBinding(id, QString()); });
            table->setCellWidget(r, 3, clr);
            learnBtns << learn;
            clearBtns << clr;
        }
        auto fillTable = [=] {
            for (int r = 0; r < acts.size(); ++r) {
                const MidiControl::Action &a = acts[r];
                const QString key = mc->binding(a.id);
                QTableWidgetItem *ctl = table->item(r, 1);
                ctl->setText(key.isEmpty() ? QStringLiteral("—") : MidiControl::describe(key));
                ctl->setForeground(key.isEmpty() ? theme::muted : theme::text);
                const bool on = mc->learning() == a.id;
                QPushButton *learn = learnBtns[r];
                learn->setText(on ? TR("Mozdítsd meg…") : TR("Tanítás"));
                if (learn->property("active").toBool() != on) {
                    learn->setProperty("active", on);
                    learn->style()->unpolish(learn);
                    learn->style()->polish(learn);
                }
                clearBtns[r]->setEnabled(!key.isEmpty());
            }
            const QString l = mc->learning();
            if (!l.isEmpty())
                learnNote->setText((MidiControl::action(l).kind == MidiControl::Button
                                        ? TR("Tanítás: „%1” – nyomd meg a gombot az eszközön (a „Mozdítsd meg…” gombbal megszakítható).")
                                        : TR("Tanítás: „%1” – mozdítsd meg a fadert az eszközön (a „Mozdítsd meg…” gombbal megszakítható)."))
                                       .arg(MidiControl::action(l).label));
        };
        fillDevices();
        fillTable();
        status->setText(mc->statusText());
        connect(dev, &QComboBox::activated, this, [=] {
            mc->setDevice(dev->currentData().toString(), dev->currentData().toString().isEmpty() ? QString()
                                                                                                  : dev->currentData(Qt::UserRole + 1).toString());
        });
        connect(refreshDev, &QPushButton::clicked, this, [=] { fillDevices(); });
        connect(mc, &MidiControl::statusChanged, this, [=] {
            status->setText(mc->statusText());
            fillTable();
        });
        connect(mc, &MidiControl::bindingsChanged, this, fillTable);
        connect(mc, &MidiControl::messageSeen, this, [monitor](const QString &key, int value) {
            monitor->setText(TR("Utolsó üzenet: %1 · érték %2").arg(MidiControl::describe(key)).arg(value));
        });
        connect(mc, &MidiControl::learned, this, [=](const QString &id, const QString &key, const QStringList &moved) {
            QString t = TR("„%1” ← %2").arg(MidiControl::action(id).label, MidiControl::describe(key));
            if (!moved.isEmpty()) {
                QStringList names;
                for (const QString &m : moved) names << MidiControl::action(m).label;
                t += QLatin1Char(' ') + TR("(eddig ehhez tartozott: %1)").arg(names.join(QStringLiteral(", ")));
            }
            fillTable();
            learnNote->setText(t);
        });
        connect(thr, &QSpinBox::valueChanged, this, [mc](int v) { mc->setFaderStartThreshold(v); });
        connect(clearAll, &QPushButton::clicked, this, [this, mc] {
            if (!qEnvironmentVariableIsSet("ETER_AUTOCONFIRM")
                && QMessageBox::question(this, TR("MIDI"), TR("Minden MIDI-hozzárendelés törlődik. Folytatod?")) != QMessageBox::Yes)
                return;
            mc->clearAll();
        });
        // Az ablak bezárásakor a félbehagyott tanítás megszakad.
        connect(this, &QObject::destroyed, mc, [mc] { mc->cancelLearn(); });
    }

    addConsolePage(newPage(TR("Keverőpult")));

    root = newPage(TR("Lapok"));
    Access::free(root->parentWidget());
    {
        // A főablak fülei: amelyik nem kell, elrejthető. A rejtett lap a háttérben tovább működik.
        auto *cap = new QLabel(TR("LÁTHATÓ LAPOK"));
        cap->setObjectName("caption");
        root->addWidget(cap);
        auto *about = new QLabel(TR("A kikapcsolt lap füle eltűnik a főablakból. A lap a háttérben tovább működik: például "
                                    "az időzített események akkor is lefutnak, ha az Időzítések lap rejtett. A Beállítások "
                                    "fül elrejtése után a beállítások az Eszközök → Beállítások menüből (Ctrl+,) érhetők el."));
        about->setObjectName("small");
        about->setWordWrap(true);
        root->addWidget(about);
        const QStringList hidden = MainWindow::hiddenTabs();
        QVector<QCheckBox *> boxes;
        for (const auto &[key, label] : MainWindow::tabList()) {
            auto *c = new QCheckBox(label);
            c->setObjectName(QStringLiteral("tab_") + key);
            c->setChecked(!hidden.contains(key));
            c->setProperty("tabKey", key);
            root->addWidget(c);
            boxes << c;
        }
        for (QCheckBox *c : boxes)
            connect(c, &QCheckBox::toggled, this, [this, boxes] {
                QStringList keys;
                for (QCheckBox *b : boxes)
                    if (!b->isChecked()) keys << b->property("tabKey").toString();
                MainWindow::setHiddenTabs(keys);
                main_->applyTabVisibility();
            });
        root->addStretch(1);
    }

    root = newPage(TR("Weboldal"));
    {
        // Weboldal: „Most szól”, „Következő számok” és számkérés a WordPress-oldalon (Éter Radio bővítmény).
        Database *db = main_->database();
        const WebSync::Config cur = WebSync::loadConfig();
        auto *cap = new QLabel(TR("WEBOLDAL"));
        cap->setObjectName("caption");
        root->addWidget(cap);
        auto *about = new QLabel(TR("Az Éter elküldi a weboldalnak, mi szól, mi következik és mi szólt a legtöbbször, és onnan "
                                    "gyűjti a látogatók számkéréseit. A kapcsolatot mindig a program kezdeményezi, ezért a stúdió "
                                    "gépét nem kell az internet felől elérhetővé tenni. WordPress-oldalra az Éter Radio "
                                    "bővítményt kell telepíteni (eter-radio-<verzió>.zip): a címet és a kulcsot a WordPressben a "
                                    "Beállítások → Éter Radio oldalon találod. Bármilyen más oldalhoz az Éter Web modul való "
                                    "(eter-web-<verzió>.zip, egy mappa bármely PHP-s tárhelyen): a címet és a kulcsot az admin.php oldala mutatja."));
        about->setObjectName("small");
        about->setWordWrap(true);
        root->addWidget(about);
        auto *on = new QCheckBox(TR("Kapcsolat a weboldallal"));
        on->setObjectName("webOn");
        on->setChecked(cur.enabled);
        root->addWidget(on);
        auto *g = new QGridLayout;
        g->setHorizontalSpacing(10);
        g->setVerticalSpacing(8);
        g->setColumnStretch(1, 1);
        auto *url = new QLineEdit(cur.url);
        url->setObjectName("webUrl");
        url->setPlaceholderText(QStringLiteral("https://radio.example.com"));
        auto *key = new QLineEdit(cur.key);
        key->setObjectName("webKey");
        key->setEchoMode(QLineEdit::Password);
        auto *showKey = new QCheckBox(TR("Megjelenítés"));
        connect(showKey, &QCheckBox::toggled, key, [key](bool v) { key->setEchoMode(v ? QLineEdit::Normal : QLineEdit::Password); });
        g->addWidget(new QLabel(TR("A weboldal címe")), 0, 0);
        g->addWidget(url, 0, 1, 1, 2);
        g->addWidget(new QLabel(TR("Kulcs")), 1, 0);
        g->addWidget(key, 1, 1);
        g->addWidget(showKey, 1, 2);
        auto *nextCount = new QSpinBox;
        nextCount->setObjectName("webNext");
        nextCount->setRange(1, 20);
        nextCount->setValue(cur.nextCount);
        nextCount->setSuffix(TR(" szám"));
        auto *musicOnly = new QCheckBox(TR("csak zenék (jingle, reklám, hírek és hasonlók nélkül)"));
        musicOnly->setChecked(cur.musicOnly);
        auto *nextRow = new QHBoxLayout;
        nextRow->addWidget(nextCount);
        nextRow->addSpacing(12);
        nextRow->addWidget(musicOnly);
        nextRow->addStretch(1);
        g->addWidget(new QLabel(TR("Következő számok")), 2, 0);
        g->addLayout(nextRow, 2, 1, 1, 2);
        root->addLayout(g);

        auto *reqCap = new QLabel(TR("SZÁMKÉRÉS"));
        reqCap->setObjectName("caption");
        root->addWidget(reqCap);
        auto *reqOn = new QCheckBox(TR("A látogatók kérhetnek számot a weboldalon"));
        reqOn->setObjectName("webRequests");
        reqOn->setChecked(cur.requests);
        root->addWidget(reqOn);
        auto *reqAbout = new QLabel(TR("A kért szám a most szóló elem után kerül a playlistbe; ha már vannak kérések a "
                                       "sorban, az utolsó alá. Ha nincs kérés, a playlist a szokásos módon megy tovább. A "
                                       "kérések a felső sáv Kérések gombjával nézhetők meg."));
        reqAbout->setObjectName("small");
        reqAbout->setWordWrap(true);
        root->addWidget(reqAbout);
        auto *rg = new QGridLayout;
        rg->setHorizontalSpacing(10);
        rg->setVerticalSpacing(8);
        rg->setColumnStretch(1, 1);
        rg->setColumnStretch(3, 1);
        auto *approve = new QComboBox;
        approve->setObjectName("webApprove");
        approve->addItem(TR("magától a playlistbe kerül"), false);
        approve->addItem(TR("a stúdióban jóvá kell hagyni"), true);
        approve->setCurrentIndex(cur.approve ? 1 : 0);
        rg->addWidget(new QLabel(TR("A kérés")), 0, 0);
        rg->addWidget(approve, 0, 1, 1, 3, Qt::AlignLeft);
        auto *what = new QComboBox;
        what->setObjectName("webWhat");
        what->addItem(TR("minden zene"), true);
        what->addItem(TR("a kijelölt kategóriák"), false);
        what->setCurrentIndex(cur.allMusic ? 0 : 1);
        auto *when = new QComboBox;
        when->setObjectName("webWhen");
        when->addItem(TR("mindig"), true);
        when->addItem(TR("a kijelölt sémák óráiban"), false);
        when->setCurrentIndex(cur.always ? 0 : 1);
        rg->addWidget(new QLabel(TR("Kérhető")), 1, 0);
        rg->addWidget(what, 1, 1);
        rg->addWidget(new QLabel(TR("Mikor")), 1, 2);
        rg->addWidget(when, 1, 3);
        auto *cats = new QListWidget;
        cats->setObjectName("webCategories");
        for (const Category &c : db->itemCategories()) {
            auto *it = new QListWidgetItem(c.label(), cats);
            it->setData(Qt::UserRole, c.id);
            it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
            it->setCheckState(cur.categories.contains(c.id) ? Qt::Checked : Qt::Unchecked);
        }
        auto *clocks = new QListWidget;
        clocks->setObjectName("webClocks");
        for (const Clock &c : db->clocks()) {
            auto *it = new QListWidgetItem(c.name, clocks);
            it->setData(Qt::UserRole, c.id);
            it->setFlags(it->flags() | Qt::ItemIsUserCheckable);
            it->setCheckState(cur.clocks.contains(c.id) ? Qt::Checked : Qt::Unchecked);
        }
        cats->setMaximumHeight(130);
        clocks->setMaximumHeight(130);
        clocks->setToolTip(TR("Az órarácsban ezekhez a sémákhoz rendelt órákban lehet kérni"));
        rg->addWidget(cats, 2, 1);
        rg->addWidget(clocks, 2, 3);
        root->addLayout(rg);

        // Jingle, sweeper a kért szám előtt
        auto *beforeCap = new QLabel(TR("A KÉRT SZÁM ELŐTT"));
        beforeCap->setObjectName("caption");
        root->addWidget(beforeCap);
        auto *before = new QComboBox;
        before->setObjectName("webBefore");
        before->addItem(TR("semmi"), WebSync::Config::Nothing);
        before->addItem(TR("egy elem a hangtárból"), WebSync::Config::OneItem);
        before->addItem(TR("véletlen elem kategóriából"), WebSync::Config::FromCategory);
        before->setCurrentIndex(std::max(0, before->findData(cur.before)));
        auto *beforeItem = new QLabel;
        beforeItem->setObjectName("webBeforeItem");
        beforeItem->setTextFormat(Qt::PlainText);
        beforeItem->setWordWrap(true);
        auto *beforePick = new QPushButton(TR("Választás…"));
        beforePick->setObjectName("webBeforePick");
        auto *beforeCat = new QComboBox;
        beforeCat->setObjectName("webBeforeCategory");
        for (const Category &c : db->itemCategories())
            beforeCat->addItem(swatchIcon(QColor(c.color)), QStringLiteral("%1  (%2)").arg(c.label(), i18n::locale().toString(c.branchCount)), c.id);
        if (beforeCat->count() == 0) beforeCat->addItem(TR("Még nincs kategória"), 0);
        int startCat = beforeCat->findData(cur.beforeCategory);
        if (startCat < 0)                                        // első alkalommal az első jingle-kategória
            for (const Category &c : db->itemCategories())
                if (startCat < 0 && c.kind == QLatin1String("jingle")) startCat = beforeCat->findData(c.id);
        beforeCat->setCurrentIndex(std::max(0, startCat));
        auto *beforeHow = new QComboBox;
        beforeHow->setObjectName("webBeforeHow");
        beforeHow->addItem(TR("önállóan, a szám előtt"), false);
        beforeHow->addItem(TR("a szám intrójára fektetve (sweeper)"), true);
        beforeHow->setCurrentIndex(cur.beforeOver ? 1 : 0);
        beforeHow->setToolTip(TR("Ráfektetve csak akkor szól, ha teljesen elfér a szám intrója alatt; ha nem, önállóan, a szám előtt."));
        auto *beforeDuckLabel = new QLabel(TR("alatta a zene"));
        auto *beforeDuck = new QDoubleSpinBox;
        beforeDuck->setObjectName("webBeforeDuck");
        beforeDuck->setRange(-30, 0);
        beforeDuck->setDecimals(0);
        beforeDuck->setSuffix(TR(" dB"));
        beforeDuck->setValue(cur.beforeDuckDb);
        auto *beforeFirst = new QCheckBox(TR("Egymás utáni kéréseknél csak az első előtt"));
        beforeFirst->setObjectName("webBeforeFirst");
        beforeFirst->setChecked(cur.beforeFirstOnly);
        auto *bg = new QGridLayout;
        bg->setHorizontalSpacing(10);
        bg->setVerticalSpacing(8);
        bg->setColumnStretch(3, 1);
        auto *beforeHowLabel = new QLabel(TR("Hogyan szóljon"));
        bg->addWidget(new QLabel(TR("Mi szóljon")), 0, 0);
        bg->addWidget(before, 0, 1);
        bg->addWidget(beforeCat, 0, 2, 1, 2, Qt::AlignLeft);
        bg->addWidget(beforePick, 0, 2);
        bg->addWidget(beforeItem, 0, 3);
        bg->addWidget(beforeHowLabel, 1, 0);
        bg->addWidget(beforeHow, 1, 1);
        bg->addWidget(beforeDuckLabel, 1, 2);
        bg->addWidget(beforeDuck, 1, 3, Qt::AlignLeft);
        bg->addWidget(beforeFirst, 2, 0, 1, 4);
        root->addLayout(bg);
        auto *beforeNote = new QLabel(TR("A kért számmal együtt kerül a playlistbe, vele együtt mozog és törlődik. Kategóriánál az ütemező ismétlési szabályai "
                                         "szerint választ; egy mappa a Figyelt mappák oldalon köthető kategóriához."));
        beforeNote->setObjectName("small");
        beforeNote->setWordWrap(true);
        root->addWidget(beforeNote);
        auto beforeId = std::make_shared<int>(cur.beforeItem);
        auto showBefore = [=] {
            const Item it = *beforeId > 0 ? db->item(*beforeId) : Item();
            beforeItem->setText(!it.id ? TR("nincs kiválasztva") : it.artist.isEmpty() ? it.title : QStringLiteral("%1 – %2").arg(it.artist, it.title));
            const int kind = before->currentData().toInt();
            beforeItem->setVisible(kind == WebSync::Config::OneItem);
            beforePick->setVisible(kind == WebSync::Config::OneItem);
            beforeCat->setVisible(kind == WebSync::Config::FromCategory);
            const bool any = kind != WebSync::Config::Nothing, over = any && beforeHow->currentData().toBool();
            for (QWidget *w : std::initializer_list<QWidget *>{beforeHowLabel, beforeHow, beforeFirst, beforeNote}) w->setVisible(any);
            beforeDuckLabel->setVisible(over);
            beforeDuck->setVisible(over);
        };
        showBefore();
        connect(before, &QComboBox::currentIndexChanged, this, showBefore);
        connect(beforeHow, &QComboBox::currentIndexChanged, this, showBefore);
        connect(beforePick, &QPushButton::clicked, this, [=, this] {
            auto *dlg = new ItemPickerDialog(db, this, QStringLiteral("picker_category_request"));
            dlg->setAttribute(Qt::WA_DeleteOnClose);
            connect(dlg, &ItemPickerDialog::picked, this, [=](int id) {
                *beforeId = id;
                showBefore();
            });
            dlg->open();
        });

        // Védelem a kérésáradat ellen (csak a magától a playlistbe kerülő kéréseknél hat).
        auto *guard = new QCheckBox(TR("Védelem a kérésáradat ellen"));
        guard->setObjectName("webThrottle");
        guard->setChecked(cur.throttle);
        guard->setToolTip(TR("A magától a playlistbe kerülő kéréseknél: legfeljebb néhány kérés kerül be egyszerre, a többi tartva vár; "
                             "túl sok kérésnél az Éter riaszt, és a műsorvezetőig nem dolgoz fel újabbat."));
        auto *batch = new QSpinBox;
        batch->setObjectName("webBatch");
        batch->setRange(1, 50);
        batch->setValue(cur.batch);
        auto *holdSecs = new QSpinBox;
        holdSecs->setObjectName("webHold");
        holdSecs->setRange(5, 3600);
        holdSecs->setValue(cur.holdSecs);
        auto *alertCount = new QSpinBox;
        alertCount->setObjectName("webAlert");
        alertCount->setRange(5, 1000);
        alertCount->setValue(cur.alertCount);
        auto *gl = new QGridLayout;
        gl->setHorizontalSpacing(10);
        gl->setVerticalSpacing(8);
        gl->addWidget(guard, 0, 0, 1, 4);
        gl->addWidget(new QLabel(TR("Egyszerre bekerülő kérés")), 1, 0);
        gl->addWidget(batch, 1, 1);
        gl->addWidget(new QLabel(TR("ennyi másodpercenként")), 1, 2);
        gl->addWidget(holdSecs, 1, 3);
        gl->addWidget(new QLabel(TR("Riasztás egy percen belül ennyi kérésnél")), 2, 0, 1, 3);
        gl->addWidget(alertCount, 2, 3);
        gl->setColumnStretch(4, 1);
        root->addLayout(gl);
        auto *guardNote = new QLabel(TR("A többi kérés tartva vár (a weboldalon „vár”), és sorban kerül be. Riasztásnál a kérések feldolgozása leáll, a beérkezők "
                                        "jóváhagyásra várnak, amíg a műsorvezető a Kérések panelen nem törli a riasztást. A weboldali bővítmény (Éter Radio) és az "
                                        "Éter Web is korlátozza, hogy egy látogató milyen gyakran kérhet; ez az Éter végső védelme."));
        guardNote->setObjectName("small");
        guardNote->setWordWrap(true);
        root->addWidget(guardNote);

        auto *applyRow = new QHBoxLayout;
        auto *apply = new QPushButton(TR("Alkalmazás"));
        apply->setObjectName("webApply");
        applyRow->addWidget(apply);
        applyRow->addStretch(1);
        root->addLayout(applyRow);
        auto *status = new QLabel;
        status->setObjectName("small");
        status->setWordWrap(true);
        status->setTextInteractionFlags(Qt::TextSelectableByMouse);
        root->addWidget(status);
        root->addStretch(1);

        auto refresh = [=] {
            for (QWidget *w : std::initializer_list<QWidget *>{url, key, showKey, nextCount, musicOnly, reqOn})
                w->setEnabled(on->isChecked());
            const bool r = on->isChecked() && reqOn->isChecked();
            for (QWidget *w : std::initializer_list<QWidget *>{approve, what, when, guard, before, beforePick, beforeCat, beforeHow, beforeDuck, beforeFirst}) w->setEnabled(r);
            for (QWidget *w : std::initializer_list<QWidget *>{batch, holdSecs, alertCount}) w->setEnabled(r && guard->isChecked());
            cats->setEnabled(r && what->currentIndex() == 1);
            clocks->setEnabled(r && when->currentIndex() == 1);
        };
        refresh();
        connect(on, &QCheckBox::toggled, this, refresh);
        connect(reqOn, &QCheckBox::toggled, this, refresh);
        connect(guard, &QCheckBox::toggled, this, refresh);
        connect(what, &QComboBox::currentIndexChanged, this, refresh);
        connect(when, &QComboBox::currentIndexChanged, this, refresh);
        auto checked = [](QListWidget *l) {
            QList<int> ids;
            for (int i = 0; i < l->count(); ++i)
                if (l->item(i)->checkState() == Qt::Checked) ids << l->item(i)->data(Qt::UserRole).toInt();
            return ids;
        };
        auto showStatus = [this, status] {
            WebSync *w = main_->webSync();
            status->setText(TR("Állapot: %1").arg(w ? w->status() : QString()));
        };
        connect(apply, &QPushButton::clicked, this, [=, this] {
            WebSync::Config c;
            c.enabled = on->isChecked();
            c.url = url->text().trimmed();
            c.key = key->text().trimmed();
            c.nextCount = nextCount->value();
            c.musicOnly = musicOnly->isChecked();
            c.requests = reqOn->isChecked();
            c.approve = approve->currentData().toBool();
            c.allMusic = what->currentData().toBool();
            c.categories = checked(cats);
            c.always = when->currentData().toBool();
            c.clocks = checked(clocks);
            c.throttle = guard->isChecked();
            c.batch = batch->value();
            c.holdSecs = holdSecs->value();
            c.alertCount = alertCount->value();
            c.before = before->currentData().toInt();
            c.beforeItem = *beforeId;
            c.beforeCategory = beforeCat->currentData().toInt();
            c.beforeOver = beforeHow->currentData().toBool();
            c.beforeDuckDb = beforeDuck->value();
            c.beforeFirstOnly = beforeFirst->isChecked();
            WebSync::saveConfig(c);
            main_->configureWeb();
            showStatus();
        });
        auto *t = new QTimer(this);
        connect(t, &QTimer::timeout, this, showStatus);
        t->start(1000);
        showStatus();
    }

    const ProgramSettings program{main_->database(), main_->playerCount(), [this] { main_->reloadMixSettings(); }};
    buildMixSettings(this, newPage(TR("Automatikus mix")), program);

    addNumbersPage(newPage(TR("Számozás")));
    addExternalPage(newPage(TR("Külső playlistek")));
    addWatchPage(newPage(TR("Figyelt mappák")));
    addWebhooksPage(newPage(TR("Webhookok")));
    addMicPage(newPage(TR("Mikrofon")));
    addRemoteMicPage(newPage(TR("Távoli mikrofon")));

    buildPlaylistSettings(this, newPage(TR("Playlist")), program);

    root = newPage(TR("Óra és időzóna"));
    addTimePage(root);
    {
        // Az Óra panel kinézete: digitális (elemenként testreszabható) vagy stúdióóra. A változás azonnal látszik.
        auto *cap = new QLabel(TR("AZ ÓRA KINÉZETE"));
        cap->setObjectName("caption");
        root->addWidget(cap);
        auto *styleRow = new QHBoxLayout;
        auto *sw = new QWidget;
        sw->setObjectName("viewSwitch");
        sw->setAttribute(Qt::WA_StyledBackground);
        auto *swl = new QHBoxLayout(sw);
        swl->setContentsMargins(2, 2, 2, 2);
        swl->setSpacing(2);
        auto *bDig = new QPushButton(TR("Digitális"));
        auto *bStu = new QPushButton(TR("Stúdióóra"));
        for (auto *b : {bDig, bStu}) {
            b->setCheckable(true);
            b->setAutoExclusive(true);
            b->setMinimumSize(100, 26);
            b->setFocusPolicy(Qt::NoFocus);
            swl->addWidget(b);
        }
        QSettings cs;
        const bool studioOn = cs.value("clock/style", "digital").toString() == QLatin1String("studio");
        (studioOn ? bStu : bDig)->setChecked(true);
        styleRow->addWidget(sw);
        styleRow->addStretch(1);
        root->addLayout(styleRow);
        connect(bDig, &QPushButton::clicked, this, [this] { QSettings().setValue("clock/style", "digital"); main_->applyClockStyle(); });
        connect(bStu, &QPushButton::clicked, this, [this] { QSettings().setValue("clock/style", "studio"); main_->applyClockStyle(); });

        // Színválasztó gomb: a „Témából” azt jelenti, hogy a szín a kiválasztott színsémából jön.
        auto colorPick = [this](const QString &key, const QString &title) {
            auto *w = new QWidget;
            auto *l = new QHBoxLayout(w);
            l->setContentsMargins(0, 0, 0, 0);
            l->setSpacing(4);
            auto *b = new QPushButton;
            auto *x = new QPushButton(QStringLiteral("×"));
            x->setToolTip(TR("Vissza a színsémából jövő színre"));
            x->setFixedWidth(30);
            x->setStyleSheet(QStringLiteral("QPushButton { padding: 4px 0; }"));
            w->setMaximumWidth(190);
            auto refresh = [key, b] {
                const QColor c(QSettings().value(key).toString());
                if (c.isValid()) {
                    QPixmap pm(14, 14);
                    pm.fill(c);
                    b->setIcon(QIcon(pm));
                    b->setText(c.name());
                } else {
                    b->setIcon(QIcon());
                    b->setText(TR("Témából"));
                }
            };
            refresh();
            connect(b, &QPushButton::clicked, this, [=, this] {
                const QColor cur(QSettings().value(key).toString());
                const QColor c = pickCustomColor(this, cur.isValid() ? cur : QColor(QStringLiteral("#f5a524")), title);
                if (!c.isValid()) return;
                QSettings().setValue(key, c.name());
                refresh();
                main_->applyClockStyle();
            });
            connect(x, &QPushButton::clicked, this, [=, this] {
                QSettings().remove(key);
                refresh();
                main_->applyClockStyle();
            });
            l->addWidget(b, 1);
            l->addWidget(x);
            return w;
        };

        auto *card = new QLabel(TR("Digitális óra: elemenként"));
        card->setObjectName("caption");
        root->addSpacing(10);
        root->addWidget(card);
        auto *grid = new QGridLayout;
        grid->setHorizontalSpacing(10);
        grid->setVerticalSpacing(8);
        grid->setColumnStretch(2, 1);
        const QStringList heads{TR("Elem"), TR("Látszik"), TR("Betűtípus"), TR("Méret"), TR("Szín"), TR("Vastagság")};
        for (int c = 0; c < heads.size(); ++c) {
            auto *h = new QLabel(heads[c]);
            h->setObjectName("small");
            grid->addWidget(h, 0, c);
        }
        struct El { const char *key; QString name; };
        const El els[3] = {{"time", TR("Idő (óó:pp:mm)")}, {"hour", TR("Következő óráig")}, {"date", TR("Dátum")}};
        QStringList families = QFontDatabase::families();
        for (int r = 0; r < 3; ++r) {
            const QString k = QStringLiteral("clock/") + QLatin1String(els[r].key) + QLatin1Char('/');
            grid->addWidget(new QLabel(els[r].name), r + 1, 0);
            auto *on = new QCheckBox;
            on->setChecked(cs.value(k + "on", true).toBool());
            grid->addWidget(on, r + 1, 1);
            auto *font = new QComboBox;
            font->addItem(TR("Alapértelmezett"), QString());
            for (const QString &f : families) font->addItem(f, f);
            font->setCurrentIndex(std::max(0, font->findData(cs.value(k + "font").toString())));
            font->setMaxVisibleItems(18);
            grid->addWidget(font, r + 1, 2);
            auto *size = new QSpinBox;
            size->setRange(0, 200);
            size->setSpecialValueText(TR("alap"));
            size->setSuffix(QStringLiteral(" px"));
            size->setValue(cs.value(k + "size", 0).toInt());
            grid->addWidget(size, r + 1, 3);
            grid->addWidget(colorPick(k + "color", TR("Az elem színe")), r + 1, 4);
            auto *bold = new QComboBox;
            bold->addItem(TR("Alap"), -1);
            bold->addItem(TR("Vastag"), 1);
            bold->addItem(TR("Normál"), 0);
            bold->setCurrentIndex(!cs.contains(k + "bold") ? 0 : cs.value(k + "bold").toBool() ? 1 : 2);
            grid->addWidget(bold, r + 1, 5);
            connect(on, &QCheckBox::toggled, this, [=, this](bool v) { QSettings().setValue(k + "on", v); main_->applyClockStyle(); });
            connect(font, &QComboBox::activated, this, [=, this] {
                const QString f = font->currentData().toString();
                if (f.isEmpty()) QSettings().remove(k + "font");
                else QSettings().setValue(k + "font", f);
                main_->applyClockStyle();
            });
            connect(size, &QSpinBox::valueChanged, this, [=, this](int v) {
                if (v <= 0) QSettings().remove(k + "size");
                else QSettings().setValue(k + "size", v);
                main_->applyClockStyle();
            });
            connect(bold, &QComboBox::activated, this, [=, this] {
                const int v = bold->currentData().toInt();
                if (v < 0) QSettings().remove(k + "bold");
                else QSettings().setValue(k + "bold", v == 1);
                main_->applyClockStyle();
            });
        }
        root->addLayout(grid);

        // Dátum: formátum és helye (az óra alatt vagy fölött).
        auto *df = new QFormLayout;
        df->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
        auto *dfmt = new QComboBox;
        dfmt->setObjectName("dateFormat");
        const QDate sample(2018, 8, 18);
        const struct { const char *key; QString label; } fmts[5] = {
            {"lang", TR("a felület nyelve szerint")}, {"os", TR("az operációs rendszer szerint")},
            {"us", TR("USA (MM/DD/YYYY)")}, {"uslong", TR("hosszú, angol")}, {"iso", TR("ISO (YYYY-MM-DD)")}};
        const QString curFmt = cs.value("ui/dateFormat", "lang").toString();
        for (const auto &f : fmts) {
            QSettings().setValue("ui/dateFormat", QLatin1String(f.key));
            dfmt->addItem(QStringLiteral("%1 – %2").arg(f.label, MainWindow::formatDateLong(sample)), QLatin1String(f.key));
        }
        QSettings().setValue("ui/dateFormat", curFmt);
        dfmt->setCurrentIndex(std::max(0, dfmt->findData(curFmt)));
        df->addRow(TR("Dátumformátum"), dfmt);
        auto *above = new QCheckBox(TR("A dátum az óra fölött"));
        above->setChecked(cs.value("clock/date/above", false).toBool());
        df->addRow(QString(), above);
        df->addRow(TR("Az Óra panel háttere"), colorPick(QStringLiteral("clock/bg"), TR("Az Óra panel háttere")));
        root->addSpacing(6);
        root->addLayout(df);
        connect(dfmt, &QComboBox::activated, this, [this, dfmt] {
            QSettings().setValue("ui/dateFormat", dfmt->currentData().toString());
            main_->applyClockStyle();
        });
        connect(above, &QCheckBox::toggled, this, [this](bool v) {
            QSettings().setValue("clock/date/above", v);
            main_->applyClockStyle();
        });

        auto *cap2 = new QLabel(TR("Stúdióóra"));
        cap2->setObjectName("caption");
        root->addSpacing(10);
        root->addWidget(cap2);
        auto *sg = new QGridLayout;
        sg->setHorizontalSpacing(10);
        sg->setVerticalSpacing(8);
        sg->setColumnStretch(2, 1);
        auto *ring = new QComboBox;
        ring->addItem(TR("A perc másodperce"), false);
        ring->addItem(TR("Az óra végéig hátralévő perc"), true);
        ring->setCurrentIndex(cs.value("clock/s/minutes", false).toBool() ? 1 : 0);
        sg->addWidget(new QLabel(TR("A gyűrű mutatja")), 0, 0);
        sg->addWidget(ring, 0, 1, Qt::AlignLeft);
        const struct { const char *key; QString label; } cols[4] = {{"lit", TR("Égő pontok")}, {"five", TR("Ötödik pontok")},
                                                                   {"off", TR("Kialudt pontok")}, {"digits", TR("Számjegyek")}};
        for (int i = 0; i < 4; ++i) {
            sg->addWidget(new QLabel(cols[i].label), i + 1, 0);
            sg->addWidget(colorPick(QStringLiteral("clock/s/") + QLatin1String(cols[i].key), cols[i].label), i + 1, 1);
        }
        auto *ghost = new QCheckBox(TR("Halvány „8-as” szegmensek a számjegyek mögött"));
        ghost->setChecked(cs.value("clock/s/ghost", true).toBool());
        auto *secs = new QCheckBox(TR("A másodperc a szám alatt"));
        secs->setChecked(cs.value("clock/s/seconds", true).toBool());
        sg->addWidget(ghost, 5, 0, 1, 2);
        sg->addWidget(secs, 6, 0, 1, 2);
        root->addLayout(sg);
        connect(ring, &QComboBox::activated, this, [=, this] { QSettings().setValue("clock/s/minutes", ring->currentData().toBool()); main_->applyClockStyle(); });
        connect(ghost, &QCheckBox::toggled, this, [this](bool v) { QSettings().setValue("clock/s/ghost", v); main_->applyClockStyle(); });
        connect(secs, &QCheckBox::toggled, this, [this](bool v) { QSettings().setValue("clock/s/seconds", v); main_->applyClockStyle(); });
        auto *note = new QLabel(TR("A stúdióóra színei alapból a kiválasztott színsémából jönnek, ezért a világos és a sötét sémán is jól látszanak. "
                                   "Az idő, a dátum és a „következő óráig” a stúdióórában is a fenti kapcsolókkal rejthető el."));
        note->setObjectName("small");
        note->setWordWrap(true);
        root->addWidget(note);
        auto *reset = new QPushButton(TR("Gyári beállítás"));
        reset->setToolTip(TR("Az óra minden beállítása visszaáll az alapértékre."));
        connect(reset, &QPushButton::clicked, this, [this] {
            QSettings s;
            s.remove("clock");
            main_->applyClockStyle();
            showPage(TR("Óra és időzóna"));
        });
        auto *rr = new QHBoxLayout;
        rr->addWidget(reset);
        rr->addStretch(1);
        root->addLayout(rr);
        root->addStretch(1);
    }

    root = newPage(TR("Elemzés"));
    if (LibraryAnalyzer *an = main_->analyzer()) {
        // A hangtár háttérelemzése (tempó, hangnem) és a hangnem jelölése.
        const LibraryAnalyzer::Config cur = an->config();
        auto *cap = new QLabel(TR("HÁTTÉRELEMZÉS"));
        cap->setObjectName("caption");
        root->addWidget(cap);
        auto *about = new QLabel(TR("A program a háttérben, a legkisebb prioritással végignézi a hangtár zenéit, és megbecsüli a "
                                    "hiányzó tempót (BPM) és hangnemet. Két szám között szünetet tart, hogy az adást ne zavarja; "
                                    "az új importokat magától felveszi. Csak az üres mezőt tölti ki: amit kézzel vagy a fájl "
                                    "címkéjéből (TBPM, TKEY) kapott, azt nem írja felül."));
        about->setObjectName("small");
        about->setWordWrap(true);
        root->addWidget(about);
        auto *on = new QCheckBox(TR("Háttérelemzés bekapcsolva"));
        on->setObjectName("analysisOn");
        on->setChecked(cur.enabled);
        root->addWidget(on);
        auto *winRow = new QHBoxLayout;
        auto *useWin = new QCheckBox(TR("Csak ebben az időablakban:"));
        useWin->setObjectName("analysisWindow");
        useWin->setChecked(cur.useWindow);
        auto hourSpin = [](int v) {
            auto *s = new QSpinBox;
            s->setRange(0, 23);
            s->setSuffix(QStringLiteral(":00"));
            s->setValue(v);
            return s;
        };
        QSpinBox *from = hourSpin(cur.fromHour), *to = hourSpin(cur.toHour);
        winRow->addWidget(useWin);
        winRow->addWidget(from);
        winRow->addWidget(new QLabel(QStringLiteral("–")));
        winRow->addWidget(to);
        winRow->addStretch(1);
        root->addLayout(winRow);
        auto *winNote = new QLabel(TR("Például 1:00 – 6:00 éjszaka, vagy 22:00 – 6:00 (éjfélen átnyúlik). Az ablakon kívül a "
                                      "folyamatban lévő elemzés is leáll, és a következő ablakban folytatódik."));
        winNote->setObjectName("small");
        winNote->setWordWrap(true);
        root->addWidget(winNote);

        auto *capIntro = new QLabel(TR("INTRÓ FELISMERÉSE"));
        capIntro->setObjectName("caption");
        root->addWidget(capIntro);
        auto *introOn = new QCheckBox(TR("Automatikus intró-felismerés a jelöletlen zenéknél"));
        introOn->setObjectName("analysisIntro");
        introOn->setChecked(cur.intro);
        root->addWidget(introOn);
        auto *introApply = new QCheckBox(TR("A biztos találatot rögtön be is írja (különben csak javaslat)"));
        introApply->setObjectName("analysisIntroApply");
        introApply->setChecked(cur.introApply);
        introApply->setEnabled(cur.intro);
        auto *applyRowIntro = new QHBoxLayout;
        applyRowIntro->addSpacing(24);
        applyRowIntro->addWidget(introApply);
        applyRowIntro->addStretch(1);
        root->addLayout(applyRowIntro);
        connect(introOn, &QCheckBox::toggled, introApply, &QWidget::setEnabled);
        auto *introNote = new QLabel(TR("A háttérelemzés egy énekfelismerő modellel megkeresi, hol kezdődik a tartós ének. A gépen fut, "
                                        "internet nem kell hozzá. Alapból csak javaslat, amit az elemszerkesztőben vagy a hangtárban "
                                        "(Szűrő → Intró-javaslattal) lehet elfogadni; a bizonytalant kérdőjel jelzi. Hangszeres számhoz nem "
                                        "ad jelölőt, a suttogást nem mindig veszi észre. A kézzel megjelölt intrót soha nem írja felül."));
        introNote->setObjectName("small");
        introNote->setWordWrap(true);
        root->addWidget(introNote);
        auto *introRow = new QHBoxLayout;
        auto *introCheck = new QPushButton(TR("Felismerés ellenőrzése…"));
        introCheck->setObjectName("introCheckOpen");
        introCheck->setToolTip(TR("A kézzel megjelölt intrókhoz méri a felismerést; a hangtárban semmit nem változtat"));
        auto *introRedo = new QPushButton(TR("Régi automatikus jelölők újraszámolása…"));
        introRedo->setObjectName("introRedo");
        introRedo->setToolTip(TR("A korábbi változatok automatikusan beírt intróit az új felismeréssel cseréli"));
        introRow->addWidget(introCheck);
        introRow->addWidget(introRedo);
        introRow->addStretch(1);
        root->addLayout(introRow);
        connect(introCheck, &QPushButton::clicked, this, [this, an] {
            IntroCheckDialog d(main_->database(), an, this);
            d.exec();
        });
        connect(introRedo, &QPushButton::clicked, this, [this, an] {
            const int n = main_->database()->oldAutoIntroCount();
            if (!n) {
                QMessageBox::information(this, TR("Intró-felismerés"), TR("A hangtárban nincs régi módszerrel beírt intró."));
                return;
            }
            if (!an->config().intro || !an->config().enabled) {
                QMessageBox::information(this, TR("Intró-felismerés"), TR("Előbb kapcsold be a háttérelemzést és az automatikus intró-felismerést, majd nyomd meg az Alkalmazás gombot."));
                return;
            }
            if (QMessageBox::question(this, TR("Intró-felismerés"),
                                      TR("%1 intró egyezik a régi automatikus értékkel. A háttérelemzés ezeket újraszámolja: biztos találatnál az új "
                                         "érték kerül a helyére, bizonytalannál az intró üres lesz, és csak javaslat marad. A kézzel állított intrókhoz "
                                         "nem nyúl, de azokat is újraszámolja, amelyeket régi javaslatból fogadtál el. Mehet?").arg(n))
                != QMessageBox::Yes)
                return;
            main_->database()->redoOldAutoIntros();
            an->configure(an->config());
        });

        auto *cap2 = new QLabel(TR("HANGNEM JELÖLÉSE"));
        cap2->setObjectName("caption");
        root->addWidget(cap2);
        auto *notation = new QComboBox;
        notation->setObjectName("keyNotation");
        notation->addItem(TR("Camelot (8A, 5B …)"), true);
        notation->addItem(TR("Hagyományos (Am, C# …)"), false);
        notation->setCurrentIndex(cur.camelot ? 0 : 1);
        auto *notRow = new QHBoxLayout;
        notRow->addWidget(notation);
        notRow->addStretch(1);
        root->addLayout(notRow);
        auto *notNote = new QLabel(TR("A Camelot-kerékben a szomszédos számok (8A → 7A, 9A) és az azonos szám másik betűje "
                                      "(8A → 8B) illik egymáshoz. Az ütemező hangnem-szabálya (Ütemező → Szabályok) ezt használja."));
        notNote->setObjectName("small");
        notNote->setWordWrap(true);
        root->addWidget(notNote);

        auto *status = new QLabel;
        status->setObjectName("analysisStatus");
        status->setWordWrap(true);
        root->addWidget(status);
        auto *applyRow = new QHBoxLayout;
        auto *apply = new QPushButton(TR("Alkalmazás"));
        apply->setObjectName("analysisApply");
        auto *again = new QPushButton(TR("Újrapróbálás"));
        again->setToolTip(TR("A korábban sikertelen (üresen maradt) tempót és hangnemet újra megpróbálja"));
        applyRow->addWidget(apply);
        applyRow->addWidget(again);
        applyRow->addStretch(1);
        root->addLayout(applyRow);
        root->addStretch(1);
        auto show = [status, an] { status->setText(TR("Állapot: %1").arg(an->status())); };
        connect(an, &LibraryAnalyzer::statusChanged, status, show);
        connect(apply, &QPushButton::clicked, this, [=, this] {
            LibraryAnalyzer::Config c;
            c.enabled = on->isChecked();
            c.useWindow = useWin->isChecked();
            c.fromHour = from->value();
            c.toHour = to->value();
            c.camelot = notation->currentData().toBool();
            c.intro = introOn->isChecked();
            c.introApply = introApply->isChecked();
            const bool notationChanged = c.camelot != an->config().camelot;
            LibraryAnalyzer::saveConfig(c);
            an->configure(c);
            if (notationChanged) main_->database()->notifyItemsChanged();
            show();
        });
        connect(again, &QPushButton::clicked, an, [an, show] {
            an->restart();
            show();
        });
        show();
    }

    root = newPage(TR("Előadói adatok"));
    if (ArtistInfoService *info = main_->artistInfo()) {
        // TheAudioDB: életrajz, fotó, ország, műfaj, stílus, hangulat a lejátszóban.
        auto cap = [&](const QString &t) {
            auto *c = new QLabel(t);
            c->setObjectName("caption");
            root->addWidget(c);
        };
        auto small = [&](const QString &t) {
            auto *l = new QLabel(t);
            l->setObjectName("small");
            l->setWordWrap(true);
            l->setOpenExternalLinks(true);
            root->addWidget(l);
            return l;
        };
        cap(TR("ELŐADÓI ADATOK"));
        small(TR("A lejátszóban az előadó fotója, országa, évei, műfaja (és ha van, stílusa, hangulata) látszik, az "
                 "„Életrajz” gombra pedig az életrajza, a program nyelvén, ha van, különben angolul. A számok albuma és éve "
                 "is kitöltődik. Az adatok az adatbázisba kerülnek; a meglévő adatot nem írják felül (az éneket, az albumot "
                 "és az évet csak ott töltik ki, ahol még üres). Amelyik forrás ki van kapcsolva, annak a program egyetlen "
                 "kérést sem küld."));
        const ArtistInfoService::Settings cur = info->settings();
        auto *modeForm = new QFormLayout;
        auto *mode = new QComboBox;
        mode->setObjectName("adbMode");
        mode->addItem(TR("Automatikusan, a háttérben (az egész hangtár)"), ArtistInfoService::Auto);
        mode->addItem(TR("Amikor egy elem a lejátszóba kerül"), ArtistInfoService::OnLoad);
        mode->addItem(TR("Csak kézzel (hangtár: jobb klikk → Előadói adatok lekérése)"), ArtistInfoService::Manual);
        mode->setCurrentIndex(std::max(0, mode->findData(cur.mode)));
        modeForm->addRow(TR("Keresés módja"), mode);
        root->addLayout(modeForm);
        cap(TR("MUSICBRAINZ (INGYENES, KULCS NÉLKÜL)"));
        auto *mb = new QCheckBox(TR("Előadói adatok és a számok albuma, éve a MusicBrainzből"));
        mb->setObjectName("mbEnabled");
        mb->setChecked(cur.mbEnabled);
        root->addWidget(mb);
        auto *wiki = new QCheckBox(TR("Életrajz és fotó a Wikipédiából (a MusicBrainz hivatkozása alapján)"));
        wiki->setObjectName("wikiEnabled");
        wiki->setChecked(cur.wikiEnabled);
        root->addWidget(wiki);
        small(TR("A MusicBrainz kulcs nélkül használható, másodpercenként legfeljebb egy lekéréssel (ezt a program betartja). "
                 "A MusicBrainz adatai szabadon felhasználhatók; a szolgáltatás nem kereskedelmi célra ingyenes. A Wikipédia "
                 "szövegei a CC BY-SA licenc alatt állnak."));
        cap(TR("DISCOGS"));
        auto *dgRow = new QHBoxLayout;
        auto *dgState = new QLabel;
        auto *dgKey = new QPushButton(TR("Discogs-kulcs…"));
        dgKey->setObjectName("discogsKey");
        dgRow->addWidget(dgState);
        dgRow->addWidget(dgKey);
        dgRow->addStretch(1);
        root->addLayout(dgRow);
        auto dgShow = [dgState] { dgState->setText(SongSearch::token().isEmpty() ? TR("Nincs kulcs megadva.") : TR("A kulcs meg van adva.")); };
        dgShow();
        connect(dgKey, &QPushButton::clicked, this, [this, dgShow] {
            if (SongSearchDialog::editDiscogsToken(this)) dgShow();
        });
        small(TR("Az elemszerkesztő „Adatok keresése…” ablaka használja, csak kézi keresésre. A Discogsból a program csak a szabadon felhasználható "
                 "adatokat veszi át: cím, előadó, album, év, kiadó. Képet, műfajt és piactéri adatot nem."));
        cap(TR("THEAUDIODB"));
        auto *on = new QCheckBox(TR("Előadói adatok a TheAudioDB-ből"));
        on->setObjectName("adbEnabled");
        on->setChecked(cur.enabled);
        root->addWidget(on);
        auto *form = new QFormLayout;
        auto *key = new QLineEdit(cur.key);
        key->setObjectName("adbKey");
        key->setPlaceholderText(QStringLiteral("123"));
        auto *freeKey = new QToolButton;
        freeKey->setText(TR("Ingyenes kulcs"));
        freeKey->setToolTip(TR("Vissza az ingyenes „123” kulcsra"));
        auto *keyRow = new QHBoxLayout;
        keyRow->addWidget(key, 1);
        keyRow->addWidget(freeKey);
        form->addRow(TR("TheAudioDB API-kulcs"), keyRow);
        root->addLayout(form);
        small(TR("Az ingyenes kulcs (123) jelenleg csak mintaadatot ad (bármire ugyanazt az előadót); a nem egyező választ a "
                 "program eldobja, így valódi adathoz saját (Premium) kulcs kell. Azzal percenként legfeljebb 100 lekérés "
                 "mehet, és a számok albuma és éve is kitöltődik. Kulcs: "
                 "<a href=\"https://www.theaudiodb.com/free_music_api\">theaudiodb.com</a>. A felhasználási feltételeket "
                 "kereskedelmi rádióban érdemes elolvasni."));
        auto *state = small(QString());
        state->setObjectName("adbState");
        auto *clear = new QPushButton(TR("Letöltött adatok törlése"));
        clear->setToolTip(TR("A lekért előadói adatok és fotók törlése; bekapcsolva a program újra lekéri őket."));
        auto *row = new QHBoxLayout;
        row->addWidget(clear);
        row->addStretch(1);
        root->addLayout(row);
        root->addStretch(1);
        auto refresh = [state, info] {
            state->setText(TR("MusicBrainz: %1").arg(info->mbStatusText()) + QStringLiteral("\n") + TR("TheAudioDB: %1").arg(info->statusText()));
        };
        refresh();
        connect(info, &ArtistInfoService::statusChanged, state, refresh);
        auto apply = [=, this] {
            ArtistInfoService::Settings ns;
            ns.enabled = on->isChecked();
            ns.key = key->text().trimmed().isEmpty() ? QStringLiteral("123") : key->text().trimmed();
            ns.mode = mode->currentData().toInt();
            ns.mbEnabled = mb->isChecked();
            ns.wikiEnabled = wiki->isChecked();
            wiki->setEnabled(ns.mbEnabled);
            const ArtistInfoService::Settings old = info->settings();
            if (ns.enabled == old.enabled && ns.key == old.key && ns.mode == old.mode && ns.mbEnabled == old.mbEnabled
                && ns.wikiEnabled == old.wikiEnabled)
                return;
            info->setSettings(ns);
            main_->refreshPlayersArtistInfo();
        };
        connect(on, &QCheckBox::toggled, this, apply);
        connect(mb, &QCheckBox::toggled, this, apply);
        connect(wiki, &QCheckBox::toggled, this, apply);
        wiki->setEnabled(cur.mbEnabled);
        connect(key, &QLineEdit::editingFinished, this, apply);
        connect(mode, &QComboBox::activated, this, apply);
        connect(freeKey, &QToolButton::clicked, this, [key, apply] {
            key->setText(QStringLiteral("123"));
            apply();
        });
        connect(clear, &QPushButton::clicked, this, [this, info] {
            if (QMessageBox::question(this, TR("Előadói adatok"), TR("Törlöd a lekért előadói adatokat és fotókat?"),
                                      QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                return;
            info->clearCache();
            main_->refreshPlayersArtistInfo();
        });
    }

    addStoragePage(newPage(TR("Tárhely és mappák")));

    root = newPage(TR("Adatbázis"));
    {
        // Az adatbázis (hangtár, playlistek, ütemező, mixek, beállítások) exportálása és importálása.
        auto *cap = new QLabel(TR("ADATBÁZIS"));
        cap->setObjectName("caption");
        root->addWidget(cap);
        auto *about = new QLabel(TR("Az Éter mindent egy SQLite adatbázisban tárol: a hangtárat (a fájlok hivatkozásait és "
                                    "adatait), a kategóriákat, a playlisteket, az ütemezőt, a mentett mixeket, a cartwallt és a "
                                    "beállításokat. A hangfájlok nincsenek benne. Az exporttal ebből készíthetsz mentést, vagy "
                                    "átviheted egy másik gépre; az importtal visszatöltheted."));
        about->setObjectName("small");
        about->setWordWrap(true);
        root->addWidget(about);
        auto *summary = new QLabel(main_->databaseSummary());
        summary->setTextInteractionFlags(Qt::TextSelectableByMouse);
        summary->setWordWrap(true);
        root->addWidget(summary);
        auto *row = new QHBoxLayout;
        auto *exportBtn = new QPushButton(TR("Exportálás…"));
        exportBtn->setObjectName("dbExport");
        exportBtn->setToolTip(TR("Az adatbázis másolatát menti egy fájlba. Adás közben is használható."));
        auto *importBtn = new QPushButton(TR("Importálás…"));
        importBtn->setObjectName("dbImport");
        importBtn->setToolTip(TR("Egy exportált adatbázisra cseréli a mostanit (előtte biztonsági mentés készül), majd újraindul."));
        auto *openBtn = new QPushButton(TR("Mappa megnyitása"));
        row->addWidget(exportBtn);
        row->addWidget(importBtn);
        row->addWidget(openBtn);
        row->addStretch(1);
        root->addLayout(row);
        auto *notes = new QLabel(TR("Importálás: a program ellenőrzi, hogy a fájl az Éter ép adatbázisa-e, a mostaniról biztonsági "
                                    "mentést készít a „biztonsagi-mentesek” mappába, majd újraindul az importált adatbázissal. "
                                    "Régebbi verzióból származó adatbázist magától frissít; újabb verzióét nem fogadja el. "
                                    "Importálni csak akkor lehet, ha semmi sem szól.\n"
                                    "Ha a hangfájlok a másik gépen máshol vannak, a Hiányzó fájlok ellenőrzésével köthetők újra össze."));
        notes->setObjectName("small");
        notes->setWordWrap(true);
        root->addWidget(notes);
        root->addStretch(1);
        connect(exportBtn, &QPushButton::clicked, this, [this, summary] {
            main_->exportDatabase(this);
            summary->setText(main_->databaseSummary());
        });
        connect(importBtn, &QPushButton::clicked, this, [this] { main_->importDatabase(this); });
        openBtn->setEnabled(!main_->database()->isServer());
        connect(openBtn, &QPushButton::clicked, this, [this] {
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(main_->database()->path()).absolutePath()));
        });
    }

    root = newPage(TR("SQL szerver"));
    {
        // Külső MySQL / MariaDB szerver: fő tároló, helyi tartalékkal (db/ServerSync.h).
        auto cap = [&](const QString &t) {
            auto *c = new QLabel(t);
            c->setObjectName("caption");
            root->addWidget(c);
            return c;
        };
        auto small = [&](const QString &t) {
            auto *l = new QLabel(t);
            l->setObjectName("small");
            l->setWordWrap(true);
            root->addWidget(l);
            return l;
        };
        // Működési mód: helyi SQLite (alapértelmezett) vagy külső szerver mint egyetlen adatbázis.
        cap(TR("MŰKÖDÉSI MÓD"));
        auto *modeLocal = new QRadioButton(TR("Helyi adatbázis (SQLite) – egyszerű, hálózat nélkül is megy"));
        modeLocal->setObjectName("dbModeLocal");
        auto *modeServer = new QRadioButton(TR("Külső szerver (MariaDB / MySQL) az egyetlen adatbázis – a helyi fájlt az Éter nem használja"));
        modeServer->setObjectName("dbModeServer");
        const bool serverNow = main_->database()->isServer();
        const bool serverWanted = dbmode::serverSelected();
        modeServer->setChecked(serverWanted);
        modeLocal->setChecked(!serverWanted);
        root->addWidget(modeLocal);
        root->addWidget(modeServer);
        auto *modeNote = small(QString());
        modeNote->setObjectName("dbModeNote");
        small(TR("Külső szerver módban a kapcsolat kiesése az adást is érinti: az adásbiztonság a szerver üzemeltetőjének feladata. "
                 "A táblák előtag nélkül jönnek létre (items, categories, …), így külső eszközök (például saját szkriptek) közvetlenül "
                 "olvashatják és írhatják őket; a hangtárban és az ütemezésben végzett változásokat az Éter néhány másodpercen belül átveszi. "
                 "Egyszerre egy gép írhat az adatbázisba; a többi csak olvas, és bármikor átveheti az írást. Ha a szerver kiesik, az adás a "
                 "betöltött playlistből megy tovább, az adásnapló pedig a kapcsolat visszatértével kerül fel."));
        cap(TR("KÜLSŐ SQL SZERVER (MYSQL / MARIADB)"));
        auto *mirrorText = small(TR("A szerver a fő tároló: a hangtár, az ütemező, a playlistek, a mixek, a beállítások és az adásnapló minden "
                 "változása néhány másodpercen belül felkerül rá. Ezen a gépen helyi tartalék is marad, így ha a szerver vagy "
                 "a hálózat kiesik, az adás zavartalanul megy tovább, a változások pedig a kapcsolat visszatértével kerülnek "
                 "fel. Egyszerre egy gép ír a szerverre; induláskor az Éter letölti, ha egy másik gép újabb adatot hagyott ott. "
                 "A hangfájlok nem kerülnek fel: a hangtár az elérési útjukat tárolja."));
        const sqlsrv::Config cfg = sqlsrv::Config::load();
        auto *form = new QFormLayout;
        auto *host = new QLineEdit(cfg.host);
        host->setObjectName("sqlHost");
        host->setPlaceholderText(TR("például db.example.com vagy 192.168.1.10"));
        auto *port = new QSpinBox;
        port->setObjectName("sqlPort");
        port->setRange(1, 65535);
        port->setValue(cfg.port);
        port->setMaximumWidth(120);
        auto *user = new QLineEdit(cfg.user);
        user->setObjectName("sqlUser");
        auto *pass = new QLineEdit(cfg.password);
        pass->setObjectName("sqlPassword");
        pass->setEchoMode(QLineEdit::Password);
        auto *dbName = new QLineEdit(cfg.database);
        dbName->setObjectName("sqlDatabase");
        form->addRow(TR("Kiszolgáló (cím)"), host);
        form->addRow(TR("Port"), port);
        form->addRow(TR("Felhasználó"), user);
        form->addRow(TR("Jelszó"), pass);
        form->addRow(TR("Adatbázis neve"), dbName);
        root->addLayout(form);
        auto *noVerify = new QCheckBox(TR("A szerver tanúsítványát nem ellenőrzi (helyi hálózat, saját aláírású tanúsítvány)"));
        noVerify->setObjectName("sqlNoVerify");
        noVerify->setChecked(!cfg.verifyCert);
        noVerify->setToolTip(TR("A MariaDB-ügyfélkönyvtár alapból ellenőrzi a szerver TLS-tanúsítványát, ezért egy másik gépen "
                                "futó, saját aláírású tanúsítványú (vagy TLS nélküli) szerverhez nem kapcsolódik. Bekapcsolva a "
                                "kapcsolat titkosított marad (ha a szerver tudja), csak a tanúsítványt nem ellenőrzi: megbízható "
                                "helyi hálózaton ajánlott, interneten át nem."));
        root->addWidget(noVerify);
        auto *pullBox = new QCheckBox(TR("A szerveren külső eszközökkel végzett változásokat átveszi (hangtár, ütemezés)"));
        pullBox->setObjectName("sqlPull");
        pullBox->setChecked(cfg.pull);
        pullBox->setToolTip(TR("Más programok (például saját eszközök) írhatják a szerver „eter_” tábláit; az Éter néhány másodpercenként "
                               "átveszi a változásokat, a törlésekkel együtt. Ütközésnél a szerveren lévő adat az irányadó. A "
                               "lejátszási lista, a napló és a beállítások nem írhatók kívülről."));
        root->addWidget(pullBox);
        auto current = [=] {
            sqlsrv::Config c = sqlsrv::Config::load();
            c.host = host->text().trimmed();
            c.port = port->value();
            c.user = user->text();
            c.password = pass->text();
            c.database = dbName->text().trimmed();
            c.verifyCert = !noVerify->isChecked();
            c.pull = pullBox->isChecked();
            return c;
        };
        auto *testRow = new QHBoxLayout;
        auto *test = new QPushButton(TR("Kapcsolat tesztelése"));
        test->setObjectName("sqlTest");
        testRow->addWidget(test);
        testRow->addStretch(1);
        root->addLayout(testRow);
        auto *result = small(QString());
        result->setObjectName("sqlTestResult");
        result->setTextInteractionFlags(Qt::TextSelectableByMouse);

        auto *migCap = cap(TR("KÖLTÖZÉS A HELYI ÉS A SZERVER-ADATBÁZIS KÖZÖTT"));
        auto *migText = small(TR("A másolás a helyi SQLite fájlt nem módosítja. A cél adatbázis teljes tartalma lecserélődik."));
        auto *migRow = new QHBoxLayout;
        auto *migUp = new QPushButton(TR("Helyi adatbázis feltöltése a szerverre…"));
        migUp->setObjectName("dbMigUp");
        auto *migDown = new QPushButton(TR("Szerver letöltése helyi adatbázisba…"));
        migDown->setObjectName("dbMigDown");
        migRow->addWidget(migUp);
        migRow->addWidget(migDown);
        migRow->addStretch(1);
        auto *bkRow = new QHBoxLayout;
        auto *bkDays = new QSpinBox;
        bkDays->setObjectName("dbBackupDays");
        bkDays->setRange(0, 365);
        bkDays->setValue(QSettings().value(QStringLiteral("db/serverBackupDays"), 7).toInt());
        bkDays->setSpecialValueText(TR("kikapcsolva"));
        bkDays->setSuffix(TR(" nap"));
        bkDays->setToolTip(TR("Szerver módban az író gép naponta helyi SQLite fájlba menti a szerver tartalmát (a „biztonsagi-mentesek” mappába); "
                              "ennyi napi mentés marad meg."));
        connect(bkDays, &QSpinBox::valueChanged, this, [](int v) { QSettings().setValue(QStringLiteral("db/serverBackupDays"), v); });
        auto *bkNow = new QPushButton(TR("Mentés most"));
        bkNow->setObjectName("dbBackupNow");
        bkNow->setEnabled(main_->database()->isServer());
        connect(bkNow, &QPushButton::clicked, this, [this] { main_->serverBackupNow(true); });
        bkRow->addWidget(new QLabel(TR("A szerver napi mentése:")));
        bkRow->addWidget(bkDays);
        bkRow->addWidget(bkNow);
        bkRow->addStretch(1);
        root->addLayout(migRow);
        root->addLayout(bkRow);
        auto *dataCap = cap(TR("ADATOK"));
        auto *state = small(QString());
        state->setObjectName("sqlState");
        auto *actRow = new QHBoxLayout;
        auto *up = new QPushButton(TR("Feltöltés a szerverre (migrálás)"));
        up->setObjectName("sqlUpload");
        up->setToolTip(TR("Ennek a gépnek a teljes adatbázisa felkerül a szerverre (ami ott volt, lecserélődik), és ettől kezdve "
                          "a szerver a fő tároló."));
        auto *down = new QPushButton(TR("Letöltés a szerverről"));
        down->setObjectName("sqlDownload");
        down->setToolTip(TR("A szerveren lévő adatbázis kerül ide a helyi helyére (előtte biztonsági mentés készül); a program "
                            "újraindul, és ettől kezdve a szerverrel dolgozik."));
        auto *off = new QPushButton(TR("Kapcsolat bontása"));
        off->setObjectName("sqlDisconnect");
        off->setToolTip(TR("Az Éter ezután csak a helyi adatbázissal dolgozik; a szerveren lévő adat megmarad."));
        actRow->addWidget(up);
        actRow->addWidget(down);
        actRow->addWidget(off);
        auto *refreshNow = new QPushButton(TR("Frissítés most"));
        refreshNow->setObjectName("sqlRefreshNow");
        refreshNow->setToolTip(TR("Azonnal ellenőrzi, történt-e külső változás a szerveren (a törlésekkel együtt)."));
        connect(refreshNow, &QPushButton::clicked, this, [sync = main_->serverSync()] { if (sync) sync->requestRefresh(); });
        actRow->addWidget(refreshNow);
        actRow->addStretch(1);
        root->addLayout(actRow);
        small(TR("A jelszót a program ezen a gépen, a felhasználó beállításai között tárolja. A felhasználónak a megadott "
                 "adatbázisban táblát létrehozni, módosítani, írni és olvasni kell tudnia. Az Éter táblái „eter_” előtaggal "
                 "jönnek létre."));
        root->addStretch(1);

        ServerSync *sync = main_->serverSync();
        auto refresh = [=] {
            const sqlsrv::Config c = sqlsrv::Config::load();
            const QString st = !c.enabled ? TR("Kikapcsolva: az Éter csak a helyi adatbázissal dolgozik.")
                               : sync      ? TR("Bekapcsolva · %1").arg(sync->statusText())
                                           : TR("Bekapcsolva");
            state->setText(st);
            off->setEnabled(c.enabled);
        };
        refresh();
        if (sync) connect(sync, &ServerSync::statusChanged, state, refresh);
        // A mezők mentése (a kapcsolódás adatai); bekapcsolt szinkronnál a háttérszál újrakapcsolódik.
        auto saveFields = [=] {
            const sqlsrv::Config c = current();
            const sqlsrv::Config old = sqlsrv::Config::load();
            if (c.host == old.host && c.port == old.port && c.user == old.user && c.password == old.password && c.database == old.database
                && c.verifyCert == old.verifyCert && c.pull == old.pull)
                return;
            c.save();
            if (c.enabled && sync) {
                sync->stop();
                sync->start();
            }
        };
        for (QLineEdit *e : {host, user, pass, dbName}) connect(e, &QLineEdit::editingFinished, this, saveFields);
        connect(port, &QSpinBox::editingFinished, this, saveFields);
        connect(noVerify, &QCheckBox::toggled, this, saveFields);
        connect(pullBox, &QCheckBox::toggled, this, saveFields);

        auto describe = [](const sqlsrv::ServerInfo &i) {
            if (!i.ok) return TR("Nem sikerült kapcsolódni: %1").arg(i.error);
            QString t = TR("Kapcsolódva: %1.").arg(i.version);
            if (!i.hasData) return t + QLatin1Char(' ') + TR("A szerveren még nincs Éter-adat.");
            const QDateTime hb = eter::local(i.heartbeat);
            return t + QLatin1Char(' ') + TR("Éter-adat a szerveren: %1 elem a hangtárban; utoljára a(z) „%2” gép írta (%3).")
                                             .arg(i.items).arg(i.writerName, i18n::locale().toString(hb, QLocale::ShortFormat));
        };
        connect(test, &QPushButton::clicked, this, [=] {
            saveFields();
            const sqlsrv::Config c = current();
            if (!c.complete()) {
                result->setText(TR("Add meg a kiszolgálót, a felhasználót és az adatbázis nevét."));
                return;
            }
            QApplication::setOverrideCursor(Qt::WaitCursor);
            const sqlsrv::ServerInfo i = sqlsrv::probe(c);
            QApplication::restoreOverrideCursor();
            result->setText(describe(i));
            result->setStyleSheet(i.ok ? QStringLiteral("color: #45d483;") : QStringLiteral("color: #ff8f85;"));
        });
        auto progressRun = [this](const QString &title, const std::function<bool(const sqlsrv::Progress &)> &job) {
            QProgressDialog dlg(title, TR("Mégse"), 0, 100, this);
            dlg.setWindowModality(Qt::WindowModal);
            dlg.setMinimumDuration(0);
            dlg.setValue(0);
            return job([&dlg](int pct, const QString &what) {
                dlg.setValue(pct);
                if (!what.isEmpty()) dlg.setLabelText(TR("%1 (%2)").arg(dlg.windowTitle(), what));
                QApplication::processEvents();
                return !dlg.wasCanceled();
            });
        };
        // Működési mód: a mirror-vezérlők csak helyi módban láthatók; a váltás újraindításkor lép életbe.
        auto applyModeUi = [=] {
            const bool srv = modeServer->isChecked();
            for (QWidget *w : {static_cast<QWidget *>(pullBox), static_cast<QWidget *>(up), static_cast<QWidget *>(down),
                               static_cast<QWidget *>(off), static_cast<QWidget *>(refreshNow), static_cast<QWidget *>(state),
                               static_cast<QWidget *>(dataCap), static_cast<QWidget *>(mirrorText)})
                w->setVisible(!srv);
            migUp->setEnabled(!serverNow || main_->serverWriter());
            migUp->setText(serverNow ? TR("Visszaállítás mentésből a szerverre…") : TR("Helyi adatbázis feltöltése a szerverre…"));
            migDown->setEnabled(true);
            migDown->setText(serverNow ? TR("Szerver mentése helyi fájlba…") : TR("Szerver letöltése helyi adatbázisba…"));
            if (srv == serverNow)
                modeNote->setText(QString());
            else
                modeNote->setText(srv ? TR("A váltás az Éter újraindításakor lép életbe: ezután a szerver az egyetlen adatbázis. Ha a szerver még üres, "
                                           "az Éter létrehozza rajta a táblákat; a mostani adatokat a lenti gombbal költöztetheted át.")
                                      : TR("A váltás az Éter újraindításakor lép életbe: ezután a helyi SQLite adatbázis lesz használatban."));
        };
        connect(modeServer, &QRadioButton::toggled, this, [=](bool on) {
            dbmode::setServerSelected(on);
            if (on) saveFields();
            applyModeUi();
        });
        applyModeUi();
        connect(migUp, &QPushButton::clicked, this, [=, this] {
            saveFields();
            const sqlsrv::Config c = current();
            if (!c.complete()) {
                result->setText(TR("Add meg a kiszolgálót, a felhasználót és az adatbázis nevét."));
                return;
            }
            QApplication::setOverrideCursor(Qt::WaitCursor);
            const sqlsrv::ServerInfo i = sqlsrv::probe(c);
            QApplication::restoreOverrideCursor();
            if (!i.ok) {
                result->setText(describe(i));
                return;
            }
            QString path = main_->database()->path();
            if (serverNow) {
                // Szerver módban: visszaállítás egy mentésből (napi mentés vagy export); a szerver tartalma lecserélődik.
                if (main_->anythingPlaying()) {
                    QMessageBox::warning(this, TR("Visszaállítás mentésből"), TR("Most szól valami. A visszaállítás után a program újraindul, ezért előbb állítsd le az adást."));
                    return;
                }
                path = QFileDialog::getOpenFileName(this, TR("Visszaállítás mentésből"),
                                                    paths::dir(paths::DbBackups),
                                                    TR("SQLite (*.sqlite)"));
                if (path.isEmpty()) return;
                if (!qEnvironmentVariableIsSet("ETER_SQL_AUTOCONFIRM")
                    && QMessageBox::question(this, TR("Visszaállítás mentésből"),
                                          TR("A szerver teljes tartalma lecserélődik erre a mentésre:\n%1\n\nA program ezután újraindul. Folytatod?")
                                              .arg(QDir::toNativeSeparators(path)),
                                          QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                    return;
            } else if (!qEnvironmentVariableIsSet("ETER_SQL_AUTOCONFIRM")
                && QMessageBox::question(this, TR("Feltöltés a szerverre"),
                                      TR("A helyi adatbázis felkerül a szerverre; ami ott Éter-adat van, lecserélődik. A helyi fájl érintetlen marad, "
                                         "az Éter pedig újraindul, és ezután a szerverrel dolgozik.\n\nFolytatod?"),
                                      QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                return;
            QString err;
            const bool ok = progressRun(TR("Feltöltés a szerverre"), [&](const sqlsrv::Progress &p) { return dbmig::toServer(path, c, p, &err); });
            if (!ok) {
                QMessageBox::warning(this, TR("Feltöltés a szerverre"), TR("A feltöltés nem sikerült:\n%1").arg(err));
                return;
            }
            c.save();
            dbmode::setServerSelected(true);
            if (qEnvironmentVariableIsSet("ETER_SQL_NORELAUNCH")) {
                result->setText(TR("Feltöltve; újraindításkor lép életbe."));
                return;
            }
            QTimer::singleShot(300, main_, [m = main_] { m->relaunch(QCoreApplication::arguments().mid(1)); });
        });
        connect(migDown, &QPushButton::clicked, this, [=, this] {
            saveFields();
            const sqlsrv::Config c = current();
            if (!c.complete()) {
                result->setText(TR("Add meg a kiszolgálót, a felhasználót és az adatbázis nevét."));
                return;
            }
            QString err;
            if (serverNow) {
                const QString target = QFileDialog::getSaveFileName(this, TR("Szerver mentése helyi fájlba"),
                                                                    QDir::home().filePath(QStringLiteral("eter-szerver.sqlite")), TR("SQLite (*.sqlite)"));
                if (target.isEmpty()) return;
                const bool ok = progressRun(TR("Letöltés a szerverről"), [&](const sqlsrv::Progress &p) { return dbmig::fromServer(c, target, p, &err); });
                if (!ok) QMessageBox::warning(this, TR("Letöltés a szerverről"), TR("A letöltés nem sikerült:\n%1").arg(err));
                else result->setText(TR("Elmentve: %1").arg(QDir::toNativeSeparators(target)));
                return;
            }
            if (!qEnvironmentVariableIsSet("ETER_SQL_AUTOCONFIRM")
                && QMessageBox::question(this, TR("Letöltés a szerverről"),
                                      TR("A helyi adatbázis lecserélődik a szerveren lévőre. Előtte biztonsági mentés készül róla, az Éter pedig "
                                         "újraindul.\n\nFolytatod?"),
                                      QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                return;
            const QString tmp = main_->database()->path() + QStringLiteral(".sqlsrv");
            const bool ok = progressRun(TR("Letöltés a szerverről"), [&](const sqlsrv::Progress &p) { return dbmig::fromServer(c, tmp, p, &err); });
            if (!ok || !main_->stageDatabaseImport(tmp, &err)) {
                QFile::remove(tmp);
                QMessageBox::warning(this, TR("Letöltés a szerverről"), TR("A letöltés nem sikerült:\n%1").arg(err));
                return;
            }
            QFile::remove(tmp);
            dbmode::setServerSelected(false);
            if (qEnvironmentVariableIsSet("ETER_SQL_NORELAUNCH")) {
                result->setText(TR("Letöltve; újraindításkor lép életbe."));
                return;
            }
            QTimer::singleShot(300, main_, [m = main_] { m->relaunch(QCoreApplication::arguments().mid(1)); });
        });
        (void)migCap;
        (void)migText;
        connect(up, &QPushButton::clicked, this, [=, this] {
            saveFields();
            sqlsrv::Config c = current();
            if (!c.complete()) {
                result->setText(TR("Add meg a kiszolgálót, a felhasználót és az adatbázis nevét."));
                return;
            }
            QApplication::setOverrideCursor(Qt::WaitCursor);
            const sqlsrv::ServerInfo i = sqlsrv::probe(c);
            QApplication::restoreOverrideCursor();
            result->setText(describe(i));
            if (!i.ok) return;
            QString ask = TR("Ennek a gépnek a teljes adatbázisa felkerül a szerverre, és ettől kezdve a szerver a fő tároló.");
            if (i.hasData)
                ask += QStringLiteral("\n\n") + TR("A szerveren már van Éter-adat (%1 elem, utoljára a(z) „%2” gép írta). Ez lecserélődik.")
                                                     .arg(i.items).arg(i.writerName);
            if (!qEnvironmentVariableIsSet("ETER_SQL_AUTOCONFIRM")
                && QMessageBox::question(this, TR("Feltöltés a szerverre"), ask + QStringLiteral("\n\n") + TR("Folytatod?"),
                                      QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                return;
            if (sync) sync->stop();
            QString err;
            const QString path = main_->database()->path();
            const bool ok = progressRun(TR("Feltöltés a szerverre"), [&](const sqlsrv::Progress &p) { return sqlsrv::upload(c, path, p, &err); });
            if (!ok) {
                QMessageBox::warning(this, TR("Feltöltés a szerverre"), TR("A feltöltés nem sikerült:\n%1").arg(err));
                if (sync && sqlsrv::Config::load().enabled) sync->start();
                return;
            }
            c.enabled = true;
            c.save();
            if (sync) sync->start();
            result->setText(TR("Feltöltve. A szerver mostantól a fő tároló; ez a gép ír rá."));
            result->setStyleSheet(QStringLiteral("color: #45d483;"));
            refresh();
        });
        connect(down, &QPushButton::clicked, this, [=, this] {
            saveFields();
            sqlsrv::Config c = current();
            if (!c.complete()) {
                result->setText(TR("Add meg a kiszolgálót, a felhasználót és az adatbázis nevét."));
                return;
            }
            QApplication::setOverrideCursor(Qt::WaitCursor);
            const sqlsrv::ServerInfo i = sqlsrv::probe(c);
            QApplication::restoreOverrideCursor();
            result->setText(describe(i));
            if (!i.ok) return;
            if (!i.hasData) {
                QMessageBox::information(this, TR("Letöltés a szerverről"), TR("A szerveren még nincs Éter-adat. Előbb tölts fel egy adatbázist."));
                return;
            }
            if (!qEnvironmentVariableIsSet("ETER_SQL_AUTOCONFIRM")
                && QMessageBox::question(this, TR("Letöltés a szerverről"),
                                      TR("A helyi adatbázis lecserélődik a szerveren lévőre (%1 elem a hangtárban). Előtte biztonsági "
                                         "mentés készül róla. A program ezután újraindul.\n\nFolytatod?").arg(i.items),
                                      QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                return;
            if (sync) sync->stop();
            QString err;
            const QString path = main_->database()->path();
            const QString tmp = path + QStringLiteral(".sqlsrv");
            const bool ok = progressRun(TR("Letöltés a szerverről"), [&](const sqlsrv::Progress &p) { return sqlsrv::download(c, path, tmp, p, &err); });
            if (!ok || !main_->stageDatabaseImport(tmp, &err)) {
                QFile::remove(tmp);
                QMessageBox::warning(this, TR("Letöltés a szerverről"), TR("A letöltés nem sikerült:\n%1").arg(err));
                if (sync && sqlsrv::Config::load().enabled) sync->start();
                return;
            }
            QFile::remove(tmp);
            c.enabled = true;
            c.save();
            if (qEnvironmentVariableIsSet("ETER_SQL_NORELAUNCH")) {
                result->setText(TR("Letöltve; újraindításkor lép életbe."));
                return;
            }
            QTimer::singleShot(300, main_, [m = main_] { m->relaunch(QCoreApplication::arguments().mid(1)); });
        });
        connect(off, &QPushButton::clicked, this, [=, this] {
            if (!qEnvironmentVariableIsSet("ETER_SQL_AUTOCONFIRM")
                && QMessageBox::question(this, TR("Kapcsolat bontása"),
                                      TR("Az Éter ezután csak a helyi adatbázissal dolgozik; ami a szerveren van, megmarad. Folytatod?"),
                                      QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
                return;
            if (sync) sync->stop();
            sqlsrv::Config c = current();
            c.enabled = false;
            c.save();
            QSqlDatabase local = QSqlDatabase::database();
            sqlsrv::removeTriggers(local);
            refresh();
        });
    }

    root = newPage(TR("Hálózat"));
    // Távoli szerkesztés: egy másik gépen futó Éter (szerkesztő módban) szerkesztheti ennek a playlistjét.
    auto *remCaption = new QLabel(TR("TÁVOLI SZERKESZTÉS"));
    remCaption->setObjectName("caption");
    root->addWidget(remCaption);
    auto *remRow = new QHBoxLayout;
    remRow->setSpacing(8);
    QSettings st;
    auto *remOn = new QCheckBox(TR("Engedélyezve"));
    remOn->setChecked(st.value("remote/enabled", false).toBool());
    auto *remPort = new QSpinBox;
    remPort->setRange(1024, 65535);
    remPort->setValue(st.value("remote/port", remote::kDefaultPort).toInt());
    auto *remPass = new QLineEdit;
    remPass->setEchoMode(QLineEdit::Password);
    remPass->setPlaceholderText(st.value("remote/key").toByteArray().isEmpty() ? TR("új jelszó (legalább 6 karakter)")
                                                                               : TR("új jelszó (üresen: marad a régi)"));
    auto *remApply = new QPushButton(TR("Alkalmazás"));
    remRow->addWidget(remOn);
    remRow->addWidget(new QLabel(TR("Port")));
    remRow->addWidget(remPort);
    remRow->addWidget(new QLabel(TR("Jelszó")));
    remRow->addWidget(remPass, 1);
    remRow->addWidget(remApply);
    root->addLayout(remRow);
    remoteState_ = new QLabel;
    remoteState_->setObjectName("small");
    remoteState_->setWordWrap(true);
    remoteState_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    root->addWidget(remoteState_);
    connect(remApply, &QPushButton::clicked, this, [this, remOn, remPort, remPass] {
        QSettings s;
        const QString pass = remPass->text();
        if (remOn->isChecked() && pass.isEmpty() && remote::loadUsers().isEmpty()) {
            remoteState_->setText(TR("Adj meg jelszót: a szerkesztő ezzel csatlakozhat."));
            remPass->setFocus();
            return;
        }
        if (!pass.isEmpty() && pass.size() < 6) {
            remoteState_->setText(TR("A jelszó legalább 6 karakter legyen."));
            remPass->setFocus();
            return;
        }
        if (!pass.isEmpty()) {
            const QByteArray salt = remote::newSalt();
            s.setValue("remote/salt", salt.toBase64());
            s.setValue("remote/key", secrets::protectBytes(remote::deriveKey(salt, pass).toBase64()));
            remPass->clear();
            remPass->setPlaceholderText(TR("új jelszó (üresen: marad a régi)"));
        }
        s.setValue("remote/enabled", remOn->isChecked());
        s.setValue("remote/port", remPort->value());
        main_->configureRemote();
        remoteState_->setText(TR("Állapot: %1").arg(main_->remoteStatus()));
        if (refillUsers_) refillUsers_();                     // az új alap jelszó sora
    });
    remoteState_->setText(TR("Állapot: %1").arg(main_->remoteStatus())
                          + TR("\nA szerkesztő gépen: Fájl → Távoli szerkesztő, vagy az Éter indítása --editor kapcsolóval."));

    auto *finger = new QLabel(TR("A kapcsolat titkosított. Ennek a gépnek az ujjlenyomata: %1 – a szerkesztőben ugyanezt kell látni.").arg(remote::stationFingerprint()));
    finger->setObjectName("small");
    finger->setWordWrap(true);
    finger->setTextInteractionFlags(Qt::TextSelectableByMouse);
    root->addWidget(finger);

    // Felhasználók: saját jelszó és jogok; az első sor az alap jelszó (felhasználónév nélkül).
    root->addSpacing(6);
    auto *usersCap = new QLabel(TR("FELHASZNÁLÓK"));
    usersCap->setObjectName("caption");
    root->addWidget(usersCap);
    auto *usersNote = new QLabel(TR("A pipák azonnal érvényesek; aki éppen be van lépve, annál a következő belépéstől. A szerkesztők a nevükkel lépnek be, "
                                    "az első sor a fenti alap jelszó (felhasználónév nélkül)."));
    usersNote->setObjectName("small");
    usersNote->setWordWrap(true);
    root->addWidget(usersNote);
    const QStringList perms = remote::allPerms();
    auto *users = new QTableWidget(0, 1 + int(perms.size()));
    users->setObjectName("remoteUsers");
    const QHash<QString, QString> heads{{QStringLiteral("order"), TR("Sorrend")}, {QStringLiteral("delete"), TR("Törlés a playlistből")}, {QStringLiteral("insert"), TR("Beszúrás")},
                                        {QStringLiteral("mix"), TR("Mix")}, {QStringLiteral("upload"), TR("Feltöltés")}, {QStringLiteral("backup"), TR("Tartalék playout")},
                                        {QStringLiteral("library"), TR("Hangtár, Produkció")}, {QStringLiteral("schedule"), TR("Napló")},
                                        {QStringLiteral("ads"), TR("Reklám")}, {QStringLiteral("requests"), TR("Kérések")},
                                        {QStringLiteral("live"), TR("Élő vezérlés")}, {QStringLiteral("settings"), TR("Beállítások")}};
    QStringList headers{TR("Név")};
    for (const QString &p : perms) headers << heads.value(p, remote::permName(p));
    users->setHorizontalHeaderLabels(headers);
    for (int i = 0; i < perms.size(); ++i) users->horizontalHeaderItem(i + 1)->setToolTip(remote::permName(perms[i]));
    users->verticalHeader()->hide();
    users->setSelectionBehavior(QAbstractItemView::SelectRows);
    users->setSelectionMode(QAbstractItemView::SingleSelection);
    users->setEditTriggers(QAbstractItemView::NoEditTriggers);
    users->horizontalHeader()->setDefaultAlignment(Qt::Alignment(int(Qt::AlignCenter) | int(Qt::TextWordWrap)));
    users->horizontalHeader()->setMinimumHeight(54);
    // Minden jog fejléce olvasható marad; ha nem fér ki, vízszintesen görgethető.
    users->horizontalHeader()->setStyleSheet(QStringLiteral("QHeaderView::section { padding: 4px 5px; }"));
    users->horizontalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    users->horizontalHeader()->setMinimumSectionSize(46);
    users->ensurePolished();
    users->horizontalHeader()->ensurePolished();
    const QFontMetrics hm(users->horizontalHeader()->font());
    for (int i = 1; i < headers.size(); ++i) {
        int w = 34;
        for (const QString &word : headers[i].split(QRegularExpression(QStringLiteral("\\s+")))) w = std::max(w, hm.horizontalAdvance(word));
        users->setColumnWidth(i, w + 14);
    }
    users->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    users->setMinimumHeight(170);
    root->addWidget(users, 1);
    auto fillUsers = [users, perms] {
        const QSignalBlocker block(users);
        users->setRowCount(0);
        for (const remote::User &u : remote::loadUsers()) {
            const int r = users->rowCount();
            users->insertRow(r);
            auto *name = new QTableWidgetItem(u.name.isEmpty() ? TR("Alap jelszó") : u.name);
            name->setData(Qt::UserRole, u.name);
            users->setItem(r, 0, name);
            for (int i = 0; i < perms.size(); ++i) {
                // Valódi jelölőnégyzet középen: billentyűvel és képernyőolvasóval is kezelhető.
                auto *cell = new QWidget;
                auto *h = new QHBoxLayout(cell);
                h->setContentsMargins(0, 0, 0, 0);
                auto *box = new QCheckBox;
                box->setAccessibleName(QStringLiteral("%1: %2").arg(name->text(), remote::permName(perms[i])));
                box->setToolTip(remote::permName(perms[i]));
                box->setChecked(u.perms.contains(perms[i]));
                h->addWidget(box, 0, Qt::AlignCenter);
                users->setCellWidget(r, i + 1, cell);
                QObject::connect(box, &QCheckBox::toggled, users, [users, who = u.name, p = perms[i]](bool on) {
                    QVector<remote::User> all = remote::loadUsers();
                    for (remote::User &x : all)
                        if (x.name == who) {
                            x.perms.removeAll(p);
                            if (on) x.perms << p;
                        }
                    remote::saveUsers(all);
                    emit users->cellChanged(-1, -1);              // a playout átveszi
                });
            }
        }
    };
    connect(users, &QTableWidget::cellChanged, this, [this](int r, int) { if (r < 0) main_->configureRemote(); });
    fillUsers();
    refillUsers_ = fillUsers;
    auto *ub = new QHBoxLayout;
    auto *addUser = new QPushButton(TR("Új felhasználó…"));
    auto *editUser = new QPushButton(TR("Szerkesztés…"));
    auto *delUser = new QPushButton(TR("Törlés"));
    ub->addWidget(addUser);
    ub->addWidget(editUser);
    ub->addWidget(delUser);
    ub->addStretch(1);
    auto *changes = new QPushButton(TR("Távoli módosítások…"));
    changes->setToolTip(TR("Ki, mikor, mit módosított távolról"));
    connect(changes, &QPushButton::clicked, this, [this] { RemoteLogDialog(this).exec(); });
    ub->addWidget(changes);
    root->addLayout(ub);
    // Egy felhasználó szerkesztése (name üres: új).
    auto editOne = [this, fillUsers](const QString &name) {
        QVector<remote::User> all = remote::loadUsers();
        int index = -1;
        for (int i = 0; i < all.size(); ++i)
            if (!name.isEmpty() && all[i].name == name) index = i;
        QDialog dlg(this);
        dlg.setWindowTitle(name.isEmpty() ? TR("Új felhasználó") : TR("Felhasználó: %1").arg(name));
        auto *v = new QVBoxLayout(&dlg);
        auto *f = new QFormLayout;
        auto *nameEdit = new QLineEdit(name);
        nameEdit->setMaxLength(40);
        auto *passEdit = new QLineEdit;
        passEdit->setEchoMode(QLineEdit::Password);
        passEdit->setPlaceholderText(name.isEmpty() ? TR("legalább 6 karakter") : TR("üresen: marad a régi"));
        f->addRow(TR("Név"), nameEdit);
        f->addRow(TR("Jelszó"), passEdit);
        v->addLayout(f);
        v->addWidget(new QLabel(TR("Jogok:")));
        QVector<QCheckBox *> boxes;
        for (const QString &p : remote::allPerms()) {
            auto *b = new QCheckBox(remote::permName(p));
            b->setChecked(index >= 0 ? all[index].perms.contains(p)
                                     : (p == QLatin1String("order") || p == QLatin1String("insert") || p == QLatin1String("mix")));
            b->setProperty("perm", p);
            v->addWidget(b);
            boxes << b;
        }
        auto *err = new QLabel;
        err->setObjectName("small");
        v->addWidget(err);
        auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
        bb->button(QDialogButtonBox::Ok)->setText(TR("Mentés"));
        bb->button(QDialogButtonBox::Cancel)->setText(TR("Mégse"));
        v->addWidget(bb);
        connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
        connect(bb, &QDialogButtonBox::accepted, &dlg, [&] {
            const QString n = nameEdit->text().trimmed();
            if (n.isEmpty()) { err->setText(TR("Adj meg nevet.")); return; }
            for (int i = 0; i < all.size(); ++i)
                if (i != index && all[i].name.compare(n, Qt::CaseInsensitive) == 0) { err->setText(TR("Ilyen nevű felhasználó már van.")); return; }
            if ((index < 0 || !passEdit->text().isEmpty()) && passEdit->text().size() < 6) { err->setText(TR("A jelszó legalább 6 karakter legyen.")); return; }
            dlg.accept();
        });
        if (dlg.exec() != QDialog::Accepted) return;
        remote::User u = index >= 0 ? all[index] : remote::User();
        u.name = nameEdit->text().trimmed();
        if (!passEdit->text().isEmpty()) {
            u.salt = remote::newSalt();
            u.key = remote::deriveKey(u.salt, passEdit->text());
        }
        u.perms.clear();
        for (QCheckBox *b : boxes)
            if (b->isChecked()) u.perms << b->property("perm").toString();
        if (index >= 0) all[index] = u;
        else all.push_back(u);
        remote::saveUsers(all);
        main_->configureRemote();
        fillUsers();
    };
    connect(addUser, &QPushButton::clicked, this, [editOne] { editOne(QString()); });
    auto editRow = [users, editOne, remPass](int r) {
        if (r < 0) return;
        const QString name = users->item(r, 0)->data(Qt::UserRole).toString();
        if (name.isEmpty()) remPass->setFocus();              // az alap jelszó fent cserélhető, a jogai a táblázatban
        else editOne(name);
    };
    connect(editUser, &QPushButton::clicked, this, [users, editRow] { editRow(users->currentRow()); });
    connect(users, &QTableWidget::cellDoubleClicked, this, [editRow](int r) { editRow(r); });
    connect(delUser, &QPushButton::clicked, this, [this, users, fillUsers] {
        if (users->currentRow() < 0) return;
        const QString name = users->item(users->currentRow(), 0)->data(Qt::UserRole).toString();
        if (name.isEmpty()) return;
        if (QMessageBox::question(this, TR("Felhasználó törlése"), TR("Törlöd: %1?").arg(name), QMessageBox::Yes | QMessageBox::No,
                                  QMessageBox::No) != QMessageBox::Yes)
            return;
        QVector<remote::User> all = remote::loadUsers();
        all.erase(std::remove_if(all.begin(), all.end(), [&](const remote::User &u) { return u.name == name; }), all.end());
        remote::saveUsers(all);
        main_->configureRemote();
        fillUsers();
    });

    auto *backupNote = new QLabel(TR("Tartalék playout: a tartalék gépen Fájl → Újraindítás tartalék playoutként (vagy az Éter "
                                     "indítása --backup kapcsolóval), és add meg ennek a gépnek a címét. A belépéshez „tartalék playout” "
                                     "jog kell (az alap jelszóval megvan)."));
    backupNote->setObjectName("small");
    backupNote->setWordWrap(true);
    root->addWidget(backupNote);

    // A szerkesztőkből feltöltött fájlok helye a playout gépen.
    auto *upRow = new QHBoxLayout;
    auto *upDir = new QLineEdit(QSettings().value("remote/uploadDir").toString());
    upDir->setPlaceholderText(MainWindow::uploadFolder());
    auto *upBrowse = new QPushButton(TR("Tallózás…"));
    upRow->addWidget(new QLabel(TR("Feltöltések mappája")));
    upRow->addWidget(upDir, 1);
    upRow->addWidget(upBrowse);
    root->addLayout(upRow);
    connect(upDir, &QLineEdit::editingFinished, this, [upDir] { QSettings().setValue("remote/uploadDir", QDir::fromNativeSeparators(upDir->text().trimmed())); });
    connect(upBrowse, &QPushButton::clicked, this, [this, upDir] {
        const QString d = QFileDialog::getExistingDirectory(this, TR("A feltöltések mappája"), MainWindow::uploadFolder());
        if (d.isEmpty()) return;
        upDir->setText(QDir::toNativeSeparators(d));
        QSettings().setValue("remote/uploadDir", QDir::fromNativeSeparators(d));
    });

    addRemoteControlPage(newPage(TR("Távoli vezérlés (böngésző)")));
    addDiagPage(newPage(TR("Diagnosztika")));
    addEmergencyPage(newPage(TR("Vészhelyzeti műsor")));
    addStationsPage(newPage(TR("Állomások")));
    addStationPage(newPage(TR("Állomás és rendszer")));

    auto *bottom = new QHBoxLayout;
    count_ = new QLabel;
    count_->setObjectName("small");
    auto *close = new QPushButton(TR("Bezárás"));
    close->setProperty("accent", true);
    close->setMinimumWidth(96);
    close->setDefault(true);
    bottom->addWidget(count_);
    bottom->addStretch(1);
    bottom->addWidget(close);
    bottom->setContentsMargins(18, 0, 18, 0);
    outer->addLayout(bottom);
    nav->setCurrentRow(std::clamp(QSettings().value("ui/settingsPage", 0).toInt(), 0, nav->count() - 1));

    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    connect(refresh, &QPushButton::clicked, main_, &MainWindow::refreshDeviceLists);
    connect(main_, &MainWindow::devicesChanged, this, &SettingsDialog::reload);
    connect(backend_, &QComboBox::activated, this, [this](int index) {
        main_->changeBackend(backend_->itemData(index).toString());
        reload();
    });

    // A „szól – zárolva" jelzés frissítése
    auto *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this] {
        const bool any = main_->anythingPlaying();
        backend_->setEnabled(!any);
        for (int ch = 0; ch < kRows; ++ch) {
            const bool busy = main_->channelBusy(channelOf(ch));
            const bool unused = ch == 2 && main_->playerCount() < MainWindow::kPlayers && !busy;
            device_[ch]->setEnabled(!busy && !unused && !main_->busesOn());
            test_[ch]->setEnabled(!unused);
            QString st = main_->busesOn() ? (ch == 3 ? QStringLiteral("CUE") : QStringLiteral("PGM")) : busy ? TR("szól – zárolva") : unused ? TR("nem használt (2 lejátszó)") : QString();
            if (outProc_[ch]) {
                outProc_[ch]->setEnabled(!unused && !(ch == 3 && main_->previewShared()));
                eq_[ch]->setEnabled(outProc_[ch]->isEnabled());
                eq_[ch]->setText(main_->outputEq(main_->outputDeviceOf(channelOf(ch)), ch == 3 && !main_->previewShared()).on ? TR("EQ: be") : TR("EQ: ki"));
                const auto m = main_->engine()->outputProcMeters(main_->outputDeviceOf(channelOf(ch)).toStdString());
                if (m.active && !unused && outProc_[ch]->currentIndex() > 0) st += (st.isEmpty() ? QString() : QStringLiteral(" · ")) + (outProc_[ch]->currentIndex() == 4 ? TR("csúcs %1 dB").arg(m.peakDb, 0, 'f', 1) : TR("%1 LUFS").arg(m.lufs, 0, 'f', 1));
            }
            state_[ch]->setText(st);
        }
    });
    timer->start(250);

    reload();
}

void SettingsDialog::reload()
{
    backend_->setCurrentIndex(std::max(0, backend_->findData(main_->backendSetting())));
    const QStringList names = main_->deviceNames();
    for (int ch = 0; ch < kRows; ++ch) {
        device_[ch]->blockSignals(true);
        device_[ch]->clear();
        if (channelOf(ch) == MainWindow::kCartRoute)
            device_[ch]->addItem(TR("Az A lejátszó kimenetén (adás)"), QStringLiteral("@player1"));
        device_[ch]->addItem(TR("Alapértelmezett kimenet"), QString());
        for (const QString &n : names) device_[ch]->addItem(n, n);
        device_[ch]->setCurrentIndex(std::max(0, device_[ch]->findData(main_->routeOf(channelOf(ch)))));
        device_[ch]->blockSignals(false);
        if (outProc_[ch]) {
            outProc_[ch]->blockSignals(true);
            outProc_[ch]->setCurrentIndex(ch == 3 && !main_->previewShared() ? main_->previewPreset() : main_->outputPreset(main_->outputDeviceOf(channelOf(ch))));
            outProc_[ch]->blockSignals(false);
        }
    }
    count_->setText(TR("%1 kimenet észlelve · %2")
                        .arg(names.size())
                        .arg(QString::fromStdString(main_->engine()->backendName())));
}

int SettingsDialog::channelOf(int row)
{
    static const int ch[kRows] = {eter::Engine::Player1, eter::Engine::Player2, eter::Engine::Player3, eter::Engine::Pfl,
                                  MainWindow::kCartRoute};
    return ch[row];
}

bool SettingsDialog::showPage(const QString &title)
{
    auto *nav = findChild<QListWidget *>(QStringLiteral("settingsNav"));
    if (!nav) return false;
    for (int i = 0; i < nav->count(); ++i)
        if (nav->item(i)->text() == title) {
            nav->setCurrentRow(i);
            return true;
        }
    return false;
}
