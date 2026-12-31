# Stream Deck

An Elgato Stream Deck can control the playout: **Next**, **Auto**, **Stop**, **FADE + GO**, **END** and every **cartwall button**, with the
button's own label and colour on the key. The plugin talks to Éter over the [remote-control protocol](remote-control.md)
(pairing, signed commands, rights, log), so it is as safe as the browser remote: it can do only what its device was
given the right to do.

It needs the Stream Deck application (Windows or macOS, version 7.1 or newer) on the computer the Stream Deck is
plugged into. That computer can be the playout computer or another one on the station network or VPN.

## Install

1. Download `hu.eter.streamdeck-<version>.streamDeckPlugin` from the release page and double-click it. (Building it
   yourself: `sh scripts/build_streamdeck.sh`, needs Node.js.)
2. In the Stream Deck application the actions appear in the **Éter** category.

## Set up Éter

1. *Settings → Remote control (browser)*: switch it on. The port is 8770 by default. If the Stream Deck computer is not
   the playout computer, add its network to the allowed networks.
2. *Pair a new device*: give it a name and the rights **live control** and **stop** (and *view*). Éter shows a code.
3. In the Stream Deck application, put any Éter key on a button and open its panel. Type the address of the playout
   computer (`127.0.0.1` if it is the same computer), the port and the code, and press *Pair*.
4. The panel shows a **check number** and so does Éter: if they are the same, approve in Éter.
5. Switch **Remote live** on in Éter's status bar (it is off after every start of Éter, on purpose).

## The keys

| Key | Press | Shows |
|-----|-------|-------|
| **Next** | starts the next item | the title now playing |
| **Auto** | switches Auto mode on or off | green while Auto is on |
| **Stop** | **two presses** within 3 seconds (the first only arms it); Éter then gives the studio five seconds to cancel | red; yellow "PRESS AGAIN" when armed |
| **FADE + GO** | fades the playing item out, then starts the next one | |
| **END** | stops playback after the playing item; press again to undo | yellow while armed |
| **Cartwall button** | plays the button | the cart's label and colour from Éter; choose the wall and the button in the key's panel |

After every press the key shows a check mark when Éter accepted the command and an alert triangle when it was refused
(no right, *Remote live* off, a button that no longer exists). A dimmed key means: not paired, no connection, *Remote
live* off, or no right for that command. The reason is in Éter's error log (area *Távoli vezérlés*) too.

## Good to know

- The pairing (the device key and Éter's key) is kept in the Stream Deck application's own settings of that user on
  that computer, like the browser keeps it in the browser. *Forget pairing* in the panel removes it; delete the device in
  Éter to cut it off for good.
- Several Stream Decks (or a Stream Deck and a browser) can be paired at once; each is its own device.
- The keys follow Éter within a second (labels and colours of cartwall buttons within half a minute).
- Plain HTTP on the station network or VPN, like the browser remote: do not expose the port to the internet.
- Not included yet: dials and touch strips (Stream Deck +), the playlist, ON AIR indicator.

## For developers

The plugin is TypeScript with the official [Elgato SDK](https://github.com/elgatosf/streamdeck), in `streamdeck/`:
`src/eter-client.ts` (pairing, signatures, state; no Stream Deck code), `src/actions/` (the four keys), `ui/setup.html`
(the panel). `npm test` checks the client against a running Éter (`ETER_RCTL_TEST=<dir> ETER_RCTL_FILL=1`);
`test/plugin-test.mjs` runs the built plugin against a stand-in for the Stream Deck application.
