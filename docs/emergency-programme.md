# Emergency programme

If the normal programme cannot play, Éter can start a saved playlist in its place. It plays separately from the normal playlist, which does not
change. When the normal programme can play again, it returns.

It is off by default. Set it up on each playout computer in **Settings → Emergency programme**.

![Emergency programme settings](screenshots/emergency-settings.png)

## Setting it up

1. Make one or more saved playlists in **Log → Playlist editor**. An hour of music is a good start.
2. Turn on **Emergency programme**, and choose a playlist for each cause.
3. Wait until the green line says *up to date*, then check the sound with **Try it on preview**.

| When | Default | Meaning |
|---|---|---|
| **Silence on air** | after 10 s, by itself | A player is stuck, or the item on air is silent. |
| **The programme ran out** | at once, by itself | There is nothing left to play. |
| **Network drive or SQL server down** | after 20 s, by itself | Only when there is nothing to play because of it. Loaded items play on. |
| **All streams down** | after 30 s, by button | None of the running encoders is sending. |
| **Started by hand** | on request | From the *Emergency* button, a shortcut, MIDI or the browser remote. |

Until a playlist is chosen, a cause only signals.

**Keep copies of the files on this computer** is what makes it work without the network drive. The copies are refreshed every hour and after the
library changes. At least 1 GB of disk space is left free. If a copy is missing, the original file is played; if none of the chosen playlist can be
played, another emergency playlist starts.

## When it does not start by itself

- in Manual or Live Assist mode; the red bar still appears, with a start button;
- after **Stop everything**, while the microphone is on, or during a voice track;
- when a fixed point is less than 15 seconds away;
- during a silent part of a [protected programme](protected-programmes.md) shorter than one minute.

## While it plays

![The red bar during the emergency programme](screenshots/emergency-bar.png)

The bar shows the playlist, the item, the reason and what it is waiting for. **Acknowledge** turns off the alarm sound. The items are written to the
playout log and sent to *Now playing*.

The normal programme returns

- by itself, when it has been playable for 15 seconds and the emergency item has ended (both can be changed);
- on time at a hard fixed point, if its file can be reached;
- when the operator starts a player, or presses *Next* or **Back to the normal programme**.

An emergency programme started by hand plays until someone goes back, or until a fixed point. *Stop everything* stops it too. Hours that passed in the
meantime are skipped, as after any other pause.

The next emergency continues with the next item of the list. Past emergencies are in **Emergency → Emergency history…**.

## If the network drive fails

Rows whose files cannot be reached stay in the playlist and wait, even with the emergency programme turned off. Éter checks every five seconds and goes
on when the files are back. A single missing file is still skipped, as before.

## Lost audio output

The emergency programme cannot be heard either when the audio output itself has stopped (a mixer switched off, a USB card unplugged, the driver or
PipeWire/PulseAudio restarted). Éter therefore restarts the output instead of starting the emergency programme:

- The lost device is reopened, then, if needed, the whole sound system. The item on air waits and continues from where it stopped; no items are skipped.
- **Settings → Emergency programme → Lost audio output**: switch it on or off, the number of tries (10) and the time between them (3 s). After the tries
  Éter keeps trying every 30 seconds.
- If the chosen device does not come back, the default output plays instead (can be switched off), and the chosen one is used again once it returns.
- By hand: **Emergency… → Restart audio devices**, or the button in the settings.
