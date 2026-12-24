#include "RequestsPanel.h"
#include "Theme.h"
#include "Widgets.h"
#include "i18n.h"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>

static QString statusText(const QString &s)
{
    if (s == QLatin1String("pending")) return TR("jóváhagyásra vár");
    if (s == QLatin1String("hold")) return TR("tartva (sorra vár)");
    if (s == QLatin1String("queued")) return TR("a playlistben");
    if (s == QLatin1String("played")) return TR("lejátszva");
    if (s == QLatin1String("rejected")) return TR("elutasítva");
    if (s == QLatin1String("invalid")) return TR("nem kérhető");
    if (s == QLatin1String("removed")) return TR("kivéve a playlistből");
    return s;
}

RequestsPanel::RequestsPanel(QWidget *parent) : QWidget(parent)
{
    setObjectName("requestsPanel");
    auto *v = new QVBoxLayout(this);
    v->setContentsMargins(8, 8, 8, 8);
    info_ = new QLabel;
    info_->setObjectName("requestsInfo");
    info_->setWordWrap(true);
    v->addWidget(info_);
    alert_ = new QWidget;
    alert_->setObjectName("requestsAlert");
    auto *ar = new QHBoxLayout(alert_);
    ar->setContentsMargins(0, 0, 0, 0);
    auto *alertText = new QLabel(TR("RIASZTÁS: túl sok kérés érkezett egyszerre, a feldolgozás leállt. A beérkezők jóváhagyásra várnak; törölheted a riasztást, vagy előbb elutasíthatod a feleslegeseket."));
    alertText->setWordWrap(true);
    alertText->setObjectName("requestsAlertText");
    alertText->setStyleSheet(QStringLiteral("color: %1; font-weight: 600;").arg(theme::red.name()));
    auto *alertClear = new QPushButton(TR("Riasztás törlése"));
    alertClear->setObjectName("requestsAlertClear");
    alertClear->setProperty("accent", true);
    alertClear->setToolTip(TR("A kérések feldolgozása folytatódik; a tartva várók a puffer szerint kerülnek be."));
    auto *alertRejectAll = new QPushButton(TR("Mind elutasítása"));
    alertRejectAll->setObjectName("requestsAlertRejectAll");
    alertRejectAll->setProperty("danger", true);
    alertRejectAll->setToolTip(TR("Az összes jóváhagyásra vagy sorra váró kérés elutasítása"));
    ar->addWidget(alertText, 1);
    ar->addWidget(alertRejectAll);
    ar->addWidget(alertClear);
    alert_->setVisible(false);
    v->addWidget(alert_);
    connect(alertClear, &QPushButton::clicked, this, &RequestsPanel::alertCleared);
    connect(alertRejectAll, &QPushButton::clicked, this, [this] { emit rejected(waiting(false)); });
    table_ = new QTableWidget(0, 4);
    table_->setObjectName("requestsTable");
    table_->setHorizontalHeaderLabels({TR("Idő"), TR("Előadó"), TR("Cím"), TR("Állapot")});
    table_->verticalHeader()->hide();
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setShowGrid(false);
    table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    table_->setColumnWidth(0, 70);
    table_->setColumnWidth(1, 200);
    table_->setColumnWidth(3, 150);
    makeColumnsResizable(table_, QStringLiteral("webRequests"));
    v->addWidget(table_, 1);
    auto *row = new QHBoxLayout;
    auto *ok = new QPushButton(TR("Jóváhagyás"));
    ok->setProperty("accent", true);
    auto *all = new QPushButton(TR("Mind jóváhagyása"));
    auto *no = new QPushButton(TR("Elutasítás"));
    no->setProperty("danger", true);
    row->addWidget(ok);
    row->addWidget(all);
    row->addWidget(no);
    row->addStretch(1);
    v->addLayout(row);
    connect(ok, &QPushButton::clicked, this, [this] { emit approved(waiting(true)); });
    connect(no, &QPushButton::clicked, this, [this] { emit rejected(waiting(true)); });
    connect(all, &QPushButton::clicked, this, [this] { emit approved(waiting(false)); });
}

QVector<int> RequestsPanel::waiting(bool selectedOnly) const
{
    QVector<int> ids;
    for (int r = 0; r < table_->rowCount(); ++r) {
        const QTableWidgetItem *it = table_->item(r, 0);
        if (it->data(Qt::UserRole + 1).toBool() && (!selectedOnly || table_->selectionModel()->isRowSelected(r, QModelIndex()))) ids << it->data(Qt::UserRole).toInt();
    }
    return ids;
}

void RequestsPanel::setData(const QVector<Request> &list, const State &state)
{
    QSet<int> chosen;                                  // a frissítés után is ugyanazok legyenek kijelölve
    for (const QModelIndex &i : table_->selectionModel()->selectedRows()) chosen.insert(table_->item(i.row(), 0)->data(Qt::UserRole).toInt());
    table_->setRowCount(int(list.size()));
    QItemSelection sel;
    for (int i = 0; i < list.size(); ++i) {
        const Request &r = list[i];
        const bool p = waits(r.status);
        auto *t = new QTableWidgetItem(r.time);
        t->setData(Qt::UserRole, r.id);
        t->setData(Qt::UserRole + 1, p);
        table_->setItem(i, 0, t);
        table_->setItem(i, 1, new QTableWidgetItem(r.artist));
        table_->setItem(i, 2, new QTableWidgetItem(r.title));
        auto *s = new QTableWidgetItem(statusText(r.status));
        if (p) s->setForeground(theme::amber);
        table_->setItem(i, 3, s);
        if (chosen.contains(r.id)) sel.select(table_->model()->index(i, 0), table_->model()->index(i, 3));
    }
    table_->selectionModel()->select(sel, QItemSelectionModel::ClearAndSelect);
    QString text = !state.enabled ? TR("A számkérés ki van kapcsolva (Beállítások → Weboldal).")
                   : state.approve ? TR("A kérések jóváhagyás után kerülnek a playlistbe: a most szóló elem után, a korábbi kérések alá.")
                                   : TR("A kérések magától a playlistbe kerülnek: a most szóló elem után, a korábbi kérések alá.");
    if (state.enabled) text += QLatin1Char(' ') + (state.open ? TR("Most lehet kérni.") : TR("Most nem lehet kérni."));
    info_->setText(text);
    alert_->setVisible(state.alert);
}
