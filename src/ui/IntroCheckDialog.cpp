#include "ui/IntroCheckDialog.h"

#include "audio/Analysis.h"
#include "core/LibraryAnalyzer.h"
#include "db/Database.h"
#include "i18n.h"
#include "ui/Access.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {
QString secs(qint64 ms) { return QString::number(ms / 1000.0, 'f', 1); }
QString found(qint64 ms) { return ms > 0 ? secs(ms) : QStringLiteral("–"); }
QString diff(qint64 ms, qint64 manual)
{
    if (ms <= 0) return QStringLiteral("–");
    const double d = std::round((ms - manual) / 100.0) / 10.0 + 0.0;   // + 0.0: ne legyen „-0,0”
    return (d >= 0 ? QStringLiteral("+") : QString()) + QString::number(d, 'f', 1);
}
} // namespace

IntroCheckDialog::IntroCheckDialog(Database *db, LibraryAnalyzer *analyzer, QWidget *parent)
    : QDialog(parent), db_(db), analyzer_(analyzer)
{
    setWindowTitle(TR("Intró-felismerés ellenőrzése"));
    setObjectName("introCheck");
    resize(820, 640);
    auto *v = new QVBoxLayout(this);
    auto *about = new QLabel(TR("A kézzel megjelölt intrókhoz méri az automatikus felismerést, a régi módszert is. A hangtárban semmit nem "
                                "változtat. Az eredmény szövegfájlba menthető és elküldhető: zene nincs benne, cím is csak akkor, ha kéred."));
    about->setObjectName("small");
    about->setWordWrap(true);
    v->addWidget(about);

    auto *row = new QHBoxLayout;
    row->addWidget(new QLabel(TR("Ennyi véletlenszerű számon:")));
    count_ = new QComboBox;
    count_->setObjectName("introCheckCount");
    for (int n : {50, 200, 1000}) count_->addItem(QString::number(n), n);
    count_->addItem(TR("mindegyiken"), 0);
    count_->setCurrentIndex(1);
    Access::free(count_);
    row->addWidget(count_);
    start_ = new QPushButton(TR("Indítás"));
    start_->setObjectName("introCheckStart");
    start_->setProperty("accent", true);
    start_->setAutoDefault(false);
    Access::free(start_);
    row->addWidget(start_);
    row->addStretch(1);
    v->addLayout(row);
    bar_ = new QProgressBar;
    bar_->setTextVisible(false);
    bar_->setFixedHeight(6);
    bar_->setRange(0, 1);
    v->addWidget(bar_);
    status_ = new QLabel;
    status_->setObjectName("introCheckStatus");
    status_->setWordWrap(true);
    v->addWidget(status_);

    table_ = new QTableWidget(3, 8);
    table_->setObjectName("introCheckTable");
    table_->setHorizontalHeaderLabels({TR("Módszer"), TR("0,5 mp-en belül"), TR("1 mp-en belül"), TR("2 mp-en belül"), TR("Túl korán"),
                                       TR("Túl későn"), TR("Nem talált"), TR("Jellemző eltérés")});
    table_->horizontalHeaderItem(7)->setToolTip(TR("Medián: a számok felénél ennél kisebb az eltérés"));
    for (int c : {4, 5}) table_->horizontalHeaderItem(c)->setToolTip(TR("2 másodpercnél nagyobb eltérés"));
    list_ = new QTableWidget(0, 6);
    list_->setObjectName("introCheckList");
    list_->setHorizontalHeaderLabels({TR("Előadó – cím"), TR("Kézi (mp)"), TR("Új (mp)"), TR("Eltérés"), TR("Bizonyosság"), TR("Régi (mp)")});
    for (QTableWidget *t : {table_, list_}) {
        t->verticalHeader()->hide();
        t->setEditTriggers(QAbstractItemView::NoEditTriggers);
        t->setSelectionBehavior(QAbstractItemView::SelectRows);
        t->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
        t->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        Access::free(t);
    }
    table_->setSelectionMode(QAbstractItemView::NoSelection);
    v->addWidget(table_);
    v->addWidget(list_, 1);

    auto *bottom = new QHBoxLayout;
    titles_ = new QCheckBox(TR("Az előadó és a cím is kerüljön a fájlba"));
    titles_->setObjectName("introCheckTitles");
    Access::free(titles_);
    save_ = new QPushButton(TR("Mentés szövegfájlba…"));
    save_->setObjectName("introCheckSave");
    save_->setEnabled(false);
    save_->setAutoDefault(false);
    Access::free(save_);
    auto *close = new QPushButton(TR("Bezárás"));
    close->setAutoDefault(false);
    Access::free(close);
    bottom->addWidget(titles_);
    bottom->addStretch(1);
    bottom->addWidget(save_);
    bottom->addWidget(close);
    v->addLayout(bottom);

    connect(start_, &QPushButton::clicked, this, [this] { running_ ? stop() : start(); });
    connect(save_, &QPushButton::clicked, this, &IntroCheckDialog::save);
    connect(close, &QPushButton::clicked, this, &QDialog::close);

    for (const Item &it : db_->items())
        if (it.kind == QLatin1String("music") && it.introMs > 0 && it.introMs != it.autoIntroMs) {
            Row r;
            r.path = it.path;
            r.title = it.artist.isEmpty() ? it.title : it.artist + QStringLiteral(" – ") + it.title;
            r.bpm = it.bpm;
            r.manualMs = it.introMs;
            jobs_.push_back(std::move(r));
        }
    available_ = int(jobs_.size());
    status_->setText(available_ ? TR("Kézzel megjelölt intró a hangtárban: %1.").arg(available_)
                                : TR("A hangtárban nincs kézzel megjelölt intró, ezért nincs mihez mérni."));
    start_->setEnabled(available_ > 0);
    showStats();
}

