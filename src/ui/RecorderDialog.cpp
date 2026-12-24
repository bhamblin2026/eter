#include "RecorderDialog.h"
#include "Library.h"
#include "Theme.h"
#include "Widgets.h"
#include "audio/Engine.h"
#include "core/ErrorLog.h"
#include "db/Database.h"
#include "i18n.h"

#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include <QDateTime>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QStyle>
#include <QTimer>
#include <QVBoxLayout>
#include <QtEndian>
#include <algorithm>
#include <cmath>

using eter::Engine;

namespace {
constexpr Engine::Channel kListen = Engine::Pfl5;
constexpr float kLoud = 0.01f;                         // −40 dBFS: ez alatt csend (a levágáshoz)
constexpr int kHeader = 44;

QByteArray wavHeader(int channels, qint64 dataBytes)
{
    QByteArray h(kHeader, 0);
    char *p = h.data();
    auto u32 = [&](int at, quint32 v) { qToLittleEndian(v, p + at); };
    auto u16 = [&](int at, quint16 v) { qToLittleEndian(v, p + at); };
    const quint32 n = quint32(std::min<qint64>(dataBytes, 0xFFFFFFFFll - 36));
    memcpy(p, "RIFF", 4);
    u32(4, n + 36);
    memcpy(p + 8, "WAVEfmt ", 8);
    u32(16, 16);
    u16(20, 1);
    u16(22, quint16(channels));
    u32(24, eter::kRate);
    u32(28, quint32(eter::kRate * channels * 2));
    u16(32, quint16(channels * 2));
    u16(34, 16);
    memcpy(p + 36, "data", 4);
    u32(40, n);
    return h;
}
void repolish(QWidget *w)
{
    w->style()->unpolish(w);
    w->style()->polish(w);
}
}

QString RecorderDialog::defaultFolder()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/eter/recordings");
}

