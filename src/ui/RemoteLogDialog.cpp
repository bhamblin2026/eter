#include "core/StationTime.h"
#include "ui/Theme.h"
#include "RemoteLogDialog.h"
#include "Widgets.h"
#include "i18n.h"

#include <QComboBox>
#include <QDateTime>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>

RemoteLogDialog::RemoteLogDialog(QWidget *parent) : QDialog(parent)
{
    setObjectName("remoteLogDialog");
    setWindowTitle(TR("Távoli módosítások"));
    resize(1000, 600);
    auto *v = new QVBoxLayout(this);
    auto *about = new QLabel(TR("Ki, mikor, mit módosított a távoli szerkesztőből és a böngészős távvezérlőből. A napló ezen a gépen készül, két évig marad meg."));
    about->setObjectName("small");
    about->setWordWrap(true);
    v->addWidget(about);
    auto *top = new QHBoxLayout;
    period_ = new QComboBox;
    period_->setAccessibleName(TR("Időszak"));
    period_->addItem(TR("Ma"), 0);
    period_->addItem(TR("Utolsó 7 nap"), 6);
    period_->addItem(TR("Utolsó 30 nap"), 29);
    period_->addItem(TR("Mind"), 760);
    period_->setCurrentIndex(1);
    who_ = new QComboBox;
    who_->setAccessibleName(TR("Felhasználó"));
    who_->setMinimumWidth(180);
    search_ = new QLineEdit;
    search_->setPlaceholderText(TR("Keresés…"));
    search_->setClearButtonEnabled(true);
    auto *again = new QPushButton(TR("Frissítés"));
    top->addWidget(period_);
    top->addWidget(who_);
    top->addWidget(search_, 1);
    top->addWidget(again);
    v->addLayout(top);
    table_ = new QTableWidget(0, 5);
    theme::stripeTable(table_);
    table_->setObjectName("remoteLogTable");
    table_->setHorizontalHeaderLabels({TR("Mikor"), TR("Felhasználó"), TR("Honnan"), TR("Hol"), TR("Mit")});
    table_->verticalHeader()->hide();
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setShowGrid(false);
    table_->horizontalHeader()->setStretchLastSection(true);
    table_->setColumnWidth(0, 150);
    table_->setColumnWidth(1, 130);
    table_->setColumnWidth(2, 130);
    table_->setColumnWidth(3, 140);
    makeColumnsResizable(table_, QStringLiteral("remoteLog"));
    v->addWidget(table_, 1);
    auto *bottom = new QHBoxLayout;
    info_ = new QLabel;
    info_->setObjectName("small");
    auto *csv = new QPushButton(TR("Mentés CSV-be…"));
    auto *close = new QPushButton(TR("Bezárás"));
    bottom->addWidget(info_, 1);
    bottom->addWidget(csv);
    bottom->addWidget(close);
    v->addLayout(bottom);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    connect(csv, &QPushButton::clicked, this, &RemoteLogDialog::saveCsv);
    connect(again, &QPushButton::clicked, this, &RemoteLogDialog::load);
    connect(period_, &QComboBox::currentIndexChanged, this, &RemoteLogDialog::load);
    connect(who_, &QComboBox::currentIndexChanged, this, &RemoteLogDialog::fill);
    connect(search_, &QLineEdit::textChanged, this, &RemoteLogDialog::fill);
    load();
}

void RemoteLogDialog::load()
{
    const QDate today = eter::today();
    all_ = rmtlog::read(today.addDays(-period_->currentData().toInt()), today);
    const QString keep = who_->currentData().toString();
    {
        const QSignalBlocker b(who_);
        who_->clear();
        who_->addItem(TR("Mindenki"), QString());
        QStringList names;
        for (const rmtlog::Entry &e : std::as_const(all_))
            if (!names.contains(e.who)) names << e.who;
        names.sort(Qt::CaseInsensitive);
        for (const QString &n : std::as_const(names)) who_->addItem(n, n);
        who_->setCurrentIndex(std::max(0, who_->findData(keep)));
    }
    fill();
}

void RemoteLogDialog::fill()
{
    const QString who = who_->currentData().toString(), q = search_->text().trimmed();
    shown_.clear();
    for (const rmtlog::Entry &e : std::as_const(all_))
        if ((who.isEmpty() || e.who == who) && (q.isEmpty() || e.what.contains(q, Qt::CaseInsensitive) || e.area.contains(q, Qt::CaseInsensitive))) shown_ << e;
    constexpr int kRows = 5000;                       // ennyit mutat a táblázat; a CSV mindet tartalmazza
    const int n = std::min<int>(int(shown_.size()), kRows);
    table_->setRowCount(n);
    for (int r = 0; r < n; ++r) {
        const rmtlog::Entry &e = shown_[r];
        const QString cells[5] = {eter::local(e.at).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")), e.who, e.from, e.area, e.what};
        for (int c = 0; c < 5; ++c) {
            auto *it = new QTableWidgetItem(cells[c]);
            if (c == 4) it->setToolTip(e.what);
            table_->setItem(r, c, it);
        }
    }
    info_->setText(shown_.isEmpty() ? TR("Nincs bejegyzés.") : TR("%1 bejegyzés").arg(shown_.size()));
}

void RemoteLogDialog::saveCsv()
{
    const QString path = QFileDialog::getSaveFileName(this, TR("Mentés CSV-be"), TR("tavoli-modositasok") + QStringLiteral(".csv"), QStringLiteral("CSV (*.csv)"));
    if (path.isEmpty()) return;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        QMessageBox::warning(this, windowTitle(), TR("A fájl nem írható: %1").arg(path));
        return;
    }
    // Képletként értelmezhető kezdet ne fusson le a táblázatkezelőben (a szöveget távoli felhasználó is írhatja).
    auto field = [](QString s) {
        if (!s.isEmpty() && QStringLiteral("=+-@").contains(s[0])) s.prepend(QLatin1Char('\''));
        return QStringLiteral("\"") + s.replace(QLatin1Char('"'), QStringLiteral("\"\"")) + QStringLiteral("\"");
    };
    QString out = QChar(0xFEFF) + QStringList{field(TR("Mikor")), field(TR("Felhasználó")), field(TR("Honnan")), field(TR("Hol")), field(TR("Mit"))}.join(QLatin1Char(';')) + QStringLiteral("\r\n");
    for (const rmtlog::Entry &e : std::as_const(shown_))
        out += QStringList{field(eter::local(e.at).toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))), field(e.who), field(e.from), field(e.area), field(e.what)}.join(QLatin1Char(';')) + QStringLiteral("\r\n");
    f.write(out.toUtf8());
}
