#include "ui/LogImportDialog.h"

#include "audio/Decoder.h"
#include "core/StationTime.h"
#include "i18n.h"
#include "sched/ExternalPlaylist.h"
#include "ui/DayLogDialogs.h"
#include "ui/Library.h"
#include "ui/ProgramDialog.h"
#include "ui/SchedulerPage.h"
#include "ui/Theme.h"
#include "ui/Widgets.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QScrollBar>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace {
QLabel *caption(const QString &t)
{
    auto *l = new QLabel(t);
    l->setObjectName("caption");
    return l;
}
QLabel *small(const QString &t = {})
{
    auto *l = new QLabel(t);
    l->setObjectName("small");
    l->setWordWrap(true);
    return l;
}
QString fold(const QString &s)
{
    QString out;
    for (const QChar c : s.toLower().normalized(QString::NormalizationForm_D))
        if (c.isLetterOrNumber()) out += c;
    return out;
}
QString baseName(QString p)
{
    p.replace(QLatin1Char('\\'), QLatin1Char('/'));
    return p.mid(p.lastIndexOf(QLatin1Char('/')) + 1).toLower();
}
}

LogImportDialog::LogImportDialog(Database *db, ExternalPlaylists *ext, const QDate &date, QWidget *parent) : QDialog(parent), db_(db), ext_(ext)
{
    setObjectName("logImportDialog");
    auto *root = new QVBoxLayout(this);
    pages_ = new QStackedWidget;
    root->addWidget(pages_);
    buildFilePage();
    buildComparePage();
    date_->setDate(std::max(date, eter::now().date()));
    setWindowTitle(TR("Log beolvasása · 1. Fájl"));
    resize(1120, 700);
    fillFormats();
}

// ---------------------------------------------------------------- 1. fájl és oszlopok

void LogImportDialog::buildFilePage()
{
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(10);
    auto line = [&](const QString &label) {
        auto *h = new QHBoxLayout;
        h->setSpacing(8);
        auto *l = new QLabel(label);
        l->setMinimumWidth(100);
        h->addWidget(l);
        v->addLayout(h);
        return h;
    };
    auto *f = line(TR("Fájl"));
    path_ = new QLineEdit;
    path_->setReadOnly(true);
    path_->setAccessibleName(TR("Fájl"));
    f->addWidget(path_, 1);
    auto *browse = new QPushButton(TR("Tallózás…"));
    f->addWidget(browse);
    fileInfo_ = small();
    fileInfo_->setWordWrap(false);
    f->addWidget(fileInfo_);
    auto *d = line(TR("Nap"));
    date_ = new QDateEdit;
    date_->setCalendarPopup(true);
    date_->setDisplayFormat(TR("yyyy. MM. dd."));
    date_->setMinimumDate(eter::now().date());
    d->addWidget(date_);
    d->addSpacing(12);
    d->addWidget(new QLabel(TR("Órák")));
    from_ = new QSpinBox;
    from_->setRange(0, 23);
    from_->setSuffix(QStringLiteral(":00"));
    from_->setAccessibleName(TR("Első óra"));
    to_ = new QSpinBox;
    to_->setRange(1, 24);
    to_->setValue(24);
    to_->setSuffix(QStringLiteral(":00"));
    to_->setAccessibleName(TR("Eddig az óráig"));
    d->addWidget(from_);
    d->addWidget(new QLabel(QStringLiteral("–")));
    d->addWidget(to_);
    d->addWidget(small(TR("Csak ezek az órák változnak, és közülük is csak az, amelyikhez van sor a fájlban.")), 1);
    auto *m = line(TR("Formátum"));
    format_ = new QComboBox;
    format_->setMinimumWidth(280);
    format_->setAccessibleName(TR("Formátum"));
    m->addWidget(format_);
    auto *save = new QPushButton(TR("Mentés formátumként…"));
    m->addWidget(save);
    auto *del = new QPushButton(TR("Formátum törlése"));
    m->addWidget(del);
    m->addWidget(small(TR("CSV, TSV, JSON, bővített M3U, tagolt szöveg")), 1);
    v->addWidget(caption(TR("MELYIK OSZLOP MIT JELENT")));
    columns_ = new QTableWidget;
    columns_->setObjectName("importColumns");
    columns_->verticalHeader()->hide();
    columns_->setSelectionMode(QAbstractItemView::NoSelection);
    columns_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    v->addWidget(columns_, 1);
    v->addWidget(caption(TR("AZ ELEMEK KERESÉSE A HANGTÁRBAN")));
    auto *look = new QHBoxLayout;
    look->setSpacing(20);
    byFile_ = new QCheckBox(TR("Fájlnév vagy útvonal"));
    byTitle_ = new QCheckBox(TR("Előadó és cím"));
    addFiles_ = new QCheckBox(TR("A hiányzó, de elérhető fájlt vegye fel a hangtárba"));
    for (QCheckBox *c : {byFile_, byTitle_, addFiles_}) {
        c->setChecked(true);
        look->addWidget(c);
    }
    look->addStretch(1);
    v->addLayout(look);
    error_ = new QLabel;
    error_->setWordWrap(true);
    error_->setStyleSheet(QStringLiteral("color: %1;").arg(theme::red.name()));
    error_->hide();
    v->addWidget(error_);
    auto *b = new QHBoxLayout;
    auto *sample = new QPushButton(TR("A nap mentése CSV-be…"));
    sample->setToolTip(TR("A kiválasztott nap mostani playlistje fájlba: mintának egy másik programhoz, vagy szerkesztésre és visszaolvasásra"));
    b->addWidget(sample);
    b->addStretch(1);
    auto *cancel = new QPushButton(TR("Mégse"));
    next_ = new QPushButton(TR("Ellenőrzés és összevetés"));
    next_->setObjectName("importNext");
    next_->setProperty("accent", true);
    next_->setDefault(true);
    next_->setEnabled(false);
    b->addWidget(cancel);
    b->addWidget(next_);
    v->addLayout(b);
    pages_->addWidget(w);

    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString p = QFileDialog::getOpenFileName(this, TR("Log beolvasása"), QSettings().value(QStringLiteral("logImport/folder")).toString(),
                                                       TR("Log fájlok (*.csv *.tsv *.txt *.log *.json *.m3u *.m3u8);;Minden fájl (*)"));
        if (p.isEmpty()) return;
        QSettings().setValue(QStringLiteral("logImport/folder"), QFileInfo(p).absolutePath());
        loadFile(p);
    });
    connect(format_, &QComboBox::activated, this, [this] {
        QSettings().setValue(QStringLiteral("logImport/format"), format_->currentIndex() > 0 ? format_->currentText() : QString());
        rebuildColumns();
    });
    connect(save, &QPushButton::clicked, this, &LogImportDialog::saveFormat);
    connect(del, &QPushButton::clicked, this, [this] {
        if (format_->currentIndex() <= 0) return;
        const QString name = format_->currentText();
        if (QMessageBox::question(this, TR("Formátum törlése"), TR("Törlöd a(z) „%1” formátumot?").arg(name)) != QMessageBox::Yes) return;
        QJsonArray keep;
        for (const QJsonValue &x : QJsonDocument::fromJson(db_->setting("log_import_formats", "[]").toUtf8()).array())
            if (x.toObject().value("name").toString() != name) keep.push_back(x);
        db_->setSetting("log_import_formats", QString::fromUtf8(QJsonDocument(keep).toJson(QJsonDocument::Compact)));
        fillFormats();
        rebuildColumns();
    });
    connect(sample, &QPushButton::clicked, this, &LogImportDialog::saveSample);
    connect(next_, &QPushButton::clicked, this, [this] {
        if (!check()) return;
        pages_->setCurrentIndex(1);
        setWindowTitle(TR("Log beolvasása · 2. Összevetés"));
        install_->setFocus();
    });
}