RecorderDialog::RecorderDialog(Database *db, Engine *engine, int targetItemId, int categoryId, QWidget *parent)
    : QDialog(parent), db_(db), engine_(engine), target_(targetItemId)
{
    const Item target = target_ ? db_->item(target_) : Item();
    setWindowTitle(target_ ? TR("Hangfelvétel: %1").arg(target.title) : TR("Hangfelvétel a hangtárba"));
    setMinimumWidth(520);
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 14);
    root->setSpacing(10);
    QSettings s;

    auto *srcRow = new QHBoxLayout;
    source_ = new QComboBox;
    source_->setAccessibleName(TR("Forrás"));
    source_->addItem(TR("Alapértelmezett bemenet"), QString());
    for (const auto &d : engine_->captureDevices()) source_->addItem(QString::fromStdString(d.name), QString::fromStdString(d.name));
    source_->setCurrentIndex(std::max(0, source_->findData(s.value(QStringLiteral("recorder/source")).toString())));
    source_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    source_->setMinimumContentsLength(18);
    channels_ = new QComboBox;
    channels_->setAccessibleName(TR("Csatornák"));
    channels_->addItem(TR("sztereó"), 2);
    channels_->addItem(TR("mono"), 1);
    channels_->setCurrentIndex(std::max(0, channels_->findData(s.value(QStringLiteral("recorder/channels"), 2).toInt())));
    srcRow->addWidget(new QLabel(TR("Forrás")));
    srcRow->addWidget(source_, 1);
    srcRow->addWidget(channels_);
    root->addLayout(srcRow);
    meter_ = new MeterWidget(9);
    root->addWidget(meter_);

    auto *recRow = new QHBoxLayout;
    record_ = new QPushButton;
    record_->setProperty("tall", true);
    record_->setMinimumWidth(170);
    time_ = new QLabel(QStringLiteral("0:00:00"));
    time_->setObjectName("clock");
    state_ = new QLabel;
    recRow->addWidget(record_);
    recRow->addSpacing(10);
    recRow->addWidget(time_);
    recRow->addSpacing(10);
    recRow->addWidget(state_);
    recRow->addStretch(1);
    root->addLayout(recRow);

    trim_ = new QCheckBox(TR("Az elejéről és a végéről vágja le a csendet"));
    trim_->setChecked(s.value(QStringLiteral("recorder/trim"), true).toBool());
    normalize_ = new QCheckBox(TR("Hangerő beállítása a célhangosságra (a fájl nem változik)"));
    normalize_->setChecked(s.value(QStringLiteral("recorder/normalize"), true).toBool());
    normalize_->setToolTip(TR("A mentés után megméri a felvételt, és a lejátszás hangerejét igazítja (cél: Beállítások → Általános és hang → Elemek hangereje)."));
    root->addWidget(trim_);
    root->addWidget(normalize_);

    auto *form = new QFormLayout;
    form->setHorizontalSpacing(12);
    if (!target_) {
        title_ = new QLineEdit(TR("Felvétel %1").arg(eter::wallNow().toString(QStringLiteral("yyyy-MM-dd HH:mm"))));
        artist_ = new QLineEdit;
        category_ = new QComboBox;
        for (const Category &c : db_->itemCategories()) category_->addItem(swatchIcon(QColor(c.color)), c.label(), c.id);
        if (categoryId <= 0) categoryId = s.value(QStringLiteral("recorder/category")).toInt();
        category_->setCurrentIndex(std::max(0, category_->findData(categoryId)));
        form->addRow(TR("Cím"), title_);
        form->addRow(TR("Előadó"), artist_);
        form->addRow(TR("Kategória"), category_);
        connect(title_, &QLineEdit::textChanged, this, &RecorderDialog::updateUi);
    }
    auto *dirRow = new QHBoxLayout;
    folder_ = new QLineEdit(s.value(QStringLiteral("recorder/folder")).toString());
    folder_->setPlaceholderText(QDir::toNativeSeparators(defaultFolder()));
    auto *browse = new QPushButton(TR("Tallózás…"));
    dirRow->addWidget(folder_, 1);
    dirRow->addWidget(browse);
    form->addRow(TR("Mentés ide"), dirRow);
    root->addLayout(form);
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString d = QFileDialog::getExistingDirectory(this, TR("A felvételek mappája"), folder_->text().isEmpty() ? defaultFolder() : folder_->text());
        if (!d.isEmpty()) folder_->setText(d);
    });
    status_ = new QLabel(db_->isServer() ? TR("Több gépnél olyan mappát válassz, amelyet minden gép elér. Adás közben is használható.")
                                         : TR("Adás közben is használható: az adás hangját nem érinti."));
    status_->setObjectName("small");
    status_->setWordWrap(true);
    root->addWidget(status_);
    root->addStretch(1);

    auto *buttons = new QHBoxLayout;
    play_ = new QPushButton;
    play_->setToolTip(TR("Visszahallgatás az előhallgatáson (nem megy adásba)"));
    again_ = new QPushButton(TR("Újra"));
    again_->setToolTip(TR("Ez a felvétel törlődik, és újat vehetsz fel"));
    discard_ = new QPushButton(TR("Eldobás"));
    save_ = new QPushButton(TR("Mentés"));
    save_->setProperty("accent", true);
    buttons->addWidget(play_);
    buttons->addWidget(again_);
    buttons->addStretch(1);
    buttons->addWidget(discard_);
    buttons->addWidget(save_);
    root->addLayout(buttons);

    timer_ = new QTimer(this);
    timer_->setInterval(40);
    connect(timer_, &QTimer::timeout, this, &RecorderDialog::tick);
    timer_->start();
    connect(record_, &QPushButton::clicked, this, &RecorderDialog::toggleRecord);
    connect(play_, &QPushButton::clicked, this, &RecorderDialog::togglePlayback);
    connect(again_, &QPushButton::clicked, this, [this] {
        discard();
        toggleRecord();
    });
    connect(discard_, &QPushButton::clicked, this, [this] {
        discard();
        status_->setText(TR("A felvétel eldobva."));
    });
    connect(save_, &QPushButton::clicked, this, &RecorderDialog::save);
    connect(trim_, &QCheckBox::toggled, this, &RecorderDialog::updateUi);
    updateUi();
}

