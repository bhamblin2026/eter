// Beállítások → Távoli vezérlés (böngésző): be- és kikapcsolás, a beépített szerver (port, hálózatok), a párosított eszközök és jogaik,
// az új eszköz párosítása, a védelmi beállítások és a távoli parancsok naplója (docs/remote-control.md).
#include "ui/SettingsDialog.h"
#include "ui/Shortcuts.h"

#include "i18n.h"
#include "net/RemoteControl.h"
#include "ui/MainWindow.h"
#include "ui/Theme.h"

#include "qrcodegen/qrcodegen.hpp"
#include <QImage>
#include <QPainter>
#include <QPixmap>
#include <QCheckBox>
#include <QDateTime>
#include <QDialog>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QNetworkInterface>
#include <QPlainTextEdit>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

using namespace remotectl;

namespace {

QLabel *caption(const QString &t)
{
    auto *c = new QLabel(t);
    c->setObjectName("caption");
    return c;
}

QLabel *small(const QString &t)
{
    auto *l = new QLabel(t);
    l->setObjectName("small");
    l->setWordWrap(true);
    return l;
}

QString ago(qint64 ms)
{
    if (ms <= 0) return TR("még soha");
    const qint64 s = (QDateTime::currentMSecsSinceEpoch() - ms) / 1000;
    if (s < 60) return TR("most");
    if (s < 3600) return TR("%1 perce").arg(s / 60);
    if (s < 86400) return TR("%1 órája").arg(s / 3600);
    return TR("%1 napja").arg(s / 86400);
}

// A jogok jelölőnégyzetei (párosításkor és a Jogok… ablakban).
struct RightsBoxes {
    QCheckBox *view, *playlist, *live, *stop, *mic, *self, *vt, *direct, *reports, *schedule;
    explicit RightsBoxes(QVBoxLayout *v, int rights)
    {
        view = new QCheckBox(TR("Nézés (most szól, playlist, keresés a hangtárban)"));
        playlist = new QCheckBox(TR("Playlist szerkesztése (hozzáadás, áthelyezés, törlés, visszavonás)"));
        live = new QCheckBox(TR("Élő vezérlés (Következő, üzemmód, cartwall)"));
        stop = new QCheckBox(TR("Megállítás (a stúdióban 5 mp-ig visszavonható)"));
        stop->setObjectName("danger");
        mic = new QCheckBox(TR("Távoli mikrofon (adásba kérhet; a mikrofont a stúdió nyitja meg)"));
        mic->setObjectName("rightMic");
        self = new QCheckBox(TR("Megnyitás a stúdió nélkül (maga is adásba kapcsolhat, ha a „Távoli élő” be van kapcsolva)"));
        self->setObjectName("rightMicSelf");
        vt = new QCheckBox(TR("Voice track a böngészőből (a stúdió jóváhagyásával kerül a playlistbe)"));
        vt->setObjectName("rightVt");
        direct = new QCheckBox(TR("A voice trackjéhez nem kell jóváhagyás"));
        direct->setObjectName("rightVtDirect");
        reports = new QCheckBox(TR("Riportok (játszási napló és reklám adásigazolás a böngészőben)"));
        reports->setObjectName("rightReports");
        reports->setChecked(rights & Reports);
        schedule = new QCheckBox(TR("Ütemezés (heti rács, playlistek generálása és órasémák a böngészőben)"));
        schedule->setObjectName("rightSchedule");
        schedule->setChecked(rights & Schedule);
        vt->setChecked(rights & (Vt | VtDirect));
        direct->setChecked(rights & VtDirect);
        view->setChecked(rights & View);
        playlist->setChecked(rights & Playlist);
        live->setChecked(rights & Live);
        stop->setChecked(rights & Stop);
        mic->setChecked(rights & (Mic | MicSelf));
        self->setChecked(rights & MicSelf);
        for (QCheckBox *c : {view, playlist, live, stop, schedule, reports, mic, self, vt, direct}) v->addWidget(c);
        // Nézés nélkül a vezérlés nem használható; aki csak beszélni jön, annak viszont nem kell. Az önálló megnyitás a mikrofon joga.
        auto sync = [this] {
            const bool needs = playlist->isChecked() || live->isChecked() || stop->isChecked() || reports->isChecked() || schedule->isChecked() || !(mic->isChecked() || vt->isChecked());
            if (needs) view->setChecked(true);
            view->setEnabled(!needs);
            if (!mic->isChecked()) self->setChecked(false);
            self->setEnabled(mic->isChecked());
            if (!vt->isChecked()) direct->setChecked(false);
            direct->setEnabled(vt->isChecked());
        };
        for (QCheckBox *c : {playlist, live, stop, schedule, reports, mic, vt}) QObject::connect(c, &QCheckBox::toggled, view, sync);
        sync();
    }
    int value() const
    {
        return (view->isChecked() ? View : 0) | (playlist->isChecked() ? Playlist : 0) | (live->isChecked() ? Live : 0) | (stop->isChecked() ? Stop : 0)
               | (mic->isChecked() ? Mic : 0) | (self->isChecked() ? MicSelf : 0)
               | (vt->isChecked() ? Vt : 0) | (direct->isChecked() ? VtDirect : 0) | (reports->isChecked() ? Reports : 0) | (schedule->isChecked() ? Schedule : 0);
    }
};

// Új eszköz párosítása: név és jogok → kód → a böngésző beírja → ellenőrző szám → jóváhagyás.
class PairDialog : public QDialog {
public:
    PairDialog(RemoteControl *rc, QWidget *parent, int rights, const QString &micUrl) : QDialog(parent), rc_(rc), micUrl_(micUrl)
    {
        setWindowTitle(TR("Új eszköz párosítása"));
        setMinimumWidth(micUrl.isEmpty() ? 520 : 680);
        auto *v = new QVBoxLayout(this);
        v->setSpacing(10);
        v->addWidget(new QLabel(TR("Az eszköz neve")));
        name_ = new QLineEdit;
        name_->setObjectName("pairName");
        name_->setMaxLength(60);
        name_->setPlaceholderText(micUrl.isEmpty() ? TR("például Szerkesztő PC") : TR("például Anna telefonja"));
        v->addWidget(name_);
        v->addWidget(caption(TR("JOGOK")));
        rights_ = std::make_unique<RightsBoxes>(v, rights);
        start_ = new QPushButton(TR("Kód kérése"));
        start_->setObjectName("primary");
        v->addWidget(start_);
        code_ = new QLabel;
        code_->setObjectName("pairCode");
        code_->setAlignment(Qt::AlignCenter);
        code_->setTextInteractionFlags(Qt::TextSelectableByMouse);
        QFont f(theme::baseFamily());
        f.setPixelSize(28);
        f.setBold(true);
        code_->setFont(f);
        code_->hide();
        v->addWidget(code_);
        qr_ = new QLabel;
        qr_->setObjectName("pairQr");
        qr_->setAlignment(Qt::AlignCenter);
        qr_->hide();
        v->addWidget(qr_);
        info_ = small(QString());
        info_->setTextFormat(Qt::PlainText);
        v->addWidget(info_);
        check_ = new QLabel;
        check_->setObjectName("pairCheck");
        check_->setAlignment(Qt::AlignCenter);
        QFont cf = f;
        cf.setPixelSize(24);
        check_->setFont(cf);
        check_->hide();
        v->addWidget(check_);
        auto *row = new QHBoxLayout;
        reject_ = new QPushButton(TR("Nem egyezik"));
        approve_ = new QPushButton(TR("Egyezik, engedélyezem"));
        approve_->setObjectName("primary");
        reject_->hide();
        approve_->hide();
        auto *close = new QPushButton(TR("Bezárás"));
        row->addStretch(1);
        row->addWidget(reject_);
        row->addWidget(approve_);
        row->addWidget(close);
        v->addLayout(row);
        connect(close, &QPushButton::clicked, this, &QDialog::reject);
        connect(start_, &QPushButton::clicked, this, [this] {
            QString err;
            const QString code = rc_->openPairing(name_->text(), rights_->value(), &err);
            if (code.isEmpty()) {
                info_->setText(err);
                return;
            }
            start_->hide();
            name_->setEnabled(false);
            code_->setText(code);
            code_->show();
            // A kód a # után: a böngésző nem küldi el, csak az oldal tölti ki vele a mezőt.
            if (!micUrl_.isEmpty()) {
                qr_->setPixmap(qrPixmap(micUrl_ + QLatin1Char('#') + code, 220));
                qr_->show();
            }
            update();
        });
        connect(approve_, &QPushButton::clicked, this, [this] { rc_->approvePairing(true); });
        connect(reject_, &QPushButton::clicked, this, [this] { rc_->approvePairing(false); });
        connect(rc_, &RemoteControl::pairingChanged, this, &PairDialog::update);
        auto *tick = new QTimer(this);
        connect(tick, &QTimer::timeout, this, &PairDialog::update);
        tick->start(1000);
        connect(this, &QDialog::finished, this, [this] {
            if (rc_->pairing().state == Pairing::Open || rc_->pairing().state == Pairing::Requested) rc_->cancelPairing();
        });
    }

private:
    void update()
    {
        const Pairing &p = rc_->pairing();
        approve_->setVisible(p.state == Pairing::Requested);
        reject_->setVisible(p.state == Pairing::Requested);
        check_->setVisible(p.state == Pairing::Requested);
        switch (p.state) {
        case Pairing::None: break;
        case Pairing::Open: {
            const qint64 left = std::max<qint64>(0, p.expires - QDateTime::currentSecsSinceEpoch());
            if (!micUrl_.isEmpty()) {
                info_->setText(TR("Olvasd be a kódot a telefon kamerájával, vagy nyisd meg ezt a címet: %1. Ha a telefon a tanúsítványra figyelmeztet, "
                                  "lépj tovább a webhelyre. Egyszer használható, még %2:%3-ig érvényes.")
                                   .arg(micUrl_).arg(left / 60).arg(left % 60, 2, 10, QLatin1Char('0')));
                break;
            }
            info_->setText(TR("Nyisd meg az eszköz böngészőjében ezt a címet: %1, és írd be a kódot. Egyszer használható, még "
                              "%2:%3-ig érvényes.")
                               .arg(rc_->urls().join(TR(" vagy ")))
                               .arg(left / 60)
                               .arg(left % 60, 2, 10, QLatin1Char('0')));
            break;
        }
        case Pairing::Requested:
            code_->hide();
            qr_->hide();
            check_->setText(p.check);
            info_->setText(TR("A(z) „%1” párosítást kér. Ugyanez a szám látszik a böngészőben? Csak akkor engedélyezd, ha "
                              "pontosan egyezik.").arg(p.deviceName));
            break;
        case Pairing::Done:
            code_->hide();
            qr_->hide();
            info_->setText(micUrl_.isEmpty() ? TR("Párosítva. A böngészőben megjelenik a vezérlőfelület.") : TR("Párosítva. A telefonon be lehet kapcsolni a mikrofont."));
            break;
        case Pairing::Failed:
            code_->hide();
            qr_->hide();
            info_->setText(p.error);
            break;
        }
    }

