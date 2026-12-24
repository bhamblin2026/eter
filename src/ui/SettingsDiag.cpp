// Beállítások → Diagnosztika, és a Hibajelentés készítése ablak (core/Diag).
#include "core/StationTime.h"
#include "ui/SettingsDialog.h"

#include "core/Diag.h"
#include "core/ErrorLog.h"
#include "i18n.h"
#include "ui/MainWindow.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QStandardPaths>
#include <QUrl>
#include <QVBoxLayout>

#include <functional>
#include <memory>

namespace {

QLabel *caption(const QString &t)
{
    auto *c = new QLabel(t);
    c->setObjectName("caption");
    return c;
}

QLabel *small(const QString &t)
{
    auto *l = new QLabel(t);
    l->setObjectName("small");
    l->setWordWrap(true);
    return l;
}

QString sizeText(qint64 b)
{
    if (b < 1024) return QStringLiteral("%1 B").arg(b);
    if (b < 1024 * 1024) return QStringLiteral("%1 kB").arg(qMax<qint64>(1, b / 1024));
    return QStringLiteral("%1 MB").arg(QLocale().toString(double(b) / 1048576.0, 'f', 1));
}

} // namespace

void SettingsDialog::addDiagPage(QVBoxLayout *root)
{
    auto cfg = std::make_shared<diag::Config>(diag::Config::load());
    auto save = [cfg] {
        cfg->save();
        diag::reload();
    };
    root->addWidget(caption(TR("DIAGNOSZTIKA")));
    root->addWidget(small(TR("A hibanapló (napi szövegfájl a „logs” mappában) mellé méréseket ír: mi lassú, mi akad, mennyi memóriát "
                             "használ a program. Alap szinten csak a küszöb fölötti események kerülnek be, és a program futását "
                             "nem lassítja észrevehetően. Részletes szinten percenként a mérések is (hibakereséshez, néhány napig).")));
    {
        auto *row = new QHBoxLayout;
        row->addWidget(new QLabel(TR("Részletesség:")));
        auto *level = new QComboBox;
        level->setObjectName("diagLevel");
        level->addItem(TR("Alap"), false);
        level->addItem(TR("Részletes"), true);
        level->setCurrentIndex(cfg->detailed ? 1 : 0);
        connect(level, &QComboBox::activated, this, [cfg, save, level] {
            cfg->detailed = level->currentData().toBool();
            save();
        });
        row->addWidget(level);
        row->addStretch(1);
        root->addLayout(row);
    }

    // Egy kategória: kapcsoló, leírás, küszöbök.
    auto *grid = new QGridLayout;
    grid->setColumnStretch(0, 1);
    grid->setColumnStretch(1, 1);
    grid->setHorizontalSpacing(14);
    grid->setVerticalSpacing(12);
    int cell = 0;
    auto spin = [this, cfg, save](int *field, int min, int max, int step, const QString &suffix, double scale = 1.0) {
        auto *s = new QSpinBox;
        s->setRange(int(min / scale), int(max / scale));
        s->setSingleStep(step);
        s->setSuffix(suffix);
        s->setValue(int(*field / scale));
        connect(s, &QSpinBox::valueChanged, this, [field, save, scale](int v) {
            *field = int(v * scale);
            save();
        });
        return s;
    };
    auto category = [&](const QString &title, bool *on, const QString &text, const QList<QPair<QString, QWidget *>> &fields) {
        auto *box = new QFrame;
        box->setObjectName("diagBox");
        box->setFrameShape(QFrame::StyledPanel);
        auto *v = new QVBoxLayout(box);
        v->setContentsMargins(12, 10, 12, 10);
        v->setSpacing(6);
        auto *check = new QCheckBox(title);
        check->setChecked(*on);
        QFont f = check->font();
        f.setBold(true);
        check->setFont(f);
        connect(check, &QCheckBox::toggled, this, [on, save](bool b) {
            *on = b;
            save();
        });
        v->addWidget(check);
        v->addWidget(small(text));
        for (const auto &[label, w] : fields) {
            auto *r = new QHBoxLayout;
            auto *lab = new QLabel(label);
            lab->setWordWrap(true);         // hosszabb fordításnál tördelődik (a lap nem szélesedik ki)
            r->addWidget(lab, 1);
            r->addWidget(w);
            v->addLayout(r);
            connect(check, &QCheckBox::toggled, w, &QWidget::setEnabled);
            w->setEnabled(*on);
        }
        v->addStretch(1);
        grid->addWidget(box, cell / 2, cell % 2);
        ++cell;
    };
    category(TR("Felület"), &cfg->ui,
             TR("Őrszem a fő szálon: ha a felület nem válaszol, rögzíti, meddig és min állt (hívási lánc). Hosszú fagyásnál "
                "azonnal bejegyzés, Windowson memóriakép (.dmp) is. A Qt figyelmeztetései (rajzolás, ablakok) eddig is bekerültek."),
             {{TR("Bejegyzés, ha tovább áll, mint"), spin(&cfg->uiWarnMs, 300, 60000, 1, TR(" ms"))},
              {TR("Memóriakép és azonnali bejegyzés"), spin(&cfg->uiDumpMs, 2000, 600000, 1, TR(" mp"), 1000)}});
    category(TR("SQL adatbázis"), &cfg->sql,
             TR("Lassú lekérdezések (idő, az utasítás eleje), zárolásra várás, holtpont, kapcsolat-kiesés lekérdezés közben. "
                "Az SQL-hibák eddig is bekerültek."),
             {{TR("Lassú, ha tovább tart, mint"), spin(&cfg->sqlSlowMs, 20, 60000, 50, TR(" ms"))},
              {TR("A fő szálon (a felület addig áll)"), spin(&cfg->sqlSlowMainMs, 10, 60000, 10, TR(" ms"))}});
    category(TR("Lejátszás"), &cfg->playback,
             TR("A hangkimenet akadása (nem volt elég hangadat, késő kimeneti ciklus), az eszköz leállása, átirányítása; "
                "automata módban a késve induló elem és a fix ponttól nagyon eltérő indulás."),
             {{TR("Késve induló elem, ha több, mint"), spin(&cfg->lateStartMs, 200, 600000, 100, TR(" ms"))},
              {TR("Fix pont eltérése, ha több, mint"), spin(&cfg->fixDevMs, 1000, 3600000, 1, TR(" mp"), 1000)}});
    category(TR("Memória és erőforrás"), &cfg->memory,
             TR("Percenként: memória, szálak, nyitott fájlok, processzor (részletes szinten a naplóba is). Figyelmeztet, ha "
                "sok a memória, ha órák óta folyamatosan nő, vagy ha kevés a szabad hely a lemezen."),
             {{TR("Figyelmeztetés, ha több, mint"), spin(&cfg->memWarnMB, 100, 1 << 20, 128, TR(" MB"))},
              {TR("…vagy óránként ennél többet nő"), spin(&cfg->memGrowMBh, 5, 100000, 10, TR(" MB"))}});
    category(TR("Hálózat"), &cfg->network,
             TR("A weboldal lassú válaszai. A hálózati hibák (weboldal, stream, távvezérlés, frissítés) eddig is bekerültek."),
             {{TR("Lassú válasz, ha több, mint"), spin(&cfg->netSlowMs, 200, 600000, 500, TR(" ms"))}});
    root->addLayout(grid);

    root->addWidget(caption(TR("MEGŐRZÉS")));
    {
        auto *row = new QHBoxLayout;
        row->addWidget(new QLabel(TR("A naplók megmaradnak")));
        row->addWidget(spin(&cfg->keepDays, 1, 3650, 1, TR(" napig")));
        row->addWidget(new QLabel(TR("legfeljebb")));
        row->addWidget(spin(&cfg->maxMB, 10, 100000, 50, TR(" MB")));
        row->addStretch(1);
        root->addLayout(row);
        root->addWidget(small(TR("együtt (a legrégebbi törlődik; a memóriaképekből az utolsó öt marad).")));
    }
    {
        auto *row = new QHBoxLayout;
        auto *open = new QPushButton(TR("Naplómappa megnyitása"));
        connect(open, &QPushButton::clicked, this, [] { QDesktopServices::openUrl(QUrl::fromLocalFile(elog::directory())); });
        auto *report = new QPushButton(TR("Hibajelentés készítése…"));
        report->setObjectName("primary");
        connect(report, &QPushButton::clicked, this, [this] { showDiagReport(this, main_); });
        row->addWidget(open);
        row->addWidget(report);
        row->addStretch(1);
        root->addLayout(row);
    }
    root->addStretch(1);
}

