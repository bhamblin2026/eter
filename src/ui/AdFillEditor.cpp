#include "ui/AdFillEditor.h"

#include "i18n.h"

#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

AdFillEditor::AdFillEditor(Database *db, std::function<void()> changed, QWidget *parent) : QWidget(parent), db_(db), changed_(std::move(changed))
{
    setObjectName("adFill");
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);      // a görgethető oldalon nem nyomódhat össze
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 0);
    v->setSpacing(6);
    auto *grid = new QGridLayout;
    target_ = new QSpinBox;
    target_->setObjectName("adTarget");
    target_->setRange(0, 1800);
    target_->setSuffix(TR(" mp"));
    target_->setSpecialValueText(TR("nincs"));
    tolerance_ = new QSpinBox;
    tolerance_->setObjectName("adTolerance");
    tolerance_->setRange(0, 120);
    tolerance_->setSuffix(TR(" mp"));
    auto label = [](const QString &t, QWidget *buddy) {
        auto *l = new QLabel(t);
        l->setObjectName("small");
        l->setBuddy(buddy);
        return l;
    };
    grid->addWidget(label(TR("Célhossz"), target_), 0, 0);
    grid->addWidget(label(TR("Tűrés"), tolerance_), 0, 1);
    grid->addWidget(target_, 1, 0);
    grid->addWidget(tolerance_, 1, 1);
    v->addLayout(grid);
    const QString hint = TR("A blokk hosszába a nyitó és a záró elem nem számít bele. A playlist fejléce a célhossznál rövidebb blokkot "
                            "alultöltöttnek, a legnagyobb hossznál hosszabbat túltöltöttnek jelzi.");
    target_->setToolTip(hint);
    tolerance_->setToolTip(hint);
    fill_ = new QCheckBox(TR("Automatikus feltöltés a célhosszig"));
    fill_->setObjectName("adFillOn");
    fill_->setToolTip(TR("A reklámok elosztása után a források elemeivel tölti ki a hiányzó időt. A töltelék nem reklámadás: nem kerül a "
                         "riportba, és fizetett spot nem marad ki miatta. Reklám nélküli blokk üres marad."));
    v->addWidget(fill_);
    auto *posRow = new QHBoxLayout;
    pos_ = new QComboBox;
    pos_->setObjectName("adFillPos");
    pos_->addItems({TR("a reklámok után, a zárás előtt"), TR("az intró után, a reklámok előtt"), TR("a reklámok között elosztva")});
    posRow->addWidget(label(TR("Töltelék helye"), pos_));
    posRow->addWidget(pos_, 1);
    v->addLayout(posRow);
    v->addWidget(label(TR("Források fontossági sorrendben (amíg az elsőből fér elem, onnan válogat)"), nullptr));
    list_ = new QListWidget;
    list_->setObjectName("adFillList");
    list_->setFixedHeight(84);
    v->addWidget(list_);
    auto *row = new QHBoxLayout;
    add_ = new QPushButton(TR("Kategória hozzáadása…"));
    add_->setObjectName("adFillAdd");
    up_ = new QPushButton(QStringLiteral("↑"));
    up_->setToolTip(TR("Előrébb"));
    up_->setAccessibleName(TR("Előrébb"));
    down_ = new QPushButton(QStringLiteral("↓"));
    down_->setToolTip(TR("Hátrébb"));
    down_->setAccessibleName(TR("Hátrébb"));
    remove_ = new QPushButton(TR("Eltávolítás"));
    row->addWidget(add_);
    row->addWidget(up_);
    row->addWidget(down_);
    row->addWidget(remove_);
    row->addStretch(1);
    v->addLayout(row);
    auto *per = new QHBoxLayout;
    perBlock_ = new QSpinBox;
    perBlock_->setObjectName("adFillPer");
    perBlock_->setRange(0, 30);
    perBlock_->setSpecialValueText(TR("nincs határ"));
    per->addWidget(label(TR("A kijelölt forrásból blokkonként legfeljebb"), perBlock_));
    per->addWidget(perBlock_);
    per->addStretch(1);
    v->addLayout(per);

    connect(target_, &QSpinBox::valueChanged, this, [this] { changedNow(); });
    connect(tolerance_, &QSpinBox::valueChanged, this, [this] { changedNow(); });
    connect(fill_, &QCheckBox::toggled, this, [this] { updateButtons(); changedNow(); });
    connect(pos_, &QComboBox::currentIndexChanged, this, [this] { changedNow(); });
    connect(list_, &QListWidget::currentRowChanged, this, [this] { updateButtons(); });
    connect(add_, &QPushButton::clicked, this, [this] {
        QMenu m(this);
        for (const Category &c : db_->categories()) {
            QAction *a = m.addAction(c.label(), this, [this, id = c.id] { addSource(id); });
            for (const AdFill &f : std::as_const(sources_))
                if (f.categoryId == c.id) a->setEnabled(false);
        }
        m.exec(add_->mapToGlobal(QPoint(0, add_->height())));
    });
    auto move = [this](int by) {
        const int i = list_->currentRow(), j = i + by;
        if (i < 0 || j < 0 || j >= sources_.size()) return;
        sources_.swapItemsAt(i, j);
        refreshList(j);
        changedNow();
    };
    connect(up_, &QPushButton::clicked, this, [move] { move(-1); });
    connect(down_, &QPushButton::clicked, this, [move] { move(1); });
    connect(remove_, &QPushButton::clicked, this, [this] {
        const int i = list_->currentRow();
        if (i < 0 || i >= sources_.size()) return;
        sources_.removeAt(i);
        refreshList(std::min<int>(i, int(sources_.size()) - 1));
        changedNow();
    });
    connect(perBlock_, &QSpinBox::valueChanged, this, [this](int n) {
        const int i = list_->currentRow();
        if (loading_ || i < 0 || i >= sources_.size()) return;
        sources_[i].maxPerBlock = n;
        refreshList(i);
        changedNow();
    });
}

