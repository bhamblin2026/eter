# Éter Radio (WordPress plugin) 2.6.1

Your radio station on your website, live from the Éter playout: Now playing, Up next, Recently played, Most played, Most requested, Song request, Chat and Stream info blocks, plus a stream player with speakers and a live spectrum. Everything can be restyled with CSS or a ready-made preset.
Requires PHP 7.3 or newer and WordPress 5.8 or newer.

2.x is a drop-in replacement for 1.x: same folder, same REST routes (`eter/v1`), same options and requests table.
Replace the plugin files and the key and the connection with Éter keep working. Éter needs no change.

**Credits:** version 1.x by Éter. Version 2.x (CSS control and presets, more blocks, the chat, the stream player and stream info) by
Danny Terweij, built together with Claude (Anthropic).

## Install

1. Upload the `eter-radio` folder to `wp-content/plugins/` (or install the zip) and activate it.
2. *Settings → Éter Radio* shows the website address and the key. Enter both in Éter under *Settings → Website*.
3. Add the blocks (Widgets category) or use the shortcodes.

| Block | Shortcode |
|---|---|
| Now playing | `[eter_now_playing progress="yes"]` |
| Up next | `[eter_up_next count="5" times="yes"]` |
| Recently played | `[eter_recently_played count="5" times="yes"]` |
| Most played | `[eter_most_played period="week" count="10" plays="yes"]` (`period`: day, week, month) |
| Most requested | `[eter_most_requested period="month" count="10" counts="yes"]` (`period`: day, week, month, all) |
| Song request | `[eter_request]` |
| Chat | `[eter_chat height="400"]` |
| Stream player | `[eter_streamplayer speakers="yes" visualizer="yes" popout="yes"]` |
| Stream info | `[eter_streaminfo bitrate="yes" peak="yes" stats="yes" players="yes"]` (also a widget) |

All block shortcodes also take `header="no"` (no heading bar). The heading text is the name of the block, in the language
chosen in *Settings → Éter Radio*; it cannot be edited per block (see *Texts and language* below).

## Texts and language

All texts the plugin shows (the headings of the blocks, the messages, the stream player's station name and offline message,
the labels of Stream info, the message of a closed chat, the texts of the chat) come from the translation files in
`languages/` and follow the language chosen in **Settings → Éter Radio → Language** (English, Dutch, Hungarian or the site's
language). None of them can be edited in the WordPress admin or in the block editor: to change a text, change it in the
translation file (`.po`, `.mo` and `.l10n.php`). To make a text disappear, hide it with CSS (for example
`.eter-header { display: none; }`) or use `header="no"`.

## Styling with CSS

Nothing about the look is fixed in PHP or JavaScript. The plugin writes plain markup with a class on every element,
and the bundled stylesheet is only a set of CSS variables plus rules that use them. The default look is plain: it takes
your theme's font and colours, with thin grey lines and no pictures. Ready-made looks are available as presets.

*Settings → Éter Radio* has two settings for it:

- **Preset**: the look to start from (see the table below).
- **Your CSS**: loaded after the stylesheet, on every page with an Éter block and in the block editor.
  Under the box are about 40 ready-made examples (colours, fonts, Google Fonts, pictures, rank numbers, layout) that you
  can copy or add to your CSS with one click.

You can also put the CSS in your theme or in *Appearance → Customize → Additional CSS*.

### Stream player

A radio player with a play / stop button, volume, the artist and title that are on air, and a live audio spectrum between two
speaker cabinets whose cones and rings move with the music. Settings: **Settings → Éter Stream Player** (with a live preview).

- **Shortcode:** `[eter_streamplayer]`, with `speakers="no"`, `visualizer="no"` and `popout="no"` to leave parts out. Several
  players on a page work independently.
