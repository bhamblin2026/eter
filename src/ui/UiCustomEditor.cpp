#include "ui/UiCustomEditor.h"

#include "i18n.h"
#include "ui/Theme.h"
#include "ui/UiCustom.h"

#include <QButtonGroup>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImageReader>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QRadioButton>
#include <QStandardPaths>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

namespace uic {

// ---- Ikon és felirat ----

bool editButton(QWidget *parent, const QString &key)
{
    Manager &m = Manager::instance();
    Entry entry;
    for (const Entry &e : m.entries())
        if (e.key == key) entry = e;
    if (!entry.button) return false;
    const bool textual = entry.flags & Textual;
    QString spec = m.icon(key);
    int style = m.style(key);
    QDialog dlg(parent);
    dlg.setWindowTitle(TR("Elem: %1").arg(entry.label));
    auto *v = new QVBoxLayout(&dlg);
    auto *cols = new QHBoxLayout;
    auto *left = new QVBoxLayout;
    auto *cap = [](const QString &t) {
        auto *l = new QLabel(t);
        l->setObjectName("caption");
        return l;
    }(TR("BEÉPÍTETT IKONOK"));
    left->addWidget(cap);
    auto *grid = new QGridLayout;
    grid->setSpacing(6);
    auto *group = new QButtonGroup(&dlg);
    group->setExclusive(true);
    const QStringList ids = builtinIcons();
    for (int i = 0; i < ids.size(); ++i) {
        auto *b = new QToolButton;
        b->setCheckable(true);
        b->setIcon(builtinIcon(ids[i]));
        b->setIconSize(QSize(24, 24));
        b->setFixedSize(44, 44);
        b->setToolTip(builtinIconName(ids[i]));
        b->setAccessibleName(builtinIconName(ids[i]));
        b->setProperty("iconId", ids[i]);
        b->setChecked(spec == QStringLiteral("builtin:") + ids[i]);
        group->addButton(b);
        grid->addWidget(b, i / 7, i % 7);
    }
    left->addLayout(grid);
    auto *srcRow = new QHBoxLayout;
    auto *own = new QPushButton(TR("Saját kép…"));
    auto *none = new QPushButton(TR("Nincs ikon"));
    auto *orig = new QPushButton(TR("Eredeti ikon"));
    srcRow->addWidget(own);
    srcRow->addWidget(none);
    srcRow->addWidget(orig);
    srcRow->addStretch(1);
    left->addLayout(srcRow);
    QRadioButton *styleBtn[3] = {};
    QLineEdit *label = nullptr;
    if (textual) {
        left->addSpacing(6);
        left->addWidget(cap = [] {
            auto *l = new QLabel(TR("MEGJELENÉS"));
            l->setObjectName("caption");
            return l;
        }());
        const QString names[3] = {TR("Ikon és felirat"), TR("Csak ikon (a felirat buborékban)"), TR("Csak felirat")};
        auto *sg = new QButtonGroup(&dlg);
        for (int k = 0; k < 3; ++k) {
            styleBtn[k] = new QRadioButton(names[k]);
            styleBtn[k]->setChecked(k == style);
            sg->addButton(styleBtn[k], k);
            left->addWidget(styleBtn[k]);
        }
        left->addWidget(new QLabel(TR("Felirat")));
        label = new QLineEdit(m.text(key).isEmpty() ? m.defaultText(key) : m.text(key));
        label->setPlaceholderText(m.defaultText(key));
        left->addWidget(label);
    } else {
        auto *note = new QLabel(TR("Ennek a gombnak a feliratát a program állítja (például állapotot mutat), ezért csak ikont kaphat."));
        note->setWordWrap(true);
        note->setObjectName("small");
        left->addWidget(note);
    }
    left->addStretch(1);
    cols->addLayout(left, 1);
    // Előnézet
    auto *right = new QVBoxLayout;
    auto *pcap = new QLabel(TR("ELŐNÉZET"));
    pcap->setObjectName("caption");
    right->addWidget(pcap);
    auto *preview = new QPushButton;
    preview->setFocusPolicy(Qt::NoFocus);
    preview->setIconSize(QSize(18, 18));
    right->addWidget(preview, 0, Qt::AlignLeft);
    auto *hint = new QLabel(TR("A beépített ikon a téma színét veszi fel. A saját kép a profil mellé másolódik, exportáláskor vele megy."));
    hint->setWordWrap(true);
    hint->setObjectName("small");
    hint->setFixedWidth(200);
    right->addWidget(hint);
    right->addStretch(1);
    cols->addLayout(right);
    v->addLayout(cols);
    auto iconFor = [&]() -> QIcon {
        if (spec == QLatin1String("none")) return {};
        if (spec.startsWith(QLatin1String("builtin:"))) return builtinIcon(spec.mid(8));
        if (spec.startsWith(QLatin1String("file:"))) return QIcon(spec.mid(5));
        return m.defaultIcon(key);
    };
    auto update = [&] {
        const int st = textual ? (styleBtn[1]->isChecked() ? 1 : styleBtn[2]->isChecked() ? 2 : 0) : 0;
        const QIcon ic = st == 2 ? QIcon() : iconFor();
        const QString t = label ? (label->text().isEmpty() ? m.defaultText(key) : label->text()) : m.defaultText(key);
        preview->setIcon(ic);
        preview->setText(st == 1 && !ic.isNull() ? QString() : t);
    };
    QObject::connect(group, &QButtonGroup::buttonClicked, &dlg, [&](QAbstractButton *b) {
        spec = QStringLiteral("builtin:") + b->property("iconId").toString();
        update();
    });
    QObject::connect(own, &QPushButton::clicked, &dlg, [&] {
        QStringList pats;
        for (const QByteArray &f : QImageReader::supportedImageFormats())
            if (f == "png" || f == "svg" || f == "jpg" || f == "jpeg" || f == "ico" || f == "bmp" || f == "webp") pats << QStringLiteral("*.") + QString::fromLatin1(f);
        const QString file = QFileDialog::getOpenFileName(&dlg, TR("Saját ikon"), QString(), TR("Képek (%1)").arg(pats.join(QLatin1Char(' '))));
        if (file.isEmpty()) return;
        if (QIcon(file).isNull() || QImageReader(file).size().isEmpty()) {
            QMessageBox::warning(&dlg, TR("Saját ikon"), TR("Ez a kép nem olvasható."));
            return;
        }
        const QString stored = m.storeIconFile(file);
        if (stored.isEmpty()) return;
        spec = QStringLiteral("file:") + stored;
        if (group->checkedButton()) {
            group->setExclusive(false);
            group->checkedButton()->setChecked(false);
            group->setExclusive(true);
        }
        update();
    });
    auto uncheck = [&] {
        if (group->checkedButton()) {
            group->setExclusive(false);
            group->checkedButton()->setChecked(false);
            group->setExclusive(true);
        }
    };
    QObject::connect(none, &QPushButton::clicked, &dlg, [&] {
        spec = QStringLiteral("none");
        uncheck();
        update();
    });
    QObject::connect(orig, &QPushButton::clicked, &dlg, [&] {
        spec.clear();
        uncheck();
        update();
    });
    if (textual) {
        for (QRadioButton *r : styleBtn) QObject::connect(r, &QRadioButton::toggled, &dlg, [&] { update(); });
        QObject::connect(label, &QLineEdit::textChanged, &dlg, [&] { update(); });
    }
    auto *bb = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel | QDialogButtonBox::RestoreDefaults);
    bb->button(QDialogButtonBox::RestoreDefaults)->setText(TR("Eredeti visszaállítása"));
    bb->button(QDialogButtonBox::Ok)->setText(TR("Rendben"));
    bb->button(QDialogButtonBox::Cancel)->setText(TR("Mégse"));
    QObject::connect(bb, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    QObject::connect(bb, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    QObject::connect(bb->button(QDialogButtonBox::RestoreDefaults), &QPushButton::clicked, &dlg, [&] {
        spec.clear();
        uncheck();
        if (textual) {
            styleBtn[0]->setChecked(true);
            label->setText(m.defaultText(key));
        }
        update();
    });
    v->addWidget(bb);
    update();
    if (qEnvironmentVariableIsSet("ETER_UIC_SHOT")) {
        QTimer::singleShot(300, &dlg, [&dlg] {
            dlg.grab().save(qEnvironmentVariable("ETER_UIC_SHOT") + QStringLiteral("/icon-dialog.png"));
            dlg.reject();
        });
    }
    if (dlg.exec() != QDialog::Accepted) return false;
    m.setIcon(key, spec);
    if (textual) {
        m.setStyle(key, styleBtn[1]->isChecked() ? 1 : styleBtn[2]->isChecked() ? 2 : 0);
        m.setText(key, label->text().trimmed());
    }
    return true;
}

// ---- Jelvényréteg ----

Overlay::Overlay(QWidget *mainWindow) : QWidget(mainWindow)
{
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setAttribute(Qt::WA_NoSystemBackground);
    setObjectName("uiCustomOverlay");
    mainWindow->installEventFilter(this);
    setGeometry(mainWindow->rect());
    auto *t = new QTimer(this);
    t->setInterval(150);
    connect(t, &QTimer::timeout, this, [this] {
        raise();
        update();
    });
    t->start();
}

bool Overlay::eventFilter(QObject *o, QEvent *e)
{
    if (o == parent() && e->type() == QEvent::Resize) setGeometry(parentWidget()->rect());
    return QWidget::eventFilter(o, e);
}

void Overlay::paintEvent(QPaintEvent *)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    Manager &m = Manager::instance();
    QWidget *main = parentWidget();
    const QColor amber = theme::c("#f5a524"), grey = theme::c("#5b6170"), dark = theme::c("#15171b");
    QFont f = font();
    f.setPixelSize(10);
    f.setBold(true);
    p.setFont(f);
    for (const Entry &e : m.entries()) {
        const bool hidden = m.isHidden(e.key);
        for (QWidget *w : m.widgetsOf(e.key)) {
            if (!w->isVisible() || w->window() != main->window() || w->width() < 4 || w->height() < 4) continue;
            const QRect r(w->mapTo(main, QPoint(0, 0)), w->size());
            if (!rect().intersects(r)) continue;
            if (hidden) {
                p.setPen(QPen(grey, 1.2, Qt::DashLine));
                p.setBrush(Qt::NoBrush);
                p.drawRoundedRect(QRectF(r).adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
            }
            const QRectF badge(r.right() - 15, r.top() - 3, 16, 16);
            p.setPen(Qt::NoPen);
            p.setBrush(hidden ? grey : amber);
            p.drawEllipse(badge);
            p.setPen(hidden ? theme::c("#e6e8ec") : dark);
            p.drawText(badge, Qt::AlignCenter, hidden ? QStringLiteral("✕") : QStringLiteral("✓"));
        }
    }
}

// ---- Panel ----

EditorPanel::EditorPanel(QWidget *parent) : QWidget(parent)
{
    setObjectName("uiCustomPanel");
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(12, 10, 12, 10);
    v->setSpacing(8);
    auto *title = new QLabel(TR("Felület testreszabása"));
    title->setStyleSheet(QStringLiteral("font-weight: 600; font-size: 14px;"));
    v->addWidget(title);
    auto *hint = new QLabel(TR("Kattints egy elemre a főablakban, vagy pipáld ki itt, ami látszódjon. Jobb gomb egy gombon (vagy dupla "
                               "kattintás itt): ikon és felirat. Szerkesztés közben a felület gombjai nem működnek."));
    hint->setWordWrap(true);
    hint->setObjectName("small");
    v->addWidget(hint);
    auto *row = new QHBoxLayout;
    profile_ = new QComboBox;
    profile_->setObjectName("uiProfileCombo");
    profile_->setAccessibleName(TR("Profil"));
    auto *more = new QToolButton;
    more->setText(TR("Profil ▾"));
    more->setPopupMode(QToolButton::InstantPopup);
    auto *menu = new QMenu(more);
    more->setMenu(menu);
    row->addWidget(profile_, 1);
    row->addWidget(more);
    v->addLayout(row);
    tree_ = new QTreeWidget;
    tree_->setObjectName("uiCustomTree");
    tree_->setHeaderHidden(true);
    tree_->setRootIsDecorated(true);
    tree_->setUniformRowHeights(true);
    // A pipák jól látszódjanak (a sötét témában a jelöletlen négyzet különben alig látszik).
    tree_->setStyleSheet(QStringLiteral("QTreeView::indicator { width: 14px; height: 14px; border-radius: 3px; }"
                                        "QTreeView::indicator:unchecked { border: 1px solid #6b7380; background: #15171b; }"
                                        "QTreeView::indicator:checked { border: 1px solid #f5a524; background: #f5a524; }"));
    v->addWidget(tree_, 1);
    auto *foot = new QHBoxLayout;
    auto *doneBtn = new QPushButton(TR("Kész"));
    doneBtn->setProperty("accent", true);
    foot->addStretch(1);
    foot->addWidget(doneBtn);
    v->addLayout(foot);

    Manager &m = Manager::instance();
    connect(profile_, &QComboBox::activated, this, [this, &m](int i) { m.setCurrent(profile_->itemData(i).toString()); });
    connect(menu, &QMenu::aboutToShow, this, [this, menu, &m] {
        menu->clear();
        const QString cur = m.current();
        const bool builtin = cur == QLatin1String("full") || cur == QLatin1String("simple");
        menu->addAction(TR("Új profil (a mostani másolata)…"), this, [this, &m] {
            bool ok = false;
            const QString name = QInputDialog::getText(this, TR("Új profil"), TR("Név:"), QLineEdit::Normal,
                                                       TR("%1 (saját)").arg(m.profileName(m.current())), &ok).trimmed();
            if (!ok || name.isEmpty()) return;
            m.setCurrent(m.createProfile(name, m.current()));
        });
        menu->addAction(TR("Átnevezés…"), this, [this, &m] {
            bool ok = false;
            const QString name = QInputDialog::getText(this, TR("Profil átnevezése"), TR("Név:"), QLineEdit::Normal,
                                                       m.profileName(m.current()), &ok).trimmed();
            if (ok && !name.isEmpty()) m.renameProfile(m.current(), name);
        });
        menu->addAction(TR("Alaphelyzet (gyári állapot)"), this, [this, &m] {
            if (QMessageBox::question(this, TR("Alaphelyzet"), TR("A(z) „%1” profil minden módosítása elvész. Folytatod?").arg(m.profileName(m.current())))
                == QMessageBox::Yes)
                m.resetProfile(m.current());
        });
        QAction *del = menu->addAction(TR("Profil törlése"), this, [this, &m] {
            if (QMessageBox::question(this, TR("Profil törlése"), TR("Törlöd a(z) „%1” profilt?").arg(m.profileName(m.current()))) == QMessageBox::Yes)
                m.deleteProfile(m.current());
        });
        del->setEnabled(!builtin);
        menu->addSeparator();
        menu->addAction(TR("Exportálás fájlba…"), this, [this, &m] {
            const QString file = QFileDialog::getSaveFileName(this, TR("Felületprofil exportálása"),
                                                              QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QLatin1Char('/')
                                                                  + m.profileName(m.current()) + QStringLiteral(".eterui.json"),
                                                              TR("Felületprofil (*.eterui.json *.json)"));
            QString err;
            if (!file.isEmpty() && !m.exportProfile(m.current(), file, &err))
                QMessageBox::warning(this, TR("Exportálás"), TR("Nem sikerült: %1").arg(err));
        });
        menu->addAction(TR("Importálás fájlból…"), this, [this, &m] {
            const QString file = QFileDialog::getOpenFileName(this, TR("Felületprofil importálása"), QString(),
                                                              TR("Felületprofil (*.eterui.json *.json)"));
            if (file.isEmpty()) return;
            QString err;
            const QString id = m.importProfile(file, &err);
            if (id.isEmpty()) QMessageBox::warning(this, TR("Importálás"), TR("Nem sikerült: %1").arg(err));
            else m.setCurrent(id);
        });
    });
    connect(tree_, &QTreeWidget::itemChanged, this, [this, &m](QTreeWidgetItem *it, int) {
        if (filling_) return;
        const QString key = it->data(0, Qt::UserRole).toString();
        if (!key.isEmpty()) m.setHidden(key, it->checkState(0) != Qt::Checked);
    });
    connect(tree_, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *it, int) {
        const QString key = it->data(0, Qt::UserRole).toString();
        if (!key.isEmpty()) editButton(this, key);
    });
    connect(doneBtn, &QPushButton::clicked, this, &EditorPanel::done);
    connect(&m, &Manager::changed, this, [this] {
        if (tree_->topLevelItemCount() == 0) rebuild();
        else refreshChecks();
    });
    connect(&m, &Manager::profileChanged, this, [this] {
        refreshProfiles();
        refreshChecks();
    });
    rebuild();
}

void EditorPanel::refreshProfiles()
{
    Manager &m = Manager::instance();
    profile_->blockSignals(true);
    profile_->clear();
    for (const QString &id : m.profiles()) profile_->addItem(m.profileName(id), id);
    profile_->setCurrentIndex(profile_->findData(m.current()));
    profile_->blockSignals(false);
}

void EditorPanel::rebuild()
{
    Manager &m = Manager::instance();
    refreshProfiles();
    filling_ = true;
    tree_->clear();
    QHash<QString, QTreeWidgetItem *> groups;
    for (const Entry &e : m.entries()) {
        QTreeWidgetItem *g = groups.value(e.group);
        if (!g) {
            g = new QTreeWidgetItem(tree_, {e.group});
            QFont f = g->font(0);
            f.setBold(true);
            g->setFont(0, f);
            g->setFlags(Qt::ItemIsEnabled);
            g->setExpanded(true);
            groups.insert(e.group, g);
        }
        auto *it = new QTreeWidgetItem(g, {e.label});
        it->setData(0, Qt::UserRole, e.key);
        it->setFlags(Qt::ItemIsEnabled | Qt::ItemIsUserCheckable | Qt::ItemIsSelectable);
        it->setCheckState(0, m.isHidden(e.key) ? Qt::Unchecked : Qt::Checked);
        if (e.button) it->setToolTip(0, TR("Dupla kattintás: ikon és felirat"));
    }
    tree_->expandAll();
    filling_ = false;
}

void EditorPanel::refreshChecks()
{
    Manager &m = Manager::instance();
    int count = 0;
    for (int g = 0; g < tree_->topLevelItemCount(); ++g) count += tree_->topLevelItem(g)->childCount();
    if (count != m.entries().size()) {
        rebuild();
        return;
    }
    filling_ = true;
    for (int g = 0; g < tree_->topLevelItemCount(); ++g) {
        QTreeWidgetItem *gi = tree_->topLevelItem(g);
        for (int c = 0; c < gi->childCount(); ++c) {
            QTreeWidgetItem *it = gi->child(c);
            it->setCheckState(0, m.isHidden(it->data(0, Qt::UserRole).toString()) ? Qt::Unchecked : Qt::Checked);
        }
    }
    filling_ = false;
}

void fillProfileMenu(QMenu *menu, const std::function<void()> &customize)
{
    Manager &m = Manager::instance();
    menu->clear();
    for (const QString &id : m.profiles()) {
        QAction *a = menu->addAction(m.profileName(id), &m, [id] { Manager::instance().setCurrent(id); });
        a->setCheckable(true);
        a->setChecked(id == m.current());
    }
    menu->addSeparator();
    menu->addAction(TR("Felület testreszabása…"), menu, customize);
}

} // namespace uic