    RemoteControl *rc_;
    QLineEdit *name_;
    std::unique_ptr<RightsBoxes> rights_;
    QPushButton *start_, *approve_, *reject_;
    QLabel *code_, *info_, *check_, *qr_;
    QString micUrl_;
};

} // namespace

QDialog *makePairDialog(RemoteControl *rc, QWidget *parent, int rights, const QString &micUrl)
{
    auto *d = new PairDialog(rc, parent, rights, micUrl);
    d->setAttribute(Qt::WA_DeleteOnClose);
    return d;
}

QPixmap qrPixmap(const QString &text, int pixels)
{
    const qrcodegen::QrCode qr = qrcodegen::QrCode::encodeText(text.toUtf8().constData(), qrcodegen::QrCode::Ecc::MEDIUM);
    const int n = qr.getSize() + 8, k = std::max(1, pixels / n);         // négy modulnyi világos keret kell köré
    QImage im(n * k, n * k, QImage::Format_RGB32);
    im.fill(Qt::white);
    QPainter p(&im);
    for (int y = 0; y < qr.getSize(); ++y)
        for (int x = 0; x < qr.getSize(); ++x)
            if (qr.getModule(x, y)) p.fillRect((x + 4) * k, (y + 4) * k, k, k, Qt::black);
    p.end();
    return QPixmap::fromImage(im);
}

