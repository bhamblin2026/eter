# System requirements

What Éter needs to run, per operating system, and what an external SQL server has to provide. Where something has
not been measured or tested, it says so instead of guessing.

## At a glance

| | Linux | Windows | macOS |
|---|---|---|---|
| **Operating system** | 64-bit Linux with glibc 2.39 or newer | Windows 10 or 11, 64-bit | macOS 14 (Sonoma) or newer |
| **Processor** | x86-64 (Intel / AMD) | x86-64 (Intel / AMD) | Apple Silicon (M1 and newer) or an Intel Mac from 2018 or newer |
| **Download** | `Eter-…-x86_64.AppImage` | `Eter-…-win64.zip` | `Eter-…-macos-arm64.dmg` or `Eter-…-macos-x86_64.dmg` |
| **Sound** | PipeWire, PulseAudio, ALSA or JACK | WASAPI (DirectSound selectable) | CoreAudio |
| **Display server** | X11 or Wayland | – | – |
| **Installer / signing** | none (single file) | none (zip), not code-signed | disk image, not Apple-signed |
| **Maturity** | the main platform | tested far less than Linux | new, the least tested |

The same applies to every system: a screen of at least 1100 × 640 pixels (the main window's minimum size) and a sound
device. 1920 × 1080 is the size the layout is designed for.

## Linux

- **glibc 2.39 or newer.** The AppImage is built on Ubuntu 24.04 and does not carry glibc with it. Examples that meet
  it: Ubuntu 24.04 and later, Linux Mint 22 and later, Debian 13 and later, Fedora 40 and later. Examples that do **not**:
  Ubuntu 22.04 (glibc 2.35), Debian 12 (2.36) – the program will not start there. Check with `ldd --version`.
- **x86-64 only.** No ARM build (for example a Raspberry Pi) is published, and none has been tested.
- **Qt and the audio libraries are inside the AppImage.** Nothing has to be installed for them; the Wayland plugin is
  included as well as X11.
- **FUSE:** the AppImage normally needs FUSE 2. If it refuses to start with a FUSE error, install it
  (`sudo apt install libfuse2t64` on Ubuntu 24.04) or start it with `--appimage-extract-and-run`.
- **Sound:** a PipeWire, PulseAudio, ALSA or JACK server. Choose the output in *Settings*, or start with
  `--backend pulseaudio|alsa|jack`.
- Data: the library in `~/.local/share/eter/library.sqlite`, settings in `~/.config/Eter/Eter.conf`, the error log in an
  `eter-logs` folder next to the AppImage.

Building from source needs a C++20 compiler, CMake, Qt 6 (Widgets, Sql, Network – Linux packages: `qt6-base-dev`,
`libqt6sql6-sqlite`, `libqt6sql6-mysql`) and the libraries listed in the README. The Linux build is checked with Qt 6.4
(Ubuntu 24.04), the macOS build with Qt 6.10.

## Windows

- **64-bit Windows 10 or 11** on an x86-64 processor. Windows on ARM has not been tested.
- Unpack the zip anywhere and start `eter.exe`; nothing is installed and no administrator rights are needed to run it.
  The program is not code-signed, so Windows shows an "unknown publisher" warning on the first start.
- Data: the library in `%LOCALAPPDATA%\eter\library.sqlite`, settings in the registry under
  `HKEY_CURRENT_USER\Software\Eter`. The error log is a `logs` folder next to `eter.exe`; if that folder cannot be
  written (for example under `C:\Program Files`), the log goes to the user's local application data instead.
- **Sound:** WASAPI by default; `--backend dsound` selects DirectSound.
- Everything the program needs (Qt, codecs, the MariaDB client library) is in the zip. No Visual C++ redistributable
  is needed.
- Stream Deck plugin: Windows and macOS only.

## macOS

- **macOS 14 (Sonoma) or newer.** Apple Silicon Macs use the `arm64` image. Intel Macs use the `x86_64` image; macOS 14
  runs on Intel Macs from 2018 onwards, so that is the oldest Intel Mac that works.
- Drag `Eter.app` to Applications. The app is not signed with an Apple developer certificate, so the first start needs
  right-click → *Open* → *Open* (or *System Settings → Privacy & Security → Open Anyway*).
- Sound: CoreAudio (`--backend coreaudio` selects it explicitly). macOS asks for permission when a microphone or line
  input is first used. **MIDI control is not available on macOS yet.**
- Data: the library in `~/Library/Application Support/eter/library.sqlite`, the log in `~/Library/Logs/Eter`.

## Screen

- Minimum size of the main window: **1100 × 640**. All dock panels can be floated onto a second monitor.
- **1920 × 1080** is what the layout is designed for. On a smaller screen the **Scheduler** and the **Mix editor** open
  in a window of their own (the broadcast stays visible beside it) instead of inside the main window.
- The Scheduler page itself needs about 1470 px of width (Hungarian) to 1550 px (Portuguese); other languages have not
  been measured. Screens narrower than that have not been tested for it.
- Too crowded on a small screen? *Windows → Interface → Customise interface…* hides every element you do not use
  (profile *Simple*).

## Memory, processor, disk

No hardware minimum has been measured, so none is claimed here. What is known:

- The program plays up to three files at once and a mixer; any 64-bit computer that runs the operating system above
  comfortably is the realistic floor. This section will get real numbers when they are measured on real hardware.
- Large libraries: a library of 250 000 items has been tested with the MariaDB server mode.
- Audio files are never copied or changed; the library (an SQLite file or the server database) only refers to them, so
  disk space is needed only for the library itself, the daily backups and the logs.

## External SQL server (optional)

Only for *Settings → SQL server*. The default local SQLite database needs no server and no setup.

| | Minimum |
|---|---|
| **MariaDB** | **10.5** or newer (10.6, 10.11 and 11.4 are long-term-support releases) |
| **MySQL** | **8.0.13** or newer |
| **Character set** | `utf8mb4` (the program uses it on its connection) |
| **Network** | TCP, by default port 3306, reachable from every machine that runs Éter |
| **Server operating system** | any that runs the server above (Linux, Windows, a NAS, Docker) |

- Éter checks the version when it connects and refuses an older server with a clear message **before** it creates
  anything. Typical cases are MariaDB 10.1 (the Ubuntu 18.04 package), which cannot run Éter's schema (generated
  columns, long `utf8mb4` indexes), and MySQL 5.7, which is below the supported minimum. Upgrade, or run a current MariaDB next to the old one, for example in Docker; until
  then work with the local database.
- Tested with MariaDB 10.11 and MySQL 8.0.46. On MySQL 8 use Éter 0.132.2 or newer: earlier versions could not add items to the
  playlist there.
- Server mode needs an **empty** database. Éter does not write into a database that already holds other data.
- Details, table list and the two operating modes: [SQL-EXTERNAL.md](SQL-EXTERNAL.md).

## Optional parts

- **Remote editor** (`--editor`) and **backup playout** (`--backup`): the same program on another machine; the audio
  files must be reachable from both under the same path or a mapped one (see [remote-editing.md](remote-editing.md)
  and [backup-playout.md](backup-playout.md)).
- **Browser remote:** any current web browser; see [browser-remote.md](browser-remote.md).
- **Stream Deck plugin:** Windows and macOS, with the Stream Deck software installed ([stream-deck.md](stream-deck.md)).
