#include "ui/Splash.h"
#include "core/ErrorLog.h"
#include "i18n.h"
#include "ui/Theme.h"

#include <QApplication>
#include <QFileInfo>
#include <QFontDatabase>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <cstring>
#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace {

Splash *g_splash = nullptr;

// A lépések, és az a jelölés (elog::startupMark), amely az adott lépés végét jelzi.
struct Step {
    const char *label;
    const char *endMark;
};
const Step kSteps[8] = {
    {QT_TRANSLATE_NOOP("", "Előkészítés"), "a program előkészítése"},
    {QT_TRANSLATE_NOOP("", "SQL szerver ellenőrzése"), "SQL szerver ellenőrzése"},
    {QT_TRANSLATE_NOOP("", "Adatbázis megnyitása"), "adatbázis megnyitása"},
    {QT_TRANSLATE_NOOP("", "Előadói adatok, stream"), "előadói adatok, stream"},
    {QT_TRANSLATE_NOOP("", "Hangtár betöltése"), "felület (hangtár betöltése)"},
    {QT_TRANSLATE_NOOP("", "Hangeszközök"), "hangeszközök"},
    {QT_TRANSLATE_NOOP("", "MIDI"), "MIDI"},
    {QT_TRANSLATE_NOOP("", "Playlist és lejátszók"), "főablak összeállítása"},
};
constexpr int kStepCount = 8;
constexpr int kW = 560, kH = 330;

QString seconds(qint64 ms) { return i18n::locale().toString(ms / 1000.0, 'f', 1); }

} // namespace

void Splash::start(const QString &dbName)
{
    if (g_splash) return;
    g_splash = new Splash(dbName);
    elog::setStartupObserver(&Splash::onMark);
    elog::setStartupPump(&Splash::pump);
    Database::setMigrationObserver(&Splash::onMigration);
    g_splash->show();
    g_splash->raise();
    // Az első megjelenéshez egyszer kell az eseménykezelés (ekkor még csak a main() fut, a főablak nincs meg);
    // később a frissítés közvetlen újrarajzolással megy, eseménykezelés nélkül.
    QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    g_splash->repaint();
}

Splash::Splash(const QString &dbName)
    : QWidget(nullptr, Qt::SplashScreen | Qt::FramelessWindowHint), dbName_(dbName)
{
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_DeleteOnClose);
    setFixedSize(kW, kH);
    if (QScreen *sc = QApplication::primaryScreen()) move(sc->availableGeometry().center() - rect().center());
    clock_.start();
}

void Splash::finish() { onMark(nullptr); }
void Splash::skipTo(const char *step) { onMark(step); }

// A blokkoló lépések alatt: a képernyő újrarajzolása (az eltelt idő is frissül), és Windowson jelzés a rendszernek,
// hogy a program fut (PeekMessage, az üzenetek feldolgozása nélkül: így a félig felépült főablakhoz nem jut el semmi).
void Splash::pump()
{
    if (!g_splash) return;
#ifdef Q_OS_WIN
    MSG msg;
    PeekMessageW(&msg, nullptr, 0, 0, PM_NOREMOVE);
#endif
    g_splash->repaint();
}

void Splash::onMark(const char *step)
{
    if (!g_splash) return;
    if (!step) {
        elog::setStartupObserver(nullptr);
        elog::setStartupPump(nullptr);
        Database::setMigrationObserver(nullptr);
        g_splash->close();
        g_splash = nullptr;
        return;
    }
    g_splash->mark(step);
}

void Splash::onMigration(const Database::MigrationProgress &m)
{
    if (!g_splash) return;
    Splash &s = *g_splash;
    using P = Database::MigrationProgress;
    const qint64 now = s.clock_.elapsed();
    if (!s.migrating_ && m.stage != P::Done) {
        s.migrating_ = true;
        s.migStart_ = s.stageStart_ = now;
        std::fill(std::begin(s.stageTook_), std::end(s.stageTook_), 0);
    } else if (s.migrating_ && m.stage != s.mig_.stage) {
        if (s.mig_.stage < P::Done) s.stageTook_[s.mig_.stage] = now - s.stageStart_;
        s.stageStart_ = now;
    }
    const bool newStage = m.stage != s.mig_.stage || !s.mig_.to;
    s.mig_ = m;
    if (m.stage == P::Done) {
        s.migrating_ = false;
        s.migTook_ = now - s.migStart_;
    }
    pump();
    if (newStage && qEnvironmentVariableIsSet("ETER_SPLASH_GRAB"))
        s.grab().save(qEnvironmentVariable("ETER_SPLASH_GRAB") + QStringLiteral("-sema%1.png").arg(int(m.stage)));
}

