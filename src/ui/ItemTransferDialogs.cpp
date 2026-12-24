#include "core/StationTime.h"
#include "ItemTransferDialogs.h"
#include "Library.h"
#include "RecorderDialog.h"
#include "Theme.h"
#include "core/ErrorLog.h"
#include "i18n.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QSettings>
#include <QSpinBox>
#include <QVBoxLayout>

using itempack::Worker;

namespace {
QString sizeText(qint64 bytes)
{
    const QLocale l = i18n::locale();
    return bytes >= 1000000000 ? l.toString(double(bytes) / 1e9, 'f', 1) + QStringLiteral(" GB") : l.toString(double(bytes) / 1e6, 'f', 1) + QStringLiteral(" MB");
}
QLabel *note(const QString &t)
{
    auto *l = new QLabel(t);
    l->setObjectName("small");
    l->setWordWrap(true);
    l->setTextFormat(Qt::PlainText);
    return l;
}
QProgressBar *progressBar()
{
    auto *b = new QProgressBar;
    b->setTextVisible(false);
    b->setFixedHeight(8);
    b->setRange(0, 1000);
    return b;
}
// A küldhető és menthető elemek: stream és vonalbemenet nem; hang nélküli csak a csomagba.
QVector<Worker::Entry> entriesOf(Database *db, const QVector<int> &ids, bool withEmpty, QStringList *left)
{
    QVector<Worker::Entry> out;
    for (int id : ids) {
        const Item it = db->item(id);
        if (!it.id) continue;
        if (it.noAudio() && withEmpty) out << Worker::Entry{QString(), itempack::describe(db, it)};
        else if (it.hasAudioFile() && QFileInfo::exists(it.path)) out << Worker::Entry{it.path, itempack::describe(db, it)};
        else *left << it.title;
    }
    return out;
}
QString firstFew(const QStringList &l)
{
    return l.size() <= 4 ? l.join(QStringLiteral(", ")) : l.mid(0, 4).join(QStringLiteral(", ")) + TR(" és még %1").arg(l.size() - 4);
}
// Mi legyen azzal, ami már megvan: a küldésnél és a beolvasásnál ugyanaz.
void conflictChoice(QVBoxLayout *v, QRadioButton *how[3], QWidget *owner, const QString &title)
{
    v->addWidget(new QLabel(title));
    auto *g = new QButtonGroup(owner);
    const QString texts[] = {TR("új változatként kerül be (szám nélkül külön elemként)"), TR("a hangja cserélődik, az adatai maradnak"), TR("kimarad")};
    const int last = QSettings().value(QStringLiteral("transfer/conflict"), 0).toInt();
    for (int i = 0; i < 3; ++i) {
        how[i] = new QRadioButton(texts[i]);
        how[i]->setChecked(i == std::clamp(last, 0, 2));
        g->addButton(how[i], i);
        v->addWidget(how[i]);
    }
}
int chosen(QRadioButton *const how[3]) { return how[1]->isChecked() ? 1 : how[2]->isChecked() ? 2 : 0; }
QString summary(const int n[5])
{
    QStringList p;
    if (n[itempack::Added]) p << TR("%1 új").arg(n[itempack::Added]);
    if (n[itempack::Versioned]) p << TR("%1 új változat").arg(n[itempack::Versioned]);
    if (n[itempack::Replaced]) p << TR("%1 hangcsere").arg(n[itempack::Replaced]);
    if (n[itempack::Skipped]) p << TR("%1 kimaradt (már megvan)").arg(n[itempack::Skipped]);
    if (n[itempack::Failed]) p << TR("%1 nem sikerült").arg(n[itempack::Failed]);
    return p.join(QStringLiteral(", "));
}
}

// ------------------------------------------------------------- törlés

EraseRule EraseRule::load(Database *db)
{
    EraseRule r;
    r.on = db->setting(QStringLiteral("erase_expired"), QStringLiteral("0")) == QLatin1String("1");
    r.trash = db->setting(QStringLiteral("erase_expired_files"), QStringLiteral("0")) == QLatin1String("1");
    r.days = std::clamp(db->setting(QStringLiteral("erase_expired_days"), QStringLiteral("30")).toInt(), 1, 3650);
    return r;
}

