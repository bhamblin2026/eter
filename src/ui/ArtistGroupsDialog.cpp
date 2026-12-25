#include "ArtistGroupsDialog.h"

#include "core/ArtistSplit.h"
#include "db/Database.h"
#include "i18n.h"

#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTextBlock>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>

static QString mbBase() { return qEnvironmentVariable("ETER_MB_URL", QStringLiteral("https://musicbrainz.org/ws/2/")); }

ArtistGroupsDialog::ArtistGroupsDialog(Database *db, QWidget *parent) : QDialog(parent), db_(db)
{
    setWindowTitle(TR("Előadócsoportok – Éter"));
    resize(640, 460);
    auto *v = new QVBoxLayout(this);
    auto *help = new QLabel(TR("Egy sor egy csoport: a nevek „;”-vel elválasztva, például „Queen; Freddie Mercury; Brian May”. "
                               "Egy csoport minden neve ugyanannak az előadónak számít, így a zenekar és a tagjai szólóban nem "
                               "szólnak egymás után az „Előadó újra” időn belül. A nevek kis- és nagybetűre nem érzékenyek. "
                               "A „#” kezdetű sor megjegyzés."));
    help->setWordWrap(true);
    help->setObjectName("small");
    v->addWidget(help);
    edit_ = new QPlainTextEdit;
    edit_->setObjectName("artistGroupsText");
    edit_->setPlainText(db_->setting("artist_groups", ""));
    edit_->setPlaceholderText(TR("Queen; Freddie Mercury; Brian May; Roger Taylor"));
    v->addWidget(edit_, 1);
    auto *row = new QHBoxLayout;
    suggest_ = new QPushButton(TR("Javaslat a MusicBrainzből"));
    suggest_->setToolTip(TR("A kurzor sorának első neve alapján megkeresi a zenekar tagjait (vagy az előadó zenekarait), és a "
                            "hiányzó neveket a sor végére írja. Csak erre a gombra küld kérést az internetre; a javaslatot "
                            "érdemes átnézni."));
    row->addWidget(suggest_);
    info_ = new QLabel;
    info_->setObjectName("small");
    row->addWidget(info_, 1);
    v->addLayout(row);
    status_ = new QLabel;
    status_->setObjectName("small");
    status_->setWordWrap(true);
    v->addWidget(status_);
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    v->addWidget(bb);
    connect(bb, &QDialogButtonBox::accepted, this, [this] { save(); accept(); });
    connect(bb, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(suggest_, &QPushButton::clicked, this, &ArtistGroupsDialog::suggest);
    connect(edit_, &QPlainTextEdit::textChanged, this, &ArtistGroupsDialog::updateInfo);
    updateInfo();
}

void ArtistGroupsDialog::updateInfo()
{
    const QVector<QStringList> g = artists::parseGroups(edit_->toPlainText());
    int names = 0;
    for (const QStringList &x : g) names += x.size();
    info_->setText(TR("%1 csoport, %2 név").arg(g.size()).arg(names));
}

void ArtistGroupsDialog::save()
{
    db_->setSetting("artist_groups", edit_->toPlainText().trimmed());
}

void ArtistGroupsDialog::setTextForTest(const QString &t) { edit_->setPlainText(t); }
QString ArtistGroupsDialog::textForTest() const { return edit_->toPlainText(); }
QString ArtistGroupsDialog::statusForTest() const { return status_->text(); }

QString ArtistGroupsDialog::pickArtistId(const QByteArray &json, const QString &name)
{
    const QJsonArray arr = QJsonDocument::fromJson(json).object().value(QStringLiteral("artists")).toArray();
    const QString want = name.simplified().toLower();
    QString best;
    int bestScore = -1;
    for (const QJsonValue &x : arr) {
        const QJsonObject a = x.toObject();
        const int score = a.value(QStringLiteral("score")).toInt();
        const bool same = a.value(QStringLiteral("name")).toString().simplified().toLower() == want;
        // Csak az azonos nevű, vagy a nagyon biztos találat kell: a zenekarnevek könnyen összetéveszthetők.
        if (!(same || score >= 98)) continue;
        const int s = score + (same ? 1000 : 0);
        if (s > bestScore) {
            bestScore = s;
            best = a.value(QStringLiteral("id")).toString();
        }
    }
    return best;
}

QStringList ArtistGroupsDialog::memberNames(const QByteArray &json)
{
    QStringList out;
    for (const QJsonValue &x : QJsonDocument::fromJson(json).object().value(QStringLiteral("relations")).toArray()) {
        const QJsonObject r = x.toObject();
        if (r.value(QStringLiteral("type")).toString() != QLatin1String("member of band")) continue;
        // A lezárt tagság (ended) is számít: a volt tag szólóban is a zenekarhoz tartozik.
        const QString n = r.value(QStringLiteral("artist")).toObject().value(QStringLiteral("name")).toString().simplified();
        if (!n.isEmpty() && !out.contains(n, Qt::CaseInsensitive)) out << n;
    }
    return out;
}

void ArtistGroupsDialog::get(const QString &path, const std::function<void(const QByteArray &)> &then)
{
    QNetworkRequest req{QUrl(mbBase() + path)};
    req.setHeader(QNetworkRequest::UserAgentHeader,
                  QStringLiteral("Eter/%1 ( https://eter.co.hu )").arg(QCoreApplication::applicationVersion()));
    req.setRawHeader("Accept", "application/json");
    req.setTransferTimeout(20000);
    QNetworkReply *r = nam_.get(req);
    reply_ = r;
    connect(r, &QNetworkReply::finished, this, [this, r, then] {
        r->deleteLater();
        if (r->error() != QNetworkReply::NoError) {
            status_->setText(TR("A MusicBrainz nem érhető el: %1").arg(r->errorString()));
            suggest_->setEnabled(true);
            return;
        }
        then(r->readAll());
    });
}

void ArtistGroupsDialog::addNames(int line, const QStringList &names)
{
    QTextBlock b = edit_->document()->findBlockByNumber(line);
    if (!b.isValid()) return;
    QStringList have = b.text().split(QLatin1Char(';'), Qt::SkipEmptyParts);
    for (QString &h : have) h = h.simplified();
    QStringList added;
    for (const QString &n : names)
        if (!have.contains(n, Qt::CaseInsensitive)) { have << n; added << n; }
    if (added.isEmpty()) {
        status_->setText(TR("A MusicBrainz nem ismer további tagot ehhez a sorhoz."));
        return;
    }
    QTextCursor c(b);
    c.select(QTextCursor::LineUnderCursor);
    c.insertText(have.join(QStringLiteral("; ")));
    status_->setText(TR("Hozzáadva: %1. Nézd át a javaslatot, és töröld, ami nem odavaló.").arg(added.join(QStringLiteral(", "))));
}

void ArtistGroupsDialog::suggest()
{
    line_ = edit_->textCursor().blockNumber();
    const QString text = edit_->document()->findBlockByNumber(line_).text();
    const QString name = text.split(QLatin1Char(';'), Qt::SkipEmptyParts).value(0).simplified();
    if (name.isEmpty() || name.startsWith(QLatin1Char('#'))) {
        status_->setText(TR("Írd be a zenekar vagy az előadó nevét a sor elejére, és tedd a kurzort a sorba."));
        return;
    }
    suggest_->setEnabled(false);
    status_->setText(TR("Keresés a MusicBrainzben: %1…").arg(name));
    QUrlQuery q;
    q.addQueryItem(QStringLiteral("query"), QStringLiteral("artist:\"%1\"").arg(name));
    q.addQueryItem(QStringLiteral("limit"), QStringLiteral("5"));
    q.addQueryItem(QStringLiteral("fmt"), QStringLiteral("json"));
    get(QStringLiteral("artist/?") + q.toString(QUrl::FullyEncoded), [this, name](const QByteArray &data) {
        const QString id = pickArtistId(data, name);
        if (id.isEmpty()) {
            status_->setText(TR("A MusicBrainzben nincs egyértelműen ilyen nevű előadó: %1").arg(name));
            suggest_->setEnabled(true);
            return;
        }
        // A MusicBrainz másodpercenként legfeljebb egy kérést enged.
        QTimer::singleShot(1100, this, [this, id] {
            get(QStringLiteral("artist/%1?inc=artist-rels&fmt=json").arg(id), [this](const QByteArray &d) {
                addNames(line_, memberNames(d));
                suggest_->setEnabled(true);
            });
        });
    });
}
