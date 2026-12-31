#include "AnalyzeNowDialog.h"

#include "audio/Decoder.h"
#include "audio/Engine.h"
#include "core/CueOut.h"
#include "core/LibraryAnalyzer.h"
#include "core/LoudnessScanner.h"
#include "core/MusicKey.h"
#include "i18n.h"

#include <QApplication>
#include <QCheckBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QVBoxLayout>

#include <cmath>

using R = AnalyzeResult;

static QString timeText(qint64 ms) { return QStringLiteral("%1:%2").arg(ms / 60000).arg(ms % 60000 / 1000.0, 6, 'f', 3, QLatin1Char('0')); }
static QString signedDb(double db) { return QStringLiteral("%1%2 dB").arg(db > 0.04 ? QStringLiteral("+") : QString()).arg(db, 0, 'f', 1); }

QString AnalyzeNowDialog::nowText(int row) const
{
    const QString none = QStringLiteral("–");
    switch (row) {
    case R::Loud:
        if (!now_.measured() && !now_.gainManual) return none;
        return (now_.measured() && now_.lufs > -90 ? QStringLiteral("%1 LUFS · ").arg(now_.lufs, 0, 'f', 1) : QString()) + signedDb(now_.gainDb)
               + (now_.gainManual ? QStringLiteral(" · ") + TR("kézi") : QString());
    case R::CueIn: return now_.cueInMs > 0 ? timeText(now_.cueInMs) : none;
    case R::Intro: return now_.introMs > 0 ? timeText(now_.introMs) : none;
    case R::CueOut: return now_.cueOutMs > 0 ? timeText(now_.cueOutMs) : none;
    case R::Bpm: return now_.bpm > 0 ? QString::number(now_.bpm, 'f', 1) : none;
    case R::Key: return now_.musicKey ? mkey::display(now_.musicKey) : none;
    }
    return none;
}

AnalyzeNowDialog::AnalyzeNowDialog(Database *db, const Item &now, QWidget *parent)
    : QDialog(parent), db_(db), now_(now), cancel_(std::make_shared<std::atomic<bool>>(false))
{
    setObjectName("analyzeNow");
    setWindowTitle(TR("Elemzés most"));
    setMinimumWidth(560);
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 14);
    root->setSpacing(10);
    auto *name = new QLabel(now.artist.isEmpty() ? now.title : QStringLiteral("%1 – %2").arg(now.artist, now.title));
    name->setObjectName("trackTitle");
    name->setTextFormat(Qt::PlainText);
    name->setWordWrap(true);
    root->addWidget(name);
    bar_ = new QProgressBar;
    bar_->setRange(0, R::Rows);
    bar_->setTextVisible(false);
    root->addWidget(bar_);
    status_ = new QLabel;
    status_->setObjectName("small");
    root->addWidget(status_);

    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(18);
    grid->setVerticalSpacing(8);
    const QString heads[3] = {TR("Átvesz"), TR("Most"), TR("Új mérés")};
    for (int c = 0; c < 3; ++c) {
        auto *h = new QLabel(heads[c]);
        h->setObjectName("small");
        grid->addWidget(h, 0, c);
    }
    const QString names[R::Rows] = {TR("Hangerő"), TR("Kezdőpont"), TR("Intro vége"), TR("Cue out"), TR("Tempó (BPM)"), TR("Hangnem")};
    const bool music = CueOutSettings::isMusic(now);
    for (int i = 0; i < R::Rows; ++i) {
        box_[i] = new QCheckBox(names[i]);
        box_[i]->setObjectName(QStringLiteral("analyze%1").arg(i));
        box_[i]->setEnabled(false);
        new_[i] = new QLabel(QStringLiteral("…"));
        auto *old = new QLabel(nowText(i));
        grid->addWidget(box_[i], i + 1, 0);
        grid->addWidget(old, i + 1, 1);
        grid->addWidget(new_[i], i + 1, 2);
        if (!music && (i == R::Intro || i == R::Bpm || i == R::Key))
            for (QWidget *w : {static_cast<QWidget *>(box_[i]), static_cast<QWidget *>(old), static_cast<QWidget *>(new_[i])}) w->hide();
        connect(box_[i], &QCheckBox::toggled, this, [this, i](bool on) {
            r_.take[i] = on;
            updateState();
        });
    }
    grid->setColumnStretch(1, 1);
    grid->setColumnStretch(2, 1);
    root->addLayout(grid);
    auto *note = new QLabel(TR("A kézzel beállított értékek nincsenek előre kipipálva. A kipipáltak az űrlapra kerülnek; a Mentés gomb írja be őket."));
    note->setObjectName("small");
    note->setWordWrap(true);
    root->addWidget(note);
    root->addStretch(1);

    auto *row = new QHBoxLayout;
    all_ = new QPushButton(TR("Mindet kijelöl"));
    all_->setObjectName("analyzeAll");
    all_->setAutoDefault(false);
    auto *close = new QPushButton(TR("Mégse"));
    close->setAutoDefault(false);
    take_ = new QPushButton(TR("Kijelöltek átvétele"));
    take_->setObjectName("analyzeTake");
    take_->setProperty("accent", true);
    take_->setDefault(true);
    row->addWidget(all_);
    row->addStretch(1);
    row->addWidget(close);
    row->addWidget(take_);
    root->addLayout(row);
    connect(all_, &QPushButton::clicked, this, [this] {
        for (QCheckBox *b : box_)
            if (b->isEnabled()) b->setChecked(true);
    });
    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(take_, &QPushButton::clicked, this, &QDialog::accept);
    status_->setText(TR("Hangerő mérése…"));
    updateState();

    LibraryAnalyzer::loadVocalModel();
    const CueOutSettings co = CueOutSettings::load(db_);
    const double cueDb = db_->setting("auto_cue_threshold_db", "-45").toDouble(), outDb = co.thresholdFor(now_);
    QPointer<AnalyzeNowDialog> self(this);
    // Rendes elsőbbségű szál: a felhasználó erre az egy elemre vár (a háttérelemzés közben szünetel).
    thread_ = std::thread([self, flag = cancel_, s2 = TR("Jelölőpontok keresése…"), s3 = TR("Tempó és hangnem becslése…"), s4 = TR("Az ének kezdetének keresése…"),
                           path = now_.path.toStdString(), cueDb, outDb, tail = co.tailMs, music] {
        AnalyzeResult r;
        auto post = [&](int step, std::initializer_list<int> ready, const QString &next) {
            for (int k : ready) r.done[k] = true;
            QMetaObject::invokeMethod(qApp, [self, r, step, rows = QVector<int>(ready), next] {
                if (!self) return;
                bool take[R::Rows];
                std::copy(std::begin(self->r_.take), std::end(self->r_.take), take);
                self->r_ = r;
                std::copy(std::begin(take), std::end(take), self->r_.take);
                self->bar_->setValue(step);
                for (int k : rows) self->showRow(k);
                self->finished_ = next.isEmpty();
                self->status_->setText(next.isEmpty() ? TR("Kész.") : next);
                self->updateState();
            }, Qt::QueuedConnection);
        };
        r.loud = eter::measureLoudness(path, *flag);
        if (flag->load()) return;
        post(1, {R::Loud}, s2);
        std::vector<float> peaks;
        int64_t total = 0;
        if (eter::scanPeaks(path, 40000, peaks, total, *flag) && !peaks.empty() && total > 0) {
            const qint64 dur = total * 1000 / eter::kRate;
            const int n = int(peaks.size());
            const float in = float(std::pow(10.0, cueDb / 20)), out = float(std::pow(10.0, outDb / 20));
            for (int k = 0; k < n; ++k)
                if (peaks[k] >= in) { r.cueInMs = qint64(k) * dur / n; break; }
            for (int k = n - 1; k >= 0; --k)
                if (peaks[k] >= out) { r.cueOutMs = cueOutAfterLast(std::min<qint64>(dur, qint64(k + 1) * dur / n), dur, tail); break; }
        }
        if (flag->load()) return;
        post(3, {R::CueIn, R::CueOut}, music ? s3 : QString());
        if (!music) return;
        r.bpm = eter::estimateBpm(path, *flag);
        if (!flag->load()) r.key = eter::estimateKey(path, *flag);
        if (flag->load()) return;
        post(5, {R::Bpm, R::Key}, s4);
        r.intro = eter::estimateIntro(path, r.bpm, *flag);
        if (flag->load()) return;
        post(6, {R::Intro}, {});
    });
}

