#include "core/StationTime.h"
#include "AdReportDialog.h"

#include "i18n.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QFile>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QTextStream>
#include <QVBoxLayout>

#include <algorithm>

namespace {

constexpr int kShownRows = 2000;     // ennyi sort mutat a táblázat; a CSV mindet tartalmazza

QString mmss(qint64 ms)
{
    const qint64 s = (ms + 500) / 1000;
    return QStringLiteral("%1:%2").arg(s / 60).arg(s % 60, 2, 10, QLatin1Char('0'));
}

QString statusLabel(const QString &st)
{
    if (st == QLatin1String("played")) return TR("Lejátszva");
    if (st == QLatin1String("skipped")) return TR("Kihagyva");
    if (st == QLatin1String("missed")) return TR("Nem ment adásba");
    if (st == QLatin1String("expired")) return TR("Késés miatt kimaradt");
    return TR("Betervezve");
}

QString csvField(QString s)
{
    return QStringLiteral("\"") + s.replace(QLatin1Char('"'), QStringLiteral("\"\"")) + QStringLiteral("\"");
}

void fill(QTableWidget *t, const QStringList &header, const QVector<QStringList> &rows, int limit, int numericFrom = -1)
{
    t->setColumnCount(int(header.size()));
    t->setHorizontalHeaderLabels(header);
    const int n = std::min<int>(int(rows.size()), limit);
    t->setRowCount(n);
    for (int r = 0; r < n; ++r)
        for (int c = 0; c < header.size() && c < rows[r].size(); ++c) {
            auto *it = new QTableWidgetItem(rows[r][c]);
            if (numericFrom >= 0 && c >= numericFrom && c < numericFrom + 3) it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            t->setItem(r, c, it);
        }
}

} // namespace