- **Artist and title:** from **Éter** itself (the default: the site already knows what is on air, so there is no request to the
  stream server), or from an Icecast (`status-json.xsl`), Shoutcast v2 (`stats?json=1`) or Shoutcast v1 (`7.html`) status page,
  with a mount point and a character-set repair for the latter. Status pages are read by your server and kept for a few seconds,
  so many visitors do not all ask the stream server. The browser asks the site's REST address (`eter/v1/stream`), and not while
  the tab is hidden.
- **Styling:** every part has a class (`.eter-sp-*`) and the four colours of the settings page are CSS variables on
  `.eter-sp-stage` (`--eter-sp-color-bg`, `-primary`, `-accent`, `-text`), written before *Your CSS*, so your own CSS has
  the last word (that CSS box is loaded on pages with the player too).
- **Font:** the status label uses Orbitron (SIL Open Font License), which is bundled in `fonts/`: nothing is loaded from Google.
- **Pop-out:** a small window with only the player (`?eter_player_popout=1`).
- **Stream address tip:** serve the stream from the same domain as the site (an SSL reverse proxy) so there are no
  mixed-content warnings and the spectrum can analyse the real audio without CORS settings on the stream server.

### Stream info

The number of people listening to your stream right now, with optional extras. A block (*Stream info*), a shortcode and a widget
(*Éter: Stream info*, for sidebars). Settings: **Settings → Éter Stream Player → Stream info**.

- **Shortcode:** `[eter_streaminfo]` with `bitrate`, `peak`, `stats` and `players` (each `yes` or `no`, default `no`), and
  `header="no"` like the other blocks.
- **Where it reads:** the status page of your Icecast server (`status-json.xsl`), for one mount point or all of them added up.
  The address comes only from the settings, never from the request, so a visitor cannot make the site fetch another address.
  The answer is kept for 30 seconds (setting), so many visitors do not all ask the Icecast server; the number on the page
  refreshes every 60 seconds (setting) and not while the tab is hidden.
- **Statistics:** a log is written every 5 minutes (WordPress cron) and kept for about 13 months. *Statistics* shows the highest
  number of listeners today, in the last week, month and year.
- **Listen in:** links that open the stream in Winamp / foobar2000, VLC or Windows Media Player (a small playlist file). They use
  the stream address of the player (or the Icecast server and mount point).
- **Markup:** `.eter-block.eter-streaminfo` with `.eter-si-count` (`.eter-si-number`, `.eter-si-label`, `.eter-si-bitrate`,
  `.eter-si-peak`), `.eter-si-stats` and `.eter-si-players`. It uses the same variables as the other blocks, so presets restyle it.

### Chat

A live chat block (`[eter_chat]`). Visitors choose a name and talk; every visitor gets a colour of their own. A logged-in
administrator joins automatically (no name needed), shows in the list of people online, and gets moderation tools.
Settings: **Settings → Éter Chat**.

- **Names:** 2–20 characters, unique among the people in the chat; names like *admin* or the real names of your
  administrators are reserved, and a name with a bad word in it is refused.
- **Layout:** the people online are badges tinted in their own colour; the message box, Join, Send and Open / Close the chat
  have one height (`--eter-chat-control`), the moderator buttons another (`--eter-chat-control-small`), and the space
  inside the chat is `--eter-chat-pad` / `--eter-chat-gap`. The chat rules start with `.eter-block.eter-chat` (the weight
  of three classes) so that a theme's own styling of inputs, buttons and lists cannot spoil them: to override one, start
  your selector the same way, or use the variables.
- **Colours:** the script gives every name a hue (`--eter-user-hue`); the colour itself is made in the stylesheet from
  `--eter-chat-sat` and `--eter-chat-light` (higher lightness on a dark page, lower on a light one; the presets do that).
  A moderator's name uses `--eter-chat-admin`.