// Hibajelentés: .zip a naplókkal és a kért részekkel. Semmit nem küld el; a felhasználó csatolja (például GitHubon).
void showDiagReport(QWidget *parent, MainWindow *mw)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(TR("Hibajelentés készítése"));
    dlg.setMinimumWidth(680);
    auto *v = new QVBoxLayout(&dlg);
    v->addWidget(small(TR("Egy .zip fájl, amelyet a fejlesztőnek elküldhetsz (például GitHubon csatolva). A program semmit nem küld "
                          "el magától.")));
    auto *daysRow = new QHBoxLayout;
    daysRow->addWidget(new QLabel(TR("Időszak:")));
    auto *days = new QComboBox;
    for (int d : {1, 3, 7, 14, 30}) days->addItem(d == 1 ? TR("ma") : TR("az utolsó %1 nap").arg(d), d);
    days->setCurrentIndex(1);
    daysRow->addWidget(days);
    daysRow->addStretch(1);
    v->addLayout(daysRow);

    auto *logs = new QCheckBox;
    auto *summary = new QCheckBox;
    auto *settings = new QCheckBox;
    auto *crashes = new QCheckBox;
    auto *dumps = new QCheckBox;
    for (QCheckBox *c : {logs, summary, settings, crashes}) c->setChecked(true);
    for (QCheckBox *c : {logs, summary, settings, crashes, dumps}) v->addWidget(c);
    auto options = [=] {
        diag::ReportOptions o;
        o.days = days->currentData().toInt();
        o.logs = logs->isChecked();
        o.summary = summary->isChecked();
        o.settings = settings->isChecked();
        o.crashes = crashes->isChecked();
        o.dumps = dumps->isChecked();
        return o;
    };
    // A feliratokban a részek mérete.
    auto refresh = [=] {
        diag::ReportOptions all = options();
        all.logs = all.summary = all.settings = all.crashes = all.dumps = true;
        qint64 lb = 0, cb = 0, db = 0, sb = 0;
        int nd = 0;
        for (const diag::ReportPart &p : diag::reportParts(all)) {
            if (p.name.startsWith(QLatin1String("naplok/"))) lb += p.bytes;
            else if (p.name.startsWith(QLatin1String("osszeomlas/"))) cb += p.bytes;
            else if (p.name.startsWith(QLatin1String("memoriakepek/"))) {
                db += p.bytes;
                ++nd;
            } else if (p.name == QLatin1String("beallitasok.txt")) sb = p.bytes;
        }
        logs->setText(TR("Naplók az időszakból · %1").arg(sizeText(lb)));
        summary->setText(TR("Összegzés: verzió, rendszer, memória, kijelzők, hang, adatbázis"));
        settings->setText(TR("Beállítások jelszavak, kulcsok és címek nélkül · %1").arg(sizeText(sb)));
        crashes->setText(cb ? TR("Összeomlás-jegyzékek · %1").arg(sizeText(cb))
                            : TR("Összeomlás-jegyzékek (nincs; az összeomlások hívási lánca a naplókban van)"));
        dumps->setText(nd ? TR("Memóriaképek (.dmp) · %1 db, %2 – ebből látszik legpontosabban egy fagyás oka, de nagy").arg(nd).arg(sizeText(db))
                          : TR("Memóriaképek (.dmp) · nincs az időszakban"));
        dumps->setEnabled(nd > 0);
    };
    refresh();
    QObject::connect(days, &QComboBox::activated, &dlg, refresh);
    auto *privacy = small(TR("Adatvédelem: a naplóban szerepelhetnek számcímek, fájlnevek és gépnevek. Jelszó, kulcs, a szerver és a "
                             "weboldal címe nem kerül bele. A „Tartalom” gomb mentés előtt megmutatja a csomag fájljait."));
    privacy->setObjectName("note");
    v->addWidget(privacy);
    auto *buttons = new QDialogButtonBox;
    QPushButton *content = buttons->addButton(TR("Tartalom"), QDialogButtonBox::HelpRole);
    QPushButton *saveBtn = buttons->addButton(TR("Mentés .zip-be…"), QDialogButtonBox::AcceptRole);
    buttons->addButton(TR("Mégse"), QDialogButtonBox::RejectRole);
    saveBtn->setDefault(true);
    v->addWidget(buttons);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    QObject::connect(content, &QPushButton::clicked, &dlg, [&dlg, options] {
        QStringList lines;
        for (const diag::ReportPart &p : diag::reportParts(options())) lines << QStringLiteral("%1  (%2)").arg(p.name, sizeText(p.bytes));
        QMessageBox box(&dlg);
        box.setWindowTitle(TR("A hibajelentés tartalma"));
        box.setText(TR("%1 fájl kerül a csomagba.").arg(lines.size()));
        box.setDetailedText(lines.join(QLatin1Char('\n')));
        box.exec();
    });
    QObject::connect(saveBtn, &QPushButton::clicked, &dlg, [&dlg, options, mw] {
        QString dir = QStandardPaths::writableLocation(QStandardPaths::DesktopLocation);
        if (dir.isEmpty()) dir = QDir::homePath();
        const QString name = QStringLiteral("eter-hibajelentes-%1.zip").arg(eter::wallNow().toString(QStringLiteral("yyyyMMdd-HHmm")));
        const QString path = QFileDialog::getSaveFileName(&dlg, TR("Hibajelentés mentése"), QDir(dir).filePath(name), TR("ZIP fájl (*.zip)"));
        if (path.isEmpty()) return;
        diag::ReportOptions o = options();
        if (mw) o.extraSummary = mw->diagSummary();
        QString err;
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const bool ok = diag::writeReport(path, o, &err);
        QApplication::restoreOverrideCursor();
        if (!ok) {
            QMessageBox::warning(&dlg, TR("Hibajelentés"), TR("A hibajelentés nem készült el: %1").arg(err));
            return;
        }
        QMessageBox box(&dlg);
        box.setWindowTitle(TR("Hibajelentés"));
        box.setText(TR("A hibajelentés elkészült (%1):\n%2").arg(sizeText(QFileInfo(path).size()), QDir::toNativeSeparators(path)));
        QPushButton *openDir = box.addButton(TR("Mappa megnyitása"), QMessageBox::ActionRole);
        box.addButton(QMessageBox::Ok);
        box.exec();
        if (box.clickedButton() == openDir) QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
        dlg.accept();
    });
    dlg.exec();
}