RecorderDialog::~RecorderDialog()
{
    if (recording_) engine_->stopRecording();
    stopPlayback();
    discard();
}

void RecorderDialog::setTitleForTest(const QString &t) { if (title_) title_->setText(t); }
QString RecorderDialog::statusForTest() const { return status_->text(); }

qint64 RecorderDialog::firstFrame() const
{
    return trim_->isChecked() && loudFirst_ >= 0 ? std::max<qint64>(0, loudFirst_ - eter::kRate / 10) : 0;
}
qint64 RecorderDialog::lastFrame() const
{
    return trim_->isChecked() && loudLast_ >= 0 ? std::min(frames_, loudLast_ + eter::kRate / 4) : frames_;
}

void RecorderDialog::updateUi()
{
    const bool have = frames_ > 0 && !recording_;
    record_->setText(recording_ ? TR("■  Megállítás") : TR("●  Felvétel"));
    record_->setProperty("danger", recording_);
    repolish(record_);
    record_->setEnabled(recording_ || (!playing_ && !have));
    state_->setText(recording_ ? TR("● FELVÉTEL") : QString());
    state_->setStyleSheet(QStringLiteral("color: %1; font-weight: 700;").arg(theme::red.name()));
    for (QWidget *w : {static_cast<QWidget *>(source_), static_cast<QWidget *>(channels_)}) w->setEnabled(!recording_);
    play_->setText(playing_ ? TR("■  Stop") : TR("▶  Visszahallgatás"));
    play_->setEnabled(have);
    again_->setEnabled(have && !playing_);
    discard_->setEnabled(have);
    save_->setEnabled(have && (!title_ || !title_->text().trimmed().isEmpty()));
    const qint64 sec = (have ? lastFrame() - firstFrame() : frames_) / eter::kRate;
    time_->setText(QStringLiteral("%1:%2:%3").arg(sec / 3600).arg(sec / 60 % 60, 2, 10, QLatin1Char('0')).arg(sec % 60, 2, 10, QLatin1Char('0')));
}

void RecorderDialog::toggleRecord()
{
    if (!recording_) {
        if (frames_ > 0) return;
        stopPlayback();
        ch_ = channels_->currentData().toInt() == 1 ? 1 : 2;
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        QDir().mkpath(dir);
        raw_.setFileName(dir + QStringLiteral("/felvetel-%1.wav").arg(QDateTime::currentMSecsSinceEpoch()));
        if (!raw_.open(QIODevice::ReadWrite | QIODevice::Truncate) || raw_.write(wavHeader(ch_, 0)) != kHeader) {
            status_->setText(TR("A felvétel nem menthető ide: %1").arg(raw_.fileName()));
            raw_.close();
            return;
        }
        std::string err;
        if (!engine_->startRecording(&err, source_->currentData().toString().toStdString(), ch_)) {
            status_->setText(QString::fromStdString(err));
            raw_.close();
            raw_.remove();
            return;
        }
        QSettings s;
        s.setValue(QStringLiteral("recorder/source"), source_->currentData());
        s.setValue(QStringLiteral("recorder/channels"), ch_);
        frames_ = 0;
        loudFirst_ = loudLast_ = -1;
        peak_ = 0;
        writeFailed_ = false;
        fakeFrames_ = 0;
        fake_.start();
        recording_ = true;
        status_->setText(TR("Felvétel… A „Megállítás” után visszahallgathatod, újra felveheted vagy elmentheted."));
        updateUi();
        return;
    }
    drain();
    write(engine_->stopRecording());
    recording_ = false;
    raw_.seek(0);
    raw_.write(wavHeader(ch_, frames_ * ch_ * 2));
    raw_.flush();
    if (writeFailed_) status_->setText(TR("A lemez megtelt vagy nem írható: a felvétel eddig a pontig maradt meg."));
    else if (frames_ <= 0) status_->setText(TR("Nem jött hang a bemenetről."));
    else if (loudFirst_ < 0) status_->setText(TR("A felvétel végig csendes: ellenőrizd a forrást és a mikrofont."));
    else if (peak_ >= 0.999f) status_->setText(TR("Felvétel kész, de a jel helyenként túlvezérelt. Halkíts a bemeneten, és vedd fel újra."));
    else status_->setText(TR("Felvétel kész. Hallgasd vissza, majd mentsd."));
    if (frames_ <= 0) discard();
    updateUi();
}

