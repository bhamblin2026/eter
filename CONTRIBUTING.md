# Contributing

Bug reports and pull requests are welcome.

## Reporting a problem

Please include the Éter version (Help → About), your distribution and desktop (X11 or Wayland),
the audio system (PipeWire, PulseAudio, ALSA or JACK), and the steps that lead to the problem.
If it is about audio, the output of `./Eter-…AppImage --selftest some-file.mp3` helps.

## Working on the code

- Build instructions are in `README.md`.
- Source comments and the original interface strings are in Hungarian. Interface text goes
  through `TR("magyar szöveg")`; the English text for it goes into `i18n/en.json`, then
  `python3 scripts/gen_i18n.py` regenerates `src/i18n_en.cpp`. A string without an entry in
  `en.json` simply shows in Hungarian.
- German, Dutch, Portuguese (Brazil) and French: `i18n/de.json`, `i18n/nl.json`, `i18n/pt.json` and `i18n/fr.json` (same keys as `en.json`; the generator writes
  `src/i18n_de.cpp`, `src/i18n_nl.cpp` and `src/i18n_pt.cpp`). A string missing there shows in English, so a partial
  translation still works. Corrections by native speakers are very welcome.
- The database schema is in `schema.sql`. Changing it needs a migration step in
  `Database::open()` (`src/db/Database.cpp`) and a higher `PRAGMA user_version`, so existing
  databases upgrade on the next start.
- The `--…test` command-line options run scripted scenarios without a sound card
  (`--backend null`); they are what the features were checked with. Run the ones related to
  your change before opening a pull request.
