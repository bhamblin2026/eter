# Remote control from a browser – design and protocol

Status: version 1 (Éter 0.44.0). This document is the specification the code follows (`src/net/RemoteControl.*`,
`src/ui/MainWindowRemote.cpp`, `resources/remote/`); a change to the protocol changes this file first.

## Goals and threat model

Editors and technicians control the playout from a PC browser, on the station network or from home through the
station's VPN: what is playing, the playlist, Next, the playout mode, the cartwall and Stop. Control only: no audio goes through it.

Éter serves the page itself with a small built-in HTTP server: no web server, no PHP, no certificates. It is meant for
the station network and the VPN only, never for the internet.

What we defend against:

- **Anyone on the network or the VPN without a paired device**, including other staff: they cannot send a command or
  read the state. Connections from addresses outside the allowed networks are dropped at once.
- **A stolen or lost device:** each device has its own key and its own rights, and can be blocked on its own.
- **Other websites open in the same browser** (cross-site requests, DNS rebinding): requests with a foreign `Origin`
  or `Host` are refused, and there are no cookies to ride on.
- **Mistakes:** dangerous commands need confirmation, live commands need the studio's consent, everything is logged.

What we accept (plain HTTP): someone who can actively tamper with the traffic between the browser and Éter on the
station network (not through an encrypted VPN) could change the page itself. They still cannot forge, change or
replay a command sent by the real page. Use it on networks you trust, or through the VPN. We do not defend against an
attacker in control of the playout PC, or of a paired browser while it is open.

Design rules:

1. **Off by default**, and when on, only the listed networks (CIDR) may connect.
2. **Signatures.** Every command is signed in the browser with the device's own key; Éter verifies it. Every state is
   signed by Éter; the browser verifies it against the key it pinned at pairing.
3. **A closed command set** with strict validation of every argument; no file paths, no settings, no free text that is
   executed or stored (search text is only matched against the library).
4. **A deliberately small server:** one request per connection, at most 8 KB of headers and 8 KB of body, 10 s per
   request, GET and POST only, no chunked bodies, four fixed files and four API paths, 64 connections in all and 16 per
   address, 600 requests per minute per address.

## Keys

- **Éter key** `E`: Ed25519 (libsodium), created when remote control is first turned on, kept in the file
  `remote-control.key` in Éter's configuration folder (owner-only permissions). It is never exported (not part of
  *Export settings*). *Settings → Remote control → New Éter key* replaces it; every device must then pair again.
- **Device key** `D`: Ed25519, created in the browser at pairing and kept in the browser's IndexedDB for Éter's
  address. Plain HTTP pages have no WebCrypto, so the page signs with `eter-crypto.js` (noble-ed25519 and noble-hashes,
  bundled unmodified; random numbers from `crypto.getRandomValues`). Only the public half is ever sent.

All keys and signatures travel as unpadded base64url; public keys are the raw 32 bytes, signatures the raw 64 bytes.

A signature always covers a fixed text prefix (domain separation) plus the exact bytes that travel:

| Message      | Signed by | Signed bytes                                   |
|--------------|-----------|------------------------------------------------|
| command      | device    | `"ETR1 cmd\n" + payload`                       |
| read request | device    | `"ETR1 read\n" + deviceId + "\n" + ts`         |
| state        | Éter      | `"ETR1 state\n" + payload`                     |

`payload` is a JSON text sent as a string field, so the verifier checks the very bytes it then parses.

## Pairing

1. In Éter, *Pair a new device*: name and rights. Éter makes a code of 16 characters in four groups from the alphabet
   `23456789ABCDEFGHJKMNPQRSTUVWXYZ` (no 0/O, 1/I/L): the first group names the pairing, the other twelve characters
   (about 59 bits) are the **secret**, which is never sent. The code is valid for 10 minutes and for one attempt.
2. In the browser the person types the code. The browser creates `D` and sends `POST /api/pair {slot, name, pub, mac}`
   with `mac = HMAC-SHA256(secret, "ETR1 pair-dev\n" + slot + "\n" + Dpub + "\n" + name)`.
3. Éter checks `mac`. A wrong one uses up the code and is logged. Otherwise Éter answers at once with
   `{pub: Epub, mac: HMAC-SHA256(secret, "ETR1 pair-eter\n" + slot + "\n" + Epub + "\n" + Dpub)}`; the browser checks it
   and pins `Epub`.
