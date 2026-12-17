#include "TagRereadDialog.h"

#include "audio/FileTags.h"
#include "db/Database.h"
#include "i18n.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QElapsedTimer>
#include <QGridLayout>
#include <QHash>
#include <QLabel>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>

struct TagRereadDialog::Job {
    struct Entry { int id = 0; eter::FileTags tags; };
    QVector<QPair<int, QString>> files;          // azonosító, út
    std::atomic<bool> cancel{false}, finished{false};
    std::mutex mutex;
    QVector<Entry> ready;
};

TagRereadDialog::TagRereadDialog(Database *db, const QVector<int> &ids, QWidget *parent) : QDialog(parent), db_(db), ids_(ids)
{
    setWindowTitle(TR("Címkék újraolvasása a fájlokból"));
    setMinimumWidth(460);
    auto *root = new QVBoxLayout(this);
    root->addWidget(new QLabel(TR("%1 kijelölt elem. A hangfájlokhoz az Éter nem nyúl, csak a címkéiket olvassa.").arg(ids.size())));
    const tagsync::Fields f = tagsync::Fields::load();
    auto *grid = new QGridLayout;
    const struct { const char *name; bool on; } names[] = {{"Cím", f.title},    {"Előadó", f.artist}, {"Album", f.album}, {"Év", f.year},
                                                           {"Műfaj", f.genre}, {"BPM", f.bpm},       {"Hangnem", f.key}};
    int i = 0;
    for (const auto &n : names) {
        auto *c = new QCheckBox(TR(n.name));
        c->setChecked(n.on);
        fieldBoxes_ << c;
        grid->addWidget(c, i / 2, i % 2);
        ++i;
    }
    root->addLayout(grid);
    fillEmpty_ = new QRadioButton(TR("Csak az üres mezőket töltse ki"));
    overwrite_ = new QRadioButton(TR("Írja felül a meglévőket a fájl címkéivel"));
    (tagsync::overwriteSaved() ? overwrite_ : fillEmpty_)->setChecked(true);
    root->addWidget(fillEmpty_);
    root->addWidget(overwrite_);
    autoBox_ = new QCheckBox(TR("Ha egy figyelt mappában a fájl megváltozik, olvassa újra a címkéit automatikusan"));
    autoBox_->setToolTip(TR("Ugyanezekkel a beállításokkal; csak a figyelt mappákba (Beállítások) tartozó fájlokra."));
    autoBox_->setChecked(tagsync::autoSaved());
    root->addWidget(autoBox_);
    progress_ = new QProgressBar;
    progress_->setRange(0, std::max<int>(1, ids.size()));
    progress_->setVisible(false);
    root->addWidget(progress_);
    status_ = new QLabel;
    status_->setWordWrap(true);
    root->addWidget(status_);
    auto *row = new QHBoxLayout;
    row->addStretch(1);
    close_ = new QPushButton(TR("Mégse"));
    go_ = new QPushButton(TR("Újraolvasás"));
    go_->setDefault(true);
    row->addWidget(close_);
    row->addWidget(go_);
    root->addLayout(row);
    connect(close_, &QPushButton::clicked, this, [this] {
        if (job_) job_->cancel = true;
        reject();
    });
    connect(go_, &QPushButton::clicked, this, &TagRereadDialog::start);
    timer_ = new QTimer(this);
    timer_->setInterval(30);
    connect(timer_, &QTimer::timeout, this, &TagRereadDialog::step);
}

TagRereadDialog::~TagRereadDialog()
{
    if (job_) job_->cancel = true;
}