void LogImportDialog::fillFormats(const QString &select)
{
    const QString want = select.isEmpty() ? QSettings().value(QStringLiteral("logImport/format")).toString() : select;
    format_->clear();
    format_->addItem(TR("Automatikus felismerés"));
    for (const QJsonValue &x : QJsonDocument::fromJson(db_->setting("log_import_formats", "[]").toUtf8()).array())
        format_->addItem(x.toObject().value("name").toString(), x.toObject());
    const int i = want.isEmpty() ? 0 : format_->findText(want);
    format_->setCurrentIndex(std::max(0, i));
}

bool LogImportDialog::loadFile(const QString &path)
{
    error_->hide();
    next_->setEnabled(false);
    table_ = {};
    chosen_.clear();
    path_->setText(path);
    auto fail = [this](const QString &t) {
        error_->setText(t);
        error_->show();
        fileInfo_->clear();
        rebuildColumns();
        return false;
    };
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return fail(TR("A fájl nem olvasható: %1").arg(f.errorString()));
    if (f.size() > 20 * 1024 * 1024) return fail(TR("A fájl túl nagy egy naphoz (legfeljebb 20 MB)."));
    QString err;
    table_ = logimp::parse(f.readAll(), path, &err);
    if (!err.isEmpty()) return fail(err);
    if (table_.rows.isEmpty()) return fail(TR("A fájlban nincs beolvasható sor."));
    fileInfo_->setText(TR("%1, %2, %3 sor").arg(table_.format.toUpper(), table_.encoding.isEmpty() ? QStringLiteral("UTF-8") : table_.encoding).arg(table_.rows.size()));
    // Ha a kezdések között dátum is van, az a nap jelölődik ki.
    rebuildColumns();
    QVector<int> map;
    for (QComboBox *c : std::as_const(fields_)) map << c->currentData().toInt();
    for (const logimp::Rec &r : logimp::records(table_, map))
        if (r.date.isValid()) {
            if (r.date >= eter::now().date()) date_->setDate(r.date);
            break;
        }
    next_->setEnabled(true);
    return true;
}

