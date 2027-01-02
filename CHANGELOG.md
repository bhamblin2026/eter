# Changelog

## 0.168.0

### Changed
- **“Item volume” is now called ReplayGain** (Settings → General and audio). It works on measured loudness (LUFS); no tags are written.
- The ReplayGain target loudness can be set up to **0 LUFS** (the limit was −8). The peak limit still applies, so a very high target
  only takes effect as far as the peak setting allows.

### Added
- **Settings → MIDI:** an option to make the top of the OUT master MIDI fader +6 dB. Off by default (0 dB, as before).

### Fixed
- Moving the OUT master fader no longer moves the level meters of the other faders and players; they show their own channel level.
- On large libraries the window no longer freezes when the target loudness or peak limit is changed: the recalculation runs in small
  steps in the background and continues after a restart if the program was closed before it finished.
- Measuring the library no longer causes the whole library to be reloaded after each measured item.

## 0.167.0

### Added
- **Settings → Storage and paths.** A common data folder, with an own location per type: artist images, voice tracks, recordings,
  hooks, mixdown projects and files, logger, talk recordings, audio backup, database backups and logs. The database stays where it is.
  When a folder changes you choose whether existing files stay or are copied (the originals are kept and the paths are updated).
  If a folder is unavailable, the program saves to the default location, says so on the status bar, and returns to your folder later.
- **Cartwall playback mode per wall:** *Mix* (as before) or *Exclusive* (a new cart stops the one playing on the same wall).
- **Logger source:** the main output or a sound card input, with a level meter. Optionally records the program output while the
  input is lost. The Logger and the stream encoder can use the same input at the same time.

### Fixed
- A stream and the talk recorder set to the same input took the audio from each other; the stream could get nothing.
- Clearing the artist data cache now deletes only the program's own image files.

## 0.166.1

### Fixed
- Auto timing: repeated recalculation could take out more and more scheduled songs and put long fill items in their place. Swapping
  a scheduled song for a library item is now limited to two songs per fixed point, and with a shortfall a song is only taken out if
  the swap brings the time right.
- Auto timing: if the time changes and there is a shortfall, songs it removed earlier are now put back first, instead of adding
  more fill items next to them.

## 0.166.0

### Added
- **Browser studio: Schedule page.** Week grid (assign a clock to hours, clear, switch the active grid), playlist generation for chosen
  days and hours, and clock editing: new, copy, delete, name, colour, fill category, and every element type with its settings; add,
  duplicate, delete and reorder elements. Undo for your own last grid or clock change. Needs the new **Schedule** right, given per device.
- Saving an element is refused if the clock changed in the meantime. Rules, weights, injections, grid periods and new grids stay in the studio.

### Fixed
- Browser studio: the control room no longer stays visible for a moment after switching to another page.
- Browser studio, Log page: choosing another day while the list was loading could jump back to the previous day.

## 0.165.0

### Added
- **Browser studio: Log page.** Any day and hour: insert from the library, move (drag or tap), replace, delete and undo from the
  browser, with the studio's locks and protections. Aired, playing and loaded rows are read only. Needs the *Playlist* right to edit.
- **Browser studio: Reports page.** Play log and ad proof of play for up to 92 days, filtered by date, type and text, with CSV download.
  Needs the new **Reports** right, given per device.
- Desktop, tablet and phone layouts. Playlist generation and clocks are not in the browser yet.

## 0.164.0

### Added
- **Hook promo song selection** (clock element): *the next songs* (as before), *random from the hour*, or *random from a time window* (5–240 minutes).
  The chosen songs play in playlist order and stay chosen while they remain in place.
- *Songs skipped*: leave out the first few songs after the promo (0–10).
- *A song in only one promo per hour*. Database schema 49.

## 0.163.0

### Added
- **Ad block length and filling** (per block group): target length and tolerance; *Fill automatically up to the target length* from categories in
  priority order (with a per-block limit), placed after, before or between the ads. Filler is not an ad airing. Database schema 48.
- **Block warnings**: the block header in the playlist shows *OK*, *underfilled*, *overfilled* or *late*; the Ads page lists the day's blocks with their
  state, and a click jumps to the block.
- **Item and block progress bar** below the clock, with countdowns; outside a block it shows the stretch up to the next fixed time.
- **Unattended start**: after 3 unexpected stops within 10 minutes the program starts in **maintenance mode** (nothing starts by itself); it can also be
  switched on from the *Tools* menu. Optional automatic restart after a crash (off by default). *Settings → Station*.

## 0.162.0

### Added
- **Hour bar** above the playlist (0–23): click an hour to jump to it. It marks the hour on air, the hour in view and hours where a fixed time is not met;
  with a playlist over several days a day button appears.

### Changed
- The buttons above the playlist, and the two in the fixed-time bar, are **icons of one size** without captions; the description appears on hover.
  *Emergency* stays at the right end.

## 0.161.0

### Added
- **END and FADE + GO** buttons under *Next*, with keyboard shortcut, MIDI, remote-control and Stream Deck actions (plugin 0.2.0). *END* plays the current item to
  its end and then stops, in every mode; *FADE + GO* fades it out and starts the next one without overlap.
- **Private cartwalls.** With users switched on, a wall can be shared or visible to one user only. Existing walls stay shared.
- **Five-band equaliser per output** (80 Hz to 10 kHz, ±12 dB, presets), ahead of the levelling. Stream and recording are not changed.
- **Backup playout takes over program settings and, optionally, the audio files**, so it can work without a shared folder. *Sync now* button and status line.

### Changed
- The playlist's right-click menu separates what affects this row only from what affects the library item.
- The database format is now version 47. Update every computer that shares a database, the backup playout included.

## 0.160.1

### Fixed
- **Hooks in the hook promo now blend into what follows.** The SFX or the closing jingle used to start only after the hook had faded out completely, so the hook
  still sounded cut. Now the mix point of a hook is the start of its fade-out: the next element starts there and the hook fades out under it. The default fade-out
  is 0.25 s (*Hook fade-out* on the hook promo element). Promos already made are mixed again.

## 0.160.0

### Changed
- **Cartwall: the length of each button is shown under its label**, all the time, not only while it plays. While a button plays, its remaining time is shown in
  the top corner as before. On a button too low for an extra line, the length stays in the top corner.

## 0.159.5

### Fixed
- **False emergency “silence on air” while audio was playing.** After a hook promo was created or rendered, the whole library was reloaded on the main thread.
  On a server with a large library (about 60,000 items on MariaDB) this took several seconds, twice, and the interface froze. The silence watchdog then counted
  the freeze as silence and raised the emergency, although the audio played on in the background. The library now takes only the changed item, and the silence
  watchdog counts only the time up to its last level reading, so a frozen interface is no longer taken for silence. Real silence still raises the emergency.

## 0.159.4

### Fixed
- **The sweeper of a fixed-time song was skipped.** When a song was fixed to a time, for example the top of the hour, the items before it were skipped when its time
  came, and its own sweeper was skipped with them, even when the song had enough intro. The sweeper now stays with the fixed song and plays over its intro. The same
  applies to *Skip to the fixed point* and to Auto timing.

## 0.159.3

### Fixed
- **A sweeper could play over the wrong song after Auto timing.** When Auto timing inserted music before a fixed-time song, the new song could land between the
  fixed song and its sweeper, so the sweeper played over a song from another category. Inserted songs now go before the sweeper, which stays with its own song.
- **A skipped song's sweeper went onto the next song.** When Auto timing (or the user) takes a song out, its sweeper is taken out with it, and comes back with it when
  the song returns. A sweeper never moves on to another song.

## 0.159.2

### Fixed
- **Hooks sounded cut off before the SFX.** The SFX started while the hook was still fading out, so a loud SFX hid the fade. Now each hook fades out completely,
  and the SFX or the outro jingle starts right after.
  - The fade length can be set: *Hook fade-out* on the hook promo element (default 0.2 s, 0.05–2 s). It applies to all hook promos; those already made are mixed again.

## 0.159.1

### Fixed
- **Hour only half filled when “own items only” was ticked** for a category whose songs are all in its subcategories. The element found nothing, so the hour
  ended about halfway and the playlist ran out. The scheduler now picks from the whole branch in this case and writes a warning to the log.
  - The clock shows it: the element is marked *no items of its own: picks from the whole branch*, and the option shows how many items are directly in the category,
    for example *own items only (0)*. The list of categories shows the count of the whole branch.

## 0.159.0

### Added
- **Sweeper at the end of the intro.** *Scheduler → Rules → Sweeper position*: *ends at the end of the intro* starts the sweeper just late enough to end exactly
  when the vocals begin. With a 15 s intro and a 4 s sweeper it starts 11 s into the song. It is worked out for every song and sweeper from the intro marker,
  when the song is about to start, so a changed marker or order is followed.
  - The existing setting still decides first: if the sweeper is longer than the intro, it plays on its own, is skipped, or starts at the beginning of the song, as before.
  - It also applies to the jingle or sweeper laid over the intro of a requested song.
  - A sweeper dragged by hand in the Mix editor stays where it was put. The default is unchanged (starts at the beginning).

## 0.158.0

### Added
- **Block groups in Commercial.** Breaks can be sorted into named, coloured groups on *Commercial → Block slots and delivery*, for example commercials at :10 and :40 and
  short programs at :25. Each campaign selects the group it uses.
  - A campaign never goes into a break of another group, even if its own breaks are full, empty or missing.
  - Each group has its own block length, number of spots, block intro and outro, and HARD timing.
  - The *Ad block* clock element can select the group. Its number counts within the group, so existing clocks do not shift.
  - The block has the name of its group in the playlist. The campaign list and the reports can be filtered by group.
  - Existing breaks and campaigns stay together in the default group.
- **F2 opens the item editor** for the item selected in the library or the playlist, next to Ctrl+E. Both can be changed under *Shortcuts*; if F2 is already used for
  something else, that stays. It also works in the library of the remote editor.
- **Full-screen item editor**: the *Full screen* button or F11, with a larger waveform. The program remembers it.
- **More in the Info panel**: genre, tempo, key, energy, all categories, loudness, number, client, talent, comment, number of plays (all, 7 and 30 days), last airing, number of
  requests, date added, validity.

### Changed
- With *Selected*, the Info panel also shows the item selected in the playlist, not only in the library.

Database schema 46 (updated by itself at the first start).

## 0.157.0

### Added
- **Hook promos in the clock.** A new clock element, *Hook promo*: intro jingle, hook 1, SFX, hook 2, SFX, hook 3, outro jingle. The number of songs (1–5) can be set;
  each jingle and the SFX can be a specific item, a random one from a category, or left out.
  - The hooks come from the songs that really follow it in the playlist. If the order changes, the promo is mixed again until shortly before it airs.
  - It is a single playlist row named after the songs. Hooks do not count as plays and do not affect the repeat rules.
  - If no song follows, the promo is skipped.
- **Hook in and Hook out markers** in the item editor (keys 6 and 7), with *▶ Hook* to listen and *Find hook* to get a suggestion. For songs without markers the
  program picks an excerpt from the loudest part, or skips them if *only songs with a marked hook* is on.

Database schema 45 (updated by itself at the first start).

## 0.156.0

### Added
- **Campaign from a category.** In *Commercial → Campaigns*, a campaign can take **a random item from a category** for each scheduled broadcast instead of chosen
  spots. Items played longest ago come first, new items join by themselves, expired or missing ones are left out, and the real lengths count when the hours are generated.

### Fixed
- **Scheduler: the estimated clock length** left out tracks that belong to a category only as an additional category, as well as tracks in subcategories. Weighted
  slots now count all their categories, and disabled items no longer distort the average.

Database schema 44 (updated by itself at the first start).

## 0.155.0

