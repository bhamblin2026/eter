#include "core/StationTime.h"
#include "SchedulerWeights.h"
#include "i18n.h"
#include "Library.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDateEdit>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QPainter>
#include <QPainterPath>
#include "Theme.h"

#include <algorithm>

namespace {

QComboBox *categoryCombo(Database *db, int current)
{
    auto *c = new QComboBox;
    c->setMinimumWidth(170);
    for (const Category &cat : db->itemCategories())
        c->addItem(swatchIcon(QColor(cat.color)), QStringLiteral("%1 (%2)").arg(cat.label()).arg(cat.branchCount), cat.id);
    c->setCurrentIndex(std::max(0, c->findData(current)));
    return c;
}

// Arányok grafikus sávja: színes szakaszok a kategóriák színével, bennük a név és a százalék (ha elfér).
class ProportionBar : public QWidget {
public:
    struct Seg { QString label; QColor color; double frac; };
    explicit ProportionBar(QWidget *parent = nullptr) : QWidget(parent)
    {
        setMinimumHeight(30);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }
    void setSegments(const QVector<Seg> &s)
    {
        segs_ = s;
        QStringList tip;
        for (const Seg &g : segs_) tip << QStringLiteral("%1: %2%").arg(g.label).arg(g.frac * 100, 0, 'f', 1);
        setToolTip(tip.join(QLatin1Char('\n')));
        update();
    }
protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
        QPainterPath clip;
        clip.addRoundedRect(r, 5, 5);
        p.setClipPath(clip);
        p.fillRect(r, theme::c("#121418"));
        double x = r.left();
        double total = 0;
        for (const Seg &g : segs_) total += std::max(0.0, g.frac);
        if (total <= 0) total = 1;
        for (int i = 0; i < segs_.size(); ++i) {
            const Seg &g = segs_[i];
            const double w = r.width() * std::max(0.0, g.frac) / total;
            if (w <= 0) continue;
            const QRectF seg(x, r.top(), i + 1 == segs_.size() ? r.right() - x : w, r.height());
            p.fillRect(seg, g.color);
            if (i > 0) {
                p.setPen(QPen(theme::c("#121418"), 2));
                p.drawLine(QPointF(x, r.top()), QPointF(x, r.bottom()));
            }
            const QColor fg = g.color.lightnessF() > 0.6 ? QColor(20, 22, 26) : QColor(245, 246, 248);
            p.setPen(fg);
            const QString full = QStringLiteral("%1 %2%").arg(g.label).arg(qRound(g.frac / total * 100));
            const QString pct = QStringLiteral("%1%").arg(qRound(g.frac / total * 100));
            const QFontMetrics fm(font());
            const QString text = fm.horizontalAdvance(full) + 10 <= seg.width() ? full
                               : fm.horizontalAdvance(pct) + 6 <= seg.width() ? pct : QString();
            if (!text.isEmpty()) p.drawText(seg, Qt::AlignCenter, text);
            x += w;
        }
        p.setClipping(false);
        p.setPen(QPen(theme::c("#30353e"), 1));
        p.setBrush(Qt::NoBrush);
        p.drawRoundedRect(r, 5, 5);
    }
private:
    QVector<Seg> segs_;
};

QColor categoryColor(Database *db, int id)
{
    for (const Category &c : db->itemCategories())
        if (c.id == id) return QColor(c.color);
    return QColor(QStringLiteral("#5cb0ff"));
}

QString categoryName(Database *db, int id)
{
    for (const Category &c : db->itemCategories())
        if (c.id == id) return c.name;
    return QString();
}

QString mdText(const QDate &d) { return d.toString(QStringLiteral("MM-dd")); }
QDate mdDate(const QString &md, const QDate &fallback)
{
    const QStringList p = md.split(QLatin1Char('-'));
    if (p.size() != 2) return fallback;
    const QDate d(2000, p[0].toInt(), p[1].toInt());      // a 2000 szökőév: február 29. is választható
    return d.isValid() ? d : fallback;
}

} // namespace

