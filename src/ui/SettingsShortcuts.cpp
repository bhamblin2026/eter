// Beállítások → Gyorsbillentyűk: minden művelet billentyűje átállítható (keresés, szűrés, ütközés-ellenőrzés,
// alaphelyzet, exportálás, importálás). A lista és a tárolás: Shortcuts.cpp.
#include "SettingsDialog.h"
#include "Shortcuts.h"
#include "Theme.h"
#include "i18n.h"

#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QStandardPaths>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>
#include <QSet>

#include <functional>
#include <memory>

namespace {

// A billentyű gombja: kattintásra rögzít (a következő lenyomott kombináció), a Következőnél és a Mikrofonnál a
// menüből egyedülálló jobb oldali módosító is választható.
class KeyButton : public QToolButton {
public:
    KeyButton(const QString &id, int flags, QWidget *parent) : QToolButton(parent), id_(id), flags_(flags)
    {
        setObjectName("shortcutKey");
        setFocusPolicy(Qt::StrongFocus);
        setToolButtonStyle(Qt::ToolButtonTextOnly);
        setMinimumWidth(150);
        setAccessibleName(TR("Billentyű"));
        connect(this, &QToolButton::clicked, this, [this] {
            if (!(flags_ & Shortcuts::SoloModifier)) {
                startCapture();
                return;
            }
            QMenu m(this);
            m.addAction(TR("Billentyű rögzítése…"), this, [this] { startCapture(); });
            m.addSeparator();
            const QString cur = Shortcuts::instance().key(id_);
            for (const char *solo : {"RightCtrl", "RightShift", "RightAlt"}) {
                const QString k = QString::fromLatin1(solo);
                QAction *a = m.addAction(Shortcuts::display(k), this, [this, k] { chosen(k); });
                a->setCheckable(true);
                a->setChecked(cur == k);
            }
            if (!(flags_ & Shortcuts::Required)) {
                m.addSeparator();
                m.addAction(TR("Nincs billentyű"), this, [this] { chosen(QString()); });
            }
            m.exec(mapToGlobal(QPoint(0, height())));
        });
    }
    std::function<void(const QString &id, const QString &key)> onChosen;
    void refresh()
    {
        if (capturing_) return;
        const QString k = Shortcuts::instance().key(id_);
        setText(k.isEmpty() ? QStringLiteral("—") : Shortcuts::display(k));
        setToolTip(TR("Kattints az átállításhoz · Esc: mégse · Backspace: törlés"));
    }

protected:
    bool event(QEvent *e) override
    {
        if (capturing_) {
            if (e->type() == QEvent::ShortcutOverride) {   // rögzítés közben a program billentyűi ne induljanak el
                e->accept();
                return true;
            }
            if (e->type() == QEvent::KeyPress) {
                auto *k = static_cast<QKeyEvent *>(e);
                if (k->key() == Qt::Key_Escape && k->modifiers() == Qt::NoModifier) {
                    stopCapture();
                } else if ((k->key() == Qt::Key_Backspace || k->key() == Qt::Key_Delete) && k->modifiers() == Qt::NoModifier) {
                    stopCapture();
                    if (!(flags_ & Shortcuts::Required)) chosen(QString());
                } else {
                    const QString key = Shortcuts::fromEvent(k);
                    if (!key.isEmpty()) {
                        stopCapture();
                        chosen(key);
                    }
                }
                return true;
            }
            if (e->type() == QEvent::KeyRelease) return true;
            if (e->type() == QEvent::FocusOut) stopCapture();
        }
        return QToolButton::event(e);
    }

private:
    void startCapture()
    {
        capturing_ = true;
        setText(TR("Nyomd le az új billentyűt…"));
        setStyleSheet(QStringLiteral("QToolButton#shortcutKey { border: 1px dashed %1; color: %2; }")
                          .arg(theme::hex("#f5a524"), theme::hex("#ffd58a")));
        theme::rawCss(this);
        setFocus(Qt::OtherFocusReason);
        grabKeyboard();
    }
    void stopCapture()
    {
        if (!capturing_) return;
        capturing_ = false;
        releaseKeyboard();
        setStyleSheet(QString());
        refresh();
    }
    void chosen(const QString &key)
    {
        if (onChosen) onChosen(id_, key);
        refresh();
    }
    QString id_;
    int flags_ = 0;
    bool capturing_ = false;
};

}   // namespace