void RecorderDialog::drain()
{
    std::vector<float> x = engine_->takeRecorded();
    // Fejlesztéshez: mikrofon nélküli géphez 0,5 mp csend után szinuszhang.
    if (qEnvironmentVariableIsSet("ETER_RECORDER_FAKE")) {
        x.clear();
        const qint64 upTo = fake_.elapsed() * eter::kRate / 1000;
        for (; fakeFrames_ < upTo; ++fakeFrames_) {
            const float v = fakeFrames_ < eter::kRate / 2 ? 0.f : 0.05f * float(std::sin(double(fakeFrames_) * 2 * M_PI * 997.0 / eter::kRate));
            for (int c = 0; c < ch_; ++c) x.push_back(v);
        }
    }
    write(x);
}

void RecorderDialog::write(const std::vector<float> &x)
{
    if (x.empty() || !raw_.isOpen() || writeFailed_) return;
    QByteArray b(qsizetype(x.size() * 2), Qt::Uninitialized);
    char *p = b.data();
    for (size_t i = 0; i < x.size(); ++i) {
        const float a = std::fabs(x[i]);
        peak_ = std::max(peak_, a);
        if (a >= kLoud) {
            loudLast_ = frames_ + qint64(i) / ch_;
            if (loudFirst_ < 0) loudFirst_ = loudLast_;
        }
        qToLittleEndian(qint16(std::lround(std::clamp(x[i], -1.f, 1.f) * 32767.f)), p + i * 2);
    }
    if (raw_.write(b) != b.size()) {
        writeFailed_ = true;
        elog::error(QStringLiteral("Felvétel"), TR("A lemez megtelt vagy nem írható: a felvétel eddig a pontig maradt meg."));
        return;
    }
    frames_ += qint64(x.size()) / ch_;
}

void RecorderDialog::tick()
{
    if (recording_) {
        drain();
        float l = 0, r = 0;
        engine_->recordPeaks(l, r);
        meter_->feed(l, r);
        const bool full = writeFailed_ || frames_ * ch_ * 2 > 4000000000ll;     // a WAV fájl felső határa (kb. 6 óra sztereóban)
        if (full) toggleRecord();
        else updateUi();
    } else if (playing_) {
        auto &src = engine_->source(kListen);
        if (src.path() != raw_.fileName().toStdString()) {                        // más kapta meg a csatornát
            playing_ = false;
            updateUi();
            return;
        }
        float l = 0, r = 0;
        src.takePeaks(l, r);
        meter_->feed(l, r);
        if (src.takeFinished() || !src.playing() || src.position() >= lastFrame()) stopPlayback();
    } else {
        meter_->feed(0.f, 0.f);
    }
}

void RecorderDialog::togglePlayback()
{
    if (playing_) {
        stopPlayback();
        return;
    }
    if (frames_ <= 0) return;
    emit previewStarting();
    auto &src = engine_->source(kListen);
    std::string err;
    if (!src.load(raw_.fileName().toStdString(), &err)) {
        status_->setText(TR("A felvétel nem játszható le."));
        return;
    }
    if (firstFrame() > 0) src.seek(firstFrame());
    src.play();
    playing_ = true;
    updateUi();
}

