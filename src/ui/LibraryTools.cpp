// Hangtár-karbantartás: beépített és mentett szűrők, tömeges javítások, duplikátumok keresése és összevonása.
#include "ui/Access.h"
#include "i18n.h"
#include "Library.h"
#include "Theme.h"
#include "audio/Stream.h"
#include "core/FileCheck.h"

#include <QActionGroup>
#include <QCheckBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QComboBox>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QTableView>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <numeric>

// ---------------------------------------------------------------------------------------------------------------
// Segédfüggvények

QString duplicateKey(const QString &artist, const QString &title)
{
    auto clean = [](QString s) {
        s = s.toLower();
        static const QRegularExpression brackets(QStringLiteral("[\\(\\[\\{][^\\)\\]\\}]*[\\)\\]\\}]"));
        static const QRegularExpression feat(QStringLiteral("\\b(feat\\.?|ft\\.?|featuring)\\b.*$"));
        s.remove(brackets);
        s.remove(feat);
        // Ékezetek nélkül (á → a): bontás, majd a mellékjelek elhagyása.
        const QString d = s.normalized(QString::NormalizationForm_D);
        QString out;
        out.reserve(d.size());
        for (const QChar c : d) {
            if (c.category() == QChar::Mark_NonSpacing) continue;
            out += c.isLetterOrNumber() ? c : QChar(' ');
        }
        return out.simplified();
    };
    QString a = clean(artist);
    if (a.startsWith(QLatin1String("the "))) a = a.mid(4);
    const QString t = clean(title);
    if (t.isEmpty()) return {};
    return a + QLatin1Char('\x1f') + t;
}

QVector<QVector<int>> findDuplicateGroups(const QVector<Item> &items, const DuplicateOptions &o)
{
    // Unió–keresés: két elem egy csoport, ha bármelyik bekapcsolt feltétel szerint egyeznek.
    const int n = items.size();
    std::vector<int> parent(static_cast<size_t>(n));
    std::iota(parent.begin(), parent.end(), 0);
    std::function<int(int)> find = [&](int x) {
        while (parent[size_t(x)] != x) x = parent[size_t(x)] = parent[size_t(parent[size_t(x)])];
        return x;
    };
    auto unite = [&](int a, int b) { parent[size_t(find(a))] = find(b); };
    auto isMedia = [](const Item &it) { return !it.path.isEmpty() && !eter::isStreamUrl(it.path.toStdString()); };
    if (o.byName) {
        QHash<QString, QVector<int>> by;
        for (int i = 0; i < n; ++i) {
            if (!isMedia(items[i]) || items[i].kind != QLatin1String("music")) continue;
            const QString k = duplicateKey(items[i].artist, items[i].title);
            if (!k.isEmpty()) by[k].push_back(i);
        }
        for (const QVector<int> &g : by) {
            if (g.size() < 2) continue;
            for (int a = 0; a < g.size(); ++a)
                for (int b = a + 1; b < g.size(); ++b) {
                    if (o.sameLength && std::abs(items[g[a]].durationMs - items[g[b]].durationMs) > 3000) continue;
                    unite(g[a], g[b]);
                }
        }
    }
    if (o.byFile) {
        // Azonos fájl más helyen: azonos méret és (egy mp-en belül) azonos hossz.
        QHash<QPair<qint64, qint64>, QVector<int>> by;
        for (int i = 0; i < n; ++i)
            if (isMedia(items[i]) && items[i].fileSize > 0) by[{items[i].fileSize, items[i].durationMs / 1000}].push_back(i);
        for (const QVector<int> &g : by)
            for (int a = 1; a < g.size(); ++a) unite(g[0], g[a]);
    }
    QHash<int, QVector<int>> groups;
    for (int i = 0; i < n; ++i) groups[find(i)].push_back(i);
    QVector<QVector<int>> out;
    for (const QVector<int> &g : groups)
        if (g.size() > 1) out.push_back(g);
    std::sort(out.begin(), out.end(), [&](const QVector<int> &a, const QVector<int> &b) {
        const int c = QString::localeAwareCompare(items[a.first()].artist + items[a.first()].title,
                                                  items[b.first()].artist + items[b.first()].title);
        return c < 0;
    });
    return out;
}

bool fixSpaces(QString &title, QString &artist)
{
    const QString t = title.simplified(), a = artist.simplified();
    const bool changed = t != title || a != artist;
    title = t;
    artist = a;
    return changed;
}

static bool wordStart(QChar c)
{
    return c.isSpace() || c == QLatin1Char('(') || c == QLatin1Char('-') || c == QLatin1Char('/') || c == QLatin1Char('"')
           || c == QLatin1Char('[') || c == QChar(0x201E) || c == QChar(0x201C);
}