4. **Check number.** Both sides show `SHA-256("ETR1 check\n" + Epub + "\n" + Dpub)` as nine digits in three groups
   (`418 027 993`), and the person approves in Éter only if the two are the same. Anyone in the middle who swapped a
   key could not make the numbers match. (Digits, not words, so the two screens agree whatever their language.)
5. On approval Éter stores the device (id = the first 12 hex digits of `SHA-256(Dpub)`, name, `Dpub`, rights, last
   sequence number 0). The browser, polling `GET /api/pair-status?slot=…&mac=…`, sees `approved` and stores its key and
   `Epub`.

## Commands

The browser sends `POST /api/cmd {payload, sig}` where `payload` is

```json
{"v":1,"dev":"3fa9c1d2e8b0","seq":1764841562001,"ts":1764841562001,"cmd":"next","args":{}}
```

Éter accepts a command only if **all** of these hold, in this order (the first failure is the result):

1. `payload` is at most 4 KB of valid JSON with exactly these keys and types.
2. `dev` is a paired, not blocked device.
3. `sig` verifies with that device's key.
4. `|ts − now| ≤ 15 s` (configurable 5–60 s): late commands are dropped.
5. `seq > last seq` of that device (the browser uses `max(last + 1, now in ms)`); the last seq is stored, so a replay
   after a restart fails too.
6. The device has the right for the command, and for live commands the studio has *Remote live* on.
7. The device has sent no more than the allowed number of commands in the last minute (default 30).
8. The arguments are valid (below), and the referenced playlist rows, items and cartwall buttons exist and can be changed.

