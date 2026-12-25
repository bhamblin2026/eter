# Mixing console (Ember+)

Éter can work with a mixing console on the network that speaks **Ember+** (for example DHD consoles). The faders and buttons of the console
start and stop the players, and the lamps and displays of the console can show the state of Éter. Only control goes this way: the audio still
goes through your sound card or audio network.

**This is experimental.** It was tested against Lawo's own Ember+ library with a simulated console, not with a real one. Try it with your console
in *test mode* before you use it on air, and please send us the log (see below).

![Settings, Mixing console: the assignments and the feedback, with their present state (Hungarian interface)](screenshots/mixing-console.png)

## Set it up

1. Turn on Ember+ in the console's own configuration program (on a DHD console: the *Ember GPI/GPO Connect* device), and look up the
   IP address of the console. The port is usually 9000.
2. In Éter: *Settings → Mixing console*. Type the address and choose **Check the connection**, then tick **Connect to the console**. Éter reads
   the list of signals from the console.
3. Turn on **Test mode**. The signals now only go to the log.
4. Add the assignments, or load a ready-made console profile.
5. Move the faders and press the buttons, and check in the **Log** that the right action belongs to each. Then turn test mode off.

## The console controls Éter

**+ New assignment…** offers two ways to find a signal:

- **Browse**: the signals of the console in a tree, with their present value. You can search in it.
- **Learn from the console**: press the button or move the fader, and choose from the signals that changed. Nothing is started while the window
  listens.

| Action | Works on |
|--------|----------|
| Fader start of player A, B, C; microphone (ON AIR) | the signal opens → starts, closes → stops |
| Next, Stop, start or fade out a player, cartwall buttons, auto timing | the signal turns on (or off, if you choose so) |

A level can be a fader start too: it counts as open above the lowest 5 percent of its range, or above a value you give. If a signal works the
other way round, tick *Inverted signal*.

*Pulling the fader down finishes the item and loads the next one* can be switched off: then the player goes back to the start of the item.
Fader start works in every playout mode. Éter does not take volumes from the console, because the console itself controls the level.

## Éter signals the console

**+ New feedback…** sends a state of Éter to a signal of the console that can be written:

- lit or blinking: player A, B, C is playing or ready, the microphone is on, the cartwall is playing, automatic mode, the item is about to end;
- text: title, artist and time left of the item on air, the title of the next item, the title in a player.

One signal cannot be both control and feedback.

## What happens when…

- **Éter connects:** nothing is started. A fader that is already open has to be pulled down first, then up.
- **the connection is lost:** the playout goes on. The status bar shows it in red, and Éter connects again by itself every 5 seconds.
- **the console is renumbered:** Éter knows the signals by their identifiers, not by their numbers. If an identifier changes, the row shows *no such
  signal*, and the assignment does nothing until you choose another one.

The settings belong to the computer. One computer works with one console.

## Console profiles

**Save…** writes the assignments to a file (`.eterpult`), **Load…** reads one. Loading compares the profile with the connected console and shows which
signals are missing. The file contains no IP address. If you have a working profile for a console, please share it.

## Report a problem

*Log… → Save the log to a file…* writes what happened, and the list of signals the console offers. Send it to contact@eter.co.hu with the
type of the console.

## Notes

- Éter reads at most 30,000 signals. The rows you use are read first.
- Matrices and functions of the console are not used.
- Axia (Livewire) and USB consoles such as the D&R Airence are not supported by this page. MIDI controllers have their own page: *Settings → MIDI*.
- Connect only to a console on your own network: Ember+ has no password and no encryption.
