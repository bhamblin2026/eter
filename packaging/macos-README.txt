Éter – macOS (Apple Silicon és Intel)
=====================================

TELEPÍTÉS
1. Húzd az Eter.app-ot az Applications (Alkalmazások) mappába.
2. Az első indításnál a macOS figyelmeztet, mert a program nincs Apple fejlesztői tanúsítvánnyal aláírva
   („Az Éter nem nyitható meg…”). Ilyenkor:
   - Finderben az Alkalmazások mappában kattints jobb gombbal (Control + kattintás) az Eter.app-ra → Megnyitás,
     majd a megjelenő ablakban újra Megnyitás; vagy
   - Rendszerbeállítások → Adatvédelem és biztonság → lent: „Az Éter le lett tiltva…” → Megnyitás mégis.
   Ha ez sem segít, a Terminálban:   xattr -dr com.apple.quarantine /Applications/Eter.app
   Ezt csak egyszer kell megtenni.

A távoli szerkesztő: Fájl → Távoli szerkesztő…, vagy a Terminálban:  /Applications/Eter.app/Contents/MacOS/eter --editor

Hol vannak az adatok:
- adatbázis:   ~/Library/Application Support/eter/library.sqlite
- beállítások: ~/Library/Preferences
- napló:       ~/Library/Logs/Eter

A mikrofon vagy a vonalbemenet első használatakor a macOS engedélyt kér: válaszd az Engedélyezést. Később:
Rendszerbeállítások → Adatvédelem és biztonság → Mikrofon → Éter.

A MIDI vezérlés macOS-en egyelőre nem érhető el.

-----------------------------------------------------------------------------------------------------------------

Éter – macOS (Apple Silicon and Intel)

INSTALLING
1. Drag Eter.app into the Applications folder.
2. The first time you open it, macOS warns you, because the app is not signed with an Apple developer certificate
   ("Éter cannot be opened…"). Then:
   - in Finder, in Applications, right-click (Control-click) Eter.app → Open, then Open again in the dialog; or
   - System Settings → Privacy & Security → at the bottom: "Éter was blocked…" → Open Anyway.
   If that does not help, in Terminal:   xattr -dr com.apple.quarantine /Applications/Eter.app
   You only need to do this once.

The remote editor: File → Remote editor…, or in Terminal:  /Applications/Eter.app/Contents/MacOS/eter --editor

Where your data is:
- database: ~/Library/Application Support/eter/library.sqlite
- settings: ~/Library/Preferences
- log:      ~/Library/Logs/Eter

The first time a microphone or line input is used, macOS asks for permission: choose Allow. Later: System Settings →
Privacy & Security → Microphone → Éter.

MIDI control is not available on macOS yet.