- **Moderation (administrators, in the chat block):** per person in the online list *Silence / Unsilence*, *Kick* and *Ban*;
  a ✕ on every message deletes it; a button opens or closes the chat. *Silence* keeps someone in the chat but unable to
  write (default 10 minutes). *Kick* removes them; they can come back after a short wait (default 60 s). *Ban* keeps them
  out (default 24 hours, 0 = until lifted) and deletes their messages; it is tied to the browser and, optionally, to a
  hashed internet address. Bans are listed on the settings page, where you can lift them.
- **Bad words:** a list on the settings page (it starts with a short list of common swear words in English, Dutch and
  Hungarian). Listed words are replaced by stars of the same length. Capitals and accents are ignored; only whole words
  match unless you switch on *Also inside other words*. Administrators are not filtered. This is best effort: no filter
  catches every way of writing a word.
- **Open or closed:** *On*, *Off* or *Scheduled* with opening hours per weekday (in the time zone of the site; a closing
  time before the opening time runs past midnight; equal times mean all day) and a message for when it is closed (a translated
  text, like all texts). Administrators
  can always read and write. While a *Scheduled* chat is closed, visitors also see when it opens again ("The chat opens
  again tomorrow at 10:00.") and the opening hours per day (today in bold; the markup is `.eter-chat-schedule`,
  `.eter-chat-next`, `.eter-chat-hours`). A chat that is simply switched *Off* only shows the closed message.
- **Other protections:** at most 5 messages per 15 seconds and a minimum time between messages, the same message twice in a
  row is refused, links are refused (switchable), messages are plain text, at most 10 new visitors per hour per address.
- **How it works:** there are no websockets. Each person in the chat asks the site every few seconds (default 4, in a background
  tab 15) for new messages and for who is online; that call is also how the site knows someone is still there. On a busy
  chat on a small hosting plan, raise the interval.
- **Privacy:** the chat stores names, messages, a hashed token and optionally a hashed internet address (never the address),
  and keeps a token in the visitor's browser (localStorage) so they stay in the chat. Messages are deleted after the
  retention time (default 7 days). Mention this in your privacy statement. Behind a proxy or Cloudflare, choose the right
  address source on the settings page, otherwise address bans are switched off (private addresses are never banned).

### Recently played

The tracks that were on air just before the current one, newest first, with the time each started (default 5, up to 20).
It looks like Up next (block class `.eter-recent`, the rows are `.eter-item` with `.eter-time` and `.eter-track`).

Éter itself only tells the site what is on air now, so the site builds the history: when the track on air changes, the
one that was on air is added to the list (the last 20 are kept). That means the list starts empty after installing the
plugin and fills as tracks play, a track that was skipped early still counts as played, and tracks that were played
while the connection with Éter was down are not in it.

### Most requested and the request block

- **Most requested** is a top list of the tracks visitors requested most, with a counter ("12 requests"). It looks like Most
  played (it has the classes `.eter-top` and `.eter-requested`; the counter is `.eter-plays.eter-request-count`). Periods:
  `day` (24 hours), `week` (7 days), `month` (30 days, the default) and `all` (all time).
- It is counted from the requests made on your site. Requests that are *new*, *awaiting approval*, *in the playlist* or *played*
  count; *rejected*, *not available* and *removed* ones do not. The lists are kept for 30 seconds, so many visitors do not
  mean many database queries.
- The requests table is what the counters are made of, so *Clear rejected requests* on the settings page only removes
  the ones that do not count. *Delete all requests and reset the counters* removes everything.
- **Search results:** 50 tracks per page. When there are more, the last row says "Showing 50 of 183 tracks" and has a
  *Show more* button that adds the next 50. (Version 2.2 and older showed at most 25 and gave no sign that there were more.)
- After a request is placed, the search results and the search box are cleared, so the "Your request: …" box with the
  state of the request is right under the search box.

### Presets

A preset is a small stylesheet in the `presets/` folder that only sets CSS variables on top of `assets/eter-radio.css`.
The pictures they use are in the `images/` folder. Copy a preset file if you want to make your own variant.