QString changeCase(const QString &s, int kind)
{
    switch (kind) {
    case 0: return s.toUpper();
    case 1: return s.toLower();
    case 2: {   // Minden Szó Nagy Kezdőbetűvel
        QString out = s.toLower();
        bool start = true;
        for (int i = 0; i < out.size(); ++i) {
            if (out[i].isLetter()) {
                if (start) out[i] = out[i].toUpper();
                start = false;
            } else if (wordStart(out[i])) {
                start = true;
            }
        }
        return out;
    }
    default: {   // Mondat eleje nagybetűvel (és zárójel után); az angol „I” nagy marad
        QString out = s.toLower();
        bool start = true;
        for (int i = 0; i < out.size(); ++i) {
            if (out[i].isLetter()) {
                const bool loneI = out[i] == QLatin1Char('i') && (i == 0 || !out[i - 1].isLetter())
                                   && (i + 1 >= out.size() || !out[i + 1].isLetter());
                if (start || loneI) out[i] = out[i].toUpper();
                start = false;
            } else if (out[i] == QLatin1Char('(') || out[i] == QLatin1Char('[')) {
                start = true;
            }
        }
        return out;
    }
    }
}

static QString capitalWords(const QString &s)
{
    // Csak a (szinte) csupa kis- vagy nagybetűs szöveget javítja (a „McCartney”, „Lovers in the Night” marad).
    int letters = 0, upper = 0;
    for (const QChar c : s)
        if (c.isLetter()) {
            ++letters;
            if (c.isUpper()) ++upper;
        }
    if (letters == 0 || (upper != 0 && upper * 10 < letters * 8)) return s;
    return changeCase(s, 2);
}

bool fixCapitals(QString &title, QString &artist)
{
    const QString t = capitalWords(title), a = capitalWords(artist);
    const bool changed = t != title || a != artist;
    title = t;
    artist = a;
    return changed;
}

bool fixSplitArtist(QString &title, QString &artist)
{
    if (!artist.trimmed().isEmpty()) return false;
    // „01 - Előadó - Cím”, „Előadó - Cím”, „Előadó – Cím”; az elöl álló sorszám és az aláhúzások nélkül.
    QString t = title;
    t.replace(QLatin1Char('_'), QLatin1Char(' '));
    static const QRegularExpression track(QStringLiteral("^\\s*\\d{1,3}\\s*[-.)]\\s*"));
    t.remove(track);
    static const QRegularExpression sep(QStringLiteral("\\s+[-–—]\\s+"));
    const QRegularExpressionMatch m = sep.match(t);
    if (!m.hasMatch()) return false;
    const QString a = t.left(m.capturedStart()).simplified(), rest = t.mid(m.capturedEnd()).simplified();
    if (a.isEmpty() || rest.isEmpty()) return false;
    artist = a;
    title = rest;
    return true;
}

// ---------------------------------------------------------------------------------------------------------------
// Beépített szűrők

QStringList LibraryModel::smartKeys()
{
    return {QString(), QStringLiteral("nointro"), QStringLiteral("introsuggest"), QStringLiteral("introcheck"), QStringLiteral("old90"), QStringLiteral("never"),
            QStringLiteral("missing"), QStringLiteral("nobpmkey"), QStringLiteral("noartist"), QStringLiteral("short"),
            QStringLiteral("long"), QStringLiteral("dup"), QStringLiteral("recent7")};
}

QString LibraryModel::smartName(const QString &key)
{
    if (key.isEmpty()) return TR("Minden elem");
    if (key == QLatin1String("nointro")) return TR("Intró nélkül (zene)");
    if (key == QLatin1String("introsuggest")) return TR("Intró-javaslattal (elfogadásra vár)");
    if (key == QLatin1String("introcheck")) return TR("Intró-javaslattal, ellenőrizendő");
    if (key == QLatin1String("old90")) return TR("Régen nem szólt (90 nap)");
    if (key == QLatin1String("never")) return TR("Még soha nem szólt");
    if (key == QLatin1String("missing")) return TR("Hiányzó fájl");
    if (key == QLatin1String("nobpmkey")) return TR("Nincs tempó vagy hangnem");
    if (key == QLatin1String("noartist")) return TR("Nincs előadó");
    if (key == QLatin1String("short")) return TR("Rövid zene (1:30 alatt)");
    if (key == QLatin1String("long")) return TR("Hosszú zene (7 perc fölött)");
    if (key == QLatin1String("dup")) return TR("Lehetséges duplikátum");
    if (key == QLatin1String("recent7")) return TR("Az utóbbi 7 napban importált");
    return key;
}

void LibraryModel::computeDuplicates()
{
    // Csak a „Lehetséges duplikátum” szűrőhöz (és a számához) kell: a hangtár minden frissülésekor (a háttérelemzés
    // negyedóránként is jelez) egy nagy hangtáron érezhető lenne, ezért csak kérésre, és amíg a hangtár nem változik.
    dupDirty_ = false;
    ++rev_;
    dupIds_.clear();
    DuplicateOptions o;
    o.byFile = true;
    o.byName = true;
    for (const QVector<int> &g : findDuplicateGroups(all_, o))
        for (int i : g) dupIds_.insert(all_.at(i).id);
}

