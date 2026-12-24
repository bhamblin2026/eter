#include "ui/QuickVtDialog.h"

#include "audio/Engine.h"
#include "db/Database.h"
#include "i18n.h"
#include "ui/Library.h"
#include "ui/MixEditorPage.h"
#include "ui/Widgets.h"

#include <QButtonGroup>
#include <QCloseEvent>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QCheckBox>
#include <QSettings>
#include <QStandardPaths>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>
#include <cmath>

using eter::Engine;

namespace {
constexpr Engine::Channel kListen = Engine::Pfl5;     // visszahallgatás: az előhallgatás kimenetén

void repolish(QWidget *w)
{
    w->style()->unpolish(w);
    w->style()->polish(w);
}

QString vtDir()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/eter/voicetracks");
    QDir().mkpath(dir);
    return dir;
}
} // namespace

QuickVtDialog::QuickVtDialog(Database *db, Engine *engine, bool hasSelection, QWidget *parent)
    : QDialog(parent), db_(db), engine_(engine)
{
    setWindowTitle(TR("Gyors voice track"));
    setMinimumWidth(460);
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 14);
    root->setSpacing(10);

    auto *nameRow = new QHBoxLayout;
    auto *nameLabel = new QLabel(TR("Név"));
    name_ = new QLineEdit(TR("Voice track %1").arg(eter::wallNow().toString(QStringLiteral("HH:mm"))));
    name_->setAccessibleName(TR("A voice track neve"));
    nameLabel->setBuddy(name_);
    nameRow->addWidget(nameLabel);
    nameRow->addWidget(name_, 1);
    root->addLayout(nameRow);

    // Felvétel: nagy gomb, mellette az idő, alatta a szint
    auto *recRow = new QHBoxLayout;
    record_ = new QPushButton;
    record_->setProperty("tall", true);
    record_->setMinimumWidth(150);
    time_ = new QLabel(QStringLiteral("0:00.0"));
    time_->setObjectName("clock");
    recRow->addWidget(record_);
    recRow->addSpacing(8);
    recRow->addWidget(time_);
    recRow->addStretch(1);
    root->addLayout(recRow);
    meter_ = new MeterWidget(8);
    root->addWidget(meter_);
    status_ = new QLabel;
    status_->setObjectName("small");
    status_->setWordWrap(true);
    root->addWidget(status_);

    auto *listenRow = new QHBoxLayout;
    play_ = new QPushButton;
    play_->setToolTip(TR("Visszahallgatás az előhallgatáson (nem megy adásba)"));
    retake_ = new QPushButton(TR("Újravétel"));
    retake_->setToolTip(TR("Ez a felvétel törlődik, és újat vehetsz fel"));
    listenRow->addWidget(play_);
    listenRow->addWidget(retake_);
    listenRow->addStretch(1);
    root->addLayout(listenRow);

    auto *placeCap = new QLabel(TR("HOVA KERÜLJÖN"));
    placeCap->setObjectName("caption");
    root->addSpacing(4);
    root->addWidget(placeCap);
    place_ = new QButtonGroup(this);
    const QString labels[4] = {TR("A szóló elem után (következőnek szól)"), TR("A kijelölt sor után"),
                               TR("A playlist végére"), TR("Csak a hangtárba")};
    for (int i = 0; i < 4; ++i) {
        placeBtn_[i] = new QRadioButton(labels[i]);
        place_->addButton(placeBtn_[i], i);
        root->addWidget(placeBtn_[i]);
    }
    const int savedPlace = std::clamp(QSettings().value("quickvt/place", 0).toInt(), 0, 3);
    placeBtn_[savedPlace]->setChecked(true);
    setHasSelection(hasSelection);

    // Egyszer használatos felvétel: az első lejátszás után törlődik (a fájl és a hangtári elem is). Csak playlistbe tett felvételnél.
    deleteAfter_ = new QCheckBox(TR("Törlés az első lejátszás után"));
    deleteAfter_->setToolTip(TR("A felvétel (a fájl és a hangtári elem) törlődik, miután egyszer lejátszódott, és már nincs a playlistben. "
                                "Ha csak a hangtárba mented, megmarad."));
    deleteAfter_->setChecked(QSettings().value("quickvt/deleteAfter", false).toBool());
    root->addSpacing(2);
    root->addWidget(deleteAfter_);
    connect(deleteAfter_, &QCheckBox::toggled, this, [](bool on) { QSettings().setValue("quickvt/deleteAfter", on); });
    connect(place_, &QButtonGroup::idClicked, this, [this](int id) { deleteAfter_->setEnabled(id != LibraryOnly); });
    deleteAfter_->setEnabled(savedPlace != LibraryOnly);

    root->addStretch(1);
    auto *buttons = new QHBoxLayout;
    auto *cancel = new QPushButton(TR("Mégse"));
    save_ = new QPushButton(TR("Mentés és beillesztés"));
    save_->setProperty("accent", true);
    save_->setDefault(true);
    buttons->addStretch(1);
    buttons->addWidget(cancel);
    buttons->addWidget(save_);
    root->addLayout(buttons);

    tick_ = new QTimer(this);
    tick_->setInterval(50);
    connect(tick_, &QTimer::timeout, this, [this] {
        if (recording_) {
            const float p = engine_->recordPeak();
            meter_->feed(p, p);
            const qint64 ms = clock_.elapsed();
            time_->setText(QStringLiteral("%1:%2.%3").arg(ms / 60000).arg(ms / 1000 % 60, 2, 10, QLatin1Char('0')).arg(ms / 100 % 10));
        } else if (playing_) {
            auto &src = engine_->source(kListen);
            float l, r;
            src.takePeaks(l, r);
            meter_->feed(l, r);
            if (src.takeFinished() || !src.playing()) stopPlayback();
        } else {
            meter_->feed(0.f, 0.f);
        }
    });
    tick_->start();

    connect(record_, &QPushButton::clicked, this, &QuickVtDialog::toggleRecord);
    connect(play_, &QPushButton::clicked, this, &QuickVtDialog::togglePlayback);
    connect(retake_, &QPushButton::clicked, this, [this] {
        discard();
        toggleRecord();
    });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(save_, &QPushButton::clicked, this, &QuickVtDialog::save);
    connect(place_, &QButtonGroup::idClicked, this, [this](int id) { QSettings().setValue("quickvt/place", id); updateUi(); });
    connect(name_, &QLineEdit::textChanged, this, &QuickVtDialog::updateUi);
    status_->setText(TR("A felvétel az alapértelmezett hangbemenetről (mikrofon) megy; az adás közben is vehetsz fel."));
    updateUi();
}

