// A felület testreszabásának szerkesztője: a jobb oldali panel (profilok, az elemek listája pipákkal), a főablak fölötti
// réteg (jelvény minden testreszabható elemen) és az ikon/felirat párbeszédablak.
#pragma once

#include <QPointer>
#include <functional>
#include <QWidget>

class QComboBox;
class QTreeWidget;
class QTreeWidgetItem;
class QToolButton;
class QMenu;

namespace uic {

// Ikon, felirat és megjelenés egy gombhoz. true: módosult.
bool editButton(QWidget *parent, const QString &key);

// A jelvényeket festő réteg (az egérkattintásokat a kezelő eseményszűrője kezeli, ez csak rajzol).
class Overlay : public QWidget {
    Q_OBJECT
public:
    explicit Overlay(QWidget *mainWindow);

protected:
    void paintEvent(QPaintEvent *e) override;
    bool eventFilter(QObject *o, QEvent *e) override;
};

class EditorPanel : public QWidget {
    Q_OBJECT
public:
    explicit EditorPanel(QWidget *parent = nullptr);
    void rebuild();

signals:
    void done();

private:
    void refreshChecks();
    void refreshProfiles();
    QComboBox *profile_ = nullptr;
    QTreeWidget *tree_ = nullptr;
    bool filling_ = false;
};

// A profilválasztó menü (fejléc gombja, Ablakok menü): profilok, Testreszabás….
void fillProfileMenu(QMenu *menu, const std::function<void()> &customize);

} // namespace uic
