#include "ServerConfigDialog.h"

#include "db/ServerSync.h"
#include "i18n.h"

#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

namespace serverdlg {

bool edit(QWidget *parent)
{
    const sqlsrv::Config cfg = sqlsrv::Config::load();
    QDialog dlg(parent);
    dlg.setWindowTitle(TR("Adatbázis-szerver"));
    auto *v = new QVBoxLayout(&dlg);
    auto *form = new QFormLayout;
    auto *host = new QLineEdit(cfg.host);
    host->setObjectName("srvHost");
    auto *port = new QSpinBox;
    port->setRange(1, 65535);
    port->setValue(cfg.port);
    auto *user = new QLineEdit(cfg.user);
    auto *pass = new QLineEdit(cfg.password);
    pass->setEchoMode(QLineEdit::Password);
    auto *dbName = new QLineEdit(cfg.database);
    form->addRow(TR("Kiszolgáló (cím)"), host);
    form->addRow(TR("Port"), port);
    form->addRow(TR("Felhasználó"), user);
    form->addRow(TR("Jelszó"), pass);
    form->addRow(TR("Adatbázis neve"), dbName);
    v->addLayout(form);
    auto *noVerify = new QCheckBox(TR("A szerver tanúsítványát nem ellenőrzi (helyi hálózat, saját aláírású tanúsítvány)"));
    noVerify->setChecked(!cfg.verifyCert);
    v->addWidget(noVerify);
    auto *test = new QPushButton(TR("Kapcsolat tesztelése"));
    auto *result = new QLabel;
    result->setWordWrap(true);
    result->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(test, 0, Qt::AlignLeft);
    v->addWidget(result);
    auto current = [=] {
        sqlsrv::Config c = cfg;
        c.host = host->text().trimmed();
        c.port = port->value();
        c.user = user->text();
        c.password = pass->text();
        c.database = dbName->text().trimmed();
        c.verifyCert = !noVerify->isChecked();
        return c;
    };
    QObject::connect(test, &QPushButton::clicked, &dlg, [=] {
        const sqlsrv::Config c = current();
        if (!c.complete()) {
            result->setText(TR("Add meg a kiszolgálót, a felhasználót és az adatbázis nevét."));
            return;
        }
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const sqlsrv::ServerInfo i = sqlsrv::probe(c);
        QApplication::restoreOverrideCursor();
        result->setText(i.ok ? TR("Kapcsolódva: %1.").arg(i.version) : TR("Nem sikerült kapcsolódni: %1").arg(i.error));
        result->setStyleSheet(i.ok ? QStringLiteral("color: #45d483;") : QStringLiteral("color: #ff8f85;"));
    });
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel);
    v->addWidget(bb);
    QObject::connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    dlg.resize(520, dlg.sizeHint().height());
    if (dlg.exec() != QDialog::Accepted) return false;
    current().save();
    return true;
}

} // namespace serverdlg