QuickVtDialog::~QuickVtDialog()
{
    if (recording_) engine_->stopRecording();
    stopPlayback();
}

void QuickVtDialog::setHasSelection(bool on)
{
    placeBtn_[AfterSelected]->setEnabled(on);
    if (!on && placeBtn_[AfterSelected]->isChecked()) placeBtn_[AfterOnAir]->setChecked(true);
}

void QuickVtDialog::setPlaceForTest(Place p) { placeBtn_[p]->setChecked(true); }

QString QuickVtDialog::statusForTest() const { return status_->text(); }

void QuickVtDialog::updateUi()
{
    const bool have = !take_.empty();
    record_->setText(recording_ ? TR("■  Felvétel vége") : TR("●  Felvétel"));
    record_->setProperty("danger", recording_);
    repolish(record_);
    record_->setEnabled(!playing_ && !(have && !recording_));
    play_->setText(playing_ ? TR("■  Stop") : TR("▶  Visszahallgatás"));
    play_->setEnabled(have && !recording_);
    retake_->setEnabled(have && !recording_ && !playing_);
    save_->setEnabled(have && !recording_ && !name_->text().trimmed().isEmpty());
    save_->setText(place_->checkedId() == LibraryOnly ? TR("Mentés a hangtárba") : TR("Mentés és beillesztés"));
}

