# Browser remote control

The browser remote is a control room in a browser, served by Éter itself. Paired browsers can follow the players and the whole
playlist, make permitted playlist changes, and use live controls when the studio allows them. It does not carry
audio; for speaking on air from a phone see [Remote microphone](remote-microphone.md).

![The browser remote on a desktop: clock and players, the playlist, the playback control and the cartwall](screenshots/browser-remote.png)

![The browser remote on a phone: the players and Next, the playlist, the library](screenshots/browser-remote-phone.png)

The page follows the language of the browser; the picture shows the Hungarian one.

## Keep access on a trusted network

Browser remote control is off by default. It is designed for the station network or a VPN, not the public internet.
Use **Settings → Remote control (browser)** to configure the port (default `8770`), allowed networks, and host names.
Only allow networks you trust. When Windows Firewall asks, allow Éter on private networks only.

## Pair a browser

1. In Éter, open **Settings → Remote control (browser)** and choose **Pair a new device**. Give the device a name and
   select only the rights it needs.
2. Open the address shown in the settings on the browser device, then enter the one-time pairing code from Éter.
3. Compare the check number shown in both places. Approve the pairing in Éter only if the numbers match.
4. The paired device appears in settings, where it can be blocked or deleted.

Each device has its own identity and rights. If a browser device is lost or no longer needed, block or delete that
device. **New Éter key** replaces the server key and means every browser must pair again.

## The page on a desktop, a tablet and a phone

The page arranges itself for the screen, there is nothing to set:

| Screen | Layout |
|--------|--------|
| Desktop | Three columns: clock, players and state · playlist · playback control, with the cartwall, the library and the sent commands below it |
| Tablet on its side | Players and playlist on the left; clock, control and tabs on the right |
| Tablet upright | Players and control on top, tabs for the playlist, the cartwall, the library and the state below |
| Phone | Five tabs at the bottom. The item on air and **Next** stay in view on the other tabs too |

- **Players**: each one has its own remaining time, progress and mix point, with *Play*, *Fade* and *CUE*.
- **Clock**: Éter's own time, the end of the hour, and how far the next fixed point is off.
- **Playlist**: the whole list; more rows arrive while you scroll. With a mouse, drag to reorder, or select rows with Ctrl or Shift. On a
  touch screen the **•••** button of a row opens its actions; to move a row, choose *Move* and tap the row it should go before.
- **Library**: search by title or artist (accents do not matter), filter by category, order by title, artist or newest. *Insert above…* on a
  playlist row lets you pick the item that goes before it. Switched-off items are not shown.
- **Cartwall**: a playing button shows its remaining time. *Stop all* stops the carts only.

On a phone, **Next** asks before it starts the next item. If something else comes on air meanwhile, the question closes. **Lock** switches
off every button in this browser until you unlock it. A device sees only the buttons it has a right to.

The page gets a fresh state once a second. The times run smoothly, but there are no level meters.

## Live controls

Viewing and playlist permissions are separate from live-control permissions. Even a paired device with live rights
cannot use live commands until the studio turns on **Remote live** in the status bar. The same switch also allows the live
controls of the [remote editor](remote-editing.md#live-control). This switch is off every time
Éter starts.

A remote Stop includes a warning signal and a five-second cancellation period. **Disable all remote control now**
stops the browser remote immediately; it is available in the settings, the Tools menu and the configured keyboard
shortcut.

For the protocol, threat model, command rights, and network protections, see the [remote control protocol
specification](remote-control.md).
