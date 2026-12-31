// Adatok keresése egy számhoz (elemszerkesztő): MusicBrainz- és Discogs-találatok; a kipipált mezők az űrlapra kerülnek.
#pragma once
#include "net/SongSearch.h"

#include <QDialog>

class QCheckBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;

struct SongData {                      // az űrlap értékei; átvételkor csak a have* szerinti mezők számítanak
    QString title, artist, album;
    int year = 0;
    QByteArray cover;                  // JPEG
    bool haveTitle = false, haveArtist = false, haveAlbum = false, haveYear = false, haveCover = false;
};

class SongSearchDialog : public QDialog {
    Q_OBJECT
public:
    SongSearchDialog(const SongData &now, qint64 durationMs, bool covers, QWidget *parent);
    SongData picked() const { return picked_; }
    static bool editDiscogsToken(QWidget *parent);       // a kulcs megadása; igaz: változott

private:
    void start();
    void addHits(int source, const QVector<SongHit> &hits, const QString &error);
    void showHit();
    void updateState();
    const SongHit *current() const;
    void fillRow(int row);
    SongSearch search_;
    SongData now_, picked_;
    qint64 durationMs_;
    QVector<SongHit> hits_;
    QString errors_[2];
    bool waiting_[2] = {false, false};
    QLineEdit *artist_, *title_;
    QPushButton *go_, *take_, *tokenBtn_;
    QTableWidget *table_;
    QCheckBox *field_[4];
    QLabel *old_[4], *new_[4];
    QCheckBox *coverUse_, *coversOn_;
    QLabel *cover_, *state_, *credit_;
    QByteArray coverData_;
    QHash<QString, QByteArray> coverCache_;              // csak amíg az ablak nyitva van
    QString coverFor_;
};