bool LibraryModel::smartMatch(const QString &key, const Item &it) const
{
    if (key.isEmpty()) return true;
    const bool music = it.kind == QLatin1String("music");
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (key == QLatin1String("nointro")) return music && it.introMs <= 0;
    if (key == QLatin1String("introsuggest")) return it.introMs <= 0 && it.autoIntroMs > 0;
    if (key == QLatin1String("introcheck")) return it.introMs <= 0 && it.autoIntroUnsure();
    if (key == QLatin1String("old90")) return music && it.lastPlayedAt > 0 && it.lastPlayedAt < now - 90 * 86400;
    if (key == QLatin1String("never")) return it.lastPlayedAt <= 0;
    if (key == QLatin1String("missing")) return missing_.contains(it.id);
    if (key == QLatin1String("nobpmkey")) return music && (it.bpm <= 0 || it.musicKey == 0);
    if (key == QLatin1String("noartist")) return it.artist.trimmed().isEmpty();
    if (key == QLatin1String("short")) return music && it.durationMs > 0 && it.durationMs < 90000;
    if (key == QLatin1String("long")) return music && it.durationMs > 420000;
    if (key == QLatin1String("dup")) {
        if (dupDirty_) const_cast<LibraryModel *>(this)->computeDuplicates();
        return dupIds_.contains(it.id);
    }
    if (key == QLatin1String("recent7")) return it.addedAt >= now - 7 * 86400;
    return true;
}

int LibraryModel::smartCount(const QString &key) const
{
    if (key == QLatin1String("missing") && !missingKnown_) return -1;
    int n = 0;
    for (const Item &it : all_)
        if (it.enabled != disabledView_ && smartMatch(key, it)) ++n;
    return n;
}

QHash<QString, int> LibraryModel::smartCounts() const
{
    // Egyetlen menet a hangtáron (a fa minden újratöltésekor ez kell; a smartCount kulcsonként végigmenne rajta),
    // és csak akkor, ha a hangtár azóta változott. A feltételek ugyanazok, mint a smartMatch-ben.
    if (countsRev_ == rev_) return counts_;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    int nointro = 0, introsuggest = 0, introcheck = 0, old90 = 0, never = 0, missing = 0, nobpmkey = 0, noartist = 0, shortM = 0, longM = 0,
        dup = 0, recent7 = 0;
    for (const Item &it : all_) {
        if (it.enabled == disabledView_) continue;
        const bool music = it.kind == QLatin1String("music");
        if (music && it.introMs <= 0) ++nointro;
        if (it.introMs <= 0 && it.autoIntroMs > 0) ++introsuggest;
        if (it.introMs <= 0 && it.autoIntroUnsure()) ++introcheck;
        if (music && it.lastPlayedAt > 0 && it.lastPlayedAt < now - 90 * 86400) ++old90;
        if (it.lastPlayedAt <= 0) ++never;
        if (missingKnown_ && missing_.contains(it.id)) ++missing;
        if (music && (it.bpm <= 0 || it.musicKey == 0)) ++nobpmkey;
        if (it.artist.trimmed().isEmpty()) ++noartist;
        if (music && it.durationMs > 0 && it.durationMs < 90000) ++shortM;
        if (music && it.durationMs > 420000) ++longM;
        if (!dupDirty_ && dupIds_.contains(it.id)) ++dup;
        if (it.addedAt >= now - 7 * 86400) ++recent7;
    }
    counts_ = {{QStringLiteral("nointro"), nointro}, {QStringLiteral("introsuggest"), introsuggest}, {QStringLiteral("introcheck"), introcheck}, {QStringLiteral("old90"), old90},
               {QStringLiteral("never"), never}, {QStringLiteral("missing"), missingKnown_ ? missing : -1},
               {QStringLiteral("nobpmkey"), nobpmkey}, {QStringLiteral("noartist"), noartist}, {QStringLiteral("short"), shortM},
               {QStringLiteral("long"), longM}, {QStringLiteral("dup"), dupDirty_ ? -1 : dup}, {QStringLiteral("recent7"), recent7}};
    countsRev_ = rev_;
    return counts_;
}

void LibraryModel::setSmart(const QString &key)
{
    if (key == smart_) return;
    beginResetModel();
    smart_ = key;
    apply();
    endResetModel();
}

void LibraryModel::setMissing(const QSet<int> &ids, bool known)
{
    beginResetModel();
    missing_ = ids;
    missingKnown_ = known;
    ++rev_;
    apply();
    endResetModel();
}

// ---------------------------------------------------------------------------------------------------------------
// A panel eszközei

static QString countText(int n)
{
    return n < 0 ? QStringLiteral("…") : QLocale().toString(n);
}

QWidget *LibraryPanel::makeFilterButton()
{
    filterBtn_ = new QToolButton;
    Access::free(filterBtn_);
    filterBtn_->setObjectName("libraryFilter");
    filterBtn_->setText(TR("Szűrő"));
    filterBtn_->setToolTip(TR("Beépített szűrők (intró nélkül, régen nem szólt, hiányzó fájl, duplikátum …), "
                              "mentett keresések, duplikátumok keresése"));
    filterBtn_->setFocusPolicy(Qt::NoFocus);
    filterBtn_->setPopupMode(QToolButton::InstantPopup);
    filterBtn_->setToolButtonStyle(Qt::ToolButtonTextOnly);
    auto *menu = new QMenu(filterBtn_);
    filterBtn_->setMenu(menu);
    connect(menu, &QMenu::aboutToShow, this, &LibraryPanel::showFilterMenu);
    return filterBtn_;
}

