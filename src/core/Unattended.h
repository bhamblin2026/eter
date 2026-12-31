// Felügyelet nélküli indulás: váratlan leállás észlelése, újraindítási hurok elleni védelem (karbantartási mód), és
// kérésre újraindítás. A futást egy jelzőfájl mutatja („…-fut”): rendes kilépéskor és a gép leállításakor törlődik; ha a
// következő indításkor megvan, az előző futás váratlanul ért véget. Az újraindítást egy kis figyelő folyamat végzi
// (ugyanez a program „--watch” módban), amely megvárja a főprogram végét, és ha a jelzőfájl megmaradt, újra elindítja.
#pragma once
#include <QtGlobal>
#include <QString>
#include <QStringList>

namespace unattended {

struct Settings {
    bool restart = false;      // váratlan leállás után induljon újra magától
    bool guard = true;         // hurokvédelem
    int crashes = 3;           // ennyi váratlan leállás…
    int minutes = 10;          // …ennyi percen belül → karbantartási mód
};
Settings settings();
void save(const Settings &s);

struct Verdict {
    bool maintenance = false;
    int count = 0;             // váratlan leállások az időablakban
    int minutes = 10;
    qint64 lastMs = 0;         // az utolsó (UTC, ezredmásodperc)
    QString file;              // ha dekódolás közben omlott össze: a fájl
};

// --- az alapművelet (tesztelhető): az előzmény és a jelzőfájl; now: ezredmásodperc (UTC)
Verdict begin(const QString &base, const QString &suspectFile, qint64 nowMs);
void heartbeat();              // a jelzőfájl frissítése (10 másodpercenként)
void end();                    // rendes kilépés: a jelzőfájl törlése
void forget();                 // az előzmény törlése (a kezelő visszatért a normál működéshez)
Verdict last();                // a legutóbbi begin() eredménye

// --- a futó programban
void installSignals();         // SIGTERM/SIGINT/SIGHUP (gépleállítás): nem számít váratlannak
void sessionEnding();          // a rendszer a munkamenet végét jelezte
void startWatcher(const QString &program, const QStringList &args);   // ha a beállítás kéri
void setRestart(bool on);      // a beállítás változása azonnal érvényes

// --- a figyelő folyamat: main() elején, ha argv[1] == "--watch"
int watcher(int argc, char **argv);

} // namespace unattended
