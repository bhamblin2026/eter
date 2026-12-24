// Produkció és hangtár: elemek törlése, mentése egy csomagba, csomag beolvasása és küldés másik Éternek.
#pragma once
#include "core/ItemPackage.h"
#include "net/ItemSender.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QRadioButton;
class QSpinBox;

// A lejárt elemek törlése magától. Az adatbázisban van: minden gépen ugyanaz, és az adatbázist író gép végzi.
struct EraseRule {
    bool on = false, trash = false;
    int days = 30;
    static EraseRule load(Database *db);
    static void save(Database *db, const EraseRule &r);
};

namespace libtrash {
struct Result { int removed = 0, trashed = 0, kept = 0; QStringList fileProblems; };
// Törlés a hangtárból; trash: a hangfájl a Kukába kerül. Ami nem törölhető (playlistben van, kampány része), az marad.
Result run(Database *db, const QVector<int> &ids, bool trash);
QVector<int> expired(Database *db, int days);            // ennyi nappal ezelőtt lejárt elemek
}

class EraseDialog : public QDialog {
    Q_OBJECT
public:
    EraseDialog(Database *db, const QVector<int> &ids, QWidget *parent = nullptr);
    QVector<int> allowed() const { return allowed_; }
    bool trash() const;
    QString blockedTextForTest() const;
private:
    Database *db_;
    QVector<int> allowed_;
    QRadioButton *both_ = nullptr;
    QLabel *blocked_ = nullptr;
};

class PackageSaveDialog : public QDialog {
    Q_OBJECT
public:
    PackageSaveDialog(Database *db, const QVector<int> &ids, QWidget *parent = nullptr);
    void startForTest(const QString &folder, const QString &name);
signals:
    void message(const QString &text);
protected:
    void reject() override;
private:
    void start();
    QVector<itempack::Worker::Entry> entries_;
    itempack::Worker *worker_;
    QLineEdit *folder_, *name_;
    QProgressBar *bar_;
    QLabel *status_;
    QPushButton *ok_, *cancel_;
};

class PackageReadDialog : public QDialog {
    Q_OBJECT
public:
    PackageReadDialog(Database *db, const QString &file, QWidget *parent = nullptr);
    bool valid() const { return valid_; }
    QString error() const { return error_; }
    void startForTest(const QString &folder, int conflict);
signals:
    void message(const QString &text);
    void imported(const QVector<int> &ids);
protected:
    void reject() override;
private:
    void start();
    Database *db_;
    QString file_, error_;
    bool valid_ = false;
    itempack::Worker *worker_;
    QLineEdit *folder_ = nullptr;
    QComboBox *category_ = nullptr;
    QRadioButton *how_[3] = {};
    QProgressBar *bar_ = nullptr;
    QLabel *status_ = nullptr;
    QPushButton *ok_ = nullptr, *cancel_ = nullptr;
};

class SendDialog : public QDialog {
    Q_OBJECT
public:
    SendDialog(Database *db, const QVector<int> &ids, QWidget *parent = nullptr);
    void startForTest(const ItemSender::Target &t, const QString &password, int conflict);
    QString statusForTest() const;
signals:
    void message(const QString &text);
protected:
    void reject() override;
private:
    void editTarget(bool fresh);
    void fillTargets(int select);
    void connectNow(const QString &password = {});
    void sendNow();
    void updateUi();
    ItemSender *sender_;
    QVector<ItemSender::Target> targets_;
    QVector<itempack::Worker::Entry> entries_;
    QComboBox *where_, *category_;
    QRadioButton *how_[3];
    QProgressBar *bar_;
    QLabel *link_, *status_, *amount_;
    QPushButton *edit_, *remove_, *ok_, *cancel_;
    int results_[5] = {};
    QStringList problems_;
    bool done_ = false, connecting_ = false;
    int autoStart_ = -1;                              // teszt: csatlakozás után azonnal küld
};
