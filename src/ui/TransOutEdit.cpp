#include "ui/TransOutEdit.h"

#include "i18n.h"

#include <QComboBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QLabel>

ClockTrans categoryOwnTrans(Database *db, int categoryId)
{
    if (categoryId <= 0) return {};
    return ClockTrans::fromString(db->setting(QStringLiteral("trans_cat_%1").arg(categoryId)));
}

// Az érvényes kilépés: a kategóriáé, ennek híján a legközelebbi szülőé (alkategóriák öröklése).
ClockTrans categoryTrans(Database *db, int categoryId)
{
    const QHash<int, int> parents = categoryId > 0 ? db->categoryParents() : QHash<int, int>();
    for (int c = categoryId, guard = 0; c > 0 && guard < 64; c = parents.value(c), ++guard) {
        const ClockTrans t = categoryOwnTrans(db, c);
        if (!t.isAuto()) return t;
    }
    return {};
}

bool categoryNoStretch(Database *db, int categoryId)
{
    const QHash<int, int> parents = categoryId > 0 ? db->categoryParents() : QHash<int, int>();
    for (int c = categoryId, guard = 0; c > 0 && guard < 64; c = parents.value(c), ++guard)
        if (categoryOwnTrans(db, c).noStretch) return true;
    return false;
}

void setCategoryTrans(Database *db, int categoryId, const ClockTrans &trans)
{
    if (categoryId <= 0) return;
    ClockTrans t = trans;
    t.in = QStringLiteral("auto");
    db->setSetting(QStringLiteral("trans_cat_%1").arg(categoryId), t.toString());
}

TransOutEdit::TransOutEdit(const QString &autoText, QWidget *parent) : QWidget(parent)
{
    auto *h = new QHBoxLayout(this);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(8);
    mode_ = new QComboBox;
    mode_->addItem(autoText, QStringLiteral("auto"));
    mode_->addItem(TR("Utána, átfedés nélkül"), QStringLiteral("after"));
    mode_->addItem(TR("A következő szám intrójára"), QStringLiteral("intro"));
    mode_->setToolTip(TR("Hogyan jön utána a következő elem. „A következő szám intrójára”: a következő szám az elem alatt "
                         "indul, és az elem a szám intróján szól (sweeper, jingle). Csak akkor, ha a számnak van jelölt intrója, "
                         "és az elem belefér; különben átfedés nélkül követi. Az óraséma és a Mix editor beállítása ennél erősebb. Ha egy rövid elemnek (legfeljebb 30 mp) saját outro jelölője van, az érvényes."));
    align_ = new QComboBox;
    align_->addItem(TR("ott ér véget, ahol az intró"), 0);
    align_->addItem(TR("a számmal együtt indul"), 1);
    duck_ = new QDoubleSpinBox;
    duck_->setRange(-30, 0);
    duck_->setDecimals(0);
    duck_->setSuffix(TR(" dB"));
    duck_->setValue(-6);
    duck_->setToolTip(TR("Ennyivel halkabban indul a szám az elem alatt (0: nem halkul)"));
    duckLabel_ = new QLabel(TR("a szám alatta"));
    h->addWidget(mode_);
    h->addWidget(align_);
    h->addWidget(duckLabel_);
    h->addWidget(duck_);
    h->addStretch(1);
    connect(mode_, &QComboBox::activated, this, [this] { updateEnabled(); emit changed(); });
    connect(align_, &QComboBox::activated, this, &TransOutEdit::changed);
    connect(duck_, &QDoubleSpinBox::valueChanged, this, &TransOutEdit::changed);
    updateEnabled();
}

void TransOutEdit::setTrans(const ClockTrans &t)
{
    const QSignalBlocker b1(mode_), b2(align_), b3(duck_);
    mode_->setCurrentIndex(std::max(0, mode_->findData(t.out)));
    align_->setCurrentIndex(t.align == 1 ? 1 : 0);
    duck_->setValue(t.duckDb);
    updateEnabled();
}

ClockTrans TransOutEdit::trans() const
{
    ClockTrans t;
    t.out = mode_->currentData().toString();
    t.align = align_->currentData().toInt();
    t.duckDb = duck_->value();
    return t;
}

void TransOutEdit::updateEnabled()
{
    const bool intro = mode_->currentData().toString() == QLatin1String("intro");
    align_->setVisible(intro);
    duck_->setVisible(intro);
    duckLabel_->setVisible(intro);
}
