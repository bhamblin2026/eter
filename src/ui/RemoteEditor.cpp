#include "core/StationTime.h"
#include "RemoteEditor.h"
#include "Library.h"
#include "MixEditorPage.h"
#include "PlaylistEditorPage.h"
#include "PlaylistTable.h"
#include "ItemEditor.h"
#include "ProductionPage.h"
#include "RecorderDialog.h"
#include "SpotEditor.h"
#include "Theme.h"
#include "Widgets.h"
#include "audio/Decoder.h"
#include "audio/Engine.h"
#include "core/ErrorLog.h"
#include "i18n.h"
#include "net/AudioFetcher.h"
#include "ui/MainWindow.h"

#include "core/Secrets.h"
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QScreen>
#include <QScrollArea>
#include <QSettings>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <string>
#include <unordered_map>

#ifndef Q_OS_WIN
#include <unistd.h>
#endif

// ----------------------------------------------------------- megjegyzett állomások

QVector<RemoteTarget> RemoteTarget::saved()
{
    QSettings s;
    QVector<RemoteTarget> out;
    for (const QJsonValue &v : QJsonDocument::fromJson(s.value("remoteEditor/stations").toByteArray()).array()) {
        const QJsonObject o = v.toObject();
        RemoteTarget t;
        t.name = o.value("name").toString();
        t.host = o.value("host").toString();
        t.port = quint16(o.value("port").toInt(remote::kDefaultPort));
        t.user = o.value("user").toString();
        t.salt = QByteArray::fromBase64(o.value("salt").toString().toLatin1());
        t.key = QByteArray::fromBase64(secrets::reveal(o.value("key").toString()).toLatin1());
        t.pathFrom = o.value("from").toString();
        t.pathTo = o.value("to").toString();
        t.cacheMb = o.value("cache").toInt(5120);
        t.remember = true;
        if (!t.host.isEmpty()) out << t;
    }
    // A 0.125.0-ig használt egyetlen cím.
    if (out.isEmpty() && !s.value("remoteEditor/host").toString().isEmpty()) {
        RemoteTarget t;
        t.host = s.value("remoteEditor/host").toString();
        t.port = quint16(s.value("remoteEditor/port", remote::kDefaultPort).toInt());
        t.user = s.value("remoteEditor/user").toString();
        t.pathFrom = s.value("remoteEditor/pathFrom").toString();
        t.pathTo = s.value("remoteEditor/pathTo").toString();
        t.remember = true;
        out << t;
    }
    return out;
}

static bool sameStation(const RemoteTarget &a, const QString &host, quint16 port, const QString &user)
{
    return a.host.compare(host, Qt::CaseInsensitive) == 0 && a.port == port && a.user.compare(user, Qt::CaseInsensitive) == 0;
}

static void writeStations(const QVector<RemoteTarget> &all)
{
    QJsonArray a;
    for (const RemoteTarget &t : all)
        a.push_back(QJsonObject{{"name", t.name}, {"host", t.host}, {"port", t.port}, {"user", t.user}, {"salt", QString::fromLatin1(t.salt.toBase64())},
                                {"key", secrets::protect(QString::fromLatin1(t.key.toBase64()))}, {"from", t.pathFrom}, {"to", t.pathTo}, {"cache", t.cacheMb}});
    QSettings().setValue("remoteEditor/stations", QJsonDocument(a).toJson(QJsonDocument::Compact));
}

// A legutóbb használt kerül előre.
void RemoteTarget::save() const
{
    QVector<RemoteTarget> all = saved();
    all.erase(std::remove_if(all.begin(), all.end(), [this](const RemoteTarget &t) { return sameStation(t, host, port, user); }), all.end());
    all.prepend(*this);
    writeStations(all.mid(0, 20));
}

void RemoteTarget::forget(const QString &host, quint16 port, const QString &user)
{
    QVector<RemoteTarget> all = saved();
    all.erase(std::remove_if(all.begin(), all.end(), [&](const RemoteTarget &t) { return sameStation(t, host, port, user); }), all.end());
    writeStations(all);
}

// ----------------------------------------------------------- csatlakozás