void EraseRule::save(Database *db, const EraseRule &r)
{
    db->setSetting(QStringLiteral("erase_expired_days"), QString::number(r.days));
    db->setSetting(QStringLiteral("erase_expired_files"), r.trash ? QStringLiteral("1") : QStringLiteral("0"));
    db->setSetting(QStringLiteral("erase_expired"), r.on ? QStringLiteral("1") : QStringLiteral("0"));
}

QVector<int> libtrash::expired(Database *db, int days)
{
    QVector<int> out;
    const int limit = Item::dayKey(eter::now().date().addDays(-days));
    for (const Item &it : db->items())
        if (it.validUntil > 0 && it.validUntil < limit) out << it.id;
    return out;
}

libtrash::Result libtrash::run(Database *db, const QVector<int> &ids, bool trash)
{
    Result r;
    const QHash<int, QString> blocked = db->eraseBlockers(ids);
    QStringList files;
    db->beginBatch();
    for (int id : ids) {
        const Item it = db->item(id);
        if (!it.id) continue;
        if (blocked.contains(id) || !db->deleteItem(id)) {
            ++r.kept;
            continue;
        }
        ++r.removed;
        if (trash && it.hasAudioFile()) files << it.path;
        elog::info(QStringLiteral("Hangtár"), QStringLiteral("Törölve: %1 „%2” (%3)").arg(it.number(), it.title, it.path));
    }
    db->endBatch();
    // A fájl csak azután, hogy az elem már nincs a hangtárban; a Kukából visszahozható.
    for (const QString &f : files) {
        if (!QFileInfo::exists(f)) continue;
        if (QFile::moveToTrash(f)) ++r.trashed;
        else r.fileProblems << QFileInfo(f).fileName();
    }
    if (r.removed) {
        db->notifyItemsChanged();
        emit db->categoriesChanged();
    }
    return r;
}

