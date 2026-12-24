#include "SystemPage.h"
#include "Theme.h"
#include "i18n.h"

#include <QFrame>
#include <QGridLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QScrollArea>
#include <QTimer>
#include <QVBoxLayout>

namespace {
QFrame *box(const QString &title, QVBoxLayout *&v)
{
    auto *f = new QFrame;
    f->setObjectName("panel");
    v = new QVBoxLayout(f);
    v->setContentsMargins(16, 12, 16, 12);
    v->setSpacing(8);
    auto *c = new QLabel(title);
    c->setObjectName("caption");
    v->addWidget(c);
    return f;
}
QColor levelColor(SystemLine::Level l)
{
    return l == SystemLine::Ok ? theme::green : l == SystemLine::Warn ? theme::amber : l == SystemLine::Error ? theme::red : theme::muted;
}
}

SystemPage::SystemPage(const SystemBackend &b, QWidget *parent) : QWidget(parent), b_(b)
{
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    auto *area = new QScrollArea;
    area->setWidgetResizable(true);
    area->setFrameShape(QFrame::NoFrame);
    outer->addWidget(area);
    auto *inner = new QWidget;
    area->setWidget(inner);
    auto *cols = new QHBoxLayout(inner);
    cols->setContentsMargins(0, 0, 0, 0);
    cols->setSpacing(10);
    auto *left = new QVBoxLayout, *right = new QVBoxLayout;
    left->setSpacing(10);
    right->setSpacing(10);
    cols->addLayout(left, 1);
    cols->addLayout(right, 1);

    QVBoxLayout *v = nullptr;
    left->addWidget(box(TR("RENDSZERÁLLAPOT"), v));
    status_ = new QGridLayout;
    v->addLayout(status_);
    left->addWidget(box(TR("HANGESZKÖZÖK"), v));
    devices_ = new QGridLayout;
    v->addLayout(devices_);
    left->addStretch(1);
    for (QGridLayout *g : {status_, devices_}) {
        g->setHorizontalSpacing(10);
        g->setVerticalSpacing(6);
        g->setColumnStretch(2, 1);
    }

    right->addWidget(box(TR("MUNKATEREK"), v));
    spaces_ = new QListWidget;
    spaces_->setObjectName("workspaceList");
    spaces_->setAccessibleName(TR("Munkaterek"));
    spaces_->setDragDropMode(QAbstractItemView::InternalMove);
    spaces_->setDefaultDropAction(Qt::MoveAction);
    spaces_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    v->addWidget(spaces_);
    auto *hint = new QLabel(TR("A pipa: látszik-e a felső sávban. Húzással rendezhető. A kikapcsolt lap a háttérben tovább működik, és a "
                               "Parancskeresőből (Ctrl+K) elérhető."));
    hint->setObjectName("small");
    hint->setWordWrap(true);
    v->addWidget(hint);
    connect(spaces_, &QListWidget::itemChanged, this, [this] { storeSpaces(); });
    connect(spaces_->model(), &QAbstractItemModel::rowsMoved, this, [this] { QTimer::singleShot(0, this, [this] { storeSpaces(); }); });

    right->addWidget(box(TR("PROGRAM"), v));
    auto *g = new QGridLayout;
    g->setSpacing(8);
    int n = 0;
    for (const auto &[text, fn] : b_.actions) {
        auto *btn = new QPushButton(text);
        connect(btn, &QPushButton::clicked, this, [fn] { fn(); });
        g->addWidget(btn, n / 2, n % 2);
        ++n;
    }
    v->addLayout(g);
    footer_ = new QLabel;
    footer_->setObjectName("small");
    footer_->setWordWrap(true);
    footer_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(footer_);
    right->addStretch(1);

    timer_ = new QTimer(this);
    timer_->setInterval(2000);
    connect(timer_, &QTimer::timeout, this, &SystemPage::refresh);
}

void SystemPage::showEvent(QShowEvent *e)
{
    QWidget::showEvent(e);
    reloadSpaces();
    refresh();
    timer_->start();
}