AnalyzeNowDialog::~AnalyzeNowDialog()
{
    cancel_->store(true);
    if (thread_.joinable()) thread_.join();
}

void AnalyzeNowDialog::showRow(int row)
{
    QString text;
    bool usable = true, differs = false, manual = false;
    switch (row) {
    case R::Loud: {
        usable = r_.loud.ok;
        const double g = LoudnessScanner::gainFor(r_.loud.lufs, r_.loud.peakDb, LoudnessScanner::loadConfig());
        text = usable ? QStringLiteral("%1 LUFS · %2").arg(r_.loud.lufs, 0, 'f', 1).arg(signedDb(g)) : TR("nem mérhető");
        manual = now_.gainManual;
        differs = std::abs(r_.loud.lufs - now_.lufs) > 0.05 || std::abs(g - now_.gainDb) > 0.05;
        break;
    }
    case R::CueIn:
        text = r_.cueInMs > 0 ? timeText(r_.cueInMs) : TR("a fájl eleje");
        differs = std::llabs(r_.cueInMs - now_.cueInMs) > 5;
        manual = now_.cueInMs > 0;
        break;
    case R::CueOut:
        text = r_.cueOutMs > 0 ? timeText(r_.cueOutMs) : TR("a fájl vége");
        differs = std::llabs(r_.cueOutMs - now_.cueOutMs) > 5;
        manual = now_.cueOutMs > 0;
        break;
    case R::Intro:
        text = r_.intro.ms > 0 ? timeText(r_.intro.ms) + (r_.intro.confidence < eter::kIntroSure ? QStringLiteral(" · ") + TR("bizonytalan, hallgasd meg") : QString())
                               : TR("nem talált intrót");
        usable = r_.intro.ms > 0;
        differs = std::llabs(r_.intro.ms - now_.introMs) > 5;
        manual = (now_.introMs > 0 && now_.introMs != now_.autoIntroMs) || r_.intro.confidence < eter::kIntroSure;
        break;
    case R::Bpm:
        usable = r_.bpm > 0;
        text = usable ? QString::number(r_.bpm, 'f', 1) : TR("nem állapítható meg");
        differs = std::abs(r_.bpm - now_.bpm) > 0.05;
        break;
    case R::Key:
        usable = mkey::valid(r_.key);
        text = usable ? mkey::both(r_.key) : TR("nem állapítható meg");
        differs = r_.key != now_.musicKey;
        break;
    }
    new_[row]->setText(usable && !differs ? text + QStringLiteral(" · ") + TR("változatlan") : text);
    box_[row]->setEnabled(usable && differs);
    box_[row]->setChecked(usable && differs && !manual);
}

void AnalyzeNowDialog::updateState()
{
    bool any = false, more = false;
    for (QCheckBox *b : box_) {
        any = any || (b->isEnabled() && b->isChecked());
        more = more || (b->isEnabled() && !b->isChecked());
    }
    take_->setEnabled(finished_ && any);
    all_->setEnabled(finished_ && more);
}