AdReportDialog::AdReportDialog(Database *db, const QDate &day, QWidget *parent) : QDialog(parent), db_(db)
{
    setObjectName("adReportDialog");
    setWindowTitle(TR("Reklám riportok"));
    resize(1100, 760);
    camps_ = db_->adCampaigns();
    auto *root = new QVBoxLayout(this);
    auto *top = new QGridLayout;
    top->setHorizontalSpacing(12);
    top->setVerticalSpacing(4);
    type_ = new QComboBox;
    type_->setObjectName("adReportType");
    type_->addItems({TR("Ütemezett (betervezett adások)"), TR("Adásigazolás (adásba ment spotok)")});
    type_->setCurrentIndex(1);
    camp_ = new QComboBox;
    camp_->setObjectName("adReportCampaign");
    camp_->addItem(TR("Minden kampány"), 0);
    for (const AdCampaign &c : std::as_const(camps_))
        camp_->addItem(c.client.isEmpty() ? c.name : QStringLiteral("%1 · %2").arg(c.client, c.name), c.id);
    // Blokkcsoport szerint is: a reklámok és például a rövid műsorok külön riportban.
    group_ = new QComboBox;
    group_->setObjectName("adReportGroup");
    group_->addItem(TR("Minden blokkcsoport"), -1);
    groups_ = db_->adGroups();
    for (const AdGroup &g : std::as_const(groups_)) group_->addItem(g.name, g.id);
    group_->setVisible(groups_.size() > 1);
    own_ = new QCheckBox(TR("A kampány teljes ideje"));
    own_->setObjectName("adReportOwn");
    own_->setToolTip(TR("Minden kampányra a saját kezdő és záró napja közötti időszak."));
    from_ = new QDateEdit(day);
    to_ = new QDateEdit(day);
    for (QDateEdit *d : {from_, to_}) {
        d->setCalendarPopup(true);
        d->setDisplayFormat(QStringLiteral("yyyy-MM-dd"));
    }
    const QString labels[5] = {TR("Riport"), TR("Kampány"), QString(), TR("Tól"), TR("Ig")};
    QWidget *fields[5] = {type_, camp_, own_, from_, to_};
    for (int i = 0; i < 5; ++i) {
        if (!labels[i].isEmpty()) {
            auto *l = new QLabel(labels[i]);
            l->setObjectName("small");
            top->addWidget(l, 0, i);
        }
        top->addWidget(fields[i], 1, i);
    }
    top->addWidget(group_, 1, 5);
    top->setColumnStretch(1, 1);
    connect(group_, &QComboBox::currentIndexChanged, this, &AdReportDialog::refresh);
    root->addLayout(top);
    info_ = new QLabel;
    info_->setObjectName("small");
    root->addWidget(info_);
    summary_ = new QTableWidget(0, 0);
    summary_->setObjectName("adReportSummary");
    summary_->verticalHeader()->hide();
    summary_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    summary_->setSelectionMode(QAbstractItemView::NoSelection);
    summary_->setShowGrid(false);
    summary_->setMinimumHeight(150);
    summary_->horizontalHeader()->setStretchLastSection(true);
    root->addWidget(summary_, 1);
    details_ = new QTableWidget(0, 0);
    details_->setObjectName("adReportDetails");
    details_->verticalHeader()->hide();
    details_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    details_->setSelectionBehavior(QAbstractItemView::SelectRows);
    details_->setShowGrid(false);
    details_->setAlternatingRowColors(true);
    details_->horizontalHeader()->setStretchLastSection(true);
    root->addWidget(details_, 3);
    note_ = new QLabel;
    note_->setObjectName("small");
    note_->setWordWrap(true);
    root->addWidget(note_);
    auto *btns = new QHBoxLayout;
    auto *saveD = new QPushButton(TR("Részletek mentése (CSV)…"));
    saveD->setObjectName("adReportSaveDetails");
    auto *saveS = new QPushButton(TR("Összesítő mentése (CSV)…"));
    saveS->setObjectName("adReportSaveSummary");
    auto *close = new QPushButton(TR("Bezárás"));
    btns->addWidget(saveD);
    btns->addWidget(saveS);
    btns->addStretch(1);
    btns->addWidget(close);
    root->addLayout(btns);
    connect(saveD, &QPushButton::clicked, this, &AdReportDialog::saveDetails);
    connect(saveS, &QPushButton::clicked, this, &AdReportDialog::saveSummary);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    connect(type_, &QComboBox::currentIndexChanged, this, &AdReportDialog::refresh);
    connect(camp_, &QComboBox::currentIndexChanged, this, &AdReportDialog::refresh);
    connect(own_, &QCheckBox::toggled, this, &AdReportDialog::refresh);
    connect(from_, &QDateEdit::dateChanged, this, [this](const QDate &d) { if (to_->date() < d) to_->setDate(d); else refresh(); });
    connect(to_, &QDateEdit::dateChanged, this, [this](const QDate &d) { if (from_->date() > d) from_->setDate(d); else refresh(); });
    refresh();
}

void AdReportDialog::setForTest(int type, int campaignIndex, bool ownPeriod, const QDate &from, const QDate &to)
{
    type_->setCurrentIndex(type);
    camp_->setCurrentIndex(campaignIndex);
    from_->setDate(from);
    to_->setDate(to);
    own_->setChecked(ownPeriod);
    refresh();
}

QString AdReportDialog::summaryForTest() const
{
    QStringList l;
    for (const QStringList &r : summaryRows_) l << r.join(QStringLiteral(" | "));
    return l.join(QLatin1Char('\n'));
}

int AdReportDialog::detailRowsForTest() const { return int(detailRows_.size()); }