void AdFillEditor::changedNow()
{
    if (!loading_ && changed_) changed_();
}

void AdFillEditor::addSource(int categoryId)
{
    sources_.push_back(AdFill{categoryId, 0});
    refreshList(int(sources_.size()) - 1);
    changedNow();
}

void AdFillEditor::refreshList(int select)
{
    const bool was = loading_;
    loading_ = true;
    {
        const QSignalBlocker b(list_);
        list_->clear();
        const QVector<Category> cats = db_->categories();
        for (int i = 0; i < sources_.size(); ++i) {
            QString name = TR("(törölt kategória)");
            for (const Category &c : cats)
                if (c.id == sources_[i].categoryId) name = c.label();
            list_->addItem(QStringLiteral("%1. %2%3").arg(i + 1).arg(name, sources_[i].maxPerBlock
                                                                   ? QStringLiteral("  ·  ") + TR("legfeljebb %1").arg(sources_[i].maxPerBlock)
                                                                   : QString()));
        }
        list_->setCurrentRow(select);
    }
    updateButtons();
    loading_ = was;
}

void AdFillEditor::updateButtons()
{
    const bool on = fill_->isChecked();
    const int i = list_->currentRow(), n = list_->count();
    pos_->setEnabled(on);
    list_->setEnabled(on);
    add_->setEnabled(on);
    up_->setEnabled(on && i > 0);
    down_->setEnabled(on && i >= 0 && i < n - 1);
    remove_->setEnabled(on && i >= 0);
    perBlock_->setEnabled(on && i >= 0);
    const QSignalBlocker b(perBlock_);
    perBlock_->setValue(i >= 0 && i < sources_.size() ? sources_[i].maxPerBlock : 0);
}

void AdFillEditor::load(const AdGroup &g)
{
    loading_ = true;
    target_->setValue(g.targetS);
    tolerance_->setValue(g.toleranceS);
    fill_->setChecked(g.fill);
    pos_->setCurrentIndex(std::clamp(g.fillPos, 0, 2));
    sources_ = AdFill::parse(g.fillSources);
    refreshList(sources_.isEmpty() ? -1 : 0);
    loading_ = false;
}

void AdFillEditor::store(AdGroup &g) const
{
    g.targetS = target_->value();
    g.toleranceS = tolerance_->value();
    g.fill = fill_->isChecked();
    g.fillPos = pos_->currentIndex();
    g.fillSources = AdFill::write(sources_);
}
