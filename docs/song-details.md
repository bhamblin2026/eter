# Details, covers and analysis of a song

All three are in the item editor (library: right-click → edit). Nothing is written to the database until you press **Save**, and the audio file is never
changed.

## Find details…

Searches for the artist and title in the form; both can be changed in the window. Studio albums come first, then singles, then compilations, each by year.
Select a result, tick the fields you want, and press **Take the checked ones**.

| Source | Needs | What is taken |
|---|---|---|
| **MusicBrainz** | nothing | title, artist, album, year |
| **Discogs** | your own free key | title, artist, album, year |

The label, format and length are shown to help you choose.

The Discogs key is a personal access token: *discogs.com → Settings → Developers → Generate new token*. Enter it in the search window or in
**Settings → Artist info → Discogs**. It is stored encrypted on this computer, and is left out of settings exported without passwords.

Éter reads only the data that the Discogs terms release under CC0. Images are restricted there, and genres are not listed as free, so neither is taken.
Results are not stored; only the fields you take are kept. Nothing is sent until you open the search window.

*This application uses Discogs' API but is not affiliated with, sponsored or endorsed by Discogs. "Discogs" is a trademark of Zink Media, LLC.*

## Cover

The square next to the fields holds the cover of the item: from an image file, from the tag of the audio file, or from the search window. It is stored in
the database (at most 500 pixels), and shown in the editor and in the Info panel, before the cover in the file. It is not sent to the website or the stream.

Covers in the search window come from the Cover Art Archive for MusicBrainz results. This is **off by default**: the images belong to their copyright
owners, so the station must decide whether it may use them.

The remote editor does not handle covers.

## Analyse now…

Measures the open item at once, ahead of the background analysis, which waits meanwhile: loudness, cue in, end of intro, cue out, tempo and key. The window
shows the present and the new value side by side. Markers and volume already set, and an uncertain intro, are not ticked beforehand; **Tick all** takes
everything. The new volume follows the target loudness in the settings.
