// Vészhelyzeti műsor a főablakban: mikor indul, mikor tér vissza a normál műsor, a kezelősáv és az előzmény. Közben a
// normál playlist érintetlen. Kiesett meghajtónál a sorok nem fogynak el: várakoznak, amíg a fájljuk újra elérhető.
#include "ui/MainWindow.h"
#include "ui/Access.h"

#include "core/ErrorLog.h"
#include "core/FileCheck.h"
#include "core/StationTime.h"
#include "core/VolumeEnvelope.h"
#include "i18n.h"
#include "stream/StreamManager.h"
#include "ui/EmergencyPlayout.h"
#include "ui/PlayerWidget.h"
#include "ui/Theme.h"

#include <QDialog>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

using eter::Engine;

static QString mmss(qint64 ms)
{
    const qint64 s = std::max<qint64>(0, ms) / 1000;
    if (s >= 3600) return QStringLiteral("%1:%2:%3").arg(s / 3600).arg(s / 60 % 60, 2, 10, QLatin1Char('0')).arg(s % 60, 2, 10, QLatin1Char('0'));
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

void MainWindow::emergencySettingsChanged()
{
    if (emgSync_) emgSync_->start(400);
    updateEmergencyBar();
}

void MainWindow::startEmergencyPlayout()
{
    emgStartedMs_ = QDateTime::currentMSecsSinceEpoch();
    emg_ = new EmergencyPlayout(db_, &engine_, this);
    connect(emg_, &EmergencyPlayout::trackStarted, this, [this] {
        const EmergencyPlayout::Track *t = emg_->current();
        if (!t) return;
        Item it;
        it.id = t->id;
        it.title = t->title;
        it.artist = t->artist;
        it.kind = t->kind.isEmpty() ? QStringLiteral("music") : t->kind;
        emgLogId_ = playoutHeld_ ? 0 : db_->logStart(it, 0, 1, QStringLiteral("auto"));
        elog::info(QStringLiteral("Vészhelyzeti műsor"), QStringLiteral("„%1” (%2)").arg(t->title, emg_->listName()));
        updateNowPlaying();
        updateEmergencyBar();
    });
    connect(emg_, &EmergencyPlayout::trackEnded, this, [this](const QString &why) {
        if (emgLogId_) db_->logEnd(emgLogId_, why);
        emgLogId_ = 0;
    });
    connect(emg_, &EmergencyPlayout::atEnd, this, [this] { backToNormal(false); });
    connect(emg_, &EmergencyPlayout::failed, this, [this] {
        sayError(QStringLiteral("Vészhelyzeti műsor"), TR("A vészhelyzeti műsor egyik eleme sem játszható le."), 0);
        emergencyPlayoutEnded();
    });
    // A tárolt adatok frissítése: induláskor, a hangtár változása után, és óránként (a fájlok is változhatnak).
    emgSync_ = new QTimer(this);
    emgSync_->setSingleShot(true);
    emgSync_->setInterval(8000);
    connect(emgSync_, &QTimer::timeout, this, [this] {
        emg_->sync();
        QTimer::singleShot(3600 * 1000, this, [this] { emgSync_->start(); });
    });
    connect(db_, &Database::itemsChanged, this, [this] { if (EmergencyPlayout::enabled() && !emgSync_->isActive()) emgSync_->start(); });
    emgSync_->start();
}

bool MainWindow::emergencyPlaying() const { return emg_ && emg_->playing(); }

// ---------------------------------------------------------------- kiesett fájlok: a playlist nem fogyhat el

bool MainWindow::fileReachable(const Row &r)
{
    if (r.item.path.contains(QLatin1String("://")) || r.item.path.startsWith(QLatin1String("line:"))) return true;
    if (missing_.contains(r.item.path) && outage_) return false;       // a háttérellenőrzés 5 mp-enként megnézi
    return QFileInfo::exists(r.item.path);
}

// Betöltés előtt: ha a sor fájlja nem érhető el, és a lista többi részéé sem, akkor nem ez az egy fájl hiányzik, hanem a
// meghajtó esett ki. Ilyenkor a sorok várakozók maradnak; különben a teljes lista másodpercek alatt „hibás” lenne.
bool MainWindow::holdForOutage(const Row &candidate)
{
    if (fileReachable(candidate)) {
        if (outage_) {
            outage_ = false;
            elog::info(QStringLiteral("Fájlok"), QStringLiteral("A playlist fájljai újra elérhetők"));
        }
        return false;
    }
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (outage_ && nowMs - outageProbe_ < 3000) return true;
    outageProbe_ = nowMs;
    QElapsedTimer clock;
    clock.start();
    const bool strict = mode_ == Auto && EmergencyPlayout::enabled();
    int music = 0, musicOk = 0, seen = 0;
    bool any = false;
    for (int i = indexOfRow(candidate.id); i >= 0 && i < rows_.size() && seen < 300; ++i) {
        const Row &r = rows_[i];
        if (!r.live() || r.overlay || r.state == Row::Cued) continue;
        ++seen;
        bool ok = false;
        if (r.id != candidate.id && clock.elapsed() < 300) ok = !missing_.contains(r.item.path) && fileReachable(r);
        any = any || ok;
        if (seen <= 12 && r.item.kind == QLatin1String("music")) {
            ++music;
            musicOk += ok;
        }
        if (any && (seen >= 12 || !strict)) break;
    }
    // Vészhelyzeti műsorral szigorúbb: ha a következő zenék mind hiányoznak, a helyi jinglik ne menjenek le egymás után.
    const bool out = !any || (strict && music >= 3 && !musicOk);
    if (out && !outage_) {
        outage_ = true;
        sayError(QStringLiteral("Fájlok"), TR("A playlist következő fájljai nem érhetők el (például: %1). A sorok várakoznak, amíg a meghajtó visszajön.").arg(candidate.item.title), 0);
        requestFileCheck();
    }
    return out;
}

// ---------------------------------------------------------------- figyelés

// Mi a baj most; −1: semmi. A várakozási idő már benne van.
int MainWindow::emergencyCause()
{
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (playoutHeld_ || nowMs - emgStartedMs_ < 12000) return -1;
    if (programOutputDead(500)) return -1;                                      // a vészhelyzeti műsor sem szólna: előbb a kimenet kell (audioGuardTick)
    int on = 0;
    if (streams_)
        for (stream::Encoder *e : streams_->encoders()) on += e->active() || e->state() == stream::State::Error;
    const bool down = on > 0 && streams_->downNames().size() >= on;
    if (!down) emgStreamsMs_ = 0;
    else if (!emgStreamsMs_) emgStreamsMs_ = nowMs;

    const bool stopped = mode_ != Auto || stoppedByUser_ || micOn_ || vtPlaying_ || programResume_ || programHoldRow_ >= 0
                         || std::any_of(std::begin(players_), std::end(players_), [](PlayerWidget *p) { return p->isLoaded() && !p->isPlaying() && p->heldByUser; });
    if (!stopped) {
        const qint64 quiet = nowMs - std::max(lastSoundMs_, emgStartedMs_);
        const bool playing = std::any_of(std::begin(players_), std::end(players_), [](PlayerWidget *p) { return p->isPlaying(); });
        const int sb = standbyPlayer();
        const Row *next = sb >= 0 ? rowById(players_[sb]->rowId) : nullptr;
        // A közeli fix pontig nem érdemes elindítani.
        const bool fixSoon = next && next->fixedAt.isValid() && eter::now().secsTo(next->fixedAt) < 15;
        const bool nothing = !playing && !fixSoon && (sb < 0 || standbyIsEarlyFixed());
        const EmergencyPlayout::Cause c = !nothing ? EmergencyPlayout::Silence
                                          : outage_ || (db_->isServer() && !dbOnline_) ? EmergencyPlayout::Network
                                                                                       : EmergencyPlayout::Empty;
        const Row *air = onAirPlayer() >= 0 ? rowById(players_[onAirPlayer()]->rowId) : nullptr;
        qint64 wait = std::max<qint64>(1500, EmergencyPlayout::rule(c).delayS * 1000LL);
        if (air && air->natural) wait = std::max<qint64>(wait, 60000);          // a felvétel csendje szándékos
        if (!fixSoon && quiet >= wait) return c;
    }
    if (down && nowMs - emgStreamsMs_ >= EmergencyPlayout::rule(EmergencyPlayout::Streams).delayS * 1000LL) return EmergencyPlayout::Streams;
    return -1;
}

void MainWindow::emergencyPlayoutTick()
{
    if (!emg_) return;
    const qint64 nowMs = QDateTime::currentMSecsSinceEpoch();
    if (emg_->playing()) {
        // Elindult valami a lejátszókon (a kezelő, egy fix pont vagy egy időzítés): az a normál műsor.
        for (int i = 0; i < kPlayers; ++i)
            if (players_[i]->isPlaying() && !emgFading_.contains(players_[i]->rowId)) {
                emg_->stop(fadeMs_);
                emergencyPlayoutEnded();
                return;
            }
    }
    if (nowMs - emgTickMs_ < 250) return;
    emgTickMs_ = nowMs;
    if (outage_ && nowMs - outageAsk_ >= 5000) {
        outageAsk_ = nowMs;
        if (std::none_of(rows_.cbegin(), rows_.cend(), [](const Row &r) { return r.live(); })) outage_ = false;
        else if (!fileCheck_ || !fileCheck_->busy()) requestFileCheck();
    }
    if (!emg_->playing()) {
        const int c = EmergencyPlayout::enabled() ? emergencyCause() : -1;
        if (c != emgOffer_) {
            emgOffer_ = c;
            updateEmergencyBar();
        }
        if (c < 0) emgTried_ = 0;
        else if (const EmergencyPlayout::Rule r = EmergencyPlayout::rule(EmergencyPlayout::Cause(c)); r.automatic && r.playlist && mode_ == Auto
                                                                                                       && (!emgTried_ || nowMs - emgTried_ > 20000)) {
            emgTried_ = nowMs;
            startEmergencyProgramme(c, r.playlist, false);
        }
        return;
    }
    // Vissza a normál műsorra: ha tartósan újra játszható. A kézzel indítottat a kezelő fejezi be.
    if (emgCause_ != EmergencyPlayout::Manual) {
        bool ready;
        if (emgCause_ == EmergencyPlayout::Streams) {
            int on = 0;
            for (stream::Encoder *e : streams_->encoders()) on += e->active() || e->state() == stream::State::Error;
            ready = !on || streams_->downNames().size() < on;
        } else {
            ready = true;
        }
        ready = ready && mode_ == Auto && !outage_ && standbyPlayer() >= 0 && !standbyWaitsForFix();
        if (!ready) emgReadyMs_ = 0;
        else if (!emgReadyMs_) emgReadyMs_ = nowMs;
        const bool enough = emgReadyMs_ && nowMs - emgReadyMs_ >= EmergencyPlayout::readySeconds() * 1000LL;
        if (enough && !EmergencyPlayout::toItemEnd()) {
            backToNormal(false);
            return;
        }
        emg_->endAfterTrack(enough);
    }
    updateEmergencyBar();
}

// A következő elem fix idejű, és még nincs itt az ideje. A szokásos néhány másodperces előreindulás a csend elkerülésére
// való; amíg a vészhelyzeti műsor szól, nincs csend, ezért a fix pont pontosan indul.
bool MainWindow::standbyWaitsForFix()
{
    const int p = standbyPlayer();
    const Row *row = p >= 0 ? rowById(players_[p]->rowId) : nullptr;
    return row && row->fixedAt.isValid() && row->fixedAt > eter::now();
}

// ---------------------------------------------------------------- indítás és visszatérés

bool MainWindow::startEmergencyProgramme(int cause, int listId, bool byHand)
{
    if (!emg_ || playoutHeld_) return false;
    if (!emg_->list(listId)) emg_->sync();                    // most választották ki: az adatai azonnal megvannak
    const bool wasPlaying = emg_->playing();
    if (!emg_->start(listId, 0)) {
        // A megadott playlist nem szól: bármelyik másik tárolt jobb a csendnél.
        int other = 0;
        if (!byHand)
            for (const EmergencyPlayout::List &l : emg_->lists())
                if (l.id != listId && emg_->playable(l.id) > 0) other = l.id;
        if (!other || !emg_->start(other, 0)) {
            const auto *l = emg_->list(listId);
            sayError(QStringLiteral("Vészhelyzeti műsor"), TR("A vészhelyzeti műsor nem indult el: „%1” egyik fájlja sem érhető el.").arg(l ? l->name : TR("nincs kiválasztva")), 0);
            if (wasPlaying) emergencyPlayoutEnded();
            return false;
        }
    }
    if (wasPlaying) {                                         // csak másik műsorra váltott
        updateEmergencyBar();
        return true;
    }
    emgCause_ = cause;
    emgSince_ = QDateTime::currentSecsSinceEpoch();
    emgWho_ = byHand ? lockWho() : QString();
    emgReadyMs_ = 0;
    emgOffer_ = -1;
    emergencyAck_ = byHand;                                   // aki maga indította, annak nem kell jelezni
    stoppedByUser_ = false;
    waitingForFixed_ = false;
    // Ami esetleg szól (vagy némán áll), lekerül az adásból; a sora lezárul.
    emgFading_.clear();
    for (int i = 0; i < kPlayers; ++i)
        if (players_[i]->isPlaying()) {
            emgFading_.insert(players_[i]->rowId);
            players_[i]->fadeOut(cause == EmergencyPlayout::Manual ? fadeMs_ : 300);
        }
    const QString text = TR("Vészhelyzeti műsor indult: „%1”. Ok: %2.").arg(emg_->listName(), emergencyCauseText());
    elog::error(QStringLiteral("Vészhelyzeti műsor"), text);
    say(text, 0);
    applyMixerGains();
    updateEmergency();
    updateEmergencyBar();
    if (remote_ && remoteStateTimer_) remoteStateTimer_->start();
    return true;
}

QString MainWindow::emergencyCauseText() const
{
    const int c = emergencyPlaying() ? emgCause_ : emgOffer_;
    return c < 0 ? QString() : EmergencyPlayout::causeName(EmergencyPlayout::Cause(c));
}

// A normál műsor indítása; hamis, ha nincs mit.
bool MainWindow::backToNormal(bool byHand)
{
    if (!emergencyPlaying()) return false;
    reconcile();
    if (mode_ == Auto) applySchedule();                       // az elmúlt órák maradéka kimarad, az esedékes fix pont előre kerül
    if (!emergencyPlaying()) return true;                     // az esedékes fix pont már el is indult
    const bool ready = standbyPlayer() >= 0 && (byHand || !standbyWaitsForFix());
    if (!ready) {
        if (byHand) say(TR("A normál műsorban most nincs lejátszható elem; a vészhelyzeti műsor szól tovább. Leállítás: Mindent megállít."), 12000);
        return false;
    }
    if (mode_ == Auto || byHand) startStandby(-1, 0);
    emg_->stop(fadeMs_);
    emergencyPlayoutEnded();
    return true;
}

void MainWindow::emergencyPlayoutEnded()
{
    if (emgCause_ < 0) return;
    const QString cause = EmergencyPlayout::causeName(EmergencyPlayout::Cause(emgCause_));
    EmergencyPlayout::addHistory({emgSince_, QDateTime::currentSecsSinceEpoch(), cause, emg_->listName(), emgWho_});
    const qint64 s = QDateTime::currentSecsSinceEpoch() - emgSince_;
    elog::info(QStringLiteral("Vészhelyzeti műsor"), QStringLiteral("Vége, %1 után (%2)").arg(mmss(s * 1000), cause));
    say(TR("A vészhelyzeti műsor véget ért."), 10000);
    emgCause_ = -1;
    emgReadyMs_ = 0;
    emgTried_ = 0;
    emgFading_.clear();
    lastSoundMs_ = QDateTime::currentMSecsSinceEpoch();
    updateEmergency();
    updateEmergencyBar();
    updateNowPlaying();
    if (remote_ && remoteStateTimer_) remoteStateTimer_->start();
}

// A kézi indítás playlistje: a beállított, ennek híján az első, amelyik valamelyik okhoz tartozik.
int MainWindow::manualEmergencyList() const
{
    if (const int id = EmergencyPlayout::rule(EmergencyPlayout::Manual).playlist) return id;
    for (int c = 0; c < EmergencyPlayout::CauseCount; ++c)
        if (const int id = EmergencyPlayout::rule(EmergencyPlayout::Cause(c)).playlist) return id;
    return 0;
}

void MainWindow::askEmergencyProgramme(int listId)
{
    if (!EmergencyPlayout::enabled() || !listId) {
        if (QMessageBox::question(this, TR("Vészhelyzeti műsor"), TR("Még nincs beállítva vészhelyzeti műsor. Megnyitod a beállításait?")) == QMessageBox::Yes)
            openSettingsPage(TR("Vészhelyzeti műsor"));
        return;
    }
    if (playoutHeld_) {
        say(TR("Ez a gép most nem ad."), 8000);
        return;
    }
    if (!emg_->list(listId)) emg_->sync();
    const auto *l = emg_->list(listId);
    if (anythingPlaying() && !emergencyPlaying()
        && QMessageBox::question(this, TR("Vészhelyzeti műsor"), TR("Elindítod most: „%1”? Ami szól, kiúszik; a normál playlist várakozik, és kézzel térhetsz vissza rá.").arg(l ? l->name : QString()),
                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    startEmergencyProgramme(emergencyPlaying() ? emgCause_ : emgOffer_ >= 0 ? emgOffer_ : int(EmergencyPlayout::Manual), listId, true);
}

void MainWindow::toggleEmergencyProgramme()
{
    if (emergencyPlaying()) backToNormal(true);
    else startEmergencyProgramme(EmergencyPlayout::Manual, manualEmergencyList(), true);
}

void MainWindow::fillEmergencyMenu(QMenu *m)
{
    if (emergencyPlaying()) m->addAction(TR("Vissza a normál műsorra"), this, [this] { backToNormal(true); });
    else m->addAction(TR("Vészhelyzeti műsor indítása…"), this, [this] { askEmergencyProgramme(manualEmergencyList()); });
    if (EmergencyPlayout::enabled() && emg_ && emg_->lists().size() > (emergencyPlaying() ? 0 : 1)) {
        QMenu *other = m->addMenu(TR("Másik vészhelyzeti műsor"));
        for (const EmergencyPlayout::List &l : emg_->lists()) {
            QAction *a = other->addAction(l.name, this, [this, id = l.id] { askEmergencyProgramme(id); });
            a->setEnabled(!emergencyPlaying() || emg_->listId() != l.id);
        }
    }
    m->addAction(TR("Hangeszközök újraindítása"), this, [this] { restartAudioNow(); });
    Access::free(m->addAction(TR("Vészhelyzetek előzménye…"), this, &MainWindow::openEmergencyHistory));
}

// ---------------------------------------------------------------- kezelőfelület

QWidget *MainWindow::buildEmergencyBar()
{
    emgBar_ = new QFrame;
    emgBar_->setObjectName("emergencyBar");
    emgBar_->setStyleSheet(QStringLiteral("#emergencyBar { background: #4a1518; border: 1px solid #e5484d; } #emergencyBar QLabel { color: #ffffff; }"));
    theme::rawCss(emgBar_);
    auto *v = new QVBoxLayout(emgBar_);
    v->setContentsMargins(12, 8, 10, 8);
    v->setSpacing(6);
    auto label = [](const char *name) {
        auto *l = new QLabel;
        l->setObjectName(name);
        l->setTextFormat(Qt::RichText);
        l->setWordWrap(true);
        return l;
    };
    emgTitle_ = label("emergencyTitle");
    emgInfo_ = label("emergencyInfo");
    v->addWidget(emgTitle_);
    v->addWidget(emgInfo_);
    auto *b = new QHBoxLayout;
    b->setSpacing(6);
    auto button = [&](const char *name, const QString &t) {
        auto *x = new QPushButton(t);
        x->setObjectName(name);
        x->setFocusPolicy(Qt::NoFocus);
        b->addWidget(x);
        return x;
    };
    b->addStretch(1);
    emgAckBtn_ = button("emergencyAck", TR("Nyugtázás"));
    emgOtherBtn_ = button("emergencyOther", TR("Másik műsor…"));
    emgBackBtn_ = button("emergencyBack", QString());
    emgBackBtn_->setProperty("accent", true);
    v->addLayout(b);
    connect(emgAckBtn_, &QPushButton::clicked, this, [this] {
        emergencyAck_ = true;
        elog::info(QStringLiteral("Vészhelyzet"), TR("Nyugtázva."));
        updateEmergency();
        updateEmergencyBar();
    });
    connect(emgOtherBtn_, &QPushButton::clicked, this, [this] {
        QMenu m(this);
        for (const EmergencyPlayout::List &l : emg_->lists()) {
            QAction *a = m.addAction(l.name, this, [this, id = l.id] { askEmergencyProgramme(id); });
            a->setEnabled(!emergencyPlaying() || emg_->listId() != l.id);
        }
        m.addSeparator();
        Access::free(m.addAction(TR("Beállítások…"), this, [this] { openSettingsPage(TR("Vészhelyzeti műsor")); }));
        m.exec(emgOtherBtn_->mapToGlobal(QPoint(0, emgOtherBtn_->height())));
    });
    connect(emgBackBtn_, &QPushButton::clicked, this, [this] {
        if (emergencyPlaying()) backToNormal(true);
        else askEmergencyProgramme(emgOffer_ >= 0 && EmergencyPlayout::rule(EmergencyPlayout::Cause(emgOffer_)).playlist
                                       ? EmergencyPlayout::rule(EmergencyPlayout::Cause(emgOffer_)).playlist
                                       : manualEmergencyList());
    });
    emgBar_->hide();
    return emgBar_;
}

void MainWindow::updateEmergencyBar()
{
    if (!emgBar_) return;
    const bool on = emergencyPlaying(), offer = !on && emgOffer_ >= 0 && EmergencyPlayout::enabled();
    if (emgBar_->isHidden() == (on || offer)) emgBar_->setVisible(on || offer);
    if (!on && !offer) return;
    auto set = [](QLabel *l, const QString &t) { if (l->text() != t) l->setText(t); };
    const QString cause = emergencyCauseText();
    if (on) {
        const EmergencyPlayout::Track *t = emg_->current();
        set(emgTitle_, QStringLiteral("<b>%1</b> &nbsp; %2").arg(TR("VÉSZHELYZETI MŰSOR SZÓL"), emg_->listName().toHtmlEscaped()));
        QStringList info;
        if (t) info << QStringLiteral("<b>%1</b> · %2 · −%3").arg((t->artist.isEmpty() ? t->title : t->title + QStringLiteral(" · ") + t->artist).toHtmlEscaped(),
                                                               TR("%1/%2. elem").arg(emg_->index() + 1).arg(emg_->count()), mmss(emg_->leftMs()));
        info << TR("Ok: %1, %2 óta.").arg(cause, mmss((QDateTime::currentSecsSinceEpoch() - emgSince_) * 1000));
        if (emgCause_ == EmergencyPlayout::Manual) info << TR("Addig szól, amíg vissza nem térsz a normál műsorra.");
        else if (emg_->endingAfterTrack()) info << TR("A normál műsor újra lejátszható: a szóló elem után visszatér.");
        else info << TR("Visszatér, ha a normál műsor %1 mp-ig újra lejátszható.").arg(EmergencyPlayout::readySeconds());
        set(emgInfo_, info.join(QStringLiteral("<br>")));
    } else {
        set(emgTitle_, QStringLiteral("<b>%1</b> &nbsp; %2").arg(TR("VÉSZHELYZET"), cause.toHtmlEscaped()));
        set(emgInfo_, TR("A vészhelyzeti műsor ennél az oknál nem indul magától."));
        if (EmergencyPlayout::rule(EmergencyPlayout::Cause(emgOffer_)).automatic) set(emgInfo_, TR("A vészhelyzeti műsor nem tudott elindulni; 20 mp-enként újra próbálja."));
    }
    emgAckBtn_->setVisible(on && !emergencyAck_);
    emgOtherBtn_->setVisible(emg_->lists().size() > 1);
    emgBackBtn_->setText(on ? TR("Vissza a normál műsorra") : TR("Vészhelyzeti műsor indítása"));
}

void MainWindow::openEmergencyHistory()
{
    QDialog dlg(this);
    dlg.setWindowTitle(TR("Vészhelyzetek előzménye"));
    dlg.resize(760, 420);
    auto *v = new QVBoxLayout(&dlg);
    const QVector<EmergencyPlayout::Event> all = EmergencyPlayout::history();
    auto *t = new QTableWidget(int(all.size()), 5);
    t->setHorizontalHeaderLabels({TR("Kezdés"), TR("Hossz"), TR("Ok"), TR("Műsor"), TR("Ki indította")});
    t->verticalHeader()->hide();
    t->setEditTriggers(QAbstractItemView::NoEditTriggers);
    t->setSelectionBehavior(QAbstractItemView::SelectRows);
    t->horizontalHeader()->setStretchLastSection(true);
    t->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    for (int i = 0; i < all.size(); ++i) {
        const auto &e = all[i];
        const QStringList c{eter::local(e.from).toString(QStringLiteral("yyyy. MM. dd. HH:mm:ss")), mmss((e.to - e.from) * 1000), e.cause, e.list, e.who.isEmpty() ? TR("magától") : e.who};
        for (int k = 0; k < c.size(); ++k) t->setItem(i, k, new QTableWidgetItem(c[k]));
    }
    t->setColumnWidth(0, 170);
    t->setColumnWidth(1, 70);
    t->setColumnWidth(2, 220);
    t->setColumnWidth(3, 150);
    v->addWidget(t, 1);
    if (all.isEmpty()) {
        auto *l = new QLabel(TR("Ezen a gépen még nem szólt vészhelyzeti műsor."));
        l->setObjectName("small");
        v->addWidget(l);
    }
    auto *c = new QPushButton(TR("Bezárás"));
    connect(c, &QPushButton::clicked, &dlg, &QDialog::accept);
    v->addWidget(c, 0, Qt::AlignRight);
    dlg.exec();
}

// Próba: a playlist első játszható eleme az előhallgatás kimenetén, a helyi másolatból.
bool MainWindow::previewEmergency(int listId)
{
    if (pflActive_) {
        stopPfl();
        return false;
    }
    const auto *l = emg_ ? emg_->list(listId) : nullptr;
    if (!l) return false;
    stopOtherPreviews(nullptr);
    auto &pfl = engine_.source(Engine::Pfl);
    for (const EmergencyPlayout::Track &t : l->tracks) {
        const QString copy = t.copy.isEmpty() ? QString() : EmergencyPlayout::folder() + QLatin1Char('/') + t.copy;
        std::string err;
        if (!pfl.load((!copy.isEmpty() && QFileInfo::exists(copy) ? copy : t.path).toStdString(), &err)) continue;
        pfl.setEnvelope(env::toSource(env::fromString(t.env), eter::kRate));
        if (t.cueInMs > 0) pfl.seek(t.cueInMs * eter::kRate / 1000);
        pflActive_ = true;
        pfl.play();
        pflTitle_->setText(t.title);
        return true;
    }
    return false;
}
