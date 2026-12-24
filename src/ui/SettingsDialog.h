#pragma once
#include <functional>
#include <QDialog>

class QComboBox;
class QLabel;
class QPushButton;
class MainWindow;

// Hangbeállítások. Minden változtatás azonnal érvénybe lép; a szóló
// csatorna kimenete és a hangrendszer lejátszás közben nem váltható.
class SettingsDialog : public QDialog {
    Q_OBJECT
public:
    explicit SettingsDialog(MainWindow *main);
    bool showPage(const QString &title);    // a lap kiválasztása a nevével (a bal oldali listában)

private:
    void reload();
    void addExternalPage(class QVBoxLayout *root);
    void addWatchPage(class QVBoxLayout *root);
    void addWebhooksPage(class QVBoxLayout *root);   // Webhookok (SettingsWebhooks.cpp)
    void addRemoteControlPage(class QVBoxLayout *root);   // Távoli vezérlés (SettingsRemoteControl.cpp)
    void addPresenterPage(class QVBoxLayout *root, class Database *db);   // Műsorvezetői nézet (SettingsPresenter.cpp)
    void addShortcutsPage(class QVBoxLayout *root);   // Gyorsbillentyűk (SettingsShortcuts.cpp)
    void addMicPage(class QVBoxLayout *root);
    void addRemoteMicPage(class QVBoxLayout *root);  // Távoli mikrofon (SettingsRemoteMic.cpp)
    void addDiagPage(class QVBoxLayout *root);       // Diagnosztika (SettingsDiag.cpp)
    void addTimePage(class QVBoxLayout *root);       // Óra és időzóna (SettingsTime.cpp)
    void addStationPage(class QVBoxLayout *root);    // Állomás és rendszer (SettingsStation.cpp)

    MainWindow *main_;
    QComboBox *backend_;
    static constexpr int kRows = 5;       // A, B, C lejátszó, előhallgatás, cartwall
    static int channelOf(int row);
    QComboBox *device_[kRows];
    QLabel *state_[kRows];
    QComboBox *outProc_[kRows] = {};      // kiegyenlítés a kimeneten (az előhallgatásnál nincs)
    QPushButton *test_[kRows];
    QLabel *count_;
    QLabel *remoteState_ = nullptr;
    std::function<void()> refillUsers_;
};

// Új eszköz párosítása (SettingsRemoteControl.cpp). micUrl: a távoli mikrofon oldala; ilyenkor QR-kód is látszik.
class RemoteControl;
QDialog *makePairDialog(RemoteControl *rc, QWidget *parent, int rights, const QString &micUrl = QString());
QPixmap qrPixmap(const QString &text, int pixels);

// Hibajelentés készítése (.zip a naplókkal; SettingsDiag.cpp). A Beállítások → Diagnosztika lapról és a Súgó menüből.
void showDiagReport(QWidget *parent, MainWindow *mw);