RemoteConnectDialog::RemoteConnectDialog(QWidget *parent) : QDialog(parent), saved_(RemoteTarget::saved())
{
    setWindowTitle(TR("Csatlakozás a playouthoz"));
    setMinimumWidth(560);
    auto *v = new QVBoxLayout(this);
    v->setSpacing(10);
    auto *f = new QFormLayout;
    f->setHorizontalSpacing(14);
    f->setVerticalSpacing(8);
    station_ = new QComboBox;
    for (const RemoteTarget &t : std::as_const(saved_))
        station_->addItem(QStringLiteral("%1 (%2%3)").arg(t.name.isEmpty() ? t.host : t.name, t.user.isEmpty() ? QString() : t.user + QLatin1Char('@'), t.host));
    station_->addItem(TR("Új állomás…"));
    host_ = new QLineEdit;
    host_->setPlaceholderText(TR("például 192.168.1.20"));
    port_ = new QSpinBox;
    port_->setRange(1, 65535);
    user_ = new QLineEdit;
    user_->setPlaceholderText(TR("üresen: az alap jelszó"));
    password_ = new QLineEdit;
    password_->setEchoMode(QLineEdit::Password);
    auto *addr = new QHBoxLayout;
    addr->addWidget(host_, 1);
    addr->addWidget(port_);
    f->addRow(TR("Állomás"), station_);
    f->addRow(TR("Cím és port"), addr);
    f->addRow(TR("Felhasználó"), user_);
    f->addRow(TR("Jelszó"), password_);
    v->addLayout(f);
    remember_ = new QCheckBox(TR("Állomás megjegyzése (a jelszó helyett csak kulcs tárolódik)"));
    remember_->setChecked(true);
    v->addWidget(remember_);
    auto *cap = new QLabel(TR("HANGFÁJLOK"));
    cap->setObjectName("caption");
    v->addWidget(cap);
    viaNet_ = new QRadioButton(TR("A playoutról, a kapcsolaton át (nem kell megosztott mappa)"));
    viaFolder_ = new QRadioButton(TR("Közös mappából, ahogy eddig (ami ott nincs meg, az a kapcsolaton át jön)"));
    v->addWidget(viaNet_);
    v->addWidget(viaFolder_);
    folderBox_ = new QWidget;
    auto *ff = new QFormLayout(folderBox_);
    ff->setContentsMargins(24, 0, 0, 0);
    from_ = new QLineEdit;
    from_->setPlaceholderText(TR("például D:\\Zene vagy /srv/zene"));
    to_ = new QLineEdit;
    to_->setPlaceholderText(TR("például smb://radio/Zene, \\\\radio\\Zene vagy /mnt/zene"));
    ff->addRow(TR("Hangfájlok a playout gépen"), from_);
    ff->addRow(TR("Ugyanez ezen a gépen"), to_);
    v->addWidget(folderBox_);
    auto *cf = new QFormLayout;
    cache_ = new QSpinBox;
    cache_->setRange(1, 500);
    cache_->setSuffix(QStringLiteral(" GB"));
    cache_->setToolTip(TR("A letöltött hangfájlok legfeljebb ennyi helyet foglalnak ezen a gépen; a legrégebben használtak törlődnek."));
    cf->addRow(TR("Helyi tár legfeljebb"), cache_);
    v->addLayout(cf);
    finger_ = new QLabel;
    finger_->setObjectName("small");
    finger_->setWordWrap(true);
    finger_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(finger_);
    v->addStretch(1);
    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    buttons->button(QDialogButtonBox::Ok)->setText(TR("Csatlakozás"));
    buttons->button(QDialogButtonBox::Ok)->setProperty("accent", true);
    buttons->button(QDialogButtonBox::Cancel)->setText(TR("Mégse"));
    auto *forget = buttons->addButton(TR("Állomás elfelejtése"), QDialogButtonBox::ResetRole);
    v->addWidget(buttons);
    connect(forget, &QPushButton::clicked, this, [this] {
        const int i = station_->currentIndex();
        if (i < 0 || i >= saved_.size()) return;
        RemoteTarget::forget(saved_[i].host, saved_[i].port, saved_[i].user);
        saved_.removeAt(i);
        station_->removeItem(i);
    });
    connect(station_, &QComboBox::currentIndexChanged, this, [this, forget](int i) {
        load(i);
        forget->setEnabled(i >= 0 && i < saved_.size());
    });
    connect(viaFolder_, &QRadioButton::toggled, this, &RemoteConnectDialog::updateState);
    for (QLineEdit *e : {host_, user_}) connect(e, &QLineEdit::textChanged, this, &RemoteConnectDialog::updateState);
    connect(port_, &QSpinBox::valueChanged, this, &RemoteConnectDialog::updateState);
    connect(buttons, &QDialogButtonBox::accepted, this, [this] {
        if (host_->text().trimmed().isEmpty()) {
            QMessageBox::warning(this, TR("Csatlakozás a playouthoz"), TR("Add meg a playout gép címét (IP-címét)."));
            host_->setFocus();
            return;
        }
        const RemoteTarget t = target();
        if (t.password.isEmpty() && t.key.isEmpty()) {
            // Jelszó nélkül meg sem próbál csatlakozni: a playout úgyis elutasítaná.
            QMessageBox::warning(this, TR("Csatlakozás a playouthoz"),
                                 TR("Add meg a távoli szerkesztés jelszavát. A jelszót a playout gépen, a Beállítások → "
                                    "Hálózat lapon lehet megadni."));
            password_->setFocus();
            return;
        }
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    station_->setCurrentIndex(0);
    load(0);
    forget->setEnabled(!saved_.isEmpty());
    (host_->text().isEmpty() ? host_ : password_)->setFocus();
}

void RemoteConnectDialog::load(int i)
{
    const RemoteTarget t = i >= 0 && i < saved_.size() ? saved_[i] : RemoteTarget();
    host_->setText(t.host);
    port_->setValue(t.port);
    user_->setText(t.user);
    password_->clear();
    from_->setText(t.pathFrom);
    to_->setText(t.pathTo);
    cache_->setValue(std::max(1, t.cacheMb / 1024));
    (t.pathFrom.isEmpty() ? viaNet_ : viaFolder_)->setChecked(true);
    updateState();
}

void RemoteConnectDialog::updateState()
{
    folderBox_->setVisible(viaFolder_->isChecked());
    const RemoteTarget t = target();
    password_->setPlaceholderText(t.key.isEmpty() ? QString() : TR("megjegyezve (üresen hagyható)"));
    const QString fp = QSettings().value(QStringLiteral("remotePins/%1_%2").arg(t.host.toLower()).arg(t.port)).toString();
    finger_->setText(fp.isEmpty() ? TR("A kapcsolat titkosított. Első csatlakozás után az állomás ujjlenyomata fent, az állapotsorban látszik: vesd össze a playouton láthatóval (Beállítások → Hálózat).")
                                  : TR("A kapcsolat titkosított. Az állomás ujjlenyomata: %1").arg(fp));
}

RemoteTarget RemoteConnectDialog::target() const
{
    RemoteTarget t;
    t.host = host_->text().trimmed();
    t.port = quint16(port_->value());
    t.user = user_->text().trimmed();
    t.password = password_->text();
    for (const RemoteTarget &s : saved_)
        if (sameStation(s, t.host, t.port, t.user)) {
            t.name = s.name;
            if (t.password.isEmpty()) {
                t.salt = s.salt;
                t.key = s.key;
            }
        }
    t.remember = remember_->isChecked();
    if (viaFolder_->isChecked()) {
        t.pathFrom = from_->text().trimmed();
        t.pathTo = to_->text().trimmed();
    }
    t.cacheMb = cache_->value() * 1024;
    return t;
}

// ----------------------------------------------------------- mi szól a stúdióban

RemoteNowPanel::RemoteNowPanel(QWidget *parent) : QWidget(parent)
{
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(8, 8, 8, 10);
    v->setSpacing(10);
    auto *row = new QHBoxLayout;
    row->setSpacing(8);
    for (int i = 0; i < 3; ++i) {
        Box &b = box_[i];
        b.frame = new QFrame;
        auto *h = new QHBoxLayout(b.frame);
        h->setContentsMargins(10, 6, 10, 6);
        h->setSpacing(10);
        b.letter = new QLabel(QString(QChar('A' + i)));
        b.letter->setAlignment(Qt::AlignCenter);
        b.letter->setFixedSize(26, 26);
        auto *t = new QVBoxLayout;
        t->setSpacing(1);
        b.state = new QLabel;
        b.title = new ElideLabel(QString());
        t->addWidget(b.state);
        t->addWidget(b.title);
        b.time = new QLabel;
        h->addWidget(b.letter);
        h->addLayout(t, 1);
        h->addWidget(b.time);
        auto button = [&](const QString &text, const QString &tip, const char *cmd) {
            auto *k = new QToolButton;
            k->setText(text);
            k->setToolTip(tip.arg(QChar('A' + i)));
            k->setAccessibleName(tip.arg(QChar('A' + i)));
            k->setFocusPolicy(Qt::NoFocus);
            k->hide();
            connect(k, &QToolButton::clicked, this, [this, i, cmd] { emit command(i, QLatin1String(cmd)); });
            h->addWidget(k);
            return k;
        };
        b.play = button(QStringLiteral("▶"), TR("%1 lejátszó: indítás a stúdióban"), "play");
        b.fade = button(QStringLiteral("◣"), TR("%1 lejátszó: kiúsztatás a stúdióban"), "fade");
        b.cue = button(QStringLiteral("CUE"), TR("%1 lejátszó: vissza a kezdőpontra"), "cue");
        row->addWidget(b.frame, 1);
    }
    v->addLayout(row);
    auto *big = new QHBoxLayout;
    title_ = new ElideLabel(QString());
    left_ = new QLabel;
    title_->setStyleSheet(QStringLiteral("font-size: 20px; font-weight: 600;"));
    left_->setStyleSheet(QStringLiteral("font-size: 26px; font-weight: 700; color: %1;").arg(theme::amber.name()));
    big->setContentsMargins(4, 0, 4, 0);
    big->addWidget(title_, 1);
    big->addWidget(left_);
    v->addLayout(big);
    bar_ = new QProgressBar;
    bar_->setRange(0, 1000);
    bar_->setTextVisible(false);
    bar_->setFixedHeight(8);
    v->addWidget(bar_);
    timer_ = new QTimer(this);
    timer_->setInterval(200);
    connect(timer_, &QTimer::timeout, this, &RemoteNowPanel::tick);
    setPlayers({});
}

static QString clockText(qint64 ms)
{
    const qint64 s = std::max<qint64>(0, ms) / 1000;
    return s >= 3600 ? QStringLiteral("%1:%2:%3").arg(s / 3600).arg(s / 60 % 60, 2, 10, QLatin1Char('0')).arg(s % 60, 2, 10, QLatin1Char('0'))
                     : QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

void RemoteNowPanel::setPlayers(const QHash<int, Slot> &players)
{
    players_ = players;
    since_.restart();
    main_ = -1;
    for (int i = 0; i < 3; ++i) {
        const bool has = players_.contains(i);
        const Slot s = players_.value(i);
        const bool playing = s.state == QLatin1String("playing");
        if (playing && (main_ < 0 || !s.leaving)) main_ = i;
        const QString color = !has ? QStringLiteral("#8a93a0") : playing ? theme::amber.name() : s.loaded ? theme::green.name() : theme::blue.name();
        const QString text = !has ? TR("ÜRES") : playing ? (s.leaving ? TR("KIÚSZIK") : TR("ADÁSBAN")) : s.loaded ? TR("BETÖLTVE") : TR("KÉSZENLÉT");
        Box &b = box_[i];
        b.state->setText(text);
        b.state->setStyleSheet(QStringLiteral("font-size: 11px; font-weight: 700; color: %1;").arg(color));
        b.letter->setStyleSheet(QStringLiteral("border: 1px solid %1; border-radius: 5px; font-weight: 700; color: %2; background: %3;")
                                    .arg(color, playing ? QStringLiteral("#121418") : color, playing ? color : QStringLiteral("transparent")));
        b.frame->setStyleSheet(QStringLiteral("QFrame { background: #23272f; border: 1px solid %1; border-radius: 4px; } QLabel { border: 0; background: transparent; }")
                                   .arg(playing ? color : QStringLiteral("#2f3541")));
        b.title->setText(s.title);
    }
    title_->setText(main_ >= 0 ? players_[main_].title : TR("Most nem szól semmi."));
    tick();
    updateButtons();
    if (main_ >= 0) timer_->start();
    else timer_->stop();
}

void RemoteNowPanel::setControls(bool visible, bool enabled)
{
    controls_ = enabled;
    for (Box &b : box_)
        for (QToolButton *k : {b.play, b.fade, b.cue}) k->setVisible(visible);
    updateButtons();
}

void RemoteNowPanel::updateButtons()
{
    for (int i = 0; i < 3; ++i) {
        const bool has = players_.contains(i), playing = has && players_[i].state == QLatin1String("playing");
        box_[i].play->setEnabled(controls_ && has && !playing);
        box_[i].cue->setEnabled(controls_ && has && !playing);
        box_[i].fade->setEnabled(controls_ && playing && !players_[i].leaving);
    }
}

void RemoteNowPanel::setOnline(bool on)
{
    if (!on) setPlayers({});
    if (!on) title_->setText(TR("Nincs kapcsolat a playouttal."));
}

void RemoteNowPanel::tick()
{
    for (int i = 0; i < 3; ++i) {
        if (!players_.contains(i)) {
            box_[i].time->clear();
            continue;
        }
        const Slot &s = players_[i];
        const bool playing = s.state == QLatin1String("playing");
        const qint64 left = s.durMs - s.posMs - (playing ? since_.elapsed() : 0);
        box_[i].time->setText(playing ? QStringLiteral("−") + clockText(left) : clockText(s.durMs));
        if (i == main_) {
            left_->setText(QStringLiteral("−") + clockText(left));
            bar_->setValue(s.durMs > 0 ? int(std::clamp<qint64>((s.durMs - left) * 1000 / s.durMs, 0, 1000)) : 0);
        }
    }
    if (main_ < 0) {
        left_->clear();
        bar_->setValue(0);
    }
}

// --------------------------------------------------------------- ablak

static const char *kStateText(const QString &s)
{
    if (s == QLatin1String("playing")) return "ADÁSBAN";
    if (s == QLatin1String("cued")) return "KÉSZENLÉT";
    if (s == QLatin1String("played")) return "lejátszva";
    if (s == QLatin1String("skipped")) return "kihagyva";
    if (s == QLatin1String("failed")) return "hibás fájl";
    return "";
}


// Csak kérdez, nem módosít: az állapotsor nem jelzi.
static bool readOnlyOp(const QString &op)
{
    static const QStringList l{QStringLiteral("days"), QStringLiteral("log"), QStringLiteral("hourCopy"), QStringLiteral("requests"), QStringLiteral("adCounts"),
                               QStringLiteral("adBlocks"), QStringLiteral("adPlays"), QStringLiteral("adScheduled"), QStringLiteral("carts"), QStringLiteral("live")};
    return l.contains(op);
}

RemoteEditorWindow::RemoteEditorWindow(Database *mirror, eter::Engine *engine, QWidget *parent)
    : QMainWindow(parent), db_(mirror), engine_(engine), client_(new remote::Client(this)), mirror_(new remsync::Mirror(mirror, client_, this)),
      fetcher_(new AudioFetcher(mirror, client_, this))
{
    setWindowTitle(TR("Éter – távoli szerkesztő"));
    setWindowIcon(theme::appIcon());
    // Az indulási méret a kijelzőhöz igazodik (13"-os laptopon a 1440 × 900 nem fér el a menüsor és a Dock mellett).
    {
        QSize want(1440, 900);
        if (const QScreen *sc = QGuiApplication::primaryScreen()) {
            const QSize av = sc->availableGeometry().size();
            want = want.boundedTo(QSize(av.width() - 24, av.height() - 48));
        }
        resize(want);
    }
    client_->setStrictIdentity(true);
    client_->setKeepAlive(true);
    if (QString err; !mirror_->prepare(&err)) elog::error(QStringLiteral("Távoli kapcsolat"), QStringLiteral("A másolat nem figyelhető: %1").arg(err));
    mirror_->setPathMapper([this](int id, const QString &p) { return mapPath(id, p); });
    fetcher_->setRemotePath([this](int id) { return mirror_->remotePath(id); });
    fetcher_->setRelocate([this](int id, const QString &path) { mirror_->setLocalPath(id, path); });

    auto *central = new QWidget;
    auto *root = new QVBoxLayout(central);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Felső sáv: a lapok, jobbra az üzemmód és a playout órája
    auto *top = new QFrame;
    top->setObjectName("panelHeader");
    auto *tl = new QHBoxLayout(top);
    tl->setContentsMargins(12, 6, 12, 6);
    tl->setSpacing(6);
    auto *logo = new QLabel(QStringLiteral("Éter"));
    logo->setStyleSheet(QStringLiteral("font-weight: 700; font-size: 16px; color: %1;").arg(theme::amber.name()));
    auto *what = new QLabel(TR("távoli szerkesztő"));
    what->setObjectName("small");
    tl->addWidget(logo);
    tl->addWidget(what);
    tl->addSpacing(12);
    tabs_ = new QButtonGroup(this);
    const QString names[] = {TR("Vezérlőterem"), TR("Produkció"), TR("Mix editor"), TR("Napló"), TR("Reklám"), TR("Kérések"), TR("Beállítások")};
    for (int i : {int(Control), int(Schedule), int(Production), int(Ads), int(Mix), int(Requests), int(Settings)}) {
        auto *b = new QPushButton(names[i]);
        b->setCheckable(true);
        b->setProperty("remoteTab", true);
        b->setStyleSheet(QStringLiteral("QPushButton { background: transparent; border: 0; border-bottom: 3px solid transparent; border-radius: 0; padding: 6px 12px; font-weight: 600; color: #b7beca; }"
                                        "QPushButton:hover { color: #ffffff; } QPushButton:focus { color: #ffffff; border-bottom-color: #5c6675; }"
                                        "QPushButton:checked { color: #ffffff; border-bottom-color: %1; }").arg(theme::amber.name()));
        tabs_->addButton(b, i);
        tl->addWidget(b);
    }
    tabs_->button(0)->setChecked(true);
    tl->addStretch(1);
    mode_ = new QLabel;
    mode_->setObjectName("small");
    clock_ = new QLabel;
    clock_->setStyleSheet(QStringLiteral("font-size: 18px; font-weight: 700;"));
    tl->addWidget(mode_);
    tl->addSpacing(8);
    tl->addWidget(clock_);
    root->addWidget(top);

    // A kapcsolat állapota
    bannerBar_ = new QFrame;
    auto *bl = new QHBoxLayout(bannerBar_);
    bl->setContentsMargins(14, 6, 12, 6);
    bl->setSpacing(12);
    banner_ = new QLabel;
    banner_->setTextFormat(Qt::PlainText);
    banner_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    others_ = new QLabel;
    others_->setTextFormat(Qt::PlainText);
    pending_ = new QLabel;
    pending_->hide();
    retryNow_ = new QPushButton(TR("Újra most"));
    retryNow_->hide();
    reconnect_ = new QPushButton(TR("Csatlakozás…"));
    bl->addWidget(banner_, 1);
    bl->addWidget(others_);
    bl->addWidget(pending_);
    bl->addWidget(retryNow_);
    bl->addWidget(reconnect_);
    root->addWidget(bannerBar_);

    auto *body = new QWidget;
    auto *bv = new QVBoxLayout(body);
    bv->setContentsMargins(8, 8, 8, 8);
    bv->setSpacing(8);
    root->addWidget(body, 1);
    warning_ = new QLabel;
    warning_->setWordWrap(true);
    warning_->setTextFormat(Qt::PlainText);
    warning_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    warning_->setStyleSheet(QStringLiteral("background: #3a2c10; color: #ffd58a; border: 1px solid #f5a524; border-radius: 4px; padding: 8px 12px;"));
    warning_->hide();
    bv->addWidget(warning_);
    // Ütközés a Naplóban: nem állítja meg a munkát, a döntésig ott marad.
    conflictBar_ = new QFrame;
    conflictBar_->setObjectName("conflictBar");
    conflictBar_->setStyleSheet(QStringLiteral("#conflictBar { background: #3a2c10; border: 1px solid #f5a524; border-radius: 4px; } #conflictBar QLabel { color: #ffd58a; }"));
    auto *cl = new QHBoxLayout(conflictBar_);
    cl->setContentsMargins(12, 6, 8, 6);
    conflictText_ = new QLabel;
    conflictText_->setWordWrap(true);
    conflictText_->setTextFormat(Qt::PlainText);
    auto *theirs = new QPushButton(TR("Az övé marad"));
    auto *mine = new QPushButton(TR("Az enyém kerüljön be"));
    auto *compare = new QPushButton(TR("Összehasonlítás…"));
    cl->addWidget(conflictText_, 1);
    cl->addWidget(theirs);
    cl->addWidget(mine);
    cl->addWidget(compare);
    connect(theirs, &QPushButton::clicked, this, [this] { answerConflict(false); });
    connect(mine, &QPushButton::clicked, this, [this] { answerConflict(true); });
    connect(compare, &QPushButton::clicked, this, &RemoteEditorWindow::compareConflict);
    conflictBar_->hide();
    bv->addWidget(conflictBar_);
    stack_ = new QStackedWidget;
    bv->addWidget(stack_, 1);
    stack_->addWidget(buildControl());
    prod_ = new ProductionPage(db_, engine_, [this] { return mirror_->missing(); });
    stack_->addWidget(prod_);
    mix_ = new MixEditorPage(db_, engine_);
    mix_->setRemoteMode(true);
    // A Mix editor magában ~1190 px szélesség kell: keskeny kijelzőn görgethető, az ablak így nem nő a képernyőnél nagyobbra.
    auto *mixScroll = new QScrollArea;
    mixScroll->setFrameShape(QFrame::NoFrame);
    mixScroll->setWidgetResizable(true);
    mixScroll->setWidget(mix_);
    stack_->addWidget(mixScroll);
    stack_->addWidget(buildSchedule());
    buildAdsAndRequests();
    stack_->addWidget(buildSettings());
    setCentralWidget(central);
    status_ = new QLabel;
    statusBar()->addWidget(status_, 1);
    connect(tabs_, &QButtonGroup::idClicked, this, &RemoteEditorWindow::showPage);

    connect(mix_, &MixEditorPage::previewStarting, this, [this] { stopOtherPreviews(mix_); });
    mix_->setAudioProvider([this](const Item &it) {
        if (!it.hasAudioFile() || fetcher_->ready(it.id, it.path)) return true;
        // A várakozó párok hangja előre lejön; az első szerkesztéskor a hullámforma így már itt van.
        fetcher_->fetch(it.id, [this, id = it.id](bool ok, const QString &) { if (ok) QTimer::singleShot(0, this, [this, id] { mix_->fileArrived(id); }); }, true);
        return false;
    });
    setupProduction();

    retry_ = new QTimer(this);
    retry_->setInterval(3000);
    auto again = [this] {
        client_->setKeyCache(target_.salt, target_.key);
        client_->connectTo(target_.host, target_.port, target_.user, target_.password);
    };
    connect(retry_, &QTimer::timeout, this, again);
    connect(retryNow_, &QPushButton::clicked, this, again);
    clockTimer_ = new QTimer(this);
    clockTimer_->setInterval(250);
    connect(clockTimer_, &QTimer::timeout, this, [this] {
        clock_->setText(online_ ? eter::now().toString(QStringLiteral("HH:mm:ss")) + eter::foldMark(eter::now()) : QStringLiteral("--:--:--"));
        if (playlistView_ == 2 && online_ && onAirRow()) table_->viewport()->update();      // a kártya haladássávja
    });
    clockTimer_->start();

    connect(reconnect_, &QPushButton::clicked, this, &RemoteEditorWindow::openConnectDialog);
    connect(client_, &remote::Client::loggedIn, this, [this](const QString &version) {
        const QJsonObject info = client_->info();
        if (info.value("schema").toInt() != Database::kSchemaVersion) {
            client_->disconnectFromHost();
            retry_->stop();
            setOnline(false, TR("A playout más verziójú (%1) – frissítsd mindkét gépen az Étert.").arg(version));
            return;
        }
        lastState_ = QJsonObject();
        pendingOps_.clear();
        everConnected_ = true;
        retry_->stop();
        station_ = info.value("station").toString();
        setWindowTitle(TR("Éter – távoli szerkesztő · %1").arg(station_.isEmpty() ? target_.host : station_));
        // Innen a jelszó helyett a kulcs is elég (újracsatlakozás, megjegyzett állomás).
        target_.name = station_;
        target_.salt = client_->lastSalt();
        target_.key = client_->lastKey();
        target_.password.clear();
        if (target_.remember) target_.save();
        else RemoteTarget::forget(target_.host, target_.port, target_.user);
        fetcher_->setStation(client_->fingerprint());
        fetcher_->setLimitMb(target_.cacheMb);
        setOnline(true, QString());
        applyPerms();
        copyShown_ = false;
        mirror_->online();
    });
    connect(client_, &remote::Client::identityChanged, this, [this](const QString &before, const QString &now) {
        identityWas_ = before;
        identityNow_ = now;
    });
    connect(client_, &remote::Client::failed, this, [this](const QString &reason) {
        if (!identityNow_.isEmpty()) {
            // Másik gép válaszol ezen a címen, vagy újratelepítették a playoutot: a felhasználó dönt.
            const QString now = std::exchange(identityNow_, QString());
            retry_->stop();
            setOnline(false, reason);
            QTimer::singleShot(0, this, [this, now] {
                if (QMessageBox::warning(this, TR("Megváltozott az állomás ujjlenyomata"),
                                         TR("Ezen a címen eddig ez az állomás volt: %1\nMost ez válaszol: %2\n\nHa a playoutot újratelepítették vagy másik gépre költözött, "
                                            "az új ujjlenyomat a playouton a Beállítások → Hálózat lapon látható. Csak akkor folytasd, ha egyezik.").arg(identityWas_, now),
                                         QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes)
                    return;
                client_->acceptIdentity(target_.host, target_.port, now);
                retry_->start();
                client_->setKeyCache(target_.salt, target_.key);
                client_->connectTo(target_.host, target_.port, target_.user, target_.password);
            });
            return;
        }
        if (everConnected_ && !retry_->isActive()) retry_->start();
        setOnline(false, everConnected_ ? TR("Újracsatlakozás… (%1)").arg(reason) : reason);
    });
    connect(client_, &remote::Client::lost, this, [this](const QString &reason) {
        mirror_->offline();
        setOnline(false, TR("Újracsatlakozás… (%1)").arg(reason));
        retry_->start();
        // A félbemaradt feltöltések elvesznek (a playout törli a darabjaikat); a Produkció új hangjai újraindulnak.
        const QVector<UploadJob> jobs = std::exchange(uploads_, {});
        bool told = false;
        for (const UploadJob &j : jobs) {
            if (j.done) j.done(0);
            if (j.fileDone) j.fileDone({}, TR("nincs kapcsolat"));
            told = told || !j.fileOnly;
        }
        if (told) say(TR("A feltöltés megszakadt a kapcsolattal együtt."), 10000);
        callbacks_.clear();
        pendingOps_.clear();
        fetcher_->dropped();
        emit connectionLost();
    });
    connect(client_, &remote::Client::message, this, &RemoteEditorWindow::onMessage);
    connect(client_, &remote::Client::pinged, this, [this] { updateBanner(); });

    connect(mirror_, &remsync::Mirror::copied, this, &RemoteEditorWindow::copyArrived);
    connect(mirror_, &remsync::Mirror::copyProgress, this, [this](int rows) {
        if (!mirror_->ready() || copyShown_) status_->setText(TR("A hangtár másolása: %1 sor…").arg(rows));
        copyShown_ = true;
    });
    connect(mirror_, &remsync::Mirror::applied, this, [this] {
        rebuildGains();
        if (mix_) mix_->reloadSmartMix();
    });
    connect(mirror_, &remsync::Mirror::pendingChanged, this, [this](int n) {
        pending_->setText(TR("%1 módosítás vár elküldésre").arg(n));
        if (!online_) pending_->setVisible(n > 0);
        // Kapcsolattal rendszerint egy pillanat: csak akkor látszik, ha megakad.
        else if (n == 0) pending_->hide();
        else QTimer::singleShot(1500, this, [this] { pending_->setVisible(mirror_->pending() > 0); });
        prod_->placeChanged();
    });
    connect(mirror_, &remsync::Mirror::refused, this, [this](const QString &why) {
        say(TR("A playout elutasította: %1").arg(why), 12000);
        elog::warning(QStringLiteral("Távoli kapcsolat"), QStringLiteral("A playout elutasította: %1").arg(why));
    });
    connect(mirror_, &remsync::Mirror::conflict, this, [this](const remsync::Mirror::Conflict &c) { QTimer::singleShot(0, this, [this, c] { askConflict(c); }); });
    connect(mirror_, &remsync::Mirror::changedElsewhere, this, &RemoteEditorWindow::changedElsewhere);
    connect(fetcher_, &AudioFetcher::progress, this, [this](int id, int percent) {
        if (percent < 0) downloading_.remove(id);
        else downloading_[id] = percent;
        prod_->placeChanged();
    });

    // Az élő playlist átmenetei külön kérésben mennek; az elemek adatait a mirror_ viszi.
    db_->remoteHook = [this](const QString &op, const QJsonObject &args) { send(op, args); };
    connect(mix_, &MixEditorPage::overlayEdited, this, [this](int entryId, bool on, qint64 offsetMs, double duckDb) {
        send(QStringLiteral("overlay"), QJsonObject{{"entry", entryId}, {"on", on}, {"offset", offsetMs}, {"duck", duckDb}});
    });
    connect(mix_, &MixEditorPage::mixSaved, this, [this](const QVector<int> &) {
        rebuildPairs();
        mirror_->flushSoon();
    });
    connect(mix_, &MixEditorPage::message, this, [this](const QString &t) { say(t); });

    setOnline(false, TR("Nincs kapcsolat."));
}

RemoteEditorWindow::~RemoteEditorWindow() { eter::Source::setGainLookup({}); }

QWidget *RemoteEditorWindow::buildControl()
{
    auto *page = new QWidget;
    auto *v = new QVBoxLayout(page);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(8);
    auto panel = [](const QString &title, const QString &hint, QWidget *body, QWidget *tools = nullptr) {
        auto *f = new QFrame;
        f->setObjectName("panel");
        auto *l = new QVBoxLayout(f);
        l->setContentsMargins(1, 1, 1, 1);
        l->setSpacing(0);
        auto *head = new QFrame;
        head->setObjectName("panelHeader");
        auto *h = new QHBoxLayout(head);
        h->setContentsMargins(12, 8, 12, 8);
        auto *t = new QLabel(title);
        t->setObjectName("panelTitle");
        auto *i = new QLabel(hint);
        i->setObjectName("small");
        h->addWidget(t);
        h->addStretch(1);
        h->addWidget(i);
        if (tools) h->addWidget(tools);
        l->addWidget(head);
        l->addWidget(body, 1);
        return f;
    };
    now_ = new RemoteNowPanel;
    auto *onAir = new QWidget;
    auto *ov = new QVBoxLayout(onAir);
    ov->setContentsMargins(0, 0, 0, 0);
    ov->setSpacing(0);
    ov->addWidget(now_);
    ov->addWidget(buildLive());
    v->addWidget(panel(TR("Mi szól a stúdióban"), QString(), onAir));

    table_ = new PlaylistTable;
    table_->setColumnCount(4);
    table_->setHorizontalHeaderLabels({TR("Kezdés"), TR("Cím"), TR("Hossz"), TR("Állapot")});
    table_->verticalHeader()->hide();
    table_->verticalHeader()->setDefaultSectionSize(30);
    table_->setShowGrid(false);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setFrameShape(QFrame::NoFrame);
    table_->setContextMenuPolicy(Qt::CustomContextMenu);
    table_->setWordWrap(false);
    auto *hh = table_->horizontalHeader();
    hh->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    hh->setHighlightSections(false);
    hh->setSectionResizeMode(1, QHeaderView::Stretch);
    table_->setColumnWidth(0, 72);
    table_->setColumnWidth(2, 50);
    table_->setColumnWidth(3, 150);
    makeColumnsResizable(table_, QStringLiteral("remoteEditor"));
    // A playout hangtára: innen húzható elem a playlistbe; ide (vagy a playlistbe) ejtett fájl feltöltésre kerül.
    library_ = new LibraryPanel(db_);
    library_->setRemoteMode(true);
    auto *libFoot = new QFrame;
    libFoot->setObjectName("panelFooter");
    auto *lf = new QHBoxLayout(libFoot);
    lf->setContentsMargins(10, 6, 10, 6);
    auto *uploadBtn = new QPushButton(TR("Feltöltés a playoutra…"));
    uploadBtn->setObjectName("uploadButton");
    uploadBtn->setToolTip(TR("Hangfájlok feltöltése erről a gépről a playout hangtárába"));
    auto *libHint = new QLabel(TR("dupla kattintás vagy húzás: a playlistbe"));
    libHint->setObjectName("small");
    lf->addWidget(uploadBtn);
    lf->addStretch(1);
    lf->addWidget(libHint);
    library_->setFooter(libFoot);
    auto *split = new QSplitter(Qt::Horizontal);
    split->setHandleWidth(8);
    split->setChildrenCollapsible(false);
    split->addWidget(panel(TR("Playlist a playouton"), TR("húzással átrendezhető · jobb gomb: műveletek"), table_, buildViewSwitch()));
    setPlaylistView(QSettings().value(QStringLiteral("remote/playlistView"), 1).toInt());
    split->addWidget(library_);
    split->setStretchFactor(0, 5);
    split->setStretchFactor(1, 4);
    split->setSizes({790, 630});
    v->addWidget(split, 1);

    connect(uploadBtn, &QPushButton::clicked, this, [this] {
        const QStringList files = QFileDialog::getOpenFileNames(this, TR("Feltöltés a playoutra"), QSettings().value("ui/lastDir").toString(),
                                                                TR("Hangfájlok (*.%1);;Minden fájl (*)").arg(audioExtensions().join(" *.")));
        if (files.isEmpty()) return;
        QSettings().setValue("ui/lastDir", QFileInfo(files.first()).absolutePath());
        uploadPaths(files, -1);
    });
    connect(library_, &LibraryPanel::filesDropped, this, [this](const QStringList &paths) { uploadPaths(paths, -1); });
    connect(library_, &LibraryPanel::addToPlaylist, this, [this](const QVector<int> &ids) { requestInsert(ids, 0); });
    connect(library_, &LibraryPanel::previewRequested, this, &RemoteEditorWindow::previewLibraryItem);
    connect(library_, &LibraryPanel::message, this, [this](const QString &t) { say(t); });
    connect(table_, &PlaylistTable::itemsDropped, this, [this](const QVector<int> &ids, int at) {
        requestInsert(ids, at >= 0 && at < rows_.size() ? rows_[at].entry.id : 0);
    });
    connect(table_, &PlaylistTable::pathsDropped, this, [this](const QStringList &paths, int at) {
        uploadPaths(paths, at >= 0 && at < rows_.size() ? rows_[at].entry.id : 0);
    });
    connect(table_, &PlaylistTable::rowMoved, this, [this](int from, int to) {
        if (from < 0 || from >= rows_.size()) return;
        requestMove(rows_[from].entry.id, to < rows_.size() ? rows_[to].entry.id : 0);
    });
    connect(table_, &PlaylistTable::deletePressed, this, [this] {
        if (!client_->can(QStringLiteral("delete"))) return;
        const int r = table_->currentRow();
        if (r >= 0 && r < rows_.size()) requestRemove(rows_[r].entry.id);
    });
    connect(table_, &QWidget::customContextMenuRequested, this, &RemoteEditorWindow::contextMenu);
    connect(table_, &QTableWidget::cellClicked, this, [this](int r, int) {
        // A sor és az utána következő elem átmenete a Mix editorban.
        if (r < 0 || r >= rows_.size() || !live(r)) return;
        for (int j = r + 1; j < rows_.size(); ++j)
            if (live(j) && !overlayActive(j)) {
                mix_->selectEntries(rows_[r].entry.id, rows_[j].entry.id);
                return;
            }
    });
    return page;
}

void RemoteEditorWindow::showPage(int page)
{
    if (page < 0 || page >= stack_->count() || !tabs_->button(page)->isVisibleTo(this)) return;
    tabs_->button(page)->setChecked(true);
    stack_->setCurrentIndex(page);
}

void RemoteEditorWindow::say(const QString &text, int ms) { statusBar()->showMessage(text, ms); }

void RemoteEditorWindow::closeEvent(QCloseEvent *e)
{
    for (QWidget *d : {static_cast<QWidget *>(spotEditor_.data()), static_cast<QWidget *>(itemEditor_.data()), static_cast<QWidget *>(recorder_.data())})
        if (d && !d->close()) {                       // mentetlen adat: a felhasználó maradt
            e->ignore();
            return;
        }
    if (const int n = mirror_->ready() ? mirror_->pending() : 0; n > 0
        && QMessageBox::question(this, TR("Távoli szerkesztő"), TR("%1 módosítás még nem jutott el a playoutra. Ha most kilépsz, elvész. Kilépsz?").arg(n),
                                 QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes) {
        e->ignore();
        return;
    }
    mix_->stopPreview();
    db_->remoteHook = nullptr;
    retry_->stop();
    client_->disconnectFromHost();
    QMainWindow::closeEvent(e);
    // A szerkesztő ablak bezárása mindig kilépés, akkor is, ha valami (párbeszédablak, kapcsolat) még nyitva maradt.
    if (e->isAccepted()) QTimer::singleShot(0, qApp, &QCoreApplication::quit);
}

void RemoteEditorWindow::openConnectDialog()
{
    RemoteConnectDialog dlg(this);
    if (dlg.exec() != QDialog::Accepted) return;
    const RemoteTarget t = dlg.target();
    const bool other = everConnected_ && (t.host.compare(target_.host, Qt::CaseInsensitive) != 0 || t.port != target_.port);
    if (other && mirror_->pending() > 0) {
        // Egy másik állomásra nem mehetnek át ennek a módosításai.
        QMessageBox::warning(this, TR("Távoli szerkesztő"), TR("%1 módosítás még nem jutott el a playoutra. Előbb csatlakozz újra ehhez az állomáshoz, vagy lépj ki.").arg(mirror_->pending()));
        return;
    }
    connectTo(t);
}

void RemoteEditorWindow::connectTo(const RemoteTarget &t)
{
    if (t.password.isEmpty() && t.key.isEmpty()) {
        setOnline(false, TR("Nincs megadva jelszó – nem csatlakozik."));
        return;
    }
    if (client_->ready()) {
        client_->disconnectFromHost();
        mirror_->offline();
        fetcher_->dropped();
    }
    target_ = t;
    pathProblem_.clear();
    localRoot_ = localFolder(t.pathTo, &pathProblem_);
    warning_->setVisible(!t.pathFrom.isEmpty() && !pathProblem_.isEmpty());
    warning_->setText(pathProblem_ + QLatin1Char(' ') + TR("Addig a hangfájlok a kapcsolaton át jönnek."));
    everConnected_ = false;
    retry_->stop();
    setOnline(false, TR("Csatlakozás: %1:%2…").arg(t.host).arg(t.port));
    client_->setKeyCache(t.salt, t.key);
    client_->connectTo(t.host, t.port, t.user, t.password);
}

void RemoteEditorWindow::setOnline(bool on, const QString &text)
{
    online_ = on;
    bannerText_ = text;
    bannerBar_->setStyleSheet(on ? QStringLiteral("QFrame { background: #17301f; } QLabel { color: #8ff0b4; }") : QStringLiteral("QFrame { background: #3a1d1f; } QLabel { color: #ffb4ae; }"));
    // Az élő playlist kapcsolat nélkül nem szerkeszthető: a módosítás nem jutna el a playouthoz. A Produkció igen: ami ott
    // készül, megvárja az újracsatlakozást.
    table_->setDragEnabled(on && client_->can(QStringLiteral("order")));
    table_->setEnabled(on);
    mix_->setEnabled(on && client_->can(QStringLiteral("mix")));
    library_->setEnabled(on || mirror_->ready());
    now_->setOnline(on);
    updateLive();
    if (plPage_) plPage_->setRemoteOnline(on);
    if (undoBtn_) undoBtn_->setEnabled(on && dayUndo_ > 0);
    if (requests_) requests_->setEnabled(on);
    reconnect_->setText(everConnected_ ? TR("Másik playout…") : TR("Csatlakozás…"));
    retryNow_->setVisible(!on && everConnected_);
    pending_->setVisible(!on && mirror_->ready() && mirror_->pending() > 0);
    if (!on) {
        mix_->stopPreview();
        others_->clear();
        mode_->clear();
    }
    updateBanner();
}

void RemoteEditorWindow::updateBanner()
{
    if (!online_) {
        banner_->setText(everConnected_ ? QStringLiteral("●  ") + TR("Nincs kapcsolat a playouttal. Az adás ott megy tovább.") + QLatin1Char(' ') + bannerText_
                                        : QStringLiteral("●  ") + bannerText_);
        return;
    }
    QStringList p{station_.isEmpty() ? target_.host : QStringLiteral("%1  (%2)").arg(station_, target_.host), TR("titkosított, ujjlenyomat: %1").arg(client_->fingerprint())};
    if (client_->roundTripMs() >= 0) p << QStringLiteral("%1 ms").arg(client_->roundTripMs());
    if (!target_.user.isEmpty()) p << TR("felhasználó: %1").arg(target_.user);
    banner_->setText(QStringLiteral("●  ") + p.join(QStringLiteral("  ·  ")));
}

int RemoteEditorWindow::send(const QString &op, const QJsonObject &args, std::function<void(const QJsonObject &)> onAck, const QByteArray &blob)
{
    const int id = client_->sendOp(op, args, blob);
    if (!id) {
        say(TR("Nincs kapcsolat a playouttal – a módosítás nem ment át."));
        if (onAck) onAck(QJsonObject{{"ok", false}, {"error", TR("nincs kapcsolat")}});
        return 0;
    }
    pendingOps_.insert(id, op);
    if (onAck) callbacks_.insert(id, std::move(onAck));
    if (!op.startsWith(QLatin1String("upload")) && !readOnlyOp(op)) status_->setText(TR("Küldés a playoutnak…"));
    return id;
}

// A szerkesztő gépen megadott mappa valódi helye. A fájlkezelők smb://gép/megosztás/… címe (és a
// \\gép\megosztás\… alak) nem fájlútvonal: Windowson UNC-útvonallá, Linuxon a GNOME (gvfs) felcsatolási
// helyévé alakítjuk – ez akkor létezik, ha a megosztást a fájlkezelőben megnyitották.
QString RemoteEditorWindow::localFolder(const QString &input, QString *problem)
{
    QString in = input.trimmed();
    if (in.startsWith(QLatin1String("file://"), Qt::CaseInsensitive)) in = QUrl(in).toLocalFile();
    QString host, share, rest;
    QString t = in;
    if (t.startsWith(QLatin1String("smb://"), Qt::CaseInsensitive)) t = t.mid(6);
    else if (t.startsWith(QLatin1String("\\\\")) || t.startsWith(QLatin1String("//"))) t = t.mid(2);
    else return in;
    t.replace('\\', '/');
    const QStringList parts = t.split('/', Qt::SkipEmptyParts);
    if (parts.size() < 2) {
        if (problem) *problem = TR("A hálózati címben a gép neve után a megosztás nevét is meg kell adni (smb://gép/megosztás/mappa).");
        return in;
    }
    host = parts[0];
    share = QUrl::fromPercentEncoding(parts[1].toUtf8());
    rest = QUrl::fromPercentEncoding(parts.mid(2).join('/').toUtf8());
    if (host.contains('@')) host = host.section('@', -1);            // smb://felhasználó@gép/…
#ifdef Q_OS_WIN
    Q_UNUSED(problem);
    return QStringLiteral("//%1/%2/%3").arg(host, share, rest);
#else
    const QString runtime = qEnvironmentVariableIsSet("XDG_RUNTIME_DIR") ? qEnvironmentVariable("XDG_RUNTIME_DIR")
                                                                         : QStringLiteral("/run/user/%1").arg(::getuid());
    QString root;
    for (const QString &h : {host, host.toLower()})
        for (const QString &sh : {share, share.toLower()}) {
            const QString cand = QStringLiteral("%1/gvfs/smb-share:server=%2,share=%3").arg(runtime, h, sh);
            if (root.isEmpty() && QFileInfo::exists(cand)) root = cand;
        }
    if (root.isEmpty()) {
        root = QStringLiteral("%1/gvfs/smb-share:server=%2,share=%3").arg(runtime, host.toLower(), share.toLower());
        if (problem)
            *problem = TR("A(z) smb://%1/%2 megosztás nincs felcsatolva ezen a gépen. Nyisd meg egyszer a fájlkezelőben "
                          "(a jelszót megjegyeztetve), vagy csatold fel egy mappába, és azt add meg.").arg(host, share);
    }
    return rest.isEmpty() ? root : root + '/' + rest;
#endif
}


// Az elem hangja ezen a gépen: a közös mappában (ha meg van adva, és oda esik), különben a letöltött fájlok tárában.
QString RemoteEditorWindow::mapPath(int id, const QString &path) const
{
    if (path.isEmpty() || path.startsWith(QLatin1String(Item::kNoAudio)) || path.contains(QLatin1String("://"))) return path;
    if (!target_.pathFrom.isEmpty() && pathProblem_.isEmpty() && !localRoot_.isEmpty()) {
        const QString p = mapWith(path, target_.pathFrom, localRoot_);
        if (p != path) return p;
    }
    return fetcher_->pathFor(id, path);
}

QString RemoteEditorWindow::mapWith(const QString &path, const QString &pathFrom, const QString &localRoot)
{
    if (pathFrom.isEmpty()) return path;
    auto norm = [](QString p) {
        p.replace('\\', '/');
        while (p.size() > 1 && p.endsWith('/')) p.chop(1);
        return p;
    };
    const QString from = norm(pathFrom), to = norm(localRoot);
    const QString p = norm(path);
    const Qt::CaseSensitivity cs = (from.size() > 1 && from[1] == ':') ? Qt::CaseInsensitive : Qt::CaseSensitive;
    if (!p.startsWith(from, cs) || (p.size() > from.size() && p[from.size()] != '/')) return path;
    return QDir::cleanPath(to + p.mid(from.size()));
}


void RemoteEditorWindow::onMessage(const QJsonObject &m, const QByteArray &blob)
{
    if (fetcher_->onMessage(m, blob)) return;
    const QString t = m.value("t").toString();
    if (t == QLatin1String("state")) {
        applyState(m);
        return;
    }
    if (t == QLatin1String("requests")) {
        requestsMessage(m);
        return;
    }
    if (t == QLatin1String("day")) {
        scheduleMessage(m);
        return;
    }
    if (t == QLatin1String("ack")) {
        const int id = m.value("id").toInt();
        if (const QString op = pendingOps_.take(id); !op.isEmpty()) {
            const bool ok = m.value("ok").toBool();
            const QString err = m.value("error").toString();
            if (auto cb = callbacks_.take(id)) cb(m);
            if (ok && readOnlyOp(op)) return;    // nem módosítás
            if (op.startsWith(QLatin1String("upload")) && ok) return;    // a feltöltés a saját állapotát mutatja
            status_->setText(ok ? TR("A playout átvette a módosítást.") : TR("A playout elutasította: %1").arg(err));
            if (!ok) say(TR("A playout elutasította: %1").arg(err), 10000);
            emit opAnswered(id, ok, err);
            return;
        }
    }
    mirror_->onMessage(m);
}

// Megjött a teljes másolat (belépés után): innen a lapok a playout adatait mutatják.
void RemoteEditorWindow::copyArrived()
{
    status_->setText(TR("A hangtár másolata kész: %1 elem.").arg(db_->itemCount()));
    library_->setEnabled(true);
    mix_->renumbered();
    mix_->reloadSmartMix();
    prod_->reload();
    // Az újracsatlakozáskor az eldöntetlen ütközések újra jelentkeznek.
    schedConflicts_.clear();
    updateConflicts();
    setupSchedule();
    setupAds();
    if (stack_->currentWidget() != settingsHost_ || !settingsStack_->count()) fillSettings();
    loadLiveCarts();
    if (!lastState_.isEmpty()) applyState(lastState_);
}

// Az elemek hangereje az előhallgatásban is érvényes.
void RemoteEditorWindow::rebuildGains()
{
    auto gains = std::make_shared<std::unordered_map<std::string, float>>();
    for (const Item &it : db_->items())
        if (std::abs(it.gainDb) >= 0.01) (*gains)[it.path.toStdString()] = float(std::pow(10.0, it.gainDb / 20.0));
    eter::Source::setGainLookup([gains](const std::string &path) {
        const auto g = gains->find(path);
        return g == gains->end() ? 1.f : g->second;
    });
    engine_->refreshItemGains();
}

void RemoteEditorWindow::applyState(const QJsonObject &m)
{
    lastState_ = m;
    stateAge_.start();
    updateLive();
    // A playout időzónája: a szerkesztőben is az állomás ideje látszik.
    if (const QByteArray tz = m.value("tz").toString().toLatin1(); !tz.isEmpty() && tz != eter::stationZone()) {
        if (!eter::setStationZone(tz) && tz != zoneTold_) say(TR("Ezen a gépen ismeretlen a playout időzónája (%1): az idők eltérhetnek.").arg(QString::fromLatin1(tz)));
        zoneTold_ = tz;
    }
    eter::setShiftRules(eter::ShiftRules::fromString(m.value("dst").toString()));
    const QDateTime now = eter::fromIso(m.value("now").toString());
    if (now.isValid()) {
        clockOffset_ = eter::wallNow().msecsTo(now);
        eter::setClockOffsetMs(clockOffset_);              // a Napló „ma” és „most” értéke a playouté
    }
    mode_->setText(MainWindow::modeName(m.value("modeKind").toInt(m.value("mode").toString() == QLatin1String("auto") ? 2 : 0))
                   + (m.value("mix").toString() == QLatin1String("auto") ? TR(" · Automatikus mix") : TR(" · Mix editor")));
    // Aki rajtunk kívül itt van (a saját nevünkből egyet elhagyva).
    QStringList who;
    const QString me = target_.user.isEmpty() ? TR("alap jelszó") : target_.user;
    bool skipped = false;
    for (const QJsonValue &v : m.value("editors").toArray()) {
        const QString u = v.toString();
        if (!skipped && u.section(QStringLiteral(" ("), 0, 0).compare(me, Qt::CaseInsensitive) == 0) skipped = true;
        else who << u;
    }
    others_->setText(who.isEmpty() ? QString() : TR("Más szerkesztő is csatlakozik: %1").arg(who.join(QStringLiteral(", "))));
    if (!mirror_->ready()) return;
    QVector<Row> rows;
    QVector<Database::MirrorRow> mirror;
    for (const QJsonValue &v : m.value("rows").toArray()) {
        const QJsonObject o = v.toObject();
        Row r;
        r.entry.id = o.value("id").toInt();
        r.entry.playlistId = o.value("pl").toInt();
        r.entry.playlistKey = o.value("key").toInt();
        r.entry.source = o.value("src").toString();
        r.entry.item = db_->item(o.value("item").toInt());
        if (!r.entry.item.id) continue;                  // a hangtár még nem frissült: a következő állapot hozza
        if (o.contains("fixed")) {
            const QDateTime at = eter::fromIso(o.value("fixed").toString());
            if (at.isValid()) r.entry.fixedStartS = at.time().minute() * 60 + at.time().second();
        }
        r.entry.groupId = o.value("group").toInt();
        r.entry.groupName = o.value("groupName").toString();
        r.entry.trans = ClockTrans::fromString(o.value("trans").toString());
        if (o.contains("ovl")) {
            const QJsonObject ov = o.value("ovl").toObject();
            r.entry.overlay = true;
            r.entry.overlayOffsetMs = ov.value("offset").toInteger();
            r.entry.overlayDuckDb = ov.value("duck").toDouble();
            r.voice = ov.value("voice").toInt(-1);
        }
        r.state = o.value("state").toString();
        r.player = o.value("player").toInt(-1);
        r.leaving = o.value("leaving").toBool();
        r.tempo = std::clamp(o.value("tempo").toDouble(1.0), 0.5, 2.0);
        r.loaded = o.value("loaded").toBool();
        r.start = o.value("start").toString();
        r.posMs = o.value("pos").toInteger();
        r.durMs = o.value("dur").toInteger(r.entry.item.durationMs);
        r.missing = o.value("missing").toBool();
        rows.push_back(r);
        const QString status = r.state == QLatin1String("cued") ? QStringLiteral("pending")
                               : r.state == QLatin1String("failed") ? QStringLiteral("skipped") : r.state;
        mirror.push_back({r.entry, status});
    }
    QVector<Transition> trs;
    for (const QJsonValue &v : m.value("transitions").toArray()) trs.push_back(remote::transitionFromJson(v.toObject()));
    db_->mirrorState(mirror, trs);
    restoreHours();
    rows_ = rows;
    rows_ = rows;
    QHash<int, RemoteNowPanel::Slot> players;
    for (const Row &r : std::as_const(rows_))
        if (r.player >= 0 && r.player < 3 && (r.state == QLatin1String("playing") || r.state == QLatin1String("cued")))
            players.insert(r.player, {r.state, r.entry.item.artist.isEmpty() ? r.entry.item.title : r.entry.item.title + QStringLiteral(" – ") + r.entry.item.artist,
                                      r.posMs, r.durMs > 0 ? r.durMs : r.entry.item.durationMs, r.leaving, r.loaded});
    now_->setPlayers(players);
    mix_->setAutoMixActive(m.value("mix").toString() == QLatin1String("auto"));
    rebuildTable();
    rebuildPairs();
    emit stateApplied();
}

bool RemoteEditorWindow::live(int i) const
{
    const QString &s = rows_[i].state;
    return s == QLatin1String("pending") || s == QLatin1String("cued") || s == QLatin1String("playing");
}

// Ugyanaz a szabály, mint a playouton: ráfektetett elem, ha előtte és utána is van (nem ráfektetett) elem.
bool RemoteEditorWindow::overlayActive(int i) const
{
    const Row &r = rows_[i];
    if (!r.entry.overlay) return false;
    if (r.voice >= 0) return true;
    if (r.state != QLatin1String("pending") && r.state != QLatin1String("cued")) return false;
    bool before = false;
    for (int j = i - 1; j >= 0 && !before; --j)
        if (!rows_[j].entry.overlay) before = true;
    for (int j = i + 1; j < rows_.size(); ++j) {
        if (rows_[j].entry.overlay) continue;
        return before && live(j);
    }
    return false;
}

void RemoteEditorWindow::rebuildTable()
{
    const int keepId = table_->currentRow() >= 0 && table_->currentRow() < table_->rowCount()
                           ? table_->item(table_->currentRow(), 0)->data(Qt::UserRole).toInt() : -1;
    const QHash<int, int> custom = db_->transitionPairs();
    QSet<int> customFrom;
    for (auto it = custom.begin(); it != custom.end(); ++it) customFrom.insert(it.value());
    table_->setRowCount(rows_.size());
    QFont mono(theme::baseFamily());
    mono.setPixelSize(12);
    int select = -1;
    for (int i = 0; i < rows_.size(); ++i) {
        const Row &r = rows_[i];
        const bool ovl = overlayActive(i);
        QString status = TR(kStateText(r.state));
        if (r.state == QLatin1String("playing") || r.state == QLatin1String("cued")) {
            if (r.leaving) status = TR("KIÚSZIK");
            else if (r.loaded) status = TR("BETÖLTVE");
            if (r.player >= 0) status += QStringLiteral(" · %1").arg(QChar('A' + r.player));
        }
        if (ovl) status = r.state == QLatin1String("playing") ? TR("RÁFEKTETVE · SZÓL") : TR("RÁFEKTETVE");
        if (r.missing) status = TR("HIÁNYZÓ FÁJL");
        QStringList chips;
        if (r.entry.fixedStartS >= 0) chips << QStringLiteral("FIX");
        if (r.tempo != 1.0) chips << QStringLiteral("⇢ %1 %").arg(QLocale().toString(r.tempo * 100, 'f', 1));
        if (customFrom.contains(r.entry.id)) chips << QStringLiteral("MIX");
        if (custom.contains(r.entry.id) && db_->transition(r.entry.id).vtItemId) chips << QStringLiteral("VT");
        const QString title = (ovl ? QStringLiteral("↳ ") : QString())
                              + (r.entry.item.artist.isEmpty() ? r.entry.item.title : r.entry.item.title + QStringLiteral(" – ") + r.entry.item.artist);
        if (!chips.isEmpty()) status += (status.isEmpty() ? QString() : QStringLiteral("  ·  ")) + chips.join(' ');
        const QString cells[4] = {r.start, title, theme::formatTime(qint64(double(r.entry.item.durationMs) / r.tempo) * eter::kRate / 1000), status};
        QColor bg = Qt::transparent, fg = theme::text;
        if (r.state == QLatin1String("playing")) { bg = theme::c("#3a2c10"); fg = theme::amberSoft; }
        else if (r.state == QLatin1String("cued")) { bg = theme::c("#14283d"); fg = theme::blueSoft; }
        else if (!live(i)) fg = theme::c("#8a93a0");
        if (ovl) { bg = QColor(r.state == QLatin1String("playing") ? "#3d3160" : "#272338"); fg = theme::c("#ddd2ff"); }
        if (r.missing) { bg = theme::c("#3a1d1f"); fg = theme::c("#ffb4ae"); }
        const bool movable = r.state == QLatin1String("pending") || r.state == QLatin1String("cued");
        for (int c = 0; c < 4; ++c) {
            auto *item = table_->item(i, c);
            if (!item) {
                item = new QTableWidgetItem;
                table_->setItem(i, c, item);
            }
            item->setText(cells[c]);
            item->setBackground(bg);
            item->setForeground(fg);
            item->setFont(c == 0 || c == 2 ? mono : table_->font());
            item->setToolTip(c == 1 ? r.entry.item.path : QString());
            item->setData(Qt::UserRole, r.entry.id);
            item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | (movable ? Qt::ItemIsDragEnabled : Qt::NoItemFlags));
        }
        if (r.entry.id == keepId) select = i;
    }
    if (select >= 0) table_->setCurrentCell(select, 0);
    table_->viewport()->update();
}

// A Mix editor párjai: ugyanúgy, mint a playouton (a ráfektetett elem a két szomszédja átmenetéhez tartozik).
void RemoteEditorWindow::rebuildPairs()
{
    QVector<MixPair> pairs;
    int prev = -1, ovl = -1;
    for (int i = 0; i < rows_.size() && pairs.size() < 60; ++i) {
        if (!live(i)) continue;
        if (overlayActive(i)) {
            if (rows_[i].state == QLatin1String("pending") && ovl < 0) ovl = i;
            continue;
        }
        if (prev >= 0) {
            MixPair p;
            p.fromEntry = rows_[prev].entry.id;
            p.toEntry = rows_[i].entry.id;
            p.from = db_->item(rows_[prev].entry.item.id);
            p.to = db_->item(rows_[i].entry.item.id);
            p.fromOnAir = rows_[prev].state == QLatin1String("playing");
            p.toOnAir = rows_[i].state == QLatin1String("playing");
            p.startText = rows_[i].start;
            p.fromTrans = rows_[prev].entry.trans;   // a lejátszó gép már az érvényes beállítást küldi
            p.toTrans = rows_[i].entry.trans;
            if (ovl >= 0) {
                p.ovlEntry = rows_[ovl].entry.id;
                p.ovlItem = db_->item(rows_[ovl].entry.item.id);
                p.ovlOffsetMs = rows_[ovl].entry.overlayOffsetMs;
                p.ovlDuckDb = rows_[ovl].entry.overlayDuckDb;
            }
            pairs.push_back(p);
        }
        prev = i;
        ovl = -1;
    }
    mix_->setPairs(pairs);
}

void RemoteEditorWindow::requestMove(int entryId, int beforeEntryId)
{
    send(QStringLiteral("move"), QJsonObject{{"entry", entryId}, {"before", beforeEntryId}});
}

void RemoteEditorWindow::requestRemove(int entryId)
{
    send(QStringLiteral("remove"), QJsonObject{{"entry", entryId}});
}

void RemoteEditorWindow::requestOverlay(int entryId, bool on)
{
    send(QStringLiteral("overlay"), QJsonObject{{"entry", entryId}, {"on", on}, {"offset", 0}, {"duck", 0}});
}

void RemoteEditorWindow::contextMenu(const QPoint &pos)
{
    const int r = table_->rowAt(pos.y());
    if (r < 0 || r >= rows_.size() || !client_->ready()) return;
    table_->setCurrentCell(r, 0);
    const Row row = rows_[r];
    const bool waiting = row.state == QLatin1String("pending") || row.state == QLatin1String("cued");
    QMenu menu(this);
    const bool canMix = client_->can(QStringLiteral("mix")), canDelete = client_->can(QStringLiteral("delete"));
    if (canMix && live(r)) {
        menu.addAction(TR("Átmenet a Mix editorban"), this, [this, r] {
            for (int j = r + 1; j < rows_.size(); ++j)
                if (live(j) && !overlayActive(j)) {
                    mix_->selectEntries(rows_[r].entry.id, rows_[j].entry.id);
                    showPage(Mix);
                    return;
                }
        });
        menu.addSeparator();
    }
    if (client_->can(QStringLiteral("library"))) {
        menu.addAction(TR("Szerkesztés…"), this, [this, id = row.entry.item.id] { openEditorFor(id); });
        menu.addSeparator();
    }
    if (waiting && (canMix || canDelete)) {
        if (!canMix) {
        } else if (row.entry.overlay) {
            menu.addAction(TR("Ráfektetés megszüntetése (önálló elem)"), this, [this, id = row.entry.id] { requestOverlay(id, false); });
        } else {
            menu.addAction(TR("Ráfektetés az előtte és utána álló elem átmenetére"), this,
                           [this, id = row.entry.id] { requestOverlay(id, true); });
        }
        if (canDelete) {
            menu.addSeparator();
            menu.addAction(TR("Törlés a playlistből"), this, [this, id = row.entry.id, title = row.entry.item.title] {
                if (QMessageBox::question(this, TR("Törlés a playlistből"), TR("Törlöd a playlistből: „%1”?").arg(title),
                                          QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
                    requestRemove(id);
            });
        }
    } else if (waiting) {
        menu.addAction(TR("Ehhez a sorhoz nincs jogod műveletet végezni."))->setEnabled(false);
    } else {
        menu.addAction(TR("Ez a sor már szól vagy lejátszódott – nem módosítható."))->setEnabled(false);
    }
    menu.exec(table_->viewport()->mapToGlobal(pos));
}

QString RemoteEditorWindow::debugState() const
{
    QStringList parts;
    for (const Row &r : rows_)
        parts << QStringLiteral("%1=%2%3").arg(r.entry.item.title, r.state, r.entry.overlay ? QStringLiteral("[ráf %1]").arg(r.entry.overlayOffsetMs) : QString());
    return parts.join(QStringLiteral("  "));
}

QString RemoteEditorWindow::warningText() const { return warning_ && !warning_->isHidden() ? warning_->text() : QString(); }


// ------------------------------------------------------------- jogok, beszúrás, feltöltés

void RemoteEditorWindow::applyPerms()
{
    const bool order = client_->can(QStringLiteral("order")), insert = client_->can(QStringLiteral("insert")), mix = client_->can(QStringLiteral("mix")),
               upload = client_->can(QStringLiteral("upload")), library = client_->can(QStringLiteral("library"));
    table_->setDragEnabled(order);
    table_->setAcceptDrops(order || insert || upload);
    mix_->setEnabled(mix);
    if (auto *b = library_->findChild<QPushButton *>(QStringLiteral("uploadButton"))) b->setVisible(upload);
    library_->setRemoteEdit(library);
    tabs_->button(Production)->setVisible(library);
    tabs_->button(Schedule)->setVisible(client_->can(QStringLiteral("schedule")));
    tabs_->button(Ads)->setVisible(client_->can(QStringLiteral("ads")));
    tabs_->button(Requests)->setVisible(client_->can(QStringLiteral("requests")));
    tabs_->button(Settings)->setVisible(client_->can(QStringLiteral("settings")));
    updateLive();
    if (plPage_) plPage_->library()->setRemoteEdit(library);
    tabs_->button(Mix)->setVisible(mix);
    if (!tabs_->button(stack_->currentIndex())->isVisibleTo(this)) showPage(Control);
    // A voice track felvétele és fájlból betöltése a playoutra töltődik fel.
    mix_->setVtUploader([this](const QString &path, const QString &title, std::function<void(int)> done) {
        uploadFile(path, 0, true, title, std::move(done));
    }, upload);
    QStringList names;
    for (const QString &p : remote::allPerms())
        if (client_->can(p)) names << remote::permName(p);
    banner_->setToolTip(names.isEmpty() ? TR("Csak megtekintés") : TR("Jogaid: %1").arg(names.join(QStringLiteral(", "))));
    if (names.isEmpty()) say(TR("Ezzel a felhasználóval csak megtekinteni lehet a playlistet."), 10000);
}

void RemoteEditorWindow::requestInsert(const QVector<int> &itemIds, int beforeEntryId)
{
    if (itemIds.isEmpty()) return;
    if (!client_->can(QStringLiteral("insert"))) {
        statusBar()->showMessage(TR("Nincs jogod elemet beszúrni a playlistbe."), 8000);
        return;
    }
    QJsonArray ids;
    for (int id : itemIds) ids.push_back(id);
    send(QStringLiteral("insert"), QJsonObject{{"items", ids}, {"before", beforeEntryId}});
}

int RemoteEditorWindow::chooseUploadCategory()
{
    QDialog dlg(this);
    dlg.setWindowTitle(TR("Feltöltés a playoutra"));
    auto *v = new QVBoxLayout(&dlg);
    v->addWidget(new QLabel(TR("Melyik kategóriába kerüljenek a feltöltött elemek a playout hangtárában?")));
    auto *cat = new QComboBox;
    for (const Category &c : db_->itemCategories()) cat->addItem(c.label(), c.id);
    cat->setCurrentIndex(std::max(0, cat->findData(QSettings().value("remoteEditor/uploadCategory").toInt())));
    v->addWidget(cat);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(TR("Feltöltés"));
    bb->button(QDialogButtonBox::Cancel)->setText(TR("Mégse"));
    v->addWidget(bb);
    connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    if (cat->count() == 0 || dlg.exec() != QDialog::Accepted) return 0;
    QSettings().setValue("remoteEditor/uploadCategory", cat->currentData().toInt());
    return cat->currentData().toInt();
}

void RemoteEditorWindow::uploadPaths(const QStringList &paths, int beforeEntryId, std::function<void(const QVector<int> &)> done)
{
    // beforeEntryId < 0: csak a hangtárba; 0: a hangtárba és a playlistbe (a kézzel betett elemek végére); > 0: e sor elé.
    if (!client_->can(QStringLiteral("upload"))) {
        statusBar()->showMessage(TR("Nincs jogod fájlt feltölteni a playoutra."), 8000);
        return;
    }
    QStringList files;
    for (const QString &p : paths) {
        const QFileInfo fi(p);
        if (fi.isFile() && audioExtensions().contains(fi.suffix().toLower())) files << fi.absoluteFilePath();
    }
    if (files.isEmpty()) {
        statusBar()->showMessage(TR("Nincs feltölthető hangfájl a kijelöltek között."), 8000);
        return;
    }
    const int category = qEnvironmentVariableIsSet("ETER_EDITOR_UPLOADCAT") ? qEnvironmentVariableIntValue("ETER_EDITOR_UPLOADCAT")
                                                                             : chooseUploadCategory();
    if (!category) return;
    const bool insert = beforeEntryId >= 0 && client_->can(QStringLiteral("insert"));
    auto ids = std::make_shared<QVector<int>>();
    auto left = std::make_shared<int>(int(files.size()));
    for (const QString &f : files)
        uploadFile(f, category, false, QString(), [this, ids, left, insert, beforeEntryId, done](int id) {
            if (id) ids->push_back(id);
            if (--*left > 0 || ids->isEmpty()) return;
            if (done) done(*ids);
            if (insert) requestInsert(*ids, beforeEntryId);
        });
}

void RemoteEditorWindow::uploadFile(const QString &localPath, int categoryId, bool vt, const QString &title, std::function<void(int)> done)
{
    UploadJob j;
    j.local = localPath;
    j.categoryId = categoryId;
    j.vt = vt;
    j.title = title;
    j.done = std::move(done);
    uploads_.push_back(j);
    if (uploads_.size() == 1) nextUpload();
}

void RemoteEditorWindow::nextUpload()
{
    if (uploads_.isEmpty()) return;
    UploadJob &j = uploads_.first();
    auto fail = [this](const QString &why) {
        const UploadJob job = uploads_.takeFirst();
        status_->setText(TR("A feltöltés nem sikerült."));
        if (job.done) {
            say(TR("A feltöltés nem sikerült (%1): %2").arg(QFileInfo(job.local).fileName(), why), 12000);
            job.done(0);
        }
        if (job.fileDone) job.fileDone({}, why);
        QTimer::singleShot(0, this, &RemoteEditorWindow::nextUpload);
    };
    j.file = std::make_shared<QFile>(j.local);
    if (!j.file->open(QIODevice::ReadOnly)) {
        fail(TR("a fájl nem olvasható"));
        return;
    }
    j.size = j.file->size();
    j.sent = 0;
    const QString name = QFileInfo(j.local).fileName();
    send(QStringLiteral("uploadBegin"), QJsonObject{{"name", name}, {"size", j.size}, {"category", j.categoryId}, {"vt", j.vt}, {"file", j.fileOnly}, {"title", j.title}},
         [this, fail](const QJsonObject &ack) {
             if (uploads_.isEmpty()) return;
             if (!ack.value("ok").toBool()) {
                 fail(ack.value("error").toString());
                 return;
             }
             uploads_.first().token = ack.value("upload").toInt();
             // Darabonként: a következő a nyugta után megy, így a hálózat és a playout lemeze diktálja az iramot.
             auto step = std::make_shared<std::function<void()>>();
             std::weak_ptr<std::function<void()>> weak = step;          // önmagára csak gyengén mutat (nincs körkörös hivatkozás)
             *step = [this, fail, weak] {
                 const auto self = weak.lock();
                 if (!self || uploads_.isEmpty()) return;
                 UploadJob &u = uploads_.first();
                 const QString name = QFileInfo(u.local).fileName();
                 if (u.sent >= u.size) {
                     send(QStringLiteral("uploadEnd"), QJsonObject{{"upload", u.token}}, [this, fail, name](const QJsonObject &end) {
                         if (uploads_.isEmpty()) return;
                         if (!end.value("ok").toBool()) {
                             fail(end.value("error").toString());
                             return;
                         }
                         const UploadJob done = uploads_.takeFirst();
                         status_->setText(TR("Feltöltve: %1").arg(name));
                         if (done.fileDone) {
                             done.fileDone(end.value("path").toString(), {});
                         } else {
                             // Az új elem azonnal a másolatba kerül, a helyi fájllal: nem kell visszatölteni.
                             const int id = end.value("item").toInt();
                             mirror_->applyRows(end.value("db").toArray());
                             fetcher_->adopt(id, done.local, end.value("size").toInteger(), end.value("mtime").toInteger());
                             say(TR("Feltöltve a playoutra: %1").arg(name));
                             if (done.done) done.done(id);
                         }
                         QTimer::singleShot(0, this, &RemoteEditorWindow::nextUpload);
                     });
                     return;
                 }
                 const QByteArray chunk = u.file->read(512 * 1024);
                 if (chunk.isEmpty()) {
                     fail(TR("a fájl olvasása megszakadt"));
                     return;
                 }
                 const qint64 offset = u.sent;
                 u.sent += chunk.size();
                 status_->setText(TR("Feltöltés: %1 – %2 %").arg(name).arg(u.size ? int(100 * u.sent / u.size) : 100));
                 if (u.fileOnly) prod_->placeChanged();
                 send(QStringLiteral("uploadChunk"), QJsonObject{{"upload", u.token}, {"offset", offset}},
                      [fail, self](const QJsonObject &ack) {
                          if (!ack.value("ok").toBool()) fail(ack.value("error").toString());
                          else (*self)();
                      }, chunk);
             };
             (*step)();
         });
}

void RemoteEditorWindow::previewLibraryItem() { previewFrom(library_); }

void RemoteEditorWindow::previewFrom(const LibraryPanel *panel)
{
    auto &pfl = engine_->source(eter::Engine::Pfl);
    if (libPreview_) {
        pfl.stop();
        libPreview_ = false;
        return;
    }
    const Item it = panel->currentItem();
    if (!it.id || it.noAudio()) return;
    previewWaits_ = it.id;
    withAudio(it.id, [this, id = it.id] {
        if (previewWaits_ != id) return;
        const Item now = db_->item(id);
        stopOtherPreviews(nullptr);
        auto &src = engine_->source(eter::Engine::Pfl);
        std::string err;
        if (!src.load(now.path.toStdString(), &err)) {
            say(TR("Nem játszható le ezen a gépen: %1").arg(now.title));
            return;
        }
        if (now.cueInMs > 0) src.seek(now.cueInMs * eter::kRate / 1000);
        src.play();
        libPreview_ = true;
        say(TR("Előhallgatás: %1 (újra az Előhallgatás: leállítás)").arg(now.title), 6000);
    });
}
