// A weboldalról érkezett számkérések listája: a stúdió Számkérések panelje és a távoli szerkesztő Kérések lapja.
#pragma once
#include <QVector>
#include <QWidget>

class QLabel;
class QTableWidget;

class RequestsPanel : public QWidget {
    Q_OBJECT
public:
    struct Request { int id = 0; QString time, artist, title, status; };       // status: mint a WebRequest-ben
    struct State { bool enabled = false, approve = false, open = false, alert = false; };
    explicit RequestsPanel(QWidget *parent = nullptr);
    void setData(const QVector<Request> &list, const State &state);
    static bool waits(const QString &status) { return status == QLatin1String("pending") || status == QLatin1String("hold"); }
signals:
    void approved(const QVector<int> &ids);
    void rejected(const QVector<int> &ids);
    void alertCleared();
private:
    QVector<int> waiting(bool selectedOnly) const;
    QTableWidget *table_;
    QLabel *info_;
    QWidget *alert_;
};