void LibraryPanel::showFilterMenu()
{
    QMenu *menu = filterBtn_->menu();
    menu->clear();
    const QString cur = model_->smart();
    for (const QString &key : LibraryModel::smartKeys()) {
        if ((key == QLatin1String("introsuggest") || key == QLatin1String("introcheck")) && model_->smartCount(key) == 0 && cur != key) continue;
        const int n = key.isEmpty() ? model_->totalCount() : model_->smartCount(key);
        QAction *a = menu->addAction(QStringLiteral("%1\t%2").arg(LibraryModel::smartName(key), countText(n)), this,
                                     [this, key] { applySmart(key); });
        a->setCheckable(true);
        a->setChecked(key == cur);
        if (key.isEmpty()) menu->addSeparator();
    }
    menu->addSeparator();
    // Mentett keresések: kategória + keresőszöveg + beépített szűrő.
    const QJsonArray saved = QJsonDocument::fromJson(QSettings().value("library/savedFilters").toByteArray()).array();
    if (!saved.isEmpty()) {
        menu->addSection(TR("Mentett"));
        for (const QJsonValue &v : saved) {
            const QJsonObject o = v.toObject();
            menu->addAction(o.value("name").toString(), this, [this, o] { applySaved(o); });
        }
        QMenu *del = menu->addMenu(TR("Mentett szűrő törlése"));
        for (int i = 0; i < saved.size(); ++i)
            del->addAction(saved[i].toObject().value("name").toString(), this, [this, i] {
                QJsonArray arr = QJsonDocument::fromJson(QSettings().value("library/savedFilters").toByteArray()).array();
                if (i < arr.size()) arr.removeAt(i);
                QSettings().setValue("library/savedFilters", QJsonDocument(arr).toJson(QJsonDocument::Compact));
                scheduleTreeReload();
            });
    }
    menu->addAction(TR("A mostani keresés mentése…"), this, &LibraryPanel::saveCurrentFilter);
    if (!remote_) {
        menu->addSeparator();
        menu->addAction(TR("Duplikátumok keresése…"), this, &LibraryPanel::openDuplicates);
        menu->addAction(TR("Hiányzó fájlok ellenőrzése újra"), this, [this] {
            model_->setMissing({}, false);
            applySmart(QStringLiteral("missing"));
        });
    }
}

void LibraryPanel::applySmart(const QString &key)
{
    setView(0);
    model_->setSmart(key);
    if (key == QLatin1String("missing") && !model_->missingKnown()) checkMissing();
    refilterNow();
    emit message(key.isEmpty() ? TR("Szűrő kikapcsolva.")
                               : TR("Szűrő: %1 (%2 elem)").arg(LibraryModel::smartName(key)).arg(model_->rowCount()));
}

void LibraryPanel::saveCurrentFilter()
{
    QStringList parts;
    if (selCat_ || !selKind_.isEmpty()) parts << filterName();
    if (!model_->smart().isEmpty()) parts << LibraryModel::smartName(model_->smart());
    if (!search_->text().trimmed().isEmpty()) parts << QStringLiteral("„%1”").arg(search_->text().trimmed());
    if (parts.isEmpty()) {
        QMessageBox::information(this, TR("Keresés mentése"),
                                 TR("Előbb állíts be egy keresést: kategóriát, keresőszöveget vagy beépített szűrőt."));
        return;
    }
    bool ok = false;
    const QString name = QInputDialog::getText(this, TR("Keresés mentése"), TR("A mentett szűrő neve:"), QLineEdit::Normal,
                                               parts.join(QStringLiteral(", ")), &ok).trimmed();
    if (!ok || name.isEmpty()) return;
    QJsonArray arr = QJsonDocument::fromJson(QSettings().value("library/savedFilters").toByteArray()).array();
    for (int i = arr.size() - 1; i >= 0; --i)
        if (arr[i].toObject().value("name").toString() == name) arr.removeAt(i);
    arr.append(QJsonObject{{"name", name}, {"cat", selCat_}, {"kind", selKind_}, {"text", search_->text().trimmed()},
                           {"smart", model_->smart()}});
    QSettings().setValue("library/savedFilters", QJsonDocument(arr).toJson(QJsonDocument::Compact));
    scheduleTreeReload();
    emit message(TR("A keresés elmentve: %1 (a fa „Mentett keresések” ága és a Szűrő menü).").arg(name));
}

void LibraryPanel::checkMissing()
{
    if (!fileCheck_) {
        fileCheck_ = new FileCheck(this);
        connect(fileCheck_, &FileCheck::progress, this, [this](int done, int total) {
            missingProgress_ = total ? done * 100 / total : 0;
            updateFilterBar();
        });
        connect(fileCheck_, &FileCheck::finished, this, [this](const QStringList &, const QSet<QString> &missing) {
            QSet<int> ids;
            for (const Item &it : model_->allItems())
                if (missing.contains(it.path)) ids.insert(it.id);
            missingProgress_ = -1;
            model_->setMissing(ids, true);
            refilterNow();
            if (model_->smart() == QLatin1String("missing"))
                emit message(TR("Hiányzó fájl: %1 elem.").arg(ids.size()));
        });
    }
    QStringList paths;
    for (const Item &it : model_->allItems())
        if (!it.path.isEmpty() && !eter::isStreamUrl(it.path.toStdString())) paths << it.path;
    missingProgress_ = 0;
    fileCheck_->check(paths);
    updateFilterBar();
}