void SystemPage::hideEvent(QHideEvent *e)
{
    timer_->stop();
    QWidget::hideEvent(e);
}

void SystemPage::fill(QGridLayout *g, QVector<Slot> &rows, const QVector<SystemLine> &lines)
{
    const bool st = g == status_;
    while (rows.size() < lines.size()) {
        const int r = int(rows.size());
        Slot s;
        s.dot = new QLabel(QStringLiteral("●"));
        s.name = new QLabel;
        QFont f = s.name->font();
        f.setBold(true);
        s.name->setFont(f);
        s.text = new QLabel;
        s.text->setWordWrap(true);
        s.btn = new QPushButton;
        g->addWidget(s.dot, r, 0);
        g->addWidget(s.name, r, 1);
        g->addWidget(s.text, r, 2);
        g->addWidget(s.btn, r, 3);
        connect(s.btn, &QPushButton::clicked, this, [this, st, r] {
            const auto &ls = st ? statusLines_ : deviceLines_;
            if (r < ls.size() && ls[r].action) ls[r].action();
        });
        rows.push_back(s);
    }
    for (int r = 0; r < rows.size(); ++r) {
        const bool on = r < lines.size();
        for (QWidget *w : {static_cast<QWidget *>(rows[r].dot), static_cast<QWidget *>(rows[r].name), static_cast<QWidget *>(rows[r].text)}) w->setVisible(on);
        rows[r].btn->setVisible(on && !lines[r].button.isEmpty());
        if (!on) continue;
        const QString css = QStringLiteral("color: %1;").arg(levelColor(lines[r].level).name());
        if (rows[r].dot->styleSheet() != css) {
            rows[r].dot->setStyleSheet(css);
            theme::rawCss(rows[r].dot);
        }
        rows[r].dot->setAccessibleName(lines[r].level == SystemLine::Ok ? TR("rendben") : lines[r].level == SystemLine::Off ? TR("kikapcsolva") : TR("figyelmet igényel"));
        rows[r].name->setText(lines[r].name);
        rows[r].text->setText(lines[r].text);
        rows[r].btn->setText(lines[r].button);
    }
}

void SystemPage::refresh()
{
    statusLines_ = b_.status();
    deviceLines_ = b_.devices();
    fill(status_, statusRows_, statusLines_);
    fill(devices_, deviceRows_, deviceLines_);
    footer_->setText(b_.footer());
}

void SystemPage::reloadSpaces()
{
    loading_ = true;
    spaces_->clear();
    for (const SystemBackend::Space &s : b_.spaces()) {
        auto *it = new QListWidgetItem(s.note.isEmpty() ? s.label : QStringLiteral("%1   –   %2").arg(s.label, s.note));
        it->setData(Qt::UserRole, s.key);
        Qt::ItemFlags f = Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled;
        if (!s.fixed) f |= Qt::ItemIsUserCheckable;
        it->setFlags(f);
        it->setCheckState(s.on ? Qt::Checked : Qt::Unchecked);
        it->setSizeHint(QSize(0, 30));
        spaces_->addItem(it);
    }
    spaces_->setFixedHeight(30 * spaces_->count() + 6);
    loading_ = false;
}

void SystemPage::storeSpaces()
{
    if (loading_) return;
    QStringList order, off;
    for (int i = 0; i < spaces_->count(); ++i) {
        const QString k = spaces_->item(i)->data(Qt::UserRole).toString();
        order << k;
        if (spaces_->item(i)->checkState() != Qt::Checked) off << k;
    }
    b_.setSpaces(order, off);
}

QStringList SystemPage::linesForTest() const
{
    QStringList out;
    for (const auto *ls : {&statusLines_, &deviceLines_})
        for (const SystemLine &l : *ls) out << QStringLiteral("[%1] %2: %3 {%4}").arg(int(l.level)).arg(l.name, l.text, l.button);
    return out;
}