| Command  | Right    | Arguments                                                               |
|----------|----------|-------------------------------------------------------------------------|
| `search` | view     | `q`: 1–100 characters; `id`: 1–32 letters/digits (echoed with the results) |
| `add`    | playlist | `item`: library item id; `where`: `"end"`, `"next"` or a playlist row id (before that row) |
| `move`   | playlist | `rows`: 1–50 playlist row ids; `where`: `"end"`, `"next"` or a row id    |
| `remove` | playlist | `rows`: 1–50 playlist row ids                                            |
| `undo`   | playlist | –                                                                        |
| `next`   | live     | –                                                                        |
| `mode`   | live     | `kind`: `"manual"`, `"assist"` or `"auto"`; `confirm`: true/false (see below) |
| `auto`   | live     | `on`: true/false (older pages; Auto or Manual, without the confirmation)  |
| `fixauto`| live     | `on`: true/false (the persistent *Auto timing* switch for fixed points)   |
| `emergency`| live   | `on`: true/false (start the emergency programme set for *Started by hand*, or go back to the normal one) |
| `play`   | live     | `player`: `"A"`, `"B"` or `"C"`; refused when it is empty or already playing |
| `cue`    | live     | `player`: back to its cue point, ready; refused while it plays           |
| `fade`   | stop     | `player`: fades it out, like *Fade out* in the studio (silence may follow) |
| `cart`   | live     | `wall`: cartwall id; `slot`: 0–255                                       |
| `cartstop` | live   | –  (stops every playing cart, nothing else)                              |
| `stop`   | stop     | –  (the studio hears a signal and has 5 s to cancel it)                  |
| `micair` | micself  | `on`: true/false: opens or closes the device's own remote microphone (needs *Remote live*) |
| `dins`   | playlist | `key`: hour as YYYYMMDDHH; `items`: 1–50 library item ids; `before`: playlist row id they go before, 0 for the end of the hour |
| `dmove`  | playlist | `key`, `ids`: 1–50 waiting rows; `before` as above                       |
| `ddel`   | playlist | `key`, `ids`: 1–50 waiting rows                                          |
| `dswap`  | playlist | `key`, `id`: the waiting row to replace; `item`: library item id         |
| `dundo`  | playlist | –  (only if the latest step of the playlist is this device's own)        |
| `sgrid`  | schedule | `grid`; `cells`: 1–168 of weekday × 100 + hour (Monday = 0); `clock` (0 clears) |
| `sactive`| schedule | `grid`: the week grid to make active                                      |
| `sgen`   | schedule | `from`, `to`: YYYYMMDD; `h1`, `h2`: hours (may wrap midnight); `replace`: regenerate ready hours. The ack's `msg` is the summary, parts separated by ` · ` |
| `snew`   | schedule | `name`, `color` (#rrggbb)                                                 |
| `scopy`  | schedule | `id`, `name`                                                              |
| `sclock` | schedule | `id`, `name`, `color`, `fill` (`""`, `"0"`, `"-1"` or a category id)      |
| `sdel`   | schedule | `id`: the clock (also leaves the week grids; cannot be undone)            |
| `sadd`   | schedule | `clock`, `after`: element id, 0 for the end                               |
| `sslot`  | schedule | `clock`, `rev` (from the `clock` query; refused if the clock changed), `id`, `slot`: the element's fields |
| `sdelslot`, `sdup` | schedule | `clock`, `ids`: 1–50 elements                                  |
| `smove`  | schedule | `clock`, `ids`, `before`: element id, 0 for the end                       |
| `sundo`  | schedule | –  (only the latest schedule change made from a browser, if this device made it and nothing has changed it since) |

The `d…` commands belong to the *Log* page. Aired hours cannot be edited, only waiting rows can be moved, replaced or
removed, locked hours and rows stay locked (they are released in the studio), and the hour is at most 366 days ahead.
They do what the *Generated days* view of the studio does.

`mode` with `confirm: false` is refused when the studio would ask for a confirmation too (*Settings → Appearance → Mode
change*); the state says so in advance in `modeGuard`, and the page then asks before it sends `confirm: true`.

The answer to `/api/cmd` only says the request arrived; the result of every command (`ok`, or the reason it was
refused) comes back in the signed state (`acks`).

## State

The browser asks once a second: `GET /api/state` with the headers `X-Eter-Dev`, `X-Eter-Ts`, `X-Eter-Sig` (a read
signature, valid for 60 s). Éter answers `{payload, sig}`:

```json
{"v":1,"ts":…,"seq":…,"station":"…","live":true,"state":"onair","auto":true,"mode":"auto","modeGuard":false,"warn":{"s":10,"p":1000,"c":"#e5383b","t":"#ffffff"},
 "hour":{"leftMs":…,"fix":{"at":"14:00:00","inMs":…,"title":…,"diffMs":…,"soft":false,"ok":true}},
 "dayMs":…,"players":[{"p":"A","title":…,"artist":…,"st":"playing","posMs":…,"durMs":…,"cueMs":…,"mixMs":…}],"health":{"missing":0,"db":true,"stream":{"on":1,"active":1,"error":false},"rec":true},
 "now":{"title":…,"artist":…,"player":"A","durMs":…,"posMs":…,"mixOutMs":…},
 "playlist":[…up to 60 rows…],"pl":{"n":…,"wait":…,"waitMs":…,"rev":"…"},"carts":[…up to 12 walls…],"cartsOn":[{"w":1,"s":4,"leftMs":…}],"devices":{"<id>":{"name":…,"rights":[…]}},
 "acks":[{"dev":"…","seq":…,"ok":true,"msg":"…"}],"search":{"<dev>":{"id":"…","items":[…]}}}
```

`state` is `onair`, `idle`, `offair` or `emergency`. `health.emergency` is there only during an emergency and holds the reason
as text. `emg` is there only if an emergency programme is set up: `on`, and while it plays, `title` and `artist`. `dayMs` is Éter's time of day in milliseconds. The times of a player are counted from the start of the file; `durMs` is where it ends
(its *Cue Out*), and `mixMs`, where the next item starts, is there only for the player on air. `pl` describes the whole playlist: `n` rows,
of them `wait` still to come in `waitMs`; `rev` changes when the rows change.

The browser shows it only if the signature verifies with the pinned `Epub`, `ts` is fresh and `seq` did not go
backwards; otherwise it shows *invalid or forged state* and disables the controls.

## Queries

What does not fit in the state is asked for separately: `POST /api/query {payload, sig}`, signed as `ETR1 query\n` + payload:

```json
{"v":1,"dev":"3fa9c1d2e8b0","id":"9f31c2aa","ts":1764841562001,"what":"lib","args":{"q":"","cat":0,"sort":"title","from":0}}
```

| `what` | Arguments | Answer |
|--------|-----------|--------|
| `rows` | `from`: position, counted from the first row of the state's `playlist` | up to 100 `rows`, and `n` |
| `cats` | – | `cats`: id, name, item count, colour |
| `hours` | `day`: YYYYMMDD, 0 for today | `day`, `today`, and `hours`: `key`, `name`, `st` (`past`, `air`, `none`, `short`, `ok`), row count `n`, length `ms`, `held` if locked |
| `hour` | `key`: YYYYMMDDHH | `rows`: `id`, `start`, `title`, `artist`, `kind`, `lenMs`, `st` (`done`, `playing`, `cued`, `pending`), `fixed`, `held`, `cc`; `ro` for an aired hour |
| `report` | `from`, `to`: YYYYMMDD, at most 92 days; `kind`: item type or empty; `q`: up to 100 characters; `offset` | up to 500 `rows` of the play log, newest first: start, kind, artist, title, length in ms, player, mode, end reason; `n` in total |
| `ads`  | `from`, `to`, `offset` | `sum` per campaign: name, client, scheduled, aired, total ms; up to 500 aired spots in `rows`: time, campaign, client, spot, ms; `n` |
| `lib`  | `q`: up to 100 characters, may be empty; `cat`: category id with its subcategories, 0 for all; `sort`: `"title"`, `"artist"` or `"new"`; `from` | up to 50 `items`, and `n`; or `busy: true` while Éter builds its index: ask again |

A query changes nothing, so it has no sequence number: it needs the *view* right, a time stamp within 60 s, and at most 120 are answered per
minute per device. The answer is `{payload, sig}`, signed as `ETR1 reply\n` + payload; its payload holds the `dev`, `id` and `what` of the
question and the result in `data`, and the page drops an answer that does not match its question.

`report` and `ads` need the *Reports* right as well (`reports` in the state's `rights`), given per device like the others.

`grid` and `clock` need the *Schedule* right (`schedule` in the state's `rights`).

| `what`  | `args` | answer |
|---|---|---|
| `grid`  | `grid`: id, 0 for the one valid today | `grid`, `current`, `active`, `grids`, `clocks` (`id`, `name`, `color`; `ext` for the external playlist), `cells` (weekday × 100 + hour → clock), `day`, `hour` (now, at the station), `undoBy` |
| `clock` | `id`: clock, 0 for the first | `id`, `name`, `color`, `fill`, `rev`, `slots` (all fields of each element, plus `row`: the texts the studio's table shows), `totalMs`, `injects`, `clocks`, `cats`, `groups`, `colors`, `undoBy` |

Element fields (as in `sslot`'s `slot`): `type` (`category`, `item`, `fill`, `note`, `ads`, `hooks`), `cat`, `item`, `count`, `upTo`, `own`, `fixed` (seconds in the hour, −1 none), `emin`, `emax`, `adg`, `back`, `note`, `sw`, `duck`, `in`, `out`, `align`, `tduck`, `fix` (`""`, `hard`, `soft`), `swin`, `searly`, `drop`, and for hook promos `hc`, `hl`, `hm`, `hp`, `hw`, `hs`, `hu`, `hi`, `hx`, `ho` (a positive number is a library item, a negative one a category). Category weights and injections are not sent back: saving leaves them as they are.

## HTTP

| Method | Path               | What                                                        |
|--------|--------------------|-------------------------------------------------------------|
| GET    | `/`                | the page (strict Content-Security-Policy, no inline script)  |
| GET    | `/app.js`, `/app.css`, `/eter-crypto.js` | the page's files, from Éter's resources |
| POST   | `/api/pair`        | pairing (10 attempts per minute per address)                 |
| GET    | `/api/pair-status` | pairing outcome, only for the pairing's own request          |
| POST   | `/api/cmd`         | a signed command                                             |
| POST   | `/api/query`       | a signed, read-only question                                  |
| GET    | `/api/state`       | the signed state (read signature needed)                     |

Every answer carries `Cache-Control: no-store`, `X-Content-Type-Options: nosniff`, `Referrer-Policy: no-referrer`,
`X-Frame-Options: DENY`; the page also `Content-Security-Policy: default-src 'none'; script-src 'self';
style-src 'self'; connect-src 'self'; img-src 'self'; frame-ancestors 'none'; base-uri 'none'; form-action 'none'`.
A request is refused when its `Host` is not an IP address, `localhost`, the computer's name or a name set in the
settings (421, against DNS rebinding), or when it has an `Origin` other than `http://<Host>` (403).

## Remote microphone

A second server (default port 8771) runs on its own thread and speaks HTTPS, because browsers give the microphone only to secure pages. It serves the
page `/mic`, the paths above, and:

| Method | Path            | What |
|--------|-----------------|------|
| POST   | `/api/mic/open` | `{dev, ts, nonce, sig}`, signature over `"ETR1 mic\n" + dev + "\n" + ts + "\n" + nonce`. The device needs the `mic` or `micself` right; `ts` within 60 s and later than the last accepted one. Answer: `{sid, sig, program}`, signed by Éter over `"ETR1 micopen\n" + nonce + "\n" + sid` |
| POST   | `/api/mic/up`   | audio: `u32` number of the first 20 ms unit, `u8` flags (1 = muted, 2 = wants the program), `u8` 0, `u16` round-trip time in ms, then 960 samples per unit (mono, 48 kHz, 16 bit, little-endian) |
| POST   | `/api/mic/ctl`  | `request`, `withdraw`, `finish` or `bye` |
| GET    | `/api/mic/down` | one long response of frames: `u8` type, `u32` length, content. 1 = program audio without the device's own voice, 2 = state (JSON, four times a second), 3 = the studio closed the connection |

The last three need the header `X-Eter-Mic: <sid>`. The session ends when no audio arrives for 4 s (on air: the configured time).

The sid and the audio are protected by TLS only. With Éter's own certificate the person accepts it once on the phone; *Settings → Remote microphone*
shows its SHA-256 fingerprint for comparison. The signatures of `open` let both sides recognise each other regardless of the certificate, and
opening a microphone without the studio is a signed command. With Tailscale the server listens on 127.0.0.1 only and `tailscale serve` does the TLS.


## Voice tracking

The same HTTPS server serves the page `/vt` when *Voice track from the browser* is on. `POST /api/vt/open` works like `/api/mic/open`, signed over
`"ETR1 vt\n" + dev + "\n" + ts + "\n" + nonce`; the device needs the `vt` right. Answer: `{sid, name, sig}`, signed over
`"ETR1 vtopen\n" + nonce + "\n" + sid`. The other requests carry the sid in the `X-Eter-Vt` header; it is valid for a day.

| Method | Path | Content |
|--------|------|---------|
| GET  | `/api/vt/hours` | the coming hours with a playlist: `{hours: [{key, day, hour, songs}]}` |
| GET  | `/api/vt/hour?key=` | the rows of an hour; `gap`: speech may go before this row; `tail`, `end`: where the downloadable end of the item begins and where the item ends (ms) |
| GET  | `/api/vt/audio?entry=&part=tail\|head` | the end or the beginning of an item, MP3, at its on-air level |
| POST | `/api/vt/up?id=&at=` | a part of a recording (mono, 16 bit, little-endian), at most 256 KB; answer `{have}`: the bytes received so far, -1 if it is already complete |
| POST | `/api/vt/finish` | `{id, from, to, fromTitle, toTitle, when, start, next, rate, sha}`: `start` is the start of the speech in the previous item (ms), `next` the start of the next item after that (ms, `null`: after the speech), `sha` the SHA-256 of the samples. Answer `{state, note}`: 0 waiting, 1 in the playlist, 2 rejected, 3 in the library |
| GET  | `/api/vt/mine` | the state of the device's recordings of the last two weeks |

## Studio side

- *Settings → Remote control (browser)*: on/off, port (8770) and address, allowed networks, extra host names, the
  addresses to open, devices with rights, block and delete, pairing, protection settings, log.
- *Disable all remote control now*: a button there, a *Tools* menu item and a keyboard shortcut (Ctrl+Shift+F12 by
  default); the server stops at once.
- Status bar: how many devices are active, the last remote command, and the *Remote live* switch. Live commands
  (`next`, `mode`, `auto`, `fixauto`, `cart`, `stop`) work only while it is on; it is off after every start of Éter.
- A remote `stop` plays a signal and shows a 5-second countdown with *Cancel* before it acts.
- Every remote command and every refusal goes into the error log (area *Távoli vezérlés*), and the settings page shows
  the last 50.
- On Windows the firewall asks once whether Éter may accept connections; allow it for private networks only.

## Rebuilding eter-crypto.js

```sh
npm install @noble/ed25519@3.2.0 @noble/hashes@2.4.0 esbuild@0.28.2
npx esbuild resources/remote/eter-crypto.src.js --bundle --format=iife --target=es2020 --outfile=eter-crypto.js
```

then put the licence header of the current file in front of it.
