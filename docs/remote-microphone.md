# Remote microphone

A phone or laptop on the station network (or on a VPN such as Tailscale) can be a microphone of the program. It needs only a current
browser: Safari, Chrome, Edge or Firefox. The studio decides who can be heard.

## Set it up

1. *Settings → Remote microphone*: tick **On**. Éter makes a certificate and shows the address for the phone.
2. **Pair a new device…**: give it a name, ask for the code, and point the phone's camera at the QR code.
3. With Éter's own certificate the phone warns the first time. Continue to the website (in Safari: *Show details → visit this website*).
4. Compare the check number on both screens and approve it in Éter only if it is the same.

A guest who only speaks needs only the **Remote microphone** right. Such a device does not see the playlist and cannot control anything.

### The address

Browsers give the microphone only to HTTPS pages. There are three ways:

| Certificate | Warning on the phone | Good for |
|---|---|---|
| Éter's own | the first time, and again if the computer gets a new network address | the station network |
| Tailscale address | none | phones on your tailnet, from anywhere. HTTPS must be enabled in the Tailscale admin console; Éter runs `tailscale serve` for this port |
| your own certificate file (PEM) | none, if the phone trusts it and uses the name in it | stations with their own domain or CA. On Windows and macOS the key must be RSA |

Only the networks allowed in *Settings → Remote control (browser)* can connect. Do not open the port to the internet.

## On air

1. The speaker turns on the microphone, checks the level and taps **Ask to go on air**.
2. A bar appears at the top of Éter, in the presenter view too, and the request shows in the *Remote microphone* panel. **Listen** plays the
   voice on the preview output only. **Allow** or **Reject**.

   ![The Remote microphone panel: laci asks to go on air, with the Reject, Listen and Allow buttons](screenshots/remote-mic-request.png)
3. After allowing, **Mic on** puts the voice on air. The phone turns red and shows the time. **Mic off** ends it.

   ![The Control Room with a remote microphone on air: the bar at the top, the mic button with the name, and the panel at the bottom right](screenshots/remote-mic-on-air.png)

| On the phone: checking the microphone | On the phone: on air |
|---|---|
| <img src="screenshots/remote-mic-phone-test.jpg" alt="The phone page before going on air: microphone, speech level and the Ask to go on air button" width="300"> | <img src="screenshots/remote-mic-phone-on-air.jpg" alt="The phone page on air: red background, time on air, what plays under the voice, Mute and Finish buttons" width="300"> |

The page follows the language of the phone's browser (English, German, Dutch, French or Hungarian); the pictures show the Hungarian one.

Opening a remote microphone does what the studio's microphone button does: the music is lowered, *ON AIR* is shown, and the log entry and
webhook are made. The microphone button closes remote microphones as well. The automatic switch-off (*Settings → Mic*) applies too.

- Up to four devices can be connected, and two of them on air at the same time.
- The voice is mixed on the output of player A, so the stream, the recording and the monitor carry it.
- The phone gets the program back without its own voice. Use headphones.
- A device with the **Open without the studio** right can go on air by itself, but only while *Remote live* is on.
- If the connection is lost for 2 seconds (adjustable), the microphone closes and the music comes back. After reconnecting it stays closed.

## Delay

*Fast* is about 0.08 s, *balanced* about 0.15 s and *safe* about 0.4 s on a good network. The panel shows the measured value (it does not include
the sound card). Each device uses about 0.8 Mbit/s in each direction.

## If something does not work

- **The page does not open:** the phone must be on an allowed network, and the firewall of the studio computer must allow the port (8771).
- **“The browser did not allow the microphone”:** allow it in the browser's settings for this site.
- **The voice stops when the phone is locked:** phones mute web pages in the background. The page keeps the screen on; do not lock it.
- **Dropouts:** choose *safe*, or move closer to the Wi-Fi access point.

The protocol is described in the [remote control protocol](remote-control.md#remote-microphone).