void SettingsDialog::addShortcutsPage(QVBoxLayout *root)
{
    auto *capLabel = new QLabel(TR("GYORSBILLENTYŰK"));
    capLabel->setObjectName("caption");
    root->addWidget(capLabel);
    auto *intro = new QLabel(TR("Minden művelet billentyűje átállítható: kattints a billentyűre, és nyomd le az újat. Egy billentyű "
                                "csak egy műveleté lehet. A Következő és a Mikrofon egyedülálló jobb oldali módosítóra (jobb Ctrl, "
                                "jobb Shift, jobb Alt) is állítható. Szövegmezőben a módosító nélküli billentyűk (betűk, számok, "
                                "Szóköz) a gépelésé maradnak."));
    intro->setObjectName("small");
    intro->setWordWrap(true);
    root->addWidget(intro);

    auto *top = new QHBoxLayout;
    auto *search = new QLineEdit;
    search->setObjectName("shortcutSearch");
    search->setPlaceholderText(TR("Keresés: művelet vagy billentyű (pl. „F9”)…"));
    search->setClearButtonEnabled(true);
    top->addWidget(search, 1);
    auto *filterBox = new QWidget;
    filterBox->setObjectName("modeSwitch");
    filterBox->setAttribute(Qt::WA_StyledBackground);
    auto *fl = new QHBoxLayout(filterBox);
    fl->setContentsMargins(2, 2, 2, 2);
    fl->setSpacing(2);
    QToolButton *filters[3];
    const QString names[3] = {TR("Mind"), TR("Módosított"), TR("Nincs billentyű")};
    for (int i = 0; i < 3; ++i) {
        filters[i] = new QToolButton;
        filters[i]->setText(names[i]);
        filters[i]->setCheckable(true);
        filters[i]->setAutoExclusive(true);
        filters[i]->setFocusPolicy(Qt::NoFocus);
        fl->addWidget(filters[i]);
    }
    filters[0]->setChecked(true);
    top->addWidget(filterBox);
    root->addLayout(top);

    auto *tree = new QTreeWidget;
    tree->setObjectName("shortcutTree");
    tree->setColumnCount(3);
    tree->setHeaderLabels({TR("Művelet"), TR("Billentyű"), QString()});
    tree->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree->header()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    tree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    tree->header()->setStretchLastSection(false);
    tree->setRootIsDecorated(false);
    tree->setSelectionMode(QAbstractItemView::NoSelection);
    tree->setFocusPolicy(Qt::NoFocus);
    tree->setMinimumHeight(420);
    tree->setUniformRowHeights(true);
    root->addWidget(tree, 1);

    struct Row {
        QString id;
        QTreeWidgetItem *item;
        KeyButton *key;
        QLabel *state;
        QToolButton *reset;
    };
    auto rows = std::make_shared<QVector<Row>>();
    Shortcuts &sc = Shortcuts::instance();

    // Átállítás: ütközéskor rákérdez, áthelyezze-e (a kötelezőtől nem veheti el).
    auto choose = [this](const QString &id, const QString &key) {
        Shortcuts &s = Shortcuts::instance();
        const QString other = s.conflict(id, key);
        if (!other.isEmpty()) {
            const Shortcuts::Def od = Shortcuts::def(other);
            if (od.flags & Shortcuts::Required) {
                QMessageBox::information(this, TR("Gyorsbillentyűk"),
                                         TR("A(z) %1 billentyű ehhez kell: %2. Ennek mindig kell billentyű, ezért nem vehető el.")
                                             .arg(Shortcuts::display(key), od.label));
                return;
            }
            if (QMessageBox::question(this, TR("Gyorsbillentyűk"),
                                      TR("A(z) %1 már ehhez tartozik: %2.\n\nÁthelyezed ide? Akkor annak nem lesz billentyűje.")
                                          .arg(Shortcuts::display(key), od.label),
                                      QMessageBox::Yes | QMessageBox::No, QMessageBox::Yes) != QMessageBox::Yes)
                return;
            s.setKey(other, QString());
        }
        s.setKey(id, key);
    };

    QString group;
    QTreeWidgetItem *groupItem = nullptr;
    for (const Shortcuts::Def &d : Shortcuts::defs()) {
        if (d.group != group) {
            group = d.group;
            groupItem = new QTreeWidgetItem(tree, {d.group.toUpper()});
            groupItem->setFirstColumnSpanned(true);
            QFont f = groupItem->font(0);
            f.setBold(true);
            f.setPointSizeF(std::max(7.0, f.pointSizeF() * 0.85));
            groupItem->setFont(0, f);
            groupItem->setForeground(0, theme::muted);
            groupItem->setFlags(Qt::ItemIsEnabled);
        }
        auto *item = new QTreeWidgetItem(tree, {d.label});
        item->setData(0, Qt::UserRole, d.id);
        item->setData(0, Qt::UserRole + 1, QVariant::fromValue(static_cast<void *>(groupItem)));
        auto *key = new KeyButton(d.id, d.flags, tree);
        key->onChosen = choose;
        tree->setItemWidget(item, 1, key);
        auto *cell = new QWidget;
        auto *cl = new QHBoxLayout(cell);
        cl->setContentsMargins(6, 0, 4, 0);
        cl->setSpacing(6);
        auto *state = new QLabel;
        state->setObjectName("small");
        auto *reset = new QToolButton;
        reset->setText(QStringLiteral("↺"));
        reset->setToolTip(TR("Vissza az alapértelmezettre"));
        reset->setAccessibleName(TR("Alaphelyzet"));
        reset->setAutoRaise(true);
        reset->setFocusPolicy(Qt::NoFocus);
        const QString id = d.id;
        connect(reset, &QToolButton::clicked, this, [this, id, choose] {
            choose(id, Shortcuts::def(id).def);   // az alapérték is ütközhet (ha azóta máshová került)
        });
        cl->addWidget(state);
        cl->addWidget(reset);
        cl->addStretch(1);
        tree->setItemWidget(item, 2, cell);
        rows->push_back({d.id, item, key, state, reset});
    }

    auto applyFilter = [rows, tree, search, filters] {
        const QString q = search->text().trimmed();
        const int mode = filters[1]->isChecked() ? 1 : filters[2]->isChecked() ? 2 : 0;
        Shortcuts &s = Shortcuts::instance();
        QSet<void *> groupsShown;
        for (const Row &r : *rows) {
            const QString k = s.key(r.id);
            bool show = mode == 0 || (mode == 1 && !s.isDefault(r.id)) || (mode == 2 && k.isEmpty());
            if (show && !q.isEmpty())
                show = r.item->text(0).contains(q, Qt::CaseInsensitive) || Shortcuts::display(k).contains(q, Qt::CaseInsensitive)
                    || k.contains(q, Qt::CaseInsensitive);
            r.item->setHidden(!show);
            if (show) groupsShown.insert(r.item->data(0, Qt::UserRole + 1).value<void *>());
        }
        for (int i = 0; i < tree->topLevelItemCount(); ++i) {
            QTreeWidgetItem *it = tree->topLevelItem(i);
            if (it->data(0, Qt::UserRole).toString().isEmpty()) it->setHidden(!groupsShown.contains(static_cast<void *>(it)));
        }
    };
    auto refresh = [rows, filters, applyFilter] {
        Shortcuts &s = Shortcuts::instance();
        int modified = 0;
        for (const Row &r : *rows) {
            r.key->refresh();
            const bool def = s.isDefault(r.id);
            if (!def) ++modified;
            const QString d = Shortcuts::def(r.id).def;
            r.state->setText(def ? TR("alap") : TR("módosítva · alap: %1").arg(d.isEmpty() ? TR("nincs") : Shortcuts::display(d)));
            r.state->setStyleSheet(def ? QString() : QStringLiteral("color: %1;").arg(theme::hex("#ffd58a")));
            r.reset->setVisible(!def);
        }
        filters[1]->setText(modified ? TR("Módosított (%1)").arg(modified) : TR("Módosított"));
        applyFilter();
    };
    connect(&sc, &Shortcuts::changed, tree, refresh);
    connect(search, &QLineEdit::textChanged, this, applyFilter);
    for (QToolButton *f : filters) connect(f, &QToolButton::toggled, this, [applyFilter](bool on) { if (on) applyFilter(); });
    refresh();

    auto *bottom = new QHBoxLayout;
    auto *resetAll = new QPushButton(TR("Mind alaphelyzetbe"));
    auto *exportBtn = new QPushButton(TR("Exportálás…"));
    auto *importBtn = new QPushButton(TR("Importálás…"));
    bottom->addWidget(resetAll);
    bottom->addWidget(exportBtn);
    bottom->addWidget(importBtn);
    bottom->addStretch(1);
    root->addLayout(bottom);
    connect(resetAll, &QPushButton::clicked, this, [this] {
        if (QMessageBox::question(this, TR("Gyorsbillentyűk"), TR("Minden gyorsbillentyű visszaáll az alapértelmezettre. Folytatod?"))
            == QMessageBox::Yes)
            Shortcuts::instance().resetAll();
    });
    connect(exportBtn, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getSaveFileName(
            this, TR("Gyorsbillentyűk exportálása"),
            QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QStringLiteral("/eter-gyorsbillentyuk.json"),
            TR("Gyorsbillentyűk (*.json)"));
        if (path.isEmpty()) return;
        QString err;
        if (!Shortcuts::instance().exportTo(path, &err)) QMessageBox::warning(this, TR("Gyorsbillentyűk"), err);
    });
    connect(importBtn, &QPushButton::clicked, this, [this] {
        const QString path = QFileDialog::getOpenFileName(this, TR("Gyorsbillentyűk importálása"),
                                                          QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
                                                          TR("Gyorsbillentyűk (*.json)"));
        if (path.isEmpty()) return;
        QString err;
        if (!Shortcuts::instance().importFrom(path, &err)) QMessageBox::warning(this, TR("Gyorsbillentyűk"), err);
    });
}