void SettingsDialog::addRemoteControlPage(QVBoxLayout *root)
{
    RemoteControl *rc = main_->remoteControl();
    const RemoteControl::Config cfg = RemoteControl::loadConfig();

    root->addWidget(small(TR("A párosított böngészők (szerkesztő, technikus – a stúdió hálózatán vagy VPN-en át) vezérelhetik az "
                             "adást. Az Éter maga szolgálja ki a vezérlőoldalt, csak az alább megadott hálózatokról, és minden "
                             "parancsot az eszköz saját kulcsával ellenőriz. Sima HTTP: belső hálózatra és VPN-re való, ne tedd "
                             "elérhetővé az internetről. A leírás: docs/remote-control.md.")));
    auto *top = new QHBoxLayout;
    auto *on = new QCheckBox(TR("Távoli vezérlés böngészőből"));
    on->setObjectName("remoteCtlEnabled");
    on->setChecked(cfg.enabled);
    QFont bf = on->font();
    bf.setBold(true);
    on->setFont(bf);
    auto *status = new QLabel;
    status->setObjectName("small");
    status->setWordWrap(true);
    auto *kill = new QPushButton(TR("Minden távoli vezérlés letiltása most"));
    kill->setObjectName("danger");
    top->addWidget(on);
    top->addWidget(status, 1);
    top->addWidget(kill);
    root->addLayout(top);

    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(10);
    grid->addWidget(new QLabel(TR("Port")), 0, 0);
    auto *port = new QSpinBox;
    port->setObjectName("remoteCtlPort");
    port->setRange(1024, 65535);
    port->setValue(cfg.port);
    auto *listen = new QComboBox;
    listen->setObjectName("remoteCtlListen");
    listen->addItem(TR("minden hálózati címen"), QString());
    for (const QHostAddress &a : QNetworkInterface::allAddresses())
        if (!a.isLinkLocal() && a.protocol() == QAbstractSocket::IPv4Protocol) listen->addItem(a.toString(), a.toString());
    if (listen->findData(cfg.listen) < 0) listen->addItem(cfg.listen, cfg.listen);
    listen->setCurrentIndex(std::max(0, listen->findData(cfg.listen)));
    auto *portRow = new QHBoxLayout;
    portRow->addWidget(port);
    portRow->addWidget(new QLabel(TR("cím")));
    portRow->addWidget(listen, 1);
    grid->addLayout(portRow, 0, 1);
    grid->addWidget(new QLabel(TR("Engedélyezett hálózatok")), 1, 0, Qt::AlignTop);
    auto *networks = new QPlainTextEdit(cfg.networks.join(QLatin1Char('\n')));
    networks->setObjectName("remoteCtlNetworks");
    networks->setFixedHeight(82);
    networks->setToolTip(TR("Soronként egy hálózat (például 192.168.1.0/24, 10.8.0.0/24). Más címről a kapcsolatot az Éter azonnal bontja."));
    grid->addWidget(networks, 1, 1);
    grid->addWidget(new QLabel(TR("Gépnév (ha névvel érik el)")), 2, 0);
    auto *hostNames = new QLineEdit(cfg.hostNames.join(QStringLiteral(", ")));
    hostNames->setPlaceholderText(TR("nem kötelező; például studio-pc.radio.lan"));
    grid->addWidget(hostNames, 2, 1);
    grid->addWidget(new QLabel(TR("Letiltás billentyűje")), 3, 0);
    {
        // A billentyű a Gyorsbillentyűk oldalon állítható; itt csak látszik.
        auto *killRow = new QHBoxLayout;
        auto *killKey = new QLabel;
        auto showKey = [killKey] {
            const QString k = Shortcuts::instance().key(QStringLiteral("remote_kill"));
            killKey->setText(k.isEmpty() ? TR("nincs") : Shortcuts::display(k));
        };
        showKey();
        connect(&Shortcuts::instance(), &Shortcuts::changed, killKey, showKey);
        auto *killLink = new QPushButton(TR("Gyorsbillentyűk…"));
        connect(killLink, &QPushButton::clicked, this, [this] { showPage(TR("Gyorsbillentyűk")); });
        killRow->addWidget(killKey);
        killRow->addWidget(killLink);
        killRow->addStretch(1);
        grid->addLayout(killRow, 3, 1);
    }
    grid->setColumnStretch(1, 1);
    root->addLayout(grid);
    root->addWidget(small(TR("Windowson a tűzfal az első bekapcsoláskor megkérdezi, fogadhat-e kapcsolatot az Éter: csak a magán "
                             "hálózatokon engedd. A böngészőben a fenti állapotsorban látható címet kell megnyitni.")));
    auto *apply = new QPushButton(TR("Alkalmazás"));
    auto *applyRow = new QHBoxLayout;
    applyRow->addWidget(apply);
    applyRow->addStretch(1);
    root->addLayout(applyRow);

    // Eszközök
    auto *devHead = new QHBoxLayout;
    devHead->addWidget(caption(TR("PÁROSÍTOTT ESZKÖZÖK")));
    devHead->addStretch(1);
    auto *pair = new QPushButton(TR("+ Új eszköz párosítása…"));
    pair->setObjectName("primary");
    devHead->addWidget(pair);
    root->addLayout(devHead);
    auto *table = new QTableWidget;
    table->setObjectName("remoteDevices");
    table->setColumnCount(4);
    table->setHorizontalHeaderLabels({TR("Eszköz"), TR("Jogok"), TR("Utoljára"), TR("Azonosító")});
    table->verticalHeader()->hide();
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Stretch);
    table->setMinimumHeight(140);
    root->addWidget(table);
    auto *devBtns = new QHBoxLayout;
    auto *rightsBtn = new QPushButton(TR("Jogok…"));
    auto *blockBtn = new QPushButton(TR("Letiltás"));
    auto *delBtn = new QPushButton(TR("Törlés"));
    delBtn->setObjectName("danger");
    devBtns->addWidget(rightsBtn);
    devBtns->addWidget(blockBtn);
    devBtns->addWidget(delBtn);
    devBtns->addStretch(1);
    root->addLayout(devBtns);

    // Védelem
    root->addWidget(caption(TR("VÉDELEM")));
    auto *prot = new QGridLayout;
    prot->addWidget(new QLabel(TR("Parancs érvényessége")), 0, 0);
    auto *window = new QSpinBox;
    window->setRange(5, 60);
    window->setSuffix(TR(" mp"));
    window->setValue(cfg.windowSec);
    prot->addWidget(window, 0, 1);
    prot->addWidget(small(TR("a később érkező parancs elveszik (a gépek órája legyen pontos)")), 0, 2);
    prot->addWidget(new QLabel(TR("Legfeljebb parancs percenként")), 1, 0);
    auto *perMin = new QSpinBox;
    perMin->setRange(1, 300);
    perMin->setValue(cfg.perMinute);
    prot->addWidget(perMin, 1, 1);
    prot->addWidget(small(TR("eszközönként")), 1, 2);
    prot->setColumnStretch(2, 1);
    root->addLayout(prot);
    root->addWidget(small(TR("Élő parancs (Következő, üzemmód, cartwall, megállítás) csak akkor megy, ha az állapotsoron a "
                             "„Távoli élő” be van kapcsolva; az Éter indulásakor mindig kikapcsol. A távoli Megállítás előtt a "
                             "stúdióban hangjelzés szól, és 5 mp-ig visszavonható.")));

    // Napló
    root->addWidget(caption(TR("TÁVOLI PARANCSOK NAPLÓJA")));
    auto *log = new QListWidget;
    log->setObjectName("remoteLog");
    log->setMinimumHeight(120);
    root->addWidget(log);
    auto *keyRow = new QHBoxLayout;
    auto *renew = new QPushButton(TR("Új Éter kulcs…"));
    renew->setToolTip(TR("Új kulcspár az Éternek; utána minden eszközt újra kell párosítani"));
    keyRow->addWidget(renew);
    keyRow->addStretch(1);
    root->addLayout(keyRow);
    root->addStretch(1);

    auto fillDevices = [rc, table] {
        const QString sel = table->currentRow() >= 0 && table->item(table->currentRow(), 3) ? table->item(table->currentRow(), 3)->text() : QString();
        const QVector<Device> list = rc->devices();
        table->setRowCount(list.size());
        for (int i = 0; i < list.size(); ++i) {
            const Device &d = list[i];
            table->setItem(i, 0, new QTableWidgetItem(d.blocked ? TR("%1 (letiltva)").arg(d.name) : d.name));
            table->setItem(i, 1, new QTableWidgetItem(rightsText(d.rights)));
            table->setItem(i, 2, new QTableWidgetItem(ago(d.lastSeen)));
            table->setItem(i, 3, new QTableWidgetItem(d.id));
            if (d.blocked)
                for (int c = 0; c < 4; ++c) table->item(i, c)->setForeground(theme::c("#9aa3af"));
            if (d.id == sel) table->selectRow(i);
        }
        table->resizeColumnToContents(0);
    };
    auto fillLog = [rc, log] {
        log->clear();
        for (const LogEntry &e : rc->log()) {
            auto *it = new QListWidgetItem(QStringLiteral("%1  %2  %3").arg(e.at.toString("HH:mm:ss"), e.device.isEmpty() ? TR("stúdió") : e.device, e.what));
            if (!e.ok) it->setForeground(theme::c("#ff8a84"));
            log->addItem(it);
        }
    };
    auto updateStatus = [rc, status, kill, pair] {
        status->setText(rc->statusText());
        kill->setEnabled(rc->config().enabled);
        pair->setEnabled(rc->config().enabled);
    };
    fillDevices();
    fillLog();
    updateStatus();
    connect(rc, &RemoteControl::devicesChanged, table, fillDevices);
    connect(rc, &RemoteControl::logChanged, log, fillLog);
    connect(rc, &RemoteControl::statusChanged, status, updateStatus);
    auto *tick = new QTimer(status);
    connect(tick, &QTimer::timeout, status, updateStatus);
    tick->start(1000);

    auto currentId = [table] {
        const int r = table->currentRow();
        return r >= 0 && table->item(r, 3) ? table->item(r, 3)->text() : QString();
    };
    connect(apply, &QPushButton::clicked, this, [this, on, port, listen, networks, hostNames, window, perMin] {
        RemoteControl::Config c = RemoteControl::loadConfig();
        QStringList nets;
        for (const QString &line : networks->toPlainText().split(QLatin1Char('\n'), Qt::SkipEmptyParts)) {
            const QString n = line.trimmed();
            if (n.isEmpty()) continue;
            if (QHostAddress::parseSubnet(n).first.isNull()) {
                QMessageBox::warning(this, TR("Távoli vezérlés"), TR("Hibás hálózat: %1 (például 192.168.1.0/24)").arg(n));
                return;
            }
            if (QHostAddress::parseSubnet(n).second == 0) {
                QMessageBox::warning(this, TR("Távoli vezérlés"), TR("A(z) %1 minden címet megenged, az internetet is. Adj meg szűkebb hálózatot.").arg(n));
                return;
            }
            nets << n;
        }
        if (on->isChecked() && nets.isEmpty()) {
            QMessageBox::warning(this, TR("Távoli vezérlés"), TR("Adj meg legalább egy engedélyezett hálózatot."));
            return;
        }
        c.enabled = on->isChecked();
        c.port = port->value();
        c.listen = listen->currentData().toString();
        c.networks = nets;
        c.hostNames.clear();
        for (const QString &h : hostNames->text().split(QLatin1Char(','), Qt::SkipEmptyParts))
            if (!h.trimmed().isEmpty()) c.hostNames << h.trimmed();
        c.windowSec = window->value();
        c.perMinute = perMin->value();
        RemoteControl::saveConfig(c);
        main_->reconfigureRemoteControl();
    });
    connect(kill, &QPushButton::clicked, this, [rc, on] {
        rc->disableAll();
        on->setChecked(false);
    });
    connect(pair, &QPushButton::clicked, this, [this, rc] {
        makePairDialog(rc, this, View | Playlist | Live)->show();
    });
    connect(rightsBtn, &QPushButton::clicked, this, [this, rc, currentId] {
        const QString id = currentId();
        for (const Device &d : rc->devices())
            if (d.id == id) {
                QDialog dlg(this);
                dlg.setWindowTitle(TR("Jogok – %1").arg(d.name));
                auto *v = new QVBoxLayout(&dlg);
                RightsBoxes boxes(v, d.rights);
                auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
                connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
                connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
                v->addWidget(bb);
                if (dlg.exec() == QDialog::Accepted) rc->setRights(id, boxes.value());
            }
    });
    connect(blockBtn, &QPushButton::clicked, this, [rc, currentId] {
        const QString id = currentId();
        for (const Device &d : rc->devices())
            if (d.id == id) rc->setBlocked(id, !d.blocked);
    });
    connect(table, &QTableWidget::currentCellChanged, blockBtn, [rc, currentId, blockBtn] {
        for (const Device &d : rc->devices())
            if (d.id == currentId()) blockBtn->setText(d.blocked ? TR("Engedélyezés") : TR("Letiltás"));
    });
    connect(delBtn, &QPushButton::clicked, this, [this, rc, currentId] {
        const QString id = currentId();
        if (id.isEmpty()) return;
        if (QMessageBox::question(this, TR("Távoli vezérlés"), TR("Törlöd az eszközt? Újra párosítani kell, ha még kell.")) == QMessageBox::Yes)
            rc->removeDevice(id);
    });
    connect(renew, &QPushButton::clicked, this, [this, rc] {
        if (QMessageBox::question(this, TR("Távoli vezérlés"),
                                  TR("Új Éter kulcs: minden párosított eszköz érvénytelenné válik, és újra párosítani kell. Mehet?"))
            != QMessageBox::Yes)
            return;
        QString err;
        if (!rc->renewKey(&err)) QMessageBox::warning(this, TR("Távoli vezérlés"), err);
    });
}
