# Protected programmes

A protected programme is a block of the playlist that plays from start to end without being broken up: a Christmas show from 1973 on two tape
sides, a concert, a long talk show. It can run over several hours. While it is on air:

- no fixed point and no timed event interrupts it,
- the automatic adjustment does not insert, drop, stretch or fade anything in it,
- the operator and the emergency mode can still step in at any time.

![Control room during a protected programme](screenshots/protected-programme.png)

## Inserting a programme

There are two ways:

- **Log → Playlist editor → Generated days → Protected programme…** for a single day,
- **Timed events → Start as a protected programme** for a programme that repeats, or that is planned far ahead. It goes into the playlist five
  minutes before its time. If Éter is not running at that moment, the event is missed, like any other timed event.

![The protected programme window](screenshots/protected-programme-window.png)

Add items from the library or a saved playlist, then give either the start or **the time when it must end**; Éter calculates the other one. The
summary shows how long the programme runs and how much is left, or is over, compared with the full hours.

| Setting | What it does |
|---|---|
| **Protected** | Fixed points and timed events wait or are skipped (see below). Without it the programme is an ordinary block. |
| **Natural playback** | The whole file plays, silence included, and the next item starts when it ends. Cue In, Cue Out, the mix point, saved mixes and the automatic mix are ignored. |
| **No time stretching** | The tempo of its music is never changed. |
| **Ad breaks that fall in the programme** | They play before and after it (default), between two of its items, or are skipped. |
| **Then** | The normal programme by the exact time (default), the next item, the next fixed point, another playlist, or stop and wait for the operator. |
| **If Éter restarts during it** | Continue where it would be now (default), where it stopped, the interrupted item from its start, the next item, the normal programme, or ask. |

## What happens to the original content

The items of the covered hours are **set aside**, not deleted. The generated day shows how many there are; *View* lists them and *Restore
original* removes the programme and puts everything back in its original order. If a covered hour had not been generated yet, Éter generates it
first, so there is something to go back to. Undo steps made before the insertion are cleared; use *Restore original* instead.

The covered hours are reserved: the scheduler neither builds nor rebuilds them, and they do not count as missing. You can also reserve an
empty hour yourself from the ⋯ menu of the hour.

## What is skipped and what waits

- Fixed points and timed events inside the programme are **skipped** and are not played later. *Skipped because of it* in the control room
  lists them.
- Those in the last five minutes of the programme (in a short programme, its last quarter) **wait** for its end.
- If the programme runs over its planned end, it still plays to the end, and the next fixed point waits.
- Ads are never lost unless you choose *are skipped*. Ads that waited play after the programme, after a fixed point that waited too.
- If the programme ends earlier, the original content of the remaining hours returns.

## The Next button

During a protected programme the *Next* button asks first: start the next item of the programme, end the programme, or keep it going (the
default). The question can be switched off for the programme that is on air. *Next* on a MIDI controller, a mixing console, a phone or the browser
studio does not ask; it starts the next item of the programme.

## After a restart

Éter saves the position every five seconds. If it restarts while a programme should be on air, it shows where the programme would be by the exact
time and where it stopped, and in Auto mode continues by itself after ten seconds. The normal playlist does not start until this is decided.

## Limits

- The programme starts by itself in Auto and Live Assist mode only, like every fixed point.
- With natural playback the next item starts up to 0.1 second before the end of the file.
- With natural playback the silence alarm waits at least 60 seconds, and dead-air protection does not skip the silent parts of a recording.
- The remote editor shows the items of the programme, but programmes can be inserted and changed only in the studio.
