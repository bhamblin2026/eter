// A hangtár kategóriafája: típusok → kategóriák elemszámmal, karbantartó szűrők, mentett keresések, kikapcsolt elemek.
// A hangtár elemei egy kategóriára húzhatók: elengedve további kategóriát kapnak, Shifttel áthelyeződnek.
#pragma once
#include <QPersistentModelIndex>
#include <QTreeWidget>

class LibraryTree : public QTreeWidget {
    Q_OBJECT
public:
    enum Role { TypeRole = Qt::UserRole + 1, ValueRole };
    enum Node { NodeAll = 1, NodeKind, NodeCategory, NodeSection, NodeSmart, NodeSaved, NodeDisabled };
    explicit LibraryTree(QWidget *parent = nullptr);
    void setAcceptItems(bool on) { acceptItems_ = on; }
    // Alkategóriák: a kategória csomópontja az egész ágat mutatja (be), vagy csak a saját elemeit (ki).
    bool branchMode() const;
    void setBranchMode(bool on);

signals:
    void itemsDropped(const QVector<int> &ids, int categoryId, bool move);
    void branchModeChanged(bool on);

protected:
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dragMoveEvent(QDragMoveEvent *e) override;
    void dragLeaveEvent(QDragLeaveEvent *e) override;
    void dropEvent(QDropEvent *e) override;
    void drawRow(QPainter *p, const QStyleOptionViewItem &opt, const QModelIndex &index) const override;
    void resizeEvent(QResizeEvent *e) override;

private:
    QTreeWidgetItem *categoryAt(const QPoint &pos) const;
    void setHover(QTreeWidgetItem *node);
    QPersistentModelIndex hover_;
    bool acceptItems_ = true;
    class QCheckBox *branch_ = nullptr;
};