EraseDialog::EraseDialog(Database *db, const QVector<int> &ids, QWidget *parent) : QDialog(parent), db_(db)
{
    setWindowTitle(ids.isEmpty() ? TR("Törlés") : TR("Törlés: %1 elem").arg(ids.size()));
    setMinimumWidth(480);
    auto *v = new QVBoxLayout(this);
    v->setSpacing(10);
    QSettings s;
    const QHash<int, QString> why = db->eraseBlockers(ids);
    QStringList names, blocked;
    for (int id : ids) {
        const Item it = db->item(id);
        const QString name = it.number().isEmpty() ? it.title : it.number() + QLatin1Char(' ') + it.title;
        if (why.contains(id)) blocked << TR("„%1” – %2").arg(name, why.value(id));
        else {
            allowed_ << id;
            names << name;
        }
    }
    if (!ids.isEmpty()) {
        if (!names.isEmpty()) {
            auto *what = new QLabel(firstFew(names));
            what->setTextFormat(Qt::PlainText);
            what->setWordWrap(true);
            v->addWidget(what);
            auto *only = new QRadioButton(TR("Csak a hangtárból; a hangfájl megmarad"));
            both_ = new QRadioButton(TR("A hangtárból és a lemezről is (a fájl a Kukába kerül)"));
            only->setChecked(true);                          // mindig a biztonságosabb az alap
            v->addWidget(only);
            v->addWidget(both_);
            v->addWidget(note(TR("Az elem beállításai (jelölők, dátumok, saját mixek) is törlődnek.")));
        }
        if (!blocked.isEmpty()) {
            QStringList show = blocked.mid(0, 6);
            if (blocked.size() > 6) show << TR("…és még %1").arg(blocked.size() - 6);
            blocked_ = new QLabel(TR("%1 elem nem törölhető:").arg(blocked.size()) + QLatin1Char('\n') + show.join(QLatin1Char('\n')));
            blocked_->setTextFormat(Qt::PlainText);
            blocked_->setWordWrap(true);
            blocked_->setStyleSheet(QStringLiteral("color: %1;").arg(theme::amber.name()));
            v->addWidget(blocked_);
        }
        auto *line = new QFrame;
        line->setFrameShape(QFrame::HLine);
        v->addWidget(line);
    }
    // A lejárt elemek szabálya: azonnal érvényes.
    const EraseRule rule = EraseRule::load(db);
    auto *row = new QHBoxLayout;
    auto *on = new QCheckBox(TR("A lejárt elemek törlése magától, ennyi nappal a lejárat után:"));
    on->setChecked(rule.on);
    auto *days = new QSpinBox;
    days->setRange(1, 3650);
    days->setValue(rule.days);
    days->setAccessibleName(TR("Nap a lejárat után"));
    row->addWidget(on);
    row->addWidget(days);
    row->addStretch(1);
    v->addLayout(row);
    auto *files = new QCheckBox(TR("a hangfájlok is a Kukába kerülnek"));
    files->setChecked(rule.trash);
    auto *fr = new QHBoxLayout;
    fr->addSpacing(24);
    fr->addWidget(files);
    v->addLayout(fr);
    auto *state = note(QString());
    v->addWidget(state);
    auto refresh = [this, on, days, files, state] {
        days->setEnabled(on->isChecked());
        files->setEnabled(on->isChecked());
        const QVector<int> now = libtrash::expired(db_, days->value());
        const int n = int(now.size()) - int(db_->eraseBlockers(now).size());
        state->setText(on->isChecked() ? TR("Naponta egyszer fut. Most %1 elemet törölne; ami a playlistben vagy kampányban van, az marad.").arg(n)
                                       : TR("Kikapcsolva: a lejárt elemek a hangtárban maradnak. (Most %1 elem lenne törölhető.)").arg(n));
    };
    auto store = [this, on, days, files, refresh] {
        EraseRule r;
        r.on = on->isChecked();
        r.days = days->value();
        r.trash = files->isChecked();
        EraseRule::save(db_, r);
        refresh();
    };
    refresh();
    connect(on, &QCheckBox::toggled, this, store);
    connect(files, &QCheckBox::toggled, this, store);
    connect(days, &QSpinBox::valueChanged, this, store);

    auto *b = new QHBoxLayout;
    b->addStretch(1);
    auto *cancel = new QPushButton(allowed_.isEmpty() ? TR("Bezárás") : TR("Mégse"));
    b->addWidget(cancel);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    if (!allowed_.isEmpty()) {
        auto *ok = new QPushButton(TR("%1 elem törlése").arg(allowed_.size()));
        ok->setProperty("danger", true);
        ok->setAutoDefault(false);
        b->addWidget(ok);
        connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    }
    cancel->setDefault(true);
    v->addLayout(b);
}

bool EraseDialog::trash() const { return both_ && both_->isChecked(); }
QString EraseDialog::blockedTextForTest() const { return blocked_ ? blocked_->text() : QString(); }

// ------------------------------------------------------------- csomag mentése