void AdReportDialog::refresh()
{
    const bool sched = type_->currentIndex() == 0;
    const bool own = own_->isChecked();
    const int only = camp_->currentData().toInt();
    from_->setEnabled(!own);
    to_->setEnabled(!own);
    QVector<const AdCampaign *> sel;
    for (const AdCampaign &c : std::as_const(camps_))
        if ((!only || c.id == only) && (group_->currentData().toInt() < 0 || c.groupId == group_->currentData().toInt())) sel << &c;
    auto rangeOf = [&](const AdCampaign &c) { return own ? qMakePair(c.startDate, c.endDate) : qMakePair(from_->date(), to_->date()); };
    QDate lo, hi;
    for (const AdCampaign *c : sel) {
        const auto r = rangeOf(*c);
        if (!r.first.isValid() || !r.second.isValid()) continue;
        if (!lo.isValid() || r.first < lo) lo = r.first;
        if (!hi.isValid() || r.second > hi) hi = r.second;
    }
    rangeFrom_ = lo;
    rangeTo_ = hi;
    summaryHeader_ = {TR("Kampány"), TR("Megrendelő"), TR("Időszak"), TR("Rács szerint"), TR("Betervezve"), TR("Adásba ment"), TR("Állapot")};
    if (groups_.size() > 1) summaryHeader_ << TR("Blokkcsoport");
    summaryRows_.clear();
    detailRows_.clear();
    if (sel.isEmpty() || !lo.isValid()) {
        fill(summary_, summaryHeader_, {}, kShownRows);
        detailHeader_ = {TR("Dátum")};
        fill(details_, detailHeader_, {}, kShownRows);
        info_->setText(TR("Még nincs kampány."));
        note_->clear();
        return;
    }
    const QVector<Database::AdScheduled> scheduled = db_->adScheduled(lo, hi);
    const QVector<Database::AdPlay> plays = db_->adPlays(eter::dayStart(lo).toSecsSinceEpoch(), eter::dayStart(hi.addDays(1)).toSecsSinceEpoch());
    QHash<int, const AdCampaign *> byId;
    for (const AdCampaign *c : sel) byId.insert(c->id, c);
    auto inRange = [&](int campaignId, const QDate &d) {
        const AdCampaign *c = byId.value(campaignId);
        if (!c) return false;
        const auto r = rangeOf(*c);
        return d >= r.first && d <= r.second;
    };
    QHash<int, int> schedCount, playCount;
    for (const Database::AdScheduled &s : scheduled)
        if (inRange(s.campaignId, s.date)) ++schedCount[s.campaignId];
    for (const Database::AdPlay &p : plays)
        if (inRange(p.campaignId, eter::local(p.at).date())) ++playCount[p.campaignId];
    int totSched = 0, totPlayed = 0;
    QVector<int> kinds;                      // az állapot színéhez: 0 nincs betervezve, 1 hiányos, 2 rendben, 3 szünetel
    for (const AdCampaign *c : sel) {
        const auto r = rangeOf(*c);
        const QDate a = std::max(r.first, c->startDate), b = std::min(r.second, c->endDate);
        int expected = 0;
        for (QDate d = a; a.isValid() && b.isValid() && d <= b; d = d.addDays(1))
            for (int h = 0; h < 24; ++h) expected += c->at(d.dayOfWeek() - 1, h);
        const int sc = schedCount.value(c->id), pl = playCount.value(c->id);
        totSched += sc;
        totPlayed += pl;
        QString state;
        int kind = 2;
        if (!c->enabled) { state = TR("Szünetel"); kind = 3; }
        else if (expected > 0 && sc == 0) { state = TR("NINCS betervezve"); kind = 0; }
        else if (sc < expected) { state = TR("Hiányos (%1 hiányzik)").arg(expected - sc); kind = 1; }
        else state = TR("Rendben");
        kinds.push_back(kind);
        summaryRows_.push_back({c->name, c->client, QStringLiteral("%1 – %2").arg(r.first.toString(Qt::ISODate), r.second.toString(Qt::ISODate)),
                                QString::number(expected), QString::number(sc), QString::number(pl), state});
        if (groups_.size() > 1)
            for (const AdGroup &g : std::as_const(groups_))
                if (g.id == c->groupId) summaryRows_.last() << g.name;
    }
    fill(summary_, summaryHeader_, summaryRows_, kShownRows, 3);
    for (int r = 0; r < summary_->rowCount(); ++r) {
        QTableWidgetItem *it = summary_->item(r, 6);
        static const char *colors[4] = {"#ff6b5b", "#f5a524", "#45d483", "#9aa3af"};
        it->setForeground(QColor(QLatin1String(colors[kinds[r]])));
    }
    if (sched) {
        detailHeader_ = {TR("Dátum"), TR("Óra"), TR("Blokk"), TR("Kampány"), TR("Megrendelő"), TR("Spot"), TR("Állapot")};
        for (const Database::AdScheduled &s : scheduled) {
            if (!inRange(s.campaignId, s.date)) continue;
            detailRows_.push_back({s.date.toString(Qt::ISODate), eter::slotName(s.date, s.hour), s.block,
                                   s.campaign, s.client, s.title, statusLabel(s.status)});
        }
    } else {
        detailHeader_ = {TR("Időpont"), TR("Kampány"), TR("Megrendelő"), TR("Spot"), TR("Hossz")};
        for (const Database::AdPlay &p : plays) {
            const QDateTime at = eter::local(p.at);
            if (!inRange(p.campaignId, at.date())) continue;
            detailRows_.push_back({at.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")), p.campaign, p.client, p.title, mmss(p.durationMs)});
        }
    }
    fill(details_, detailHeader_, detailRows_, kShownRows);
    details_->resizeColumnsToContents();
    summary_->resizeColumnsToContents();
    info_->setText(TR("%1 kampány · %2 betervezett adás · %3 adásba ment · %4 sor a részletekben")
                       .arg(sel.size()).arg(totSched).arg(totPlayed).arg(detailRows_.size()));
    QString note;
    if (detailRows_.size() > kShownRows) note = TR("A táblázat az első %1 sort mutatja, a CSV mindet tartalmazza.").arg(kShownRows) + QLatin1Char(' ');
    note += TR("A múltbeli napok ütemezése attól a naptól áll rendelkezésre, hogy ez a verzió fut; a lejátszott spotok az adásigazolásban mindig megvannak. "
               "A „Rács szerint” a kampány heti rácsából számolt darabszám: ha a betervezett kevesebb, a jövőbeli órák még nincsenek legenerálva, vagy az adás nem fért el.");
    note_->setText(note);
}

bool AdReportDialog::writeCsv(const QString &suggest, const QStringList &header, const QVector<QStringList> &rows)
{
    const QString path = QFileDialog::getSaveFileName(this, TR("Riport mentése"), suggest, TR("CSV (*.csv)"));
    if (path.isEmpty()) return false;
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        emit message(TR("Nem menthető: %1").arg(f.errorString()));
        return false;
    }
    QTextStream out(&f);
    out.setEncoding(QStringConverter::Utf8);
    out << "\xEF\xBB\xBF";
    out << header.join(QLatin1Char(';')) << '\n';
    for (const QStringList &r : rows) {
        QStringList cells;
        for (const QString &c : r) cells << csvField(c);
        out << cells.join(QLatin1Char(';')) << '\n';
    }
    emit message(TR("Riport mentve: %1 sor (%2).").arg(rows.size()).arg(path));
    return true;
}

void AdReportDialog::saveDetails()
{
    const bool sched = type_->currentIndex() == 0;
    const QString name = QStringLiteral("%1-%2_%3.csv").arg(sched ? QStringLiteral("utemezett-riport") : QStringLiteral("adasigazolas"),
                                                           rangeFrom_.toString(Qt::ISODate), rangeTo_.toString(Qt::ISODate));
    writeCsv(name, detailHeader_, detailRows_);
}

void AdReportDialog::saveSummary()
{
    writeCsv(QStringLiteral("reklam-osszesito-%1_%2.csv").arg(rangeFrom_.toString(Qt::ISODate), rangeTo_.toString(Qt::ISODate)),
             summaryHeader_, summaryRows_);
}
