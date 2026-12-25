// Beállítások → Távoli mikrofon: be- és kikapcsolás, a HTTPS-cím (saját tanúsítvány, Tailscale vagy fájl), a megnyitás, a
// késés és a hang beállításai, a telefon párosítása (docs/remote-control.md).
#include "ui/SettingsDialog.h"

#include "i18n.h"
#include "net/RemoteControl.h"
#include "net/RemoteMic.h"
#include "net/RemoteVt.h"
#include "ui/MainWindow.h"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QVBoxLayout>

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

QWidget *withHint(QWidget *w, const QString &hint)
{
    auto *box = new QWidget;
    auto *v = new QVBoxLayout(box);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(3);
    v->addWidget(w, 0, Qt::AlignLeft);
    v->addWidget(small(hint));
    return box;
}

} // namespace

void SettingsDialog::addRemoteMicPage(QVBoxLayout *root)
{
    RemoteMic *rm = main_->remoteMic();
    const RemoteMic::Config cfg = RemoteMic::loadConfig();
    auto combo = [](std::initializer_list<QString> items, int current) {
        auto *c = new QComboBox;
        for (const QString &t : items) c->addItem(t);
        c->setCurrentIndex(current);
        return c;
    };
    auto form = [root] {
        auto *f = new QFormLayout;
        f->setHorizontalSpacing(14);
        f->setVerticalSpacing(10);
        root->addLayout(f);
        return f;
    };

    root->addWidget(small(TR("Egy telefon vagy laptop böngészője a hálózaton az adás mikrofonja lehet. A telefon adásba kér, a stúdió engedélyezi, és "
                             "ő nyitja meg a mikrofont. A hang az A lejátszó kimenetén, az adásba keverve szól, így a stream és a rögzítés is viszi.")));
    auto *top = new QHBoxLayout;
    auto *on = new QCheckBox(TR("Bekapcsolva"));
    on->setObjectName("remoteMicOn");
    on->setChecked(cfg.enabled);
    auto *port = new QSpinBox;
    port->setRange(1024, 65535);
    port->setValue(cfg.port);
    top->addWidget(on);
    top->addSpacing(12);
    top->addWidget(new QLabel(TR("Port")));
    top->addWidget(port);
    top->addStretch(1);
    root->addLayout(top);
    auto *status = small(QString());
    status->setObjectName("remoteMicStatus");
    status->setTextInteractionFlags(Qt::TextSelectableByMouse);
    root->addWidget(status);

    root->addWidget(caption(TR("ESZKÖZÖK")));
    auto *devRow = new QHBoxLayout;
    auto *pair = new QPushButton(TR("Új eszköz párosítása…"));
    pair->setObjectName("primary");
    auto *devices = new QPushButton(TR("Párosított eszközök és jogok…"));
    devRow->addWidget(pair);
    devRow->addWidget(devices);
    devRow->addStretch(1);
    root->addLayout(devRow);

    root->addWidget(caption(TR("BIZTONSÁGOS CÍM (HTTPS)")));
    QFormLayout *f = form();
    auto *cert = combo({TR("az Éter saját tanúsítványa"), TR("Tailscale-cím"), TR("saját tanúsítványfájl")}, cfg.cert);
    cert->setObjectName("remoteMicCert");
    f->addRow(TR("Tanúsítvány"), withHint(cert, TR("A böngésző csak HTTPS-címen adja oda a mikrofont. Az Éter saját tanúsítványánál a telefon első alkalommal "
                                                   "figyelmeztet; a másik kettőnél nem.")));
    auto *files = new QWidget;
    auto *fg = new QFormLayout(files);
    fg->setContentsMargins(0, 0, 0, 0);
    auto fileEdit = [this, fg](const QString &label, const QString &value) {
        auto *w = new QWidget;
        auto *h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        auto *e = new QLineEdit(value);
        auto *b = new QPushButton(TR("Tallózás…"));
        h->addWidget(e, 1);
        h->addWidget(b);
        connect(b, &QPushButton::clicked, this, [this, e] {
            const QString p = QFileDialog::getOpenFileName(this, TR("Távoli mikrofon"), e->text(), TR("PEM fájlok (*.pem *.crt *.cer *.key);;Minden fájl (*)"));
            if (p.isEmpty()) return;
            e->setText(p);
            emit e->editingFinished();
        });
        fg->addRow(label, w);
        return e;
    };
    auto *certFile = fileEdit(TR("Tanúsítvány (PEM)"), cfg.certFile);
    auto *keyFile = fileEdit(TR("Kulcs (PEM)"), cfg.keyFile);
    f->addRow(QString(), files);
    auto *urlRow = new QHBoxLayout;
    auto *url = new QComboBox;
    url->setObjectName("remoteMicUrl");
    url->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    auto *qr = new QPushButton(TR("QR-kód"));
    auto *copy = new QPushButton(TR("Másolás"));
    urlRow->setSpacing(8);
    urlRow->addWidget(url);
    urlRow->addWidget(qr);
    urlRow->addWidget(copy);
    urlRow->addStretch(1);
    f->addRow(TR("Cím a telefonnak"), urlRow);
    auto *finger = small(QString());
    finger->setTextInteractionFlags(Qt::TextSelectableByMouse);
    f->addRow(TR("Ujjlenyomat"), finger);

    root->addWidget(caption(TR("ADÁS KÖZBEN")));
    f = form();
    auto *openOn = combo({TR("a stúdió külön nyitja meg"), TR("az engedélyezés egyben adásba is kapcsol")}, cfg.openOnAllow);
    f->addRow(TR("Megnyitás"), withHint(openOn, TR("Kivétel az eszköz, amely „Megnyitás a stúdió nélkül” jogot kapott.")));
    const int duckDb = int(std::lround(QSettings().value("mic/duckDb", -12.0).toDouble()));
    auto *duck = combo({TR("nem halkul"), TR("mint a stúdió mikrofonjánál (%1 dB)").arg(duckDb)}, cfg.duck);
    duck->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Fixed);
    f->addRow(TR("Zene a beszéd alatt"), duck);
    auto *lat = combo({TR("gyors (kb. 0,08 mp)"), TR("kiegyensúlyozott (kb. 0,15 mp)"), TR("biztos (kb. 0,4 mp)")}, cfg.latency);
    f->addRow(TR("Késés és biztonság"), withHint(lat, TR("Gyenge Wi-Finél a gyors akadozhat. A mért késés a panelen látszik. A következő csatlakozástól érvényes.")));
    auto *drop = new QSpinBox;
    drop->setRange(1, 30);
    drop->setSuffix(TR(" mp"));
    drop->setValue(cfg.dropSecs);
    f->addRow(TR("Ha megszakad"), withHint(drop, TR("Ennyi csend után a mikrofon zár, és a zene visszajön. Újracsatlakozás után zárva marad.")));
    auto *proc = new QCheckBox(TR("egyenletes hangerő, kompresszor és limiter a beszédre"));
    proc->setChecked(cfg.process);
    f->addRow(TR("Hangfeldolgozás"), proc);
    auto *prog = new QCheckBox(TR("az adás visszaküldése a fülhallgatóba, az eszköz saját hangja nélkül"));
    prog->setChecked(cfg.sendProgram);
    f->addRow(TR("Adás a telefonra"), withHint(prog, TR("Eszközönként kb. 0,8 Mbit/s oda, és ugyanennyi vissza.")));

    root->addWidget(caption(TR("VOICE TRACK A BÖNGÉSZŐBŐL")));
    f = form();
    auto *vtOn = new QCheckBox(TR("a párosított eszközök voice tracket vehetnek fel a következő órákhoz"));
    vtOn->setObjectName("vtOn");
    vtOn->setChecked(RemoteVt::enabled());
    f->addRow(TR("Voice track"), withHint(vtOn, TR("Az eszköz letölti az óra műsorát a számok végével és elejével, és közéjük beszél. Csak a beszéd jön vissza. "
                                                   "Ami beérkezik, az eszköz jogai szerint jóváhagyásra vár, vagy magától a playlistbe kerül.")));
    auto *vtUrl = new QLabel;
    vtUrl->setObjectName("vtUrl");
    vtUrl->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto *vtRow = new QHBoxLayout;
    vtRow->setSpacing(8);
    auto *vtPair = new QPushButton(TR("Párosítás voice trackhez…"));
    vtPair->setObjectName("vtPair");
    auto *vtInbox = new QPushButton(TR("Beérkezett voice trackek…"));
    vtInbox->setObjectName("vtOpenInbox");
    vtRow->addWidget(vtPair);
    vtRow->addWidget(vtInbox);
    vtRow->addStretch(1);
    f->addRow(TR("Cím a telefonnak"), vtUrl);
    f->addRow(QString(), vtRow);
    auto *vtOnce = new QCheckBox(TR("egyszer használatos: a lejátszás után törlődik a hangtárból"));
    vtOnce->setChecked(QSettings().value(QStringLiteral("remotemic/vtOnce"), false).toBool());
    f->addRow(TR("A felvétel"), vtOnce);
    connect(vtOnce, &QCheckBox::toggled, this, [](bool v) { QSettings().setValue(QStringLiteral("remotemic/vtOnce"), v); });
    connect(vtInbox, &QPushButton::clicked, this, [this] { main_->openVtInbox(); });
    root->addStretch(1);

    auto refresh = [=, this] {
        status->setText(rm->statusText());
        const QString was = url->currentText();
        const QStringList u = rm->running() ? rm->urls() : QStringList();
        url->clear();
        url->addItems(u);
        if (const int i = url->findText(was); i >= 0) url->setCurrentIndex(i);
        for (QWidget *w : std::initializer_list<QWidget *>{url, qr, copy, pair}) w->setEnabled(!u.isEmpty());
        vtPair->setEnabled(!u.isEmpty() && vtOn->isChecked());
        vtUrl->setText(u.isEmpty() || !vtOn->isChecked() ? QStringLiteral("–") : RemoteVt::url(url->currentText()));
        finger->setText(rm->fingerprint().isEmpty() ? QStringLiteral("–") : rm->fingerprint());
        files->setVisible(cert->currentIndex() == RemoteMic::CertFile);
        const bool want = RemoteMic::loadConfig().enabled;
        if (on->isChecked() != want) {
            const QSignalBlocker b(on);
            on->setChecked(want);
        }
    };
    refresh();
    connect(rm, &RemoteMic::statusChanged, status, refresh);
    connect(url, &QComboBox::activated, status, refresh);
    connect(vtOn, &QCheckBox::toggled, this, [=, this](bool v) {
        RemoteVt::setEnabled(v);
        if (v && !on->isChecked()) on->setChecked(true);        // ugyanaz a HTTPS-kiszolgáló
        refresh();
    });
    connect(vtPair, &QPushButton::clicked, this, [this, url] { makePairDialog(main_->remoteControl(), this, remotectl::Vt, RemoteVt::url(url->currentText()))->show(); });
    auto apply = [=, this] {
        RemoteMic::Config c = RemoteMic::loadConfig();
        c.enabled = on->isChecked();
        c.port = port->value();
        c.cert = cert->currentIndex();
        c.certFile = certFile->text().trimmed();
        c.keyFile = keyFile->text().trimmed();
        c.openOnAllow = openOn->currentIndex() == 1;
        c.duck = duck->currentIndex() == 1;
        c.latency = lat->currentIndex();
        c.dropSecs = drop->value();
        c.process = proc->isChecked();
        c.sendProgram = prog->isChecked();
        RemoteMic::saveConfig(c);
        main_->reconfigureRemoteMic();
    };
    connect(on, &QCheckBox::toggled, this, apply);
    connect(port, &QSpinBox::editingFinished, this, [=, this] {
        if (port->value() != RemoteMic::loadConfig().port) apply();
    });
    connect(cert, &QComboBox::activated, this, apply);
    for (QLineEdit *e : {certFile, keyFile})
        connect(e, &QLineEdit::editingFinished, this, [=, this] {
            const RemoteMic::Config c = RemoteMic::loadConfig();
            if (c.certFile != certFile->text().trimmed() || c.keyFile != keyFile->text().trimmed()) apply();
        });
    for (QComboBox *c : {openOn, duck, lat}) connect(c, &QComboBox::activated, this, apply);
    connect(drop, &QSpinBox::editingFinished, this, [=, this] {
        if (drop->value() != RemoteMic::loadConfig().dropSecs) apply();
    });
    connect(proc, &QCheckBox::toggled, this, apply);
    connect(prog, &QCheckBox::toggled, this, apply);
    connect(copy, &QPushButton::clicked, this, [url] { QApplication::clipboard()->setText(url->currentText()); });
    connect(qr, &QPushButton::clicked, this, [this, url] {
        QDialog d(this);
        d.setWindowTitle(TR("Távoli mikrofon"));
        auto *v = new QVBoxLayout(&d);
        auto *pic = new QLabel;
        pic->setAlignment(Qt::AlignCenter);
        pic->setPixmap(qrPixmap(url->currentText(), 280));
        v->addWidget(pic);
        auto *t = new QLabel(url->currentText());
        t->setAlignment(Qt::AlignCenter);
        t->setTextInteractionFlags(Qt::TextSelectableByMouse);
        v->addWidget(t);
        auto *bb = new QDialogButtonBox(QDialogButtonBox::Close);
        connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
        v->addWidget(bb);
        d.exec();
    });
    connect(pair, &QPushButton::clicked, this, [this, url] { makePairDialog(main_->remoteControl(), this, remotectl::Mic, url->currentText())->show(); });
    connect(devices, &QPushButton::clicked, this, [this] { showPage(TR("Távoli vezérlés (böngésző)")); });
}
