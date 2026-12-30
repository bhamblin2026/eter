# Backup playout

A second Éter computer can keep a copy of the main playout's database and follow what is on air. It can take over if
the main computer stops responding, then hand the programme back when the main playout is available again.

## Before you start

- Decide how the backup gets the audio files: from a folder shared with the main computer, or from its own copy (below).
- Make sure the backup computer can reach the main playout over the station network.
- Create a remote-editing user on the main computer with the **backup playout** right, or use the main remote-editing
  password. See [Remote playlist editing](remote-editing.md) for network setup.

## Start the backup

On the second computer, choose **File → Restart as backup playout**, or start Éter with `--backup`. On Windows,
`Eter-tartalek.cmd` starts backup mode.

Enter the main playout's address and the credentials. If the shared audio folder has different paths on the two
computers, provide the path as seen by the main playout and by the backup.

## What the backup takes over

The library, playlist, scheduler, ads and cartwalls always come over: the backup keeps a copy of the whole database
(refreshed shortly after library changes, every five minutes, and with **Sync now**). Two options are set in the
backup's settings:

- **Program settings** (on by default): playback and appearance settings stored on the main computer, keyboard
  shortcuts and the like. Audio devices, monitors, window positions and passwords stay as they are on the backup. They
  apply to that user's Éter settings on the backup computer; an automatic settings backup is made before the first one.
- **Copy the audio files to the backup computer** (off by default): the library's files are downloaded into the chosen
  folder (in an `eter-hang` subfolder), the playlist's items first; later only new and changed files. After a takeover
  they play from there, so no shared folder is needed. Make sure the disk has room for the whole library. Files that a
  cartwall button points to outside the library are not copied.

The main computer is only read from; nothing on it is changed or deleted.

## Takeover and hand-back

By default, the backup takes over after the main playout has stopped responding for 10 seconds, but only if something
was playing on the main playout at that moment. If nothing was on air there, the backup does not take over by itself.
The takeover behavior can be configured to require **Take over now** instead. When the main playout is available again, use **Hand back to
the main playout** to return playback at the corresponding point.

A normal shutdown of the main computer does not trigger a takeover. Without a copy of the audio files, both computers must be able to
access the same files.

**Important:** if the network link between the two computers fails while both computers remain running, both may go
on air. Backup playout is intended for a main computer that has crashed or lost power; it does not prevent two
independently running computers from broadcasting at once.
