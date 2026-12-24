# Browser remote control

The browser remote provides a small control page served by Éter itself. Paired browsers can view the current item and
playlist, make permitted playlist changes, and use live controls when the studio allows them. It does not carry
audio; for speaking on air from a phone see [Remote microphone](remote-microphone.md).

![The browser remote: the item on air, the players, the mode, the playlist, the library search and the cartwall](screenshots/browser-remote.png)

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
