// Beállítások → Óra és időzóna: az állomás saját időzónája és az óraátállítás szabályai (az adatbázisban, minden gépen ugyanaz).
#include "ui/SettingsDialog.h"

#include "core/StationTime.h"
#include "db/Database.h"
#include "i18n.h"
#include "ui/MainWindow.h"
#include "ui/Theme.h"
#include "ui/TimeText.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCompleter>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTimeZone>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>

QString timetext::zoneCity(const QByteArray &id)
{
    return QString::fromLatin1(id).section(QLatin1Char('/'), -1).replace(QLatin1Char('_'), QLatin1Char(' '));
}

QString timetext::utc(int offsetS)
{
    const int m = std::abs(offsetS) / 60;
    QString s = QStringLiteral("UTC%1%2").arg(offsetS < 0 ? QStringLiteral("−") : QStringLiteral("+")).arg(m / 60);
    if (m % 60) s += QStringLiteral(":%1").arg(m % 60, 2, 10, QLatin1Char('0'));
    return s;
}

// „2027. március 28., vasárnap, 2:00 → 3:00”
QString timetext::shift(const eter::Shift &s)
{
    return QStringLiteral("%1, %2 → %3").arg(i18n::locale().toString(s.at.addSecs(-1).date(), TR("yyyy. MMM d., dddd")), s.from.toString(QStringLiteral("H:mm")),
                                             s.to.toString(QStringLiteral("H:mm")));
}