void RecorderDialog::stopPlayback()
{
    if (!playing_) return;
    playing_ = false;
    auto &src = engine_->source(kListen);
    if (src.path() == raw_.fileName().toStdString()) src.unload();
    updateUi();
}

void RecorderDialog::releasePreview() { stopPlayback(); }

void RecorderDialog::discard()
{
    stopPlayback();
    raw_.close();
    if (!raw_.fileName().isEmpty()) raw_.remove();
    raw_.setFileName(QString());
    frames_ = 0;
    loudFirst_ = loudLast_ = -1;
    updateUi();
}

void RecorderDialog::save()
{
    if (frames_ <= 0 || recording_) return;
    stopPlayback();
    const QString dir = folder_->text().trimmed().isEmpty() ? defaultFolder() : QDir::fromNativeSeparators(folder_->text().trimmed());
    if (!QDir().mkpath(dir)) {
        status_->setText(TR("A mappa nem hozható létre: %1").arg(QDir::toNativeSeparators(dir)));
        return;
    }
    // A fájl neve a címből és az időből: egyedi, és minden rendszeren érvényes.
    QString base = target_ ? db_->item(target_).title : title_->text().trimmed();
    for (QChar &c : base)
        if (!c.isLetterOrNumber() && c != QLatin1Char('-') && c != QLatin1Char(' ')) c = QLatin1Char('_');
    base = base.simplified().left(80);
    const QString path = QStringLiteral("%1/%2 %3.wav").arg(dir, base, eter::wallNow().toString(QStringLiteral("yyyyMMdd-HHmmss")));
    const qint64 from = firstFrame(), to = lastFrame(), bytes = (to - from) * ch_ * 2;
    QFile out(path);
    bool ok = out.open(QIODevice::WriteOnly) && out.write(wavHeader(ch_, bytes)) == kHeader && raw_.seek(kHeader + from * ch_ * 2);
    for (qint64 left = bytes; ok && left > 0;) {
        const QByteArray b = raw_.read(std::min<qint64>(left, 4 << 20));
        ok = !b.isEmpty() && out.write(b) == b.size();
        left -= b.size();
    }
    ok = ok && out.flush();
    out.close();
    if (!ok) {
        out.remove();
        status_->setText(TR("A felvétel nem menthető ide: %1").arg(QDir::toNativeSeparators(path)));
        return;
    }
    QSettings s;
    s.setValue(QStringLiteral("recorder/folder"), folder_->text().trimmed());
    s.setValue(QStringLiteral("recorder/trim"), trim_->isChecked());
    s.setValue(QStringLiteral("recorder/normalize"), normalize_->isChecked());
    if (target_) {
        discard();
        emit recordedFor(target_, path, normalize_->isChecked());
        accept();
        return;
    }
    Item it;
    it.categoryId = category_->currentData().toInt();
    it.title = title_->text().trimmed();
    it.artist = artist_->text().trimmed();
    it.path = path;
    it.durationMs = (to - from) * 1000 / eter::kRate;
    QString err;
    const int id = db_->addItem(it, &err);
    if (!id) {
        out.remove();
        status_->setText(TR("A felvétel nem került be a hangtárba: %1").arg(err));
        return;
    }
    s.setValue(QStringLiteral("recorder/category"), it.categoryId);
    discard();
    db_->notifyItemsChanged();
    emit db_->categoriesChanged();
    emit saved(id, normalize_->isChecked());
    accept();
}

bool RecorderDialog::leave()
{
    if (!recording_ && frames_ <= 0) return true;
    if (QMessageBox::question(this, TR("Nem mentett felvétel"), TR("A felvétel nincs elmentve. Eldobod?"),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return false;
    if (recording_) engine_->stopRecording();
    recording_ = false;
    discard();
    return true;
}

void RecorderDialog::closeEvent(QCloseEvent *e)
{
    if (leave()) QDialog::closeEvent(e);
    else e->ignore();
}

void RecorderDialog::reject()
{
    if (leave()) QDialog::reject();
}