PackageSaveDialog::PackageSaveDialog(Database *db, const QVector<int> &ids, QWidget *parent) : QDialog(parent), worker_(new Worker(this))
{
    setWindowTitle(TR("Mentés csomagba: %1 elem").arg(ids.size()));
    setMinimumWidth(520);
    setAttribute(Qt::WA_DeleteOnClose);
    QStringList left;
    entries_ = entriesOf(db, ids, true, &left);
    qint64 all = 0;
    for (const auto &e : entries_) all += e.path.isEmpty() ? 0 : QFileInfo(e.path).size();
    auto *v = new QVBoxLayout(this);
    v->setSpacing(10);
    v->addWidget(note(TR("A hangfájlok és minden adatuk (jelölők, dátumok, ügyfél) egy csomagba kerülnek. Bármelyik Éter visszaolvassa: Produkció → Importálás → Éter-csomag.")));
    if (!left.isEmpty()) {
        auto *l = note(TR("Kimarad (stream, vonalbemenet vagy hiányzó fájl): %1").arg(firstFew(left)));
        l->setStyleSheet(QStringLiteral("color: %1;").arg(theme::amber.name()));
        v->addWidget(l);
    }
    auto *form = new QFormLayout;
    auto *row = new QHBoxLayout;
    folder_ = new QLineEdit(QSettings().value(QStringLiteral("transfer/folder"), QDir::toNativeSeparators(QDir::homePath())).toString());
    auto *browse = new QPushButton(TR("Tallózás…"));
    browse->setAutoDefault(false);
    row->addWidget(folder_, 1);
    row->addWidget(browse);
    form->addRow(TR("Mappa"), row);
    name_ = new QLineEdit(TR("Éter-csomag") + eter::today().toString(QStringLiteral(" yyyy-MM-dd")));
    form->addRow(TR("Név"), name_);
    v->addLayout(form);
    bar_ = progressBar();
    bar_->hide();
    v->addWidget(bar_);
    status_ = note(TR("%1 elem, %2").arg(entries_.size()).arg(sizeText(all)));
    v->addWidget(status_);
    auto *b = new QHBoxLayout;
    b->addStretch(1);
    cancel_ = new QPushButton(TR("Mégse"));
    ok_ = new QPushButton(TR("Mentés"));
    ok_->setProperty("accent", true);
    ok_->setEnabled(!entries_.isEmpty());
    b->addWidget(cancel_);
    b->addWidget(ok_);
    v->addLayout(b);
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString d = QFileDialog::getExistingDirectory(this, TR("Mappa"), folder_->text());
        if (!d.isEmpty()) folder_->setText(QDir::toNativeSeparators(d));
    });
    connect(cancel_, &QPushButton::clicked, this, &PackageSaveDialog::reject);
    connect(ok_, &QPushButton::clicked, this, &PackageSaveDialog::start);
    connect(worker_, &Worker::progress, this, [this](int done, int total, const QString &name, qint64 b, qint64 all) {
        bar_->setValue(all > 0 ? int(b * 1000 / all) : 0);
        status_->setText(TR("%1 / %2: %3 · %4 / %5").arg(done + 1).arg(total).arg(name, sizeText(b), sizeText(all)));
    });
    connect(worker_, &Worker::written, this, [this](const QStringList &files, const QStringList &problems) {
        QString t = files.isEmpty() ? TR("Egy elem sem került a csomagba.") : TR("A csomag elkészült: %1").arg(QDir::toNativeSeparators(files.join(QStringLiteral(", "))));
        if (!problems.isEmpty()) t += QLatin1Char('\n') + problems.join(QLatin1Char('\n'));
        bar_->setValue(1000);
        status_->setText(t);
        cancel_->setText(TR("Bezárás"));
        elog::info(QStringLiteral("Produkció"), t);
        emit message(t);
    });
    connect(worker_, &Worker::failed, this, [this](const QString &why) {
        bar_->hide();
        ok_->setEnabled(true);
        status_->setText(why.isEmpty() ? TR("Megszakítva.") : why);
    });
}

void PackageSaveDialog::start()
{
    const QString dir = QDir::fromNativeSeparators(folder_->text().trimmed());
    const QString name = itempack::safeFileName(name_->text().trimmed());
    if (dir.isEmpty() || !QDir().mkpath(dir)) {
        status_->setText(TR("A mappa nem hozható létre: %1").arg(folder_->text()));
        return;
    }
    if (name.isEmpty()) return;
    const QString file = QDir(dir).filePath(name.endsWith(QLatin1String(".eter.zip"), Qt::CaseInsensitive) ? name : name + QStringLiteral(".eter.zip"));
    if (QFileInfo::exists(file) && QMessageBox::question(this, TR("Mentés csomagba"), TR("Ilyen nevű csomag már van ebben a mappában. Felülírod?")) != QMessageBox::Yes) return;
    QSettings().setValue(QStringLiteral("transfer/folder"), folder_->text().trimmed());
    ok_->setEnabled(false);
    bar_->show();
    worker_->write(file, entries_, QStringLiteral(ETER_VERSION));
}

void PackageSaveDialog::startForTest(const QString &folder, const QString &name)
{
    folder_->setText(folder);
    name_->setText(name);
    start();
}

void PackageSaveDialog::reject()
{
    if (worker_->running()) {
        worker_->cancel();
        return;                                         // a megszakítás után marad nyitva, hogy lássa, mi történt
    }
    QDialog::reject();
}

// ------------------------------------------------------------- csomag beolvasása

