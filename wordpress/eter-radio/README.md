# Éter Radio (WordPress plugin) 2.5.0

Now playing, Up next, Recently played, Most played, Most requested and Song request blocks for your site, fed live by the Éter playout.
Requires PHP 7.3 or newer and WordPress 5.8 or newer.

2.0 is a drop-in replacement for 1.x: same folder, same REST routes (`eter/v1`), same options and requests table.
Replace the plugin files and the key and the connection with Éter keep working. Éter needs no change.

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

All shortcodes also take `heading="…"` (the heading text) and `header="no"` (no heading at all).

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
.eter-block.eter-now | .eter-next | .eter-recent | .eter-top | .eter-request
  .eter-header > .eter-header-text
  now:      .eter-body > .eter-track | .eter-muted         .eter-progress > .eter-progress-bar
  next:     ol.eter-list > li.eter-item[.eter-is-request] > .eter-time + .eter-track
  recent:   like next (block class .eter-recent): the tracks played before the current one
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
<img width="1725" height="911" alt="wpscrn5" src="https://github.com/user-attachments/assets/c841cd09-8a0c-4bd8-9c0c-4545a391d640" />