QWidget *LibraryPanel::makeToolBars()
{
    auto *box = new QWidget;
    auto *v = new QVBoxLayout(box);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(0);

    // A bekapcsolt beépített szűrő (és a hiányzó fájlok keresésének állapota), kikapcsoló gombbal.
    filterBar_ = new QFrame;
    filterBar_->setObjectName("libraryFilterBar");
    auto *fh = new QHBoxLayout(filterBar_);
    fh->setContentsMargins(10, 4, 10, 4);
    fh->setSpacing(8);
    filterLabel_ = new QLabel;
    filterLabel_->setObjectName("small");
    auto *off = new QToolButton;
    Access::free(off);
    off->setText(TR("× kikapcsolás"));
    off->setAutoRaise(true);
    off->setFocusPolicy(Qt::NoFocus);
    connect(off, &QToolButton::clicked, this, [this] { applySmart(QString()); });
    fh->addWidget(filterLabel_, 1);
    fh->addWidget(off);
    filterBar_->hide();
    v->addWidget(filterBar_);

    // Tömeges műveletek, ha több elem van kijelölve.
    bulkBar_ = new QFrame;
    bulkBar_->setObjectName("libraryBulkBar");
    auto *bh = new QHBoxLayout(bulkBar_);
    bh->setContentsMargins(10, 4, 10, 4);
    bh->setSpacing(6);
    bulkLabel_ = new QLabel;
    bulkLabel_->setObjectName("bulkCount");
    bh->addWidget(bulkLabel_);
    bh->addStretch(1);
    auto mk = [&](const QString &text) {
        auto *b = new QPushButton(text);
        b->setFocusPolicy(Qt::NoFocus);
        bh->addWidget(b);
        return b;
    };
    QPushButton *cat = mk(TR("Kategória"));
    auto *catMenu = new QMenu(cat);
    cat->setMenu(catMenu);
    connect(catMenu, &QMenu::aboutToShow, this, [this, catMenu] {
        catMenu->clear();
        for (const Category &c : db_->itemCategories())
            catMenu->addAction(swatchIcon(QColor(c.color)), c.label(), this, [this, c] {
                const QVector<int> ids = selectedItemIds();
                db_->setItemsCategory(ids, c.id);
                emit message(TR("%1 elem áthelyezve ide: %2").arg(ids.size()).arg(c.name));
            });
    });
    QPushButton *fix = mk(TR("Adatok javítása"));
    auto *fixMenu = new QMenu(fix);
    fixMenu->addAction(TR("Felesleges szóközök eltávolítása"), this, [this] { fixData(0); });
    fixMenu->addAction(TR("Nagy kezdőbetűk (a csupa kis- vagy nagybetűs címeknél)"), this, [this] { fixData(1); });
    fixMenu->addAction(TR("„Előadó - Cím” szétválasztása (ha nincs előadó)"), this, [this] { fixData(2); });
    fixMenu->addAction(TR("Előadó és cím felcserélése"), this, [this] { fixData(3); });
    // Kis- és nagybetűk: a választott mezőkön (cím, előadó vagy mindkettő), előnézettel.
    QMenu *caseMenu = fixMenu->addMenu(TR("Kis- és nagybetűk"));
    caseMenu->addAction(TR("CSUPA NAGYBETŰ"), this, [this] { fixData(4); });
    caseMenu->addAction(TR("csupa kisbetű"), this, [this] { fixData(5); });
    caseMenu->addAction(TR("Minden Szó Nagy Kezdőbetűvel"), this, [this] { fixData(6); });
    caseMenu->addAction(TR("Mondat eleje nagybetűvel"), this, [this] { fixData(7); });
    caseMenu->addSeparator();
    auto *targets = new QActionGroup(caseMenu);
    const int target = QSettings().value("library/caseTarget", 0).toInt();
    const QString names[] = {TR("a címen és az előadón"), TR("csak a címen"), TR("csak az előadón")};
    for (int i = 0; i < 3; ++i) {
        QAction *t = caseMenu->addAction(names[i], this, [i] { QSettings().setValue("library/caseTarget", i); });
        t->setCheckable(true);
        t->setChecked(i == target);
        targets->addAction(t);
    }
    fix->setMenu(fixMenu);
    QPushButton *analyse = mk(TR("Elemzés"));
    auto *anMenu = new QMenu(analyse);
    anMenu->addAction(TR("Tempó becslése most"), this, [this] { estimateTempo(selectedItemIds()); });
    anMenu->addAction(TR("Hangnem becslése most"), this, [this] { estimateTempo(selectedItemIds(), true); });
    anMenu->addAction(TR("Újra a háttérelemzésbe (üres tempó, hangnem, intró-javaslat)"), this, [this] {
        const QVector<int> ids = selectedItemIds();
        db_->resetAnalysis(ids);
        emit message(TR("%1 elem újra sorra kerül a háttérelemzésben.").arg(ids.size()));
    });
    analyse->setMenu(anMenu);
    bulkIntro_ = mk(TR("Intró-javaslat elfogadása"));
    bulkIntro_->setToolTip(TR("Az automatikus intró-felismerés javaslata lesz az intró vége, ahol még nincs megjelölve"));
    connect(bulkIntro_, &QPushButton::clicked, this, [this] {
        const int n = db_->acceptAutoIntros(selectedItemIds());
        emit message(TR("%1 elem intrója beírva a javaslatból.").arg(n));
    });
    QPushButton *del = mk(TR("Törlés a hangtárból"));
    del->setObjectName("danger");
    connect(del, &QPushButton::clicked, this, &LibraryPanel::deleteSelected);
    bulkBar_->hide();
    v->addWidget(bulkBar_);
    return box;
}