void LogImportDialog::rebuildColumns()
{
    fields_.clear();
    columns_->clear();
    const int cols = int(table_.header.size()), show = std::min<int>(12, int(table_.rows.size()));
    columns_->setColumnCount(cols);
    columns_->setRowCount(cols ? show + 1 : 0);
    columns_->setHorizontalHeaderLabels(table_.header);
    if (!cols) return;
    const QVector<int> map = format_->currentIndex() > 0 ? logimp::applyFormat(format_->currentData().toJsonObject(), table_) : logimp::autoMap(table_);
    for (int c = 0; c < cols; ++c) {
        auto *box = new QComboBox;
        for (int f = 0; f < logimp::FieldCount; ++f) box->addItem(logimp::fieldName(f), f);
        box->setCurrentIndex(map.value(c));
        box->setAccessibleName(table_.header.value(c));
        columns_->setCellWidget(0, c, box);
        fields_ << box;
        connect(box, &QComboBox::activated, this, [this, box] {
            // Egy jelentés csak egy oszlopé lehet.
            for (QComboBox *o : std::as_const(fields_))
                if (o != box && box->currentIndex() > 0 && o->currentIndex() == box->currentIndex()) o->setCurrentIndex(0);
        });
        for (int r = 0; r < show; ++r) {
            const QString t = table_.rows[r].value(c);
            auto *it = new QTableWidgetItem(t);
            it->setToolTip(t);
            columns_->setItem(r + 1, c, it);
        }
        columns_->resizeColumnToContents(c);
        columns_->setColumnWidth(c, std::clamp(columns_->columnWidth(c) + 16, 130, 260));
    }
    columns_->setRowHeight(0, 34);
}

void LogImportDialog::saveFormat()
{
    if (fields_.isEmpty()) return;
    bool ok = false;
    const QString name = QInputDialog::getText(this, TR("Mentés formátumként"), TR("A formátum neve"), QLineEdit::Normal,
                                               format_->currentIndex() > 0 ? format_->currentText() : QString(), &ok).trimmed();
    if (!ok || name.isEmpty()) return;
    QVector<int> map;
    for (QComboBox *c : std::as_const(fields_)) map << c->currentData().toInt();
    QJsonArray all;
    for (const QJsonValue &x : QJsonDocument::fromJson(db_->setting("log_import_formats", "[]").toUtf8()).array())
        if (x.toObject().value("name").toString() != name) all.push_back(x);
    all.push_back(logimp::formatOf(name, table_, map));
    db_->setSetting("log_import_formats", QString::fromUtf8(QJsonDocument(all).toJson(QJsonDocument::Compact)));
    QSettings().setValue(QStringLiteral("logImport/format"), name);
    fillFormats(name);
}

void LogImportDialog::saveSample()
{
    if (!current) return;
    const QDate day = date_->date();
    const QString p = QFileDialog::getSaveFileName(this, TR("A nap mentése CSV-be"),
                                                   QSettings().value(QStringLiteral("logImport/folder")).toString() + QStringLiteral("/log-%1.csv").arg(day.toString(Qt::ISODate)),
                                                   QStringLiteral("CSV (*.csv)"));
    if (p.isEmpty()) return;
    auto q = [](QString s) {
        s.replace(QLatin1Char('"'), QStringLiteral("\"\""));
        return s.contains(QLatin1Char(',')) || s.contains(QLatin1Char('"')) || s.contains(QLatin1Char('\n')) ? QLatin1Char('"') + s + QLatin1Char('"') : s;
    };
    QString out = QStringLiteral("Start,Fix,File,Artist,Title,Length,Transition,Never,Stretch,Lock,Note,Programme\r\n");
    auto row = [&](const QDateTime &t, const PlanRow &r, const QString &program) {
        const ClockTrans tr = ClockTrans::fromString(r.trans);
        QStringList c{t.toString(QStringLiteral("HH:mm:ss")), r.fixS < 0 ? QString() : tr.fixedMode.isEmpty() ? QStringLiteral("x") : tr.fixedMode, r.path, r.artist,
                      r.ad ? QStringLiteral("AD BREAK") : r.title, r.ad ? QString() : formatMs(r.airMs), tr.isAuto() ? QString() : tr.in + QLatin1Char(':') + tr.out,
                      tr.drop == 1 ? QStringLiteral("yes") : QString(), tr.noStretch ? QStringLiteral("no") : QString(),
                      r.lock == 2 ? QStringLiteral("order") : r.lock ? QStringLiteral("item") : QString(), r.note, program};
        for (QString &x : c) x = q(x);
        out += c.join(QLatin1Char(',')) + QStringLiteral("\r\n");
    };
    const DayPlan plan = current(day);
    for (auto it = plan.hours.cbegin(); it != plan.hours.cend(); ++it) {
        const QDateTime base = eter::slotStart(day, it.key());
        if (it->program.isEmpty()) {
            const QVector<PlanRow> rows = DayPlan::collapseAds(it->rows);
            const QVector<qint64> t = DayPlan::starts(rows);
            for (int i = 0; i < rows.size(); ++i)
                if (!rows[i].parked) row(base.addMSecs(std::min<qint64>(t[i], 3599000)), rows[i], {});
        }
        for (const PlanProgram &pr : plan.programs) {
            QDateTime t = eter::local(pr.start);
            if (eter::slotOf(t) != it.key()) continue;
            for (int id : pr.items) {
                const Item x = db_->item(id);
                PlanRow r;
                r.path = x.path;
                r.artist = x.artist;
                r.title = x.title;
                r.airMs = x.durationMs;
                row(t, r, pr.name);
                t = t.addMSecs(r.airMs);
            }
        }
    }
    QSaveFile f(p);
    const QByteArray data = "\xEF\xBB\xBF" + out.toUtf8();
    if (!f.open(QIODevice::WriteOnly) || f.write(data) != data.size() || !f.commit()) QMessageBox::warning(this, TR("A nap mentése CSV-be"), TR("A fájl nem írható: %1").arg(f.errorString()));
}

// ---------------------------------------------------------------- 2. összevetés