| Preset | Look |
|---|---|
| **Éter default** | plain and neutral: your theme's font and colours, thin grey lines, no pictures (the default) |
| **Editor's Pick** | the dark radio look: charcoal, textured heading bar (`images/header.png`), lime accents, glowing gold / lime / teal rank numbers, a blinking live dot, and Now playing as a bar fixed to the bottom of the screen |
| **Pink radio** | Editor's Pick with pink buttons, a dark textured heading bar (`images/header.png`), Arial and an 8px progress bar |
| **Light** | white blocks, dark text, blue accent |
| **Follow device** | Light, and Dark when the visitor's phone or computer is in dark mode (`prefers-color-scheme`) |
| **Dark** | dark grey blocks, light text, blue accent |
| **Neon night** | black with cyan and magenta glow, neon grid in the heading bar (`images/header-neon.svg`) |
| **Sunset** | warm cream blocks, orange-to-pink sunset in the heading bar (`images/header-sunset.svg`) |
| **Ocean** | deep blue blocks, waves in the heading bar (`images/header-ocean.svg`) |
| **Retro vinyl** | brown and amber, serif type, a record in the heading bar (`images/header-retro.svg`) |
| **None** | no styling at all |

Order of loading: base stylesheet, then the preset, then *Your CSS*, so your own CSS always has the last word. Sites that
used the dark look of 2.0 / 2.1 are switched to *Editor's Pick*, so they look the same as before.

The bundled rules use `:where()`, so they have the lowest possible specificity: `.eter-artist { color: red }` is
enough to override them, no `!important` needed.

### Colours, fonts, background

```css
.eter-block {
    --eter-primary: #e91e63;                 /* accent, buttons, rank ring */
    --eter-bg: #101010;
    --eter-text: #fff;
    --eter-font: Georgia, serif;
    --eter-font-size: 16px;
    --eter-radius: 14px;
    --eter-bg-image: url(/wp-content/uploads/studio.jpg);   /* a picture behind the whole block */
    --eter-header-bg: #e91e63;               /* any CSS background, also a picture */
}
```

All variables are listed at the top of `assets/eter-radio.css`: colours (also for the request tag, the number-of-plays
pill, the search box and the "your request" box), typography, spacing, the heading bar, the rank numbers (size, colours,
glow for the top 3 and for 4–10), the progress bar. `--eter-font`, `--eter-font-size`, `--eter-text` and a few more are
left unset in the plain default, so they follow your theme until you set them.

### Layout

```css
/* up next: artist and title on one line again, the request tag right after them */
.eter-next .eter-track { display: block; }
.eter-next .eter-sep { display: inline; }
.eter-next .eter-badge { margin-left: 8px; }

/* most played as two columns */
.eter-top .eter-list { display: grid; grid-template-columns: 1fr 1fr; }

/* no heading, no play counts, plain numbers instead of circles */
.eter-header { display: none; }
.eter-plays { display: none; }
.eter-position { background: none; border: 0; box-shadow: none; color: inherit; }

/* a picture for the winner */
.eter-rank-1 { background: url(/wp-content/uploads/gold.svg) center / contain no-repeat; color: transparent; }
```

### Progress bar (Now playing)

The bar under the track that fills while it plays. Its look comes from three variables on `.eter-block` (or `.eter-now`
for that block only):

| Variable | Default | What it does |
|---|---|---|
| `--eter-progress-height` | `4px` | thickness of the bar |
| `--eter-progress-fill` | `var(--eter-accent)` (lime) | the moving part |
| `--eter-progress-track` | `rgba(255, 255, 255, 0.12)` | the empty part behind it |

```css
.eter-block {
    --eter-progress-height: 8px;                      /* twice as thick */
    --eter-progress-fill: #ff5722;
    --eter-progress-track: rgba(255, 255, 255, .2);
}
```

