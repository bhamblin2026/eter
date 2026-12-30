// A fő playlist feletti eszközsor elemei: egységes, felirat nélküli ikonok és a 0–23 órasáv.
#pragma once

#include <QIcon>
#include <QList>
#include <QSet>
#include <QString>
#include <QWidget>

class QGridLayout;
class QPushButton;

namespace plbar {

enum class Tool {
    ViewNormal, ViewCompact, ViewCards, Refresh, AutoOn, AutoOff, Home, Mic, Inbox, Insert, ToPlayer, Delete, Clear, More,
    Emergency, Adjust, Power
};

// Az ikon rajzoláskor veszi a színeket, ezért színséma-váltáskor sem kell újra beállítani.
// color: a gyári sötét téma színe (üres: alapszín); player: ToPlayer esetén a lejátszó; count: Inbox esetén a darabszám.
QIcon toolIcon(Tool tool, const char *color = nullptr, int player = 0, int count = 0);
QIcon toolIcon(Tool tool, const QColor &color);

// A gomb egységes kinézete: 36×36 px, csak ikon; a buborék: név, alatta a leírás.
void makeTool(QPushButton *b, const QIcon &icon, const QString &name, const QString &tip);

// A 0–23 órasáv, több napos playlistnél napválasztóval. A kulcsok a playlist óráinak kulcsai (ÉÉÉÉHHNN·100 + slot).
class HourBar : public QWidget {
    Q_OBJECT
public:
    explicit HourBar(QWidget *parent = nullptr);
    // keys: az órák, amelyekben van elem; viewed: a lista tetején látszó óra; air: az adásban lévő óra;
    // warn: ahol a fix időpontnál eltérés van.
    void setState(const QList<int> &keys, int viewed, int air, const QSet<int> &warn);
    int viewedKey() const { return viewed_; }
    QString reportForTest() const;
    void clickHourForTest(int hour);

signals:
    void jumpRequested(int key);

protected:
    void resizeEvent(QResizeEvent *e) override;

private:
    void arrange();
    void refresh();
    QList<int> keys_;
    QSet<int> warn_;
    int viewed_ = 0, air_ = 0, columns_ = 0;
    int target_[24] = {};                 // az óra gombja ide ugrik (0: üres)
    QPushButton *day_ = nullptr;
    QWidget *grid_ = nullptr;
    QGridLayout *gl_ = nullptr;
    QPushButton *hour_[24] = {};
};

}  // namespace plbar
