#include "SongSearchDialog.h"

#include "Theme.h"
#include "core/CoverArt.h"
#include "i18n.h"

#include <QCheckBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPixmap>
#include <QPushButton>
#include <QSettings>
#include <QTableWidget>
#include <QVBoxLayout>

static QString lengthText(qint64 ms) { return ms > 0 ? QStringLiteral("%1:%2").arg(ms / 60000).arg(ms / 1000 % 60, 2, 10, QLatin1Char('0')) : QString(); }

bool SongSearchDialog::editDiscogsToken(QWidget *parent)
{
    bool ok = false;
    const QString before = SongSearch::token();
    const QString t = QInputDialog::getText(parent, TR("Discogs-kulcs"),
                                            TR("Személyes hozzáférési kulcs. Ingyenes: discogs.com → Settings → Developers → Generate new token.\n"
                                               "Ezen a gépen tárolja a program, titkosítva. Üresen: a Discogsban nem keres."),
                                            QLineEdit::Password, before, &ok);
    if (!ok || t.trimmed() == before) return false;
    SongSearch::setToken(t);
    return true;
}

SongSearchDialog::SongSearchDialog(const SongData &now, qint64 durationMs, bool covers, QWidget *parent)
    : QDialog(parent), now_(now), durationMs_(durationMs)
{
    setObjectName("songSearch");
    setWindowTitle(TR("Adatok keresése"));
    resize(900, 640);
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(18, 16, 18, 14);
    root->setSpacing(10);

    auto *top = new QHBoxLayout;
    artist_ = new QLineEdit(now.artist);
    artist_->setObjectName("searchArtist");
    title_ = new QLineEdit(now.title);
    title_->setObjectName("searchTitle");
    go_ = new QPushButton(TR("Keresés"));
    go_->setObjectName("searchGo");
    go_->setDefault(true);
    auto label = [](const QString &text, QWidget *buddy) {
        auto *l = new QLabel(text);
        l->setBuddy(buddy);
        return l;
    };
    top->addWidget(label(TR("Előadó"), artist_));
    top->addWidget(artist_, 1);
    top->addSpacing(6);
    top->addWidget(label(TR("Cím"), title_));
    top->addWidget(title_, 1);
    top->addWidget(go_);
    root->addLayout(top);

    auto *stateRow = new QHBoxLayout;
    state_ = new QLabel;
    state_->setObjectName("small");
    state_->setWordWrap(true);
    tokenBtn_ = new QPushButton;
    tokenBtn_->setAutoDefault(false);
    stateRow->addWidget(state_, 1);
    stateRow->addWidget(tokenBtn_, 0, Qt::AlignTop);
    root->addLayout(stateRow);

    table_ = new QTableWidget(0, 7);
    table_->setObjectName("searchHits");
    table_->setHorizontalHeaderLabels({TR("Forrás"), TR("Cím"), TR("Előadó"), TR("Album"), TR("Év"), TR("Kiadó, hordozó"), TR("Hossz")});
    table_->verticalHeader()->setVisible(false);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::SingleSelection);
    table_->setWordWrap(false);
    table_->setAccessibleName(TR("Találatok"));
    for (int c = 0; c < 7; ++c) table_->horizontalHeader()->setSectionResizeMode(c, c == 1 || c == 2 || c == 3 || c == 5 ? QHeaderView::Stretch : QHeaderView::ResizeToContents);
    theme::stripeTable(table_);
    root->addWidget(table_, 1);

    auto *bottom = new QHBoxLayout;
    bottom->setSpacing(18);
    auto *grid = new QGridLayout;
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(6);
    const QString heads[3] = {TR("Átvesz"), TR("Az űrlapon"), TR("A találatban")};
    for (int c = 0; c < 3; ++c) {
        auto *h = new QLabel(heads[c]);
        h->setObjectName("small");
        grid->addWidget(h, 0, c);
    }
    const QString names[4] = {TR("Cím"), TR("Előadó"), TR("Album"), TR("Év")};
    const QString cur[4] = {now.title, now.artist, now.album, now.year ? QString::number(now.year) : QString()};
    for (int i = 0; i < 4; ++i) {
        field_[i] = new QCheckBox(names[i]);
        field_[i]->setObjectName(QStringLiteral("searchField%1").arg(i));
        old_[i] = new QLabel(cur[i].isEmpty() ? QStringLiteral("–") : cur[i]);
        new_[i] = new QLabel;
        for (QLabel *l : {old_[i], new_[i]}) {
            l->setTextFormat(Qt::PlainText);
            l->setWordWrap(true);
        }
        grid->addWidget(field_[i], i + 1, 0, Qt::AlignTop);
        grid->addWidget(old_[i], i + 1, 1);
        grid->addWidget(new_[i], i + 1, 2);
        connect(field_[i], &QCheckBox::toggled, this, &SongSearchDialog::updateState);
    }
    grid->setColumnStretch(1, 1);
    grid->setColumnStretch(2, 1);
    grid->setRowStretch(5, 1);
    bottom->addLayout(grid, 1);
    auto *coverCol = new QVBoxLayout;
    cover_ = new QLabel;
    cover_->setFixedSize(132, 132);
    cover_->setAlignment(Qt::AlignCenter);
    cover_->setWordWrap(true);
    cover_->setFrameShape(QFrame::StyledPanel);
    cover_->setObjectName("small");
    cover_->setAccessibleName(TR("Borító"));
    coverUse_ = new QCheckBox(TR("Borító átvétele"));
    coverUse_->setObjectName("searchCoverUse");
    connect(coverUse_, &QCheckBox::toggled, this, &SongSearchDialog::updateState);
    coverCol->addWidget(cover_);
    coverCol->addWidget(coverUse_);
    coverCol->addStretch(1);
    bottom->addLayout(coverCol);
    root->addLayout(bottom);

    credit_ = new QLabel;
    credit_->setObjectName("searchCredit");
    credit_->setOpenExternalLinks(true);
    credit_->setTextFormat(Qt::RichText);
    root->addWidget(credit_);

    coversOn_ = new QCheckBox(TR("Borítók letöltése a Cover Art Archive-ból (a képek a jogtulajdonosokéi, a felhasználásukért az állomás felel)"));
    coversOn_->setObjectName("searchCovers");
    coversOn_->setChecked(covers && QSettings().value(QStringLiteral("songsearch/covers"), false).toBool());
    root->addWidget(coversOn_);
    for (QWidget *w : {static_cast<QWidget *>(cover_), static_cast<QWidget *>(coverUse_), static_cast<QWidget *>(coversOn_)}) w->setVisible(covers);
    connect(coversOn_, &QCheckBox::toggled, this, [this](bool on) {
        QSettings().setValue(QStringLiteral("songsearch/covers"), on);
        showHit();
    });

    // A Discogs feltételei szerint kötelező, angolul.
    auto *legal = new QLabel(QStringLiteral("This application uses Discogs’ API but is not affiliated with, sponsored or endorsed by Discogs. "
                                            "“Discogs” is a trademark of Zink Media, LLC."));
    legal->setObjectName("small");
    legal->setWordWrap(true);
    root->addWidget(legal);

    auto *buttons = new QHBoxLayout;
    auto *close = new QPushButton(TR("Mégse"));
    close->setAutoDefault(false);
    take_ = new QPushButton(TR("Kijelöltek átvétele"));
    take_->setObjectName("searchTake");
    take_->setProperty("accent", true);
    take_->setAutoDefault(false);
    take_->setToolTip(TR("A kipipált adatok az űrlapra kerülnek; az elemszerkesztő Mentés gombja írja őket az adatbázisba."));
    buttons->addStretch(1);
    buttons->addWidget(close);
    buttons->addWidget(take_);
    root->addLayout(buttons);

    connect(close, &QPushButton::clicked, this, &QDialog::reject);
    connect(go_, &QPushButton::clicked, this, &SongSearchDialog::start);
    connect(tokenBtn_, &QPushButton::clicked, this, [this] {
        if (editDiscogsToken(this)) start();
    });
    connect(table_, &QTableWidget::itemSelectionChanged, this, &SongSearchDialog::showHit);
    connect(&search_, &SongSearch::found, this, &SongSearchDialog::addHits);
    connect(&search_, &SongSearch::detailed, this, [this](const SongHit &h) {
        for (int i = 0; i < hits_.size(); ++i)
            if (hits_[i].source == h.source && hits_[i].release == h.release) {
                hits_[i] = h;
                fillRow(i);
                if (i == table_->currentRow()) showHit();
            }
    });
    connect(&search_, &SongSearch::coverReady, this, [this](const QString &id, const QByteArray &data, const QString &err) {
        QImage img;
        const QByteArray jpg = !data.isEmpty() && img.loadFromData(data) ? cover::toJpeg(img) : QByteArray();
        if (err.isEmpty() && !jpg.isEmpty()) coverCache_.insert(id, jpg);
        if (id != coverFor_) return;
        if (jpg.isEmpty()) {
            cover_->setText(err.isEmpty() ? TR("a kép nem olvasható") : err);
            return;
        }
        showHit();
    });
    connect(take_, &QPushButton::clicked, this, [this] {
        const SongHit *h = current();
        if (!h) return;
        picked_ = {};
        picked_.title = h->title;
        picked_.artist = h->artist;
        picked_.album = h->album;
        picked_.year = h->year;
        picked_.haveTitle = field_[0]->isChecked();
        picked_.haveArtist = field_[1]->isChecked();
        picked_.haveAlbum = field_[2]->isChecked();
        picked_.haveYear = field_[3]->isChecked();
        picked_.haveCover = coverUse_->isChecked() && !coverData_.isEmpty();
        if (picked_.haveCover) picked_.cover = coverData_;
        accept();
    });
    showHit();
    start();
}