void Splash::mark(const char *step)
{
    // A jelölés a lépés végét mondja meg; a köztes jelölések (például „playlist betöltése”) nem léptetnek.
    for (int i = current_; i < kStepCount; ++i) {
        if (std::strcmp(kSteps[i].endMark, step) != 0) continue;
        const qint64 now = clock_.elapsed();
        for (int k = current_; k <= i; ++k) took_[k] = k == i ? now - stepStart_ : 0;
        stepStart_ = now;
        current_ = i + 1;
        break;
    }
    pump();
    // Fejlesztéshez: minden lépés után kép a képernyőről (ETER_SPLASH_GRAB = fájlnév eleje).
    if (qEnvironmentVariableIsSet("ETER_SPLASH_GRAB"))
        grab().save(qEnvironmentVariable("ETER_SPLASH_GRAB") + QStringLiteral("-%1.png").arg(current_));
}

void Splash::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const QColor panel = theme::panel, border = theme::border, text = theme::text,
                 muted = theme::muted, amber = theme::amber, green = theme::green,
                 track = theme::panel2;
    QColor faint = muted;
    faint.setAlphaF(0.6);

    QPainterPath frame;
    frame.addRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 10, 10);
    p.fillPath(frame, panel);
    p.setPen(border);
    p.drawPath(frame);

    QFont base = QApplication::font();
    const QFont mono = base;          // a számok is az alap betűvel (nincs külön számbetű)
    auto font = [&](const QFont &f, int px, int weight = QFont::Normal) {
        QFont x = f;
        x.setPixelSize(px);
        x.setWeight(QFont::Weight(weight));
        return x;
    };
    const int pad = 26;

    // Fejléc: ikon, név, verzió, az eddig eltelt idő
    theme::appIcon().paint(&p, QRect(pad, 22, 48, 48));
    p.setPen(text);
    p.setFont(font(base, 26, QFont::Bold));
    p.drawText(QRect(pad + 62, 20, 300, 32), Qt::AlignLeft | Qt::AlignVCenter, QStringLiteral("Éter"));
    p.setPen(muted);
    p.setFont(font(base, 12));
    p.drawText(QRect(pad + 62, 52, 300, 18), Qt::AlignLeft | Qt::AlignVCenter, TR("rádiós playout · %1").arg(QStringLiteral(ETER_VERSION)));
    p.setFont(font(mono, 12));
    p.drawText(QRect(kW - pad - 120, 22, 120, 48), Qt::AlignRight | Qt::AlignVCenter, TR("%1 mp").arg(seconds(clock_.elapsed())));

    // A folyamatban lévő lépés és az előrehaladás
    const int y = 92;
    p.setPen(text);
    p.setFont(font(base, 13, QFont::DemiBold));
    const QString now = migrating_ ? TR("Adatbázis frissítése az új verzióhoz…") : current_ < kStepCount ? TR(kSteps[current_].label) + QStringLiteral("…") : TR("Indul…");
    p.drawText(QRect(pad, y, kW - 2 * pad - 60, 20), Qt::AlignLeft | Qt::AlignVCenter, now);
    p.setPen(muted);
    p.setFont(font(base, 12));
    p.drawText(QRect(kW - pad - 60, y, 60, 20), Qt::AlignRight | Qt::AlignVCenter,
               QStringLiteral("%1/%2").arg(std::min(current_ + 1, kStepCount)).arg(kStepCount));
    const QRectF bar(pad, y + 28, kW - 2 * pad, 6);
    p.setPen(Qt::NoPen);
    p.setBrush(track);
    p.drawRoundedRect(bar, 3, 3);
    p.setBrush(amber);
    p.drawRoundedRect(QRectF(bar.x(), bar.y(), bar.width() * std::max(0.04, double(current_) / kStepCount), bar.height()), 3, 3);

    // A lépések két oszlopban
    const int gy = y + 52;
    p.setPen(border);
    p.drawLine(pad, gy, kW - pad, gy);
    const int colW = (kW - 2 * pad - 24) / 2, rowH = 24;
    if (migrating_) paintMigration(p, QRect(pad, gy + 12, kW - 2 * pad, 4 * rowH + 30));
    for (int i = 0; i < kStepCount && !migrating_; ++i) {
        const QRect r(pad + (i / 4) * (colW + 24), gy + 12 + (i % 4) * rowH, colW, rowH);
        const bool done = i < current_, active = i == current_;
        QString mark = done ? QStringLiteral("✓") : active ? QStringLiteral("●") : QStringLiteral("○");
        p.setFont(font(base, 12));
        p.setPen(done ? green : active ? amber : faint);
        p.drawText(QRect(r.x(), r.y(), 18, r.height()), Qt::AlignLeft | Qt::AlignVCenter, mark);
        p.setPen(done ? muted : active ? text : faint);
        p.drawText(QRect(r.x() + 20, r.y(), r.width() - 70, r.height()), Qt::AlignLeft | Qt::AlignVCenter, TR(kSteps[i].label));
        if (done || active) {
            p.setFont(font(mono, 11));
            p.setPen(muted);
            p.drawText(QRect(r.right() - 50, r.y(), 50, r.height()), Qt::AlignRight | Qt::AlignVCenter,
                       seconds(done ? took_[i] : clock_.elapsed() - stepStart_));
        }
    }

    // Lábléc
    p.setFont(font(base, 11));
    p.setPen(muted);
    const QRect foot(pad, kH - 34, kW - 2 * pad, 20);
    p.drawText(foot, Qt::AlignLeft | Qt::AlignVCenter, TR("Adatbázis: %1").arg(dbName_));
    p.drawText(foot, Qt::AlignRight | Qt::AlignVCenter, QStringLiteral("https://eter.co.hu"));
    if (mig_.to && !migrating_) {
        p.setPen(green);
        p.drawText(foot.translated(0, -22), Qt::AlignLeft | Qt::AlignVCenter,
                   TR("Az adatbázis frissült: %1. → %2. séma, %3 mp").arg(mig_.from).arg(mig_.to).arg(seconds(migTook_)));
    }
}

