// A műsort érintő beállítások lapjai (Automatikus mix, Playlist): a stúdió Beállítások ablakában és a távoli szerkesztőben
// ugyanazok. A hangeszközök, a hálózat és a jelszavak nem ide tartoznak: azok a stúdió gépén állíthatók.
#pragma once
#include <functional>

class Database;
class QVBoxLayout;
class QWidget;

struct ProgramSettings {
    Database *db = nullptr;
    int players = 3;                       // ennyi lejátszó van a playouton
    std::function<void()> changed;         // egy beállítást elmentettek
};
void buildMixSettings(QWidget *self, QVBoxLayout *root, const ProgramSettings &host);
void buildPlaylistSettings(QWidget *self, QVBoxLayout *root, const ProgramSettings &host);
