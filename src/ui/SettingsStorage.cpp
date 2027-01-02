// Beállítások → Tárhely és mappák.
#include "ui/SettingsDialog.h"

#include "core/ErrorLog.h"
#include "core/Paths.h"
#include "db/Database.h"
#include "i18n.h"
#include "net/ArtistInfo.h"
#include "ui/EmergencyPlayout.h"
#include "ui/MainWindow.h"
#include "ui/Theme.h"

#include <QDir>
#include <QDirIterator>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QProgressDialog>
#include <QPushButton>
#include <QRegularExpression>
#include <QThread>
#include <QVBoxLayout>

#include <array>
#include <atomic>

namespace {

struct Row { paths::Kind kind; const char *name; };
const Row kStoreRows[] = {
    {paths::ArtistImages, QT_TRANSLATE_NOOP("", "Előadóképek")},
    {paths::VoiceTracks, QT_TRANSLATE_NOOP("", "Voice trackek")},
    {paths::Recordings, QT_TRANSLATE_NOOP("", "Hangfelvételek")},
    {paths::Hooks, QT_TRANSLATE_NOOP("", "Hookok")},
    {paths::MixdownProjects, QT_TRANSLATE_NOOP("", "Mixdown projektek")},
    {paths::MixdownExport, QT_TRANSLATE_NOOP("", "Mixdown fájlok")},
    {paths::Logger, QT_TRANSLATE_NOOP("", "Adásrögzítés (logger)")},
    {paths::Talk, QT_TRANSLATE_NOOP("", "Beszédfelvétel")},
    {paths::AudioBackup, QT_TRANSLATE_NOOP("", "Hangfájlok mentése")},
    {paths::DbBackups, QT_TRANSLATE_NOOP("", "Adatbázis-mentések")},
    {paths::Logs, QT_TRANSLATE_NOOP("", "Naplók (hibanapló)")},
};

QString native(const QString &p) { return QDir::toNativeSeparators(p); }

// A mappa azon fájljai, amelyek a programéi (a mappában más is lehet, ahhoz nem nyúlunk). Relatív útvonalak.
QStringList filesOf(paths::Kind k, const QString &dir, const QStringList &referenced)
{
    static const QStringList audio{"*.wav", "*.mp3", "*.flac", "*.ogg", "*.m4a", "*.aac", "*.opus", "*.aif", "*.aiff"};
    static const QRegularExpression artist(QStringLiteral("^[0-9a-fA-F-]{36}\\.jpg$"));
    const QDir d(dir);
    QStringList out;
    if (dir.isEmpty() || !d.exists()) return out;
    switch (k) {
    case paths::ArtistImages:
        for (const QString &n : d.entryList({QStringLiteral("*.jpg")}, QDir::Files))
            if (artist.match(n).hasMatch()) out << n;
        break;
    case paths::VoiceTracks:
    case paths::Recordings:
    case paths::Hooks: out = d.entryList(audio, QDir::Files); break;
    case paths::MixdownProjects: out = d.entryList({QStringLiteral("*.json")}, QDir::Files); break;
    case paths::Logger: out = d.entryList({QStringLiteral("Eter-*.mp3")}, QDir::Files); break;
    case paths::Talk: out = d.entryList({QStringLiteral("Beszed-*.mp3")}, QDir::Files); break;
    case paths::DbBackups: out = d.entryList({QStringLiteral("*.sqlite")}, QDir::Files); break;
    case paths::AudioBackup: {
        QDirIterator it(dir, QDir::Files, QDirIterator::Subdirectories);
        while (it.hasNext()) out << d.relativeFilePath(it.next());
        break;
    }
    case paths::MixdownExport:
    case paths::Logs:
    case paths::KindCount: break;
    }
    // Ami a hangtárban vagy a cartwallon szerepel, az mindenképp a programé.
    const QString prefix = QDir::cleanPath(dir) + QLatin1Char('/');
    for (const QString &f : referenced) {
        const QString c = QDir::cleanPath(QDir::fromNativeSeparators(f));
        if (c.startsWith(prefix) && QFile::exists(c) && !out.contains(c.mid(prefix.size()))) out << c.mid(prefix.size());
    }
    return out;
}

struct Job { QString from, to; };

// A fájlok másolása külön szálon (az adás közben a program nem akadhat meg). Vissza: a sikeresen átmásoltak (eredeti → új).
QHash<QString, QString> copyFiles(QWidget *parent, const QVector<Job> &jobs, QStringList *failed)
{
    QHash<QString, QString> done;
    std::atomic<int> at{0};
    std::atomic<bool> stop{false};
    QThread *th = QThread::create([&] {
        for (const Job &j : jobs) {
            if (stop) break;
            QString to = j.to;
            const QFileInfo src(j.from);
            // Más tartalmú, azonos nevű fájlt nem írunk felül.
            for (int n = 2; QFile::exists(to) && QFileInfo(to).size() != src.size(); ++n) {
                const QFileInfo t(j.to);
                to = QStringLiteral("%1/%2 (%3).%4").arg(t.absolutePath(), t.completeBaseName()).arg(n).arg(t.suffix());
            }
            bool ok = QFile::exists(to);
            if (!ok) {
                QDir().mkpath(QFileInfo(to).absolutePath());
                const QString part = to + QStringLiteral(".part");
                QFile::remove(part);
                ok = QFile::copy(j.from, part) && QFile::rename(part, to);
                if (!ok) QFile::remove(part);
            }
            if (ok) done.insert(QDir::cleanPath(j.from), to);
            else failed->append(j.from);
            ++at;
        }
    });
    QProgressDialog progress(TR("Fájlok másolása…"), TR("Mégse"), 0, int(jobs.size()), parent);
    progress.setWindowModality(Qt::ApplicationModal);
    progress.setMinimumDuration(0);
    progress.setAutoClose(false);
    progress.setAutoReset(false);
    QEventLoop loop;
    QTimer tick;
    QObject::connect(&tick, &QTimer::timeout, &progress, [&] { progress.setValue(at); });
    QObject::connect(&progress, &QProgressDialog::canceled, &progress, [&] { stop = true; });
    QObject::connect(th, &QThread::finished, &loop, &QEventLoop::quit);
    tick.start(150);
    progress.show();
    th->start();
    loop.exec();
    th->wait();
    delete th;
    return done;
}

} // namespace