void TagRereadDialog::start()
{
    tagsync::Fields f;
    f.title = fieldBoxes_[0]->isChecked();
    f.artist = fieldBoxes_[1]->isChecked();
    f.album = fieldBoxes_[2]->isChecked();
    f.year = fieldBoxes_[3]->isChecked();
    f.genre = fieldBoxes_[4]->isChecked();
    f.bpm = fieldBoxes_[5]->isChecked();
    f.key = fieldBoxes_[6]->isChecked();
    fields_ = f;
    overwriteMode_ = overwrite_->isChecked();
    tagsync::saveOptions(f, overwriteMode_, autoBox_->isChecked());
    for (QWidget *w : std::initializer_list<QWidget *>{fillEmpty_, overwrite_, autoBox_, go_}) w->setEnabled(false);
    for (QCheckBox *c : std::as_const(fieldBoxes_)) c->setEnabled(false);
    close_->setText(TR("Megszakítás"));
    progress_->setVisible(true);
    done_ = updated_ = unreadable_ = unchanged_ = 0;
    perField_.clear();

    job_ = std::make_shared<Job>();
    for (int id : std::as_const(ids_)) {
        const Item it = db_->item(id);
        if (it.id && !it.path.contains(QStringLiteral("://")) && !it.path.startsWith(QLatin1Char('#'))) job_->files.append({id, it.path});
        else ++done_;                           // stream, vonalbemenet: nincs fájlcímkéje
    }
    db_->beginBatch();
    std::shared_ptr<Job> job = job_;
    QThread *t = QThread::create([job] {
        for (const auto &f : std::as_const(job->files)) {
            if (job->cancel) break;
            Job::Entry e;
            e.id = f.first;
            eter::readFileTags(f.second.toStdString(), e.tags, false);
            std::lock_guard<std::mutex> lock(job->mutex);
            job->ready.append(std::move(e));
        }
        job->finished = true;
    });
    connect(t, &QThread::finished, t, &QObject::deleteLater);
    t->start(QThread::LowPriority);
    timer_->start();
}

void TagRereadDialog::step()
{
    if (!job_) return;
    QVector<Job::Entry> got;
    {
        std::lock_guard<std::mutex> lock(job_->mutex);
        got.swap(job_->ready);
    }
    QElapsedTimer clock;
    clock.start();
    int i = 0;
    for (; i < got.size() && clock.elapsed() < 25; ++i) {
        ++done_;
        if (!got[i].tags.ok) {
            ++unreadable_;
            continue;
        }
        const QStringList ch = tagsync::apply(db_, got[i].id, got[i].tags, fields_, overwriteMode_);
        if (ch.isEmpty()) ++unchanged_;
        else {
            ++updated_;
            for (const QString &c : ch) ++perField_[c];
        }
    }
    if (i < got.size()) {
        std::lock_guard<std::mutex> lock(job_->mutex);
        job_->ready = got.mid(i) + job_->ready;
    }
    progress_->setValue(std::min(done_, progress_->maximum()));
    status_->setText(TR("Olvasás: %1 / %2").arg(done_).arg(ids_.size()));
    bool empty;
    {
        std::lock_guard<std::mutex> lock(job_->mutex);
        empty = job_->ready.isEmpty();
    }
    if (job_->finished && empty) finish();
}

void TagRereadDialog::finish()
{
    timer_->stop();
    db_->endBatch();
    db_->notifyItemsChanged();
    QStringList parts;
    for (auto it = perField_.constBegin(); it != perField_.constEnd(); ++it) parts << QStringLiteral("%1: %2").arg(it.key()).arg(it.value());
    parts.sort();
    status_->setText(TR("Frissítve %1 elem (%2) · %3 változatlan · %4 nem olvasható")
                         .arg(updated_)
                         .arg(parts.isEmpty() ? QStringLiteral("–") : parts.join(QStringLiteral(", ")))
                         .arg(unchanged_)
                         .arg(unreadable_));
    close_->setText(TR("Bezárás"));
    job_.reset();
}

int TagRereadDialog::runNow(Database *db, const QVector<int> &ids, const tagsync::Fields &fields, bool overwrite, QStringList *summary)
{
    int updated = 0;
    db->beginBatch();
    for (int id : ids) {
        const Item it = db->item(id);
        eter::FileTags t;
        if (!it.id || !eter::readFileTags(it.path.toStdString(), t, false)) continue;
        const QStringList ch = tagsync::apply(db, id, t, fields, overwrite);
        if (!ch.isEmpty()) {
            ++updated;
            if (summary) summary->append(QStringLiteral("%1: %2").arg(it.title, ch.join(QLatin1Char('+'))));
        }
    }
    db->endBatch();
    db->notifyItemsChanged();
    return updated;
}