PackageReadDialog::PackageReadDialog(Database *db, const QString &file, QWidget *parent) : QDialog(parent), db_(db), file_(file), worker_(new Worker(this))
{
    setWindowTitle(TR("Éter-csomag beolvasása"));
    setMinimumWidth(540);
    setAttribute(Qt::WA_DeleteOnClose);
    const QJsonObject index = Worker::readIndex(file, &error_);
    const QJsonArray items = index.value("items").toArray();
    if (items.isEmpty()) {
        if (error_.isEmpty()) error_ = TR("A csomag üres.");
        return;
    }
    valid_ = true;
    int have = 0;
    QStringList names;
    for (const QJsonValue &i : items) {
        if (itempack::findSame(db, i.toObject())) ++have;
        names << i.toObject().value("title").toString();
    }
    auto *v = new QVBoxLayout(this);
    v->setSpacing(10);
    auto *what = new QLabel(TR("%1 elem: %2").arg(items.size()).arg(firstFew(names)));
    what->setTextFormat(Qt::PlainText);
    what->setWordWrap(true);
    v->addWidget(what);
    auto *form = new QFormLayout;
    auto *row = new QHBoxLayout;
    folder_ = new QLineEdit(QSettings().value(QStringLiteral("transfer/audioFolder"), QDir::toNativeSeparators(RecorderDialog::defaultFolder())).toString());
    auto *browse = new QPushButton(TR("Tallózás…"));
    browse->setAutoDefault(false);
    row->addWidget(folder_, 1);
    row->addWidget(browse);
    form->addRow(TR("A hangfájlok ide"), row);
    category_ = new QComboBox;
    category_->addItem(TR("ugyanaz a név szerint (ha nincs, elkészül)"), 0);
    for (const Category &c : db->itemCategories()) category_->addItem(swatchIcon(QColor(c.color)), c.label(), c.id);
    form->addRow(TR("Kategória"), category_);
    v->addLayout(form);
    if (db->isServer()) v->addWidget(note(TR("Több gépnél olyan mappát válassz, amelyet minden gép elér.")));
    conflictChoice(v, how_, this, have ? TR("Ami már megvan a hangtárban (most %1 elem):").arg(have) : TR("Ami már megvan a hangtárban (most egy sem):"));
    bar_ = progressBar();
    bar_->hide();
    v->addWidget(bar_);
    status_ = note(TR("Készült: %1 · Éter %2").arg(index.value("created").toString().replace(QLatin1Char('T'), QLatin1Char(' ')).left(16), index.value("app").toString()));
    v->addWidget(status_);
    auto *b = new QHBoxLayout;
    b->addStretch(1);
    cancel_ = new QPushButton(TR("Mégse"));
    ok_ = new QPushButton(TR("Beolvasás"));
    ok_->setProperty("accent", true);
    b->addWidget(cancel_);
    b->addWidget(ok_);
    v->addLayout(b);
    connect(browse, &QPushButton::clicked, this, [this] {
        const QString d = QFileDialog::getExistingDirectory(this, TR("Mappa"), folder_->text());
        if (!d.isEmpty()) folder_->setText(QDir::toNativeSeparators(d));
    });
    connect(cancel_, &QPushButton::clicked, this, &PackageReadDialog::reject);
    connect(ok_, &QPushButton::clicked, this, &PackageReadDialog::start);
    connect(worker_, &Worker::progress, this, [this](int done, int total, const QString &name, qint64 b, qint64 all) {
        bar_->setValue(all > 0 ? int(b * 1000 / all) : 0);
        status_->setText(TR("%1 / %2: %3 · %4 / %5").arg(done + 1).arg(total).arg(name, sizeText(b), sizeText(all)));
    });
    connect(worker_, &Worker::extracted, this, [this](const QVector<Worker::Entry> &entries, const QStringList &bad) {
        QStringList problems = bad;
        int n[5] = {};
        n[itempack::Failed] = int(bad.size());
        QVector<int> ids;
        {
            Database::Batch batch(db_);
            for (const Worker::Entry &e : entries) {
                int id = 0;
                QString err;
                const auto r = itempack::receive(db_, e.data, e.path, category_->currentData().toInt(), itempack::Conflict(chosen(how_)), &id, &err);
                ++n[r];
                if ((r == itempack::Failed || r == itempack::Skipped) && !e.path.isEmpty()) QFile::remove(e.path);
                if (r == itempack::Failed) problems << e.data.value("title").toString() + QStringLiteral(": ") + err;
                else if (r != itempack::Skipped) ids << id;
            }
        }
        db_->notifyItemsChanged();
        emit db_->categoriesChanged();
        QString t = TR("A csomag beolvasva: %1.").arg(summary(n));
        if (!problems.isEmpty()) t += QLatin1Char('\n') + problems.join(QLatin1Char('\n'));
        bar_->setValue(1000);
        status_->setText(t);
        cancel_->setText(TR("Bezárás"));
        elog::info(QStringLiteral("Produkció"), t);
        emit message(t);
        emit imported(ids);
    });
    connect(worker_, &Worker::failed, this, [this](const QString &why) {
        bar_->hide();
        ok_->setEnabled(true);
        status_->setText(why.isEmpty() ? TR("Megszakítva.") : why);
    });
}