void LogImportDialog::buildComparePage()
{
    auto *w = new QWidget;
    auto *v = new QVBoxLayout(w);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(10);
    auto *top = new QHBoxLayout;
    counts_ = new QLabel;
    counts_->setObjectName("importCounts");
    counts_->setTextFormat(Qt::RichText);
    top->addWidget(counts_, 1);
    onlyDiff_ = new QCheckBox(TR("Csak az eltérések"));
    onlyDiff_->setChecked(true);
    top->addWidget(onlyDiff_);
    v->addLayout(top);
    auto *split = new QSplitter;
    split->setChildrenCollapsible(false);
    compare_ = new CompareTable(TR("Mostani"), TR("Új"), QStringLiteral("importCompare"));
    compare_->setObjectName("importCompare");
    split->addWidget(compare_);
    auto *side = new QWidget;
    auto *sv = new QVBoxLayout(side);
    sv->setContentsMargins(0, 0, 0, 0);
    warnTitle_ = caption({});
    sv->addWidget(warnTitle_);
    warnings_ = new QTreeWidget;
    warnings_->setObjectName("importWarnings");
    warnings_->setHeaderHidden(true);
    warnings_->setWordWrap(true);
    warnings_->setRootIsDecorated(true);
    sv->addWidget(warnings_, 1);
    choose_ = new QPushButton(TR("Elem kiválasztása a sorhoz…"));
    choose_->setToolTip(TR("A hangtárból választott elem kerül a fájl kijelölt sorának helyére"));
    choose_->setEnabled(false);
    sv->addWidget(choose_);
    split->addWidget(side);
    split->setStretchFactor(0, 2);
    split->setStretchFactor(1, 1);
    split->setSizes({710, 390});
    v->addWidget(split, 1);
    auto *b = new QHBoxLayout;
    sum_ = small(TR("A mostani nap mentésre kerül, és a Változatok ablakból visszaállítható."));
    b->addWidget(sum_, 1);
    auto *back = new QPushButton(TR("Vissza"));
    auto *cancel = new QPushButton(TR("Mégse"));
    install_ = new QPushButton;
    install_->setObjectName("importInstall");
    install_->setProperty("accent", true);
    b->addWidget(back);
    b->addWidget(cancel);
    b->addWidget(install_);
    v->addLayout(b);
    pages_->addWidget(w);
    connect(back, &QPushButton::clicked, this, [this] {
        pages_->setCurrentIndex(0);
        setWindowTitle(TR("Log beolvasása · 1. Fájl"));
    });
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(install_, &QPushButton::clicked, this, &LogImportDialog::doInstall);
    connect(onlyDiff_, &QCheckBox::toggled, this, &LogImportDialog::fillCompare);
    connect(choose_, &QPushButton::clicked, this, &LogImportDialog::chooseItem);
    connect(warnings_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *it) { choose_->setEnabled(it && it->data(0, Qt::UserRole).toInt() > 0); });
    connect(warnings_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *it) { if (it && it->data(0, Qt::UserRole).toInt() > 0) chooseItem(); });
}

void LogImportDialog::indexLibrary()
{
    items_.clear();
    pathIx_.clear();
    nameIx_.clear();
    titleIx_.clear();
    for (const Item &it : db_->items()) {
        items_.insert(it.id, it);
        pathIx_[QDir::cleanPath(it.path).toLower()] << it.id;
        nameIx_[baseName(it.path)] << it.id;
        titleIx_[fold(it.artist) + QLatin1Char('|') + fold(it.title)] << it.id;
    }
}

LogImportDialog::Found LogImportDialog::find(const logimp::Rec &r) const
{
    Found f;
    f.title = r.title.isEmpty() ? r.file : r.title;
    f.artist = r.artist;
    f.airMs = std::max<qint64>(0, r.lenMs);
    QVector<int> hits;
    QString local;
    if (const int id = chosen_.value(r.line)) {
        hits << id;
    } else {
        if (!r.file.isEmpty()) {
            local = ext_ ? ext_->mapPath(r.file) : r.file;
            if (QFileInfo(local).isRelative()) local = QFileInfo(path_->text()).absoluteDir().filePath(local);
            if (byFile_->isChecked()) {
                hits = pathIx_.value(QDir::cleanPath(local).toLower());
                if (hits.isEmpty()) hits = pathIx_.value(QDir::cleanPath(r.file).toLower());
                if (hits.isEmpty()) hits = nameIx_.value(baseName(r.file));
            }
        }
        if (hits.isEmpty() && byTitle_->isChecked() && !r.title.isEmpty()) {
            hits = titleIx_.value(fold(r.artist) + QLatin1Char('|') + fold(r.title));
            if (hits.isEmpty() && r.artist.isEmpty() && r.title.contains(QStringLiteral(" - ")))       // „Előadó - Cím” egy oszlopban
                hits = titleIx_.value(fold(r.title.section(QStringLiteral(" - "), 0, 0)) + QLatin1Char('|') + fold(r.title.section(QStringLiteral(" - "), 1)));
        }
    }
    if (!hits.isEmpty()) {
        // Több találatnál az engedélyezett az első.
        int id = hits.first();
        for (int h : std::as_const(hits))
            if (items_.value(h).enabled) {
                id = h;
                break;
            }
        const Item it = items_.value(id);
        f.itemId = id;
        f.title = it.title;
        f.artist = it.artist;
        f.airMs = it.airMs();
        f.several = int(hits.size()) > 1 ? int(hits.size()) : 0;
        if (!it.enabled) f.problem = TR("letiltott");
        else if (!it.validOn(Item::dayKey(date_->date()))) f.problem = TR("lejárt vagy még nem érvényes");
        else if (!it.path.contains(QLatin1String("://")) && !QFileInfo::exists(it.path)) f.problem = TR("a fájl nem érhető el");
        return f;
    }
    if (addFiles_->isChecked() && !local.isEmpty() && QFileInfo(local).isFile()) {
        eter::Decoder dec;
        std::string err;
        if (dec.open(local.toStdString(), &err)) {
            f.newFile = local;
            f.airMs = dec.durationFrames() * 1000 / eter::kRate;
        } else {
            f.problem = QString::fromStdString(err);
        }
    }
    return f;
}

