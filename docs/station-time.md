# Station time and clock changes

*Settings → Clock and time zone* sets the time the station runs on. The setting is stored in the database, so it is the same on every
computer.

## Time zone

By default Éter uses the computer's time zone. Choose a zone if the computer is somewhere else or is set to another zone. The playlists,
timed events, ads, log, reports, programme recordings and the remote editors then all follow the station's time. The clock panel
can also show the computer's own time.

If the change moves the station's clock, Éter asks first: hours that are already generated keep their label (13:00 stays 13:00), so the
list may shift.

## Autumn: the 25-hour day

One hour happens twice. Éter shows it as **02:00 A** (summer time) and **02:00 B** (winter time), and generates a playlist for both.

- *Generate a separate playlist from the hour's clock* (default) or *Music only* for hour B.
- Timed events and ads run only in hour A, unless you tick them for the repeated hour too. A one-time event runs once in any case.
- Programme recordings go to two files: `…-0200A.mp3` and `…-0200B.mp3`.
- With external playlists, the file of the hour is used for both.

## Spring: the 23-hour day

One hour does not exist.

- Timed events that fall into it start at the clock change, one after another, or are skipped.
- Ads planned for it are split between the hour before and the hour after, where there are ad breaks.

A change to these rules does not rewrite hours that are already generated; generate the affected hours again. Éter shows a notice in the
status bar before a clock change (three days by default).

Only whole-hour clock changes get a separate hour. Lord Howe Island, for example, changes by 30 minutes.
