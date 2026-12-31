// Beállítások → Állomás és rendszer: állomásazonosító (hívójel, üzemállapot), indítás a rendszerrel, külső hangszerkesztő.
#include "ui/SettingsDialog.h"

#include "core/Autostart.h"
#include "core/Unattended.h"
#include "core/ExternalEditor.h"
#include "db/Database.h"
#include "i18n.h"
#include "ui/MainWindow.h"
#include "ui/Theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QColorDialog>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QVBoxLayout>

void SettingsDialog::addStationPage(QVBoxLayout *root)
{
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
    Database *db = main_->database();

    // --- Állomásazonosító
    cap(TR("ÁLLOMÁSAZONOSÍTÓ"));
    small(TR("Az állomás neve vagy hívójele az Óra panelen, az óra mellett (keskeny panelen alatta), alatta az üzemállapot: "
             "ADÁSBAN (valami szól), ÜRESJÁRAT (semmi nem szól), ADÁS NINCS (ez a gép nem adhat: csak olvasó, vagy kézzel kikapcsolva), "
             "VÉSZHELYZET (lásd lent); a tartalék gép ablakában KÉSZENLÉT. "
             "Üres név: nem látszik. A név az adatbázisban van (minden gépen ugyanaz), a kinézet gépenként állítható."));
    auto *form = new QFormLayout;
    form->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
    auto *name = new QLineEdit(db->setting(QStringLiteral("station_name"), QString()));
    name->setObjectName("stationNameEdit");
    name->setPlaceholderText(TR("például WMRN vagy Éter Rádió"));
    name->setMinimumWidth(260);
    form->addRow(TR("Név / hívójel"), name);
    auto *size = new QSpinBox;
    size->setRange(12, 120);
    size->setSuffix(QStringLiteral(" px"));
    size->setValue(std::clamp(QSettings().value(QStringLiteral("station/size"), 28).toInt(), 12, 120));
    form->addRow(TR("Betűméret"), size);
    auto colorPick = [this](const QString &key, const QString &title) {
        auto *w = new QWidget;
        auto *l = new QHBoxLayout(w);
        l->setContentsMargins(0, 0, 0, 0);
        l->setSpacing(4);
        auto *b = new QPushButton;
        auto *x = new QPushButton(QStringLiteral("×"));
        x->setToolTip(TR("Vissza a színsémából jövő színre"));
        x->setFixedWidth(30);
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
            const QColor c = QColorDialog::getColor(cur.isValid() ? cur : QColor(QStringLiteral("#f5a524")), this, title);
            if (!c.isValid()) return;
            QSettings().setValue(key, c.name());
            refresh();
            main_->applyStationStyle();
        });
        connect(x, &QPushButton::clicked, this, [=, this] {
            QSettings().remove(key);
            refresh();
            main_->applyStationStyle();
        });
        l->addWidget(b, 1);
        l->addWidget(x);
        return w;
    };
    form->addRow(TR("Betűszín"), colorPick(QStringLiteral("station/fg"), TR("Az állomásnév színe")));
    form->addRow(TR("Háttérszín"), colorPick(QStringLiteral("station/bg"), TR("Az állomásazonosító háttere")));
    auto *status = new QCheckBox(TR("Az üzemállapot látszik a név alatt"));
    status->setChecked(QSettings().value(QStringLiteral("station/status"), true).toBool());
    form->addRow(QString(), status);
    auto *progress = new QCheckBox(TR("Elem és blokk folyamatjelző az óra alatt"));
    progress->setObjectName("stationProgress");
    progress->setChecked(QSettings().value(QStringLiteral("station/progress"), true).toBool());
    form->addRow(QString(), progress);
    // Az állomás kiemelőszíne: az adatbázisban van, így minden gépen (stúdióban) ugyanaz.
    {
        auto *w = new QWidget;
        auto *l = new QHBoxLayout(w);
        l->setContentsMargins(0, 0, 0, 0);
        l->setSpacing(4);
        auto *b = new QPushButton;
        b->setObjectName("stationAccent");
        auto *x = new QPushButton(QStringLiteral("×"));
        x->setToolTip(TR("Vissza a színsémából jövő színre"));
        x->setFixedWidth(30);
        w->setMaximumWidth(200);
        auto refresh = [db, b] {
            const QColor c(db->setting(QStringLiteral("station_accent"), QString()));
            QPixmap pm(14, 14);
            if (c.isValid()) pm.fill(c);
            b->setIcon(c.isValid() ? QIcon(pm) : QIcon());
            b->setText(c.isValid() ? c.name() : TR("Témából"));
        };
        refresh();
        connect(b, &QPushButton::clicked, this, [=, this] {
            const QColor c = QColorDialog::getColor(theme::amber, this, TR("Az állomás kiemelőszíne"));
            if (!c.isValid()) return;
            db->setSetting(QStringLiteral("station_accent"), c.name());
            refresh();
            main_->applyStationStyle();
        });
        connect(x, &QPushButton::clicked, this, [=, this] {
            db->setSetting(QStringLiteral("station_accent"), QString());
            refresh();
            main_->applyStationStyle();
        });
        l->addWidget(b, 1);
        l->addWidget(x);
        w->setToolTip(TR("A kiemelt gombok, fülek és jelölések színe. Az adatbázisban van: az állomás minden gépén ez látszik, és "
                         "felülírja a színséma kiemelőszínét."));
        form->addRow(TR("Kiemelőszín (minden gépen)"), w);
    }
    root->addLayout(form);
    connect(name, &QLineEdit::editingFinished, this, [this, db, name] {
        db->setSetting(QStringLiteral("station_name"), name->text().trimmed());
        main_->applyStationStyle();
    });
    connect(size, &QSpinBox::valueChanged, this, [this](int v) {
        QSettings().setValue(QStringLiteral("station/size"), v);
        main_->applyStationStyle();
    });
    connect(progress, &QCheckBox::toggled, this, [this](bool v) {
        QSettings().setValue(QStringLiteral("station/progress"), v);
        main_->applyStationStyle();
    });
    connect(status, &QCheckBox::toggled, this, [this](bool v) {
        QSettings().setValue(QStringLiteral("station/status"), v);
        main_->applyStationStyle();
    });

    // --- Vészhelyzet
    root->addSpacing(8);
    cap(TR("VÉSZHELYZET JELZÉSE"));
    small(TR("Csak jelez: a playlistet és a lejátszást nem változtatja. A hívójel villog, a Playlist fejlécének gombja piros, és a hibanaplóba "
             "is bekerül. Kézzel a Playlist „Vészhelyzet…” gombjával jelezhető és nyugtázható."));
    {
        auto *f = new QFormLayout;
        f->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
        auto *sil = new QSpinBox;
        sil->setObjectName("emergencySilence");
        sil->setRange(0, 600);
        sil->setSuffix(TR(" mp"));
        sil->setSpecialValueText(TR("nem figyeli"));
        sil->setValue(QSettings().value(QStringLiteral("emergency/silenceS"), 10).toInt());
        sil->setToolTip(TR("Automata módban ennyi ideje semmi nem szól. A „Mindent megállít” utáni csend és a bekapcsolt mikrofon nem számít."));
        f->addRow(TR("Csend az adásban"), sil);
        connect(sil, &QSpinBox::valueChanged, this, [](int v) { QSettings().setValue(QStringLiteral("emergency/silenceS"), v); });
        auto *st = new QCheckBox(TR("Akkor is, ha minden bekapcsolt stream kiesett"));
        st->setChecked(QSettings().value(QStringLiteral("emergency/streams"), true).toBool());
        connect(st, &QCheckBox::toggled, this, [](bool v) { QSettings().setValue(QStringLiteral("emergency/streams"), v); });
        f->addRow(QString(), st);
        auto *al = new QCheckBox(TR("Villogás és hangjelzés a nyugtázásig"));
        al->setChecked(QSettings().value(QStringLiteral("emergency/alarm"), true).toBool());
        al->setToolTip(TR("A hangjelzés az előhallgatás kimenetén szól, és csak akkor, ha az külön van az adás kimenetétől."));
        connect(al, &QCheckBox::toggled, this, [](bool v) { QSettings().setValue(QStringLiteral("emergency/alarm"), v); });
        f->addRow(QString(), al);
        root->addLayout(f);
    }

    // --- Induláskor megnyíló munkatér
    root->addSpacing(8);
    cap(TR("INDULÁSKOR MEGNYÍLÓ MUNKATÉR"));
    small(TR("Ezen a gépen melyik munkatér látszik a program elindulása után, és milyen elrendezéssel. Automata üzemmódban nem kérdez. "
             "Elrendezést az Elrendezés menüben menthetsz."));
    {
        auto *sf = new QFormLayout;
        sf->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
        auto *space = new QComboBox;
        space->setObjectName("startSpace");
        space->addItem(TR("a legutóbbi"), QStringLiteral("last"));
        space->addItem(TR("kérdezze meg"), QStringLiteral("ask"));
        if (main_)
            for (const auto &p : main_->startSpaces()) space->addItem(p.second, p.first);
        space->setCurrentIndex(std::max(0, space->findData(QSettings().value(QStringLiteral("start/space"), QStringLiteral("live")).toString())));
        auto *layout = new QComboBox;
        layout->setObjectName("startLayout");
        space->setMinimumWidth(260);
        layout->setMinimumWidth(260);
        layout->addItem(TR("ahogy kilépéskor volt"), QString());
        for (const QString &n : MainWindow::namedLayoutList()) layout->addItem(n, n);
        layout->setCurrentIndex(std::max(0, layout->findData(QSettings().value(QStringLiteral("start/layout")).toString())));
        sf->addRow(TR("Munkatér"), space);
        sf->addRow(TR("Elrendezés"), layout);
        root->addLayout(sf);
        auto sync = [space, layout] { layout->setEnabled(space->currentData().toString() != QLatin1String("ask")); };
        sync();
        connect(space, &QComboBox::activated, this, [space, sync] {
            QSettings().setValue(QStringLiteral("start/space"), space->currentData().toString());
            sync();
        });
        connect(layout, &QComboBox::activated, this, [layout] { QSettings().setValue(QStringLiteral("start/layout"), layout->currentData().toString()); });
    }

    // --- A playlist indulás után
    root->addSpacing(8);
    cap(TR("A PLAYLIST AZ ÓRA KÖZEPÉN INDULVA"));
    small(TR("Ha a program az óra közepén indul, hol folytatódjon a playlist. A becsült hely az utolsó lejátszott elem végétől (vagy az óra "
             "elejétől) számított idő. Csak az ütemezett elemek maradnak ki; a kézzel betett, a zárolt és a „nem marad ki” elemek nem."));
    {
        auto *sf = new QFormLayout;
        sf->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
        auto *how = new QComboBox;
        how->setObjectName("startPlaylist");
        how->setMinimumWidth(260);
        how->addItem(TR("Automata módban a becsült helyen, különben kérdez"), QStringLiteral("auto"));
        how->addItem(TR("mindig a becsült helyen"), QStringLiteral("jump"));
        how->addItem(TR("mindig kérdezzen"), QStringLiteral("ask"));
        how->addItem(TR("mindig a következő, még le nem játszott elemmel"), QStringLiteral("first"));
        how->setCurrentIndex(std::max(0, how->findData(QSettings().value(QStringLiteral("start/playlist"), QStringLiteral("auto")).toString())));
        connect(how, &QComboBox::activated, this, [how] { QSettings().setValue(QStringLiteral("start/playlist"), how->currentData().toString()); });
        sf->addRow(TR("Folytatás helye"), how);
        root->addLayout(sf);
    }

    // --- Az elgörgetett playlist
    root->addSpacing(8);
    cap(TR("AZ ELGÖRGETETT PLAYLIST"));
    small(TR("Ha a playlistet elgörgetik, és a szóló elem kikerül a látható részből, a lista ennyi idő után magától visszaáll rá. "
             "Az idő az utolsó görgetéstől vagy kattintástól számít."));
    {
        auto *sf = new QFormLayout;
        sf->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
        auto *back = new QComboBox;
        back->setObjectName("followReturn");
        back->setMinimumWidth(260);
        for (int s : {15, 30, 60, 120, 300}) back->addItem(s < 60 ? TR("%1 mp után").arg(s) : TR("%1 perc után").arg(s / 60), s);
        back->addItem(TR("soha, csak az Adásban gombbal"), 0);
        back->setCurrentIndex(std::max(0, back->findData(QSettings().value(QStringLiteral("follow/returnS"), 30).toInt())));
        connect(back, &QComboBox::activated, this, [back] { QSettings().setValue(QStringLiteral("follow/returnS"), back->currentData().toInt()); });
        sf->addRow(TR("Vissza a szóló elemhez"), back);
        root->addLayout(sf);
    }

    // --- Indítás a rendszerrel
    root->addSpacing(8);
    cap(TR("INDÍTÁS A RENDSZERREL"));
    small(TR("A bejelentkezéskor az Éter magától elindul (felügyelet nélküli gépen hasznos). Automata módban indulás után a "
             "lejátszás is elindul. A rendszer saját bejegyzését írja (Windowson a „Run” kulcs, Linuxon az autostart mappa, "
             "macOS-en egy LaunchAgent); kikapcsolva törli."));
    auto *autoOn = new QCheckBox(TR("Indítás a rendszerrel"));
    autoOn->setObjectName("autostart");
    autoOn->setEnabled(autostart::supported());
    autoOn->setChecked(autostart::enabled());
    root->addWidget(autoOn);
    auto *target = small(TR("Ezt indítja: %1").arg(QDir::toNativeSeparators(autostart::target())));
    target->setTextInteractionFlags(Qt::TextSelectableByMouse);
    connect(autoOn, &QCheckBox::toggled, this, [this, autoOn](bool on) {
        QString err;
        if (!autostart::setEnabled(on, &err)) {
            QMessageBox::warning(this, TR("Indítás a rendszerrel"), TR("Nem sikerült beállítani (%1).").arg(err));
            const QSignalBlocker b(autoOn);
            autoOn->setChecked(autostart::enabled());
        }
    });

    // --- Felügyelet nélküli indulás
    root->addSpacing(8);
    cap(TR("FELÜGYELET NÉLKÜLI INDULÁS"));
    small(TR("Ha a program váratlanul áll le, magától újraindulhat. Ha rövid időn belül többször leáll, karbantartási módban "
             "indul: semmi nem indul el magától, amíg a kezelő vissza nem kapcsolja a normál működést. A rendes kilépés és a "
             "gép leállítása nem számít váratlan leállásnak."));
    const unattended::Settings un = unattended::settings();
    auto *again = new QCheckBox(TR("Váratlan leállás után induljon újra magától"));
    again->setObjectName("restartAfterCrash");
    again->setChecked(un.restart);
    root->addWidget(again);
    auto *loop = new QCheckBox(TR("Hurokvédelem bekapcsolva"));
    loop->setObjectName("loopGuard");
    loop->setChecked(un.guard);
    root->addWidget(loop);
    auto *loopRow = new QHBoxLayout;
    auto *crashes = new QSpinBox;
    crashes->setObjectName("loopCrashes");
    crashes->setRange(2, 20);
    crashes->setSuffix(QLatin1Char(' ') + TR("leállás"));
    crashes->setValue(un.crashes);
    auto *minutes = new QSpinBox;
    minutes->setObjectName("loopMinutes");
    minutes->setRange(1, 120);
    minutes->setSuffix(QLatin1Char(' ') + TR("percen belül"));
    minutes->setValue(un.minutes);
    loopRow->addWidget(crashes);
    loopRow->addWidget(minutes);
    loopRow->addWidget(new QLabel(TR("→ karbantartási mód")));
    loopRow->addStretch(1);
    root->addLayout(loopRow);
    crashes->setEnabled(un.guard);
    minutes->setEnabled(un.guard);
    const auto store = [again, loop, crashes, minutes] {
        unattended::save({again->isChecked(), loop->isChecked(), crashes->value(), minutes->value()});
        crashes->setEnabled(loop->isChecked());
        minutes->setEnabled(loop->isChecked());
        unattended::setRestart(again->isChecked());
    };
    connect(again, &QCheckBox::toggled, this, store);
    connect(loop, &QCheckBox::toggled, this, store);
    connect(crashes, &QSpinBox::valueChanged, this, store);
    connect(minutes, &QSpinBox::valueChanged, this, store);

    // --- Külső hangszerkesztő
    root->addSpacing(8);
    cap(TR("KÜLSŐ HANGSZERKESZTŐ"));
    small(TR("A hangtárban jobb klikk → „Megnyitás külső szerkesztőben” ezzel a programmal nyitja meg az elem fájlját (például "
             "Audacity, Adobe Audition, ocenaudio). Az Éter maga soha nem ír a hangfájlba; ha a szerkesztő bezárása után a fájl "
             "megváltozott, a hosszát újraméri. A jelölőket (kezdőpont, intró, mix pont) érdemes ilyenkor átnézni."));
    auto *ef = new QFormLayout;
    auto *prog = new QLineEdit(exted::program());
    prog->setObjectName("externalEditor");
    prog->setPlaceholderText(TR("a program helye (például C:\\Program Files\\Audacity\\Audacity.exe)"));
    prog->setMinimumWidth(360);
    auto *browse = new QPushButton(TR("Tallózás…"));
    auto *progRow = new QHBoxLayout;
    progRow->addWidget(prog, 1);
    progRow->addWidget(browse);
    ef->addRow(TR("Program"), progRow);
    auto *args = new QLineEdit(QSettings().value(QStringLiteral("tools/externalEditorArgs"), QStringLiteral("%f")).toString());
    args->setToolTip(TR("A program paraméterei; a %f helyére kerül a fájl helye (ha nincs benne, a végére)."));
    ef->addRow(TR("Paraméterek"), args);
    root->addLayout(ef);
    connect(prog, &QLineEdit::editingFinished, this, [prog] { QSettings().setValue(QStringLiteral("tools/externalEditor"), prog->text().trimmed()); });
    connect(args, &QLineEdit::editingFinished, this, [args] { QSettings().setValue(QStringLiteral("tools/externalEditorArgs"), args->text().trimmed()); });
    connect(browse, &QPushButton::clicked, this, [this, prog] {
        const QString f = QFileDialog::getOpenFileName(this, TR("Külső hangszerkesztő"), prog->text());
        if (f.isEmpty()) return;
        prog->setText(QDir::toNativeSeparators(f));
        QSettings().setValue(QStringLiteral("tools/externalEditor"), prog->text());
    });
    root->addStretch(1);
}