bool LogImportDialog::check()
{
    QVector<int> map;
    for (QComboBox *c : std::as_const(fields_)) map << c->currentData().toInt();
    auto fail = [this](const QString &t) {
        error_->setText(t);
        error_->show();
        return false;
    };
    error_->hide();
    if (!map.contains(logimp::File) && !map.contains(logimp::Title)) return fail(TR("Add meg, melyik oszlop a fájl vagy a cím."));
    if (from_->value() >= to_->value()) return fail(TR("Az első óra legyen az utolsó előtt."));
    const QDate day = date_->date();
    QApplication::setOverrideCursor(Qt::WaitCursor);
    recs_ = logimp::records(table_, map);
    indexLibrary();
    found_.clear();
    for (const logimp::Rec &r : std::as_const(recs_))
        if (!r.ad) found_.insert(r.line, find(r));
    now_ = current ? current(day) : DayPlan();
    want_.clear();
    ready_ = false;
    fillCompare();
    QApplication::restoreOverrideCursor();
    if (plan_.hours.isEmpty()) return fail(TR("A fájl egyetlen sora sem esik a kiválasztott nap hátralévő óráira."));
    return true;
}

// A terv: a fájl sorai az órákban; utána a táblázat és a figyelmeztetések.
void LogImportDialog::fillCompare()
{
    const QDate day = date_->date();
    const bool fresh = !ready_;
    ready_ = true;
    const int base = day.toString("yyyyMMdd").toInt() * 100;
    const QDateTime now = eter::now();
    const int nowKey = eter::keyOf(now);
    QVector<int> valid;
    for (int s = 0; s < eter::daySlots(day); ++s)
        if (eter::slotExists(day, s)) valid << s;
    // Falióra → óraszám; ősszel az ismétlődő óra második alkalma az, amelyik a sorrend szerint a második.
    auto slotFor = [&](int secs, int last, int lastSecs) {
        int first = -1;
        for (int s : std::as_const(valid)) {
            if (eter::slotHour(day, s) != secs / 3600) continue;
            if (first < 0) first = s;
            if (s < last) continue;
            if (s == last && secs < lastSecs && s + 1 < eter::daySlots(day) && eter::slotExists(day, s + 1) && eter::slotHour(day, s + 1) == secs / 3600) continue;
            return s;
        }
        return first;
    };
    plan_ = {};
    plan_.date = day;
    rowsIn_.clear();
    left_ = 0;
    struct Placed { const logimp::Rec *r; int slot; qint64 atMs; };          // atMs: az óra elejétől
    QVector<Placed> placed;
    int last = -1, lastSecs = -1, outside = 0, past = 0, other = 0;
    qint64 cursor = -1;                                                    // az előző sor vége (az óra elejétől)
    int cursorSlot = -1;
    for (int i = 0; i < recs_.size(); ++i) {
        const logimp::Rec &r = recs_[i];
        if (r.date.isValid() && r.date != day) {
            ++other;
            continue;
        }
        int slot;
        qint64 at;
        const int secs = r.startS >= 0 ? r.startS : r.fixS;
        if (secs >= 0) {
            if (last >= 0 && !r.date.isValid() && secs < lastSecs - 12 * 3600) break;       // éjfél után: már a következő nap
            slot = slotFor(secs, std::max(last, 0), lastSecs);
            if (slot < 0) {                                                 // tavasszal kimaradó óra
                ++outside;
                continue;
            }
            last = slot;
            lastSecs = secs;
            at = (secs % 3600) * 1000LL;
        } else {
            slot = cursorSlot < 0 ? slotFor(from_->value() * 3600, 0, -1) : cursorSlot;
            at = std::max<qint64>(0, cursor);
            while (at >= 3600000) {                                         // az előzőek hossza szerint már a következő órában kezdődik
                int limit = eter::daySlots(day);
                for (int k = i + 1; k < recs_.size(); ++k)
                    if (recs_[k].startS >= 0) {
                        limit = slotFor(recs_[k].startS, slot, -1);
                        break;
                    }
                int next = slot + 1;
                while (next < eter::daySlots(day) && !eter::slotExists(day, next)) ++next;
                if (next > limit) break;
                if (next >= eter::daySlots(day)) {
                    next = -1;
                    slot = -1;
                    break;
                }
                slot = next;
                at -= 3600000;
            }
            if (slot < 0) break;
        }
        cursorSlot = slot;
        cursor = at + (r.ad ? 0 : found_.value(r.line).airMs);
        const int hour = eter::slotHour(day, slot);
        if (hour < from_->value() || hour >= to_->value()) {
            ++outside;
            continue;
        }
        if (base + slot < nowKey || (base + slot == nowKey && eter::slotStart(day, slot).addMSecs(at) <= now)) {
            ++past;
            continue;
        }
        placed.push_back({&r, slot, at});
    }
    struct Warn { QString text; int line; };
    QVector<Warn> missing, bad, several, clash, dense, length, notes;
    auto label = [](const logimp::Rec &r) { return r.artist.isEmpty() ? (r.title.isEmpty() ? r.file : r.title) : r.artist + QStringLiteral(" – ") + r.title; };
    QString program;
    QSet<int> programHours, plainHours;
    int programFiles = 0;
    for (const Placed &p : std::as_const(placed)) {
        const logimp::Rec &r = *p.r;
        PlanRow x;
        x.line = r.line;
        x.scheduled = true;
        if (r.ad) {
            x.ad = true;
            x.group = -r.line;
            plan_.hours[p.slot].rows.push_back(x);
            plainHours.insert(p.slot);
            program.clear();
            continue;
        }
        const Found f = found_.value(r.line);
        if (f.missing()) {
            missing << Warn{TR("%1. sor: %2").arg(r.line).arg(label(r)) + (f.problem.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(f.problem)), r.line};
            ++left_;
            continue;
        }
        if (!f.problem.isEmpty()) bad << Warn{TR("%1. sor: %2 (%3)").arg(r.line).arg(f.title, f.problem), r.line};
        if (f.several) several << Warn{TR("%1. sor: %2 (%3 elem)").arg(r.line).arg(f.title).arg(f.several), r.line};
        ++rowsIn_[p.slot];
        if (!r.program.isEmpty()) {
            if (r.program != program || plan_.programs.isEmpty()) {
                PlanProgram pr;
                pr.name = r.program;
                pr.start = eter::slotStart(day, p.slot).addMSecs(p.atMs).toSecsSinceEpoch();
                pr.settings = GuardSettings().toJson();
                plan_.programs.push_back(pr);
                program = r.program;
            }
            plan_.programs.last().items << (f.itemId ? f.itemId : -r.line);      // az új fájl a telepítéskor kap azonosítót
            programFiles += f.itemId ? 0 : 1;
            plan_.hours[p.slot].program = r.program;
            programHours.insert(p.slot);
            continue;
        }
        program.clear();
        x.itemId = f.itemId;
        x.path = f.itemId ? items_.value(f.itemId).path : f.newFile;
        x.title = f.title;
        x.artist = f.artist;
        x.airMs = f.airMs;
        if (r.fix) x.fixS = r.fixS >= 0 ? r.fixS % 3600 : int(p.atMs / 1000);
        if (r.fix && r.fixS < 0 && r.startS < 0) x.fixS = -1;
        ClockTrans tr;
        tr.in = r.in;
        tr.out = r.out;
        tr.fixedMode = x.fixS >= 0 ? r.fixMode : QString();
        tr.drop = r.never ? 1 : 0;
        tr.noStretch = r.noStretch;
        x.trans = tr.toString();
        x.lock = r.lock;
        x.note = r.note;
        plan_.hours[p.slot].rows.push_back(x);
        plainHours.insert(p.slot);
    }
    // Csak védett műsor van benne: az óra mostani tartalma marad, a műsor azt teszi félre.
    for (int s : std::as_const(programHours))
        if (!plainHours.contains(s)) plan_.hours[s].rows = now_.hours.value(s).rows;
    if (fresh)
        for (auto it = plan_.hours.cbegin(); it != plan_.hours.cend(); ++it)
            if (!now_.hours.value(it.key()).held()) want_.insert(it.key());

    // ---- figyelmeztetések
    if (outside) notes << Warn{TR("%1 sor a kiválasztott órákon kívül esik, kimarad.").arg(outside), 0};
    if (past) notes << Warn{TR("%1 sor időpontja már elmúlt, kimarad.").arg(past), 0};
    if (other) notes << Warn{TR("%1 sor másik napra szól, kimarad.").arg(other), 0};
    {
        const qint64 gap = db_->setting("title_separation_min", "240").toLongLong() * 60;
        QHash<int, QDateTime> lastAt;
        for (int s : std::as_const(valid)) {
            const bool isNew = plan_.hours.contains(s) && want_.contains(s) && plainHours.contains(s);
            const QVector<PlanRow> rows = isNew ? plan_.hours.value(s).rows : now_.hours.value(s).rows;
            const QVector<qint64> t = DayPlan::starts(rows);
            for (int i = 0; i < rows.size(); ++i) {
                if (!rows[i].itemId || rows[i].ad || items_.value(rows[i].itemId).kind != QLatin1String("music")) continue;
                const QDateTime at = eter::slotStart(day, s).addMSecs(t[i]), prev = lastAt.value(rows[i].itemId);
                if (isNew && prev.isValid() && prev.secsTo(at) < gap)
                    dense << Warn{TR("%1: %2 és %3, a szabály %4").arg(rows[i].title, prev.toString(QStringLiteral("HH:mm")), at.toString(QStringLiteral("HH:mm")),
                                                                      gap % 3600 ? TR("%1 perc").arg(gap / 60) : TR("%1 óra").arg(gap / 3600)), rows[i].line};
                lastAt.insert(rows[i].itemId, at);
            }
            if (!isNew || base + s == nowKey || programHours.contains(s)) continue;
            // Telt óra: az utolsó elem vége az óra végéhez képest (a reklámblokkok a mostani hosszukkal).
            qint64 ms = plan_.hours.value(s).ms();
            for (const PlanRow &r : now_.hours.value(s).rows)
                if (r.ad) ms += r.airMs;
            const qint64 diff = ms - 3600000;
            if (std::llabs(diff) >= 60000)
                length << Warn{(diff < 0 ? TR("%1: %2 hiányzik; a kitöltés pótolhatja") : TR("%1: %2 a többlet")).arg(eter::slotName(day, s), formatMs(std::llabs(diff))), 0};
        }
        for (const TimedEvent &e : db_->timedEvents()) {
            if (!e.enabled || (e.date.isValid() ? e.date != day : !(e.weekdays & (1 << (day.dayOfWeek() - 1))))) continue;
            const QDateTime at = eter::at(day, QTime(0, 0).addSecs(e.timeS));
            const int s = eter::slotOf(at);
            if (!plan_.hours.contains(s) || !want_.contains(s)) continue;
            const QString name = QStringLiteral("%1 %2").arg(at.toString(QStringLiteral("HH:mm")), e.label);
            for (const PlanRow &r : plan_.hours.value(s).rows)
                if (r.fixS >= 0 && plainHours.contains(s) && std::llabs(eter::slotStart(day, s).addSecs(r.fixS).secsTo(at)) < 60)
                    clash << Warn{TR("%1: ugyanekkor fix pont is van (%2).").arg(name, r.title), 0};
            for (const PlanProgram &p : std::as_const(plan_.programs)) {
                qint64 len = 0;
                for (int id : p.items) len += id > 0 ? items_.value(id).durationMs : found_.value(-id).airMs;
                if (at.toSecsSinceEpoch() >= p.start && at.toSecsSinceEpoch() < p.start + len / 1000) clash << Warn{TR("%1: a(z) „%2” védett műsorba esik, kimarad.").arg(name, p.name), 0};
            }
        }
    }
    const int keepLine = warnings_->currentItem() ? warnings_->currentItem()->data(0, Qt::UserRole).toInt() : 0;
    warnings_->clear();
    int total = 0;
    auto group = [&](const QString &title, const QVector<Warn> &list, const QColor &c) {
        if (list.isEmpty()) return;
        total += int(list.size());
        auto *g = new QTreeWidgetItem(warnings_, {title.arg(list.size())});
        g->setForeground(0, c);
        QFont f = g->font(0);
        f.setBold(true);
        g->setFont(0, f);
        for (int i = 0; i < list.size() && i < 300; ++i) {
            auto *x = new QTreeWidgetItem(g, {list[i].text});
            x->setToolTip(0, list[i].text);
            x->setData(0, Qt::UserRole, list[i].line);
            if (keepLine && list[i].line == keepLine) warnings_->setCurrentItem(x);
        }
        g->setExpanded(true);
    };
    group(TR("Nincs meg a hangtárban, kimarad (%1)"), missing, theme::red);
    group(TR("Bekerül, de nem fog szólni (%1)"), bad, theme::red);
    group(TR("Több elem is illik rá (%1)"), several, theme::amberSoft);
    group(TR("Ütköző időzítés (%1)"), clash, theme::amberSoft);
    group(TR("Sűrű ismétlés (%1)"), dense, theme::amberSoft);
    group(TR("Időeltérés (%1)"), length, theme::amberSoft);
    group(TR("Kimaradó sorok (%1)"), notes, theme::amberSoft);
    warnTitle_->setText(total ? TR("AMIRE FIGYELNI KELL (%1)").arg(total) : TR("MINDEN RENDBEN"));

    // ---- összevetés
    const int scroll = compare_->verticalScrollBar()->value();
    compare_->setUpdatesEnabled(false);
    compare_->clearAll();
    for (auto it = plan_.hours.cbegin(); it != plan_.hours.cend(); ++it) {
        const int s = it.key();
        const PlanHour cur = now_.hours.value(s);
        const bool isNow = base + s == nowKey;
        QStringList info{TR("mostani %1, új %2").arg(formatMs(cur.ms()), formatMs(it->ms()))};
        if (isNow) info = QStringList{TR("Most szól: a szóló és a betöltött elem marad, az utánuk lévők cserélődnek.")};
        if (cur.locked) info = QStringList{TR("Zárolt óra: nem változik.")};
        else if (cur.held()) info = QStringList{TR("%1 zárolt elem van benne: nem változik.").arg(cur.lockedRows())};
        if (!cur.program.isEmpty()) info << TR("a(z) „%1” védett műsor kikerül").arg(cur.program);
        QCheckBox *c = compare_->addHour(eter::slotName(day, s), info.join(QStringLiteral(" · ")), cur.held() ? TR("Mégis cserélődjön") : TR("Ez az óra cserélődik"),
                                         want_.contains(s), cur.held());
        connect(c, &QCheckBox::toggled, this, [this, s](bool on) {
            if (on) want_.insert(s);
            else want_.remove(s);
            if (plan_.hours.value(s).rows.isEmpty() || now_.hours.value(s).held()) QTimer::singleShot(0, this, &LogImportDialog::fillCompare);     // a zárolt óra sorai csak ekkor látszanak
            updateCounts();
        });
        if (cur.held() && !want_.contains(s)) {
            compare_->addNote(TR("%1 sor lenne hozzá a fájlban.").arg(rowsIn_.value(s)));
            continue;
        }
        for (const PlanProgram &p : std::as_const(plan_.programs))
            if (eter::slotOf(eter::local(p.start)) == s)
                compare_->addNote(TR("Védett műsor: %1, %2 elem, kezdés %3").arg(p.name).arg(p.items.size()).arg(eter::local(p.start).toString(QStringLiteral("HH:mm:ss"))));
        if (plainHours.contains(s) && !compare_->addRows(day, s, cur.rows, it->rows, onlyDiff_->isChecked())) compare_->addNote(TR("Nincs eltérés."));
    }
    compare_->setUpdatesEnabled(true);
    compare_->verticalScrollBar()->setValue(scroll);
    updateCounts();
}

