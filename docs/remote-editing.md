# Remote editing

Another Éter computer can work with the live playlist, the library, the *Log*, *Prod* and *Commercial* pages,
the song requests and the programme settings of the studio playout, and can control it live if the studio allows it. The playout applies
every change and passes it on to the other editors. The editor computer does not play on air and does not touch its own database.

Both computers need the **same version** of Éter. Editors older than 0.126.0 cannot connect to 0.126.0 or later.

## Set up the playout computer

1. Open **Tools → Settings → Network** and find the **Remote editing** section.
2. Enable remote editing, choose a port (the default is `7341`) and set a password of at least six characters.
3. Apply the settings. The page shows the computer's IP addresses and its **fingerprint**.
4. Allow the port through the playout computer's firewall for the studio network.

## Connect an editor computer

Open **File → Remote editor**, or start Éter with `--editor`. On Windows you can also run `Eter-szerkeszto.cmd`. Enter the
playout's address, port and password. A remembered station stores a key derived from the password, not the password itself.

At the first connection, compare the fingerprint at the top of the editor with the one on the playout. If it ever changes, the
editor asks before it logs in.

## Audio files

Audio comes from the playout over the connection, so no shared folder is needed. Downloaded files stay on the editor computer, up
to the size you set (5 GB by default); the least recently used ones are deleted first.

If you do have a shared folder, choose *From a shared folder* and enter its path as the playout sees it (`D:\Music`) and as the
editor sees it (`\\radio\Music` or `/mnt/music`). Files that are not there still come over the connection.

## What editors can do

- **Control room**: see what is on air; reorder, remove and insert playlist items; preview items from the library. The playlist has a
  *Normal*, *Compact* and *Cards* view (0.129.0); each editor computer remembers its own.
- **Live control** (0.129.0): see below.
- **Log** (0.127.0): the studio's playlist editor (saved playlists and generated days), scheduler (clocks, week grids, periods, rules)
  and timed events. Playlists are always generated on the playout. *Undo* takes back your own last step on the generated days, not
  steps made by others. Dragging a file from your computer uploads it first.
- **Prod**: the same ad editor, item editor and recorder as in the studio, new versions, uploads and deletion. Loudness is measured
  on the playout. Live sources, categories, packages and the external audio editor are only available on the playout.
- **Commercial** (0.128.0): campaigns, break positions, break settings, what has aired and the reports, with their CSV export. Regenerating future
  hours also needs the *Log* right.
- **Requests** (0.128.0): approve or reject song requests from the website, and clear the request alarm.
- **Settings** (0.129.0): the playout's *Automatic mix* settings with the mix templates, and its *Playlist* settings. Audio devices, network and
  passwords can only be set on the studio computer.
- **Mix editor**: adjust transitions, overlay items, record voice tracks.

## Rights

Tick the rights of each user, and of the default password, under **Settings → Network**: order, delete from the playlist, insert,
mix, upload, backup playout, **library and Production** (0.126.0), **Log** (0.127.0), **Commercial** and **Requests** (0.128.0), **Live control** and **Settings** (0.129.0). The last six are off for
everyone until you tick them; without them their pages and buttons are hidden. The *Log* right alone is enough to edit the generated days, today included. Recording and new audio also need the upload right.

## Live control

The bar under the players has *Next*, *Fade-out*, the mode, the cartwall buttons and *Stop*; each player has its own play, fade and CUE button.
They work only if

1. the user has the **Live control** right, and
2. **Remote live** is on in the status bar of the studio. It is always off when Éter starts, and the studio can switch it off at any time.

*Stop* stops every player after five seconds; until then the studio can cancel it. A mode change asks first in the same situations as in the
studio, for example during a transition. The playout refuses a command that arrives more than five seconds late, or that was meant for
an item that is no longer in the player. Recording a voice track in the Mix editor does not need *Remote live*.

## If the connection drops

The playout stays on air. The live playlist cannot be edited until the connection returns, but you can go on working on the *Prod*,
*Log* and *Commercial* pages: changes and new audio wait and are then sent. Generated days and generating need the connection.

If someone changed the same thing in the studio in the meantime, the editor asks which version to keep. On the *Log* and *Commercial* pages the question
waits in a bar at the top, with a side-by-side comparison. A clock counts as one thing; in the week grid only hours changed on both sides
are asked about. Waiting changes are lost if you close the editor, and it warns you first.

## Who changed what

The playout keeps a log of remote changes: who, when, from which address and what, with the old and new values of the main fields. Open it
with *Remote changes…* on the *Back Page* or in *Settings → Network*. You can search it and save it as CSV. Commands from the browser
remote control are included; changes made in the studio are not. The log stays on the playout computer for two years.

## Security

The connection is encrypted (X25519, XChaCha20-Poly1305), and the playout signs it with its own Ed25519 key. Both sides prove that they
know the password without sending it. Even so, use a unique password, keep the connection on a trusted network or VPN (such as
Tailscale), and do not expose the port to the public internet.
