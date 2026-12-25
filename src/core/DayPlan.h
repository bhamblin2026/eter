// Egy nap playlistje adatként: a mentett változatokhoz, az összevetéshez és a log beolvasásához (felület nélkül).
#pragma once

#include <QByteArray>
#include <QDate>
#include <QMap>
#include <QString>
#include <QVector>

struct PlanRow {
    int itemId = 0;
    QString path, title, artist;
    qint64 airMs = 0;
    int fixS = -1;                  // fix kezdés az óra elejétől (mp); −1: nincs
    QString trans;                  // ClockTrans::toString()
    int group = 0;                  // a terven belüli blokk; 0: nincs
    QString groupName;
    bool overlay = false;
    qint64 overlayMs = 0;
    double overlayDb = 0;
    QString note;
    bool parked = false;
    int lock = 0;                   // 1: elem, 2: sorrend
    QString lockInfo;
    bool scheduled = true;
    int rot = 0;                    // cart-rotáció (Entry::rot)
    bool ad = false;                // a kampány reklámblokkja: a helye számít, a tartalma mindig a kampányé
    int campaign = 0;               // a reklámsor kampánya és tervezett kezdése (Unix idő)
    qint64 due = 0;
    int adCount = 0;                // összevonva: ennyi szpot
    int line = 0;                   // log beolvasásakor a fájl sora
};

struct PlanHour {
    bool generated = false, locked = false, empty = false;   // empty: szándékosan üres (foglalt)
    QString lockInfo;
    QString program;                // védett műsor van benne (a neve)
    QVector<PlanRow> rows;          // védett műsornál a félretett eredeti
    qint64 ms() const;
    int lockedRows() const;         // a benne lévő külön zárolt elemek
    bool held() const { return locked || lockedRows() > 0; }
};

struct PlanProgram {
    QString name;
    qint64 start = 0;               // Unix idő
    QVector<int> items;
    QString settings;               // GuardSettings::toJson()
};

struct PlanDiff {
    enum Kind { Same, Changed, Added, Removed } kind = Same;
    int a = -1, b = -1;             // a régi, az új sor (index a kapott listákban)
    bool attr = false;              // ugyanaz az elem, de a fix pontja, zárolása, átmenete vagy jegyzete más
};

struct DayPlan {
    QDate date;
    QMap<int, PlanHour> hours;      // óraszám (slot) → tartalom
    QVector<PlanProgram> programs;

    QByteArray toData() const;      // tömörített JSON
    static DayPlan fromData(const QByteArray &data);

    static QVector<PlanRow> collapseAds(const QVector<PlanRow> &rows);        // a reklámblokk egy sor
    static QVector<PlanDiff> diff(const QVector<PlanRow> &a, const QVector<PlanRow> &b);
    static QString diffText(const QVector<PlanDiff> &d);                      // „2 új, 1 cserélt, 1 kikerült”
    // Az elemek kezdése az óra elejétől (ms), a fix pontokkal.
    static QVector<qint64> starts(const QVector<PlanRow> &rows);
};
