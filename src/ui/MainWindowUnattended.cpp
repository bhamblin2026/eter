// Karbantartási mód: hurokvédelem után (vagy kézzel) a program úgy indul, hogy semmi nem indul el magától.
#include "ui/MainWindow.h"

#include "core/ErrorLog.h"
#include "core/LibraryAnalyzer.h"
#include "core/LoudnessScanner.h"
#include "core/StationTime.h"
#include "i18n.h"
#include "ui/Theme.h"

#include <QAction>
#include <QFileInfo>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QVBoxLayout>

void showDiagReport(QWidget *parent, MainWindow *window);

QWidget *MainWindow::buildMaintenanceBar()
{
    maintBar_ = new QFrame;
    maintBar_->setObjectName("maintenanceBar");
    maintBar_->setStyleSheet(QStringLiteral("#maintenanceBar { background: #4a3708; border: 1px solid #f5a524; } #maintenanceBar QLabel { color: #ffffff; }"));
    theme::rawCss(maintBar_);
    auto *h = new QHBoxLayout(maintBar_);
    h->setContentsMargins(12, 8, 10, 8);
    h->setSpacing(10);
    auto *texts = new QVBoxLayout;
    texts->setSpacing(2);
    auto *title = new QLabel;
    title->setObjectName("maintenanceTitle");
    title->setWordWrap(true);
    maintInfo_ = new QLabel;
    maintInfo_->setObjectName("maintenanceInfo");
    maintInfo_->setWordWrap(true);
    maintTitle_ = title;
    texts->addWidget(title);
    texts->addWidget(maintInfo_);
    h->addLayout(texts, 1);
    auto *report = new QPushButton(TR("Hibajelentés…"));
    report->setObjectName("maintenanceReport");
    report->setFocusPolicy(Qt::NoFocus);
    auto *back = new QPushButton(TR("Vissza a normál működéshez"));
    back->setObjectName("maintenanceBack");
    back->setProperty("accent", true);
    back->setFocusPolicy(Qt::NoFocus);
    h->addWidget(report, 0, Qt::AlignVCenter);
    h->addWidget(back, 0, Qt::AlignVCenter);
    connect(report, &QPushButton::clicked, this, [this] { showDiagReport(this, this); });
    connect(back, &QPushButton::clicked, this, [this] { setMaintenance(false); });
    maintBar_->hide();
    updateMaintenanceBar();
    return maintBar_;
}

void MainWindow::updateMaintenanceBar()
{
    if (!maintBar_) return;
    maintBar_->setVisible(maintenance_);
    if (!maintenance_) return;
    const unattended::Verdict v = unattended::last();
    const bool automatic = v.maintenance;
    maintTitle_->setText(QStringLiteral("<b>%1</b>").arg(automatic ? TR("KARBANTARTÁSI MÓD: a lejátszás nem indult el magától")
                                                                   : TR("KARBANTARTÁSI MÓD: kézzel bekapcsolva")));
    QString info = TR("Semmi nem indul el magától; minden kézzel elindítható, szerkeszthető és menthető.");
    if (automatic) {
        info = TR("A program %1 percen belül %2-szor állt le váratlanul.").arg(v.minutes).arg(v.count);
        const QString at = eter::local(v.lastMs / 1000).toString(QStringLiteral("HH:mm"));
        info += QLatin1Char(' ') + (v.file.isEmpty() ? TR("Utolsó: %1.").arg(at)
                                                     : TR("Utolsó: %1, dekódolás közben (%2).").arg(at, QFileInfo(v.file).fileName().toHtmlEscaped()));
    }
    maintInfo_->setText(info);
}

void MainWindow::setMaintenance(bool on)
{
    if (maintAction_) {
        const QSignalBlocker b(maintAction_);
        maintAction_->setChecked(on);
    }
    if (on == maintenance_) return;
    const bool analyze = qEnvironmentVariable("ETER_ANALYZE") != QLatin1String("0");
    if (on) {
        maintenance_ = true;
        setModeKind(0);                          // a mentett üzemmód nem változik
        elog::warning(QStringLiteral("Karbantartás"), TR("Karbantartási mód bekapcsolva (kézzel)."));
    } else {
        const QString m = QSettings().value(QStringLiteral("ui/mode")).toString();
        maintenance_ = false;
        setModeKind(m == QLatin1String("full") ? 2 : (m == QLatin1String("semi") || m == QLatin1String("auto")) ? 1 : 0);
        unattended::forget();
        elog::info(QStringLiteral("Karbantartás"), TR("Karbantartási mód kikapcsolva, a program a szokásos módon működik."));
    }
    if (analyzer_) analyzer_->setPaused(maintenance_ || !analyze);
    if (loudness_) loudness_->setPaused(maintenance_ || !analyze);
    reloadWatchedFolders();
    updateMaintenanceBar();
    stationState_ = -1;
    updateStationId();
    if (!on) {
        checkProgramResume();
        checkStartPoint();
    }
}
