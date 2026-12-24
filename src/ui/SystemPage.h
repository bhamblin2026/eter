// Rendszer munkatér: egy oldalon az állomás állapota (lejátszás, adatbázis, hangtár, ütemező, stream, rögzítés, tartalék
// gép, távvezérlés), a hangeszközök tesztgombbal, a munkaterek (lapok) láthatósága és sorrendje, és a program műveletei.
// Az adatokat a főablak adja; az oldal csak akkor kérdez, amikor látszik.
#pragma once
#include <QString>
#include <QVector>
#include <QWidget>
#include <functional>

class QGridLayout;
class QLabel;
class QListWidget;
class QTimer;

struct SystemLine {
    enum Level { Ok, Warn, Error, Off } level = Ok;
    QString name, text, button;
    std::function<void()> action;
};

struct SystemBackend {
    std::function<QVector<SystemLine>()> status, devices;
    std::function<QString()> footer;
    QVector<std::pair<QString, std::function<void()>>> actions;
    struct Space { QString key, label, note; bool on = true, fixed = false; };
    std::function<QVector<Space>()> spaces;
    std::function<void(const QStringList &order, const QStringList &off)> setSpaces;
};

class SystemPage : public QWidget {
    Q_OBJECT
public:
    explicit SystemPage(const SystemBackend &b, QWidget *parent = nullptr);
    void refresh();
    void reloadSpaces();
    QStringList linesForTest() const;

protected:
    void showEvent(QShowEvent *) override;
    void hideEvent(QHideEvent *) override;

private:
    struct Slot { QLabel *dot, *name, *text; class QPushButton *btn; };
    void fill(QGridLayout *g, QVector<Slot> &rows, const QVector<SystemLine> &lines);
    void storeSpaces();
    SystemBackend b_;
    QGridLayout *status_ = nullptr, *devices_ = nullptr;
    QVector<Slot> statusRows_, deviceRows_;
    QVector<SystemLine> statusLines_, deviceLines_;
    QListWidget *spaces_ = nullptr;
    QLabel *footer_ = nullptr;
    QTimer *timer_ = nullptr;
    bool loading_ = false;
};