void SongSearchDialog::start()
{
    const bool key = !SongSearch::token().isEmpty();
    tokenBtn_->setText(key ? TR("Discogs-kulcs…") : TR("Discogs-kulcs megadása…"));
    hits_.clear();
    table_->setRowCount(0);
    errors_[0].clear();
    errors_[1].clear();
    if (title_->text().trimmed().isEmpty()) {
        search_.cancel();
        waiting_[0] = waiting_[1] = false;
        state_->setText(TR("A kereséshez cím kell."));
        showHit();
        return;
    }
    waiting_[SongHit::MusicBrainz] = true;
    waiting_[SongHit::Discogs] = key;
    search_.search(artist_->text(), title_->text(), durationMs_);
    showHit();
    addHits(-1, {}, {});
}

void SongSearchDialog::addHits(int source, const QVector<SongHit> &hits, const QString &error)
{
    if (source >= 0) {
        waiting_[source] = false;
        errors_[source] = error;
        // A Discogs elöl, ha előbb ért ide a másik, akkor alatta: a kijelölés ne ugorjon el.
        const bool first = hits_.isEmpty();
        for (const SongHit &h : hits) {
            hits_ << h;
            table_->insertRow(table_->rowCount());
            fillRow(table_->rowCount() - 1);
        }
        if (first && !hits_.isEmpty()) table_->selectRow(0);
    }
    QStringList s;
    static const char *names[2] = {"MusicBrainz", "Discogs"};
    for (int k = 0; k < 2; ++k) {
        int n = 0;
        for (const SongHit &h : std::as_const(hits_)) n += h.source == k;
        QString t;
        if (waiting_[k]) t = TR("keresés…");
        else if (!errors_[k].isEmpty()) t = errors_[k];
        else if (k == SongHit::Discogs && SongSearch::token().isEmpty()) t = TR("nincs kulcs, itt nem keres");
        else t = n ? TR("%1 találat").arg(n) : TR("nincs találat");
        s << QStringLiteral("%1: %2").arg(QLatin1String(names[k]), t);
    }
    state_->setText(s.join(QStringLiteral("  ·  ")));
}