void LibraryPanel::updateFilterBar()
{
    if (!filterBar_) return;
    const QString key = model_->smart();
    filterBtn_->setProperty("active", !key.isEmpty());
    filterBtn_->style()->unpolish(filterBtn_);
    filterBtn_->style()->polish(filterBtn_);
    if (key.isEmpty()) {
        filterBar_->hide();
        return;
    }
    QString text = TR("Szűrő: %1 · %2 elem").arg(LibraryModel::smartName(key)).arg(QLocale().toString(model_->rowCount()));
    if (key == QLatin1String("missing") && missingProgress_ >= 0)
        text = TR("Szűrő: %1 · a fájlok ellenőrzése: %2%").arg(LibraryModel::smartName(key)).arg(missingProgress_);
    filterLabel_->setText(text);
    filterBar_->show();
}

void LibraryPanel::updateBulkBar()
{
    if (!bulkBar_) return;
    const QVector<int> ids = remote_ || logMode_ ? QVector<int>{} : selectedItemIds();
    if (ids.size() < 2) {
        bulkBar_->hide();
        return;
    }
    qint64 ms = 0;
    int suggestions = 0;
    const QSet<int> idSet(ids.begin(), ids.end());
    for (int r = 0; r < model_->rowCount(); ++r)
        if (const Item *it = model_->itemAt(r); it && idSet.contains(it->id)) {
            ms += it->durationMs;
            if (it->introMs <= 0 && it->autoIntroMs > 0) ++suggestions;
        }
    bulkLabel_->setText(TR("%1 elem kijelölve · %2").arg(ids.size()).arg(formatMs(ms)));
    bulkIntro_->setVisible(suggestions > 0);
    bulkIntro_->setText(TR("Intró-javaslat elfogadása (%1)").arg(suggestions));
    bulkBar_->show();
}

void LibraryPanel::fixData(int mode)
{
    const QVector<int> ids = selectedItemIds();
    struct Change { int id; QString title, artist, oldTitle, oldArtist; };
    QVector<Change> changes;
    const QSet<int> idSet(ids.begin(), ids.end());
    for (int r = 0; r < model_->rowCount(); ++r) {
        const Item *it = model_->itemAt(r);
        if (!it || !idSet.contains(it->id)) continue;
        QString t = it->title, a = it->artist;
        bool changed = false;
        switch (mode) {
        case 0: changed = fixSpaces(t, a); break;
        case 1: changed = fixCapitals(t, a); break;
        case 2: changed = fixSplitArtist(t, a); break;
        case 4:
        case 5:
        case 6:
        case 7: {
            const int target = QSettings().value("library/caseTarget", 0).toInt();
            if (target != 2) t = changeCase(t, mode - 4);
            if (target != 1) a = changeCase(a, mode - 4);
            changed = t != it->title || a != it->artist;
            break;
        }
        default:
            if (!a.trimmed().isEmpty()) {
                std::swap(t, a);
                changed = true;
            }
        }
        if (changed && !t.trimmed().isEmpty()) changes.push_back({it->id, t, a, it->title, it->artist});
    }
    if (changes.isEmpty()) {
        emit message(TR("A kijelölt elemeken nincs mit javítani."));
        return;
    }
    QStringList sample;
    for (int i = 0; i < std::min<int>(6, changes.size()); ++i)
        sample << QStringLiteral("%1 – %2  →  %3 – %4")
                      .arg(changes[i].oldArtist.isEmpty() ? QStringLiteral("?") : changes[i].oldArtist, changes[i].oldTitle,
                           changes[i].artist.isEmpty() ? QStringLiteral("?") : changes[i].artist, changes[i].title);
    if (changes.size() > 6) sample << TR("… és még %1").arg(changes.size() - 6);
    if (QMessageBox::question(this, TR("Adatok javítása"),
                              TR("%1 elem adatai változnak:\n\n%2\n\nMehet?").arg(changes.size()).arg(sample.join('\n')),
                              QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) != QMessageBox::Yes)
        return;
    db_->beginBatch();
    for (const Change &c : changes) db_->setItemTitleArtist(c.id, c.title, c.artist);
    db_->endBatch();
    db_->notifyItemsChanged();
    emit message(TR("%1 elem adatai javítva.").arg(changes.size()));
}

