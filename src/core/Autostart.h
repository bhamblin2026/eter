#pragma once
// Indítás a rendszerrel (Beállítások → Állomás és rendszer): a bejelentkezéskor induló programok közé teszi az Étert.
// Windows: HKCU\Software\Microsoft\Windows\CurrentVersion\Run; Linux: ~/.config/autostart/eter.desktop (AppImage-nél
// az AppImage útvonala); macOS: ~/Library/LaunchAgents/hu.eter.autostart.plist.
#include <QString>

namespace autostart {
bool supported();
bool enabled();                                   // be van-e jegyezve (és erre a programra mutat-e)
bool setEnabled(bool on, QString *err = nullptr);
QString target();                                 // amit elindít (a program útvonala)
}