void LogImportDialog::updateCounts()
{
    int n[4] = {}, rows = 0;
    for (int s : std::as_const(want_)) {
        if (!plan_.hours.contains(s)) continue;
        for (const PlanDiff &d : DayPlan::diff(DayPlan::collapseAds(now_.hours.value(s).rows), DayPlan::collapseAds(plan_.hours.value(s).rows))) ++n[d.kind];
        rows += rowsIn_.value(s);
    }
    const auto col = [](const QString &t, const QColor &c) { return QStringLiteral("<span style=\"color:%1\">%2</span>").arg(theme::c(c).name(), t); };
    counts_->setText((QStringList{QStringLiteral("<b>%1</b>").arg(QLocale().toString(plan_.date, QStringLiteral("MMMM d."))), col(TR("Új: %1").arg(n[PlanDiff::Added]), theme::green),
                                  col(TR("Cserélt: %1").arg(n[PlanDiff::Changed]), theme::amberSoft), TR("Változatlan: %1").arg(n[PlanDiff::Same]),
                                  TR("Kikerül: %1").arg(n[PlanDiff::Removed]), col(TR("Hiányzó sor: %1").arg(left_), theme::red)})
                         .join(QStringLiteral("&nbsp;&nbsp;&nbsp;&nbsp;")));
    install_->setText(TR("Telepítés (%1 sor)").arg(rows));
    install_->setEnabled(rows > 0);
}