void SettingsDialog::addStoragePage(QVBoxLayout *root)
{
    auto small = [](const QString &t) {
        auto *l = new QLabel(t);
        l->setObjectName("small");
        l->setWordWrap(true);
        return l;
    };
    auto caption = [](const QString &t) {
        auto *l = new QLabel(t);
        l->setObjectName("caption");
        return l;
    };
    root->addWidget(caption(TR("KÖZÖS ADATMAPPA")));
    auto *commonRow = new QHBoxLayout;
    auto *common = new QLineEdit;
    common->setObjectName("storageCommon");
    common->setReadOnly(true);
    common->setPlaceholderText(TR("nincs beállítva: minden a megszokott helyén van"));
    common->setAccessibleName(TR("Közös adatmappa"));
    auto *browse = new QPushButton(TR("Tallózás…"));
    auto *reset = new QPushButton(TR("Alapértelmezett"));
    commonRow->addWidget(common, 1);
    commonRow->addWidget(browse);
    commonRow->addWidget(reset);
    root->addLayout(commonRow);
    root->addWidget(small(TR("Ide kerül minden, aminek nincs saját mappája, típusonként külön almappába. Az adatbázis helye nem változik.")));

    auto *warn = new QLabel;
    warn->setObjectName("storageWarning");
    warn->setWordWrap(true);
    warn->setStyleSheet(theme::css(QStringLiteral("background: #2a2114; border: 1px solid #8a6414; border-radius: 6px; padding: 8px 10px; color: #f5c877;")));
    warn->hide();
    root->addWidget(warn);

    auto *g = new QGridLayout;
    g->setHorizontalSpacing(10);
    g->setVerticalSpacing(6);
    g->setColumnStretch(1, 1);
    const QStringList heads{TR("MIT"), TR("HOVA"), TR("FORRÁS")};
    for (int i = 0; i < heads.size(); ++i) g->addWidget(caption(heads[i]), 0, i);
    struct Line { QLabel *where, *source; QPushButton *change, *back; };
    auto *lines = new std::array<Line, std::size(kStoreRows)>;
    connect(this, &QObject::destroyed, [lines] { delete lines; });
    for (int i = 0; i < int(std::size(kStoreRows)); ++i) {
        const paths::Kind k = kStoreRows[i].kind;
        Line &l = (*lines)[i];
        auto *name = new QLabel(TR(kStoreRows[i].name));
        l.where = new QLabel;
        l.where->setWordWrap(true);
        l.where->setTextInteractionFlags(Qt::TextSelectableByMouse);
        l.where->setMinimumWidth(120);
        l.where->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        l.where->setObjectName(QStringLiteral("storagePath%1").arg(int(k)));
        l.source = new QLabel;
        l.source->setObjectName("small");
        l.change = new QPushButton(TR("Módosítás…"));
        l.change->setAccessibleName(TR(kStoreRows[i].name) + QStringLiteral(": ") + TR("Módosítás…"));
        l.back = new QPushButton(QStringLiteral("↺"));
        l.back->setToolTip(TR("Vissza a közös mappához"));
        l.back->setAccessibleName(TR(kStoreRows[i].name) + QStringLiteral(": ") + TR("Vissza a közös mappához"));
        l.back->setFixedWidth(34);
        g->addWidget(name, i + 1, 0);
        g->addWidget(l.where, i + 1, 1);
        g->addWidget(l.source, i + 1, 2);
        g->addWidget(l.change, i + 1, 3);
        g->addWidget(l.back, i + 1, 4);
    }
    root->addLayout(g);
    root->addWidget(small(TR("A naplók mappájának változása a következő indítástól érvényes.")));

    root->addSpacing(8);
    root->addWidget(caption(TR("MINDIG HELYBEN MARAD (ITT NEM ÁLLÍTHATÓ)")));
    root->addWidget(small(TR("Adatbázis: %1").arg(main_->database()->isServer() ? main_->database()->path() : native(main_->database()->path()))));
    root->addWidget(small(TR("Vészhelyzeti műsor helyi másolata: hogy hálózati hiba esetén is legyen mit lejátszani.")));
    root->addStretch(1);

    auto refresh = [common, reset, warn, lines] {
        paths::forget();
        common->setText(native(paths::common()));
        reset->setEnabled(!paths::common().isEmpty());
        QStringList lost;
        for (int i = 0; i < int(std::size(kStoreRows)); ++i) {
            const paths::Kind k = kStoreRows[i].kind;
            Line &l = (*lines)[i];
            QString where = paths::configured(k);
            if (k == paths::Logs && !paths::customized(k)) where = elog::directory();
            l.where->setText(native(where));
            const bool own = !paths::own(k).isEmpty();
            const bool bad = paths::customized(k) && !paths::usable(paths::configured(k));
            l.source->setText(bad ? TR("Nem elérhető") : own ? TR("Egyéni") : paths::common().isEmpty() ? TR("Alapértelmezett") : TR("Közös"));
            l.source->setStyleSheet(bad ? QStringLiteral("color: %1;").arg(theme::amberSoft.name()) : own ? QStringLiteral("color: %1;").arg(theme::amber.name()) : QString());
            l.back->setEnabled(own);
            if (bad)
                lost << (k == paths::Logs ? TR("%1: a napló addig a szokásos helyre kerül.").arg(TR(kStoreRows[i].name))
                                          : TR("%1: addig ide ment: %2").arg(TR(kStoreRows[i].name), native(paths::builtIn(k))));
        }
        warn->setVisible(!lost.isEmpty());
        warn->setText(TR("Nem elérhető mappa:") + QLatin1Char('\n') + lost.join(QLatin1Char('\n')));
    };

    // Minden változtatás ezen megy át: a meglévő fájlokról kérdez, másol, és az útvonalakat frissíti.
    auto change = [this, refresh](const std::function<void()> &what) {
        struct Before { QString own, dir; };
        const QString oldCommon = paths::common();
        std::array<Before, paths::KindCount> before;
        for (int k = 0; k < paths::KindCount; ++k) before[k] = {paths::own(paths::Kind(k)), paths::dir(paths::Kind(k))};
        auto restore = [&] {
            paths::setCommon(oldCommon);
            for (int k = 0; k < paths::KindCount; ++k) paths::setOwn(paths::Kind(k), before[k].own);
        };
        what();
        paths::forget();
        Database *db = main_->database();
        const QStringList referenced = db->referencedFiles();
        QVector<paths::Kind> changed;
        QVector<Job> jobs;
        QStringList unusable;
        for (int i = 0; i < int(std::size(kStoreRows)); ++i) {
            const paths::Kind k = kStoreRows[i].kind;
            if (k == paths::Logs) continue;
            const QString to = paths::configured(k);
            if (QDir::cleanPath(to) == QDir::cleanPath(before[k].dir)) continue;
            changed << k;
            if (paths::customized(k) && !paths::usable(to)) { unusable << native(to); continue; }
            QStringList from{before[k].dir};
            // Az adatbázis melletti, korábban oda készült mentések is.
            if (k == paths::DbBackups && before[k].own.isEmpty() && oldCommon.isEmpty() && !db->isServer())
                from << QFileInfo(db->path()).absolutePath() + QStringLiteral("/biztonsagi-mentesek");
            from.removeDuplicates();
            for (const QString &d : std::as_const(from))
                for (const QString &f : filesOf(k, d, referenced)) jobs.push_back({d + QLatin1Char('/') + f, to + QLatin1Char('/') + f});
        }
        if (!unusable.isEmpty()) {
            unusable.removeDuplicates();
            if (QMessageBox::warning(this, TR("Tárhely és mappák"),
                                     TR("Ez a mappa most nem érhető el:\n%1\n\nBeállítod mégis? Amíg nem érhető el, a program a megszokott helyre ment.")
                                         .arg(unusable.mid(0, 5).join(QLatin1Char('\n'))),
                                     QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) {
                restore();
                refresh();
                return;
            }
        }
        bool copy = false;
        if (!jobs.isEmpty()) {
            qint64 bytes = 0;
            for (const Job &j : std::as_const(jobs)) bytes += QFileInfo(j.from).size();
            QMessageBox box(this);
            box.setObjectName("storageAsk");
            box.setWindowTitle(TR("Tárhely és mappák"));
            box.setIcon(QMessageBox::Question);
            box.setText(TR("Mi legyen a meglévő %1 fájllal (%2)?").arg(jobs.size()).arg(i18n::locale().formattedDataSize(bytes)));
            QString info = TR("Maradjanak a helyükön: csak az új fájlok kerülnek az új mappába.\nÁtmásolás: az új helyre másolja őket és frissíti az útvonalakat; az eredetik megmaradnak.");
            if (db->isServer()) info += QStringLiteral("\n\n") + TR("Közös (SQL szerveres) adatbázisnál az útvonalak minden gépen megváltoznak: az új helyet mindegyiknek el kell érnie.");
            box.setInformativeText(info);
            auto *keep = box.addButton(TR("Maradjanak a helyükön"), QMessageBox::AcceptRole);
            auto *doCopy = box.addButton(TR("Átmásolás az új helyre"), QMessageBox::ActionRole);
            auto *cancel = box.addButton(TR("Mégse"), QMessageBox::RejectRole);
            box.setDefaultButton(keep);
            box.setEscapeButton(cancel);
            box.exec();
            if (box.clickedButton() != keep && box.clickedButton() != doCopy) {
                restore();
                refresh();
                return;
            }
            copy = box.clickedButton() == doCopy;
        }
        for (paths::Kind k : std::as_const(changed)) paths::remember(k, before[k].dir);
        main_->applyStoragePaths();      // az új fájlok innentől az új helyre készülnek (a logger is új fájlt kezd)
        if (copy) {
            QStringList failed;
            const QHash<QString, QString> done = copyFiles(this, jobs, &failed);
            const int updated = db->relocateFiles(done);
            main_->applyStoragePaths();
            if (!failed.isEmpty() || done.size() < jobs.size())
                QMessageBox::warning(this, TR("Tárhely és mappák"),
                                     TR("%1 fájl átmásolva, %2 nem. A nem átmásoltak a régi helyükön maradtak, és onnan szólnak tovább.")
                                         .arg(done.size()).arg(jobs.size() - done.size()));
            else
                QMessageBox::information(this, TR("Tárhely és mappák"), TR("%1 fájl átmásolva, %2 útvonal frissítve.").arg(done.size()).arg(updated));
        }
        refresh();
        emit storageChanged();
    };

    connect(browse, &QPushButton::clicked, this, [this, change] {
        const QString d = QFileDialog::getExistingDirectory(this, TR("Közös adatmappa"), paths::common().isEmpty() ? QDir::homePath() : paths::common());
        if (!d.isEmpty()) change([d] { paths::setCommon(d); });
    });
    connect(reset, &QPushButton::clicked, this, [change] { change([] { paths::setCommon(QString()); }); });
    for (int i = 0; i < int(std::size(kStoreRows)); ++i) {
        const paths::Kind k = kStoreRows[i].kind;
        const char *name = kStoreRows[i].name;
        connect((*lines)[i].change, &QPushButton::clicked, this, [this, change, k, name] {
            const QString d = QFileDialog::getExistingDirectory(this, TR(name), paths::dir(k).isEmpty() ? elog::directory() : paths::dir(k));
            if (!d.isEmpty()) change([k, d] { paths::setOwn(k, d); });
        });
        connect((*lines)[i].back, &QPushButton::clicked, this, [change, k] { change([k] { paths::setOwn(k, QString()); }); });
    }
    connect(this, &SettingsDialog::storageApplied, this, refresh);
    refresh();
}
