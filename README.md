# Éter

> ## 🌐 Official website: **[eter.co.hu](https://eter.co.hu)**

Radio playout and automation for Linux, Windows and macOS: three players (A, B, C) with automatic or hand-made mixing,
a cartwall, a music library, a scheduler, a mix editor, remote playlist editing, a program logger, now playing output
for Icecast and a backup playout in one desktop application.

**Website and downloads: [eter.co.hu](https://eter.co.hu)** · *Magyar leírás: [README.hu.md](README.hu.md)*

**User guides:** [Documentation index](docs/README.md) · [Install Éter](#install) ·
[Remote editing](docs/remote-editing.md) · [Backup playout](docs/backup-playout.md) ·
[Website integration](docs/website-integration.md) · [Browser remote](docs/browser-remote.md) · [Remote microphone](docs/remote-microphone.md)

**Contents:** [Features](#features) · [Preparation](#preparation) · [Remote editing](#remote-editing) ·
[Backup playout](#backup-playout) · [Install](#install) · [Build from source](#build-from-source) ·
[Source layout](#source-layout) · [Licence](#licence)

![The Control Room: the player on air with its waveform, the mixer, on-air control, the station clock, the playlist with an ad block and overlaid jingles, and the library](docs/screenshots/on-air.png)

## Features

### On air

![The player on air: artist photo and details, the waveform with the automatic mix point to player B](docs/screenshots/player.png)

- **Playlist toolbar**: icon buttons of one size with the description on hover, and a 0–23 **hour bar** that jumps to any hour (with a day button when the playlist spans several days).
- **First-time setup wizard**: on a new installation Éter walks you through language and look, two or three players,
  outputs and mic ducking, music folders and basic categories, stream and logger. Every step can be skipped; start it
  again any time from *Tools → First-time setup wizard...*
- **Presenter view** (F11, *Windows* menu or the button on the right of the menu bar): one screen with large type for
  whoever just presents the show: what is playing and how long is left (with intro countdown and mix point), the next item
  with a big start button, the next fixed time, the items after that, a big mic button, the notes and six quick buttons
  from the cartwall. Blocks, text size and the cartwall wall are set in *Settings → Presenter view*; it can open at
  start-up, and in locked mode the full view needs a PIN.

  ![Presenter view: the item on air, the time remaining, the next item with a big start button, the next fixed time and the mic button](docs/screenshots/presenter-view.png)
- **Three players (A, B, C)**, of which the main window shows one: the one on air. A strip under it shows all three
  (ON AIR / FADING / STANDBY, title, time, output) and, while one plays, the voice track; click a player in the strip
  to look at it. With three players a song, a jingle and the next song can all sound at once (the next song starting
  under the jingle while the previous one is still fading), in every playout mode. If you prefer,
  work with **two players (A, B)** instead (*Settings → General and audio → Players*): C then disappears.
  Waveform, intro countdown, mix point on the waveform, automatic or manual crossfading. In the last
  10 seconds of the item on air a red countdown appears at the bottom of the window (in Auto mode it counts
  to the mix point); it never takes clicks. Optionally, a transition you set by hand (Mix editor or the mini mix
  editor in the playlist) starts the next item by itself even in Manual mode (*Settings → Automatic mix*).
  Every channel (players A, B and C, preview, cartwall) can go to its own sound card, and every output has its own
  five-band equaliser (80 Hz, 300 Hz, 1 kHz, 3.5 kHz, 10 kHz, ±12 dB, with presets) ahead of the levelling; the stream
  and the recording keep the original sound.
- **Mixdown**: build a sequence of items with voice tracks on its own timeline (transitions set by the smart mix,
  then freely adjustable; voice tracks are recorded where you click on the timeline) and render it to one MP3 or WAV file, which also goes into the library's "Mixdown"
  category.
- **Mini mixer** in the clock panel: level meters and faders for the three players, the voice track, the cartwall and
  the main output, with mute.
- Three playout modes (Manual / Live Assist / Auto) with protection against changing them by accident at a critical moment (*Settings → Appearance → Mode change*), HARD and SOFT fixed times per clock slot (hard fades out the playing item on time, soft waits for it to end), an optional tooltip switch and a tabbed item editor.
- **Vocal rule**: tag tracks as male, female, group, mixed or instrumental (one by one or many at once from the
  library), and limit how many of the same vocal play in a row.
- **Genre**: every item has a genre (read from the file tag, a CSV column or set by hand, one by one or many at once), and a
  rule limits how many tracks of the same genre play in a row.
- **Smart automatic mix**: recognises fade-out and sudden endings, soft and strong intros, and (optionally) shortens the
  overlap when tempos or keys clash; every threshold is adjustable in *Settings → Automatic mix* (with a live
  diagram of how two example items are mixed), and the Mix editor shows the plan for each transition. Jingles, ads,
  news and voice tracks follow each other back to back with the silence cut at both ends; a hidden track after a long silence is left out; a dead-air guard moves on when the item
  on air stays silent.
- **Line input**: a sound-card input (for example a satellite receiver) as a playlist item with a planned length, at a
  fixed time or by a timed event; it fades out at the end and the next item follows.
- **Live streams**: an Icecast/Shoutcast stream (MP3, AAC, Ogg; http or https; .pls/.m3u resolved) can be a
  playlist item with a planned length; it reconnects when it drops and moves on if it stays down.
- **Automatic mix / Mix editor** switch in the top bar: with *Automatic mix* the transitions between two songs are
  mixed by the program from the waveform (silence at the start of the next song is skipped); transitions where
  either side is not music (jingles, news, ads) still follow their saved Mix editor settings, and saved voice
  tracks still play. With *Mix editor* every transition follows its saved settings.
- **Volume curve** for each item, drawn on the waveform in the Mix editor or the item editor: for example a news jingle
  stays at full level at the start and its bed continues quieter under the newsreader. It applies wherever the item plays.
- **Now playing**: the title of the item on air is written to a text file at every change, from a template
  (`%artist% - %title%`, also `%category%`, `%duration%`, `%next_artist%`, `%next_title%`, `%time%`), for a stream
  encoder (butt, Liquidsoap, Mixxx, OBS…), a website or an on-screen caption. For jingles and other non-music items
  the previous song's title can stay, or their own title or a fixed text can be shown. Optionally Éter updates the
  Icecast server's metadata directly (admin/metadata). Settings → Now playing.
- **Webhooks**: HTTP calls (GET/POST/PUT, JSON, form or text body, custom headers, `%artist%`/`%title%`… placeholders)
  when a new item goes on air, a cartwall button starts, the Mic button is switched on or off, or playback stops –
  for Discord bots, OBS scene switching or overlays, an ON AIR light. Settings → Webhooks.
- **Mic (ON AIR) button**: a simple talkover switch on the on-air control (button, key F8, MIDI; toggle or
  push-to-talk): it ducks the players, logs the mic time, shows ON AIR at the clock and fires the mic webhooks.
- **Sweeper at the end of the intro** (*Scheduler → Rules*): instead of the start of the song, a sweeper can be placed so that it ends exactly when the vocals begin,
  worked out for every song and sweeper from the intro marker.
- **Jingle or sweeper before a requested song**: a chosen item, or a random one from a category, played on its own or over the song's intro.
- **Request flood protection**: a visitor can request one song per minute (by IP address, in the plugin and in Éter Web), Éter itself lets in only a few requests at a time (3 per 3 minutes by default, the rest wait on hold) and raises an alert if 50+ requests arrive within a minute, until the presenter clears it.
- **Website (WordPress)**: with the Éter Radio plugin (`eter-radio-<version>.zip`, attached to each release) the site gets
  *Now playing*, *Up next* and *Song request* blocks (and the shortcodes `[eter_now_playing]`, `[eter_up_next]`,
  `[eter_request]`). Éter sends what is on air every few seconds and collects the requests; it always opens the
  connection itself (signed HTTPS), so the studio computer does not have to be reachable from the internet.
  A requested track goes into the playlist right after the item on air, below any earlier requests, marked REQUEST;
  without requests the playlist runs as usual. Requests can go in automatically or wait for approval (Requests
  button in the top bar), can be limited to selected categories and to the hours of selected clocks.
  Settings → Website; in WordPress: Settings → Éter Radio (also the plugin's language: English by default, Dutch,
  Hungarian, or the site's language). A *Most played* block shows the top songs of the last day, week or month.
- **Éter Web** (`eter-web-<version>.zip`): the same widgets for any website without WordPress – one folder on any PHP web host,
  embedded with a script line (or an iframe). See `web/eter-web/README.txt`.
- **Playlist** with planned air times and hour separators. Each row shows the start time, a type icon,
  the length, title and artist, and marks for custom mixes (MIX), voice tracks (VT) and fixed times (FIX).
  Non-music items are filled with their category colour; the item on air and the one on standby stand out,
  with a progress bar on the item on air.
- **The playlist follows the item on air** unless you scroll away; scrolling back turns following on again.
- **Mini mix editor in the playlist**: the crossfade icon at the end of a row opens the transition to the next item.
  Drag the next item onto the end of the outgoing one, listen to the transition, reset it, or open it in the
  full Mix editor.
- **Stop after this item**: the stop button next to the crossfade icon (or right-click → "Stop after this") holds
  playback after that item in Manual and Live Assist: the next item waits for Next. A red line marks the stop; it
  applies once and is kept across restarts. Fixed-time items still start at their time.
- **END and FADE + GO** (under *Next*; also shortcuts, MIDI and Stream Deck): *END* lets the playing item finish and
  then stops, in every mode, Automatic included; click again to undo. *FADE + GO* fades the playing item out and starts
  the next one when it is silent, without overlap.
- **Playlist menu**: the right-click menu separates what changes only this row from what changes the library item
  (and so every occurrence of it).
- **Starting in the middle of the hour**: after a restart the playlist continues where it would be by now, not with the first unplayed item of the hour.
  In Auto mode by itself, otherwise Éter asks; *Settings → Station* changes this. Items added by hand and protected ads are kept.
- **Copy, cut and paste in the playlist** (Ctrl+C, Ctrl+X, Ctrl+V or right-click): one or more rows or a whole block, with their transitions, notes and overlays.
- **Overlay**: an item can be laid over the transition between the items before and after it, so all three
  play at once (for example a jingle over a crossfade). It plays on its own channel; right-click a waiting
  item → "Overlay on the transition", or drag in the Mix editor (see below).
- **Cartwall** in place of the library (the three tabs above the library: Library, Cartwall, Played items): coloured walls of instant-start buttons, filled from the library or
  from files, with its own output (by default it follows player A). Each wall has its own grid (up to 8 × 8), and each
  button can have its own colour and size (normal, wide, tall or large). Each button shows its length under the label, and
  its remaining time in the top corner while it plays. With users switched on, a wall can be shared or private to one
  user (*+ New wall*, or right-click a wall → *Who sees it*); administrators can reach and reassign other users' walls.
- **Artist info** from MusicBrainz (free), Wikipedia and TheAudioDB (*Settings → Artist info*, each optional): photo,
  country, years, genre and biography in the player; empty album and year filled in. The **Info panel**
  (library header *Info* button, *Windows → Info*, Ctrl+I) shows everything known about the selected or the
  on-air item.
- **Find details** in the item editor: title, artist, album and year from MusicBrainz (no key) and Discogs (with your own free key), taken field by field;
  an own cover for each item. **Analyse now** measures loudness, markers, tempo and key of the open item right away. See
  [Details, covers and analysis of a song](docs/song-details.md).
- **Notes panel** (*Windows → Notes*): a notepad in the main window that saves itself as you type.
- **Campaign from a category**: instead of chosen spots, a campaign can take one random item from a library category for each broadcast (for example a short
  programme with several episodes); new items join by themselves, and their lengths count when the hours are generated.
- **Spot scheduler** (*Commercial* tab): campaigns with dates, rotating spots and a weekly day × hour grid of airings, block
  slots at any minutes of each hour, ad blocks built into the generated playlist as collapsible rows, and delivery
  figures, and two reports (*Reports…*): a scheduled report (which hours each campaign is booked for, flags campaigns
  that never got a slot) and a proof of broadcast for any period or the whole campaign, both exportable as CSV.
  A clock can contain an *Ad block* element (the N-th block slot of the hour, HARD or SOFT, optionally back-timed so it
  ends exactly at the next fixed point or the top of the hour; an empty block leaves a placeholder caption), and the clock editor shows
  each element's estimated start time.
  A campaign can have a sector (an editable list: bank, telecom, alcohol…); the planner keeps the same client and the
  same sector out of one block.
  Late commercials can have a limit (*Commercial → Block slots and delivery*): a block that has not gone on air within N minutes of its
  scheduled time is skipped for that time only (it stays in the campaign and airs again when next scheduled); the
  report marks it *Skipped (late)*.

  ![Commercial → Campaigns: client, dates, rotated spots and the weekly grid of airings](docs/screenshots/ads-campaigns.png)

  ![Commercial → Block slots and delivery: the block slots of every hour, block settings, delivery and the ad blocks of the day](docs/screenshots/ads-blocks.png)
- **Watched folders** (*Settings → Watched folders*): files that are replaced regularly (a daily programme, news) are
  followed by the library: new length, new content, or a new file name with a new date, with no manual re-import.
- **External playlists** (*Settings → External playlists*): playlists written by another scheduler (for example
  StationPlaylist Creator, M3U or `#EXTM3U`) are read from a watched folder, by hour or by whole day. Items are matched
  to the library by path, missing ones are imported; every hour starts at a fixed time, and hours without a file fall
  back to an Éter clock.
- **Dockable panels** (*Windows* menu): the player, the A/B/C strip, on-air control, clock, mixer, playlist, library,
  cartwall and song requests are panels that can be docked side by side, stacked, tabbed, resized, or popped out into
  windows of their own (also onto a second monitor). Layouts are saved by name, the default is the usual main window,
  and the layout can be locked during a show. Switched off, every panel stays fixed in the original layout.
- **Block groups in Commercial**: named, coloured groups of breaks, for example commercials at :10 and :40 and short programs at :25. A campaign only uses the
  breaks of its own group, and every group has its own limits, intro and outro.
- **Hook promos in the clock**: a clock element with an intro jingle, hooks of the next 1–5 songs with an SFX between them, and an outro jingle. It is mixed
  from the songs that really follow and is redone when the order changes. Mark the hooks in the item editor (*Hook in*, *Hook out*), or let the program find them.
- **Weighted categories and injection in the clock**: a slot can draw from several categories in given percentages
  (*Ratios…*), and the clock can have injection rules (*Injection…*): a secondary category, for example Christmas, gets into
  the hour with a probability, optionally within a yearly date window.
- **Keyboard navigation**: Alt+1/2/3 switch the Library, Cartwall and Played items tabs, Ctrl+F jumps to the library search,
  Alt+P to the playlist, F6 / Shift+F6 cycle through the panes. All of them can be changed under *Shortcuts*.
- **Output equalizing** (*Settings → General and audio*, per output): an even volume on an output, for example in front of
  an external audio processor (Stereo Tool). A slow AGC to −16 LUFS, with a compressor and a true-peak limiter at the
  stronger levels (Off / Light / Medium / Strong). *For an external processor* sets the peaks to −6 dB instead. It runs on the output device's own audio thread, so it never holds up
  the interface; recording and the stream encoders get the unprocessed signal.
- **Stream encoders** (*Stream* tab, *Tools → Stream encoder…*): Éter streams to Icecast 2 or Shoutcast (v1, v2)
  servers itself, in MP3 (32–320 kbit/s, CBR or ABR) or Ogg Vorbis (48–320 kbit/s), with sample rate and mono/stereo
  per encoder. Several encoders can run at once (for example a 128 kbit/s MP3 and a 64 kbit/s mobile stream), each from
  the main output or from a sound card input (a mixing desk). The title on air goes to the listeners,
  an AGC, compressor and true-peak limiter (presets from *Light* to *Strong*, with listening
  on the preview output) keep it at an even −16 LUFS without overloading, dropped connections are retried, and the total outgoing bandwidth is shown against your
  upload limit. A STREAM badge in the tab row shows the state on every tab.

  ![The Stream tab: encoder cards, the outgoing bandwidth and the settings of the selected encoder](docs/screenshots/stream-encoders.png)
- **MIDI control** (*Settings → MIDI*): a MIDI mixer such as the RØDECaster Pro, or any controller, with learn mode:
  buttons start and stop players, *Next*, fade-out and cartwall; faders set volumes or work as fader start, and a
  mic fader can switch the Mic (ON AIR) on when raised and off when pulled down.
- **Locks, log import and versions**: lock items, their order, hours or days; import a day from CSV, TSV, JSON or M3U after comparing it with the
  current one; restore earlier states hour by hour. See [Locks, log import and versions](docs/locks-and-log-import.md).
- **Cart numbers**: a permanent number and version for every item, with ranges, automatic numbering, bulk assignment that can be undone, conflict
  protection in the database, search and loading by number. See [Cart numbers](docs/cart-numbers.md).
- **Versions and rotation**: several versions of one number, chosen in order, at random or by weight, within their dates and dayparts, in the playlist,
  the ad campaigns and on the cartwall. See [Versions and rotation](docs/cart-rotation.md).
- **Voice tracking in the browser** (optional): record speech between the songs of the coming hours on a phone or laptop, also without a connection;
  recordings wait for approval in the studio, or go straight into the playlist. See [Voice tracking in the browser](docs/browser-voice-tracking.md).
- **Audio buses** (optional): PGM, AUD, AUX and CUE with a source matrix, bus buttons and meters in the mixer, a live microphone and line input, and
  audition on a player without going on air. See [Audio buses](docs/audio-buses.md).
- **Lost audio output**: when the sound card, mixer or sound system stops or restarts, the device is reopened by itself and the item on air continues
  from where it stopped; if it does not come back, the default output takes over.
- **Emergency programme**: a saved playlist, with local copies of its files, starts when there is silence, nothing left to play, or a lost network
  drive or SQL server; the normal programme returns by itself. See [Emergency programme](docs/emergency-programme.md).
- **Protected programmes**: recordings and blocks over several hours that no fixed point, timed event or adjustment breaks up, with natural
  playback, the original content kept for restoring, and continuation after a restart. See [Protected programmes](docs/protected-programmes.md).
- **Mixing consoles over Ember+** (*Settings → Mixing console*, experimental): fader start, buttons, and lamps and displays that follow Éter,
  with learn mode, test mode and console profiles. See [Mixing console](docs/mixing-console.md).
- **Interface customisation** (*Windows → Interface → Customise interface…*): hide or show any element (panel titles,
  buttons, tabs, status bar parts), change button icons and labels; *Full*, *Simple* and your own profiles, switched with
  the header button or *Ctrl+Shift+U*, exportable to a file.
- **Database mode** (*Settings → SQL server*): work with the local SQLite file (default) or use a MariaDB / MySQL server as
  the only database (no local file, no sync; your own scripts can use the tables directly, and Éter picks up their changes
  within seconds). One machine writes, others can run read-only; a server outage does not stop the broadcast; daily
  backups. Move data in either direction.
- **External SQL server** (MariaDB 10.5+ / MySQL 8.0.13+, *Settings → SQL server*; an older server is refused with a clear message): the server is the main store, with a local
  copy as a reserve so the broadcast never depends on the network; migration of the existing database included.
  The mirror is two-way: library and scheduling changes that your own tools write into the `eter_` tables are taken
  over by the running program (see [docs/SQL-EXTERNAL.md](docs/SQL-EXTERNAL.md)).
- **Stream Deck** (Windows, macOS): a plugin for Next, Auto, Stop and every cartwall button, with the cart's label and
  colour on the key, over the same paired and signed remote protocol ([guide](docs/stream-deck.md)).
- **Your layout**: hide the tabs you do not use (*Settings → Tabs*); every list's columns can be resized (the library's also rearranged) and are remembered, and the
  widths are remembered. Interface size is set under *Settings → Appearance*.
- **Workspaces**: Control Room, Log, Back Page and the others, in the order you like; a **Back Page** with the system state,
  the audio devices and the backups. **Emergency** signal for silence on air or lost streams; **state colours** for the playlist.

  ![Back Page: system state, audio devices, workspaces and program functions](docs/screenshots/back-page.png)
- **Prod**: ads, jingles and recordings with number, versions, start and end; **Ad editor** (client, campaign, talent, out cue,
  co-op, days), **recorder** for any input, and **item volume** set to a target loudness without changing the files. **Send** items to another Éter, or save
  them to a **package**, with all their details.

  ![Prod: the items with number, type, length, start, end and status](docs/screenshots/prod.png)
- **Monitor output** for the studio speaker (air, preview or microphone; mutes while the microphone is on), and the air signal
  in the **headphones** when nothing is previewed.
- **[Sign-in and permissions](docs/sign-in-and-permissions.md)** (optional): roles, one-time permission from a colleague, sign-in log; playout runs
  without signing in. **Stations**: several stations on a computer, each with its own database and settings.
- **[Users and workspaces](docs/users-and-workspaces.md)**: every user has their own pages, panels, colours and columns, with an optional PIN;
  the station decides which settings are shared. Switching does not affect the broadcast.
- **[Remote microphone](docs/remote-microphone.md)**: a phone or laptop on the station network (or Tailscale) goes on air from its browser. The
  speaker asks, the studio accepts and opens the microphone; the music is lowered, and the phone hears the program without its own voice.

  | On the phone: checking the microphone | On the phone: on air |
  |---|---|
  | <img src="docs/screenshots/remote-mic-phone-test.jpg" alt="The phone page before going on air: microphone, speech level and the Ask to go on air button (Hungarian interface)" width="280"> | <img src="docs/screenshots/remote-mic-phone-on-air.jpg" alt="The phone page on air: red background, time on air, Mute and Finish buttons (Hungarian interface)" width="280"> |

  ![In the studio: the remote microphone is on air, with its bar at the top and its panel at the bottom right](docs/screenshots/remote-mic-on-air.png)
- **Browser remote**: a control room in a browser, arranged for a desktop, a tablet or a phone. Players with their own times and mix point, the
  whole playlist, the library by category, the cartwall, the end of the hour, the next fixed point and the state of the station.

  ![The browser remote on a desktop: clock and players, the playlist, the playback control and the cartwall (Hungarian interface)](docs/screenshots/browser-remote.png)
- **Streams**: retry rule, and a notification (also by webhook) when a stream is down. **Backup before every database update**,
  with a check and a report; the startup screen shows the progress of the update.
- **Copy, paste or clear an hour** of a generated day, browse past days from the play log, duplicates marked; **validity dates**
  per item; **HARD points on/off** by time; swap a row in one undoable step.
- **Replace the audio file** of an item, or make an **independent copy** (library, right-click); per item: **ending** (fade or
  cold), **rotation** (minimum hours between two plays) and a comment.
- **End warning** (*Settings → Appearance*): in the last seconds of a song (5–60, or off) the remaining time and the progress
  bar light up or flash in a colour of your choice, in the main window, the presenter view and the browser remote control.
- **NexGen layout** (*Layout* menu): the clock at the top left, the player next to it. **Full screen** with Ctrl+F11.
- **Colour schemes** (*Settings → Appearance*): five built-in schemes (Éter dark, Graphite, Midnight blue, High
  contrast, Light) and a theme editor for the base colours (background, panels, buttons, borders, text, secondary
  text, accent, information, OK, error, the three players, the three level meter colours). Changes show at once; your
  own schemes are saved by name and can be exported to and imported from a JSON file. "Keep text readable" (on by
  default) adjusts text that is too close to its background, and text on coloured surfaces follows the fill. The web
  remote page follows the scheme too.
- **On time**: before every fixed-time item (the news at the top of the hour, say) the playlist shows how much is
  missing or over, and suggests a fix: tracks to add, or scheduler-placed tracks to drop or swap for better fitting ones,
  so the fixed item arrives within a few seconds (a small overrun is faded out rather than leaving silence). In
  automatic mode it can do this by itself, up to 30 minutes ahead. **SOFT** fixed points (an ad break at :20 and :40,
  say) have a window with separate early and late sides (2 minutes each by default, per clock slot if needed; the early
  side can be *any amount*, so a soft point never waits and there is never silence before it): inside it nothing is
  added or dropped and the block starts at the end of the playing item; beyond the late side only one scheduled song is
  dropped. Before a **HARD** fixed point (news at :00, a back-timed block) songs that would not even start in time are
  shown struck through in advance and dropped when their turn comes; the last song running into the hard point stays
  only if at least 70 % of it can play (configurable), otherwise a song from later in the list that fits, or a filler
  (an instrumental bed, say) takes its place, or the hard point starts up to 20 seconds early. Ads are never dropped or
  cut by these rules: an ad that would not finish before a hard point moves right after it. When time is missing before a
  fixed point, songs are swapped or added so that the last one plays to its end; a **filler** that
  fades out there is used only when nothing fits. In
  the clock each element can be set to *never dropped* or *dropped first*. A persistent **Auto timing** on/off
  switch (playlist header, *Play* menu, MIDI, browser remote) turns all automatic timing off: the difference is then
  only shown. By default it follows the mode: on in Auto, off in Live Assist and Manual. What it removed stays in its place
  marked *auto removed*, what it put in is marked *auto added*; switching it off brings the first back and takes the second out.
- **Time stretch** (off by default, *Scheduler → Rules → Fixed times*): in Auto mode the last few songs before a fixed point play
  slightly faster or slower at the same pitch (at most ±3 % by default), so that the point comes on time without cutting a song. The
  playlist and the player show the tempo. A song on air never changes. Jingles, ads and speech are never stretched, and a song or a
  whole category can be excluded.
- **Missing files** are found in the background: rows whose file cannot be reached turn red well before they would go on
  air, and the whole library can be checked as well.
- **Program logger**: what goes on air is recorded into hourly MP3 files, old ones are deleted after a set time.
  It records continuously or only in the hours of a weekly schedule (a 7 × 24 grid, the same every week); outside
  them the status bar shows when the next slot starts.
- **Stored passwords are encrypted** (SQL server, streams, remote access, website, webhooks): the key is in a separate file that only
  the user can read, and on Windows it is bound to the Windows user. Settings backups and error reports contain no passwords.
- **Station time zone and clock changes** (*Settings → Clock and time zone*): the programme, log and reports can follow the station's
  own time zone on every computer. In autumn the repeated hour gets its own playlist (02:00 A and 02:00 B); in spring timed events
  and ads of the skipped hour are moved. See [station time](docs/station-time.md).
- **Clock** (Settings → Clock and time zone): a digital clock with per-element font, size, colour and weight, or a studio clock
  (a dot ring with segment digits) that follows the colour scheme. The date can go above or below the clock, in the
  interface language's format, the operating system's, US (MM/DD/YYYY), long English or ISO.
- **Station identification** (*Settings → Station and system*): the station name or call letters next to the clock,
  with ON AIR / IDLE / OFF AIR underneath; text size and colours are adjustable.
- **Start with the system** (*Settings → Station and system*): Éter starts when you log in (Windows, Linux, macOS);
  in automatic mode playback starts too. **External audio editor**: right-click an item in the library → *Open in
  external editor* (Audacity, Audition…); when the file has changed, its length is measured again.
- **Playlist options** (Settings → Playlist): played items can vanish from the playlist automatically, and each item
  kind can be assigned to a player (for example music on B, jingles on A). Both are off by default.
- **Automatic speech recording**: saves speech into separate MP3 files, only while playback has stopped and/or the
  microphone is on (F8, MIDI, button), and only while there is sound. It records the broadcast or a chosen sound card
  input (for example just the microphone, without the music).
- **Play log** with CSV export.
- **Error log:** every error and warning (unexpected exit, crash, interface, database, audio, stream, website, SQL
  server, MIDI, …) in daily text files in the program folder (`logs/`); *Help → Error log folder…*.
  **Diagnostics** (*Settings → Diagnostics*): a watchdog records interface freezes with the main thread's call stack (and a
  memory dump on Windows), plus slow SQL queries, audio stutter and device changes, late items, memory growth and slow
  website responses. *Help → Create error report…* saves a `.zip` with the logs and a system summary, without passwords
  or addresses. Details: [docs/diagnostics.md](docs/diagnostics.md).

| Colour schemes and the theme editor | Preview of the automatic mix |
|---|---|
| ![Settings → Appearance: colour scheme, base colours, player colours](docs/screenshots/colour-schemes.png) | ![Settings → Automatic mix: the preview of a transition between two example items](docs/screenshots/automatic-mix-preview.png) |

| MIDI control with learn mode | External SQL server |
|---|---|
| ![Settings → MIDI: device, last message, actions with Learn buttons](docs/screenshots/midi.png) | ![Settings → SQL server: connection, test, upload and download](docs/screenshots/sql-server.png) |

### Preparation

- **Library** in SQLite with user-defined categories and subcategories of any depth (THE MIX › 80s › Rock; a parent category shows and schedules its whole branch, or only its own items if you choose) (an item can also be in additional categories, e.g. a song in Music and in Christmas), import of files, whole folders and lists (CSV, TXT, M3U; e.g. from StationPlaylist; the category may be a path such as `80s/Rock`), and an item editor
  for title, artist, album, year, category, cue-in, mix-in, intro, outro and cue-out markers (the mix-in point is lined up with the previous item's outro start, so a song with a quiet or fading-in opening segues deeper; an early outro start on a short item lets its dry tail sweep over the next intro; markers can be nudged from the keyboard:
  1–5 to pick, ← → with Shift/Alt for 1 s / 10 ms steps, times typed as 1:23.45).
- **Trim silence** (item editor and bulk, in the library) sets the start point, the outro of jingles and the end point (cue out) where the sound
  falls below a threshold for good; separate thresholds for music and jingles and the tail length are in *Settings → Mix*. A cue out set by hand is kept in bulk.
- **Customisable keyboard shortcuts** for every action (Settings > Keyboard shortcuts): conflict check, per-key reset,
  export/import; Next and Mic can be a right-hand modifier on its own; the cartwall's first nine buttons on 1–9.
- **Clean main window** (the default on new installations; Layout menu or Settings → Appearance): one header row with a ☰ menu, the on-air switches in the On-air control
  panel, a compact mixer, a side rail for requests, notes and info, and panels without title bars while the layout is
  locked. The classic main window stays available; an existing installation keeps the look it had until you switch.
- **Category tree** on the left of the library: types (Music, Jingle, Ad…) with their categories and item counts, the
  maintenance filters, saved searches and disabled items; click to filter, drag items onto a category to add it as an
  extra category (Shift: move). On a narrow panel it folds into a drop-down button.
- **Library maintenance**: built-in filters with counts (no intro, not played for 90 days, never played, missing file,
  no tempo/key, no artist, short/long, possible duplicate, recently imported), saved searches, bulk actions for the
  selected items (category, fixing spaces/capitals, splitting "Artist - Title", analysis, delete) and a **duplicates**
  window that merges copies into one item while keeping their play history and playlist rows.
- **Automatic intro detection** (optional, off by default): a built-in singing detector finds where the vocals come in for music without an intro. It runs
  on your computer. Suggestions are accepted in the item editor or in bulk, uncertain ones are marked, and the accuracy can be checked against your own
  markers. See [Intro detection](docs/intro-detection.md).
- **Scheduler** (on screens below 1920×1080 it opens in its own window): clocks built from categories, fixed-time elements and fills, note rows, copy / paste / duplicate of rows (also between clocks), per-row sweepers and per-element transition styles (back to back, over the previous end, over the next intro, hard fade; “over the next intro” can also be set on an item or a whole category, for example sweepers),
  several week grids switched by hand or by date period, artist (“A and B” counts as two) and title separation, automatic generation ahead of time, continuously or daily at a set time for the next 1–7 days. Items can have an energy (1–5), a tempo (estimated
  from the audio or tapped in), a musical key and dayparts; rules keep slow songs apart, limit energy jumps and tempo
  changes, and a clock slot can ask for an energy band. Fills end close to the next fixed point (the last 1–3 tracks
  are chosen together).
- **Musical key and harmonic mixing**: the library has a Key column, shown in Camelot (8A) or traditional (Am)
  notation (Settings → Analysis). Keys come from the file's tags (TKEY, INITIALKEY), the item editor (manual or
  *Estimate*), or the **background analysis**, which goes through the music at the lowest priority and fills in missing
  tempos and keys – continuously, or only in a time window you set (for example at night); it never overwrites values
  entered by hand or taken from tags. The scheduler's **key rule** (Scheduler → Rules) follows the Camelot wheel: *prefer
  matching* picks a track in a matching key when one is due anyway, *matching only* requires it and relaxes only when
  there is no matching candidate at all. The playlist shows each track's tempo and key and marks transitions that
  break a rule, and *Generate playlists* reports how many transitions keep the tempo and key rules.
- **Mix editor** (on screens below 1920×1080 it opens in its own window, so the on-air view stays visible): set the transition between two or three consecutive items on a timeline: mix point,
  end of the outgoing item, fade curves, cue-in, fade-in, intro, voice tracks (recorded or from file) and
  music ducking, with preview. In the three-item view, drag the third item in front of the second one and
  release: the middle item is overlaid on the transition, with its own lane. Click anywhere in a lane to listen from
  that point. Items that are not music are not faded out by default: they play to their end under the next item.
- **Playlist editor**: build playlists by hand, save them into categories and insert them into
  the main playlist as collapsible blocks.
  Its *Generated days* view edits the on-air playlist of any day from today on (tomorrow's, say) hour by hour:
  every change goes on air at once, missing hours can be generated from their clocks, and played rows are hidden.

  ![Playlist editor → Generated days: the hours of the day, the on-air playlist and the library](docs/screenshots/generated-days.png)
- **Timed events**: send a library item, a saved playlist or a random item of a category (by the repetition rules) into the playlist (as next or at the end),
  or start it on air, once on a date or weekly on chosen days.

### Remote editing

![The remote editor: what is on air, the live playlist and the library of the playout computer](docs/screenshots/remote-editor.png)

The live playlist, the library, the *Log* pages (playlist editor, scheduler, timed events), the *Prod* page, ad campaigns
and song requests of the playout can be used from another Éter computer: edit and record spots, upload audio, preview it, adjust
mixes, build clocks and the week grid, generate playlists on the playout, and change its mix and playlist settings. With the studio's
permission (*Remote live*) it can also control the players, the mode and the cartwall. The connection is encrypted, and audio comes from
the playout, so no shared folder is needed. Most work continues while the connection is down and is sent when it returns. The
playout keeps a searchable log of who changed what. See the
[remote editing guide](docs/remote-editing.md) for setup and user permissions.

### Backup playout

The backup receives the main computer's database and program settings, and can keep its own copy of the audio files.
See the [backup playout guide](docs/backup-playout.md) for setup and takeover behavior.

### Other

- **File tags (ID3, Vorbis, MP4), read-only**: import reads album and year too; the item editor shows all tags and the embedded cover and can take them over; *Re-read tags from the files…* refreshes many items at once (empty fields only, or overwrite); the cover shows in the Info panel. Éter never writes to the audio files.
- English, German, Dutch, French, Brazilian Portuguese and Hungarian interface (Settings → Language); the browser remote follows the browser's language. More languages can be added (or a built-in one corrected) with a plain `translations/<code>.json` file, no rebuild needed – see [docs/TRANSLATING.md](docs/TRANSLATING.md).
- **Command palette** (Ctrl+K): find and add a track, play a cartwall button, open a page or run any menu action from
  one field.
- **Undo / redo in the playlist** (Ctrl+Z, Ctrl+Shift+Z) and multi-row selection (Ctrl/Shift + click).
- **Unsaved work**: Éter asks before quitting when the edited playlist or the mixdown is not saved.
- **Remote control from a browser** (optional, off by default): Éter serves a browser page for viewing and permitted
  playlist or live controls. Use the [browser remote guide](docs/browser-remote.md) for setup and pairing; the
  [protocol specification](docs/remote-control.md) describes its protections.
- **Settings export and import** (Tools menu): layouts, audio devices, MIDI mappings, webhooks and connections of this
  computer to a file, for moving to a new machine.
- **Database export and import** (Settings → Database): a consistent copy of the whole database (library, playlists,
  scheduler, mixes, cartwall, settings – not the audio files) for backups or moving to another computer. Import checks
  the file, backs up the current database first and restarts Éter with the imported one.
- Only one copy can run with the same database: a second copy would play the same playlist at the same time.

| Mix editor with an overlaid item | Scheduler |
|---|---|
| ![Mix editor](docs/screenshots/mix-editor.png) | ![Scheduler](docs/screenshots/scheduler.png) |

![Item editor](docs/screenshots/item-editor.png)

## Install

Minimum systems at a glance: **Linux** x86-64 with glibc 2.39+ (Ubuntu 24.04 and later), **Windows** 10 or 11 (64-bit),
**macOS** 14 or newer (Apple Silicon, or an Intel Mac from 2018 on); optional external SQL server: **MariaDB 10.5+** or
**MySQL 8.0.13+**. Details for every system: [docs/SYSTEM-REQUIREMENTS.md](docs/SYSTEM-REQUIREMENTS.md).

### Linux

Download the latest `Eter-…-x86_64.AppImage` from the Releases page, then:

    chmod +x Eter-*-x86_64.AppImage
    ./Eter-*-x86_64.AppImage

It needs a 64-bit Linux with glibc 2.39 or newer (Ubuntu 24.04 and later, and comparable
distributions) and PipeWire, PulseAudio, ALSA or JACK for sound. The library is stored in
`~/.local/share/eter/library.sqlite`, the settings in `~/.config/Eter/Eter.conf`.

### Windows

Download `Eter-…-win64.zip` from the Releases page, unpack it anywhere and start `eter.exe`
(64-bit Windows 10 or 11); `Eter-szerkeszto.cmd` starts the remote editor, `Eter-tartalek.cmd` the backup playout. The program is not code-signed,
so Windows may show an “unknown publisher” warning on first start. Sound goes through WASAPI. The library is
stored in `%LOCALAPPDATA%\eter\library.sqlite`, the settings in the registry under
`HKEY_CURRENT_USER\Software\Eter`.

The Windows build has been tested far less than the Linux one.

### macOS (Apple Silicon and Intel)

Download `Eter-…-macos-arm64.dmg` (M1/M2/M3/M4 Macs) or `Eter-…-macos-x86_64.dmg` (Intel Macs) from the Releases
page, open it and drag `Eter.app` into Applications (macOS 14 or newer; on Intel that means a 2018 or newer Mac). The app is not signed with an Apple developer certificate, so the first time macOS
refuses to open it: right-click `Eter.app` → Open → Open (or System Settings → Privacy & Security → Open Anyway); the
`Read me` file in the disk image has the details. The remote editor: File → Remote editor, or
`/Applications/Eter.app/Contents/MacOS/eter --editor`. The library is stored in
`~/Library/Application Support/eter/library.sqlite`, the log in `~/Library/Logs/Eter`. MIDI control is not available
on macOS yet. The first time a microphone or line input is used, macOS asks for
permission. The macOS build is new and the least tested of the three.

### Both

Audio files are never copied or modified; the library only refers to them. Databases from older versions
are upgraded automatically on first start. To back up the database or move it to another computer, use
Settings → Database (export, import).

Settings → General and audio chooses a sound card for each player (A, B, C), the preview and the cartwall; Settings → Now playing
sets up the title file and the Icecast update.

Useful options: `--editor` (remote editor), `--backup` (backup playout), `--backend NAME` (`pulseaudio`, `alsa`, `jack` on Linux;
`wasapi`, `dsound` on Windows), `--db FILE` (use another database), `--selftest FILE` (check the audio
engine with an audio file), `--help`.

## Build from source

### Linux

On Ubuntu 24.04 or newer:

    sudo apt install build-essential cmake ninja-build nasm git curl \
        qt6-base-dev libqt6sql6-sqlite qt6-wayland libgl1-mesa-dev libmp3lame-dev libvorbis-dev libsodium-dev
    scripts/build_ffmpeg.sh      # small static FFmpeg with audio decoders only, into third_party/ffmpeg
    cmake -S . -B build/release -G Ninja
    cmake --build build/release
    build/release/eter

To package the AppImage (downloads linuxdeploy on first use):

    scripts/build_appimage.sh    # result: build/Eter-<version>-x86_64.AppImage

### Windows

In an [MSYS2](https://www.msys2.org/) **UCRT64** shell:

    pacman -S --needed git make diffutils zip mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake \
        mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-nasm mingw-w64-ucrt-x86_64-qt6-base \
        mingw-w64-ucrt-x86_64-lame mingw-w64-ucrt-x86_64-libvorbis mingw-w64-ucrt-x86_64-libsodium
    scripts/build_ffmpeg.sh
    scripts/build_windows.sh     # result: build/Eter-<version>-win64.zip

From VS Code: install MSYS2 to its default place (`C:\msys64`), open the project folder, then
Terminal → Run Task… and run the tasks named “Éter: 1 … 4” in order (the first two only once).
Afterwards Ctrl+Shift+B rebuilds the package. Keep the project in a path without spaces or
accented letters, for example `C:\eter`.

### macOS (Apple Silicon and Intel)

With [Homebrew](https://brew.sh/):

    brew install cmake ninja qt lame libvorbis libogg mpg123 libsodium nasm
    sh scripts/build_ffmpeg.sh
    sh scripts/build_macos.sh    # result: build/Eter-<version>-macos-<arm64|x86_64>.dmg

The script builds for the architecture of the Mac it runs on (`nasm` is only needed on Intel).

### Releases

Pushing a tag such as `v0.29.3` makes the GitHub workflow in `.github/workflows/build.yml`
build the AppImage, the Windows zip and the macOS disk image and attach them to a release.

### Website

The project website ([eter.co.hu](https://eter.co.hu)) is built from `site/` by
`.github/workflows/pages.yml` after every push to `main`: an English summary of the features, the screenshots from
`docs/screenshots`, and the newest section of `CHANGELOG.md` as "What's new". The download buttons look up the files
of the latest release in the browser, so a new release needs no change to the site. One-time setup on GitHub:
*Settings → Pages → Build and deployment → Source: GitHub Actions*. Local preview:
`python3 scripts/build_site.py`, then open `build/site/index.html`.

## Source layout

- `src/audio` – decoder (FFmpeg → 48 kHz stereo), sources (decode thread and ring buffer),
  engine (miniaudio: outputs, routing, mixing, recording)
- `src/ui` – main window, players, library, scheduler, mix editor and mini mix editor, playlist editor,
  cartwall, timed events, remote editor
- `src/net` – remote editing protocol (encrypted, HMAC login), server and client, the two-way copy of the tables, the audio download; website sync
- `wordpress/eter-radio` – the WordPress plugin (pack it with `scripts/build_wp_plugin.sh`)
- `web/eter-web` – the universal web module (pack it with `scripts/build_web_module.sh`)
- `src/core` – missing file check, now playing output (title file, Icecast update)
- `src/db` – SQLite layer and migrations; `schema.sql` – the database schema
- `src/sched` – playlist generation
- `packaging` – desktop entry, Windows resources, the libproxy stand-in used in the AppImage
- `i18n/en.json`, `i18n/de.json`, `i18n/nl.json`, `i18n/pt.json`, `i18n/fr.json` – English, German, Dutch, Brazilian Portuguese and French interface text (see [CONTRIBUTING.md](CONTRIBUTING.md)); `translations/` – external language files; `scripts/i18n_tool.py` – translator export/import/check

Source comments are in Hungarian. The changes of each version are listed in [CHANGELOG.md](CHANGELOG.md); a summary of what is new since 0.18 is in
[docs/whats-new-since-0.18.md](docs/whats-new-since-0.18.md).

## Credits

Designed and directed by laczfy001. The code was written with Claude, Anthropic's AI assistant.

## Licence

Éter is free software under the [GNU General Public License v3.0 or later](LICENSE).
Third-party components and their licences are listed in
[THIRD-PARTY-NOTICES.md](THIRD-PARTY-NOTICES.md).