QString weightsSummary(Database *db, const QVector<QPair<int, int>> &weights)
{
    QString out;
    const QVector<Category> cats = db->itemCategories();
    for (const auto &w : weights) {
        QString name;
        for (const Category &c : cats)
            if (c.id == w.first) name = c.name;
        if (name.isEmpty()) continue;
        out += (out.isEmpty() ? QString() : QStringLiteral(" · ")) + QStringLiteral("%1% %2").arg(w.second).arg(name);
    }
    return out;
}

bool editSlotWeights(QWidget *parent, Database *db, QVector<QPair<int, int>> &weights, int &primary)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(TR("Arányok a nyíláson"));
    dlg.setMinimumWidth(520);
    auto *root = new QVBoxLayout(&dlg);
    auto *info = new QLabel(TR("A nyílás minden eleme a felsorolt kategóriák egyikéből jön, a megadott arányban. Ha egy "
                               "kategóriából elfogy a választható szám, a súlya arányosan a többire kerül."));
    info->setWordWrap(true);
    info->setObjectName("small");
    root->addWidget(info);

    auto *rows = new QVBoxLayout;
    rows->setSpacing(6);
    root->addLayout(rows);
    struct Row { QWidget *w; QComboBox *cat; QSpinBox *pct; };
    QVector<Row> list;
    auto *sum = new QLabel;
    auto *bar = new ProportionBar;
    auto *ok = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);

    auto refresh = [&] {
        int total = 0;
        for (const Row &r : list) total += r.pct->value();
        QVector<ProportionBar::Seg> segs;
        for (const Row &r : list) {
            const int id = r.cat->currentData().toInt();
            segs.push_back({categoryName(db, id), categoryColor(db, id), double(r.pct->value())});
        }
        bar->setSegments(segs);
        const bool good = list.size() < 2 || total == 100;
        sum->setText(list.size() < 2 ? TR("Egy kategória: nincs súlyozás.") : total != 100 ? TR("Összesen: %1% – 100% kell").arg(total) : TR("Összesen: %1%").arg(total));
        sum->setStyleSheet(good ? QString() : QStringLiteral("color: #ff8f85;"));
        ok->button(QDialogButtonBox::Ok)->setEnabled(good);
    };
    auto addRow = [&](int cat, int pct) {
        auto *w = new QWidget;
        auto *h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        auto *c = categoryCombo(db, cat);
        c->setAccessibleName(TR("Kategória"));
        auto *p = new QSpinBox;
        p->setRange(1, 100);
        p->setSuffix(QStringLiteral(" %"));
        p->setValue(pct);
        p->setAccessibleName(TR("Arány"));
        auto *del = new QPushButton(QStringLiteral("✕"));
        del->setAccessibleName(TR("Sor törlése"));
        del->setFixedWidth(34);
        h->addWidget(c, 1);
        h->addWidget(p);
        h->addWidget(del);
        rows->addWidget(w);
        list.push_back({w, c, p});
        QObject::connect(p, &QSpinBox::valueChanged, &dlg, [&] { refresh(); });
        QObject::connect(c, &QComboBox::activated, &dlg, [&] { refresh(); });
        QObject::connect(del, &QPushButton::clicked, &dlg, [&, w] {
            for (int i = 0; i < list.size(); ++i)
                if (list[i].w == w) { list.removeAt(i); break; }
            w->deleteLater();
            refresh();
        });
        refresh();
    };
    auto equalize = [&] {
        if (list.isEmpty()) return;
        const int n = int(list.size());
        for (int i = 0; i < n; ++i) list[i].pct->setValue(100 / n + (i < 100 % n ? 1 : 0));   // az összeg pontosan 100
        refresh();
    };
    auto normalize = [&] {
        int total = 0;
        for (const Row &r : list) total += r.pct->value();
        if (list.isEmpty() || total <= 0) return;
        int given = 0;
        for (int i = 0; i < list.size(); ++i) {
            const int v = i + 1 == list.size() ? std::max(1, 100 - given) : std::max(1, list[i].pct->value() * 100 / total);
            list[i].pct->setValue(v);
            given += v;
        }
        refresh();
    };

    if (weights.isEmpty()) addRow(primary, 100);
    else
        for (const auto &w : weights) addRow(w.first, w.second);

    auto *tools = new QHBoxLayout;
    auto *add = new QPushButton(TR("+ Kategória"));
    auto *eq = new QPushButton(TR("Egyenlő arányok"));
    auto *norm = new QPushButton(TR("Összeg 100%-ra"));
    norm->setToolTip(TR("A megadott arányokat 100%-ra skálázza"));
    tools->addWidget(add);
    tools->addWidget(eq);
    tools->addWidget(norm);
    tools->addStretch(1);
    root->addLayout(tools);
    root->addWidget(bar);
    root->addWidget(sum);
    root->addWidget(ok);
    QObject::connect(add, &QPushButton::clicked, &dlg, [&] {
        const QVector<Category> cats = db->itemCategories();
        int next = cats.isEmpty() ? 0 : cats.first().id;
        for (const Category &c : cats) {                       // az első még nem szereplő kategória
            bool used = false;
            for (const Row &r : list) used = used || r.cat->currentData().toInt() == c.id;
            if (!used) { next = c.id; break; }
        }
        addRow(next, 1);
        equalize();
    });
    QObject::connect(eq, &QPushButton::clicked, &dlg, equalize);
    QObject::connect(norm, &QPushButton::clicked, &dlg, normalize);
    QObject::connect(ok, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(ok, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    refresh();
    if (dlg.exec() != QDialog::Accepted) return false;

    QVector<QPair<int, int>> out;
    QSet<int> seen;
    for (const Row &r : list) {
        const int cat = r.cat->currentData().toInt();
        if (!cat) continue;
        if (seen.contains(cat)) {                               // ugyanaz a kategória kétszer: az arányok összeadódnak
            for (auto &o : out)
                if (o.first == cat) o.second = std::min(100, o.second + r.pct->value());
            continue;
        }
        seen.insert(cat);
        out.push_back({cat, r.pct->value()});
    }
    if (out.size() < 2) {
        weights.clear();
        if (!out.isEmpty()) primary = out.first().first;
    } else {
        weights = out;
        primary = out.first().first;
    }
    return true;
}

bool editClockInjects(QWidget *parent, Database *db, int clockId)
{
    QDialog dlg(parent);
    dlg.setWindowTitle(TR("Beszórás az órasémában"));
    dlg.setMinimumWidth(640);
    auto *root = new QVBoxLayout(&dlg);
    auto *info = new QLabel(TR("A séma minden zenei eleménél külön „dobunk”: a megadott eséllyel a rendes szám helyett a "
                               "másodlagos kategória egy eleme kerül be (az óra hossza nem változik). Az időablak évente "
                               "ismétlődik; üresen a szabály mindig él. Például: karácsonyi, 15%, december 1. – december 26."));
    info->setWordWrap(true);
    info->setObjectName("small");
    root->addWidget(info);
    auto *rows = new QVBoxLayout;
    rows->setSpacing(6);
    root->addLayout(rows);
    struct Row { QWidget *w; QComboBox *cat; QSpinBox *pct; QCheckBox *win; QDateEdit *from, *to; };
    QVector<Row> list;
    // A sáv: a zenei elemek várható megoszlása. A szabályok sorban dobnak (az első találat nyer), így a második szabály
    // tényleges aránya kisebb a beállítottnál, ha az első is él. A ma nem élő szabályok kimaradnak belőle.
    auto *bar = new ProportionBar;
    auto *barNote = new QLabel;
    barNote->setObjectName("small");
    barNote->setWordWrap(true);
    auto updateBar = [&] {
        const QDate today = eter::today();
        QVector<ProportionBar::Seg> segs;
        double rest = 1.0;
        int off = 0;
        QStringList parts;
        for (const Row &r : list) {
            ClockInject c;
            if (r.win->isChecked()) {
                c.fromMd = mdText(r.from->date());
                c.toMd = mdText(r.to->date());
            }
            if (!c.activeOn(today)) { ++off; continue; }
            const double share = rest * r.pct->value() / 100.0;
            rest -= share;
            const int id = r.cat->currentData().toInt();
            segs.push_back({categoryName(db, id), categoryColor(db, id), share});
        }
        segs.prepend({TR("Rendes műsor"), theme::c("#3a4150"), rest});
        bar->setSegments(segs);
        barNote->setText(off ? TR("Várható megoszlás ma; %1 szabály időablaka ma nem él, ezért nem látszik.").arg(off)
                             : TR("Várható megoszlás ma a zenei elemek között."));
    };
    auto addRow = [&](const ClockInject &r) {
        auto *w = new QWidget;
        auto *h = new QHBoxLayout(w);
        h->setContentsMargins(0, 0, 0, 0);
        auto *c = categoryCombo(db, r.categoryId);
        c->setAccessibleName(TR("Másodlagos kategória"));
        auto *p = new QSpinBox;
        p->setRange(1, 100);
        p->setSuffix(QStringLiteral(" %"));
        p->setValue(r.percent);
        p->setAccessibleName(TR("Esély"));
        auto *win = new QCheckBox(TR("időablak"));
        const bool hasWin = !r.fromMd.isEmpty() || !r.toMd.isEmpty();
        win->setChecked(hasWin);
        auto *from = new QDateEdit(mdDate(r.fromMd, QDate(2000, 12, 1)));
        auto *to = new QDateEdit(mdDate(r.toMd, QDate(2000, 12, 26)));
        for (QDateEdit *d : {from, to}) {
            d->setDisplayFormat(QStringLiteral("MMM d."));
            d->setCalendarPopup(true);
            d->setEnabled(hasWin);
        }
        from->setAccessibleName(TR("Időablak kezdete"));
        to->setAccessibleName(TR("Időablak vége"));
        auto *del = new QPushButton(QStringLiteral("✕"));
        del->setAccessibleName(TR("Szabály törlése"));
        del->setFixedWidth(34);
        h->addWidget(c, 1);
        h->addWidget(p);
        h->addWidget(win);
        h->addWidget(from);
        h->addWidget(new QLabel(QStringLiteral("–")));
        h->addWidget(to);
        h->addWidget(del);
        rows->addWidget(w);
        list.push_back({w, c, p, win, from, to});
        QObject::connect(p, &QSpinBox::valueChanged, &dlg, [&] { updateBar(); });
        QObject::connect(c, &QComboBox::activated, &dlg, [&] { updateBar(); });
        QObject::connect(win, &QCheckBox::toggled, &dlg, [&] { updateBar(); });
        QObject::connect(from, &QDateEdit::dateChanged, &dlg, [&] { updateBar(); });
        QObject::connect(to, &QDateEdit::dateChanged, &dlg, [&] { updateBar(); });
        QObject::connect(win, &QCheckBox::toggled, from, &QWidget::setEnabled);
        QObject::connect(win, &QCheckBox::toggled, to, &QWidget::setEnabled);
        QObject::connect(del, &QPushButton::clicked, &dlg, [&, w] {
            for (int i = 0; i < list.size(); ++i)
                if (list[i].w == w) { list.removeAt(i); break; }
            w->deleteLater();
            updateBar();
        });
        updateBar();
    };
    root->addWidget(bar);
    root->addWidget(barNote);
    for (const ClockInject &r : db->clockInjects(clockId)) addRow(r);
    updateBar();

    auto *add = new QPushButton(TR("+ Szabály"));
    QObject::connect(add, &QPushButton::clicked, &dlg, [&] {
        ClockInject r;
        const QVector<Category> cats = db->itemCategories();
        r.categoryId = cats.isEmpty() ? 0 : cats.first().id;
        r.percent = 15;
        addRow(r);
    });
    auto *ok = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    QObject::connect(ok, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(ok, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    auto *bottom = new QHBoxLayout;
    bottom->addWidget(add);
    bottom->addStretch(1);
    bottom->addWidget(ok);
    root->addLayout(bottom);
    if (dlg.exec() != QDialog::Accepted) return false;

    QVector<ClockInject> out;
    for (const Row &r : list) {
        ClockInject c;
        c.categoryId = r.cat->currentData().toInt();
        c.percent = r.pct->value();
        if (r.win->isChecked()) {
            c.fromMd = mdText(r.from->date());
            c.toMd = mdText(r.to->date());
        }
        out.push_back(c);
    }
    db->setClockInjects(clockId, out);
    return true;
}