void SettingsDialog::addTimePage(QVBoxLayout *root)
{
    Database *db = main_->database();
    auto cap = [&](const QString &t) {
        auto *c = new QLabel(t);
        c->setObjectName("caption");
        root->addWidget(c);
    };
    auto small = [](const QString &t) {
        auto *l = new QLabel(t);
        l->setObjectName("small");
        l->setWordWrap(true);
        return l;
    };

    cap(TR("AZ ÁLLOMÁS IDEJE"));
    auto *g = new QGridLayout;
    g->setHorizontalSpacing(12);
    g->setVerticalSpacing(6);
    g->setColumnStretch(1, 1);
    auto *zone = new QComboBox;
    zone->setObjectName("stationZone");
    zone->setEditable(true);
    zone->setInsertPolicy(QComboBox::NoInsert);
    zone->setMinimumWidth(330);
    zone->setMaxVisibleItems(18);
    zone->addItem(TR("A gép időzónája (%1)").arg(QString::fromLatin1(QTimeZone::systemTimeZoneId())), QByteArray());
    QList<QPair<QString, QByteArray>> list;
    for (const QByteArray &id : QTimeZone::availableTimeZoneIds()) {
        static const QList<QByteArray> regions{"Africa/", "America/", "Antarctica/", "Arctic/", "Asia/", "Atlantic/", "Australia/", "Europe/", "Indian/", "Pacific/"};
        if (id != "UTC" && std::none_of(regions.cbegin(), regions.cend(), [&](const QByteArray &r) { return id.startsWith(r); })) continue;
        list.push_back({id == "UTC" ? QStringLiteral("UTC") : QStringLiteral("%1 (%2)").arg(timetext::zoneCity(id), QString::fromLatin1(id)), id});
    }
    std::sort(list.begin(), list.end(), [](const auto &a, const auto &b) { return a.first.localeAwareCompare(b.first) < 0; });
    for (const auto &[text, id] : std::as_const(list)) zone->addItem(text, id);
    zone->completer()->setCompletionMode(QCompleter::PopupCompletion);
    zone->completer()->setFilterMode(Qt::MatchContains);
    zone->completer()->setCaseSensitivity(Qt::CaseInsensitive);
    zone->setToolTip(TR("Írd be a város vagy a zóna nevének egy részét, például: Budapest"));
    auto *own = new QPushButton(TR("A gép időzónája"));
    auto *zr = new QHBoxLayout;
    zr->addWidget(zone);
    zr->addWidget(own);
    zr->addStretch(1);
    g->addWidget(new QLabel(TR("Időzóna")), 0, 0);
    g->addLayout(zr, 0, 1);
    auto *stationNow = new QLabel;
    stationNow->setObjectName("stationNow");
    auto *pcNow = new QLabel;
    g->addWidget(small(TR("Most az állomáson")), 1, 0);
    g->addWidget(stationNow, 1, 1);
    g->addWidget(small(TR("Ezen a gépen")), 2, 0);
    g->addWidget(pcNow, 2, 1);
    root->addLayout(g);
    root->addWidget(small(TR("A műsor, a playlistek, az Időzítések, a reklámok, a napló és a riportok ezt az időt követik, akkor is, ha a gép máshol van vagy más "
                             "időzónára van állítva. Az adatbázisban van: minden gépen ugyanaz.")));
    auto *showOwn = new QCheckBox(TR("Az óra alatt a gép saját ideje is látszik, ha eltér"));
    showOwn->setChecked(QSettings().value(QStringLiteral("clock/ownTime"), true).toBool());
    connect(showOwn, &QCheckBox::toggled, this, [this](bool on) {
        QSettings().setValue(QStringLiteral("clock/ownTime"), on);
        main_->updateClock();
    });
    root->addWidget(showOwn);

    root->addSpacing(8);
    cap(TR("ÓRAÁTÁLLÍTÁS"));
    auto *box = new QFrame;
    box->setObjectName("panel");
    auto *bl = new QVBoxLayout(box);
    bl->setContentsMargins(12, 9, 12, 9);
    bl->setSpacing(2);
    auto *nextL = new QLabel;
    nextL->setObjectName("nextShift");
    nextL->setWordWrap(true);
    auto *afterL = small(QString());
    bl->addWidget(nextL);
    bl->addWidget(afterL);
    root->addWidget(box);

    const eter::ShiftRules r = eter::ShiftRules::fromString(db->setting(QStringLiteral("dst_rules"), QString()));
    auto *cols = new QHBoxLayout;
    cols->setSpacing(24);
    auto column = [&](const QString &title) {
        auto *v = new QVBoxLayout;
        v->setSpacing(6);
        auto *t = new QLabel(title);
        QFont f = t->font();
        f.setWeight(QFont::DemiBold);
        t->setFont(f);
        v->addWidget(t);
        cols->addLayout(v, 1);
        return v;
    };
    auto *fall = column(TR("Ősszel, az ismétlődő órában"));
    auto *fg = new QButtonGroup(this);
    auto *ownList = new QRadioButton(TR("Külön playlist készül az óra sémájából"));
    auto *musicOnly = new QRadioButton(TR("Csak zene: a séma zenei elemei, hírek és reklám nélkül"));
    fg->addButton(ownList);
    fg->addButton(musicOnly);
    (r.fallOwn ? ownList : musicOnly)->setChecked(true);
    auto *fallEvents = new QCheckBox(TR("Az Időzítések ismét lefutnak"));
    fallEvents->setChecked(r.fallEvents);
    auto *fallAds = new QCheckBox(TR("A reklámok ismét elhangzanak"));
    fallAds->setChecked(r.fallAds);
    for (QWidget *w : {static_cast<QWidget *>(ownList), static_cast<QWidget *>(musicOnly), static_cast<QWidget *>(fallEvents), static_cast<QWidget *>(fallAds)}) fall->addWidget(w);
    fall->addStretch(1);
    auto *spring = column(TR("Tavasszal, ami a kimaradó órába esne"));
    auto *sg = new QButtonGroup(this);
    auto *run = new QRadioButton(TR("Az Időzítések az átállítás pillanatában indulnak, sorban"));
    auto *skip = new QRadioButton(TR("Az Időzítések kimaradnak"));
    sg->addButton(run);
    sg->addButton(skip);
    (r.springEvents ? run : skip)->setChecked(true);
    auto *springAds = new QCheckBox(TR("A reklámok a szomszédos órákba kerülnek"));
    springAds->setChecked(r.springAds);
    for (QWidget *w : {static_cast<QWidget *>(run), static_cast<QWidget *>(skip), static_cast<QWidget *>(springAds)}) spring->addWidget(w);
    spring->addStretch(1);
    root->addLayout(cols);
    auto *warn = new QCheckBox(TR("Jelzés az állapotsorban az óraátállítás előtt"));
    warn->setChecked(r.warnDays > 0);
    auto *days = new QSpinBox;
    days->setRange(1, 30);
    days->setSuffix(TR(" nap"));
    days->setValue(r.warnDays > 0 ? r.warnDays : 3);
    days->setEnabled(warn->isChecked());
    auto *wr = new QHBoxLayout;
    wr->addWidget(warn);
    wr->addWidget(days);
    wr->addStretch(1);
    root->addLayout(wr);
    root->addWidget(small(TR("A már elkészült órákat a módosítás nem írja át: azokhoz generáld újra az érintett órákat.")));

    auto refresh = [=] {
        const QDateTime now = eter::now(), pc = QDateTime::fromMSecsSinceEpoch(now.toMSecsSinceEpoch());
        const eter::Shift next = eter::nextShift(now);
        const QString season = !next.at.isValid() ? QString() : eter::summerTime(now) ? TR(", nyári idő") : TR(", téli idő");
        stationNow->setText(QStringLiteral("<b>%1</b> &nbsp;%2%3").arg(now.toString(QStringLiteral("HH:mm:ss")) + eter::foldMark(now), timetext::utc(now.offsetFromUtc()), season));
        pcNow->setText(QStringLiteral("%1  %2").arg(pc.toString(QStringLiteral("HH:mm:ss")), timetext::zoneCity(QTimeZone::systemTimeZoneId())));
        if (!next.at.isValid()) {
            nextL->setText(TR("Ebben az időzónában nincs óraátállítás."));
            afterL->hide();
            return;
        }
        nextL->setText(QStringLiteral("<b>%1</b>").arg(TR("Következő: %1").arg(timetext::shift(next))));
        const eter::Shift then = eter::nextShift(next.at);
        QString t = next.deltaS > 0 ? TR("%1 órás nap.").arg(23) : TR("%1 órás nap.").arg(25);
        if (std::abs(next.deltaS) != 3600) t.clear();
        if (then.at.isValid()) t += (t.isEmpty() ? QString() : QStringLiteral(" ")) + TR("Utána: %1.").arg(timetext::shift(then));
        afterL->setText(t);
        afterL->show();
    };
    auto show = [=] {
        const QSignalBlocker b(zone);
        zone->setCurrentIndex(std::max(0, zone->findData(eter::stationZone())));
        refresh();
    };
    auto save = [=, this] {
        eter::ShiftRules n;
        n.fallOwn = ownList->isChecked();
        n.fallEvents = fallEvents->isChecked();
        n.fallAds = fallAds->isChecked();
        n.springEvents = run->isChecked();
        n.springAds = springAds->isChecked();
        n.warnDays = warn->isChecked() ? days->value() : 0;
        fallAds->setEnabled(n.fallOwn);
        days->setEnabled(warn->isChecked());
        if (n == eter::shiftRules()) return;
        db->setSetting(QStringLiteral("dst_rules"), n.toString());
        db->applyStationTime();
        main_->updateClock();
    };
    fallAds->setEnabled(r.fallOwn);
    for (QAbstractButton *b : {static_cast<QAbstractButton *>(ownList), static_cast<QAbstractButton *>(musicOnly), static_cast<QAbstractButton *>(fallEvents),
                               static_cast<QAbstractButton *>(fallAds), static_cast<QAbstractButton *>(run), static_cast<QAbstractButton *>(skip),
                               static_cast<QAbstractButton *>(springAds), static_cast<QAbstractButton *>(warn)})
        connect(b, &QAbstractButton::toggled, this, save);
    connect(days, &QSpinBox::valueChanged, this, save);

    auto choose = [=, this](const QByteArray &id) {
        if (id == eter::stationZone()) return show();
        const QDateTime now = eter::now();
        const QTimeZone z = id.isEmpty() ? QTimeZone::systemTimeZone() : QTimeZone(id);
        const QDateTime then = QDateTime::fromMSecsSinceEpoch(now.toMSecsSinceEpoch(), z);
        // Csak akkor kérdez, ha az állomás órája tényleg elugrik.
        if (then.offsetFromUtc() != now.offsetFromUtc()
            && QMessageBox::question(this, TR("Időzóna"), TR("Az állomás órája %1-ról %2-ra vált. A már elkészült playlistek órái az új idő szerint értendők, ezért a lista eltolódhat. Folytatod?")
                                                              .arg(now.toString(QStringLiteral("HH:mm")), then.toString(QStringLiteral("HH:mm"))),
                                     QMessageBox::Yes | QMessageBox::No, QMessageBox::No)
                   != QMessageBox::Yes)
            return show();
        db->setSetting(QStringLiteral("station_tz"), QString::fromLatin1(id));
        db->applyStationTime();
        main_->stationTimeChanged();
        show();
    };
    connect(zone, &QComboBox::activated, this, [=](int i) { choose(zone->itemData(i).toByteArray()); });
    connect(zone->lineEdit(), &QLineEdit::editingFinished, this, [=] {
        // Félbehagyott vagy ismeretlen szöveg: vissza a beállítottra.
        const int i = zone->findText(zone->currentText().trimmed(), Qt::MatchFixedString);
        if (i < 0) show();
        else if (zone->itemData(i).toByteArray() != eter::stationZone()) choose(zone->itemData(i).toByteArray());
    });
    connect(own, &QPushButton::clicked, this, [=] { choose({}); });
    auto *t = new QTimer(this);
    connect(t, &QTimer::timeout, this, refresh);
    t->start(1000);
    show();
    root->addSpacing(14);
}
