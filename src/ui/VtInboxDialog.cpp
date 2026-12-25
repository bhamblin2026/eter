#include "ui/VtInboxDialog.h"

#include "core/StationTime.h"
#include "i18n.h"
#include "net/RemoteVt.h"
#include "ui/Access.h"
#include "ui/MainWindow.h"
#include "ui/Theme.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>

VtInboxDialog::VtInboxDialog(MainWindow *main, RemoteVt *vt) : QDialog(main), main_(main), vt_(vt)
{
    setObjectName("vtInbox");
    setWindowTitle(TR("Beérkezett voice trackek"));
    resize(900, 460);
    setAttribute(Qt::WA_DeleteOnClose);
    Access::tag(this, Access::Playlist);
    auto *v = new QVBoxLayout(this);
    table_ = new QTableWidget(0, 5);
    table_->setObjectName("vtInboxTable");
    table_->setHorizontalHeaderLabels({TR("Eszköz"), TR("Hová"), TR("Hossz"), TR("Érkezett"), TR("Állapot")});
    table_->verticalHeader()->hide();
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->horizontalHeader()->setStretchLastSection(true);
    table_->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft | Qt::AlignVCenter);
    const int w[] = {120, 280, 60, 120};
    for (int i = 0; i < 4; ++i) table_->setColumnWidth(i, w[i]);
    v->addWidget(table_, 1);
    info_ = new QLabel(TR("A jóváhagyott felvétel a két elem közé kerül, úgy, ahogy a telefonon elhangzott, és a hangtár Voice track kategóriájába. "
                          "Hogy kinek nem kell jóváhagyás, azt az eszköz jogainál adhatod meg."));
    info_->setObjectName("small");
    info_->setWordWrap(true);
    v->addWidget(info_);
    auto *h = new QHBoxLayout;
    play_ = new QPushButton;
    play_->setObjectName("vtPlay");
    Access::free(play_);
    reject_ = new QPushButton(TR("Elutasítás"));
    reject_->setObjectName("vtReject");
    approve_ = new QPushButton(TR("Jóváhagyás"));
    approve_->setObjectName("vtApprove");
    approve_->setProperty("accent", true);
    auto *close = new QPushButton(TR("Bezárás"));
    Access::free(close);
    Access::free(table_);
    h->addWidget(play_);
    h->addStretch(1);
    h->addWidget(reject_);
    h->addWidget(approve_);
    h->addWidget(close);
    v->addLayout(h);
    connect(close, &QPushButton::clicked, this, &QDialog::close);
    connect(table_, &QTableWidget::itemSelectionChanged, this, &VtInboxDialog::buttons);
    connect(vt_, &RemoteVt::takesChanged, this, &VtInboxDialog::refresh);
    connect(play_, &QPushButton::clicked, this, [this] {
        main_->previewTake(current());
        buttons();
    });
    connect(approve_, &QPushButton::clicked, this, [this] {
        QString why;
        if (!main_->approveTake(current(), &why) && !why.isEmpty()) QMessageBox::information(this, windowTitle(), why);
    });
    connect(reject_, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, windowTitle(), TR("Elutasítod a felvételt? A hangja törlődik; a küldője látja, hogy nem fogadtátok el.")) == QMessageBox::Yes)
            vt_->setState(current(), RemoteVt::Rejected, TR("elutasítva"));
    });
    auto *t = new QTimer(this);                              // az előhallgatás vége, és a közben változó playlist
    connect(t, &QTimer::timeout, this, &VtInboxDialog::buttons);
    t->start(700);
    refresh();
    if (table_->rowCount()) table_->selectRow(0);
}

QString VtInboxDialog::current() const
{
    const int r = table_->currentRow();
    return r >= 0 && table_->item(r, 0) ? table_->item(r, 0)->data(Qt::UserRole).toString() : QString();
}

void VtInboxDialog::refresh()
{
    const QString keep = current();
    const QSignalBlocker b(table_);
    table_->setRowCount(0);
    // Elöl, ami vár.
    QVector<RemoteVt::Take> list;
    for (int pass = 0; pass < 2; ++pass)
        for (const RemoteVt::Take &t : vt_->takes())
            if ((t.state == RemoteVt::Waiting) == (pass == 0)) list << t;
    for (const RemoteVt::Take &t : std::as_const(list)) {
        const int r = table_->rowCount();
        table_->insertRow(r);
        const QString state = t.state == RemoteVt::Waiting ? (t.note.isEmpty() ? TR("jóváhagyásra vár") : t.note) : t.note;
        const QStringList c{t.name, TR("%1, %2 után").arg(t.when, t.fromTitle), QStringLiteral("%1:%2").arg(t.ms / 60000).arg(t.ms / 1000 % 60, 2, 10, QLatin1Char('0')),
                            eter::local(t.at).toString(QStringLiteral("MM. dd. HH:mm")), state};
        for (int k = 0; k < c.size(); ++k) {
            auto *it = new QTableWidgetItem(c[k]);
            it->setToolTip(k == 1 ? t.fromTitle + QStringLiteral(" → ") + t.toTitle : c[k]);
            if (k == 4) it->setForeground(t.state == RemoteVt::Waiting ? theme::amberSoft : t.state == RemoteVt::Rejected ? theme::muted : theme::green);
            table_->setItem(r, k, it);
        }
        table_->item(r, 0)->setData(Qt::UserRole, t.id);
        if (t.id == keep) table_->setCurrentCell(r, 0);
    }
    if (table_->currentRow() < 0 && table_->rowCount()) table_->setCurrentCell(0, 0);
    buttons();
}

void VtInboxDialog::buttons()
{
    const RemoteVt::Take *t = vt_->take(current());
    play_->setText(main_->previewActive() ? TR("■  Stop") : TR("▶  Meghallgatás"));
    play_->setEnabled(main_->previewActive() || (t && t->state != RemoteVt::Rejected));
    approve_->setEnabled(t && t->state == RemoteVt::Waiting);
    reject_->setEnabled(t && t->state == RemoteVt::Waiting);
}