IntroCheckDialog::~IntroCheckDialog()
{
    cancel_.store(true);
    if (thread_.joinable()) thread_.join();
    if (running_ && analyzer_) analyzer_->setPaused(false);
}

void IntroCheckDialog::start()
{
    if (thread_.joinable()) thread_.join();
    std::shuffle(jobs_.begin(), jobs_.end(), *QRandomGenerator::global());
    const int want = count_->currentData().toInt();
    std::vector<Row> work(jobs_.begin(), jobs_.begin() + (want > 0 ? std::min(want, available_) : available_));
    rows_.clear();
    list_->setRowCount(0);
    bar_->setRange(0, int(work.size()));
    bar_->setValue(0);
    running_ = true;
    cancel_.store(false);
    start_->setText(TR("Leállítás"));
    count_->setEnabled(false);
    save_->setEnabled(false);
    showStats();
    if (analyzer_) analyzer_->setPaused(true);              // egyszerre csak egy elemzés terhelje a gépet
    thread_ = std::thread([this, work = std::move(work)]() mutable {
        LibraryAnalyzer::lowerPriority();
        for (size_t i = 0; i < work.size() && !cancel_.load(); ++i) {
            Row &r = work[i];
            r.opened = QFileInfo::exists(r.path);
            if (r.opened) {
                std::string text;
                const eter::IntroEstimate e = eter::estimateIntro(r.path.toStdString(), r.bpm, cancel_, &text);
                r.newMs = e.ms;
                r.confidence = e.confidence;
                r.detail = QString::fromStdString(text);
                r.oldMs = eter::estimateIntroMs(r.path.toStdString(), r.bpm, cancel_);
            }
            if (cancel_.load()) break;
            QMetaObject::invokeMethod(this, [this, i, r] { done(int(i), r); }, Qt::QueuedConnection);
        }
        QMetaObject::invokeMethod(this, [this] { finish(); }, Qt::QueuedConnection);
    });
}

void IntroCheckDialog::stop()
{
    cancel_.store(true);
    start_->setEnabled(false);
}

void IntroCheckDialog::done(int index, const Row &r)
{
    bar_->setValue(index + 1);
    if (!r.opened) return;
    rows_.push_back(r);
    const int n = list_->rowCount();
    list_->insertRow(n);
    const QString cells[] = {r.title, secs(r.manualMs), found(r.newMs), diff(r.newMs, r.manualMs), QStringLiteral("%1 %").arg(r.confidence), found(r.oldMs)};
    for (int c = 0; c < 6; ++c) {
        auto *it = new QTableWidgetItem(cells[c]);
        if (c) it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
        list_->setItem(n, c, it);
    }
    status_->setText(TR("%1 / %2 szám kész").arg(index + 1).arg(bar_->maximum()));
    showStats();
}

void IntroCheckDialog::finish()
{
    running_ = false;
    if (analyzer_) analyzer_->setPaused(false);
    start_->setText(TR("Indítás"));
    start_->setEnabled(available_ > 0);
    count_->setEnabled(true);
    save_->setEnabled(!rows_.empty());
    const int missing = bar_->value() - int(rows_.size());
    QString t = cancel_.load() ? TR("Leállítva: %1 szám készült el.").arg(rows_.size()) : TR("Kész: %1 szám.").arg(rows_.size());
    if (missing > 0) t += QLatin1Char(' ') + TR("Nem elérhető fájl: %1.").arg(missing);
    status_->setText(t);
}