void PackageReadDialog::start()
{
    const QString dir = QDir::fromNativeSeparators(folder_->text().trimmed());
    if (dir.isEmpty()) return;
    QSettings().setValue(QStringLiteral("transfer/audioFolder"), folder_->text().trimmed());
    QSettings().setValue(QStringLiteral("transfer/conflict"), chosen(how_));
    ok_->setEnabled(false);
    bar_->show();
    worker_->extract(file_, dir);
}

void PackageReadDialog::startForTest(const QString &folder, int conflict)
{
    folder_->setText(folder);
    how_[conflict]->setChecked(true);
    start();
}

void PackageReadDialog::reject()
{
    if (worker_->running()) {
        worker_->cancel();
        return;
    }
    QDialog::reject();
}

// ------------------------------------------------------------- küldés

SendDialog::SendDialog(Database *db, const QVector<int> &ids, QWidget *parent) : QDialog(parent), sender_(new ItemSender(this)), targets_(ItemSender::loadTargets())
{
    setWindowTitle(TR("Küldés másik Éternek: %1 elem").arg(ids.size()));
    setMinimumWidth(560);
    setAttribute(Qt::WA_DeleteOnClose);
    QStringList left;
    entries_ = entriesOf(db, ids, false, &left);
    qint64 all = 0;
    for (const auto &e : entries_) all += QFileInfo(e.path).size();
    auto *v = new QVBoxLayout(this);
    v->setSpacing(10);
    if (!left.isEmpty()) {
        auto *l = note(TR("Kimarad (stream, vonalbemenet, nincs hangja vagy hiányzó fájl): %1").arg(firstFew(left)));
        l->setStyleSheet(QStringLiteral("color: %1;").arg(theme::amber.name()));
        v->addWidget(l);
    }
    auto *form = new QFormLayout;
    auto *row = new QHBoxLayout;
    where_ = new QComboBox;
    edit_ = new QPushButton(TR("Szerkesztés…"));
    remove_ = new QPushButton(TR("Törlés"));
    auto *add = new QPushButton(TR("Új cél…"));
    for (QPushButton *b : {edit_, remove_, add}) b->setAutoDefault(false);
    row->addWidget(where_, 1);
    row->addWidget(add);
    row->addWidget(edit_);
    row->addWidget(remove_);
    form->addRow(TR("Hová"), row);
    link_ = note(QString());
    form->addRow(QString(), link_);
    category_ = new QComboBox;
    category_->addItem(TR("ugyanaz a név szerint (ha nincs, elkészül)"), 0);
    form->addRow(TR("Kategória ott"), category_);
    v->addLayout(form);
    conflictChoice(v, how_, this, TR("Ha már van ott ilyen elem:"));
    auto *pr = new QHBoxLayout;
    status_ = note(QString());
    amount_ = new QLabel(TR("%1 elem, %2").arg(entries_.size()).arg(sizeText(all)));
    pr->addWidget(status_, 1);
    pr->addWidget(amount_, 0, Qt::AlignTop);
    v->addLayout(pr);
    bar_ = progressBar();
    v->addWidget(bar_);
    auto *b = new QHBoxLayout;
    b->addStretch(1);
    cancel_ = new QPushButton(TR("Mégse"));
    ok_ = new QPushButton(TR("Küldés"));
    ok_->setProperty("accent", true);
    b->addWidget(cancel_);
    b->addWidget(ok_);
    v->addLayout(b);

    connect(add, &QPushButton::clicked, this, [this] { editTarget(true); });
    connect(edit_, &QPushButton::clicked, this, [this] { editTarget(false); });
    connect(remove_, &QPushButton::clicked, this, [this] {
        const int i = where_->currentIndex();
        if (i < 0 || i >= targets_.size()) return;
        targets_.remove(i);
        ItemSender::saveTargets(targets_);
        fillTargets(std::max(0, i - 1));
    });
    connect(where_, &QComboBox::activated, this, [this] { connectNow(); });
    connect(cancel_, &QPushButton::clicked, this, &SendDialog::reject);
    connect(ok_, &QPushButton::clicked, this, &SendDialog::sendNow);
    connect(sender_, &ItemSender::connected, this, [this](const QVector<Category> &cats) {
        connecting_ = false;
        const int i = where_->currentIndex();
        if (i >= 0 && i < targets_.size()) {                              // a jelszóból képzett kulcs marad meg, a jelszó nem
            targets_[i].salt = sender_->salt();
            targets_[i].key = sender_->key();
            ItemSender::saveTargets(targets_);
            QSettings().setValue(QStringLiteral("transmit/last"), i);
        }
        while (category_->count() > 1) category_->removeItem(1);
        for (const Category &c : cats) category_->addItem(swatchIcon(QColor(c.color)), c.label(), c.id);
        link_->setText(TR("Kapcsolódva."));
        updateUi();
        if (autoStart_ >= 0) sendNow();
    });
    connect(sender_, &ItemSender::failed, this, [this](const QString &why) {
        connecting_ = false;
        link_->setText(why);
        updateUi();
    });
    connect(sender_, &ItemSender::progress, this, [this](int done, int total, const QString &title, qint64 bytes, qint64 allBytes) {
        bar_->setValue(allBytes > 0 ? int(bytes * 1000 / allBytes) : 0);
        amount_->setText(QStringLiteral("%1 / %2").arg(sizeText(bytes), sizeText(allBytes)));
        if (!title.isEmpty()) status_->setText(TR("%1 / %2 átküldve: %3").arg(done).arg(total).arg(title));
    });
    connect(sender_, &ItemSender::itemDone, this, [this](const QString &title, int outcome, const QString &err) {
        ++results_[std::clamp(outcome, 0, 4)];
        if (outcome == itempack::Failed) problems_ << title + QStringLiteral(": ") + err;
    });
    connect(sender_, &ItemSender::finished, this, [this] {
        done_ = true;
        QString t = TR("A küldés kész: %1.").arg(summary(results_));
        if (!problems_.isEmpty()) t += QLatin1Char('\n') + problems_.join(QLatin1Char('\n'));
        status_->setText(t);
        elog::info(QStringLiteral("Produkció"), t);
        updateUi();
        emit message(t);
    });
    fillTargets(QSettings().value(QStringLiteral("transmit/last"), 0).toInt());
}