// A sémafrissítés: miért tart tovább az indulás, melyik szakasznál tart, és hogy nem szabad bezárni.
void Splash::paintMigration(QPainter &p, const QRect &r)
{
    using P = Database::MigrationProgress;
    const QColor text = theme::text, muted = theme::muted, amber = theme::amber, green = theme::green;
    QColor faint = muted;
    faint.setAlphaF(0.6);
    auto font = [](int px, int weight = QFont::Normal) {
        QFont f = QApplication::font();
        f.setPixelSize(px);
        f.setWeight(QFont::Weight(weight));
        return f;
    };
    p.setFont(font(12));
    p.setPen(text);
    const QString why = TR("Ez a verzió új adatbázis-sémát használ (%1. → %2.). Csak a frissítés utáni első induláskor fut le, "
                           "nagy hangtárnál percekig is tarthat. Ne zárd be a programot.").arg(mig_.from).arg(mig_.to);
    const QRect whyRect(r.x(), r.y() - 4, r.width(), 50);
    p.drawText(whyRect, Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, why);
    const QString names[3] = {mig_.backupSkipped ? TR("Biztonsági mentés: kihagyva") : TR("Biztonsági mentés"), TR("Séma frissítése"), TR("Ellenőrzés")};
    for (int i = 0; i < 3; ++i) {
        const QRect row(r.x(), r.y() + 52 + i * 22, r.width(), 22);
        const bool done = i < mig_.stage, active = i == mig_.stage;
        p.setFont(font(12));
        p.setPen(done ? green : active ? amber : faint);
        p.drawText(QRect(row.x(), row.y(), 18, row.height()), Qt::AlignLeft | Qt::AlignVCenter,
                   done ? QStringLiteral("✓") : active ? QStringLiteral("●") : QStringLiteral("○"));
        p.setPen(done ? muted : active ? text : faint);
        QString name = names[i];
        if (active && i != P::Check && mig_.percent > 0) name += QStringLiteral(" · %1%").arg(mig_.percent);
        p.drawText(QRect(row.x() + 20, row.y(), row.width() - 90, row.height()), Qt::AlignLeft | Qt::AlignVCenter, name);
        if (done || active) {
            p.setFont(font(11));
            p.setPen(muted);
            p.drawText(row, Qt::AlignRight | Qt::AlignVCenter, TR("%1 mp").arg(seconds(done ? stageTook_[i] : clock_.elapsed() - stageStart_)));
        }
    }
}