The elements are `.eter-progress` (the track) and `.eter-progress-bar` (the moving part), so `.eter-progress { border-radius: 4px; }`
works too. Hide it with the block's "Show progress bar" switch, `progress="no"` on the shortcode, or
`.eter-progress { display: none; }`.

### The markup

```
.eter-block.eter-now | .eter-next | .eter-recent | .eter-top | .eter-request | .eter-chat
  .eter-header > .eter-header-text
  now:      .eter-body > .eter-track | .eter-muted         .eter-progress > .eter-progress-bar
  next:     ol.eter-list > li.eter-item[.eter-is-request] > .eter-time + .eter-track
  recent:   like next (block class .eter-recent): the tracks played before the current one
  chat:     .eter-chat > .eter-chat-join | .eter-chat-closed | .eter-chat-room > .eter-chat-admin-bar + .eter-chat-body
            .eter-chat-log > li.eter-chat-msg[.eter-chat-admin][.eter-chat-mine] > .eter-chat-time + .eter-chat-author + .eter-chat-text
            .eter-chat-form > .eter-chat-input + button;  .eter-chat-online > ul.eter-chat-users > li.eter-chat-user > .eter-chat-pill + .eter-chat-tools
  top:      ol.eter-list.eter-ranked > li.eter-item > .eter-position + .eter-track + .eter-plays
  requested: like top, with .eter-requested on the block; the counter is .eter-plays.eter-request-count
  request:  .eter-closed | .eter-open > .eter-search + ul.eter-results > li.eter-item > .eter-result + .eter-button + .eter-error
            (last row of a long list: li.eter-item.eter-more-row > .eter-results-info + button.eter-more)
            .eter-mine > .eter-mine-title + .eter-mine-status (.eter-status-queued, -played, -rejected …)
.eter-track > .eter-artist + .eter-sep + .eter-title [+ .eter-badge]
.eter-position.eter-rank-N  with .eter-rank-top (places 1–3) or .eter-rank-high (places 4–10)
```

The server renders this markup, and `assets/eter-radio.js` builds the same markup when it refreshes the blocks, so
your CSS applies both to the first paint and to live updates.

## What changed from 1.x

- Markup and CSS rebuilt around classes and CSS variables; nothing is styled inline. Class names changed
  (e.g. `.eter-ranked` list items now carry `.eter-item`, `.eter-position`): **custom CSS written for 1.x needs a check.**
