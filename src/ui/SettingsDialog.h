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
signals:
    void accessUserChanged();                        // más felhasználó van kijelölve a Felhasználók lapon
    void storageChanged();                           // a Tárhely és mappák lapon mappa változott
    void storageApplied();                           // egy másik lapon változott mappa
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
    void addConsolePage(class QVBoxLayout *root);    // Keverőpult, Ember+ (SettingsConsole.cpp)
    void addMicPage(class QVBoxLayout *root);
    void addNumbersPage(class QVBoxLayout *root);    // Számozás (SettingsNumbers.cpp)
    void addRemoteMicPage(class QVBoxLayout *root);  // Távoli mikrofon (SettingsRemoteMic.cpp)
    void addDiagPage(class QVBoxLayout *root);       // Diagnosztika (SettingsDiag.cpp)
    void addTimePage(class QVBoxLayout *root);       // Óra és időzóna (SettingsTime.cpp)
    void addUsersPage(class QVBoxLayout *root);      // Felhasználók (SettingsUsers.cpp)
    void addStationSpacePage(class QVBoxLayout *root);   // Állomás munkatere (SettingsUsers.cpp)
    void addAccessSection(class QVBoxLayout *root, const std::function<QString()> &current);  // belépés és jogok a Felhasználók lapon (SettingsAccess.cpp)
    void addBusesPage(class QVBoxLayout *root);      // Hangbuszok (SettingsBuses.cpp)
    void addStationsPage(class QVBoxLayout *root);   // Állomások (SettingsAccess.cpp)
    void addEmergencyPage(class QVBoxLayout *root);  // Vészhelyzeti műsor (SettingsEmergency.cpp)
    void addStoragePage(class QVBoxLayout *root);    // Tárhely és mappák (SettingsStorage.cpp)
    void addStationPage(class QVBoxLayout *root);    // Állomás és rendszer (SettingsStation.cpp)

    MainWindow *main_;
    QComboBox *backend_;
    static constexpr int kRows = 5;       // A, B, C lejátszó, előhallgatás, cartwall
    static int channelOf(int row);
    QComboBox *device_[kRows];
    QLabel *state_[kRows];
    QComboBox *outProc_[kRows] = {};      // kiegyenlítés a kimeneten (az előhallgatásnál nincs)
    QPushButton *eq_[kRows] = {};         // hangszínszabályzó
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