void LogImportDialog::chooseItem()
{
    const QTreeWidgetItem *it = warnings_->currentItem();
    const int line = it ? it->data(0, Qt::UserRole).toInt() : 0;
    if (line <= 0) return;
    ItemPickerDialog pick(db_, this, QStringLiteral("picker_category_import"));
    pick.setWindowTitle(TR("Elem a sorhoz: %1").arg(it->text(0)));
    int id = 0;
    connect(&pick, &ItemPickerDialog::picked, &pick, [&](int item) { id = item; });
    pick.exec();
    if (!id) return;
    if (!items_.contains(id)) items_.insert(id, db_->item(id));
    chosen_.insert(line, id);
    for (const logimp::Rec &r : std::as_const(recs_))
        if (r.line == line) found_.insert(line, find(r));
    const QSet<int> had = QSet<int>(plan_.hours.keyBegin(), plan_.hours.keyEnd());
    fillCompare();
    bool more = false;
    for (int s : plan_.hours.keys())                          // a választással bekerült új óra is cserélődik
        if (!had.contains(s) && !now_.hours.value(s).held()) want_.insert(s), more = true;
    if (more) fillCompare();
}

void LogImportDialog::doInstall()
{
    // Az összevetés óta a nap változhatott (az ütemező, másik gép, vagy eltelt az idő).
    if (current && current(plan_.date).toData() != now_.toData()) {
        now_ = current(plan_.date);
        fillCompare();
        sum_->setText(TR("A nap közben megváltozott, az összevetés frissült. Nézd át, és nyomd meg újra a Telepítést."));
        sum_->setStyleSheet(QStringLiteral("color: %1;").arg(theme::amberSoft.name()));
        return;
    }
    QApplication::setOverrideCursor(Qt::WaitCursor);
    DayPlan plan = plan_;
    QHash<int, int> made;                                     // sor → a most felvett elem
    auto add = [&](int line) {
        if (made.contains(line)) return made.value(line);
        const Found f = found_.value(line);
        QString cat;
        for (const logimp::Rec &r : std::as_const(recs_))
            if (r.line == line) cat = r.category;
        const int id = f.newFile.isEmpty() || !ext_ ? 0 : ext_->addFile(f.newFile, f.artist, f.title, cat);
        made.insert(line, id);
        return id;
    };
    for (auto it = plan.hours.begin(); it != plan.hours.end(); ++it)
        if (want_.contains(it.key()))
            for (PlanRow &r : it->rows)
                if (!r.itemId && !r.ad) r.itemId = add(r.line);
    for (PlanProgram &p : plan.programs) {
        if (!want_.contains(eter::slotOf(eter::local(p.start)))) continue;
        for (int &id : p.items)
            if (id < 0) id = add(-id);
    }
    if (!made.isEmpty()) db_->notifyItemsChanged();
    result_ = install ? install(plan, want_, QFileInfo(path_->text()).fileName()) : QString();
    QApplication::restoreOverrideCursor();
    accept();
}