void SendDialog::fillTargets(int select)
{
    where_->clear();
    for (const auto &t : targets_) where_->addItem(t.label());
    if (targets_.isEmpty()) {
        sender_->disconnectNow();
        link_->setText(TR("Add meg a másik gépet az „Új cél…” gombbal. Ott a távoli szerkesztés legyen bekapcsolva (Beállítások → Hálózat)."));
        updateUi();
        return;
    }
    where_->setCurrentIndex(std::clamp(select, 0, int(targets_.size()) - 1));
    connectNow();
}

void SendDialog::connectNow(const QString &password)
{
    const int i = where_->currentIndex();
    if (i < 0 || i >= targets_.size() || sender_->busy()) return;
    sender_->disconnectNow();
    if (password.isEmpty() && targets_[i].key.isEmpty()) {
        link_->setText(TR("Ehhez a géphez még nincs jelszó: Szerkesztés…"));
        updateUi();
        return;
    }
    connecting_ = true;
    link_->setText(TR("Kapcsolódás…"));
    updateUi();
    sender_->connectTo(targets_[i], password);
}

void SendDialog::editTarget(bool fresh)
{
    const int at = where_->currentIndex();
    ItemSender::Target t = !fresh && at >= 0 && at < targets_.size() ? targets_[at] : ItemSender::Target();
    QDialog d(this);
    d.setWindowTitle(fresh ? TR("Új cél") : TR("Cél szerkesztése"));
    auto *v = new QVBoxLayout(&d);
    auto *form = new QFormLayout;
    auto *name = new QLineEdit(t.name), *host = new QLineEdit(t.host), *user = new QLineEdit(t.user), *pass = new QLineEdit;
    name->setPlaceholderText(TR("például: Stúdió 2"));
    host->setPlaceholderText(QStringLiteral("192.168.1.22"));
    user->setPlaceholderText(TR("üres: az alap jelszó"));
    pass->setEchoMode(QLineEdit::Password);
    if (!t.key.isEmpty()) pass->setPlaceholderText(TR("változatlan"));
    auto *port = new QSpinBox;
    port->setRange(1, 65535);
    port->setValue(t.port);
    form->addRow(TR("Név"), name);
    form->addRow(TR("Cím"), host);
    form->addRow(TR("Port"), port);
    form->addRow(TR("Felhasználó"), user);
    form->addRow(TR("Jelszó"), pass);
    v->addLayout(form);
    v->addWidget(note(TR("A másik gépen: Beállítások → Hálózat, bekapcsolva, „feltöltés” joggal. A jelszó nem tárolódik, csak a belőle képzett kulcs.")));
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    bb->button(QDialogButtonBox::Ok)->setText(TR("Mentés"));
    bb->button(QDialogButtonBox::Cancel)->setText(TR("Mégse"));
    v->addWidget(bb);
    connect(bb, &QDialogButtonBox::accepted, &d, [&] { if (!host->text().trimmed().isEmpty()) d.accept(); else host->setFocus(); });
    connect(bb, &QDialogButtonBox::rejected, &d, &QDialog::reject);
    if (d.exec() != QDialog::Accepted) return;
    if (t.host != host->text().trimmed() || t.user != user->text().trimmed()) t.salt.clear(), t.key.clear();
    t.name = name->text().trimmed();
    t.host = host->text().trimmed();
    t.user = user->text().trimmed();
    t.port = quint16(port->value());
    int select = at;
    if (fresh) {
        targets_ << t;
        select = int(targets_.size()) - 1;
    } else if (at >= 0) {
        targets_[at] = t;
    }
    ItemSender::saveTargets(targets_);
    where_->clear();
    for (const auto &x : targets_) where_->addItem(x.label());
    where_->setCurrentIndex(select);
    connectNow(pass->text());
}