- Blocks have a heading bar by default (the block's name); switch it off per block, with `header="no"`, or in CSS.
- PHP 7.3 compatible (1.x asked for 7.4). The plugin checks the PHP version on load.
- Code split into namespaced classes (`Eter\Radio\…`, autoloaded from `includes/`): Settings, State, Catalog, Requests,
  Rest, Render (all the markup in one place), Blocks, Admin, I18n.
- Accent-insensitive request search also works on servers without the mbstring extension.
- `uninstall.php` removes the options and the requests table when the plugin is deleted.

## Changelog

- **2.6.1**: all editable texts moved out of the WordPress admin and into the translation files (`languages/`), so they follow
  the language chosen in Settings → Éter Radio: the heading text of every block (block editor field, `heading="…"` in the
  shortcodes and the title of the Stream info widget), the station name and offline message of the stream player, the labels
  of Stream info and the message of a closed chat. Texts saved earlier in these fields are no longer used. `header="no"` and
  the *Show the heading* switch still hide the heading. The `.po` files are now valid gettext files (no duplicate entries).
- **2.6.0**: new *Stream info* (block, `[eter_streaminfo]` and a widget): the live number of listeners of your Icecast stream, with
  optional bitrate, peak, statistics (today, week, month, year, from a log written every 5 minutes) and “listen in” links
  for Winamp, VLC and Windows Media Player. The server address comes only from the settings.
  New *stream player* (`[eter_streamplayer]`): play / stop, volume, artist and title, a live spectrum between two speakers,
  pop-out window, several players per page; artist and title can come from Éter itself; the font is bundled instead of loaded
  from Google. Settings for both on the new page *Settings → Éter Stream Player*.
  New block *Chat* (`[eter_chat]`): visitors choose a name and get a colour of their own, an administrator who is
  logged in joins automatically, sees who is online and can silence, kick and ban visitors and delete messages. Bad-word
  filter (stars), on / off / scheduled opening hours, rate limits, bans list. New settings page *Settings → Éter Chat*.
- **2.5.0**: wait between song requests. A visitor (by IP address) can request one song, then has to wait before the
  next one (Settings → Éter Radio → *Wait between requests*, 60 seconds by default, 0 = no limit); the page shows how long.
  An IPv6 address counts by its /64 network. Behind a proxy or CDN tick *My site is behind a proxy or CDN*, otherwise all
  visitors share one address. This protects Éter from being flooded; Éter itself also limits how many requests it takes
  into the playlist at once.
- **2.4.0**: new block *Recently played* (`[eter_recently_played]`, default 5): the tracks that were on air before the
  current one, newest first, built by the site from the changes of the track on air.
- **2.3.0**: new block *Most requested* (`[eter_most_requested]`) with a counter of how many times each track was requested.
  Song request: the search shows 50 results per page with a *Show more* button (it used to cut off silently at 25),
  and the results are cleared after a request so the request box is easy to see. *Clear finished requests* became
  *Clear rejected requests* (it would have wiped the counters), plus *Delete all requests and reset the counters*.
- **2.2.0**: presets. *Éter default* is now plain and neutral (follows your theme); the old dark look is the preset
  *Editor's Pick*. New presets: Pink radio, Light, Follow device (light/dark), Dark, Neon night, Sunset, Ocean and Retro
  vinyl, with pictures in the new `images/` folder. More colours became variables (request tag, play counts, search box,
  borders). Sites saved with the old default keep their look (switched to Editor's Pick).
- **2.1.0**: the settings page has a Shortcodes section with every option, and a collapsible list of CSS examples
  with Copy / Add to my CSS buttons. `@import` lines in your CSS (Google Fonts) are moved to the start automatically,
  where they have to be. All bundled rules now have single-class weight, so `.eter-rank-1 { … }` is enough to override them.
- **2.0.1**: Up next shows the request tag at the right, vertically centred next to artist and title. The progress bar
  variables are documented here and in the admin help; the Now playing, Up next and Song request styles were
  restored after a broken selector in the stylesheet.
- **2.0.0**: rebuilt around CSS classes and variables, PHP 7.3.


## Some Pictures how it can been seen on the wordpress website but you are in control

<img width="898" height="675" alt="wpscrn1" src="https://github.com/user-attachments/assets/5acad8c1-06a6-461e-a219-e0c78302b33e" />
<img width="917" height="515" alt="wpscrn2" src="https://github.com/user-attachments/assets/64a2fbda-a10c-4502-be84-44b4a9c3d40e" />
<img width="915" height="223" alt="wpscrn3" src="https://github.com/user-attachments/assets/d7e60dc7-2c23-449c-ad51-a3980f9f5fac" />
<img width="892" height="392" alt="wpscrn4" src="https://github.com/user-attachments/assets/e0c26796-e50b-4d79-87af-636a42bb8bab" />

## New blocks in 2.6.0 - Stream Player (shoutcast/icecast) - Stream info (listener stats) - Chat (visitors can chat)

<img width="793" height="124" alt="image" src="https://github.com/user-attachments/assets/f331ebed-1e69-4a0a-890b-36a977e14c7e" />
<img width="398" height="278" alt="image" src="https://github.com/user-attachments/assets/d6228ebc-05bd-4caf-ada0-80dd96ba6052" />
<img width="890" height="615" alt="image" src="https://github.com/user-attachments/assets/bc3e5e19-8645-44b8-af70-fd3fad68b5ed" />