void LibraryPanel::openDuplicates()
{
    auto *dlg = new DuplicatesDialog(db_, this);
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    connect(dlg, &DuplicatesDialog::message, this, &LibraryPanel::message);
    dlg->show();
}

// ---------------------------------------------------------------------------------------------------------------
// Duplikátumok

DuplicatesDialog::DuplicatesDialog(Database *db, QWidget *parent) : QDialog(parent), db_(db)
{
    setWindowTitle(TR("Duplikátumok – Éter"));
    resize(1100, 680);
    auto *v = new QVBoxLayout(this);
    auto *opts = new QHBoxLayout;
    opts->addWidget(new QLabel(TR("Egyezés:")));
    byName_ = new QCheckBox(TR("előadó + cím (toldások nélkül)"));
    byFile_ = new QCheckBox(TR("azonos fájl más helyen"));
    sameLength_ = new QCheckBox(TR("csak ha a hossz is egyezik (±3 mp)"));
    byName_->setChecked(true);
    byFile_->setChecked(true);
    sameLength_->setChecked(true);
    byName_->setToolTip(TR("Kis- és nagybetű, ékezet és írásjel nélkül; a zárójeles toldás („(Radio Edit)”, „(12 Inch)”) "
                           "és a „feat.” rész nem számít"));
    byFile_->setToolTip(TR("Azonos méretű és hosszú fájl, más útvonalon (például másolat egy másik mappában)"));
    sameLength_->setToolTip(TR("Kikapcsolva a különböző változatok (rádiós, maxi) is egy csoportba kerülnek"));
    opts->addWidget(byName_);
    opts->addWidget(byFile_);
    opts->addWidget(sameLength_);
    opts->addStretch(1);
    auto *again = new QPushButton(TR("Keresés újra"));
    opts->addWidget(again);
    v->addLayout(opts);
    summary_ = new QLabel;
    summary_->setObjectName("small");
    v->addWidget(summary_);
    tree_ = new QTreeWidget;
    tree_->setObjectName("duplicates");
    tree_->setColumnCount(6);
    tree_->setHeaderLabels({TR("Marad"), TR("Cím"), TR("Hossz"), TR("Minőség"), TR("Lejátszás"), TR("Fájl")});
    tree_->setRootIsDecorated(false);
    tree_->setUniformRowHeights(true);
    tree_->setAlternatingRowColors(false);
    tree_->header()->setStretchLastSection(true);
    tree_->setColumnWidth(0, 90);
    tree_->setColumnWidth(1, 300);
    tree_->setColumnWidth(2, 70);
    tree_->setColumnWidth(3, 90);
    tree_->setColumnWidth(4, 80);
    v->addWidget(tree_, 1);
    auto *bottom = new QHBoxLayout;
    auto *note = new QLabel(TR("A többi elem csak a hangtárból törlődik, a fájlok a lemezen maradnak. A lejátszási előzmény, a "
                               "playlistek, a cartwall és az időzített események sorai a megtartott elemre kerülnek át. "
                               "Kattintás egy sorra: az marad meg; a csoport jelölését kivéve a csoport kimarad."));
    note->setObjectName("small");
    note->setWordWrap(true);
    bottom->addWidget(note, 1);
    auto *close = new QPushButton(TR("Bezárás"));
    merge_ = new QPushButton;
    merge_->setObjectName("primary");
    bottom->addWidget(close);
    bottom->addWidget(merge_);
    v->addLayout(bottom);

    connect(again, &QPushButton::clicked, this, &DuplicatesDialog::search);
    for (QCheckBox *c : {byName_, byFile_, sameLength_}) connect(c, &QCheckBox::toggled, this, &DuplicatesDialog::search);
    connect(close, &QPushButton::clicked, this, &QDialog::close);
    connect(merge_, &QPushButton::clicked, this, [this] { merge(true); });
    connect(tree_, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *it, int) {
        QTreeWidgetItem *group = it->parent();
        if (!group) return;
        for (int i = 0; i < group->childCount(); ++i) {
            QTreeWidgetItem *c = group->child(i);
            const bool keep = c == it;
            c->setData(0, Qt::UserRole + 1, keep);
            c->setText(0, keep ? TR("● marad") : TR("○ törlődik"));
            c->setForeground(0, theme::c(keep ? "#3fb950" : "#9aa3af"));
        }
    });
    connect(tree_, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *it, int col) {
        if (!it->parent() && col == 0) updateButton();
    });
    search();
}

int DuplicatesDialog::groupCount() const { return tree_->topLevelItemCount(); }