const SongHit *SongSearchDialog::current() const
{
    const int r = table_->currentRow();
    return r >= 0 && r < hits_.size() && !table_->selectedItems().isEmpty() ? &hits_[r] : nullptr;
}

void SongSearchDialog::fillRow(int row)
{
    const SongHit &h = hits_[row];
    QStringList lf;
    if (!h.label.isEmpty()) lf << h.label;
    if (!h.format.isEmpty()) lf << h.format;
    const QString cells[7] = {h.source == SongHit::Discogs ? QStringLiteral("Discogs") : QStringLiteral("MusicBrainz"), h.title, h.artist, h.album,
                              h.year ? QString::number(h.year) : QString(), lf.join(QStringLiteral(" · ")), lengthText(h.lengthMs)};
    for (int c = 0; c < 7; ++c) {
        auto *it = table_->item(row, c);
        if (!it) table_->setItem(row, c, it = new QTableWidgetItem);
        it->setText(cells[c]);
        it->setToolTip(cells[c]);
    }
}

void SongSearchDialog::showHit()
{
    const SongHit *h = current();
    const QString vals[4] = {h ? h->title : QString(), h ? h->artist : QString(), h ? h->album : QString(), h && h->year ? QString::number(h->year) : QString()};
    const QString cur[4] = {now_.title, now_.artist, now_.album, now_.year ? QString::number(now_.year) : QString()};
    for (int i = 0; i < 4; ++i) {
        new_[i]->setText(vals[i].isEmpty() ? QStringLiteral("–") : vals[i]);
        field_[i]->setEnabled(!vals[i].isEmpty());
        field_[i]->setChecked(!vals[i].isEmpty() && vals[i].trimmed() != cur[i].trimmed());
    }
    credit_->setText(!h ? QString()
                     : h->source == SongHit::Discogs
                         ? QStringLiteral("<a href=\"%1\">Data provided by Discogs.</a>").arg(h->url.toHtmlEscaped())
                         : QStringLiteral("<a href=\"%1\">%2</a>").arg(h->url.toHtmlEscaped(), TR("Az adatok forrása: MusicBrainz")));
    coverData_.clear();
    cover_->clear();
    coverFor_.clear();
    if (h && h->source == SongHit::Discogs) {
        if (!h->detailed) {
            SongHit ask = *h;
            search_.details(ask);
        }
        cover_->setText(TR("a Discogs képei nem vehetők át"));
    } else if (h && !coversOn_->isChecked()) {
        cover_->setText(TR("a letöltés ki van kapcsolva"));
    } else if (h) {
        coverFor_ = h->release;
        if (const auto c = coverCache_.constFind(h->release); c != coverCache_.cend()) {
            coverData_ = *c;
            QPixmap pm;
            pm.loadFromData(coverData_);
            cover_->setPixmap(pm.scaled(cover_->size() - QSize(4, 4), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        } else {
            cover_->setText(TR("letöltés…"));
            search_.cover(h->release);
        }
    }
    coverUse_->setEnabled(!coverData_.isEmpty());
    coverUse_->setChecked(!coverData_.isEmpty() && now_.cover.isEmpty());
    updateState();
}

void SongSearchDialog::updateState()
{
    bool any = coverUse_->isChecked();
    for (QCheckBox *f : field_) any = any || f->isChecked();
    take_->setEnabled(current() && any);
}
