// Beállítások → Vészhelyzeti műsor.
#include "ui/SettingsDialog.h"

#include "db/Database.h"
#include "i18n.h"
#include "ui/EmergencyPlayout.h"
#include "ui/MainWindow.h"
#include "ui/Theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>

void SettingsDialog::addEmergencyPage(QVBoxLayout *root)
{
    auto small = [](const QString &t) {
        auto *l = new QLabel(t);
        l->setObjectName("small");
        l->setWordWrap(true);
        return l;
    };
    EmergencyPlayout *emg = main_->emergencyPlayout();
    auto *on = new QCheckBox(TR("Vészhelyzeti műsor"));
    on->setObjectName("emergencyOn");
    on->setChecked(EmergencyPlayout::enabled());
    root->addWidget(on);
    root->addWidget(small(TR("Ha a normál műsor nem tud szólni, a megadott mentett playlist indul, külön a normál playlisttől: az nem változik, és ahol lehet, onnan "
                             "folytatódik. Ezen a gépen érvényes. Mentett playlistet a Napló → Playlist szerkesztőben készíthetsz.")));
    auto *body = new QWidget;
    auto *v = new QVBoxLayout(body);
    v->setContentsMargins(0, 6, 0, 0);
    v->setSpacing(10);
    root->addWidget(body);
    auto *g = new QGridLayout;
    g->setHorizontalSpacing(12);
    g->setVerticalSpacing(8);
    g->setColumnStretch(0, 1);
    const QStringList heads{TR("Mikor"), TR("Ennyi idő után"), TR("Mi szóljon"), TR("Hogyan induljon")};
    for (int i = 0; i < heads.size(); ++i) {
        auto *l = new QLabel(heads[i]);
        l->setObjectName("small");
        g->addWidget(l, 0, i);
    }
    const struct { const char *name, *hint; } rows[] = {
        {QT_TRANSLATE_NOOP("", "Csend az adásban"), QT_TRANSLATE_NOOP("", "elakadt vagy néma elem")},
        {QT_TRANSLATE_NOOP("", "Elfogyott a műsor"), QT_TRANSLATE_NOOP("", "üres lista vagy óra")},
        {QT_TRANSLATE_NOOP("", "Hálózati meghajtó vagy SQL szerver kiesett"), QT_TRANSLATE_NOOP("", "csak ha emiatt nincs mit lejátszani")},
        {QT_TRANSLATE_NOOP("", "Minden stream kiesett"), QT_TRANSLATE_NOOP("", "a kódolók egyike sem ad")},
        {QT_TRANSLATE_NOOP("", "Kézzel indítva"), QT_TRANSLATE_NOOP("", "Vészhelyzet gomb, billentyű, MIDI, böngészős távvezérlő")},
    };
    const QVector<SavedPlaylist> lists = main_->database()->savedPlaylists();
    auto *state = small(emg->syncText());
    state->setObjectName("emergencySync");
    auto refresh = [state, emg] {
        state->setText(emg->syncText());
        state->setStyleSheet(QStringLiteral("color: %1;").arg((emg->syncOk() && !emg->lists().isEmpty() ? theme::green : theme::amberSoft).name()));
    };
    for (int i = 0; i < EmergencyPlayout::CauseCount; ++i) {
        const auto cause = EmergencyPlayout::Cause(i);
        const EmergencyPlayout::Rule r = EmergencyPlayout::rule(cause);
        auto *name = new QLabel(QStringLiteral("<b>%1</b><br><span style=\"color:%2\">%3</span>").arg(TR(rows[i].name).toHtmlEscaped(), theme::muted.name(), TR(rows[i].hint).toHtmlEscaped()));
        name->setWordWrap(true);
        auto *delay = new QSpinBox;
        delay->setRange(0, 600);
        delay->setSuffix(TR(" mp"));
        delay->setSpecialValueText(TR("azonnal"));
        delay->setValue(r.delayS);
        delay->setAccessibleName(TR(rows[i].name) + QStringLiteral(": ") + heads[1]);
        delay->setEnabled(cause != EmergencyPlayout::Manual);
        auto *what = new QComboBox;
        what->setObjectName(QStringLiteral("emergencyList%1").arg(i));
        what->setAccessibleName(TR(rows[i].name) + QStringLiteral(": ") + heads[2]);
        what->addItem(cause == EmergencyPlayout::Manual ? TR("nincs kiválasztva") : TR("csak jelez"), 0);
        for (const SavedPlaylist &p : lists) what->addItem(QStringLiteral("%1 (%2)").arg(p.name).arg(p.count), p.id);
        what->setCurrentIndex(std::max(0, what->findData(r.playlist)));
        what->setMinimumWidth(200);
        auto *how = new QComboBox;
        how->setAccessibleName(TR(rows[i].name) + QStringLiteral(": ") + heads[3]);
        if (cause == EmergencyPlayout::Manual) {
            how->addItem(TR("kérésre"), false);
            how->setEnabled(false);
        } else {
            how->addItem(TR("magától"), true);
            how->addItem(TR("gombbal"), false);
            how->setCurrentIndex(r.automatic ? 0 : 1);
        }
        g->addWidget(name, i + 1, 0);
        g->addWidget(delay, i + 1, 1);
        g->addWidget(what, i + 1, 2);
        g->addWidget(how, i + 1, 3);
        auto store = [this, cause, delay, what, how, refresh] {
            EmergencyPlayout::setRule(cause, {delay->value(), what->currentData().toInt(), how->currentData().toBool()});
            main_->emergencySettingsChanged();
            refresh();
        };
        connect(delay, &QSpinBox::valueChanged, this, store);
        connect(what, &QComboBox::activated, this, store);
        connect(how, &QComboBox::activated, this, store);
    }
    v->addLayout(g);

    auto *end = new QHBoxLayout;
    auto *secs = new QSpinBox;
    secs->setObjectName("emergencyReady");
    secs->setRange(3, 600);
    secs->setSuffix(TR(" mp"));
    secs->setValue(EmergencyPlayout::readySeconds());
    end->addWidget(new QLabel(TR("Visszatér, ha a normál műsor ennyi ideig újra lejátszható")));
    end->addWidget(secs);
    end->addStretch(1);
    v->addLayout(end);
    connect(secs, &QSpinBox::valueChanged, this, [](int x) { QSettings().setValue(QStringLiteral("emergency/readyS"), x); });
    auto *toEnd = new QCheckBox(TR("A visszatérés megvárja a szóló elem végét"));
    toEnd->setChecked(EmergencyPlayout::toItemEnd());
    connect(toEnd, &QCheckBox::toggled, this, [](bool x) { QSettings().setValue(QStringLiteral("emergency/toEnd"), x); });
    v->addWidget(toEnd);
    auto *copy = new QCheckBox(TR("A fájlok másolata is legyen ezen a gépen"));
    copy->setObjectName("emergencyCopy");
    copy->setToolTip(TR("Így a hálózati meghajtó kiesésekor is szól. Ide kerül: %1").arg(EmergencyPlayout::folder()));
    copy->setChecked(EmergencyPlayout::copyFiles());
    connect(copy, &QCheckBox::toggled, this, [this, refresh](bool x) {
        QSettings().setValue(QStringLiteral("emergency/copy"), x);
        main_->emergencySettingsChanged();
        refresh();
    });
    v->addWidget(copy);
    v->addWidget(state);
    connect(emg, &EmergencyPlayout::synced, state, refresh);
    refresh();
    v->addWidget(small(TR("Csak Automata módban indul magától. A „Mindent megállít” utáni csend, a bekapcsolt mikrofon és a védett műsor felvételének csendje nem számít. "
                          "Egy hard fix pont közben is időben indul, ha a fájlja elérhető, és akkor a normál műsor folytatódik.")));
    auto *b = new QHBoxLayout;
    auto *test = new QPushButton(TR("Próba az előhallgatáson"));
    test->setToolTip(TR("Az első beállított playlist első elemét játssza le, a helyi másolatból; újabb kattintásra leáll"));
    auto *hist = new QPushButton(TR("Előzmény…"));
    b->addWidget(test);
    b->addWidget(hist);
    b->addStretch(1);
    v->addLayout(b);
    connect(test, &QPushButton::clicked, this, [this, emg, state] {
        if (!emg->lists().isEmpty() && !main_->previewEmergency(emg->lists().first().id) && !main_->previewActive())
            state->setText(emg->playable(emg->lists().first().id) ? emg->syncText() : TR("Egyik elem sem játszható le."));
    });
    connect(hist, &QPushButton::clicked, this, [this] { main_->openEmergencyHistory(); });
    body->setEnabled(on->isChecked());
    connect(on, &QCheckBox::toggled, this, [this, body, refresh](bool x) {
        QSettings().setValue(QStringLiteral("emergency/play"), x);
        body->setEnabled(x);
        main_->emergencySettingsChanged();
        refresh();
    });
    root->addStretch(1);
}
