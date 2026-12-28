# Connect Éter to a website

Éter can provide live playout information and song requests through either a WordPress plugin or Éter Web, a small
PHP module for other websites. In both cases, Éter initiates the connection to the website; the studio computer does
not need to accept connections from the public internet.

## WordPress

1. Install and activate the **Éter Radio** plugin. The plugin package (`eter-radio.zip`) is attached to Éter releases.
2. In WordPress, open **Settings → Éter Radio** and copy the website address and key shown there.
3. In Éter, open **Settings → Website**, enable the website connection, enter the address and key, and apply.
4. Add the plugin's blocks to a page, or use its shortcodes.

The plugin supports Now playing, Up next, Recently played, Most played, Most requested and Song request. For block
options, shortcode parameters, styling, and request behavior, see the [plugin guide](../wordpress/eter-radio/README.md).

## Other websites

Use Éter Web for static sites, other content-management systems, or site builders:

1. Upload the `eter-web` folder from the `eter-web.zip` release package to a PHP web host.
2. Follow the [Éter Web setup guide](../web/eter-web/README.txt) to set an admin password, configure the module, and
   copy its address and key into **Settings → Website** in Éter.
3. Add the provided script snippet and widget elements to the website, or use an iframe if the site builder only
   supports embeds.

Éter Web requires PHP 7.4 or newer and does not need a database. Its setup guide also documents allowed origins,
security, widget options and iframe embeds.

## Song requests

Requests can be configured in **Settings → Website** to enter the playlist automatically or wait for approval in the
studio. You can also limit requests to selected library categories and clock hours. Review the WordPress or Éter Web
guide for the controls available in each integration.

### Jingle or sweeper before the requested song

**Settings → Website → Before the requested song** adds an item in front of every request:

- **What to play**: one item from the library, or a random item from a category. The category follows the scheduler's repeat rules, so the same jingle does not
  come up again at once. To use a folder, link it to a category under **Settings → Watched folders**.
- **How it plays**: on its own before the song, or over the song's intro (sweeper), with the music lowered by the set amount. If it does not fit within the
  intro, or the song has no intro marker, it plays on its own, so it never talks over the vocals.
- **With requests in a row, only before the first one**: the following requests go in without a jingle.

The jingle is marked REQUEST like the song. Moving, skipping or deleting the song in the playlist takes the jingle with it; the jingle can also be removed alone.
If the chosen item or its file is missing, the request goes in without it. Changes apply to requests that arrive afterwards.