void DuplicatesDialog::search()
{
    items_ = db_->items();
    DuplicateOptions o;
    o.byName = byName_->isChecked();
    o.byFile = byFile_->isChecked();
    o.sameLength = sameLength_->isChecked();
    const QVector<QVector<int>> groups = findDuplicateGroups(items_, o);
    tree_->setUpdatesEnabled(false);
    tree_->blockSignals(true);
    tree_->clear();
    int total = 0;
    QFont bold = font();
    bold.setBold(true);
    for (const QVector<int> &g : groups) {
        // A megtartandó: a jobb minőségű (bitráta a méretből és a hosszból), azonosnál a többször játszott.
        auto kbps = [&](int i) {
            const Item &it = items_[i];
            return it.durationMs > 0 ? double(it.fileSize) * 8.0 / double(it.durationMs) : 0.0;
        };
        int keep = g.first();
        for (int i : g) {
            const double a = kbps(i), b = kbps(keep);
            if (a > b * 1.05 || (a >= b * 0.95 && items_[i].playCount > items_[keep].playCount)) keep = i;
        }
        qint64 minLen = items_[g.first()].durationMs, maxLen = minLen;
        for (int i : g) {
            minLen = std::min(minLen, items_[i].durationMs);
            maxLen = std::max(maxLen, items_[i].durationMs);
        }
        const Item &k = items_[keep];
        auto *top = new QTreeWidgetItem(tree_);
        top->setFirstColumnSpanned(true);
        top->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable);
        top->setCheckState(0, Qt::Checked);
        QString head = QStringLiteral("%1 – %2   · %3").arg(k.artist.isEmpty() ? QStringLiteral("?") : k.artist, k.title)
                           .arg(TR("%1 elem").arg(g.size()));
        if (maxLen - minLen > 3000) head += TR("   · eltérő hossz: nem biztos, hogy ugyanaz");
        top->setText(0, head);
        top->setFont(0, bold);
        top->setForeground(0, theme::c("#ffd88a"));
        for (int i : g) {
            const Item &it = items_[i];
            auto *c = new QTreeWidgetItem(top);
            const bool isKeep = i == keep;
            c->setData(0, Qt::UserRole, it.id);
            c->setData(0, Qt::UserRole + 1, isKeep);
            c->setText(0, isKeep ? TR("● marad") : TR("○ törlődik"));
            c->setForeground(0, theme::c(isKeep ? "#3fb950" : "#9aa3af"));
            c->setText(1, it.artist.isEmpty() ? it.title : QStringLiteral("%1 · %2").arg(it.title, it.artist));
            c->setText(2, formatMs(it.durationMs));
            const double kb = kbps(i);
            c->setText(3, kb > 0 ? TR("~%1 kbps").arg(qRound(kb)) : QStringLiteral("–"));
            c->setText(4, TR("%1×").arg(it.playCount));
            c->setText(5, it.path);
            c->setToolTip(5, it.path);
            c->setForeground(5, theme::c("#9aa3af"));
            ++total;
        }
        top->setExpanded(true);
    }
    tree_->blockSignals(false);
    tree_->setUpdatesEnabled(true);
    summary_->setText(groups.isEmpty() ? TR("Nincs duplikátum a megadott feltételekkel.")
                                       : TR("%1 csoport · %2 elem · a megtartandó elem jelölve (alapból a jobb minőségű, "
                                            "azonosnál a többször játszott)").arg(groups.size()).arg(total));
    updateButton();
}

void DuplicatesDialog::updateButton()
{
    int remove = 0;
    for (int g = 0; g < tree_->topLevelItemCount(); ++g) {
        QTreeWidgetItem *top = tree_->topLevelItem(g);
        if (top->checkState(0) == Qt::Checked) remove += top->childCount() - 1;
    }
    merge_->setText(TR("Összevonás (%1 elem törlése)").arg(remove));
    merge_->setEnabled(remove > 0);
}

void DuplicatesDialog::mergeNow() { merge(false); }

void DuplicatesDialog::merge(bool ask)
{
    int groups = 0, remove = 0;
    for (int g = 0; g < tree_->topLevelItemCount(); ++g)
        if (tree_->topLevelItem(g)->checkState(0) == Qt::Checked) {
            ++groups;
            remove += tree_->topLevelItem(g)->childCount() - 1;
        }
    if (!remove) return;
    if (ask && QMessageBox::question(this, TR("Összevonás"),
                                     TR("%1 csoportban %2 elem törlődik a hangtárból (a fájlok a lemezen maradnak), a "
                                        "hivatkozásaik a megtartott elemre kerülnek. Ez nem vonható vissza.\n\nMehet?")
                                         .arg(groups).arg(remove),
                                     QMessageBox::Yes | QMessageBox::No, QMessageBox::No) != QMessageBox::Yes)
        return;
    int merged = 0;
    QString err;
    for (int g = 0; g < tree_->topLevelItemCount(); ++g) {
        QTreeWidgetItem *top = tree_->topLevelItem(g);
        if (top->checkState(0) != Qt::Checked) continue;
        int keep = 0;
        QVector<int> others;
        for (int i = 0; i < top->childCount(); ++i) {
            const int id = top->child(i)->data(0, Qt::UserRole).toInt();
            if (top->child(i)->data(0, Qt::UserRole + 1).toBool()) keep = id;
            else others << id;
        }
        if (keep) merged += db_->mergeItems(keep, others, &err);
        if (!err.isEmpty()) break;
    }
    if (merged) db_->notifyItemsChanged();
    emit message(err.isEmpty() ? TR("%1 duplikátum összevonva.").arg(merged)
                               : TR("%1 duplikátum összevonva; hiba: %2").arg(merged).arg(err));
    search();
}