void SendDialog::sendNow()
{
    if (!sender_->ready() || sender_->busy() || entries_.isEmpty()) return;
    QSettings().setValue(QStringLiteral("transfer/conflict"), chosen(how_));
    std::fill(std::begin(results_), std::end(results_), 0);
    problems_.clear();
    sender_->send(entries_, category_->currentData().toInt(), itempack::Conflict(chosen(how_)));
    updateUi();
}

void SendDialog::updateUi()
{
    const bool busy = sender_->busy(), have = !targets_.isEmpty();
    ok_->setEnabled(sender_->ready() && !busy && !done_ && !entries_.isEmpty());
    for (QWidget *w : {static_cast<QWidget *>(where_), static_cast<QWidget *>(edit_), static_cast<QWidget *>(remove_)}) w->setEnabled(have && !busy && !done_);
    category_->setEnabled(sender_->ready() && !busy && !done_);
    for (QRadioButton *r : how_) r->setEnabled(!busy && !done_);
    cancel_->setText(done_ ? TR("Bezárás") : busy ? TR("Megszakítás") : TR("Mégse"));
}

void SendDialog::startForTest(const ItemSender::Target &t, const QString &password, int conflict)
{
    targets_ = {t};
    where_->clear();
    where_->addItem(t.label());
    how_[conflict]->setChecked(true);
    autoStart_ = conflict;
    connectNow(password);
}

QString SendDialog::statusForTest() const { return link_->text() + QStringLiteral(" | ") + status_->text(); }

void SendDialog::reject()
{
    if (sender_->busy()) {
        sender_->cancel();
        status_->setText(TR("Megszakítva. Ami már átment, az ott marad."));
        updateUi();
        return;
    }
    QDialog::reject();
}