void QuickVtDialog::toggleRecord()
{
    if (!recording_) {
        if (!take_.empty()) return;
        stopPlayback();
        std::string err;
        if (!engine_->startRecording(&err)) {
            status_->setText(QString::fromStdString(err));
            return;
        }
        recording_ = true;
        clock_.start();
        status_->setText(TR("Felvétel… Beszélj a mikrofonba, majd nyomd meg a „Felvétel vége” gombot."));
        updateUi();
        return;
    }
    std::vector<float> samples = engine_->stopRecording();
    recording_ = false;
    // Fejlesztéshez: mikrofon nélküli géphez 3 mp-es szinuszhang a felvétel helyett.
    if (qEnvironmentVariableIsSet("ETER_QUICKVT_FAKE")) {
        samples.assign(size_t(eter::kRate) / 2, 0.f);
        for (int i = 0; i < eter::kRate * 3; ++i) samples.push_back(0.3f * float(std::sin(i * 2 * M_PI * 440.0 / eter::kRate)));
        samples.resize(samples.size() + eter::kRate / 2, 0.f);
    }
    // A csend levágása az elejéről és a végéről (küszöb: −40 dB), kis ráhagyással – mint a Mix editorban.
    const float threshold = 0.01f;
    size_t first = 0, last = samples.size();
    while (first < samples.size() && std::fabs(samples[first]) < threshold) ++first;
    while (last > first && std::fabs(samples[last - 1]) < threshold) --last;
    if (last <= first || last - first < size_t(eter::kRate) / 4) {
        status_->setText(TR("A felvétel üres vagy túl halk – nem jött jel a mikrofonról."));
        updateUi();
        return;
    }
    first = first > size_t(eter::kRate) / 10 ? first - eter::kRate / 10 : 0;
    last = std::min(samples.size(), last + size_t(eter::kRate) / 4);
    take_.assign(samples.begin() + first, samples.begin() + last);
    takePath_ = vtDir() + QStringLiteral("/vt-%1.wav").arg(eter::wallNow().toString(QStringLiteral("yyyyMMdd-HHmmss")));
    if (!writeMonoWav(takePath_, take_, eter::kRate)) {
        status_->setText(TR("A felvétel nem menthető ide: %1").arg(takePath_));
        take_.clear();
        takePath_.clear();
        updateUi();
        return;
    }
    const qint64 ms = qint64(take_.size()) * 1000 / eter::kRate;
    time_->setText(formatMs(ms));
    status_->setText(TR("Felvétel kész (%1). Hallgasd vissza, adj neki nevet, majd mentsd.").arg(formatMs(ms)));
    updateUi();
}

void QuickVtDialog::togglePlayback()
{
    if (playing_) {
        stopPlayback();
        return;
    }
    if (takePath_.isEmpty()) return;
    auto &src = engine_->source(kListen);
    std::string err;
    if (!src.load(takePath_.toStdString(), &err)) {
        status_->setText(TR("A felvétel nem játszható le."));
        return;
    }
    src.play();
    playing_ = true;
    updateUi();
}

void QuickVtDialog::stopPlayback()
{
    if (!playing_) return;
    playing_ = false;
    engine_->source(kListen).unload();
    updateUi();
}

void QuickVtDialog::discard()
{
    stopPlayback();
    if (!takePath_.isEmpty()) QFile::remove(takePath_);
    take_.clear();
    takePath_.clear();
    time_->setText(QStringLiteral("0:00.0"));
    updateUi();
}

void QuickVtDialog::save()
{
    if (take_.empty() || recording_) return;
    stopPlayback();
    Item it;
    it.categoryId = db_->voiceTrackCategory();
    it.path = takePath_;
    it.title = name_->text().trimmed();
    it.durationMs = qint64(take_.size()) * 1000 / eter::kRate;
    const int id = db_->addItem(it);
    if (!id) {
        status_->setText(TR("A voice track nem került be a hangtárba."));
        return;
    }
    db_->notifyItemsChanged();
    takePath_.clear();                                // már a hangtáré, bezáráskor nem törlődik
    if (deleteAfter_->isChecked() && place_->checkedId() != LibraryOnly) {
        QStringList temp = QSettings().value("quickvt/temp").toStringList();
        temp << QString::number(id);
        QSettings().setValue("quickvt/temp", temp);
    }
    take_.clear();
    emit saved(id, place_->checkedId());
    accept();
}

void QuickVtDialog::closeEvent(QCloseEvent *e)
{
    if (recording_) {
        engine_->stopRecording();
        recording_ = false;
    }
    discard();
    QDialog::closeEvent(e);
}

void QuickVtDialog::reject()
{
    if (recording_) {
        engine_->stopRecording();
        recording_ = false;
    }
    discard();
    QDialog::reject();
}
