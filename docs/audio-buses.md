# Audio buses

With audio buses you decide, source by source, what goes on air, what goes to a test output, and what you hear in the headphones. They are off by default;
then every channel plays on its own sound card, as set in *Settings → General and audio*.

| Bus | Use |
|---|---|
| **PGM** | On air. The streams, the logger, the monitor output and the return to remote microphones get this. |
| **AUD** | Audition: try something without putting it on air. |
| **AUX** | Auxiliary, for example for a second stream or a recorder. |
| **CUE** | Headphones. Preview always plays here. |

## Setting up

Open **Settings → Audio buses** while nothing is playing, and turn on **Use audio buses**.

![Audio bus settings](screenshots/bus-settings.png)

- The upper table shows which source goes to which bus. By default all sources are on PGM, except the line input.
- *Where the bus plays* sets the sound card and level of each bus. The level changes only what goes to the sound card, not the streams or the logger.
- AUD and AUX need no sound card. Choose them as the source of an encoder on the *Stream* page (*Audio bus: AUX*). If the buses are turned off later, that
  encoder gets the main output.
- **Live inputs**: the studio microphone and a line input. The microphone is on the buses only while **Mic (ON AIR)** is on; in CUE you hear it before that too.
  If your microphone is mixed in on a mixing console, leave this empty, or it will be heard twice.

If AUD, AUX or CUE uses the same sound card as PGM, it is heard there together with the programme. The streams and the logger still get only PGM.

## The mixer

![Mixer with bus buttons and bus meters](screenshots/bus-mixer.png)

Every channel has four buttons. A red frame around PGM means the channel is not on air. In a narrow panel the buttons show one letter (P, A, X, C). They are in the
right-click menu too. The bars below show the level of each bus.

- **CUE** takes the signal before the fader, so a closed channel can be checked. It is switched off again when Éter restarts, unless it is ticked in the settings.
- Turning off PGM on a channel that is playing asks first.

## Trying a song on a player

1. In Manual mode, turn off **PGM** and turn on **AUD** on player C.
2. Load a row or a library item into C, and start it. The player shows **AUDITION**.

Éter does not load the playlist into a player that is off PGM, does not count it as on air, and does not write what it plays to the playout log. The playlist does
not change. If you turn on PGM while it plays, it goes on air from there and is logged.

**In Live Assist and Auto mode players A, B and C are always on PGM.** Switching to them stops an audition and turns PGM back on, so automation never plays into
nothing. The emergency programme always plays on PGM.

## Delay

PGM has no added delay. AUD, AUX and CUE on another sound card, and the live inputs, are about 60 ms late, because sound cards run on separate clocks. Do not listen to
your own voice through them; use the direct monitoring of your audio interface.