### Added
- **Jingle or sweeper before a requested song.** *Settings → Website → Before the requested song*: one item from the library, or a random item from a category
  (chosen by the scheduler's repeat rules). It plays on its own before the song, or over the song's intro if it fits there. With several requests in a row it can be
  limited to the first one. The jingle is moved, skipped and removed together with the song.

## 0.154.1

### Fixed
- **Item editor: Save can always be reached.** Opening *The file's tags* could make the window taller than the screen. The part above the buttons now scrolls, and
  the row with *Save* stays visible, also on low screens.
- **Item editor: the waveform is no longer stretched** after *The file's tags* is closed; the window returns to its earlier height.

## 0.154.0

### Added
- **Analyse now** in the item editor: loudness, cue in, intro, cue out, tempo and key of the open item are measured right away, ahead of the background analysis.
  The present and the new values are shown side by side, and only the ticked ones are taken.
- **Find details** in the item editor: title, artist, album and year from **MusicBrainz** (no key) and **Discogs** (with your own free key). Only data that Discogs
  releases as free to use is taken.
- **Cover for each item**, from an image file, the tag of the audio file, or (off by default) the Cover Art Archive. Shown in the editor and the Info panel.

### Fixed
- An item whose editor was closed with the window's own close button could not be opened again until another item had been edited.

## 0.153.1

### Fixed
- **Audio output lost while playing.** When something changes in the audio chain outside Éter (mixer or sound card switched off, driver or sound system
  restarted), Éter now restarts the output by itself, and the item on air continues from where it stopped. Until now it stayed silent, with only the alarm
  sounding on the preview output. Closing a lost PulseAudio/PipeWire device can no longer freeze the program.
- **Phone remote: the playlist no longer jumps** when *Move* is chosen, when the target row is tapped, or when rows above change.

### Added
- **Settings → Emergency programme → Lost audio output**: number of tries, time between tries, and whether the default output takes over if the chosen device
  does not come back. The chosen device is used again once it returns.
- **Restart audio devices** in the *Emergency…* menu and in the settings.

## 0.153.0

### Added
- **Third sweeper mode: “skip if the intro is too short”** (*Scheduler → Rules → Generation and sweepers → Sweeper*). A sweeper is placed only before music, and
  only if its whole length fits within the song's intro; from the category one that fits is chosen. Otherwise it is left out and does not play on its own
  either. It is checked again just before air, in case the playlist or the intro has changed.
- **Timed events: random item from a category**. At every occurrence one item is chosen from the category and its subcategories, at random from those played
  longest ago, following the repetition rules, validity and dayparts. New items in the category join in by themselves.

### Changed
- Database schema 43. The database is updated at the first start, after a backup copy; with a shared server database, update every computer.

## 0.152.0

### Added
- **Alternating row background** in the library, Production, the play log and the other lists (*Settings → Appearance → Lists*). The background of every second
  row and the text colour of the lists can be chosen, and the stripes can also be switched on in the playlist.

### Fixed
- **Empty space in place of switched-off library columns** after a restart: the header kept the width of the hidden columns, and the last columns slid out of
  view.
- Switching a column off or on no longer counts as setting a width by hand; a column switched back on returns with its earlier width.
- The set of visible library columns now belongs to the workspace, like their order and width.

## 0.151.2

### Fixed
- **No sound on macOS**: CoreAudio was missing from the automatic list of audio systems, so the program fell back to the silent output and offered only
  "NULL Playback Device". CoreAudio is now used by default, and can be chosen in *Settings → Audio devices* and with `--backend coreaudio`.
- macOS: the app now states why it needs the microphone. Without this, macOS would close the program when an input is opened.

### Added
- A warning when no working audio system is found and the program runs silently.
- The audio self-test fails if the platform's own audio system is missing from the automatic list.

## 0.151.1

### Fixed
- **Skipped songs were sent to the website.** Songs removed by Auto timing, or skipped by hand, appeared in the *Up next* list without a time. They are no
  longer sent, neither to the WordPress plugin nor to Éter Web (PHP). The website modules do not need an update.

## 0.151.0

### Added
- **Daily generation at a set time**: *Scheduler → Rules → Generation and sweepers → When to generate* can be *daily*, for example at 23:45 for the next
  1–7 full days. Only missing hours are created. If the computer was off at that time, it catches up at the next start; if the list would run out earlier,
  the next hour is still created by itself.
- **Scroll bar under the waveform** in the item editor and the spot editor, shown when zoomed in.
- **Category tree on the Production page**: grouped by type like the library, with subcategories that can be folded. Selecting a type shows all its items.

## 0.150.1

### Fixed
- **The playing item was lost from view** after the playlist had been scrolled, until the *On air* button was pressed. The list now returns to it after
  30 seconds without scrolling or clicking (*Settings → Station and system → Scrolled-away playlist*; can be changed or switched off).
- **A sweeper with its own outro marker talked over songs without an intro.** Such a song now starts when the sweeper ends; with a short intro, just late enough
  for the sweeper to finish before the vocals. A tail of up to 1 second may still overlap. A transition saved by hand is not changed, and
  *Scheduler → Rules → Sweeper: always* keeps the old behaviour.
- Category names on the *Production* page were cut off, and could overlap with a larger font.

## 0.150.0

### Added
- **Switching Auto timing off takes its effect back**: songs it removed before a fixed time return to their place, and fillers it added go out. The item on air,
  locked rows and rows moved or changed by hand are left alone. It is one step, and Ctrl+Z undoes it.
- Rows show what Auto timing did: *auto removed* and *auto added*. The marks survive a restart.
- **Restore a single removed song** from its context menu, also while Auto timing is on; Auto timing will not remove it again.

### Changed
- Auto timing now follows the mode by default: on in Auto, off in Live Assist and Manual. Stations that had switched it off keep the manual switch
  (*Scheduler → Rules → Fixed times*).
- A manual override of the switch now survives a restart, until the next mode change.
- Songs removed by Auto timing stay in their place in the playlist, greyed out, until the fixed time passes.

### Fixed
- Starting in the middle of the hour could jump to a fixed-time item that was not due yet and play it too early, when the items before it were already over
  by the estimate. The last item before the fixed time plays now.

## 0.149.0

### Added
- **Copy, cut and paste in the playlist**: Ctrl+C, Ctrl+X, Ctrl+V and the context menu, for one or more rows or a whole block. Transitions (those saved in the Mix editor
  too), notes and overlays come along. A copy counts as added by hand and has no fixed time; the first paste after a cut moves the rows. Locks and protected
  programmes are respected, campaign ads cannot be copied, and every step can be undone.
- **Several genres in one field**, separated by commas, semicolons or slashes. For the rule *Same genre in a row* one genre in common is enough. The suggestions
  in the item editor and in the library list single genres.

### Fixed
- With several rows selected, the program could freeze at certain widths of the playlist panel, because the selection bar kept resizing itself.

## 0.148.0

### Added
- **Starting in the middle of the hour**: when Éter starts again, the playlist continues at the estimated position instead of the first unplayed item of the
  hour. In Auto mode this happens by itself; in Live Assist and Manual mode Éter asks (in Live Assist it goes on after 30 seconds without an answer).
  It counts from the end of the last item played, or from the start of the hour, and respects fixed times. After a short stop it goes on with the next item.
  Items added by hand, locked items and protected ads are kept; skipped ads are reported. The step can be undone. *Settings → Station* changes the behaviour.

### Fixed
- After a restart in the middle of the hour, a new order of the playlist was not always saved, because it collided with the rows already played.

## 0.147.1

### Fixed
- **The outro marker of a short item (up to 30 s) was ignored** when the item or its category was set to *Over the next song's intro*: the sweeper started together
  with the song until the transition was saved by hand. Its own outro marker is now used; a transition set in the clock or in the playlist row still comes first.
- The Mix editor and the transition opened in the playlist did not show the transition set in the clock, the item or the category, nor the Mix in point.
  They now show what will be played.
- Changes to the Mix in point, the fade-out and the ending of an item reach the playlist at once.

## 0.147.0

### Added
- **New intro detection**: a built-in singing detector (a small neural network, 1 MB, running on your computer) finds where sustained singing starts, and
  the sound itself gives the exact place. Instrumentals get no marker. See [Intro detection](docs/intro-detection.md).
- Uncertain suggestions are marked with a question mark, and have their own filter in the library.
- *Settings → Analysis → Check detection…* compares the detection with the intros you marked by hand, and can save the result to a text file.
- *Recalculate old automatic markers…* replaces the intros written by the old method. Intros set by hand are not touched.

### Changed
- Intro suggestions of the old method that were not accepted are calculated again in the background.
- Writing detected intros straight in is off after this update even if it was on, and it now writes only confident results.
- The pause between two songs of the background analysis is shorter when a song took little time.
- Database schema 42.

## 0.146.0

### Added
- **French interface** (*Settings → Language → Français*): all 6255 texts, French date and number formats, and the browser pages (remote control, remote
  microphone, voice track), which follow the language of the browser. Corrections from native speakers are welcome, see
  [Translating](docs/TRANSLATING.md).
- Artist biographies from TheAudioDB in French and Portuguese, where available.

### Fixed
- In the log of remote changes, the history of numbers and the received voice tracks, a column heading said “Off” instead of the user or the device in
  every language except Hungarian.
- In languages with longer words, buttons of the scheduler covered the week grid selector.

## 0.145.0

### Added
- **Versions and rotation**: a cart number with several versions can rotate in order, at random or by weight, optionally never the same one twice in a row.
  Expired, disabled and missing versions and those outside their dayparts are left out. See [Versions and rotation](docs/cart-rotation.md).
- The version is decided when the row is loaded into a player. Until then the playlist shows the expected one, and it follows every change.
- If no version can play: skip the row with a warning, play another number, or play the most recently valid version (not for ads).
- *Fix version* and *Back to rotation* in the context menu of the playlist. *Load by number* with a version keeps that version.
- Rotating numbers in the scheduler, in ad campaigns and on the cartwall.
- A window for the versions of a number, with a preview of the next ten plays.

### Changed
- The time before a fixed point is filled by the same rule as before; for rotating numbers it uses the length of the expected version.
- Database schema 41.

## 0.144.0

### Added
- **Numbering** (*Settings → Numbering*): the form of cart numbers (short, or up to 7 + 3 digits with leading zeros), ranges for types and categories,
  automatic numbers for new items, blocked ranges and rules. The defaults keep everything as it was. See [Cart numbers](docs/cart-numbers.md).
- **Manage numbers** (*Database → Manage numbers…*): occupancy of each range, reservations, conflicts, items without a number, bulk assignment and
  renumbering with a preview, CSV import and export, and a history that can be undone.
- A number and version can belong to one item only, enforced by the database, also between two computers.
- Numbers in the playlist, on the players and on the cartwall (optional), a *Number* column in the library, and number and version in the item editor.
- **Load by number** (Ctrl+G) into the playlist, a player or the cartwall. The library search finds numbers.
- The columns of the library can be shown and hidden by right-clicking the header.

### Changed
- Database schema 40.

## 0.143.0

### Added
- **Voice tracking in the browser** (*Settings → Remote microphone → Voice track from the browser*, off by default): a paired phone, tablet or laptop
  downloads an hour with the end and the beginning of the songs, records speech between them, also without a connection, and sends only the voice.
  The transition is played on air as it was recorded.
- **Received voice tracks** (*Tools → Received voice tracks…*, and a button next to the playlist): listen, approve or reject. Approval is the default;
  a device can get the right to do without it. A recording whose place has changed, is cued or locked always waits.
  See [Voice tracking in the browser](docs/browser-voice-tracking.md).

## 0.142.0

### Added
- **Audio buses** (*Settings → Audio buses*, off by default): PGM, AUD, AUX and CUE, with a matrix of sources and buses, a sound card and level for each
  bus, and bus buttons and meters in the mixer. AUD and AUX can feed a stream encoder. See [Audio buses](docs/audio-buses.md).
- **Live inputs** on the buses: the studio microphone, opened by the Mic button, and a line input, both with a fader.
- **Audition on a player**: a player taken off PGM plays without going on air, without changing the playlist and without a log entry. In Live Assist and
  Auto mode the players are always on PGM.

## 0.141.0

### Added
- **Sign-in and permissions** (*Settings → Users*, off by default): users sign in with a password, and their role decides what they may change. Ten
  permissions with yes, ask and no; own roles; one-time permission with a colleague's password; sign-out after inactivity; a sign-in log. Playout, timed
  events, MIDI and remote devices work without signing in. See [Sign-in and permissions](docs/sign-in-and-permissions.md).
- **Stations** (*Settings → Stations*, or double-click the station name): several stations on one computer, each with its own database, streams, users
  and settings. Changing the station restarts Éter. `eter --station <id>` starts a given one.

## 0.140.0

### Added
- **Emergency programme** (*Settings → Emergency programme*, off by default): a saved playlist starts when there is silence on air, nothing left to
  play, a lost network drive or SQL server, or when no stream is sending; also by hand from the *Emergency* button, a shortcut, MIDI or the browser
  remote. Its files are copied to the playout computer. The normal playlist does not change, and the normal programme returns by itself once it has
  been playable for 15 seconds and the item has ended. A hard fixed point still starts on time. With acknowledgement, history and a preview test.
  See [Emergency programme](docs/emergency-programme.md).

### Fixed
- When a network drive was lost, every waiting row could be marked as failed within seconds. The rows now wait, and playback goes on when the files
  are back. A single missing file is still skipped.

## 0.139.0

### Added
- **Looping cartwall buttons**: right-click a button and choose *Loop until stopped*. The sound repeats without a gap between its Cue In and Cue
  Out points. A round arrow marks these buttons, in the browser remote too while they play.
- **Workspace shown at startup** (*Settings → Station and system*): the Control Room as before, the last one, a fixed one, or ask. A saved layout
  can be loaded with it. It is set for each computer, and it never asks in automatic mode.

### Changed
- **Quitting while something is playing** now offers *Minimize*, *Close other windows*, *Quit* and *Cancel*. Cancel is the default.
- If a monitor is unplugged or its resolution changes, windows that ended up out of sight move to the nearest screen. Until now this was only
  checked at startup.
- The database schema is now version 39. The database is backed up before the update, as usual.

## 0.138.0

### Added
- **Locks**: lock selected items, their order, a block, an hour or a whole day, with a note. Regenerating does not overwrite a locked hour, and
  automatic adjustment before fixed points does not swap or remove locked items. Changing a locked part asks first. See
  [Locks, log import and versions](docs/locks-and-log-import.md).
  - A hard fixed point still starts on time and may fade out a locked song. Use a protected programme if nothing may interrupt it.
  - Remote editors and the browser remote cannot change locked parts.
- **Log import**: read the playlist of a day or some hours from CSV, TSV, other delimited text, JSON or extended M3U. You set what each column
  means and can save it as a format.
  - The file is compared with the current day before anything changes. Missing, disabled and expired items, clashing timed events, early
    repeats and length differences are listed.
  - The chosen hours are installed in one step. The playing and the loaded item and all other hours stay.
  - *Save the day as CSV* writes the current day in the same form.
- **Versions**: Éter saves the state of a day before an import, a regeneration, a change to a locked part and a restore, and you can save one
  yourself. Compare a version with the current day and restore the hours you choose. Versions are kept for 30 days.
- Several rows can be selected, moved and deleted together in the generated days.
- `scripts/check_fix_fill.sh` checks that no song of a few seconds is placed before a fixed point.

### Changed
- The database schema is now version 38. The database is backed up before the update, as usual.

### Fixed
- A watched external playlist no longer adds items to an hour that is reserved or covered by a protected programme.

## 0.137.1

### Fixed
- **No more songs of a few seconds before a fixed point.** Since 0.116.1 a song cut off by the fixed point counted as an almost perfect fit, so a
  gap of 4 or 19 seconds, or of a minute, was filled with a whole song that faded out right away.
  - *Automatic fill, trim and swap* swaps songs again when time is missing, as it did before 0.116.1, so that the song before the fixed point
    plays to its end. A song is only taken out when another one takes its place exactly, never to make room for a filler.
  - A song of which only a small part could play is a last resort: it is used only when nothing fits and there would be silence.
  - If the gap is not longer than the time by which a hard point may start early (20 seconds by default), nothing is added.
  - A filler that has become too short because the playlist changed is replaced or removed.
  - Generated hours no longer end with such a song before a fixed point if the gap is that short.
- Before a hard point, a song that would be cut is no longer replaced by an even longer one, unless a filler category is set.

## 0.137.0

### Added
- **Protected programmes**: a recording, a saved playlist or a block that plays from start to end, even over several hours. No fixed point, timed
  event or automatic adjustment breaks it up. See [Protected programmes](docs/protected-programmes.md).
  - Insert it from *Log → Playlist editor → Generated days*, or as the new timed event action *Start as a protected programme*.
  - Give the start, or the time when it must end.
  - **Natural playback** plays the whole file, silence included, without crossfades.
  - The original content of the covered hours is set aside and can be restored.
  - Ad breaks play before and after it, between two items, or are skipped.
  - You choose what comes after it. What was missed during it is not played later.
  - The control room shows its progress, its end and what was skipped. *Next* asks before it cuts the programme.
- **Continue after a restart**: if Éter restarts during a protected programme, it continues where the programme would be by the exact time, or as
  you set it.
- **Reserved hours**: an hour can be left empty on purpose. The scheduler does not build it and it does not count as missing.

### Changed
- With *Ads are never dropped* on, ads that are still waiting when the hour changes are kept too.
- The database schema is now version 37. The database is backed up before the update, as usual.

## 0.136.0

### Added
- **Mixing consoles over Ember+** (*Settings → Mixing console*, off by default, **experimental**): the faders and buttons of a console on the
  network, for example a DHD, start and stop the players, the microphone, the cartwall and *Next*. The lamps and displays of the console can show
  what Éter is doing. See [Mixing console](docs/mixing-console.md).
  - Choose the signals from the list the console gives, or press the button on the console and let Éter learn it.
  - **Test mode** writes the signals to a log without starting anything.
  - Assignments can be saved to a console profile and loaded on another computer.
  - Nothing is started when Éter connects, and nothing stops if the connection is lost.
- It was tested with a simulated console only. **If you have a console with Ember+, please try it and send us the log.**

### Changed
- The settings export has the mixing console together with the MIDI controllers.

## 0.135.0

### Added
- **The browser remote is now a control room** (*Settings → Remote control (browser)*). It replaces the old single page; paired devices
  and their rights stay as they are. See [Browser remote control](docs/browser-remote.md).
  - Every player shows its own remaining time, progress and mix point. The clock, the end of the hour and the next fixed point are always in
    view.
  - **The whole playlist**, not only the first 60 rows. A library item can be inserted before any waiting row.
  - **The library by category**, ordered by title, artist or newest.
  - The cartwall shows what is playing and for how long, and can stop all the carts.
- **Layouts for a desktop, a tablet and a phone.** The phone has tabs at the bottom, with the item on air and *Next* always at hand.

### Changed
- On a phone, *Next* asks before it starts the next item.
- A device sees only the buttons it has a right to; before, the others were there but greyed out.
- The lengths in the browser count with *Cue In* and *Cue Out*.

## 0.134.1

### Fixed
- **An item now always stops at its Cue Out.** A jingle with an *Outro* and a *Cue Out* point played on to the end of the file under the next
  track, unless a fade-out time was set too. The end is now kept in every case: before the next item, as the last item, with the automatic
  mix, laid over another item, as a voice track, and on the cartwall. It stops there exactly, without a click.
- The automatic mix ignored the audio after the *Cue Out* only when it was silent. Now it plans the transition as if the item ended there.
- Cartwall buttons start at the *Cue In* of the library item. The remaining times, the estimated start times and the scheduler count with
  the *Cue Out* too.

## 0.134.0

### Added
- **Users and workspaces** (*Settings → Users*, off by default): everyone works with their own pages, panels, interface profile, colour
  scheme, font size, playlist view and columns. Click the name in the header to switch; the broadcast is not affected. A user can have
  several workspaces and an optional PIN.
- **Station workspace** (*Settings → Station workspace*): new users start from it, and for each setting you can choose whether the user or
  the station decides. Shortcuts and status colours are shared by default.
- The workspaces are stored in the station's database. With an SQL server they are the same on every computer, and computers that only read
  the database can save them too. See [Users and workspaces](docs/users-and-workspaces.md).

### Fixed
- **For an external processor** (*Equalizing* of an output) now really brings the peaks to −6 dB. Before, it levelled to −20 LUFS, and −6 dB
  was only an upper limit, so dense music peaked at about −12 dB. **The output will be louder than before with this setting**: check the
  input level of the processor. *Settings → General and audio* shows the measured peak next to the output.

## 0.133.1

### Changed
- *About* is now easy to find: it is at the bottom of the ☰ menu too, not only under *Help*. It shows the website, https://eter.co.hu, and
  the email address, contact@eter.co.hu. Both can be clicked and copied.
- The startup screen shows https://eter.co.hu instead of the GitHub address. The program also gives this address when it identifies itself
  to other services (stream servers, MusicBrainz, webhooks).

## 0.133.0

### Added
- **The startup screen shows when the database is being updated.** If a new version uses a new database schema, the first start says so:
  from which schema to which, that it can take minutes with a large library, and that the program should not be closed. It shows the
  running step (*Backup* with a percentage, *Updating the schema*, *Checking*) with its time. It works with the local database and with an
  external SQL server. A normal start looks the same as before.
- The startup screen comes back after a question at startup (failed backup, unreachable server), so a longer step after it is visible too.

### Fixed
- The clock on the startup screen stopped during the backup and the check of the database, as if the program had frozen.
- With a colour scheme other than the default, the startup screen and some texts and icons in the library and in the shortcut settings had
  wrong colours. For example, the startup screen was black with the light scheme.

## 0.132.4

<!-- release-notes-since: 0.115.0 -->
### Fixed
- The *Remote microphone* panel stayed at the bottom of the window on the other pages (*Log*, *Commercial*, *Prod*, *Back Page*…) and took
  up to half of the space. It now belongs to the *Control Room*, like the other panels. The bar of a request or a live microphone still
  shows on every page.

## 0.132.3

### Fixed
- **Unsaved work was lost without a question**: Éter now asks when you quit with an unsaved playlist in the editor or an unsaved mixdown,
  when you open another mixdown project, and when you select another timed event while editing one. A timed event being edited is no
  longer reset when the list refreshes.
- Misleading error messages: with an unreachable database server Éter said that a category (clock, playlist, week grid) with that name
  already exists. It now tells the real reason.
- A saved playlist is stored completely or not at all when the database fails in the middle.
- Queued play log entries could be lost if the database server stopped again, or a row was locked, while they were being sent. They stay
  in the queue and are sent later.
- "Coming up" on the website: replacing a song with another one that starts at the same time is sent at once.
- Cut-off labels in small windows on the *Mixdown*, *Mix editor* and *Stream* pages. The controls wrap to a new line instead.

### Changed
- A local database made by a newer version of Éter is no longer opened by an older one (the external server already worked this way). The
  message shows the folder of the backups made before updates.

## 0.132.2

### Fixed
- **MySQL 8 as the external server did not work**: items could not be added to the playlist, and clock elements, cartwalls and week grids
  could not be created. Only MariaDB was fine. Now tested with MySQL 8.0.46.
- **Regenerating a single hour could repeat a song or an artist within minutes** when later hours were already generated. The separation
  rules now look at the plays both before and after the hour, and the flow rules continue from the hour before it.
- **Merging duplicates removed the spot from its campaign**, and the item lost its additional categories. The campaign, the airplay proof
  and the categories now move to the item that is kept.
- **Handing back the air from the backup machine** continued from where the item was when the question appeared, not when it was answered.
- Memory errors on exit, present since 0.132.0 (remote microphone).
- When a file is replaced by a shorter one (for example the news), markers that would fall outside the new file are removed. An item could
  end up with no air time.
- Watched folders: folders with an emoji in their name, and on Windows with a capital accented letter, were not recognised.
- A note at the end of a clock was lost. It is now shown before the first item of the next hour.
- Items started while the database server was unreachable had no end time in the play log.
- The form of the *Timed events* page could not be used in a low window. It scrolls now, and *Save* and *Delete* are always visible.

## 0.132.1

### Fixed
- **The program froze when a phone asked to go on air** (remote microphone), while playback went on. It happened with a window layout
  saved by an earlier version: the request bar was placed beside the tabs instead of below them, and the two kept resizing each other
  without end. The request bar and the database bar now always have a line of their own, with any saved layout.
- Fitting the tabs to the window can no longer block the interface, whatever is shown beside them.

## 0.132.0

### Added
- **Remote microphone** (*Settings → Remote microphone*, off by default): a phone or laptop on the station network or on Tailscale goes on air from its
  browser. Guide: `docs/remote-microphone.md`.
  - The speaker tests the level and asks to go on air. A bar at the top of Éter (also in the presenter view) shows the request; the studio can
    listen on the preview output, accept or decline, and then opens the microphone.
  - An open remote microphone works like the studio microphone: the music is lowered, *ON AIR* is shown, and the log and the webhook are written. The
    microphone button closes it too.
  - The voice is mixed into the program, so the stream, the recording and the monitor carry it. Volume per device; levelling, compressor and
    limiter for speech.
  - The phone hears the program without its own voice, and sees what is playing, when it ends, and the next fixed point.
  - Up to four devices connected and two on air. If the connection is lost, the microphone closes and the music comes back.
  - Pairing with a QR code. New rights: *Remote microphone* and *Open without the studio* (works only while *Remote live* is on).
  - HTTPS with Éter's own certificate, a Tailscale address or your own certificate file.
- New dockable panel: *Remote microphone*.

### Changed
- The *View* right of paired browsers can be left out for devices that only speak. Such a device does not get the playlist.

## 0.131.1

### Security
- **Stored passwords and keys are now encrypted** in the settings: SQL server, stream encoders, Icecast titles, website key, remote access,
  remembered stations, backup playout and webhook addresses. They were in plain text. The key is in a separate file that only the user
  can read; on Windows it is also bound to the Windows user. Existing passwords are encrypted at the first start; nothing has to be entered
  again.
- **Settings backups and exports made "without passwords" still contained some of them**: the stream passwords, the website key, the
  remote access keys and the webhook tokens. They are left out now, and Éter removes them from its existing automatic backups in the
  current backup folder. Files you exported yourself, or copied elsewhere, are not changed: delete them, and change the passwords in
  them if somebody else may have seen the file.
- **The error report** could contain a stream password in its settings part. It is masked now.
- The PIN of the presenter view is stored with Argon2id and a salt. The PIN itself stays the same.

### Changed
- Restoring settings without passwords on the same computer keeps the current passwords. On another computer they have to be entered
  again, remote users have to be added again, and webhooks whose address contains a token stay switched off until the address is entered.
- To move to another computer with passwords, use *Export settings* with the *Passwords and tokens too* box ticked.

After going back to an older version the passwords have to be entered again.

## 0.131.0

### Added
- **Time stretch before fixed points** (*Scheduler → Rules → Fixed times*, off by default). In Auto mode the last songs before a fixed
  point play slightly faster or slower at the same pitch, so that the point comes on time.
  - Limit per song: ±3 % by default (1–6 %), spread over the last 3 songs (1–6).
  - Use it only for the difference that filling and swapping leave, or stretch first and swap only if that is not enough.
  - If the limit is not enough to bring the point within tolerance, nothing is stretched.
  - The amount is updated until the song starts; a song on air never changes. At soft points only the part outside the window counts.
  - Jingles, ads, speech, streams and line inputs are never stretched. Songs can be excluded one by one, in bulk, by category, or for
    one playlist row (*No time stretch*).
  - The playlist (all three views), the player, the fixed point bar and the remote editor show the tempo and the real length. In
    Manual and Live Assist the bar only says what time stretch would achieve.
  - The *Auto timing* main switch turns it off too.

## 0.130.0

### Added
- **Station time zone** (*Settings → Clock and time zone*). The programme, log, ads, reports and recordings follow the station's own time on
  every computer. Without a setting Éter uses the computer's time zone, as before. The clock panel can show the computer's time too.
- **Autumn clock change:** the repeated hour appears twice (02:00 A and 02:00 B) and each has its own playlist and recording file. Ads and
  timed events are not repeated unless you ask for it. *Music only* is available for the second hour.
- **Spring clock change:** timed events of the skipped hour start at the change (or are skipped), and its ads move to the hours next to it.
- The day view, the clock panel and the status bar announce the clock change.
- Remote editors show the time of the station, whatever time zone their computer is in.

### Fixed
- In autumn only one playlist was generated for the two identical hours, so the programme ran out of material and could run an hour ahead.
- In spring a timed event in the skipped hour was silently lost; in autumn it could start twice.

The database is upgraded (schema 36, with a backup first). Older versions cannot open it afterwards.

## 0.129.0

### Added
- **Remote editor: live control.** *Next*, *Fade-out*, play, fade and CUE per player, mode, cartwall and *Stop*. Needs the new *Live control*
  right, and *Remote live* must be on in the studio's status bar. The studio can cancel a remote *Stop* for five seconds.
- **Remote editor: the *Settings* page** with the playout's *Automatic mix* settings, mix templates and *Playlist* settings. Needs the new *Settings*
  right. Audio devices, network and passwords stay on the studio computer. Both rights are off for everyone until you tick them in
  *Settings → Network*.
- **Remote editor: playlist views.** *Normal*, *Compact* and *Cards*; each editor computer remembers its own.
- The playout refuses a live command that arrives too late or that was meant for an item no longer in the player.
- Live commands and changed settings are in the log of remote changes.

### Changed
- *Automatic mix* settings: *Apply* saves only the values you changed, so it cannot undo a change made on another computer.
- The rights table in *Settings → Network* keeps its headings readable and scrolls sideways if it does not fit.
- A disabled red button now looks disabled.

## 0.128.0

### Added
- **Remote editor: the *Commercial* page.** Campaigns, break positions, break settings, what has aired, and the reports with CSV export. Needs
  the new *Commercial* right.
- **Remote editor: song requests.** Approve or reject requests from the website and clear the request alarm. Needs the new *Requests*
  right. Both rights are off for everyone until you tick them in *Settings → Network*.
- **A log of remote changes** on the playout: who, when, from where and what, with old and new values. Search it and save it as CSV: *Back Page* or *Settings → Network → Remote changes…*. Commands from the browser remote control are included. Entries are kept for two years.
- Ad campaigns and break positions can also be edited while the connection is down.

### Changed
- The *Commercial* page in the studio refreshes by itself when a campaign is changed remotely.
- The remote editor sends a scheduler or ad setting only if its value really changed, so it cannot undo someone else's change.

## 0.127.0

### Added
- **Remote editor: the *Log* pages.** Playlist editor (saved playlists and generated days), scheduler (clocks, week grids, periods,
  rules) and timed events of the playout, with the same pages as in the studio. Needs the new *Log* right, which is off for everyone
  until you tick it in *Settings → Network*.
- **Generate playlists from the remote editor.** The generation runs on the playout, after your changes have arrived there.
- **Conflicts on the *Log* pages** wait in a bar until you decide, with a side-by-side comparison. In the week grid, changes to different
  hours are merged.
- *Undo* in the remote editor takes back your own last step on the generated days.
- Clocks, week grids, saved playlists, timed events and rules can also be edited while the connection is down.

### Changed
- Playlist editor: a saved playlist that was changed on another computer is refreshed, and saving asks before it overwrites that change.
- Deleting an item from a generated day in the playlist editor can now be undone.

## 0.126.0

### Added
- **Remote editor: the *Prod* page and the library.** Edit items and spots, record, make new versions, upload and delete from another
  computer, with the same windows as in the studio. Needs the new *library and Production* right, which is off for everyone until
  you tick it in *Settings → Network*.
- **Audio over the connection**: the editor gets audio files from the playout, so a shared folder is no longer needed. Downloaded files
  are kept, up to a size you set.
- **Work without a connection**: changes and recordings made on the *Prod* page while the connection is down are sent when it returns.
  If the same details were changed in the studio in the meantime, the editor asks which version to keep.
- The editor shows what is on air with the remaining time, and which other editors are connected. It remembers several stations.
- A table of user rights in *Settings → Network*, also for the default password.

### Changed
- **The connection is encrypted.** Update the playout, the editors, the backup playout and computers that send items to each other
  together: 0.126.0 cannot connect to older versions.
- The remote editor has tabs: *Control room*, *Prod* and *Mix editor*.
- The editor receives only what changed instead of the whole library after every change.

## 0.125.0

### Added
- **Delete** (*Prod* page and library): from the library only, or the audio file to the Trash too. Items that are in the playlist or
  in a running campaign cannot be deleted; the window says where they are used. Optional rule: delete expired items automatically,
  a set number of days after they expire. Off by default.
- **Packages**: save items with their audio and all their details (markers, dates, client, volume) to one `.eter.zip` file, and read
  it on any Éter 0.125.0 or later. Damaged audio is detected and left out.
- **Send to another Éter**: items go straight into the library of another computer, with all their details. Remote editing must be on
  there, with the upload right. If the item already exists there: new version, replaced audio, or skipped.
- **Monitor output** (*Settings → General and audio*): a separate device for the studio speaker. It plays the air signal, the preview or
  an input, has its own volume, and mutes while the microphone is on.
- **Headphones**: the preview output can also play the air signal while nothing is previewed.

### Changed
- *Delete from the library* in the library's menu opens the new window.

### Fixed
- *Ad editor…* in the menu of the Playlist editor's library did nothing.

## 0.124.0

**The database is updated (schema 35).** Éter backs it up first. With a shared SQL server, update every computer at the same time:
older versions cannot open the updated database.

### Added
- **Prod page**: the library with number, title, type, length, start, end and state (valid, expires today, expired, not valid yet,
  missing file, no audio, disabled), categories on the left, search by number, title or client, and preview.
- **Ad editor**: number and version, client, campaign, talent, out cue, notes, co-op partner and share; waveform with cue in and
  cue out, volume; start and end to the minute, days of the week; list of versions. Double click an ad on the *Prod* page.
- **Versions**: *New version* keeps the number and the details, and joins the same campaign after the previous version. The versions
  take turns there.
- **Ads without audio**: create the record first, record or add the file later. It is not scheduled until it has audio.
- **Recorder** for the library: any input, stereo or mono, trims silence, saves WAV. Can be used while on air.
- **Item volume** in dB, for each item. Éter can measure loudness (LUFS, true peak) and set the volume to a target (−16 LUFS by
  default, peak at most −1 dBTP). The files do not change. Off by default: *Settings → General and audio → Item volume*.
- **Wizard** in the Ad editor: trim silence, set the volume, assign a number and take the dates from the campaign in one step.

### Changed
- The scheduler and the ad planner follow the start and end to the minute, and the days of the week.

## 0.123.1

### Fixed
- After making the window small and large again, the playlist panel stayed narrow. The panels now return to the widths you left them
  at, also when the window was resized on another page. Panels you move or resize yourself stay as you set them.

## 0.123.0

### Added
- **Workspaces.** The *On air* page is now called *Control Room*. *Playlist editor* and *Scheduler* are together under *Log*, with a
  switch at the top of the page. Pages can be reordered by dragging and switched off on the new *Back Page*.
- **Back Page**: system state (playback, database, library, scheduler, streams, recording, backup computer, remote control), audio
  devices with a test tone, workspaces, settings and backups.
- **Emergency.** When Auto mode has been silent for 10 seconds (adjustable), when every stream is down, or by hand with the
  *Emergency…* button of the playlist: the call sign flashes, the button turns red, a tone sounds on the preview output (only
  when it is separate from the air output), and the browser remote shows it too. It only signals; the playlist does not change.
- **Off air by hand** (*Playback* menu): this computer goes to Manual mode and starts no timed events.
- **State colours** (*Settings → Appearance*): playing, next, played, selected, fixed time, ad, disabled, warning, emergency.

### Changed
- Pages that do not fit in the top bar move into a ⋯ menu; before, their names were cut off.
- The window of the backup computer shows the station's name with STANDBY, NO SIGNAL or OFF AIR.

### Fixed
- In a narrow playlist panel the state of a row (*On air*, *Loaded*) was drawn over the title. It now takes the artist's place.

## 0.122.0

### Added
- **Browser remote**: *Play*, *Fade* and *CUE* for each player. *Fade* needs the *Stop* right, because silence may follow.
- **Browser remote, station state**: time left in the hour, the next fixed point and how far off it is, the players, the
  streams, the recording, missing files and the database connection. The header shows the station's name.
- **Streams, retry rule**: wait longer after each failed attempt (up to 5 minutes), and give up after a set number of attempts.
- **Streams, notification**: when a stream that is switched on has been off air for 30 seconds (adjustable, or off), Éter shows a
  message and a red badge, writes the error log and calls the new *Stream down* webhook. *Stream restored* follows when it is
  back. Webhooks get `%stream%` and `%reason%`.
- **Separate processing for the preview** (*Settings → Audio*), when it plays on its own output.
- **For an external processor**: a new output preset with slow levelling to −20 LUFS, −6 dBTP headroom and no compressor.
- **Backup before every database update.** Éter copies the database first (local or server), then updates it, then checks the
  number of rows and the file. If the copy fails, nothing is changed and Éter asks what to do. The last three copies are kept.
  Report: *Database → Report of the last database update*.

## 0.121.0

### Added
- **Copy, paste and clear an hour** (*Playlist editor → Generated days*, the ⋯ button of the hour): with transitions, fixed times,
  notes and blocks. Can be undone. Ad blocks of campaigns are not copied; the ad planner places those.
- **Past days** in the same view, hour by hour, from the play log (read-only). *Played hours* shows what has already aired today.
- **Duplicates** are marked there: the same song within the title separation time, the same item twice in a row, two fixed
  points at the same time. A button steps through them.
- **Validity dates** per item (from, until). The scheduler, the automatic fill and the ad planner do not choose an item outside
  its dates.
- **HARD points on/off** (*Playback* menu): by hand, or scheduled by time and weekday. While off, HARD items play in their
  turn, interrupt nothing and cause no adjusting.
- **Fixed points**: previous and next with Ctrl+Shift+Up and Ctrl+Shift+Down; also in the *Adjust* window. An adjustment is
  one transaction and can be undone in one step.
- **Swap for another item…** (playlist, right-click): the new item takes over the fixed time and the transition, the original
  stays in the list, skipped. Can be undone.
- **Jingles in a row** (*Scheduler → rules*): at most this many jingles, promos or liners chosen from categories follow each other.
- **Missing ads**: spots with a missing file, expired or disabled spots are marked at the campaign; the list of missing files
  shows the block too.
- **External playlists**: expired, disabled and missing items are reported; they can be left out (*Settings → External
  playlists*).

### Changed
- Suggestions for adjusting to a fixed point are repeatable: the same situation always gives the same suggestions in the same
  order. *First suggestion* goes back to the first one.

## 0.120.0

### Added
- **Replace the audio file** (library, right-click): the item keeps its title, category, history and place in the playlists;
  only the file and the length change.
- **Independent copy** (library, right-click → *Make an independent copy in*): copies the audio file and creates a new item with
  all the data and markers in the category you choose.
- **Ending** of a song (item editor → *Transition*): automatic, fade or cold. The automatic mix and the Mix editor use it
  instead of the ending found in the waveform.
- **Rotation** per item (item editor → *Scheduling and analysis*): at least this many hours between two plays. The scheduler
  and the automatic fill keep to it.
- **Comment** field for items, and the time an item was added and last modified.
- Item editor: **Clear**, and **Save and add another…**, which adds new files to the same category and opens them one by one.
- **NexGen set** in the *Categories* window: creates the missing ones of the usual NexGen categories.

### Changed
- Database schema 34. A local database is upgraded at the first start. **With a MariaDB/MySQL server, update Éter on every
  computer together:** older versions cannot open the upgraded database.

## 0.119.0

### Added
- **End warning** (*Settings → Appearance*): in the last seconds of a song (5–60 seconds, or off; 10 by default) the
  remaining time and the progress bar turn red: steady, slow or fast flashing, in a colour you choose. It works in the main
  window, on the A/B/C strip, in the presenter view and in the browser remote control. In Auto mode it counts to the start
  of the next item.
- **Progress bar colours**: the played and the remaining part (*Settings → Appearance*).
- **Actual playing time**: the tooltip of a played row shows when it really started and ended, how long it played and how
  far it was from the plan; the length column shows the actual time with the *actual run time* and *both* settings.
- **Cartwall: fill a wall from a category** (right-click the wall's tab), by title, by artist or newest first; the wall can
  follow the category. Existing buttons can be sorted by label or by category.
- **Cartwall: missing files** are marked on the button (checked every minute, in the background).
- **NexGen layout** in the *Layout* menu, with the clock at the top left.
- **Full screen** (Ctrl+F11, or the *Layout* menu), remembered for the next start.
- **Station accent colour** (*Settings → Station*), stored in the database, the same on every computer.
- Background colour for the clock panel; separate font sizes for the library list and the cartwall buttons.

### Changed
- The date format set for the clock is used in the lists too: library, play log, ads, mixdowns, backups.

## 0.118.0

### Added
- **Bigger picture and text in the player when there is room**: the artist picture, title, artist and remaining time grow
  with the player panel, and shrink back when it is made smaller.
- **Mode and transitions as a menu in the header**: in the clean view (when the control panel is hidden), and in the
  classic view when the switches do not fit, a *Mode: … ▾* button opens both settings in one menu. It also asks for
  confirmation at a critical moment.
- **Library columns are remembered**: a column you set by hand keeps exactly that width, the columns can be rearranged by
  dragging their headers, and the order and the sorting are restored at the next start.

### Fixed
- The blue *INTRO* box stayed in the player, empty, after the intro had ended.
- The mode and transition switches in the header were squeezed until their labels disappeared.
- Library column widths (title and artist above all) were lost at every start, because the narrow window during startup
  squeezed them to the minimum. The same applies to the other tables with adjustable columns.
- The caption above the remaining time was wrong in Portuguese ("ESQUERDO", the left side); it is now "RESTANTE".

## 0.117.0

### Added
- **Clock rows: copy, paste, duplicate and delete** (*Scheduler → Clock*): right-click the rows or use the ⋯ button, or
  Ctrl+C, Ctrl+V, Ctrl+D and Delete. Several rows can be selected (Ctrl or Shift + click) and dragged together, and
  copied rows can be pasted into another clock.
- **Can be dropped** for each clock element: *automatic* (the general rule, as before), *never dropped* (if it would not
  finish before a HARD fixed point, it plays after it, like ads) or *dropped first* (when the list runs over, this goes
  before anything else, whatever its type). Hours already generated change when you generate them again.
- **Auto timing can follow the mode** (*Scheduler → Rules → Fixed times → Switching auto timing*): on in Auto, off in
  Live Assist and Manual. The button in the playlist still switches it, until the next mode change. This is the default
  for new installations; existing ones keep the manual switch.
- **Duration in the playlist** (*Settings → Appearance*): full length (Cue In to Cue Out, as before), actual run time
  (Cue In to the start of the outro) or both.

### Fixed
- For items with a Cue In point, the estimated start times and the timing of fixed points did not subtract the part
  before Cue In, so everything after them was shown too late by that much.

## 0.116.1

### Fixed
- **A filler no longer pushes songs out of the playlist.** When time was missing before a fixed point (30 seconds, one or
  two minutes) and the fillers were longer than that (5 minutes, say), the whole length of the filler was counted: Éter
  dropped songs already in the playlist to make room for it, or showed an overrun of several minutes. A filler now takes
  only the length of the gap and fades out at the fixed time, at SOFT points and with *waits for the item on air to end*
  too. Nothing already in the playlist is dropped when time is missing; songs are only taken out when the list really runs
  over, and then as few as possible.
- The playlist shows how long the filler will really play and its full length below it (0:48 / 4:59), with the status
  *filler*. If the item before it runs longer and the fixed point can already start, the filler is skipped.
- The same applies to the last item of a clock's *Fill* element when it would run well past the next fixed point.

## 0.116.0

### Added
- **Manual | Live Assist | Auto**: the three playout modes have the same names in the main window, the presenter view,
  the menus and settings, the remote playlist editor and the browser remote control. Only the labels changed: the
  modes themselves, the saved settings and the database are the same as before.
- **Protection against accidental mode changes** (*Settings → Appearance → Mode change*): at a critical moment (a
  transition is running, the microphone is on, an ad is playing, the next item starts within 20 seconds or a fixed
  time is due within a minute) the first press only turns the button into a red *Sure?*; press it again within 5
  seconds to switch. A double click does not count as a confirmation. It can also ask whenever something is playing,
  or never. The Mode menu and the keyboard shortcut are protected too.
- Mode changes are written to the log with where they came from (button, menu, shortcut, presenter view, browser).
- **Browser remote control**: all three modes can be chosen (until now only automatic on/off), with a confirmation at
  a critical moment; low, normal or big buttons, remembered per browser; a better layout and larger touch targets on
  phones; the keyboard focus stays on the button you used.

### Fixed
- The mode buttons at the top right were cut to "Ma… / A… / …" even where there was room for the whole label. They now
  show the full names, on small screens and in the classic header too.
- In the presenter view the *Assisted* button switched to Manual; it now has the same three buttons as the main window.

### Changed
- Remote control protocol: new live command `mode`; the state has `mode` and `modeGuard`. The old `auto` command still
  works.

## 0.115.0

### Added
- **Station identification** (*Settings → Station and system*): the station name or call letters in the Clock panel,
  next to the clock on a wide panel and below it on a narrow one, with the status underneath: ON AIR (something is
  playing), IDLE (nothing is playing) or OFF AIR (this computer cannot broadcast: read-only or backup). Text size,
  text and background colour are adjustable; the name is stored in the database, so every computer shows the same.
- **Date format** (*Settings → Clock*): by the interface language (as before), by the operating system, US
  (MM/DD/YYYY), long English (Saturday, August 18, 2018) or ISO (YYYY-MM-DD); the date can also go above the clock.
- **Low playback buttons** (*Settings → Appearance → Playback buttons*): the Next button and the player buttons
  about 40 % lower, same width, leaving more room for the playlist and the library.
- **NexGen colour scheme**: black background, white text, green and yellow indicators, played rows in cyan. The
  colour of played rows can be chosen on any scheme (*Settings → Appearance → Played rows*); by default they are
  dimmed as before.
- **Start with the system** (*Settings → Station and system*): Éter starts when you log in – the Run key on Windows,
  the autostart folder on Linux (the AppImage itself when run from one), a LaunchAgent on macOS.
- **External audio editor** (*Settings → Station and system*): right-click an item in the library → *Open in
  external editor* opens its file in the program you set (Audacity, Adobe Audition, ocenaudio…; `%f` is the file).
  Éter itself still never writes to audio files; when the file has changed after the editor closes, its length is
  measured again.

## 0.114.0

### Added
- **Ads are never dropped** (*Scheduler → Rules → Overrun before a HARD point → Ad*, on by default). Fixed-point
  timing, the hard-point overrun rule (0.113.0), the 20-second early start and *Skip to the fixed point* no longer drop
  or cut an ad or the jingles of an ad block. An ad that would not finish before a HARD point moves right after it (and
  after the hard point's own block) and plays there; its place before the hard point is taken by a song from the list
  that fits, or by a filler, or the hard point starts a few seconds early – as for a dropped song. The playlist shows
  "→ after 13:00" on such rows in advance. The *no longer aired when late* setting on the Commercial page still applies
  if you set one.

## 0.113.2

### Fixed
- **Scheduler: shorter pause when the next hours are generated on a large library.** Picking a song no longer sorts
  the whole category by last play (only the oldest part it chooses from), and each artist name is split once instead
  of once per track. The check that runs every minute returns at once when every hour ahead is already done (it used
  to scan the whole library first). Measured on a 50,000-track library: generating two hours 1.8 s → 0.45 s, the
  every-minute check 55 ms → 2 ms.
- **Library view: no more full reload after every online album/year lookup.** Each lookup from MusicBrainz/TheAudioDB
  reloaded and re-sorted the whole library (1–1.5 s on Windows with a large library, every few minutes); now only the
  affected row is updated. A full reload also keeps the sort keys of unchanged tracks.
- Local (SQLite) database: the library cache is only invalidated by writes that touch the library (play log, settings
  and playlist writes no longer cause a full re-read of the library).

## 0.113.1

### Fixed
- **Short interface stalls every few minutes on a large library on a network (MariaDB/MySQL) database.** Found with the
  0.111 diagnostics log from a user:
  - *Library analysis* fetched each batch of 64 tracks by reading the whole library again (1.5 s on the main thread,
    every ~3.5 minutes while it works through a backlog). It now continues from the last track it fetched, and counts
    the remaining tracks only every 1000 tracks (was 200) and every 30 minutes when idle. When the library is fully
    analysed it checks only for new tracks once a minute, and starts over from the beginning every 30 minutes.
  - *Online data* reloaded the album and year of every track whenever its queue ran empty (about 0.5 s). The list is
    now kept for 10 minutes and updated with its own changes.
  - *Online data*: after a "too many requests" answer from MusicBrainz the pause grows (15 s, 30 s, 1 min … up to 10
    minutes) instead of retrying every 15 seconds. In server mode only the writer (on-air) computer fills the library
    in the background: a read-only computer could not save the results anyway, and several computers behind one
    address quickly hit the MusicBrainz limit.
  - *Website sync*: the weekly and monthly top lists are recalculated every 30 minutes (the daily one still every 5).

## 0.113.0

### Added
- **Overrun before a HARD fixed point** (*Scheduler → Rules → Overrun before a HARD point*). Until now, when the
  playlist ran long before a hard point (news at :00, a back-timed ad block), every song kept starting and the hard
  point cut whatever was playing – sometimes a song that had just begun. Now:
  - Rows that would not even start before the hard point are shown **struck through** in the playlist in advance
    (updated live; also in the browser remote), and the fixed-point bar says how many rows will be dropped and how much
    of the last song will play.
  - The decision is made when a song would actually start (the list can still change until then). The last song
    running into the hard point stays if at least **70 %** of it can play (50–100 %, configurable); the hard point then
    fades it out. Otherwise it is dropped, and its place is taken by a later song in the list that fits (or plays at
    least 70 %), else by a **filler** from the chosen category (an instrumental bed, for example – the item that best
    fills the time left; the hard point may fade it out), else, if only a few seconds are left, the hard point starts
    early (up to 20 seconds by default, now configurable 0–60). With no suitable filler and more time left, the song
    stays and is faded out as before.
  - Only scheduled music is dropped this way: jingles, ads, manually added items and playlist blocks are not.
  - Works in automatic mode with *Auto timing* on; otherwise the struck-through rows are only a forecast. SOFT points
    are not affected (the soft window decides there). Every decision is written to the log (*Timing*).

## 0.112.0

### Added
- **Soft fixed points: separate early and late window.** The soft window (*Scheduler → Rules → Soft fixed points*)
  now has two settings: *May start early* (0–10 minutes, or *any amount*) and *May start late* (0–10 minutes). With
  *any amount* a soft point (an ad break at :20 and :40, say) never waits for its time: if the playlist runs out early,
  the block simply starts at the end of the item before it – no silence, no filler. If the playlist runs late beyond
  the late side, the *Outside the window* setting applies as before (e.g. *shorten only*: one scheduled song is
  dropped). Each clock slot (and each ad block slot) can override both sides. Existing settings and clock slots keep
  their behaviour: the old single "± N minutes" window becomes N minutes on both sides.
- The fixed-point report and the playout log show the window as "early 2, late 1 min" / "early by any amount".

## 0.111.2

### Fixed
- **The intro length shown was wrong when the cue-in point was moved.** The intro end is stored as a position in the
  file, and the playlist (normal and compact view), the presenter view and the library's *Intro* column showed that
  position as the intro length. A song with its vocals at 0:15 and the cue-in at 0:08 now shows *intro 0:07*; if the
  cue-in is after the intro end, no intro is shown. The player's intro countdown was already correct. The item editor
  shows the intro length from the cue-in point next to the *Intro end* field.

## 0.111.1

### Fixed
- **Server mode: the window froze for minutes (and the next track started late) when Éter adjusted the timing to a
  fixed point.** The search for the best fill/shorten/swap tries up to several hundred thousand combinations, and for
  each one it read two settings (`fill_tolerance_s`, `fixed_time_policy`) from the database. With the local SQLite this
  costs microseconds; with an external MariaDB/MySQL server every read is a network round trip, so one adjustment could
  issue over a million queries (about 700 per second were seen on the server) and block the main thread for 10–30
  minutes – and it ran again after the next track change. Now settings are read from memory for at most 5 seconds
  (changes made on this machine apply at once, changes from other machines and external tools within 5 seconds; if
  the server is unreachable, the last value is kept), and the search reads them once. This also removes the
  per-row, per-second reads of the fixed-time policy in server mode.

## 0.111.0

### Added
- **Diagnostics** (*Settings → Diagnostics*), on top of the existing error log. Two levels (Default: only events above
  the thresholds; Detailed: the measurements every minute too), each category can be switched off, every threshold can
  be set. See [docs/diagnostics.md](docs/diagnostics.md).
  - **Interface:** a watchdog on the main thread. If the window does not respond for longer than 1 s, the log gets how
    long it was stuck and the main thread's call stack at that moment. After 15 s an entry is written immediately (so it
    survives ending the program in Task Manager), and on Windows a memory dump is saved to `logs/dumps/`.
  - **SQL:** slow queries (over 300 ms; on the main thread over 100 ms) with their time and the beginning of the
    statement; lock wait timeouts, deadlocks and connection loss during a query are named as such.
  - **Playback:** audio stutter summed up per minute (not enough audio data; late output cycle), the output device
    stopping, being rerouted or interrupted, an item starting late in automatic mode, a fixed-time item starting far
    from its time.
  - **Memory:** every minute memory, threads, open files / handles and CPU; warnings for high memory use, memory that
    keeps growing for hours, and low disk space.
  - **Network:** slow website responses.
  - Log retention: 30 days and 200 MB by default (both can be set); the last five memory dumps are kept.
- **Error report** (*Help → Create error report…*): a `.zip` with the logs of the chosen period, a system summary
  (version, OS, memory, displays, audio outputs, database mode and server version, library size), the settings without
  passwords, keys and addresses (these are masked in the logs as well), crash notes and optionally the memory dumps.
  Nothing is sent automatically.

## 0.110.1

### Fixed
- **Server mode without the TRIGGER privilege: the window froze after every track with a large library.** Every played
  track updates its play count in `items`. Without triggers (no TRIGGER privilege, or binary logging forbids them) Éter
  could not take over its own write cheaply, so the next look at the library re-read the whole library (hundreds of
  thousands of items) on the main thread – the window froze and the next item could start late, while the playing one
  kept sounding. Now the play count is updated in memory as well, and Éter's other own library writes are taken over by
  the server-maintained `eter_mod` time stamp (only the changed items are re-read; a full reload remains only if the
  row count does not match). Tested on MariaDB with 50 000 items: in the same test the old code reloaded the whole
  library 7 times on the main thread, the new one only once at start-up. Changes written by external tools are still
  taken over.
- **Website connection: the song request catalogue is no longer rebuilt after every track.** It was rebuilt on the main
  thread from the whole library after every played song, although playing changes nothing in it (id, title, artist).
  Now it is rebuilt only when the library changes, only if song requests are on, and on a background thread.
- If the website keeps asking for the same catalogue again (it could not store it, e.g. because it is larger than the
  PHP upload limit), Éter re-sends it at most every ten minutes instead of every few seconds, and writes a warning to
  the error log.

## 0.110.0

### Added
- **Soft fixed points with a window.** Fixed points set to SOFT in a clock (an ad break at :20 and :40, say) no longer
  have to arrive exactly. *Scheduler → Rules → Soft fixed points → Soft window* (± 0–10 minutes, default ± 2; a clock
  slot can set its own): inside the window nothing is inserted, dropped or swapped, and the soft point may start as
  soon as the item before it ends, up to the start of the window (before, a soft point never started early, so the
  gap before it was filled with songs or fillers). *Outside the window*: **shorten only** (default) drops the one
  scheduled song that brings the playlist closest to the target (songs added by hand are left alone, nothing is
  inserted), **like hard points** follows the *Fixed points* setting, **no adjusting** only shows it. If the playlist
  would arrive earlier than the window (silence), the *Fill a gap with one song* setting decides, filling only up to
  the start of the window. Hard fixed points work as before.
- **Auto timing on/off** – a persistent master switch for all automatic fixed-point timing (fill, shorten, swap; hard
  and soft). When off, nothing is inserted or removed and the playlist bar only shows the difference (with a *Turn on*
  button). It stays off until someone turns it back on, is stored in the database (in server mode every machine sees
  the same) and every change is logged with where it came from. Available in the playlist header (*● Auto timing:
  ON / ○ OFF*, can be hidden in *Customise interface*), *Play → Automatic timing for fixed points*, *Scheduler →
  Rules*, as a keyboard shortcut and MIDI action (*Automatic timing for fixed points: on / off*), and in the browser
  remote (*Auto timing: On / Off*, needs the *Live* right).
- The fixed-point bar shows soft points and whether they are inside their window; the bar itself can now be hidden in
  *Customise interface*.
- The late-commercial limit (0.109.0) counts from the end of the window for a soft ad break.

## 0.109.1

### Fixed
- **External server too old.** With MariaDB 10.1 (the Ubuntu 18.04 package) the program stopped with a raw SQL syntax
  error at the first table (`… near 'STORED' …`). Éter now checks the server version right after connecting – in server
  mode and in the SQL server settings (connection test) – and says what is wrong and what to do: *"The server is too
  old: MariaDB 10.1.48. Éter's external server mode needs MariaDB 10.5 or newer, or MySQL 8.0.13 or newer. Upgrade the
  server, or run a newer one next to it (for example in Docker); until then you can keep working with the local
  database."* Nothing is created on such a server.
- If creating the schema is interrupted for any reason, the tables already created are removed again, so after fixing
  the cause the next attempt starts from an empty database and no manual clean-up is needed. A leftover of such an
  earlier attempt (only Éter's own tables, all empty) is also cleaned up automatically at the next start. A database
  that holds anything else is still never touched.

### Added
- **System requirements** for Linux, Windows and macOS and for an external SQL server: `docs/SYSTEM-REQUIREMENTS.md`,
  with a short summary in the README. The minimum server is MariaDB 10.5 or MySQL 8.0.13.

## 0.109.0

### Added
- **Limit for late commercials** (*Ads → Block settings → Play a delayed spot at most … min late*). If a commercial
  block has not gone on air within the set time after its scheduled start (for example because the programme is running
  late), its spots are skipped at that time, together with the block's intro/outro, so the playlist does not fill up
  with expired commercials. They are not removed from the campaign or the block slot and air again the next time they
  are scheduled (e.g. the next day). A block that has already started plays to the end. The report shows them as
  *Skipped (late)*. Default: no limit (as before). Database schema 33 (`ad_entries.due_at`, `ad_entries.expired`;
  migrated automatically, also on a MariaDB/MySQL server).

### Fixed
- The *Edit item* window could be wider than the screen (with longer translations, e.g. Portuguese, about 1640 px): the
  hint line in the transport bar is now shortened with „…” instead of widening the window, and the window always fits
  on the screen.
- Scheduler: the selected clock element's settings were cut off on the right in a narrow panel (e.g. „Quantidade”
  showing as „Quanti”); the rows now wrap, labels stay with their fields, and as a last resort the area scrolls
  horizontally.
- Scheduler: the clock's element list was very small and could not be enlarged; the list and the selected element's
  settings are now separated by a draggable splitter (its position is remembered).

## 0.108.1

### Changed
- Build (GitHub Actions, macOS): Homebrew no longer updates itself and the already installed dependents on every run,
  and tools the runner image already has (cmake, ninja) are not reinstalled. The Intel (x86_64) macOS build spent about
  20 minutes installing packages; it should now take a few.

## 0.108.0

### Added
- **Interface customisation** (*Windows → Interface → Customise interface…*, or the *Interface: …* button in the header).
  Any marked element of the main window can be hidden or shown: panel titles („Player”, „Playlist” …), the player,
  playlist, control and library buttons, the tabs, the header buttons (Layout, Presenter view, ⚙) and the parts of the
  status bar – 68 elements in 7 groups.
  - Edit mode: every element gets a badge; click it to hide/show (hidden ones stay visible but faded while editing), or
    tick it in the list on the right. Right-click a button (or double-click it in the list): icon and label – 28 built-in
    drawn icons in the theme colour or your own image (PNG/SVG/…), *icon and label*, *icon only* (label in the tooltip)
    or *label only*, and the label text itself (for buttons whose label the program sets, e.g. Microphone, only the icon).
    While editing, the interface's buttons do nothing, so nothing starts by accident.
  - Profiles: *Full* (everything), *Simple* (only what presenting needs: no panel titles, no CUE / pause / eject, no
    extra playlist and library buttons, only the Broadcast tab) and any number of your own; switch from the header
    button, the Windows menu or with *Ctrl+Shift+U*. A profile can be exported to a file (own images embedded) and
    imported on another machine; *Reset* restores the factory state.
  - Visibility is enforced: if the program would show a hidden element, it stays hidden, and when the profile shows it
    again the program's own state (shown or hidden) comes back.

### Fixed
- Narrow switches in the header and the control panel („Automatic mix”, mode buttons) were cut off on both sides; the
  label is now shortened with „…”.
- The playlist toolbar was cut off at the right edge of a narrow panel; its buttons now wrap to the next line. The
  playlist footer's hint is shortened with „…” instead of being cut.

## 0.107.1

### Fixed
- **Server mode: outside changes made in a long transaction were lost.** If a script (Python DB-API works in transactions
  by default) committed after Éter had written something itself, the script's change-log rows got lower ids than what the
  monitor had already seen and were skipped. The monitor now remembers the ids it has not seen yet ("holes") and picks
  them up when the transaction commits (watched for 15 minutes; a rolled-back transaction's hole expires).
- **Server mode: two machines on air.** A machine that starts read-only, or loses the writer lock to another machine,
  now switches to manual mode (what is playing plays to the end, nothing starts by itself) and does not run timed events.
  The saved mode setting is not changed.
- **Server mode: a background library reload could overwrite newer changes** that arrived while it was loading; those
  items (and category renames) are re-applied after the load.
- **Server mode: daily backup, export and the background library load read a consistent snapshot** (one transaction),
  so a backup taken during broadcast is never self-contradictory.
- **Server mode: restoring a backup / uploading to the server is all-or-nothing** (one transaction); on an error or
  cancel the server keeps its previous data instead of being left half empty.
- **Server mode: an SQL error while preparing a play-log write was silently queued** instead of being reported; a write
  prepared while offline is prepared when it runs, if the connection is back by then.
- **Server mode: text comparison matched SQLite**: tables use `utf8mb4_bin` (before: `utf8mb4_unicode_ci`, where e.g.
  the categories “Pop” and “Póp” collided). Existing server databases are converted on start.
- **Server mode without trigger privilege**: instead of a full-table checksum and a full reload, the two big tables get
  a server-maintained `eter_mod` timestamp column (no trigger needed), so only changed items are re-read (every 10 s;
  5-minute look-back for late commits; deletes are detected from the row count). Small tables still use a checksum.
- **The TLS environment variable** is set only on the main thread (worker threads raced with it).
- **Background server threads** (daily backup, library load) are stopped and waited for on exit; no half-written file.
- **Speed with a large library:** tempo / key estimation and silence trimming no longer reload the whole library every
  20 items (only the changed rows are updated); a hidden library panel (e.g. the playlist editor's) reloads when it is
  shown, not on every change; when an analysed or played item changes its sort position only that row moves; the status
  bar's item count in server mode no longer queries `COUNT(*)`; the machine id is read once.
- Developer test hooks that need `ETER_TRANS_TEST` exit with a message instead of crashing without it.

## 0.107.0

### Changed
- **Server mode tuned for large libraries (tested with 250 000 items on MariaDB).**
  - The change log now records the item id (`change_log.row_id`), so an outside change re-reads only the changed items:
    1 item ≈ 30 ms, 5 000 items ≈ 120 ms on the UI thread (before: a full library reload, about 2–3 s).
  - Outside changes are collected: while a script keeps writing, Éter waits for 2.5 s of quiet (at most 20 s) and then
    applies everything at once.
  - More than 20 000 changed items (or the checksum fallback, or reconnecting): the whole library is read on a background
    thread on its own connection; the UI keeps working with the old data meanwhile and only swaps the list at the end.
  - Éter's own writes no longer force a full reload either: the items cache follows the change log, and only writes to the
    library tables invalidate it (before: any write – e.g. every play-log entry – made the next library access re-read
    all items). Playing an item no longer drops the cache (also in local mode).
  - The library list moves only the changed rows to their new place instead of re-sorting all rows.
  - Renaming a category updates the category names in memory instead of reloading the library.
  - Checksum fallback (no trigger privilege) runs every 30 s instead of 10 s.

## 0.106.0

### Added
- **Server mode: outside changes are picked up within seconds.** Triggers on the library and scheduling tables write a
  `change_log` row for every change (with the writing connection's id), and a background monitor on its own connection
  checks it every 2 s; changes made by other machines or your own scripts reload the library, categories, clocks, grids,
  saved playlists and timed events. If the server does not allow triggers (privilege / binary log), Éter falls back to
  `CHECKSUM TABLE` every 10 s.
- **Server mode: one writing machine, others read-only.** A `writer_lock` row with a heartbeat. If another machine is live
  at start, Éter asks: *Take over*, *Start read-only* or *Quit*. A read-only machine sees the data (and outside changes)
  but saves nothing; a yellow bar offers *Take over*. The machine that loses the lock switches to read-only on its own.
- **Server mode: the broadcast survives a server outage.** Within seconds Éter switches to offline mode: no query waits
  on the network, the library stays loaded, a red bar shows the state, and play-log writes (play log, ad plays,
  last played, playlist row status) are queued – also in a file, so a restart does not lose them – and written in order
  when the server is back. The status bar shows the server's response time.
- **Server mode: daily backup and restore.** The writing machine saves the server to a local SQLite file once a day
  (`biztonsagi-mentesek`, 7 days kept by default, *Settings → SQL server*), *Backup now*, and *Restore a backup to the
  server…*.
- The startup error dialog has a *Settings…* button for the server connection.

## 0.105.0

### Added
- **Database mode: local SQLite or an external server as the only database** (*Settings → SQL server → Operating
  mode*). In server mode Éter uses a MariaDB / MySQL database directly and ignores the local SQLite file – no mirror,
  no sync. The local mode is unchanged and stays the default.
  - The tables are created on the server on first start (empty database required), **without a prefix** (`items`,
    `categories`, …), so your own scripts can read and write them directly. Éter does not yet notice outside changes
    until restart / its own operations (planned next).
  - On-air safety in server mode is the server operator's responsibility; if the server is not reachable at start,
    Éter offers *Retry*, *Switch to the local database* or *Quit*.
  - *Moving*: upload the local database to the server (the local file stays untouched) or download the server into the
    local database, in either direction, with a generic table copier. Export in server mode saves the server contents to a
    SQLite file; file import is disabled in server mode.
  - Internals: SQL dialect layer (`INSERT OR IGNORE`, upserts, `unixepoch()`, `MAX/MIN(a,b)`, reserved words), generated
    MySQL schema (`scripts/gen_mysql_schema.py` → `schema_mysql.sql`), counted writes for the items cache.

## 0.104.0

### Added
- **Reading file tags (ID3 and friends), read-only.** Éter reads tags and the embedded cover with FFmpeg and never
  writes to an audio file.
  - Import now also takes the **album** and **year** from the file (before: title, artist, genre, BPM, key).
  - *Item editor → Data → The file's tags*: all tags of the file (ID3v2, Vorbis, MP4, …) with the embedded cover; rows
    that differ from the form are ticked, and *Take the checked ones* fills the form (Save writes the database).
  - *Library → right click → Re-read tags from the files…*: refreshes the selected items (title, artist, album, year,
    genre, BPM, key – each optional), either only the empty fields or overwriting. Optionally, a changed file in a watched
    folder gets its tags re-read automatically with the same settings.
  - The embedded cover also shows in the Info panel.

## 0.103.0

### Added
- **External translation files.** Éter now loads `translations/<code>.json` at startup (next to the program,
  in `../share/eter/translations`, or in the user's data folder; the later one wins), so a language can be added or
  corrected without rebuilding. A file named like a built-in language (`en`, `de`, `nl`, `pt`) overrides it; any
  other code (`es`, `pt_PT`, …) becomes a new entry in the language list. `@language` (display name) and `@locale`
  (number and date formats) are optional keys; anything untranslated shows in English. Settings → Language has a
  new *Translation files folder…* button that opens the user's folder.
- **`scripts/i18n_tool.py`** for translators: `export` writes a spreadsheet (CSV) with the Hungarian source, the English
  reference and an empty column (optionally only the missing rows); the table can be filled by hand or with an AI
  tool; `import` validates it (`%1…%9` placeholders, `\n` line breaks, `&` shortcuts, HTML tags, straight quotes) and
  writes the file; `check` reports coverage. See the new `docs/TRANSLATING.md`.

## 0.102.0

### Added
- **Category paths in list import.** The category column of a CSV/TXT list, and `#EXTGRP:` in an M3U list, may now
  be a path: `80s/Rock`, `80s\Rock`, `THE MIX › 80s › Rock` (also a plain name, as before). The path is matched
  against the end of the category paths, case-insensitively; when several match, the least deep one wins. If the
  beginning of the path exists but the rest does not (`80s/Rock/Ballads` with no Ballads yet), the missing
  subcategories are created under it. An unknown category leaves the item in its category, and the import summary
  lists the unknown names and the number of new subcategories.

## 0.101.0

### Added
- **Subcategories, any number of levels.** A category can now have a parent (for example THE MIX › 80s › Rock ›
  Ballads); items can be in any category of the tree, parents included.
  - *Categories* window: a tree per type, *New category* and *New subcategory*, a *Parent* choice, and moving by
    dragging a category under another one (or onto the type row). A subcategory takes its type from the root; its
    mix template and *After* setting are inherited from the parent unless it has its own. The same name may be used
    under different parents. Deleting a category with items moves its items and subcategories to the parent (after
    a confirmation).
  - Library: the category tree shows the subcategories; a category node shows the whole branch, and the counts are
    branch counts. *Include subcategories* under the tree switches to the category's own items only. The Category
    column shows the full path.
  - Scheduler: a clock element with a parent category picks from the whole branch; *own items only* on the element
    restricts it to the category's own items. Weighted categories, injects, filling to the exact time and the
    website's request catalogue also use the whole branch. Category pickers everywhere show the full path.
- Database schema 32 (`categories.parent_id`, `clock_slots.own_only`; existing installations are migrated).

## 0.100.0

### Added
- **The Playlist editor edits the generated days too.** A new switch at the top, *Saved playlists* / *Generated
  days*, opens the on-air playlist of any day from today on (for example tomorrow's) in one list, with a collapsible
  header for each hour (clock, number of items, length and the difference from 60 minutes).
  - Changes go on air at once: there is no Save button. Adding from the library (drag or double-click), moving a row
    (also between hours) and deleting go straight into the on-air playlist through the same operations as the main
    playlist (with undo there), and every change of the on-air playlist shows in the editor at once.
  - Played rows are not shown; the playing and the loaded (standby) rows are locked.
  - Hours that are not generated yet can be generated from their clock, one by one (*Generate* on the hour header)
    or all missing hours of the day at once; an hour that has not started can be regenerated (with a confirmation:
    the scheduler's rows are replaced, rows added by hand stay).
  - The left side lists the hours of the day with their state; a click scrolls to the hour.

## 0.99.2

### Fixed
- **A long artist name widened the player panel** and pushed the rest of the interface aside. When online artist
  data was found for the track, the artist label could no longer shrink below the width of its full text; it now
  shrinks with the panel and the full name is in its tooltip.
- WordPress plugin 2.6.1 (contributed by Danny Terweij, PR #58): the texts the plugin shows (block headings, the
  stream player's station name and offline message, the Stream info labels, the closed-chat message) are no longer
  edited in the WordPress admin; they come from the translation files and follow the language chosen in the plugin
  settings.

## 0.99.1

### Fixed
- **Short freeze when adjusting to a fixed time** (and with other playlist changes in a long list). Every change of
  the playlist order rewrote the position of every row in the database, twice; with a few hundred waiting rows
  *Adjust* did this twice, thousands of writes, and with the SQL server sync on each one was also queued for upload.
  Now only the rows that really moved are written (an adjustment in a 600-row list: about 10 writes instead of
  about 2,400), and the changes of one adjustment are saved in one transaction.

## 0.99.0

### Added
- **Ad block as a clock element.** A clock (*Scheduler → clock*) can now contain an **Ad block** element. It is
  the N-th block slot of the hour from the *Ads* page (the minute comes from the Ads page and may differ per hour),
  so a clock can place a weather report, a chat and so on before and after the block, and the blocks are filled from
  the Ads page when the hours are generated.
  - Timing per element: *as in the Ads settings*, **HARD** or **SOFT**.
  - **Back-timing**: the block starts earlier, depending on its length, so that it ends exactly at the next fixed
    point (or at the end of the hour); the music before it adapts. A :58 block can end exactly at the top of the hour.
  - A block with no campaign leaves a placeholder caption ("AD BLOCK 8:05 – empty (no campaign)") above the next
    item and does not air. Regenerating the hour after adding a campaign fills it.
  - Clocks without an Ad block element work as before: the block slots are placed automatically between the two
    nearest items. If a clock does use Ad block elements, only the block slots it does not name are placed
    automatically.
- **Estimated start time** in the clock editor (new column *Start ≈*): when each element is expected to start in the
  hour, from the fixed points and the estimated lengths.
- Database schema 31 (the clock element type and a back-timing flag; existing installations are migrated).

## 0.98.0

### Added
- **Ad separation by sector.** A campaign now has a *Sector* (bank, telecom, alcohol, soft drinks…), chosen from an
  editable list (*Ads → Settings → Edit sectors…*) or typed freely. With *One sector only once per block* (on by
  default) the planner never puts two campaigns of the same sector into the same ad block, in addition to the
  existing one-client-per-block rule. A spot that does not fit any block is reported as not placed, as before.
- Database schema 30 (new `sector` column on campaigns; existing installations are migrated automatically).

## 0.97.0

### Added
- **Cue out threshold.** *Trim silence* (item editor and the bulk action in the library) now also finds the end point
  (cue out): the last moment where the sound is above a threshold, plus a short tail. Separate thresholds for music
  (default -50 dBFS) and jingles (-40 dBFS) and the tail length (300 ms) are in *Settings → Mix*.
  - The editor overwrites the cue out when you click the button; the bulk action sets it only where there is none, so
    a cue out set by hand is never changed.
  - Optional: the background analysis of imported music can set the cue out too (off by default).

## 0.96.0

### Added
- **Ad reports** (*Ads* tab → *Reports…*), for a chosen period or for the whole period of each campaign, for all
  campaigns or one:
  - **Scheduled report**: every airing that is booked in the playlist (date, hour, block, campaign, client, spot,
    status), with a summary per campaign: the number the weekly grid asks for, the number scheduled, the number aired,
    and a status (*NOT scheduled* shows a campaign that never got a slot, *Incomplete* how many are missing, for
    example hours that are not generated yet or airings that did not fit).
  - **Proof of broadcast** for a period or the campaign period (before: one day): the spots that really aired, with
    time, campaign, client, spot and length.
  - Both can be saved as CSV (details and summary).
- Database schema 29: the ad rows of the playlist are archived before the start-up clean-up removes played and past
  rows, so the scheduled report also covers days that are over (from this version on).

## 0.95.5

### Fixed
- Spot scheduler: the first block slot of an hour could stay empty. With one airing per hour per campaign every
  campaign picked the middle slot, so e.g. 12 campaigns with 3 slots of 4 spots filled only two blocks and dropped the
  rest. Airings are now spread over the blocks by load: every slot is filled evenly (4 + 4 + 4), and with few airings the
  slots are used in turn from hour to hour. The *What does not fit goes into the next block* option still decides
  whether an airing that does not fit its block is dropped or moved to another block.
- The playlist showed the full file length of an item, now it shows the real run time (from cue in to cue out), in all
  three views, in block and selection totals and in the remaining time of the playlist.
- A short item's own *Outro start* marker (up to 30 s: jingle, voice track, sweeper) is now also kept in Automatic mix
  when the item sits in a music category. Before, the waveform-based auto mix replaced it and the next item started
  at a different point than the transition editor showed. (The option *A transition saved in the Mix editor and the
  item's own mix point stay valid* in Settings → Mix still applies.)

### Added
- **Refresh** button on the playlist bar: it re-reads the waiting rows from the database (ad blocks, edits made
  elsewhere, items changed in the library) without a restart. Waiting rows are now rebuilt completely from the database
  after every generation.

## 0.95.4

### Changed
- Spot scheduler: the *At least between two airings* rule is removed (the field is gone from the campaign page and
  the planner ignores it). Every requested airing of a campaign goes into a block at its set time; a campaign still
  appears at most once per block.

## 0.95.3

### Fixed
- Spot scheduler: with several block slots in an hour and a campaign's minimum distance between two airings (default
  20 min), only the last slot of each hour (e.g. :58) got spots from the second hour on, because the next hour's first
  slot (:05) is closer than the minimum distance. The requested airings were silently dropped. Now the distance is
  kept where possible, but if the requested number of airings does not fit with it, the number wins and the distance is
  relaxed, so every block slot gets its spots. The distance is also checked against all airings of the campaign, not
  just the latest one. Existing future hours need *Regenerate future hours...*.

## 0.95.2

### Fixed
- Fixed-time adjustment: when songs are dropped before a fixed time (automatically or with *Skip until the fixed
  time*), the jingles left around them (sweepers, drops, IDs, jingles laid over a transition) are dropped too, so
  they no longer play back to back. A jingle stays only if a song still follows it (and no other jingle is right before
  it); one laid over a transition stays only between two songs. Ads, news, voice tracks, *other* items, fixed-time and
  timed items, and items inside a block (inserted playlist, ad block) are never dropped. The dropped jingles are listed
  in the error log.

## 0.95.1

### Fixed
- Playlist: the *Adjust…* button of the next-fixed-time bar no longer hangs out of the bar at the bottom.
- Playlist: the view switch (normal, compact, card) is now as tall as the buttons beside it.

## 0.95.0

### Added
- **Spot scheduler** (new *Ads* tab):
  - **Campaigns:** name, client, colour, start and end date, minimum gap between two airings, position in the block
    (anywhere, first, last), pause, and the spots (library items, normally of the Ad type) that take turns in order.
  - **Weekly grid:** for each day of the week and each hour, how many times the campaign airs (click +1, right click
    −1, drag to paint several cells), with a weekly and campaign total and a warning where the grid asks for airings in
    an hour that has no block slot.
  - **Block slots:** any minutes of each hour (for example 7:10, 7:35, 7:50), the same every day or with an own setting
    for a weekday.
  - **Blocks in the playlist:** when the playlist is generated, each hour's airings are spread over its block slots and
    each block goes between the two items nearest to its minute (fixed-time items are never pushed). The music before
    a fixed time is planned around the blocks, so the hour still ends on time. A block appears in the main playlist as
    one collapsible *AD BLOCK hh:mm* row in amber, with optional intro and outro jingles; settings for the maximum block
    length and number of spots, one spot per client per block, carrying what does not fit to the next block of the
    hour, and starting the block at a hard fixed time.
  - **Delivery:** per day the planned and aired airings of each campaign, totals against the order and any shortfall,
    the day's blocks, and a proof-of-broadcast CSV of the spots that actually aired. The generation report says how
    many blocks were made and how many requested airings did not fit.
  - The campaign, spot and block-slot tables are mirrored to the SQL server and can be written by external tools.
- Database schema 28.

## 0.94.0

### Added
- **Line input items** (*Library → Import → Line input (sound card)…*): the live signal of a sound-card input, for
  example a government programme taken from a satellite receiver, as a library item with a planned length. Put it at a
  fixed time in a clock, or start it with a timed event: Éter switches to the input on time, the item fades out at the
  end of the planned length and the next item follows (or move on by hand earlier). It is read on the player's own
  thread, kept live (about 0.2 s behind the input), and small clock differences between the input and the output card
  are evened out. While a line item is loaded, nothing else (stream input, talk recording) can open that input, and the
  other way round. Several items may use the same input (different titles and lengths). Shown as *LINE INPUT* in the
  playlist and the player.

## 0.93.0

### Added
- **Watched folders** (*Settings → Watched folders*) for files that are replaced regularly, such as a daily government
  programme (for example *A Voz do Brasil*). When a library file in such a folder changes (content, size, length), the
  database follows by itself: the new length is used by the playlist, the fixed times and the timing, the item plays to
  its end, end-relative marks (manual mix point, cue-out) move with the new end, and the waveform and analysis are made
  again. When the file name changes (for example it contains the date) and the old file is gone, the item moves to the
  newest file in the same folder whose name differs only in the numbers. A player that already has the item loaded
  reloads it; what is on air plays on unchanged. Files still being written are left alone until they have not changed
  for 10 seconds. Checked every minute and a few seconds after the folder changes; every change goes to the error log.

## 0.92.0

### Added
- **Stream Deck plugin** (Windows and macOS, Stream Deck software 7.1 or newer): Next, Auto, Stop and cartwall-button
  keys. The cartwall keys show the cart's own label and colour; Auto lights up green while Auto is on; Stop needs two
  presses; every press shows a check mark or an alert depending on Éter's answer. It uses the existing signed
  remote-control protocol (pairing with a code and a check number, per-device rights, *Remote live*), so nothing new is
  opened in Éter. Install `hu.eter.streamdeck-<version>.streamDeckPlugin` from the release page; guide:
  `docs/stream-deck.md`; source in `streamdeck/`, built by `scripts/build_streamdeck.sh`.

## 0.91.1

### Fixed
- Two-way SQL server: the takeover now enforces foreign keys like the main connection, so an external delete of a library
  item or category also removes (or, if it is in use by the playlist, refuses to remove) the rows that depend on it, and a row
  with a broken reference is no longer taken over.
- Two-way SQL server: rows an external tool saved moments ago are re-checked for 20 seconds, so a long external
  transaction that committed with an older timestamp is no longer missed. The initial takeover works in smaller pages,
  so the main thread's database writes wait less.
- Scheduler, "up to what fits" slots: when the chosen weighted or injected category has nothing to place, the final
  fit falls back to the slot's own category instead of leaving the time empty.

## 0.91.0

### Added
- **Two-way SQL server:** changes that external tools write into the writable `eter_` tables on the MySQL / MariaDB server
  (library and scheduling) are taken over by the running Éter within seconds, deletions included, and the library,
  categories and scheduler refresh. The server wins in a conflict; unsent local edits are never overwritten. A new
  `eter_modified` column (filled by the server, no triggers needed) marks changed rows; `eter_meta.refresh_request` or
  *Settings → SQL server → Refresh now* forces an immediate full comparison. A safety guard ignores an empty or
  mostly vanished server table. The playlist, play log and settings stay one-way.
- *Settings → SQL server:* option to switch the takeover off. New guide for tool authors: `docs/SQL-EXTERNAL.md`.

## 0.90.0

### Added
- Fixed-time adjustment: a **Skip up to the fixed point** button for a large overrun. Every row that would no longer start
  before the fixed time (half a minute of margin) becomes *skipped*: it stays in the list, greyed out, and can be restored.
- When the adjustment finds nothing to remove, it now says why (only scheduler-placed music without overlays, starting at
  least 90 s from now, at most two songs) instead of "the library has no item that fits".
- The *Ratios…* and *Injection…* dialogs show the shares on a coloured bar. The injection bar shows the expected share
  of each rule today (rules roll one after another, so a later rule's real share is smaller; rules outside their date
  window are left out).

### Changed
- Scheduler → *Rules…* is reorganised into cards (Repetition, Music flow, Fixed times, Generation and sweepers, Dayparts),
  each row with a short explanation next to the control.

## 0.89.0

### Added
- **Weighted category selection in the clock** (GitHub request): a *category* slot can now draw from several categories
  in given percentages, for example 40% Dutch, 20% polka, 20% country, 20% oldies (*Ratios…* button on the slot). The
  ratios must add up to 100%; *Equal ratios* and *Sum to 100%* help. If a category runs out of selectable songs, its
  weight is shared proportionally among the others. All the usual rules (rotation, separation, energy band, flow) still apply.
- **Injection** (*Injection…* button above the slot list): a secondary category (for example Christmas) gets into the
  regular hour with a given probability, for example 15%. Every music item of the clock is rolled separately and, on a hit,
  replaced by an item of that category, so the length of the hour does not change. Each rule can have a yearly repeating
  date window (for example December 1 – December 26); a window may wrap around the new year.
- Both settings are copied with *Duplicate clock*. Database schema 27.

### Notes
- Fill-to-the-fixed-point slots take part in the injection, but not in the ratios (they use one category).
- The ratios and the injection are not yet synchronised to the MySQL mirror.

## 0.88.0

### Added
- **Keyboard navigation between panels** (Settings → Shortcuts → *Navigation*; all keys can be changed):
  - **Alt+1 / Alt+2 / Alt+3** switch to the *Library*, *Cartwall* and *Played items* tabs;
  - **Ctrl+F** jumps to the library search, **Alt+P** to the playlist;
  - **F6 / Shift+F6** cycle through the panes: playlist → library list → search.
- The three tabs can also be reached with Tab (they do not take focus on mouse click) and show a visible focus ring.

## 0.87.0

### Added
- **Output equalizing** (Settings → General and audio → Outputs, a *Equalizing* box per output; GitHub #24): an even
  volume on the output, for example in front of an external audio processor such as Stereo Tool. It is a slow AGC to
  −16 LUFS, with a compressor at the stronger levels and a true-peak limiter (Off / Light / Medium / Strong). The setting
  belongs to the output device (channels playing to the same device share it), is remembered, and the measured
  loudness is shown next to the output. It runs on the output device's own audio thread, so the interface is never held
  up. Recording and the stream encoders still get the unprocessed signal.

## 0.86.0

### Changed
- Exact-time adjustment (overflow before a fixed point): the items the adjustment takes out of the playlist are no
  longer deleted. They stay in the list as *skipped* rows (greyed out, not counted in the timing), so nothing the
  scheduler placed disappears for good. A loaded (cued) item that is taken out is ejected from its player.

## 0.85.0

### Added
- Item editor: a **Save and close** button next to *Close* and *Save* (it stays disabled until something is changed;
  if saving fails, for example an empty title, the window stays open).

## 0.84.0

### Changed
- Clean main window: the library panel now has a three-tab header (**Library | Cartwall | Played items**) in place of
  the view drop-down, on both the library and the cartwall panel. The second row holds the category-tree toggle,
  breadcrumb, search, Filter and Import; *Categories…* and *Info* sit at the right of the first row. *Disabled items*
  are reached through the category tree only.

## 0.83.0

### Added
- Protection against a flood of song requests from the website, on all three levels:
  - **Éter Radio plugin 2.5.0** and **Éter Web 1.1.0**: a visitor (by IP address) can request one song, then has to
    wait (60 seconds by default, adjustable, 0 = no limit). The page tells the visitor how long. An IPv6 address counts
    by its /64 network. Behind a proxy or CDN there is a checkbox to read the address from `CF-Connecting-IP` or
    `X-Forwarded-For`.
  - **Éter**, for requests that go into the playlist by themselves (Settings → Website → *Protection against a flood
    of requests*): at most 3 requests are let in per 3 minutes (both adjustable); the others wait on hold, in order, and
    the website shows them as waiting. The held ones can also be approved or rejected by hand in the Requests panel.
  - **Alert**: when 50 or more requests arrive within a minute (adjustable), Éter stops processing requests. The new
    ones wait for approval until the presenter clears the alert (or rejects them all) in the Requests panel. The
    alert is logged, shown in the status line and on the Requests button.


## 0.82.1

### Changed
- The website packages now carry their version in the file name: `eter-radio-<version>.zip` (read from the plugin
  header) and `eter-web-<version>.zip` (read from `ETER_WEB_VERSION`). The folder inside the zip keeps its name, so
  WordPress still updates the same plugin. The release workflow attaches the versioned files.

## 0.82.0

### Added
- Item editor: two new markers on the waveform, next to cue in, intro end and outro start.
  - **Cue out**: where the item ends (instead of the end of the file); a handle on the waveform and a field of its own.
  - **Mix in**: the point of an item that lines up with the previous item's outro start. The item starts earlier by
    (mix in − cue in), while the outgoing item keeps its full level until its own outro start and fades from there. This
    gives deeper segues for songs with a quiet or fading-in opening. It is ignored for a manually saved transition
    (Mix editor), for "back to back" and "hard fade" clock transitions and for streams.
  - Keys 1–5 select the markers. The markers are saved with the item and shared with remote editors.
- Early outro start for short items (jingles, voice tracks) already works with the outro marker: set it where the dry tail
  begins and the next song starts there, under the item. The tooltip now says so.

### Changed
- Database schema 26 (a new `mix_in_ms` column; older databases are upgraded automatically).

## 0.81.1

### Fixed
- The Eject button on a player did not empty it: the item was put back as pending and the same song was loaded into the
  same player again. Now the ejected item is skipped and the next queued item is loaded.
- Deleting a timed event's item in the playlist made the next added song show the TIMED label (the label was kept by
  the entry id, which the database reuses). The label is now removed with the item.

### Added
- Timed events: "In Manual mode an 'start immediately' item starts by itself" can be turned off, so a timed item waits
  loaded for the right Ctrl.

## 0.81.0

### Added
- HARD and SOFT fixed times, set per clock slot (Scheduler → slot → "Fixed time type"): HARD starts exactly on time and
  fades out the playing item (e.g. the top of the hour), SOFT waits for the playing item to end (e.g. the half hour).
  "Same as the general rule" keeps the old global "At a fixed time" setting.
- Three playout modes: Manual (you start every item), Assist (plays everything by itself, stops at a "Stop after this"
  marker) and Auto (plays everything, ignores stop markers). An existing "Auto" setting becomes Assist, so nothing
  changes for current users.
- Settings → Appearance: a switch to turn tooltips off.
- Settings → General and audio: an Inputs section listing the capture devices and which function uses which input.
- Item editor: the data fields are now in three tabs (Data / Scheduling and analysis / Transition); the waveform and the
  markers stay visible below.

### Changed
- The "next fixed time" bar is one fixed-height line (`Next fixed time 08:00:00 gap 0:44 over · 08:30:00 gap 2:00
  under`) with the Adjust button; the title and details are in its tooltip, so a long title no longer resizes the
  playlist.
- Library columns: dragging a column edge only changes the nearest stretching column to its right (the columns on the
  left no longer move); the widths are still remembered.
- More padding between the categories in the library tree.
- The stop button was removed from the playlist rows; the marker is still set from the right-click menu ("Stop after
  this") and shown as a red line.

## 0.80.1

### Fixed
- MIDI fader start: pulling the fader down now finishes the item (it counts as played, the player is freed and, in
  Assist mode, the next item is loaded), so a short fader-up/fader-down no longer keeps replaying the same song.
  Settings → MIDI → "Pulling the fader down finishes the item" turns this off to get the old behaviour (stop at the
  start point, item stays loaded).
- MIDI lag: every fader message wrote the mixer level to the settings file on the GUI thread, which made the
  interface stall and delayed or dropped controller messages (a fader sometimes stopped short of the maximum). The
  levels are now saved a moment after the fader stops moving.

## 0.80.0

### Added
- Brazilian Portuguese interface (Settings → Language → Português (Brasil)), complete: all 3309 texts translated.
  Restart the program after changing the language. Translation corrections are welcome (see CONTRIBUTING.md).

## 0.79.0

### Added
- Settings → Clock: the clock panel can be switched between the digital clock and a new studio clock. The digital
  clock is customisable per element (time, time to the next hour, date): shown or hidden, font, size, colour and
  weight. The studio clock is a ring of 60 dots (the seconds of the minute, or the minutes left to the end of the
  hour) around segment-style digits, with the seconds below.
- The studio clock follows the colour scheme (light, dark, custom) by default; its dot and digit colours can also be
  set by hand. Faint "8" segments and the seconds can be switched off.

## 0.78.0

### Added
- Settings → Playlist: played items can disappear from the playlist automatically (they stay in the library). A
  number sets how many played items remain visible (0 = none). By default the last 30 stay visible, as before.
- Settings → Playlist: items can be assigned to a player by kind, for example music on B and jingles on A. It is off by
  default. When the chosen player is busy the item goes to the next free player, so nothing gets stuck.
- The waveform of the mini mix editor can be zoomed out further (up to 5 minutes, it was 96 seconds); the time marks
  follow the zoom.

## 0.77.0

### Changed
- Automatic speech recording: the single "when to start" list is replaced by two independent conditions: when playback
  stops (no player is playing) and/or when the microphone is on (F8, a MIDI button or the Mic button). Non-music items
  such as a news bed or a jingle no longer start a recording on their own. When the microphone is switched on, the
  recording starts at once, even if nothing is audible yet.
- New "Record from" choice: the broadcast (program output) or a sound card input, for example only the microphone
  without the music or the bed. An existing "when to start" setting is carried over.

### Fixed
- The artist biography popup of a player could run off the right edge of the screen when the window was wide. It now
  stays inside the screen (it opens to the left of the button or above it when there is no room).
- Categories dialog: the list rows could overlap (cut-off text, uneven swatches) on some systems and display scales.
  The rows now have a fixed height computed from the font.

## 0.76.0

### Changed
- The clean main window is the default on new installations. An existing installation with a saved layout keeps the
  classic main window until it is switched on (Layout menu or Settings → Appearance).

## 0.75.1

### Fixed
- The player's transport buttons kept the icon colours of the previous colour scheme after switching (light icons on
  the Light scheme); they are redrawn on every scheme change, and the lit Play button's icon is readable on the accent.
- The playlist view switcher (normal / compact / card) had fixed dark colours that did not follow the colour scheme,
  and its buttons were misaligned. It is now a segmented switch like the mode switches, in the scheme's colours.

## 0.75.0

### Added
- **Keep text readable** (Settings → Appearance, on by default): text and secondary text that are too close to their
  background are made lighter or darker automatically; if the background or button colour clashes with the text (for
  example a light background with dark panels), its lightness is adjusted. Text on coloured surfaces (player letters,
  chips, buttons, category boxes, cart buttons, the presenter view) is dark or white, whichever reads better. Contrast
  badges next to Text and Secondary text show the ratio on the panels. Built-in schemes are not changed by it.
- **Level meter colours**: three new scheme colours (low below −12 dB, medium −12…−3 dB, peak above −3 dB and clip)
  used by the mixer, the player meters and the mic meter, with a preview bar and a Default button. They no longer come
  from the accent and error colours. Built-in schemes keep the meter colours they showed before; exported schemes
  include them.

### Changed
- While on air, the player's border, the remaining time and the ON AIR pill use the player's own colour instead of the
  accent colour.
- The mixer's OUT strip is set off only slightly (derived from the panel colour) instead of using the button colour.
- The web remote page follows the colour scheme.

### Fixed
- Custom colour schemes: several fixed dark text colours on coloured fills became unreadable; widget style sheets in
  the presenter view were colour-mapped twice.

## 0.74.0

### Added
- **Weekly schedule for the program logger**: Settings → Program logger → "When to record?" can be set to
  Continuously (as before) or By weekly schedule. A 7 × 24 grid selects the hours (click or drag; click a day name
  for the whole day), with presets (weekdays 6–10, weekdays, weekend, all, clear). Recording stops exactly at the
  end of a slot (the hour file is closed) and starts a new file when the next slot begins. The page shows the weekly
  hours, what it is doing now and the disk space estimate for the selected hours; outside the schedule the status
  bar shows a grey "○ Recording: <next start>".

## 0.73.0

### Added
- **Stop after this item** in the main playlist: every waiting or playing item has a stop button at the right end of its
  row (all three playlist views), and the same toggle is in the right-click menu. When the item ends, the next one does
  not start on its own – not at the mix point in Automatic mode, not by an assisted-mode auto transition, not by the
  dead-air or stall guards, and no voice track before the mix point. Next starts it as usual. The stop is marked with a
  red button and a red line under the row, applies once, and is kept across restarts. Fixed-time items still start at
  their time.

### Changed
- The mini mix editor in the playlist is opened by a crossfade icon instead of the arrow.

## 0.72.0

### Changed
- The simplified presenter view now uses the clean main-window look: amber Éter brand in a one-line header, a clickable Automatic/Assisted mode switch (same as on the main window), a neutral "now playing" card with the player chip and amber ON AIR pill, title above the artist, a waveform-style progress bar with the blue gradient and mix marker, and an amber primary "▶ Start now" button for the next item.

## 0.71.0
- **Remote control page in the new look**: the browser control page now looks like Éter's clean main window.
  - One header row with the Éter name, the station, a connection dot, the device and its rights, Lock and Forget.
  - An "On air" card like the main window's on-air strip: the player's letter in its colour, the ON AIR badge, title and
    artist, the time remaining in large amber digits, a progress bar with the mix-out point marked, and on the right a
    large Next button with the next item's title, Stop, and an Automatic / Assisted switch.
  - Playlist rows show title and artist on two lines with a category dot, and the status in the player's colour
    (A amber, B blue, C teal); rounded cards, buttons and fields, IBM Plex Sans throughout. Phones get the same layout
    stacked.
- Remote control page: the cartwall buttons were never shown (the page looked for a field the playout did not send).
  They now appear, in the button's (or the wall's) colour, and only the buttons that fit the wall's grid.

## 0.70.0
- **Customisable keyboard shortcuts** (roadmap): *Settings > Keyboard shortcuts* lists every action with its key, grouped
  (Playback, Playlist, Cartwall, Library and database, Tools and windows, Presenter view, Remote control), with a search
  that matches action names and keys and an All / Changed / No key filter.
  - Click a key and press the new one; Esc cancels, Backspace clears. A key can belong to one action only: choosing a
    taken key asks whether to move it. Changed keys are marked, with the default shown and a ↺ button to restore it;
    *Reset all*, *Export…* and *Import…* (a .json file, to give several studio machines the same keys) are at the bottom.
  - Next and Mic can also be set to a right-hand modifier on its own (right Ctrl, right Shift, right Alt / AltGr); Next
    stays on right Ctrl by default.
  - New actions with keys: start/stop player A, B or C, fade out player A, B or C, cartwall buttons 1–16 of the visible
    wall (buttons 1–9 get the number keys by default; an empty button only shows a note), stop all carts.
  - The key to leave the locked presenter view can be changed but not cleared, so there is always a way out.
  - The Mic key (Settings > Mic) and the remote-control kill key (Settings > Remote control) are now set on the new page;
    the old pages show the current key with a link. Existing settings are kept.
  - The new keys show in the menus, in the command palette and in tooltips. In a text field, keys without a modifier
    (letters, numbers, Space) keep typing.
- Clean main window: menu shortcuts (for example F9, Ctrl+P, Ctrl+Q) work while the menu bar is hidden, and the
  Transitions and Mode switches on the On-air control panel show which option is on again.
- The Next button and the presenter view's Start now button show the key that is set for Next.

## 0.69.2
- Clean main window: the Layout button in the header shows when the layout is locked (lock icon, "Layout locked"),
  like the classic one.
- Library: when an item's played time or data changes (playing it, editing it, background analysis), the row moves to
  its place in the current sort order; the selection moves with it. Before, it stayed where it was until the list was
  sorted again.
- Presenter view: the quick buttons only show carts that are visible in the cartwall's grid (after making the grid
  smaller, the carts that no longer fit were still offered there).
- Library category tree: the counts of the Maintenance filters are worked out in one pass, and only when the library
  changed, instead of going through the whole library once per filter on every refresh (noticeable with very large
  libraries).

## 0.69.1
- Menus: no two menus share the same Alt letter any more (Hungarian: *Ablakok* is now Alt+B, *Súgó* Alt+G; German:
  *Bibliothek* Alt+L, *Werkzeuge* Alt+K; Dutch: *Bibliotheek* Alt+L). In the clean main window an Alt+letter shared by
  two menus did nothing; if a translation ever repeats a letter again, pressing it again opens the next menu.
- Memory: the library is no longer held twice in memory. After the first play or background analysis the library list
  made its own full copy next to the database's cache; with a large library this could be hundreds of megabytes.
- Memory: waveforms loaded for the Mix editor and the playlist's mini mix editor no longer pile up for the whole run;
  above 400 the ones not in the playlist are dropped (they are reloaded when needed).
- A waveform that could not be read once (for example a network drive that was briefly unavailable) is tried again
  later instead of staying empty until restart (Mix editor and Mixdown).
- Presenter view: it no longer re-applies its styles ten times a second, which kept the CPU busy while it was shown.
- Clean main window: the Transitions and Mode switches move to the header while the On-air control panel is closed
  or hidden (for example on other pages with "hide the player panels" on), so they are always reachable.
- Deleting a category that items had as an additional category now refreshes the library at once (the "+1" and the
  filters no longer show the deleted category).

## 0.69.0
- **Clean main window** (optional): *Layout > Clean main window*, or *Settings > Appearance > Clean main window*. The classic
  main window stays the default and can be switched back at any time; every function is kept, with the same shortcuts.
  - One header row instead of two: the menu bar is under the ☰ button (Alt+letter still opens the menus), the pages are
    next to it, and Layout, Presenter view and Settings (⚙) are on the right. Song requests and the stream badge stay in
    the header.
  - The Transitions (Automatic mix / Mix editor) and Mode (Automatic / Assisted) switches move to the On-air control panel,
    under the Next, Mic and Stop buttons.
  - The mixer is compact (level bars only); "Mixer ▸" expands the full mixer with faders and mute, and collapses it again.
  - A side rail on the right opens and closes the Song requests, Notes and Info panels.
  - The playlist toolbar keeps the view switch, On air, Voice track, Insert playlist and →A/→B/→C; Delete and Clear list
    move to the ⋯ menu (Delete and the context menu work as before).
  - With a locked layout the panels have no title bars; switching it on locks the layout, and turning off *Lock the
    layout* brings back the title bars, so panels can be moved, floated, maximised and closed as before. Going back to
    the classic window restores the previous lock state.
  - The status bar shows the database item count only; the path is in its tooltip.

## 0.68.0
- The mini mix editor that opens inside the main playlist now previews from wherever you click: a click on the waveforms
  starts the preview from that point (if it is already playing, it jumps there). A click on the incoming item without
  dragging it does the same; dragging still moves the mix point. The "▶ Transition" button still starts 5 seconds before
  the mix point.

## 0.67.0
- **Category tree in the library** (roadmap): the category drop-down is replaced by a tree on the left of the library.
  It lists *All items*, then each type (Music, Jingle, Ad, News, Voice track…) with its categories under it, each with an
  item count; items that are in a category only as an additional category are shown as "+N" (for example "120 +30").
  Clicking a type shows all of its categories together, clicking a category shows that category. Below them are the
  *Maintenance* filters (no intro, not played for 90 days, missing file, possible duplicate…; counts appear when the
  branch is open), *Saved searches* and *Disabled items*.
- Library items can be dragged onto a category in the tree: dropping adds the category as an additional category (the
  main category stays), holding Shift moves the items (it becomes their main category). A tooltip shows which one will
  happen.
- Right-click on a category in the tree: new category of the same type, rename, colour, manage categories, and delete
  (only when the category is empty). Right-click on a type: new category, expand or collapse all types.
- The button at the left of the library header hides or shows the tree; the tree's width and its open branches are
  remembered. When the library panel is narrower than 520 px, the tree folds into a button showing the current selection,
  and the same tree opens from it.
- Saved searches now also remember a selected type.

## 0.66.0
- **One file in several categories** (roadmap): an item keeps its main category and can now also be in any number of
  additional categories. In the library, right-click → *Also add to another category* (several items at once too), and
  *Remove from additional category*; in the item editor the new "+ category" button next to the category does the same.
  The item stays one item (one play history, one analysis, one set of markers), but the scheduler picks it for clock slots
  of its additional categories too, the library's category filter and the Mixdown library list it there, gap filling
  before a fixed time and the website's request list (when limited to categories) see it as well. The Category column
  shows "Music +2" with the additional categories in the tooltip, and the category filter shows how many items are in a
  category as additional ones. Making an additional category the main one removes it from the additional ones; deleting
  a category only removes it from the items' additional categories.
- Database schema 25 (new table `item_categories`, also mirrored to the SQL server).

## 0.65.0
- **Presenter view** (roadmap): F11, *Windows > Presenter view* or the new "Presenter view" button on the right of the menu
  bar switches the main window to one screen with large type for whoever just presents the show. It shows what is on air
  and how long is left (with intro countdown, a progress bar with the mix point and when the next item starts), the next
  item with a big "Start now" button (right Ctrl works as always), the next fixed time with a countdown, the next four
  items (playlist notes included), a big Mic (ON AIR) button with the time the mic has been on, the notes of the Notes
  panel, and six quick buttons from the cartwall. Playback carries on unchanged; floating panels are hidden while it is
  shown. "Full view" (or F11) goes back.
- *Settings > Presenter view*: which blocks are shown, the cartwall wall for the quick buttons, text size (normal, large,
  very large), opening it at start-up, and **locked mode**: the full view then needs a PIN (set in the same place, stored
  as a hash), and keyboard shortcuts other than the mic key, right Ctrl, F11 and Ctrl+Shift+F12 are blocked. All settings
  are per computer.
- Playlist notes changed elsewhere (another computer, the remote editor) now show up in the playlist without a restart.

## 0.64.0
- **First-time setup wizard** (roadmap): on a new installation (empty library, wizard not run yet) Éter opens a short
  step-by-step setup: language, colour scheme and font size; two or three players; the outputs of the players and the
  preview, with test tones, and mic ducking; music folders to import and a basic set of categories (Music, Jingle, Advert,
  News, Voice track); whether to open the Stream settings; and the program logger with its keep time. Every step can be
  skipped, "Not now, later" closes it, and a summary shows what will be set. It writes the same settings as the Settings
  window and can be started again any time from *Tools > First-time setup wizard...* or from *Settings > General and audio*.
  Changing the language switches the wizard right away (the main window at the next start).
- **Two-player mode** (roadmap): *Settings > General and audio > Players* now offers 2 players (A, B) or 3 players
  (A, B, C, as before and still the default). With two players A and B take turns, and C disappears from the player strip,
  the mini mixer, the playlist's load buttons and menu, and its output is marked as not used. If you switch while C is
  playing, it finishes and then disappears; an item waiting in C goes back to the playlist. The setting is per computer.

## 0.63.1
- **Keep recordings forever**: *Settings > Logger* now has a *Keep forever (never delete)* checkbox next to the keep time,
  both for the hourly program logger and for automatic speech recording. Speech recordings could already be kept forever by
  setting the keep time to 0, which was hard to find; the program logger was limited to 365 days and could not keep files
  forever at all. The keep time now goes up to 3650 days for both, and with *Keep forever* the space estimate shows the
  growth per day instead of a total.

## 0.63.0
- **MIDI mic fader**: in *Settings > MIDI* the new action *Mic (ON AIR): fader* can be learned to a fader of your mixer or
  controller (for example the mic fader of a RØDECaster). Raising the fader above the fader-start threshold switches the
  Mic (ON AIR) on (players duck, the mic is logged, webhooks fire), pulling it down switches it off. The button action
  (on / off) is still there, and the same fader can also be used for other fader actions.

## 0.62.0
- **Hand-set transitions can start by themselves in assisted mode**: with *Settings > Automatic mix > Assisted mode > A
  transition set by hand starts by itself in assisted mode too* (off by default), a transition you set between two items in
  the Mix editor or in the playlist's mini mix editor starts the next item by itself at the mix point, without pressing right
  Ctrl. All other items still wait for you, and an item with a fixed time still never starts by itself in assisted mode.
  In the playlist such a transition is marked with a green "MIX ▶" chip.

## 0.61.0
- **Cartwall customisation** (roadmap): right-click a wall's tab → *Grid size (button size)* sets the number of columns and
  rows of that wall, from 1 × 1 up to 8 × 8 (presets or *Custom...*). A smaller grid gives bigger buttons. Each wall keeps its
  own grid.
- **Per-button colour and size**: right-click a button → *Button colour* (the palette, a custom colour, or back to the wall
  colour) and *Button size*: normal (1 × 1), wide (2 × 1), tall (1 × 2) or large (2 × 2). Buttons fill the grid in order;
  a bigger button pushes the following ones on, and buttons that no longer fit are hidden (they are kept and come back with a
  bigger grid; the footer shows how many are hidden). Replacing the sound of a button keeps its colour and size.
- Walls can now have up to 64 buttons (8 × 8) instead of 16. Existing walls stay 4 × 4.

## 0.60.2
- **Fixed: the splash screen did not appear when start-up was slow (Windows).** Windows hides the window of a program that
  does not check its messages for 5 seconds (it is treated as "not responding"), and a slow SQL server check or a large
  library kept the program busy for longer than that, so the splash disappeared. Now the SQL server check (and, when needed,
  the backup and the download of the server data) runs in the background while the splash stays alive, and the long
  library loading steps keep the splash alive and its timer running. When start-up is quick, nothing changes.

## 0.60.1
- **Much faster start-up with a large library**: the library is read from the database once and shared by the pages that
  need it (main library, Playlist editor, Scheduler, Mixdown) instead of four times, and it is sorted only once, with
  pre-computed sort keys, instead of about ten times. With a 265,000-item test library the "loading the library" step went
  from 11.1 s to about 2 s.
- **The splash screen appears earlier**, right after the theme is loaded, instead of after all preparation.
- **The start-up check of the external SQL server is now written to the log**: how long connecting (including loading the
  MySQL/MariaDB driver) and the queries took, the server version, the number of items on the server, and whether the server
  data had to be downloaded or the server was not reachable. The start-up time line also lists the first steps (starting Qt,
  log/settings/language, theme and fonts) when they are slow.
- The splash screen's timings use the application font, like the rest of the program (it still used a fixed-width font).

## 0.60.0
- **Artist groups** (roadmap): *Scheduler > Artist separators > Artist groups...* lets you list bands together with their members
  as solo artists (one group per line, names separated by ";", e.g. "Queen; Freddie Mercury; Brian May"). All names in a group
  count as the same artist, so the band and its members do not play back to back within the "Artist again" time. This applies
  to the schedule generator and to the gap filling before a fixed time. Groups that share a name are merged.
- The editor can **suggest members from MusicBrainz**: put the cursor on a line, press the button and the members (or, for a
  solo artist, the bands) are appended to the line for you to check. It is the only thing in this window that goes to the
  internet, and only when you press the button.

## 0.59.1
- **Fonts**: the application font is now **Segoe UI on Windows** (the bundled IBM Plex Sans on macOS and Linux, or when Segoe UI
  is missing). Changing the font size (Settings > Appearance) only changes the size and always keeps this family.
- **Numbers no longer use a separate font** (the monospaced IBM Plex Mono is gone): times, counters, the clock, the library
  and the playlist all use the application font. The playlist can still have its own font in Settings.

## 0.59.0
- **Note rows now behave like any other row** (the "Note" item of the hour templates, shown above an item): click one to
  select it, **drag** it onto another item (it goes in front of the first stand-alone item below the drop mark; if that item
  already has a note the text is appended), **Delete** removes it, **Ctrl+X** cuts and **Ctrl+C** copies it (also to the system
  clipboard as text), and **Ctrl+V** pastes it onto the selected item (appended if the item already has a note). The right-click
  menu offers the same. Everything can be undone with Ctrl+Z. Notes can only sit in front of stand-alone items, because the
  notes of items inside a block are not shown. Before this the note row could not even be selected.

## 0.58.0
- **Loaded and playing items take the player's colour on the whole row**, in all three playlist views (normal, compact, card), not
  just the strip on the left: the item on air, the standby item and the loaded item are tinted with the colour of their player
  (A/B/C; Settings > Appearance). The strength still tells them apart (on air strongest, leaving and loaded lighter), as do the
  status texts. In the card view the time rail of the playing item uses the player's colour too.

## 0.57.1
- The "new version available" window now has a plain **Download** button that opens the Releases section of the website
  (https://eter.co.hu/#releases) instead of the GitHub release page.

## 0.57.0
- Build: the macOS dependency install retries when Homebrew stops with a transient "File exists" error (seen on the Intel runner) and then verifies every package is installed.
- **Release notes from the changelog**: the GitHub release page now lists everything that changed since the previous release (taken from this file), written by the build workflow, instead of an automatic "full changelog" link (`scripts/release_notes.py`).
- **Automatic speech recording** (roadmap, off by default): Settings > Recording (logger) > *Automatic speech recording*.
  Saves the on-air sound (microphone included) to separate MP3 files ("Beszed-date-time.mp3") in one folder, only while the
  chosen condition is met: *when no music is playing*, *when the microphone is on*, or *only when both are true*. Silence is
  not recorded (the take ends after 4 s of silence or 1.5 s without the condition), takes shorter than 2 s are discarded,
  and a take longer than 30 min is split. Quality and retention (0 = keep forever) are configurable; only its own files
  are ever deleted. The 0.5 s before the speech starts is kept so the first word is not cut off.

## 0.56.0
- **Automatic backup of the important settings** (roadmap): the settings stored on this computer (layout and panels, audio
  devices and mixer, MIDI mappings, webhooks, stream/recording, connections, analysis) are saved to a folder at the chosen
  interval (hourly, daily, weekly; Settings > General and sound), on exit, and with *Back up now*. Passwords and tokens are
  never included. A new file is written only when something changed (window size and position do not count); the oldest
  are rotated away (5-100 kept, default 14). The default folder is in the data folder, so it survives a wiped configuration.
- *Tools > Restore settings from backup...* lists the backups and loads the chosen groups at the next start. If the program
  finds no settings of its own (new computer or lost configuration) but backups exist, it offers the restore at start-up.

## 0.55.0
- **Quick voice tracks can delete themselves after playing** (roadmap): new checkbox "Delete after it has played once" in the
  quick voice track window (only when the recording goes into the playlist). Once it has played and is no longer waiting in any
  playlist, the recording is removed: the file in the voice track folder, the library item and its played playlist rows.
  A recording that has not played yet, or still waits in the playlist, is never touched. Saving to the library only keeps it.

## 0.54.1
- The "new version available" notice moved from the status bar to the top tab row, right next to the STREAM indicator (short pill: arrow and version number; details in the tooltip).

## 0.54.0
- **Update check from the website, with a configurable interval.** The program now looks for new versions on eter.co.hu
  (`latest.json`, which carries the release shown in the website's Releases section), falling back to GitHub if the site
  is not reachable. New setting (Settings > General and sound > Updates): check hourly, daily (default) or weekly.
  `scripts/update_site_release.py` writes `site/latest.json` for each release.

## 0.53.2
- **Info panel and artist lookups only for music** (GitHub report): jingles, station IDs, ads and other non-music items are no longer
  looked up on MusicBrainz, Wikipedia or TheAudioDB (neither automatically, nor from the library menu, the player or the info panel).
  The info panel shows a short note for them instead of "loading".

## 0.53.1
- **Web requests no longer push a jingle back** (GitHub report): a request is now placed after any non-music items (jingles, IDs, ads)
  that follow the playing item or a fixed-time item, instead of in front of them, so a jingle that the clock put right after
  a fixed item stays where it was scheduled. Fixed-time rows are never hopped over.

## 0.53.0
- README: link to the project website (eter.co.hu) at the top.
- New setting (Settings > Appearance > Font size, 11-22 px): the text size of the whole program (menus, buttons, lists, players), applied immediately without restart. The playlist keeps its own separate font setting. The existing "Interface size" (whole-UI zoom) is unchanged.

## 0.52.2
- Compact playlist view: more vertical padding in the rows.
- New setting (Settings > Appearance): playlist font family and size. Row heights and layout scale with the font in all three views, so it can be adapted to any screen resolution. Applies immediately; "Default" resets it.

## 0.52.1
- **Web requests went far down the playlist** (GitHub report, regression from 0.51.1). The check whether a request fits
  before the next fixed-time item counted the whole already-filled list before the fixed point, so with a full playlist
  every request was moved below the next fixed item – sometimes more than an hour later. Now only the request itself
  has to finish before the fixed point, counted from where it goes (right after the item on air, below earlier
  requests). The scheduled tracks behind it are taken out by the fixed-point adjustment as before; requests are never
  removed by it. A request is moved below a fixed item only when it would really run into it.

## 0.52.0
- **Genre** (GitHub request). Every library item now has a genre (free text):
  - read from the file's tag when importing (and from a *Genre* column in a CSV list import);
  - a **Genre** column in the library (sortable, and the library search also finds genres), a *Genre* field in the item
    editor (with completion from the genres already used) and *Set genre…* in the library's right-click menu for one or
    many items at once;
  - a new scheduler rule, **Scheduler → Rules → Same genre in a row** (no rule, at most 1…6): the generator avoids
    putting more of the same genre back to back. Items without a genre don't count and don't break the run. The playlist
    marks a row that breaks the rule with the ⚠ flow warning, and the report after generating shows how many tracks are
    within the rule. The remote editor carries the genre along.
  - The database is upgraded automatically (schema 23).

## 0.51.3
- **Playlist views, tweaks from feedback:** the compact and card views now show the intro length of music items (as
  the normal view does: `intro 0:08`), and all three views use the same lettering as the library list – the
  application font at 13 px in regular weight for titles and artists, and 12 px regular numbers – which looks cleaner.

## 0.51.2
- **Gap fill between back-to-back fixed items** (GitHub report): with a clock made of fixed items only (for example a
  station ID every 15 minutes) and *Fill before fixed points* on, the list was filled only in the last moment – after
  the previous fixed item had started the gap before the next one was noticed, plus a 3 second wait, so there could be
  about 2 seconds of silence. Now the gap before a *following* fixed point is filled while the previous fixed item is
  still waiting (from 3 minutes before), and one round puts in as many tracks as the gap needs (up to 8) instead of one
  per minute.

## 0.51.1
- **Web song requests no longer get cut off by a fixed-time item** (GitHub report). A request added directly to the
  playlist used to go right after the item on air, even when it could not finish before the next fixed-time item – the
  fixed item then cut it off halfway. Now the request goes there only if it fits completely before the next fixed point;
  otherwise it is placed below that fixed item (and its block), and if it does not fit before the following fixed point
  either, below that one, and so on (so it may end up in a later hour). Requests already waiting stay in order, and
  a status-line message tells when a request was moved down.

## 0.51.0
- **Import the library from a list (CSV, TXT, M3U)** – for moving over from another system such as StationPlaylist
  (GitHub request). *Library → Import → List (CSV, TXT, M3U)…* opens a window with a preview and a drop-down above
  every column to say what it means (file path, artist, title, album, year, category, start point, intro end, mix
  point, length, BPM, key, energy, vocal, last played). Columns are recognised by their header names (including the
  StationPlaylist export: *Filename, Cue, Intro, Segue, Gender, Energy, Last Scheduled …*), the delimiter and encoding
  are detected, and the mapping is remembered for the next list with the same header. A **path replacement**
  (e.g. `D:\MP3-DATA` → your music folder) turns the old system's paths into local ones. Times may be seconds,
  milliseconds or `m:ss`; for StationPlaylist lists *Intro is a length from the cue* is ticked automatically
  (intro end = Cue + Intro) and a Segue at the very end of the track is ignored. M3U/M3U8 and plain text lists
  (one path per line, `#EXTINF` titles) are accepted too. New files go through the normal import (tags, length), then
  the list's markers, tempo, key, energy, vocal type and last-played time are applied; items already in the library are
  skipped or updated, as chosen. Files that do not exist on this computer are not imported and are listed at the end.

## 0.50.0
- **Selectable playlist view** (GitHub request): three small buttons at the left of the Playlist panel's button row
  (and *Windows → Playlist view*) switch between **Normal** (as before), **Compact** (one 28 px line per item, about
  twice as many items visible) and **Cards** (a rounded card per item: colour bar, large title, artist, category,
  tempo/key, large length, a status badge, a progress bar on the item on air, and a time rail with the start time on
  the left; the item on air is marked *now*, the one waiting *next*). All three show the same states and badges
  (FIX, timed, request, MIX, VT, ↝ over intro, missing file …); selection, drag and drop, the right-click menu and
  expanding an item work the same. Switching does not reload the list, and the choice is remembered. The remote
  editor's playlist keeps its table for now.

## 0.49.0
- **Trim silence from the Library right-click menu** (GitHub request): *Trim silence* (also for a multi-selection) does
  what the item editor's *Trim silence* button does, for many items at once: the start point moves to the first sound
  (by the cue-in threshold in Settings → Mix) and, for non-music items (jingles, station IDs …), the outro moves to the
  audible end, so the next item starts right after it and no silent tail is played. It runs in the background with
  progress in the status line, skips streams, and asks first when several items are selected, because their existing
  start point and outro are overwritten (a start point that would fall after an existing intro end is left alone).

## 0.48.1
- **The remote editor window no longer comes out larger than the screen** (reported on an Intel MacBook): the window
  started at a fixed 1440 × 900 and could not be made smaller than about 1780 px wide, because the Mix editor part
  needs ~1190 px by itself. The window now starts at a size that fits the screen (minus the menu bar and the Dock),
  and the Mix editor part scrolls sideways on a narrow screen instead of forcing the window wider.

## 0.48.0
- **macOS on Intel** (GitHub request): the release now also has `Eter-…-macos-x86_64.dmg` for Intel Macs, next to
  `macos-arm64.dmg`. `scripts/build_macos.sh` builds for the architecture of the Mac it runs on (`uname -m`) and names
  the disk image accordingly; the workflow builds both on separate runners. FFmpeg needs `nasm` on Intel
  (`scripts/build_ffmpeg.sh` falls back to a build without x86 assembly, with a warning, if it is missing).
  The minimum is still macOS 14, so on Intel that means a 2018 or newer Mac. The Intel package is untested on real
  hardware so far.

## 0.47.1
- **The list no longer runs dry before a fixed-time item** (GitHub feedback: air stopped at 15:20, resumed at 15:30):
  the automatic gap fill before a fixed point only started 30 minutes ahead of it. If the playlist ran out sooner
  (an hour generated shorter than the hour, with a fixed item at the next full hour), nothing played in between. Now
  the fill starts as soon as the items on air and waiting would run out within three minutes, however far the fixed
  point is.
- **Background analysis disturbs the main window much less** on a big library: the BPM/key analysis already ran on its
  own low-priority thread, but every analysed track made the main thread count the whole library, search it again for
  the next job and reload the entire Library list every 15 seconds. Now the pending count is kept up to date locally
  (a full count only every 200 tracks), the next jobs are fetched 64 at a time, and an analysed track refreshes only
  its own row; the full refresh happens once, when the analysis is finished. Idle check: every minute instead of every
  20 seconds.
- Fixed the `NOT NULL constraint failed: settings.value` error in the log: saving a setting with a null text now
  stores an empty text.

## 0.47.0
- **Early segue over the next song's intro for sweepers and jingles** (GitHub feedback): an item, or a whole category,
  can now be set to play over the intro of the song that follows it – the song starts underneath, so a sweeper or
  jingle and the song overlap tightly, radio style. Item editor → *Then*, or Library → Categories… → *Then*:
  *Automatic*, *Right after, no overlap* or *Over the next song's intro* (ending where the intro ends, or starting
  together with the song, with the song ducked underneath by a set amount). It works for every row – added by hand,
  timed, requested or read from an external playlist – not only for clock elements. It applies only when the song has
  a marked intro and the item fits into it; otherwise the song follows without overlap. A transition set in the clock
  or saved in the Mix editor still takes precedence. The playlist shows the mark and the start times include the
  overlap. (A fixed early segue point is still the item's *Outro start* marker.) Database schema 22.

## 0.46.0
- **German and Dutch interface** (GitHub feedback): Settings → Language now offers Deutsch and Nederlands next to
  English and Magyar (takes effect after a restart). Dates and numbers follow the language. The Info panel fetches
  biographies in the chosen language where TheAudioDB or Wikipedia has one (otherwise in English). The browser remote
  shows German or Dutch when the browser is set to it. Translations live in `i18n/de.json` and `i18n/nl.json`; a missing
  string shows in English. Corrections by native speakers are welcome.
- **Quick voice track** (GitHub feedback): a *● Voice track* button in the Playlist header (also Tools → Quick voice
  track…, Ctrl+R) opens a small recorder: record from the microphone while on air, listen back on the preview output,
  retake, give it a name, and save. It goes into the library (voice track category) and, as chosen, right after the
  item on air, after the selected row or at the end of the playlist (or only into the library). Silence is trimmed
  from both ends.
- **Auto-save in the Mix editor** (GitHub feedback): a new *Auto-save* option (on by default) under the Save button saves
  a transition about 1.5 seconds after a change (once the mouse is released), and at once when you open another
  transition, switch the 3-item view or leave the page. Unsaved changes are no longer lost on switching.

## 0.45.1
- **Fix: a short item (jingle) could play two or three times with one log row** (GitHub report). When the window was
  busy for a moment (for example while the library reloaded), a jingle that had already ended but whose end was not yet
  processed was taken for a paused item and started again, and the log row stayed open until the last replay (so its
  length was too long). An ended item is now always closed and never restarted; only waiting rows can be loaded again.
- **No library reload at every item start:** starting an item updated its play count by reloading the whole library
  and several panels, which on large libraries (hundreds of thousands of items) froze the window for seconds at every
  start. Now only the played item's row is updated.
- **Fewer warnings in the error log:** a row that was only waiting in a player no longer produces a "no longer in the
  player" warning.
- **MySQL/MariaDB sync:** a column that already exists on the server ("Duplicate column") no longer stops the schema
  update.

## 0.45.0
- **Fix: at a fixed time the playing song was not faded out** (GitHub report). When the transition's fade-out was set
  to 0 ("the outgoing item plays to its end", for example in a category's mix template or on the item), that also
  applied when the switch came long before the mix point, so at a fixed-time item the song kept playing to its end
  under the jingle (two players at once; the next fixed item then waited for the song). A fade-out of 0 now only
  applies at the mix point; a switch before it (fixed time, manual start) fades the song out as usual.
- **A fixed item starts up to 20 seconds early instead of cutting a song after a few seconds:** if the next song could
  only play for a few seconds before a fixed item fades it out, it is skipped and the fixed item starts early (logged).
  The same applies when the playlist runs out shortly before a fixed item: instead of up to 20 seconds of silence, it
  starts early. ("Wait" policy: unchanged, nothing is cut there.)
- **Late fixed rows from earlier hours are dropped at the hour change:** a timed or manually fixed row whose time
  passed more than 10 minutes ago in an earlier hour is skipped (like the remaining scheduled items), instead of
  staying at the top of the playlist and playing at a random later time (the "Uur 02 Uur" at 19:00 in the report).
- **Startup screen:** while Éter starts, a small window shows the step in progress (preparing, checking the SQL server,
  opening the database, artist info and streams, loading the library, audio devices, MIDI, playlist and players) with a
  progress bar and how long each finished step took. It closes when the main window appears. The same step times still
  go into the error log.
- **No tempo or key warning after a jingle** (GitHub feedback): the music flow rules (tempo jump, key, energy jump)
  only judge two songs that follow each other directly. With a jingle, news or other non-music item between them the
  transition cannot be heard, so the playlist shows no warning there, and the scheduler does not count it either.
  Runs of the same vocal type and of slow songs still count across a jingle.
- **Leading silence is trimmed for every item** (GitHub feedback): if an item has no cue-in set, playback starts at
  the first sound (by the cue-in threshold, Settings → Mix), for music and jingles alike, at a fixed time or started
  by hand too. It used to happen only between two songs with the automatic mix, and at most a quarter of the item was
  skipped (a track starting with almost 3 minutes of silence played most of it). The detection is now finer (100 ms on
  long tracks). New option *Trim the leading silence of every item* (on by default); a file that is nearly all silence
  is not trimmed.
- **Precise markers in the item editor** (GitHub feedback): markers drag freely to the millisecond (they used to snap
  to 0.1 s), and with Shift held they move a tenth as much. The waveform zooms with the mouse wheel around the pointer
  (Shift + wheel scrolls; −, +, Whole buttons and the − + 0 keys), with a finer time scale. Times are shown and typed
  to the millisecond, and the arrows of the time fields step 10 ms. New *Trim silence* button: cue-in to the first
  sound, and for non-music items the outro to the audible end, so the next item starts right after it.
- **Library changes show in the playlist at once** (GitHub feedback): the playlist rows keep a copy of the item's data,
  which was not refreshed, so a changed title or artist (for example after *Fix details → Letter case*), cue-in, intro
  or category only showed after a reload. Now the rows (and a loaded player: its cue-in and title) follow the library
  right away; the item that is playing keeps its sound and only its label changes.
- **The panel layout is kept** (GitHub feedback): it was only saved on a normal exit, so after a shutdown, a crash or a
  forced stop it went back to an older one. Now it is also saved every 30 seconds when it changed, and when the system
  shuts down. The saved layout is applied once more after the window has its final size, so the panel sizes no longer
  shift when Éter starts maximized.
- **Custom colours** (GitHub feedback): besides the built-in colours, *Custom colour…* opens a colour picker for
  categories, clocks and cartwalls; the chosen colour shows in the list as *Custom (#rrggbb)*.
- **Corrupted audio files are skipped and deactivated** (GitHub report). A file that opens but holds no playable audio
  (it showed as 0:00, and the next song started at once) or that exists but cannot be opened is now marked *bad file*
  in the playlist, skipped, and its library item is deactivated with the reason and time; the status bar and the error
  log say so. A missing file (for example an unreachable network drive) is not deactivated, as that can be temporary.
- **Deactivated items** (new view in the library's drop-down, next to *Played items*): deactivated items leave the
  normal library list and show here with when and why. The scheduler and the gap fill before fixed points never pick
  them (nor items with no length), the remote editor and the browser remote do not list them, but they can still be
  dragged into the playlist by hand. Right-click → *Deactivate* in the library, *Reactivate* in this view. Database
  schema 21 (updated automatically).

## 0.44.1
- **Fix: playback could stop, or a played item come back, during long unattended runs** (GitHub report). When Éter
  was busy for a moment (for example generating the next hours at the top of the hour, right at a fixed-time item)
  and an item ended exactly then, a playlist refresh could empty that player before the end was processed. The end
  was lost: nothing started the next item, the play log kept the item as *playing*, and the playlist row went back to
  *ready*, so it could later play again or seem to play in two players at once. The player is now emptied only after
  its end has been handled.
- **Stall guard in Auto mode:** if nothing plays for 4 seconds although there is something to start, and nobody
  stopped it (Stop all, or Pause/Stop on a player), and Éter is not waiting for a fixed-time item, the next item starts
  and the error log says so. Right after Éter starts in Auto mode, this also starts playback by itself (logged as
  information, not as an error), so the broadcast goes on after the computer restarts. (Dead air detection only watches silence inside a playing item.)
- A playlist row whose player has already moved on is closed (logged as finished) instead of staying *playing* or
  *ready*; the error log notes it.
- Remote control page: a notice under the buttons when *Remote live* is off in the studio, and where to turn it on.

## 0.44.0
- **Remote control from a browser** (new; off by default). Editors and technicians control the playout from a PC
  browser, on the station network or through the VPN: what is playing with a live countdown, the playlist (add from a
  library search, drag to reorder, play next, move to the end, remove, undo), Next, Auto, the cartwall and Stop. No
  audio goes through it.
  - **No web server needed:** Éter serves the control page itself, over plain HTTP (port 8770 by default), only to the
    networks you allow (by default private and VPN ranges). Meant for the station network and the VPN, not the internet.
  - **Signed commands** (Ed25519): every browser gets its own key at pairing; every command is signed, and Éter checks
    the signature, the time (15 s), the sequence number (no replays), the device's rights and a per-minute limit, and
    accepts only a fixed set of commands with strictly checked arguments. Éter signs the state it sends, and the browser
    shows nothing else. Tested from a real browser on a network address: replayed, altered and forged commands, a
    tampered state, foreign `Host` and `Origin` headers, oversized and chunked requests and connections from outside the
    allowed networks are all refused.
  - **Pairing** with a one-time 16-character code (valid for 10 minutes) and a nine-digit check number that both screens
    must show the same.
  - **Rights per device**: view, playlist, live control, stop (stop is off by default); devices can be blocked or deleted.
  - **The studio stays in charge**: live commands work only while *Remote live* is on in the status bar (off after every
    start); a remote Stop plays a signal and gives a 5-second countdown with *Cancel*; *Disable all remote control now*
    is a button, a menu item (*Tools*) and a keyboard shortcut (Ctrl+Shift+F12 by default). Every remote command and
    refusal is logged; the status bar shows the devices and the last remote command.
  - *Settings → Remote control (browser)*; protocol and threat model: `docs/remote-control.md`.
  - New build dependency: **libsodium** (linked statically; `libsodium-dev`, `mingw-w64-ucrt-x86_64-libsodium`,
    `brew install libsodium`; the Windows build script installs it if missing). The page uses noble-ed25519 and
    noble-hashes (MIT), bundled in `resources/remote/eter-crypto.js`.
- **The Settings window has a side menu**: the pages (now 18) are listed on the left, the open page is on the right, and
  the window remembers the last page.
- **Skip a playlist row and keep it in place** (GitHub feedback). A skipped row stays where it was, dimmed like a played
  row, marked *skipped*: it does not play, is never cued and does not count in the start times. *Restore* (right-click)
  or Ctrl+Z brings it back. Once a later row goes on air, the skipped rows before it are closed for good.
  - Keys: **Delete removes the row and Shift+Delete skips it** by default, as before; *Settings → Appearance → Delete key
    in the playlist* swaps the two. Both work on several selected rows and on a whole block.
  - Skipped rows are saved (database schema 20; updated automatically), so they survive a restart; the remote control
    page shows them as skipped.
- **Intro column in the library** (GitHub feedback): the marked intro length; a suggestion not accepted yet shows in grey
  with `~`. Sortable.
- **Letter case in *Fix details*** (GitHub feedback): ALL UPPERCASE, all lowercase, Capitalize Every Word, Sentence case,
  on title and artist, title only or artist only.

## 0.43.0
- **Library maintenance**: a new *Filter* button in the library header with built-in filters and their counts:
  no intro (music), with intro suggestion, not played for 90 days, never played, missing file (checked in the
  background, so a network drive does not freeze the program), no tempo or key, no artist, short (< 1:30) and long
  (> 7 min) music, possible duplicate, imported in the last 7 days. The current search (category + text + filter)
  can be saved under a name and recalled from the same menu. A filter bar shows the active filter with a one-click
  *turn off*.
- **Bulk actions** when two or more library items are selected: a bar with the count and total length, *Category*,
  *Fix details* (remove extra spaces; capitalise all-caps or all-lowercase titles; split "Artist - Title" when the
  artist is empty, also with a leading track number or underscores; swap artist and title — always with a preview
  and confirmation), *Analysis* (estimate tempo/key now, or queue for background analysis again), *Accept intro
  suggestion* and *Delete from library*.
- **Duplicates** (*Filter → Find duplicates…*): items with the same artist + title (ignoring case, accents,
  punctuation, bracketed additions like "(Radio Edit)" and "feat."), optionally only with matching length (±3 s), and
  the same file at another path (same size and length). In each group the item to keep is pre-selected (higher
  bitrate, then more plays) and can be changed with a click; a group can be left out. *Merge* removes the others from
  the library only (files stay on disk) and moves everything that referred to them — playlist rows, saved playlists,
  clock slots, cartwall buttons, timed events, play log, web requests, voice-track references — to the kept item, and
  adds up the play counts. Rows already in the on-air playlist switch to the kept item.
- **Automatic intro detection** (*Settings → Analysis → Intro detection*, **off by default**): the background analysis
  looks for where the vocals come in within the first 90 seconds of music that has no intro marked (where the sound
  changes and the harmonic vocal band in the centre of the mix gets stronger; percussion is separated out first). By
  default the result is only a suggestion: the item editor shows a *Suggestion: 0:17.30* button next to *Intro end*,
  and the library can list and accept suggestions in bulk. Optionally it can set the intro right away. A marked intro
  is never overwritten; songs that start with vocals or have no clear change get no suggestion. Stored in a separate
  column (database schema 19).
- **Command palette (Ctrl+K)**, *Tools → Command palette…*: one field that finds library tracks (Enter: add to the end,
  Alt+Enter: play next, Ctrl+Enter: preview), cartwall buttons on every wall (Enter: play), pages and every menu action
  (with shortcuts and on/off state). Accent-insensitive; `>` first searches actions only, `#` first the cartwall
  only; the last used commands come first.
- **Undo / redo in the playlist** (*Edit → Undo*, Ctrl+Z; *Redo*, Ctrl+Shift+Z or Ctrl+Y; up to 30 steps): adding,
  deleting, dragging, moving and marking as next, inserting a saved playlist. Undo only touches rows that are still
  waiting: what has been played or is on air since stays; deleted rows come back with their block, overlay,
  transition and note.
- **Playlist multi-select**: Ctrl/Shift + click selects several rows; they can be dragged together (order kept),
  deleted with Delete, or via the right-click menu marked as next in order, moved to the end, previewed, or selected in
  the library. Played and on-air rows stay where they are. With two or more rows selected a **selection bar** appears
  under the playlist header: count and total length, *Play next*, *To the end*, *Preview*, *In library*, *Delete* and
  ✕; in a narrow dock *Play next* and *Delete* become icons and the rest go into *More*. Esc clears the selection,
  Ctrl+A selects only the rows still waiting.
- **Keyboard cue editing in the item editor**: 1 / 2 / 3 select cue in, intro end or outro (the current one is shown
  in bold with ▸); ← → move it by 0.1 s, with Shift by 1 s, with Alt by 10 ms; Enter jumps into the time field, which
  now shows and accepts minutes (1:23.45, or plain seconds 83.45); P plays from 3 s before the marker; M moves the
  marker to the playback position (or the selected point). The hint's tooltip lists the keys.
- **Settings export / import** (*Tools → Export settings… / Import settings…*): the settings stored on this computer
  (layouts and panels, audio devices and mixer, MIDI mappings, webhooks, stream/recording/backup, connections, analysis)
  to a JSON file, by group; passwords and tokens only when ticked. Import lets you choose the groups and applies them
  at the next start (so the running program can't overwrite them on exit).
- **Start-up timing in the log**: one line after every start, e.g. *Start-up: 1.3 s*, listing each step that took
  0.3 s or more (preparing the program, checking the SQL server, opening the database, loading the library, audio
  devices, MIDI, playlist …); a warning if the start took 8 s or more.
- **Fixed: a new database could not be opened again.** Databases created by 0.40–0.42.1 got schema number 17
  although they already had the transition columns, so the second start failed with *duplicate column name: trans*.
  New databases now get the right number, and affected ones are repaired automatically.

## 0.42.1
- **macOS version (Apple Silicon)**: Éter now also runs on M1/M2/M3/M4 Macs (macOS 14 or newer), the whole program
  like on Linux and Windows, the remote editor included. The GitHub workflow builds `Eter-<version>-macos-arm64.dmg`
  (`scripts/build_macos.sh`, Homebrew Qt, the same static FFmpeg) and attaches it to the release. The app is not
  signed with an Apple developer certificate (only ad-hoc signed), so the first start needs right-click → Open; the
  disk image's *Read me* explains it. On macOS the log goes to `~/Library/Logs/Eter` (never into the app bundle),
  library analysis runs with background priority, and MIDI control is not available yet. The GitHub build uses the
  official Qt 6.10 (older Qt versions link the AGL framework that the macOS 26 SDK no longer has).
- MIDI parser: the callback parameter is no longer called `emit` (Qt's macro of the same name could silently drop the
  call where Qt headers come first).

## 0.42.0
- **Update checker** (*Settings → General and audio → Updates*): about 30 seconds after start-up, and then once a day,
  Éter asks GitHub for the latest release of laczfy001/eter. When it is newer than the running version, a notice
  appears in the status bar (*↓ New version available: 0.42.0*); clicking it shows the release notes and the files to
  download, with *Download from GitHub* (opens the release page in the browser), *Later* and *Don't remind me about
  this version*. Nothing is downloaded or installed automatically and nothing pops up during the broadcast. Optional:
  pre-releases too; *Check now* button; the setting is per computer. Only the release details are requested; a failed
  check is skipped quietly (one info line in the log).
- **Item editor: clicking the waveform no longer starts playback** (requested by a user): a click now only selects
  the point (shown as the playhead); *Preview* or the *Space* key plays from there, and while the preview runs a click
  jumps there. The *Here* buttons also work with the selected point. The old behaviour is one tick away: *Play on
  click* (remembered).
- **Playlist double-click is selectable** (requested by a user; *Settings → Appearance → Double-click in the
  playlist*): load into a free player (default, as before), mark as next (the row moves right behind the item on air
  and the standby player reloads), edit the item, preview, open the transition with the next item, or nothing.
- **The end-of-item countdown can be switched off or lengthened** (requested by a user; *Settings → Appearance →
  Countdown at the end of the item*): off, or the last 5, 10 (default), 15, 20 or 30 seconds.

## 0.41.2
- **Importing a big folder no longer freezes Éter** (reported by a user: 96 000 files on a network drive took 7 minutes
  to count, and meanwhile Windows showed Éter as *not responding* and the music stopped): looking for the audio files
  and reading their tags now run in the background. The import window opens at once and shows how many files it has
  found and checked so far; the category can be chosen meanwhile, and the import can be cancelled at any time. Only
  writing the items into the database stays on the main thread, in short slices, so playback and the rest of the
  program keep running.

## 0.41.1
- **The other tabs can use the whole window** (requested by a user; *Settings → Appearance → Hide the player panels on
  the other tabs too*): by default the player, the player strip, the on-air control, the clock and the mixer stay in
  place on the Scheduler, Mix editor, Playlist editor, Mixdown, Stream and Timed events tabs, so the broadcast stays in
  view while you edit. With the new option they step aside as well and the page fills the window; everything comes
  back on the On air tab. Panels popped out into their own windows stay open. The option takes effect at once.
- **Panel sizes after switching tabs** (reported by a user): coming back to the On air tab from the Scheduler or another
  tab, the player could grow taller vertically, even when it had been dragged to its smallest and the layout was
  locked. The On air panels now come back with exactly the sizes they had when you left the tab.

## 0.41.0
- **Webhooks** (requested by a user; *Settings → Webhooks*): Éter can call any number of URLs when something happens:
  - **events:** a new item goes on air (optionally only for music, other items or voice tracks), a cartwall button
    starts, the Mic button is switched on or off, playback stops (nothing has played for 3 s);
  - **request:** GET, POST, PUT, PATCH or DELETE, custom headers (e.g. `Authorization: Bearer …`), a JSON, form or
    text body;
  - **placeholders** in the URL, the headers and the body: `%artist%`, `%title%`, `%category%`, `%kind%`, `%duration%`,
    `%duration_s%`, `%next_artist%`, `%next_title%`, `%player%`, `%time%`, `%event%`, `%cart_slot%`, `%cart_title%`,
    `%mic%` – escaped for JSON in a JSON body and URL-encoded in the URL and form bodies;
  - a live preview with sample data, a *Send test* button, the result of the last call next to each webhook and a log
    of the recent calls. The calls run in the background with a timeout (default 5 s), so a slow or unreachable
    server never holds up the broadcast. The webhooks are stored per computer.
- **Mic (ON AIR) button** (simple talkover; *Settings → Mic*): a new button next to *Stop* on the on-air control.
  While it is on, the players are ducked (default −12 dB with a 400 ms fade; 0 dB: signal only – the cartwall and voice
  tracks are not ducked), the clock shows *ON AIR* with the elapsed time, the mic time goes into the play log and the
  *Mic on* / *Mic off* webhooks fire (e.g. a smart ON AIR light). It is switched by the button, a key (default F8;
  toggle or push-to-talk) or MIDI (new *Mic (ON AIR): on / off* action), and switches itself off after 10 minutes if
  left on (adjustable). The microphone audio itself does not go through Éter.
- **WordPress plugin 2.4.0** (by dterweij, pull request #17): every part of the output can be restyled with CSS (40
  examples on the admin page), 10 ready-made styles, a fixed progress bar, new *Top requests* and *Recently played*
  blocks, updated Hungarian and Dutch translations, and a clean uninstall. The routes Éter uses are unchanged.
- **Windows build:** links `libmpg123` too – the newer MSYS2 LAME package needs it, and without it the build stopped
  with *undefined reference to `mpg123_init`* (the GitHub Actions build and `scripts/build_windows.sh` install it).

## 0.40.1
- **Panels can fill a whole side of the window** (reported by a user): a panel dragged to the left or right edge of
  the main window – for example the playlist – now runs from the top to the bottom, next to the player row, instead
  of only under it. Layouts saved with earlier versions get this too.
- **Back to the item on air** (requested by a user): new *⌂ On air* button in the playlist header, and the *Home*
  key in the playlist, scroll back to the item on air (and the list follows playback again).

## 0.40.0
- **Transition style per clock element** (requested by a user; *Scheduler → clock → selected element → Transition*):
  every element of a clock (a jingle, a station ID, a sweeper category, a song) can say how it comes in after the
  previous item and how the next item follows it. The default is *Automatic* everywhere (the automatic mix decides,
  as before).
  - **In:** *Automatic* · *Back to back* (waits for the audible end of the previous item, no overlap) · *Over the
    previous end* (starts so that it ends together with the previous song; the song fades out underneath) · *Fades
    out the previous* (starts at the mix point and fades the previous item out in ½ s – a hard switch, e.g. a
    top-of-the-hour station ID; also used when a fixed-time element interrupts the song).
  - **Out:** *Automatic* · *Back to back* (the next item starts after the audible end) · *Over the next intro* (the
    next song starts underneath and the jingle plays over its intro). Options: *Align to the intro* (the jingle ends
    where the intro ends, or starts together with the song) and *music under it* (dB, default −6). Only for songs
    with a marked intro and if the jingle fits into it; otherwise back to back.
  - The clock table has a new *Transition* column; in the playlist the row shows the transition (*over intro*,
    *fades out*, *over end*, *back to back*), and the estimated start times follow it.
  - A transition saved in the Mix editor still wins over the clock's setting. The existing *Sweeper on the
    transition* stays as it was.
  - The settings travel with the playlist to the SQL server, the remote editor and the backup computer (database
    schema 18).
- **The Scheduler's rules open in a window of their own** (*Rules…* button under the clock's elements): the rules
  no longer squeeze into the bottom of the Scheduler page, where on smaller screens they overlapped the selected
  element's settings. Changes still apply immediately. The selected element's settings scroll when the page is small.

## 0.39.3
- **Notes panel** (requested by a user; *Windows → Notes*): a notepad in the main window for to-dos, announcements,
  phone numbers or the running order. It saves itself as you type (into the database, so it is there after a restart,
  and on every computer when Éter works with an SQL server). *Time stamp* inserts the current date and time.
- **Info is now a panel** (requested by a user): the artist's biography, photo and the track's album and year sit in
  the main window as a dockable panel (*Windows → Info*, Ctrl+I, or the library's *Info* button), by default as a tab
  next to the library. Like every panel it can be moved, docked elsewhere or popped out into a window of its own.
- **Fixed (reported by a user): *Fit to the exact time* ignored the BPM and key rules.** The generated playlist
  followed the Scheduler's flow rules (tempo jump, key, energy jump), but the adjustment before a fixed point (adding
  or removing songs, filling a gap) chose songs by length only, so it could put a song next to ones it did not match.
  - It now checks every new neighbourship it creates: between an added song and the songs before and after it
    (across a fixed jingle too), and between the two songs that become neighbours when one is removed.
  - Order of preference: first a plan where tempo, key and energy all match and the time is acceptable; if there is
    none, one where at least the tempo matches; only then anything that fits the time. The status message says when
    a less fitting song had to be used.
  - Unknown tempo, key or energy matches anything; rules that are switched off do not count.

## 0.39.2
- **Fixed (reported by a user): no connection to an SQL server on another computer** ("TLS/SSL error: Certificate
  verification failure: The certificate is NOT trusted"). The MariaDB client library in the Windows build (Connector/C
  3.4 and later) verifies the server's TLS certificate by default; a server on the local network usually has a
  self-signed certificate (or no TLS), so the connection was refused. On the same computer (localhost) it does not
  check, which is why it did not show up there.
  - *Settings → SQL server* has a new option: **Do not verify the server's certificate (local network, self-signed
    certificate)**. The connection stays encrypted if the server supports it; only the certificate is not checked.
    Recommended on a trusted local network, not over the internet.
  - When the connection fails on the certificate, the error message points to this option.
- **Sweeper only over an intro** (requested by a user; *Scheduler → Rules → Sweeper*: *only over an intro*, the
  default, or *always over the start of the song*, as before). A clock's sweeper is laid
  over the start of the next song only if the song has an intro marked and the sweeper fits into it (½ s tolerance).
  Otherwise the sweeper plays on its own before the song, so it never talks over the vocals. This is decided when the
  hour is generated, and checked again before playback (if an intro was removed or the rule switched on since then).
  Overlays laid by hand are not affected.

## 0.39.1
- **Fixed (reported by a user): timed events at the top of the hour.** A timed event was only put into the playlist
  when it was due. At the same second the clock's fixed first item (for example a station ID at 00:00) wanted to start
  too, and the two re-ordered the players against each other: the order was not always the same, an item could play
  twice, or a jingle could be cut.
  - *As next* and *Start immediately* events now go into the playlist five minutes before their time, with a fixed
    time and a TIMED tag, so they can be seen (and moved or removed) in advance.
  - The event goes in front of the clock's fixed item for the same time: first the event (for example the time
    announcement at 14:00:00), then the station ID, then the rest of the hour. A fixed item does not fade out a fixed
    or timed item that is playing for the same time: they play one after the other.
  - At its time the event starts like the clock's fixed items, by *At a fixed time* (fade out or wait for the item on
    air); *Start immediately* always fades out what is on air, in Assist mode too. *End of playlist* works as before.
  - The same event is never put in twice for the same time.
- The Assist mode hints still named the space bar; they now say the right Ctrl key.

## 0.39.0
- **Next is now the right Ctrl key** (it was Space). The left Ctrl and the Ctrl shortcuts (Ctrl+L, Ctrl+Q…) work as
  before; Space no longer starts a player, so it cannot start one by accident. The right Ctrl works in the main window
  and in panels popped out of it, not in dialogs. The *Next* button, the *Playback* menu and the MIDI action list show
  the new key.
- **External playlists** (*Settings → External playlists*): Éter reads the M3U playlists that another scheduling
  program writes into a watched folder, for example StationPlaylist Creator.
  - One file per hour (`nov.30-14.M3U`) or one file for a whole day (`nov.29-00.M3U`). The *file name pattern*
    (`{mon}.{day}-{hour}.M3U` by default; also `{month}` and `{year}`) tells which day and hour a file is for. A file
    for hour 00 that is much longer than an hour is a whole-day file and is split into hours by the lengths.
  - Plain M3U (one path per line) and `#EXTM3U`. Creator's “Studio” format gives the length, artist, title, category
    and type of every item. Encoding: UTF-8, otherwise the Windows code page (or Windows-1250/1252 by choice).
  - Every hour starts at a fixed time (hh:00:00); an overrun is cut by the next hour's fixed start under the *At a
    fixed time* rule. The first item of an hour carries a label in the playlist: `EXTERNAL · nov.30-14.M3U · 19 items ·
    1:02:53 · overruns by 2:53`.
  - Items are found in the library by their path; what is not there is imported and analysed, into the Éter category
    matched to the playlist's category (a new category of the same name by default). *Paths* maps the start of a path
    when the scheduler runs on another computer.
  - Week grid: the new *External playlist* entry in *Assign clock*. Those hours (and hours without a clock) come from
    the files. If an hour has no file, Éter generates it from the *fallback clock* (or leaves it empty); when the file
    arrives later, before the hour starts, it replaces the fallback. A changed file is read again until its hour starts;
    items added by hand stay.
  - Files are read as the Scheduler's *Ahead* setting says; *Read now* and *Read one file…* do it at once and show a
    report (items from the library, new items, missing files). The status bar shows the state (“External playlist:
    15:00 loaded”, or in orange “17:00 missing → fallback”); the error log records every file read and every missing
    file.

## 0.38.1
- **Fixed (reported by a user): the playlist could run out although *Generate ahead* was set.** Automatic generation
  only looked at the clock: it made the playlists of the next hours by the time of day. When playback ran ahead of the
  clock (Assist mode, shortened transitions, skipped items) or hours were emptied, the list ran out and stopped.
  - *Ahead* now also counts the length of the list: when the items still to play last less than the set hours, the
    hours after the last one in the list are generated too (hours without a clock and hours already made are skipped).
  - An hour that was generated and then emptied (for example with *Clear list*) is generated again, if it is still to
    come. The current hour stays as it was left.
  - Once an hour the error log records what automatic generation did ("ahead 2 hours: 1 new hour (20 items), 1
    already made, 0 without a clock"), so a stopped list can be traced.
- **Fixed (reported by a user): a crash while analysing some audio files.** When a decoded block of audio claimed more
  channels than it carried data for (a damaged or unusual file, for example one put together from parts with different
  channel layouts), the sample rate converter read from an empty channel and Éter crashed (during the BPM analysis in
  the library). Such a block is now skipped; the rest of the file plays and is analysed normally.

## 0.38.0
- **Dockable panels.** Every part of the On air page is now a panel of its own: Player, Player A, B, C strip,
  On-air control, Clock, Mixer, Playlist, Library, Cartwall and Song requests.
  - Drag a panel by its title bar to dock it beside, above or below another one, or onto another panel to make tabs;
    the splitters between panels resize them.
  - Each panel's title bar has buttons to pop it out into a window of its own (also onto a second monitor), to show it
    at full size (again: back to the layout) and to close it. Double-clicking the title also pops it out or docks it.
  - New *Windows* menu: every panel can be switched on and off; the layout can be saved by name, loaded, deleted,
    reset to the default (the usual main window) and locked (Ctrl+Shift+L) so nothing moves by accident during a show.
    The same menu is behind the *Layout* button at the right of the menu bar, and opens with a right click on any
    panel title or on the tab row.
  - Panels have square corners.
  - Free panels can be switched off (Windows menu, or Settings → Appearance): then every panel is fixed in the original
    layout, without title bars. Your own layout is kept and comes back when you switch free panels on again.
  - The layout, including popped-out windows and closed panels, is kept between runs.
  - On the other tabs (Scheduler, Playlist editor, Mixdown, Stream…) the player, on-air control, clock and mixer panels
    stay, as before; the On air panels (playlist, library, cartwall, requests) step aside, popped-out ones stay open.
  - The song requests are a panel now (it was a separate dialog); its title shows how many requests wait for approval.
  - The mixer is a panel of its own, separate from the clock; the strip of the player on air is highlighted in green.

## 0.37.1
- **An audio file that crashes Éter is skipped from then on.** If Éter crashes while decoding a file (a damaged or
  unusual file that the decoder cannot handle), the crash handler records the file; at the next start it goes on a
  list of skipped files, is not played or analysed any more, and the error log and the status bar name it. So one bad
  file no longer crashes Éter again and again right after every start. If the file changes (replaced or repaired), it
  is tried again; *Help → Skipped files…* shows the list and can clear it.
- **The player A, B, C strip can be switched off** (*Settings → Appearance → Layout*, or *Tools → Player A, B, C
  strip*): the strip under the main player with the state of the three players and the voice track can be hidden; the
  main player then gets the space. The choice is remembered.
- **Audio processing for the stream encoders** (*Stream* tab → *Audio processing*), separately for each encoder,
  before encoding:
  - **AGC**: slowly brings the stream to the target loudness (default −16 LUFS, measured as ITU-R BS.1770 short-term
    loudness after the compressor), within a maximum gain and cut; it freezes during silence so noise is not raised.
  - **Compressor**: stereo-linked, soft knee; threshold, ratio, attack, release and make-up gain.
  - **True-peak limiter**: 5 ms look-ahead, 4× oversampled peak detection (BS.1770 filter), ceiling −1 dBTP by default,
    so the encoder's own overshoot does not clip at the listeners.
  - Presets: *Off*, *Light* (AGC + limiter, the default; for mastered music), *Medium* (+ 2.5:1 compressor),
    *Strong* (faster AGC, 4:1 compressor; for talk and live microphones) and *Custom*.
  - Meters: short-term loudness against the target, AGC gain, compressor and limiter gain reduction, true peak against
    the ceiling. If the limiter keeps working hard (more than 6 dB for 10 seconds), the encoder log and the error log say
    that the input is too loud.
  - **Listen**: the processed stream audio on the preview output (headphones), even while the encoder is stopped – so the
    settings can be tried before going live. Refused with an explanation when the preview output is the on-air sound card.
  - Settings from 0.37.0 are carried over: the peak limiter switched on becomes *Light*, switched off becomes *Off*.
- **Mini mix editor in the playlist: the playhead follows the preview.** While *▶ Transition* plays, a red playhead
  with the current time moves along the timeline in real time (every 30 ms), across the outgoing and the incoming item;
  if it would leave the picture, the view scrolls with it. When the preview stops, the line disappears (outside the
  preview the thin white line still marks where the item on air is).

## 0.37.0
- **Stream encoders** (new *Stream* tab next to Mixdown; *Tools → Stream encoder…*, Ctrl+Shift+S): Éter sends the
  broadcast to Icecast 2 and Shoutcast v1 / v2 servers by itself, no separate encoder program needed.
  - Formats: MP3 (LAME, 32–320 kbit/s, constant or average bitrate) and Ogg Vorbis (48–320 kbit/s nominal, Icecast
    only); sample rate 22.05 / 32 / 44.1 / 48 kHz, stereo or mono, per encoder.
  - Several encoders at once, each started and stopped on its own (also *Start all* / *Stop all*, and *Start when Éter
    starts*). Each card shows the state, the listeners, the time on air and the data sent.
  - Source: the main output (what the listeners hear) or any sound card input – for example the output of a mixing
    desk with the microphones on it. Level to the stream, level meter and a peak limiter before encoding.
  - The title on air goes to the server (MP3: through the server's admin interface; Ogg: as a new header in the
    stream), from the Now playing template and rules or from the encoder's own template. Station name, description,
    genre, website and the public listing flag are sent to the server.
  - Dropped connections are retried after a set time; a wrong password (401) or a mountpoint in use (403) stops with a
    clear message instead of retrying. *Test connection* checks the login without sending audio. Old Icecast servers
    are reached in SOURCE mode automatically. Every event is in the encoder's log, errors also in the error log.
  - Outgoing bandwidth: the bitrates of the running encoders add up, with the data per hour; given an upload limit,
    a bar shows how much of it is used and warns when the encoders together would exceed it.
  - A STREAM badge in the tab row (green: all on air, orange: reconnecting, red: error) is visible on every tab and
    leads to the Stream tab.
  - Builds now need libvorbis (Ubuntu: `libvorbis-dev`; MSYS2: `mingw-w64-ucrt-x86_64-libvorbis`, installed by
    `build_windows.sh` when missing). Licence: BSD-3-Clause, see THIRD-PARTY-NOTICES.md.

## 0.36.1
- **Project website** on GitHub Pages ([laczfy001.github.io/eter](https://laczfy001.github.io/eter/)): an English
  summary of the features with screenshots, the changes of the latest version, and download buttons that always
  point at the files of the latest release. Built from `site/` by a GitHub workflow after every push.
- **Windows build after an MSYS2 update**: the static FFmpeg built with an older GCC / binutils no longer linked
  ("access beyond end of merged section"). `build_windows.sh` now records which compiler built FFmpeg and rebuilds it
  automatically when the compiler changes (also on the first build).
- **Several Éter installations on one website** (WordPress plugin 1.2.3): if two computers sync with the same site
  (for example a test machine left connected), the song requests were shared out between them at random and the
  "Now playing" of the idle one overwrote the one on air. Now every Éter sends its computer name and a fixed id, and
  only one of them – the one on air – updates the site and receives the requests. The other one shows
  "connected, but another Éter (name) updates the website" and logs a warning; the one on air shows that another
  Éter is also connected, and the plugin's settings page names both. If the on-air computer stops syncing, the next
  one takes over within the offline time. Older Éter versions count as one unnamed computer.
- **Error log in the program folder:** every error and warning goes into a daily text file, `logs/eter-YYYY-MM-DD.txt`
  next to `eter.exe` (Linux AppImage: `eter-logs/` next to the AppImage; if the folder is not writable, the user's
  data folder). *Help → Error log folder…* opens it. Logs older than 30 days are deleted.
  - *Unexpected exit:* the running program leaves a sign of life every 30 seconds; if the next start finds one from a
    process that no longer runs (crash, killed, power cut), it logs when that run started and when it was last alive.
  - *Crash:* the call stack goes into the same daily log (it used to go to `crash.log` in the data folder).
  - *Interface:* a C++ exception in event handling is logged and no longer closes the program; every warning and error
    dialog is logged with its text; Qt warnings (drawing, layouts, network, SSL, SQL driver) are logged too.
  - *Database* (SQL errors with the query), *audio* (output cannot be opened, missing output, audio system), *playback*
    (file cannot be loaded, dead air, overlay, voice track, timed events, exact time), *stream* (dropped connection,
    reconnect, given up, unsupported stream), *website* (errors and recovery), *SQL server* (connection lost,
    writer lock lost, recovered), *online data* (MusicBrainz, Wikipedia, TheAudioDB), *MIDI*, *remote connection*
    (editor, backup playout; takeover and handback), *logger recording*.
  - Each line has the time to the millisecond, the level (INFO / WARNING / ERROR) and the area; the same message is
    written at most once a minute, with the number of repeats. The log follows the interface language.
- **Website connection no longer "drops" every minute:** when the web host closes a kept-alive connection just as Éter
  sends the next sync, Éter now repeats the request at once on a new connection instead of reporting an error
  ("Connection closed") and waiting. The harmless Qt message "QIODevice::read (QSslSocket): device not open" is
  no longer logged.
- **Error log:** the "Exact time … no better solution" warning, whose figure changes every minute, is logged at most
  once every 15 minutes per fixed point.
- **Crash report: what the thread was doing.** When a decoding thread crashes, the report names the audio file it was
  working on ("ez a szál éppen: hangfájl dekódolása: …"), so a damaged file can be found and removed.
- **Crash report on Windows:** `crash.log` now also records the exception code, the module and offset where it
  happened (and for an access violation the address read or written), the thread, and the text of an uncaught C++
  exception.

## 0.36.0
- **Fixed-time items: the playlist bar says whether Éter adjusts by itself.** Automatic adjustment (filling a gap,
  shortening, swapping) is off unless switched on in *Scheduler → Adjust fixed points*, and it works only in Auto mode,
  from 30 minutes before the fixed point. The bar now shows "not adjusted automatically", "adjusts automatically from
  18:30", or that an overrun is not fixed by the current setting (with a tooltip on where to change it). The *Adjust…*
  window has a tick box to switch automatic adjustment on in one step.
- **Windows build script:** when pacman cannot install the MariaDB client (for example without an internet
  connection), the script no longer stops; Éter is built without the external SQL server and a warning says how to
  add it later.
- **MIDI control** (*Settings → MIDI*): the buttons and faders of a MIDI-capable mixer (such as the RØDECaster Pro) or
  controller can run Éter.
  - *Device:* every device the system knows as a MIDI input (Windows: through the system's MIDI service; Linux: the
    ALSA MIDI devices). If the device is switched off or unplugged, Éter reconnects by itself within a few seconds.
    A monitor line shows the last message received.
  - *Learn mode:* click *Learn* next to an action, then press the button or move the fader on the device. A control
    that already belonged to another action of the same kind moves over (and the page says from where).
  - *Buttons* (note, program change, or a CC that jumps above 64): *Next*, *Stop* (all players), start/stop and fade
    out for each player, cartwall buttons 1–16 and *stop all carts*.
  - *Faders* (CC or pitch bend): volume of players A, B, C, the voice track, the cartwall and the output on the
    on-screen mixer (the top of the fader is 0 dB); *fader start* for each player: pushed up above the threshold
    (5 % by default) the player starts, pulled back down it stops. The first message after start-up never starts
    anything (the fader may already have been up). One fader can be both volume and fader start.
  - Device, assignments and threshold are stored per computer.
- **Preview of the automatic mix** (*Settings → Automatic mix → Preview*): a diagram of how two items are mixed
  with the values currently on the page, updated with every change, even before *Apply* (and for the template being
  edited). It uses the same planner as the broadcast. Example transitions: fade-out or sudden ending, soft intro or
  strong start, different tempo, music → jingle, jingle → music, hidden track. It shows both items' waveforms, the
  outgoing volume curve, the mix point, where the outgoing item ends, the overlap and the skipped silence at the start,
  with a one-line summary (e.g. "Smart mix: fade-out ending (5.4 s), soft intro (5.0 s). Overlap: 5.0 s · fade-out:
  1.0 s"). With smart mix switched off it shows the simple mode.
- **Fix: with the interface size set to 80 % or 90 %, the main window was drawn broken** (buttons and labels shifted
  and cut off). Qt does not draw correctly with a scale factor below 1, so the smallest size is now 100 %; an earlier
  80 % or 90 % setting counts as 100 %.
- **Info window** (library header *Info* button, *Tools → Info window*, Ctrl+I): a separate, non-modal window with
  everything Éter knows about an item, so the main window keeps its layout.
  - *Track:* title, artist, album and year (marked *MUSICBRAINZ* or *THEAUDIODB* when filled in from there), length,
    category, vocal.
  - *Artist:* photo, name, type and genres, origin, formed or born, disbanded or died, members, label, mood, website.
  - *Biography:* the Wikipedia summary with a *Read more on Wikipedia* link; the footer names the sources (Wikipedia
    under CC BY-SA) and when the data was fetched.
  - *Selected* shows the item selected in the library; *On air* follows the item playing (or the one on standby).
  - Missing data for the shown item is fetched straight away, in every fetch mode (opening the window is the
    request); *Refresh data* fetches it again. While fetching, when nothing is found, and when the sources are switched
    off, the window says so (with a button to *Settings → Artist info*); data already stored is still shown.
  - The window can be moved to another screen and resized; its position, size, *Always on top* and the
    selected/on-air choice are remembered, and it reopens at start-up if it was open.
- **Colour schemes and a theme editor** (*Settings → Appearance → Colour scheme*):
  - Built-in schemes: *Éter (dark)* (the previous look), *Graphite*, *Midnight blue*, *High contrast* and *Light*.
  - The base colours can be edited one by one: background, panels, buttons, borders, text, secondary text, accent,
    information (standby, focus, links), OK, error, and players A, B and C. Changes show across the whole program at
    once, including open windows; no restart is needed.
  - The in-between shades (selection, row backgrounds, fainter borders, status bars) are worked out from the base
    colours, so a light scheme stays readable without a separate set of colours. With *Éter (dark)* nothing changes
    from 0.35.
  - Own schemes: *Save as…* stores the current colours under a name; *Save*, *Rename…* and *Delete* manage them, and
    *Revert* returns to the saved colours of the selected scheme. A note shows when the colours differ from the saved
    scheme, and switching to another scheme asks before discarding unsaved colours.
  - *Export…* writes the scheme to a JSON file (`"format": "eter-color-scheme"`); *Import…* reads one or more such
    files and adds them under their own names (an identical scheme is not added twice).
  - A warning appears when the text is hard to read on the chosen background (contrast below 4.5:1, or below 3:1 for
    secondary text).
  - Schemes are stored per computer, like the interface size. The accent and player colours set in earlier versions
    are kept.

## 0.35.0
- **WordPress plugin 1.2.2:** works on sites where a security plugin or setting allows the REST API only to logged-in
  users ("Sorry, you must be logged in to make a request", HTTP 401). The plugin makes an exception only for its own
  routes (`eter/v1/…`), both for blocks in `rest_authentication_errors` and in `rest_pre_dispatch`, with
  `?rest_route=` and `/wp-json/` addresses alike. Every other route stays blocked. The sync and catalogue calls
  remain signed with the shared key; the other routes were meant to be public (the blocks read them). Éter's status
  line now says when a refusal comes from such a security setting rather than from the plugin.
- **Mix templates** (*Settings → Automatic mix → Template*): the automatic mix settings can be saved as named
  templates (e.g. Dance, Ballad), and each library category can be given one (*Library → Categories… → Mix
  template*). The transition after an item of that category follows its template; the cue-in threshold of the
  incoming item follows the incoming item's template. Categories without a template use the default settings.
  - The template selector chooses what the page edits; *Apply* saves into it. *Save as new template…*, *Rename…* and
    *Delete* manage them, and the page lists which categories use the selected template.
  - The dead-air guard stays common to all items.
  - The Mix editor shows the template used for the selected transition; the remote editor gets the templates too.
- **MusicBrainz as a source for artist info** (free, no key; *Settings → Artist info*, can be switched on and off on
  its own):
  - Artist: country and city, year formed or born, type (group or person), genres, official website.
  - Tracks: the album and year are filled in where they are empty. The year is the first release; the album is the
    earliest official studio album the track is on (else the single or EP), matched by title, artist and length.
  - *Biography and photo from Wikipedia* (optional): through the artist's MusicBrainz link, the Wikipedia summary in
    the program's language (or English) and its picture.
  - At most one request a second, as MusicBrainz asks. Nothing is overwritten, and one source never replaces what
    another has already filled in. The *Biography* window names the sources.
- **Fix: artist info did not appear in the player** when it arrived after the item was loaded (for example with
  *When an item is loaded into a player*). The players were created before the info service and never heard about
  the update.
- **TheAudioDB:** the free key (123) currently returns the same sample artist for any search. Éter now discards these
  answers in every lookup (also the lookup by MusicBrainz ID, which is now used only with your own key) and says so in
  the settings. TheAudioDB is now off by default; earlier "not found" entries are cleared so the new sources can try
  again.

## 0.34.0
- **Artist info from TheAudioDB** (new *Settings → Artist info* page; off by default, and when off Éter sends no
  requests):
  - The player shows the artist's photo, country, year formed or born, genre, style and mood next to the title.
  - The *Biography* button opens the biography (in the program's language when TheAudioDB has it, otherwise in
    English) with the artist's details.
  - API key: the free key (123) is the default. It gives artist info, at most 30 requests a minute; Éter keeps to
    this and pauses for a minute if the service says it is too busy. With your own (Premium) key, the album and year
    of tracks are filled in too, where they are empty.
  - Lookup mode: *automatically in the background* (the whole library, new artists as they arrive), *when an item
    is loaded into a player*, or *only by hand* (library: right-click → *Fetch artist info*).
  - Nothing is overwritten. The vocal (male, female, group) is filled in only where it is still unknown, and album
    and year only where they are empty. With several artists ("A feat. B") the first one is looked up.
  - The data is kept in the database (synced to the SQL server too); photos are cached on the computer. *Delete
    downloaded info* clears both.
- Database schema 17.

## 0.33.0
- **External SQL server (MySQL / MariaDB)**: new *Settings → SQL server* page with server address, port, user,
  password, database name and *Test connection*.
  - The server is the main store, with a local copy kept as a reserve. Every change to the library, scheduler,
    playlists, mixes, cartwalls, timed events, settings and play log is uploaded within a few seconds.
  - If the server or the network goes down, the broadcast is not affected. Changes wait locally and are uploaded when
    the connection returns.
  - *Upload to the server (migrate)* copies the existing SQLite database to the server. *Download from the server*
    replaces the local database with the server's copy (backup first, then restart). *Disconnect* returns to
    local-only use.
  - One computer writes to the server at a time. On start-up Éter downloads newer data left by another computer, and
    asks before taking over from a computer that is still running (that one then stops writing and says so). If both
    sides have changes, it asks which to keep.
  - The status bar shows the connection state. Tables on the server get the `eter_` prefix.
  - Audio files are not uploaded (the library keeps their paths: use the same paths, e.g. a network share, on every
    computer).
  - Needs Qt's MySQL driver: bundled in the AppImage (with the MySQL client library) and the Windows zip (with
    MariaDB Connector/C).
- **Appearance** (new *Settings → Appearance* page, stored per computer):
  - **Accent colour**: the selected tab, main buttons, on-air marks and check boxes. Pick one of nine presets or any
    colour. Text on it switches between dark and white to stay readable.
  - **Player colours**: players A, B and C each get their own colour (letter badges, player tiles, mini mixer,
    waveform, playlist marks). *Default colours* restores the originals.
  - **Interface size** from 80 % to 200 %. Takes effect the next time Éter starts.
- **Week grid presets** (Scheduler): any number of named week grids (*New*, *Copy*, *Rename*, *Delete*).
  - Manual switch: *Make this the active one*.
  - Automatic switch: *Periods…* sets date ranges during which another grid applies, optionally *every year* (also
    across the year end, e.g. Dec 20 – Jan 6). When periods overlap, the lower one in the list wins.
  - Generation uses the grid valid on each day, so a period that starts tomorrow is already used when tomorrow's hours
    are generated. The grid selector shows which grid is active and which applies today.
- **Generate dialog** (suggestion from a user): *Generate playlists* now asks which days (date range, weekdays) and
  which hours (from–to, also across midnight such as 22–02) to generate, with *Today*, *Tomorrow*, *Rest of this
  week* and *Next week* shortcuts. It shows how many hours that is, how many are already generated and how many have
  no clock in the week grid. *Regenerate hours already generated* can be switched off to fill only empty hours. Past
  hours are skipped; items added by hand and the item playing stay.
- **Note rows in clocks**: new row type *Note (label only)*. Its text appears in the playlist above the next item, as
  a label: it does not play and takes no time.
- **Sweeper per clock row**: every clock row can have *Sweeper on the transition*. An item from the chosen category is
  laid over the transition into that row: it starts at the mix point, takes no time, and lowers the music under it by
  the chosen amount (default −6 dB).
- **Artist separation with several artists**: “A and B”, “A feat. B”, “A ft. B”, “A vs. B”, “A / B” and “A; B” count
  as separate artists for *Artist repeat*. So “Alpha and Beta” is kept apart from both Alpha and Beta. “&” keeps a
  name together (Simon & Garfunkel, Earth, Wind & Fire), and so does a slash without spaces (AC/DC). The separators can
  be edited under *Scheduler → Rules → Artist separators*. The *On time* suggestions follow the same rule.
- Database schema 16 (updated automatically on first start; older versions of Éter cannot open it afterwards).

## 0.32.0
- **Hide tabs.** New *Settings → Tabs* page: untick a tab (Live, Scheduler, Mix editor, Playlist editor, Mixdown,
  Timed events, Settings) and it disappears from the main window. Hidden tabs keep working in the background (timed
  events still run); with the Settings tab hidden, settings open from *Tools → Settings* (Ctrl+,). Stored per computer.
- **Cartwall in place of the library.** The view selector at the top of the library now has three choices: *Library*,
  *Play log* and *Cartwall*. The cartwall takes the library's place on the right, with the same selector to switch
  back. The cartwall button was removed from the playlist panel, so the playlist has its full width again. The last
  view is remembered.
- **Resizable columns everywhere.** Every column of the library, the play log, the scheduler clocks and items, the Mix
  editor, the Playlist editor, the timed events, song requests and the other lists can be dragged to a new width.
  Widths are remembered per list (per computer). Title and artist columns still fill the free space, and never get
  narrower than about 110 px: the list scrolls sideways instead.
- **Cue-in threshold in simple mix mode** (*Settings → Automatic mix → Simple mode*): the incoming track starts where
  its signal first rises above this level (default −45 dB, as before; −80 … −10 dB). A cue-in point saved for the item
  overrides it.
- **Scheduler:** the rows of a clock can be reordered by dragging (the ↑ / ↓ buttons still work).

## 0.31.1
- Website connection (bug report from Windows: “the key does not match … or this computer’s clock is wrong”, even
  with the right key):
  - Éter now shows the website's own reason for a refusal. The site states whether the key is wrong, the clocks
    differ (with both times) or the signature did not arrive. Before, every refusal showed the same general message.
  - The signature time follows the website's clock (from the Date header of its replies). A computer whose clock or
    time zone is set wrongly, even by hours, no longer causes a refusal. If the difference is a minute or more, the
    status line says so.
  - The signature is sent in the address as well as in the headers, for hosts, proxies and firewalls that remove
    custom headers.
  - Redirects (http → https, without www → with www) are followed with the request intact; the status line shows
    the new address to enter.
- WordPress plugin 1.2.1 and Éter Web 1.0.1 accept the signature from the address too, and give an exact reason
  when they refuse. Both need Éter 0.31.1 for the clock correction; Éter 0.31.1 also works with the older versions.

## 0.31.0
- **Live streams on air.** An external audio stream can be a playlist item. Supported: Icecast and Shoutcast
  streams (MP3, AAC or Ogg) over http or https; `.pls` and `.m3u` playlist files are resolved. Add one with
  *Library → Import → Live stream…*: title, address, category and planned length, with a *Test the connection*
  button that reports the format, the station name and the current title.
  - In the playlist the stream plays for its planned length. It then fades out over 2 seconds while the next item
    starts.
  - It connects when it is cued. When it goes on air it starts close to live: the audio collected while it waited
    is dropped.
  - The player shows *● LIVE STREAM* with the stream's current title (ICY metadata) and the connection state, and
    the playlist row is marked LIVE STREAM.
  - If the stream drops, Éter reconnects. If no data arrives for 15 seconds (*Settings → General and audio*), the
    next item starts. The dead-air guard leaves streams to this setting.
  - A stream cannot go into a mixdown; the Mix editor has no waveform for it.
- **Automatic mix for every item.** In automatic mix mode the program now also handles the transitions of jingles,
  ads, news and voice tracks. Before, these used the settings saved in the Mix editor, and if there were none, the
  silence at the start of the next item stayed in. Now:
  - the silence is cut at the end of the outgoing item and at the start of the next one;
  - the items follow each other back to back, with no crossfade (an optional gap can be set);
  - from a song into a jingle, news or ad, the song's end follows the smart mix (a fading ending lets the next item
    start during the fade).
  Transitions saved in the Mix editor and an item's own mix point still apply by default; this can be turned off, so
  that the program mixes every transition (a saved voice track is always kept).
- **Hidden tracks.** When at least 4 seconds of silence in the second half of a track is followed by more sound, the
  track ends at the silence.
- **Dead-air guard.** In automatic mode, if the item on air stays silent (below −50 dBFS) for 3 seconds in its second
  half, the next item starts. The level is checked before the mini mixer's faders, so a lowered or muted fader does
  not trigger it.
- All of these can be turned on or off, and their values set, in *Settings → Automatic mix*. The Mix editor shows the
  plan for these transitions too.
- The Settings pages scroll when they do not fit on the screen.
- Mini mixer: a channel's label lights up in green while there is signal on it (above −50 dB).
- **Most played.** Éter sends the website the most played songs of the last 24 hours, 7 days and 30 days (music
  only, refreshed when a track changes). WordPress plugin 1.2.0 has a new *Most played* block (period, number of
  songs, number of plays) and the shortcode `[eter_most_played period="week" count="10"]`.
- **Éter Web**, a universal module (`eter-web.zip`) that does what the WordPress plugin does, on any website. It is
  one folder for any PHP 7.4+ web host, with no database. The widgets go into any page with one script line and a
  `<div data-eter="now|next|top|request">` for each, also on another address or on a site without PHP; for site
  builders that only allow an iframe there are ready iframe pages. Its admin page (admin.php, password in
  config.php) shows the address and the key for Éter, the embed codes ready to copy, the language (English,
  Nederlands, Magyar) and the recent requests. Éter talks to it exactly as to the plugin, so in Éter only the
  address and the key are entered.
- Library panel: the title is now a drop-down that switches between the **Library** and the **Play log** (the items
  that went on air, the most recent at the top, with start time and length; searchable; double-click adds the item to
  the playlist).
- Library: songs that went on air today have a red background (the tooltip shows when); it clears at midnight.
- Cartwall: while a button plays, a hand sweeps round it clockwise from 12 o'clock, showing how far it has got; the
  swept part turns from a dark to a light shade of the button's colour (it replaces the progress bar at the bottom).

## 0.30.1
- WordPress plugin *Éter Radio* 1.1.0:
  - the language can be chosen in WordPress under Settings → Éter Radio → Language: English (the default), Dutch,
    Hungarian, or the site's language;
  - new Dutch translation.
- Before, the plugin always followed the site's language; now it is English unless another language is chosen.

## 0.30.0
- **Website (WordPress).** A new plugin, *Éter Radio* (`eter-radio.zip`), adds three blocks to a WordPress site:
  *Now playing* (with a progress bar), *Up next* (with start times) and *Song request*. Shortcodes for classic themes
  and page builders: `[eter_now_playing]`, `[eter_up_next count="5"]`, `[eter_request]`. The blocks follow the
  theme's fonts and colours and refresh themselves; the plugin is in English and Hungarian.
- Éter sends the site what is on air and what comes next every 5 seconds (and at once when a track changes), and
  collects the requests on the same call. Éter always opens the connection, signed with the plugin's key
  (HMAC-SHA256), so the studio computer does not have to be reachable from the internet. If Éter stops updating, the
  site shows the station as offline and closes requests.
- **Song requests.** Visitors search the requestable tracks by artist or title and request one. The track goes into
  the playlist right after the item on air; further requests go below the last request. Without requests the
  playlist runs as scheduled. Request rows are marked REQUEST in the playlist and on the site, and the visitor sees
  what happens to the request (in the playlist, played, rejected…).
- New settings tab, **Settings → Website**:
  - the site address, the key, how many upcoming tracks to show, music only or all items;
  - requests on or off; automatically into the playlist or after approval in the studio (the new *Requests* button
    in the top bar lists the requests, with Approve / Reject);
  - requestable: all music or selected categories;
  - when: always, or in the hours of selected clocks.
- A request older than 30 minutes when Éter collects it (for example because Éter was not running) is not played.
- The Linux AppImage now includes Qt's OpenSSL plugin (it uses the system's OpenSSL), for HTTPS to the website.
- Database schema 15 (song requests), upgraded automatically.

## 0.29.4
- The category used to fill before a fixed point can now be set **for each clock** (Scheduler → Clock → *Fill before
  fixed points from*). Before, *Fill from* in Rules was one setting for all clocks, so choosing "12 Inch" for a 12 Inch
  hour also filled the Pop hours with 12 Inch tracks. A clock can use the general setting (default), the category
  of the music before the fixed point, the clock's own *Fill to the next fixed point* category, or any category. The
  clock that counts is the one of the hour in which the music before the fixed point plays (for the 13:00 news, the
  12 o'clock clock).
- The general *Fill from* setting has a new choice too: *the fill category of the hour's clock*.

## 0.29.3
- Scheduler: the **Rules** section can be collapsed and is collapsed by default; click its header to open it. This
  leaves more room for the clock and the selected element.

## 0.29.2
- Mixdown: a voice track can be **selected and deleted on its own** (click it on the timeline, then *Delete* or the
  Delete key); before, deleting removed the item under it too. The selected voice track has an orange frame.
- Mixdown: a new voice track (recorded, from a file or from the library) goes **where the selection is**: to the point
  where you clicked a clip on the timeline (the playhead moves there), or to the start of the item selected in the
  list. With a voice track selected, the new one replaces it in the same place.
- Mixdown: clicking a clip on the timeline now selects that clip (before, the one before it), so *Delete* removes the
  clip you clicked.

## 0.29.1
- Mixdown: **volume curve** for every clip (*Volume curve* button): click a clip for a new point, drag points (up and
  down: level from 0 to −40 dB, sideways: time), right-click or double-click deletes. It starts from the item's own
  curve but belongs to the mixdown only (saved in the mixdown project, the item is not changed). In a test, a −20 dB
  section drawn on a clip measured 20.1 dB quieter in the rendered file.
- Mixdown: items can be **dragged straight onto the timeline**, to the lane and the moment where they are dropped
  (an orange marker shows where). The items after it keep their times when the dropped one fits before them, so a
  jingle can be layered over the music on the other lane. Clips can also be moved to the other lane by dragging them
  up or down. Items dropped on the voice-track lane become the voice track of the nearest transition.
- A transition's mix point may now be later than the end of the item (the next one starts after a pause, while
  something else can play on the other lane).
- The volume curve between two points now changes evenly in dB in the mixdown too, as in playback.

## 0.29.0
- New **Mixdown** page (tab after the Playlist editor): put a sequence of items together, add voice tracks over the
  transitions, and render it into one audio file, sample-accurately.
  - Drag items in from the page's own library list or from the main window's library; reorder with drag or ↑ ↓.
  - The transitions are the mixdown's own, completely independent of the Mix editor and the playlist: when items
    are added they are set by the smart mix (fade-out and sudden endings, soft and strong intros, tempo and key),
    then they can be changed freely – drag a clip on the timeline (mix point), its edges (start and end point), or
    use the fields under it (mix point, fade-out, end, next start, voice-track start, music under the voice track).
    *Back to automatic* restores the calculated values.
  - Voice tracks: record (the silence at both ends is trimmed), from a file, or from the library's voice-track
    category; the music is ducked under them with 0.3 s ramps.
  - Preview from the red line (90 s) or listen to the selected transition on the preview output.
  - Save and reopen mixdown projects.
  - *Create mixdown…*: MP3 (128–320 kbps) or WAV (16/24 bit), 48 or 44.1 kHz, optional peak limit at −1 dBFS
    (two passes: only turns the whole mix down if needed), and adding it to the library's "Mixdown" category
    (created if missing). Rendering runs much faster than real time, the broadcast is not affected. In a test, a
    2.5-minute mix with five items and a voice track took 0.3 s as WAV and 3.3 s as MP3 (192 kbps, with the peak limit, i.e. two passes).

## 0.28.0
- Mini mixer in the clock panel of the main window (it replaces the old "Players" level meter): channels for the three
  players (A, B, C), the voice track, the cartwall and the main output (OUT). Each has a stereo level meter after the
  fader with a 2-second peak hold and an overload indicator (click to clear), a fader from −∞ to +6 dB (catches at
  0 dB; wheel ±1 dB, Shift+wheel ±0.1 dB; double-click: 0 dB) and a mute button. Right-click: 0 dB, mute, reset all.
- The faders act above the mix and the volume curve: transitions sound the same, only the whole channel is louder or
  quieter. The main output fader acts on everything that goes on air (overlaid items included). Fader positions are
  kept after a restart; mutes are not, so the station never starts silent. Muting the player on air or the main
  output asks first.
- The time left until the end of the hour moved next to the date.

## 0.27.0
- Vocal attribute for every item: male, female, group, mixed (duet) or instrumental. Set it in the item editor (next
  to Dayparts) or for many tracks at once from the library's right-click menu (*Set vocal ▸*); the library has a
  sortable, coloured Vocal column.
- Scheduler rule *Same vocal in a row: at most N* (Scheduler → Rules), one number for every vocal type. Unknown and
  instrumental tracks do not count and do not break a run. It works like the other music-flow rules: relaxed only when
  no track fits, followed by the fill to a fixed point, and reported after generating ("vocal: 84 / 84 tracks within
  the rule"). In a 6-hour test with half the library female, the longest run of the same vocal went from 5 to 2.
- The playlist shows the vocal as a letter after tempo and key (Hungarian F N E V I, English M F G X I), and marks a
  track that makes the run too long with ⚠ ("3 female vocals in a row (at most 2)").
- The fill to a fixed point now also orders its last tracks by the slow-songs rule.
- The Scheduler and the Mix editor open in their own windows only when the screen resolution is below 1920×1080
  (physical pixels, regardless of scaling); on a larger screen they are pages in the main window again.
- Database schema 14 (upgraded automatically).

## 0.26.2
- Fixed: the automatic fill before a fixed point stopped after three changes per fixed point, so after deleting the
  filled track by hand a few times the gap stayed empty. The limit is now a safety cap of 20, and when the tracks
  before the fixed point change (deleted, added, moved, or the next one starts), it checks again 3 seconds later
  instead of waiting up to two minutes.
- A track removed from the playlist by hand is not put back by the automatic fill for two hours; it picks another one.

## 0.26.1
- New switch in Scheduler → Rules: *Fill a gap with one song*, with *may run over by at most* (default 20 s). In Auto
  mode, when there would be silence before a fixed-time item, one track from the fill category is added that covers the
  gap; it may run over by up to the set limit and is faded out at the fixed time. If no track is within the limit, the
  one with the smallest overrun is used (still better than silence); if every track is shorter than the gap, the longest
  one goes in and the rest is filled a minute later. It works on its own or together with the fixed-point adjustment.
- Fixed: the automatic fixed-point adjustment gave up after three unsuccessful attempts. When nothing could be done
  for a while (for example an overrun with *automatic fill*, which can only add tracks), it no longer adjusted later
  when the overrun had turned into a gap. Now only adjustments actually made count (at most three per fixed point); a
  check that finds nothing to do is simply repeated two minutes later.

## 0.26.0
- Smart automatic mix. Between two songs in automatic mix mode the program now looks at the end of the outgoing track
  and the start of the next one instead of using a single level threshold:
  - a **fade-out ending** is recognised, and the next track starts once the outgoing one has faded by a set amount
    (default 10 dB); a **sudden ending** gets a tight join (default 0.15 s overlap);
  - a **soft, rising intro** starts earlier, under the end of the outgoing track (by up to 6 s by default); a **strong
    start** comes in at the end;
  - with **tempo and key** taken into account, tracks whose tempos differ (more than 6 % by default; half and double
    tempo count as equal) or whose keys clash on the Camelot wheel get a shorter overlap (2 s by default), with the
    outgoing track fading throughout it;
  - the leading silence of the incoming track is skipped, and the longest overlap is capped (8 s by default).
- All of this is adjustable on the new *Settings → Automatic mix* tab, together with the simple-mode threshold and the
  default fade-out (which had no setting on the interface before).
- In automatic mix mode the Mix editor shows the smart plan on the timeline for music-to-music transitions, and the
  banner explains it (for example "fade-out ending (4.7 s) · soft intro (3.8 s) → the next starts 3.8 s before the
  audible end"). The remote editor receives the same settings.

## 0.25.0
- The Scheduler and the Mix editor open in their own windows instead of replacing the on-air view, so the playlist and
  players stay visible while you work on them (they can also go on a second screen). Clicking the tab again brings the
  window to the front. Each window remembers its position and size, and windows left open are reopened at the next
  start. Closing the Mix editor window stops its preview. Space (Next) only works in the main window, so it cannot
  start the next item by accident while you edit.

## 0.24.3
- Fixed: the on-time adjustment (and the *Adjust…* dialog) found no track to fill a gap when the playlist was generated
  far ahead, because it skipped every track that appeared anywhere in the playlist – with a small library (for example
  100 songs and 24 hours generated ahead) that is all of them. Now a track is only skipped if it plays within the
  track-repeat time of the fixed point (in the play log or elsewhere in the playlist); if that leaves too few
  candidates, the repeat time is shortened step by step (to half, then to 30 minutes). Tracks playing farthest from the
  fixed point are preferred.

## 0.24.2
- The playlist shows the tempo and key of every music row (for example "124 · 8A", at the end of the artist line), and
  marks a row with ⚠ in amber when its transition from the previous track breaks the tempo or key rule; the tooltip
  says why (for example "tempo jump 14 % (118 → 135 BPM, the rule allows 8 %)" or "key does not match: 8A → 3B").
- After *Generate playlists* the scheduler reports how well the rules were kept in the generated hours: how many
  transitions are within the tempo rule and how many keys match, and in how many places a rule had to be relaxed, and
  which one (music flow, energy band, repetition, daypart). Previously this was a single number labelled as the
  repetition rule.
- The fill to a fixed point now orders its last 1–3 tracks by every music-flow rule (tempo, energy jump, key), not only
  by key, and counts it as a relaxation when the exact fill needs to break one.

## 0.24.1
- Smarter on-time adjustment before fixed-time items (Scheduler → Rules → Fixed points: *automatic fill, trim and
  swap*). Previously it could only add items or drop one whole track, which with long tracks (6–8 minute 12-inch mixes)
  often left minutes of overrun or a gap of silence. Now it looks at every combination of dropping up to two
  not-yet-started tracks placed by the scheduler and adding up to three tracks from the library, and picks the one that
  reaches the fixed point most accurately – a few seconds over (faded out at the fixed time, within "Fill accuracy") is
  preferred to silence. A track already loaded in a player can be swapped too, if it starts at least 90 seconds later.
  Examples from the test: 2:47 over → 0:04 over (one track swapped for a shorter one); 8 s short (silence) → 0:05 over;
  4 minutes short → 0:05 over.
- It now starts up to 30 minutes before the fixed point (was 20), and checks again (at most three times, two minutes
  apart) if the playlist changes in the meantime. Items added by hand are never removed.
- The *Adjust…* dialog shows the same combined plan (− dropped / + added) with the result, and can offer another one.

## 0.24.0
- Musical key for every item, with a Key column in the library (sortable along the Camelot wheel, with the wheel's
  colour). Notation: Camelot (8A, 5B …) by default, or traditional (Am, C# …) – Settings → Analysis.
- Keys and tempos are read from the file's tags on import (ID3 TKEY/TBPM, Vorbis/FLAC INITIALKEY/KEY/BPM; Camelot,
  Open Key and traditional forms are all understood).
- Key estimation from the audio (chroma analysis against Krumhansl–Kessler key profiles): in the item editor
  (Estimate button next to the key) and for a selection in the library's context menu. On a synthetic test set of all
  24 keys every key was found; with real music the relative major/minor can sometimes be confused.
- Background analysis (Settings → Analysis): goes through the music in the library at the lowest priority (idle thread
  and disk priority, a pause between tracks) and fills in missing tempos and keys. It runs continuously or only in a
  daily time window, picks up new imports by itself, and never overwrites values entered by hand or taken from tags.
- Scheduler key rule (Scheduler → Rules → Key): *prefer matching* or *matching only*, following the Camelot wheel
  (same key, neighbouring number, or the relative major/minor). The fill to a fixed point also orders its last tracks
  for the best key flow. In a 6-hour test with random keys, non-matching transitions went from 73 of 85 (no rule) to
  5 of 79 (prefer) and 1–4 of 80 (matching only).
- Database schema 13 (upgraded automatically).

## 0.23.0
- Smarter fill to the next fixed point: the scheduler now chooses the last 1–3 items of a fill together, so that they
  end as close as possible to the fixed point (within the "Fill accuracy" setting, ±15 s by default). Previously it
  added items until it passed the fixed point, which with long tracks (for example 6–8 minute 12-inch mixes) could
  leave several minutes to be faded out. In a test with 400 tracks of 5–8.5 minutes, every one of the 48 fixed points
  in 24 hours was reached within ±15 s (average 7 s).
- Clock rows with a count can be set to "at most as many as fit": the count is then an upper limit, and the last items
  are chosen to fit the time left before the next fixed point (or the end of the hour).
- The clock editor warns when rows with a fixed count do not fit between two fixed points (the rows turn red, with the
  estimated and available time), and offers a one-click fix: music rows become "Fill to the next fixed point", other
  rows "at most as many as fit".
- Database schema 12 (upgraded automatically).

## 0.22.2
- Fixed a random crash ("free(): invalid pointer") while reading audio files, most often right after putting a newly
  imported item in the playlist (when its waveform was being read). The decoder started its channel layout from
  uninitialised memory; depending on what was left there, FFmpeg tried to free an invalid pointer. Present since the
  first versions, on Linux and Windows alike.

## 0.22.1
- Crash report: if Éter crashes, the call stack is written to the terminal and appended to `crash.log` in the
  program's data folder (Linux: `~/.local/share/Eter/Eter/crash.log`, Windows: `%APPDATA%\Eter\Eter\crash.log`),
  so the cause can be found. On Linux the function names are included.

## 0.22.0
- Volume curve for items: in the Mix editor (Volume curve button) and in the item editor, points can be put on the
  waveform and dragged – up and down for the level (0 … −40 dB), sideways for the time; right-click or double-click
  deletes a point. Between points the level changes evenly in dB. Example: a news jingle stays at full level for its
  first seconds, then its bed continues 12 dB lower under the newsreader.
  - The curve belongs to the item, so it applies wherever the item plays: on the players, as an overlay, as a voice
    track, in preview and in the Mix editor's preview (where changes are heard immediately). It is independent of the
    transition settings and of Automatic mix: saving only a curve does not turn an automatic transition into a custom one.
  - Remote editors can edit it too (with the mix permission).
  - Database schema 11 (upgraded automatically).

## 0.21.0
- Settings → Database: export and import the SQLite database (library, categories, playlists, scheduler, saved mixes,
  cartwall, settings; not the audio files).
  - Export makes a consistent copy with SQLite `VACUUM INTO`, so it also works while on air.
  - Import checks that the file is an intact Éter database (SQLite header, quick check, tables, schema version), shows
    what is in it, backs up the current database to the `biztonsagi-mentesek` folder next to it, then restarts Éter; the
    imported file takes the old one's place at startup. A database from an older version is upgraded as usual; one from
    a newer version is refused. Import is refused while something is playing.
  - The restarted instance waits for the previous one to exit (the single-instance lock).
- The players show the title and artist from the library (as the playlist does), not the file's own tags.
- The mix point label on the waveform moves to the right of the mark when it would not fit on the left.
- README: updated for three players, automatic mix, now playing and database export/import; new On air screenshot.

## 0.20.0
- Now playing (Settings → Now playing): the title of the item on air is written to a text file at every change, for
  stream encoders (butt, Liquidsoap, Mixxx, OBS…), websites or on-screen captions. The file is replaced in one step,
  so readers never see a half-written line; if a reader locks it (Windows), it is overwritten in place.
  - Template with `%artist%`, `%title%`, `%category%`, `%duration%`, `%next_artist%`, `%next_title%`, `%time%` and `\n`;
    a separator next to an empty field is left out (a jingle with no artist is written as just its title).
  - Non-music items (jingles, news, ads, voice tracks): keep the previous song's title (default), show their own
    title, or a fixed text such as the station name.
  - Text when nothing has played for 3 seconds (default: empty file); it is also written when Éter is closed. The file
    is not touched until the first item plays, so a backup machine does not overwrite it.
  - Optional UTF-8 BOM for programs that need it.
  - Optional direct Icecast update: Éter sends the title to the server (admin/metadata, mode=updinfo, UTF-8) with the
    admin user or "source" and the mount password. The status line shows the last update or the error.

## 0.19.0
- Three players: A, B and C. The main window shows one big player, always the one on air (otherwise the one on
  standby), with its letter and output. A strip under it shows all three players (ON AIR / FADING / PLAYING /
  STANDBY / LOADED, title, time, output) and a pink VT tile while a voice track plays; clicking a tile shows that
  player for a while. Next shows which player starts next. The playlist rows say "ON AIR · B", "FADING · A",
  "STANDBY · C"; the playlist buttons are →A →B →C. The players take turns A → B → C.
- With three players a song, a jingle and the next song can sound at the same time: when the next song starts under a
  jingle while the previous song is still fading, each plays on its own player (before, the third item could not
  start until one of the two players was free). A non-music item that plays on under the next one shows "PLAYING".
  This works in automatic and in assisted mode.
- Automatic mix / Mix editor switch in the top bar. *Automatic mix*: transitions between two songs are mixed from the
  waveform (mix point where the song falls below the threshold, silence at the start of the next song is skipped); the
  saved Mix editor timing of those transitions is not used, but their voice track is. Transitions where either side
  is not music keep their saved settings. In the playlist such saved MIX marks are grey and struck through, the
  footer counts them, the waveform shows "AUTO MIX → B" (or "SAVED MIX → B") at the mix point, and the Mix editor
  shows a notice. *Mix editor*: every transition follows its saved settings, as before. Remote editors see the mode.
- The automatic mix point of quietly mastered songs (peak below the threshold) is now measured relative to the song's
  own peak, so it no longer falls at the very start of the song.
- Settings → outputs: player C gets its own output (until set, it follows player B's). Voice tracks and overlaid items
  play on player A's output.
- The play log can now hold player 3 (database schema 10; upgraded automatically).

## 0.18.0
- Scheduler: every item can have an energy (1 very calm … 5 very upbeat), a tempo (BPM) and dayparts (night, morning,
  daytime, afternoon, evening; the start hours can be set). New rules: at most N slow songs in a row, at most this big
  an energy jump, at most this big a tempo change between two songs (half and double tempo count as the same). A clock
  slot can ask for an energy band (for example 4–5 after the news). Items are only scheduled in their dayparts. When no
  item fits, the rules are relaxed one by one (flow, energy band, separation, daypart).
- The tempo can be estimated from the audio (item editor → Estimate, or for many items at once from the library's
  right-click menu), or tapped in by hand. Energy and dayparts can be set for many items at once in the library; the
  library shows Energy and BPM columns.
- Remote editor: the playout's library is shown under the playlist; items can be dragged or double-clicked into the
  playlist. Audio files can be uploaded from the editing computer into the playout's library (button, or drop files
  onto the library or the playlist), and voice tracks can be recorded or loaded from file in the editor's Mix editor:
  they are uploaded to the playout and used there.
- Remote editing users: besides the main password, users with their own password and rights (order, delete, insert,
  mix and overlay, upload, backup playout) can be added in Settings → Network. The playout checks every request; the
  editor greys out what the user may not do. The protocol changed: update Éter on every computer.
- Backup playout: a second computer (File → Restart as backup playout, or `--backup`; on Windows
  `Eter-tartalek.cmd`) mirrors the main playout: it receives a copy of the whole database (every 10 minutes, and half a
  minute after changes) and the live state every few seconds. If the main computer disappears while something is on
  air, the backup takes over automatically after the set time (or only by button, as set), continuing the item that was
  playing from where it would be. When the main computer is back, *Hand back* returns the programme to it at exactly
  the same point, and the backup goes back to standby. A normal shutdown of the main computer does not trigger a
  takeover.

## 0.17.0
- Missing files: the files of the waiting playlist items (and their voice tracks) are checked in the background after
  every change and once a minute. An item whose file cannot be reached turns red ("MISSING FILE"), a button under the
  playlist counts them and opens a list (check again, remove selected or all), and a warning comes 30 minutes before
  such an item would go on air. Library → Find missing files in the library checks every item; those are left out by
  the scheduler until they turn up, and can be deleted from the library. Remote editors see the red rows too.
- On time: before every fixed-time item (such as the news at the top of the hour) the playlist shows how much is
  missing or over (a "−1:12" / "+0:42" mark on the row, and a bar above the playlist). *Adjust…* suggests items to fill
  the gap (from a chosen category, best fit first) or items to take out. In automatic mode it can also do this by
  itself 20 minutes before the fixed point (Scheduler → Fixed points: by hand / fill / fill and shorten).
- Program logger: what goes on air (players, voice tracks, overlaid items, cartwall, without the preview) is recorded
  into a new MP3 file every hour, split exactly on the hour; files older than the keep time (default 30 days) are
  deleted. Settings → Logger: folder, quality, keep time. A red "● Recording" mark shows it in the status bar.
- Settings are now on tabs: General and audio, Logger, Network.
- Building from source needs LAME (`libmp3lame-dev` on Ubuntu, `mingw-w64-ucrt-x86_64-lame` in MSYS2); the Windows build
  script installs it by itself if it is missing.

## 0.16.1
- Mix editor: clicking anywhere in a lane starts the preview from that point (if it is already playing, it jumps
  there). Whatever is audible at that moment starts from the right place, including voice tracks and overlaid items.
  The Preview button works as before. Dragging still edits; a click that moves only a few pixels counts as a click.
- Items that are not music (jingles, news, adverts…) are no longer faded out at the mix point by default: they play to
  their end while the next item starts under them. A fade set by hand in the Mix editor still applies, and pressing
  Next early still fades them out.
- Remote editor: connecting with an empty password field shows a warning and does not try to connect. A wrong password
  now shows "Wrong password" instead of a generic "connection closed" message. Closing the editor window always quits
  the program.

## 0.16.0
- On air: in the last 10 seconds of the item on air (player 1 or 2) a red countdown appears at the bottom of the
  window, counting down from 10. In automatic mode it counts to the mix point, so it reaches zero when the next item
  starts. The countdown cannot be clicked: it lets every click through to whatever is under it.

## 0.15.1
- Remote editor: the folder on the editing computer can be given as a file-manager network address
  (`smb://computer/share/folder`) or as `\\computer\share\folder`. On Linux it is translated to the folder where
  the file manager has mounted the share (GNOME/gvfs); on Windows to a network path. Before, such an address gave
  "Protocol not found" and there was no waveform or preview.
- Remote editor: if the audio files cannot be reached on the editing computer, a warning says so and what to do.

## 0.15.0
- Remote editing: a second Éter in editor mode (`--editor`, or File → Remote editor) connects to a playout
  computer by IP address and edits its generated playlist: reorder, delete, overlay, and the full Mix editor
  with preview. Every change is carried out by the playout at once, in its own database and on air, and every
  connected editor sees the live state (what is on air, what is next).
  - Turned on in the playout's Settings: port (default 7341) and password. The password never travels over the
    network (challenge–response with HMAC-SHA256), and the playout stores only a key derived from it.
  - The editor reads the audio files from a shared network folder; the folder on the playout computer and the
    same folder on the editing computer can be given when connecting.
  - The editor reconnects by itself if the connection drops or the playout restarts.

## 0.14.1
- Only one copy of Éter can run with the same database. A second copy would play the same playlist at the
  same time, slightly shifted, which sounds like an echo; it now shows a message and does not start.

## 0.14.0
- Overlay: a playlist item can be laid over the transition between the item before and after it, so all three
  can play at once. It plays on its own channel (on player 1's output), not on the two players.
  - Mix editor, three-item view: drag the third item in front of the second one and release.
  - Or right-click a waiting item in the playlist: "Overlay on the transition".
  - The overlay has its own lane in the Mix editor: drag it to set when it starts relative to the mix point,
    set how much the music is lowered under it, listen to the whole transition, or make it standalone again.
  - Works in Auto and Assist mode; in the playlist the overlaid item is indented and marked, and it is logged.
- Database schema 8 (existing databases are upgraded automatically).
- Fixed: after a playlist refresh the Mix editor could keep showing the previous view.

## 0.13.2
- Fixed: clearing the playlist (and other changes that shrink it) could read past the end of the list and crash.
- Fixed: a crash on exit while an item editor window was still open.
- Fixed: the waveform reader threads of the Mix editor and the mini editor were only cleaned up at exit, so they piled up during long continuous operation.
- Deleting library items, a category or a clock, and clearing the playlist now ask for confirmation.
- Mix editor: the long hint line no longer squeezes the transition list; titles and the column header fit.
- Smaller fixes: no duplicated category name in the item editor ("Music · Music"), clearer output count text in Settings.

## 0.13.1
- Fixed: the selected playlist row was filled with a solid colour and its text was not visible.
- Fixed: a crash when expanding a row's mini mix editor. The mini editor is now a single widget placed over the expanded row instead of a table cell widget.
- The selected row has a clearer frame.

## 0.13.0
- New main playlist look: taller rows filled with the category colour, type icons, large lengths, title and artist in two lines, MIX/VT/FIX marks, live progress on the item on air, hour separators.
- Each row can be expanded into a small mix editor: drag the next item onto the end of the outgoing one to set the mix point; listen, reset, or open the full Mix editor.

## 0.12.0
- Timed events: send a library item or a saved playlist to the playlist (as next or at the end) or start it on air, once on a date or weekly on chosen days.
- The main playlist follows the item on air, unless you scroll away from it; scrolling back to it turns following on again.

## 0.11.2
- Windows: fixed a crash at start when opening the WASAPI output.
- The Windows build script copes with source files dated in the future.

## 0.11.1
- VS Code build tasks for Windows (`.vscode/tasks.json`).

## 0.11.0
- Windows build (64-bit, WASAPI or DirectSound audio), packaged as a zip by `scripts/build_windows.sh` and the GitHub workflow.

## 0.10.1
- Repository prepared for publication: licence, English README, build workflow, third-party notices.
- The AppImage build script downloads its packaging tools and writes `Eter-<version>-x86_64.AppImage`.

## 0.10.0
- English interface (default) next to Hungarian; language selector in Settings.

## 0.9.0
- Item editor: title, artist, album, year, category, and cue-in / intro / outro markers on a waveform with preview.

## 0.8
- Cartwall in place of the playlist: coloured walls of instant-start buttons, filled from the library or from files.
- The cartwall output can be chosen in Settings.

## 0.7.0
- Playlist editor: hand-built playlists saved into playlist categories and inserted into the main playlist as collapsible blocks.

## 0.6
- Mix editor: side-by-side layout, three-item view, voice tracks with ducking, intro marker and countdown, loop preview.
- The end of the outgoing item is set independently of the mix point; zoom follows the mouse cursor.
- Rows of non-music items are filled with their category colour in the playlist.

## 0.5 and earlier
- Mix editor with per-transition and per-track settings.
- Scheduler: clocks, week grid, repeat rules, automatic generation.
- Library with categories, import, playlist, auto and assist modes, play log.
- Two players and a preview channel with freely selectable outputs.