IntroCheckDialog::Stats IntroCheckDialog::stats(const std::vector<Row> &rows, bool oldMethod, int minConfidence)
{
    Stats s;
    std::vector<qint64> d;
    for (const Row &r : rows) {
        if (!oldMethod && r.confidence < minConfidence) continue;
        ++s.all;
        const qint64 ms = oldMethod ? r.oldMs : r.newMs;
        if (ms <= 0) {
            ++s.none;
            continue;
        }
        const qint64 e = ms - r.manualMs, a = std::abs(e);
        d.push_back(a);
        s.half += a <= 500;
        s.one += a <= 1000;
        s.two += a <= 2000;
        s.early += e < -2000;
        s.late += e > 2000;
    }
    if (!d.empty()) {
        std::nth_element(d.begin(), d.begin() + long(d.size() / 2), d.end());
        s.median = d[d.size() / 2];
    }
    return s;
}

void IntroCheckDialog::showStats()
{
    const QString names[] = {TR("Új, mind"), TR("Új, csak a biztosak"), TR("Régi")};
    for (int i = 0; i < 3; ++i) {
        const Stats s = stats(rows_, i == 2, i == 1 ? eter::kIntroSure : 0);
        auto cell = [&](int n) { return s.all ? QStringLiteral("%1 (%2 %)").arg(n).arg(qRound(100.0 * n / s.all)) : QStringLiteral("–"); };
        const QString cells[] = {names[i], cell(s.half), cell(s.one), cell(s.two), cell(s.early), cell(s.late), cell(s.none),
                                 s.all > s.none ? TR("%1 mp").arg(secs(s.median)) : QStringLiteral("–")};
        for (int c = 0; c < 8; ++c) {
            auto *it = new QTableWidgetItem(cells[c]);
            if (c) it->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            table_->setItem(i, c, it);
        }
    }
    int h = table_->horizontalHeader()->sizeHint().height() + 2 * table_->frameWidth() + 2;
    for (int i = 0; i < 3; ++i) h += table_->rowHeight(i);
    table_->setFixedHeight(h);
}

QString IntroCheckDialog::report(bool titles) const
{
    // Angolul, fix alakban: a fájl a fejlesztőnek megy, bármilyen nyelvű felületről.
    QString o = QStringLiteral("Eter %1 - intro detection check\nsongs: %2\n\n").arg(QStringLiteral(ETER_VERSION)).arg(rows_.size());
    const char *names[] = {"new (all)", "new (sure only)", "old"};
    for (int i = 0; i < 3; ++i) {
        const Stats s = stats(rows_, i == 2, i == 1 ? eter::kIntroSure : 0);
        o += QStringLiteral("%1: n=%2 within0.5s=%3 within1s=%4 within2s=%5 early>2s=%6 late>2s=%7 none=%8 median=%9s\n")
                 .arg(QLatin1String(names[i])).arg(s.all).arg(s.half).arg(s.one).arg(s.two).arg(s.early).arg(s.late).arg(s.none).arg(secs(s.median));
    }
    o += QStringLiteral("\nno\tmanual_s\tnew_s\tdiff_s\tconfidence\told_s\told_diff_s\tdetail%1\n").arg(titles ? QStringLiteral("\ttitle") : QString());
    int n = 0;
    for (const Row &r : rows_) {
        o += QStringList{QString::number(++n), QString::number(r.manualMs / 1000.0, 'f', 2), r.newMs > 0 ? QString::number(r.newMs / 1000.0, 'f', 2) : QStringLiteral("-"),
                         r.newMs > 0 ? QString::number((r.newMs - r.manualMs) / 1000.0, 'f', 2) : QStringLiteral("-"), QString::number(r.confidence),
                         r.oldMs > 0 ? QString::number(r.oldMs / 1000.0, 'f', 2) : QStringLiteral("-"),
                         r.oldMs > 0 ? QString::number((r.oldMs - r.manualMs) / 1000.0, 'f', 2) : QStringLiteral("-"), r.detail}.join(QLatin1Char('\t'));
        if (titles) o += QLatin1Char('\t') + QString(r.title).replace(QLatin1Char('\t'), QLatin1Char(' '));
        o += QLatin1Char('\n');
    }
    return o;
}

void IntroCheckDialog::save()
{
    const QString path = QFileDialog::getSaveFileName(this, TR("Eredmény mentése"), QDir::home().filePath(QStringLiteral("eter-intro-check.txt")), TR("Szövegfájl (*.txt)"));
    if (path.isEmpty()) return;
    QSaveFile f(path);
    if (!f.open(QIODevice::WriteOnly) || f.write(report(titles_->isChecked()).toUtf8()) < 0 || !f.commit())
        QMessageBox::warning(this, windowTitle(), TR("A fájl nem menthető: %1").arg(f.errorString()));
    else
        status_->setText(TR("Elmentve: %1").arg(QDir::toNativeSeparators(path)));
}
