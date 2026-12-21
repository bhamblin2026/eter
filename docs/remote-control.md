# Remote control from a browser – design and protocol

Status: ETR1 envelope with challenge-bound snapshots (WMRN v3.1–v3.2). This document describes the implementation (`src/net/RemoteControl.*`,
`src/ui/MainWindowRemote.cpp`, `resources/remote/`).

## Goals and threat model

Editors and technicians control the playout from a PC browser, on the station network or from home through the
station's VPN: what is playing, the playlist, Next, Auto, the cartwall and Stop. Control only: no audio goes through it.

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
| read request | device | `"ETR1 read\n" + deviceId + "\n" + ts + "\n" + challenge` |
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
{"v":1,"dev":"3fa9c1d2e8b0","seq":1764841562001,"ts":1764841562001,"cmd":"next","args":{"_snapshot":{"epoch":"…","seq":42,"revision":"…"}}}
```

Éter accepts a command only if **all** of these hold, in this order (the first failure is the result):

1. `payload` is at most 4 KB of valid JSON with exactly these keys and types.
2. `dev` is a paired, not blocked device.
3. `sig` verifies with that device's key.
4. `|ts − now| ≤ 15 s` (configurable 5–60 s): late commands are dropped.
5. `seq > last seq` of that device (the browser uses `max(last + 1, now in ms)`); the last seq is stored, so a replay
   after a restart fails too.
6. The device has the right for the command, and for live commands the studio has *Remote live* on.
7. The snapshot was issued to this device in the current server epoch within the last six seconds (server monotonic time). Mutating commands must match the current queue and deck revision and consume the snapshot before execution.
8. The device is within its per-minute rate limit, and the command arguments and native queue rules authorize the operation. The table omits the universal `_snapshot` field.

| Command  | Right    | Arguments                                                               |
|----------|----------|-------------------------------------------------------------------------|
| `search` | view     | `q`: 1–100 characters; `id`: 1–32 letters/digits (echoed with the results) |
| `add`    | playlist | `item`: library item id; `where`: `"end"` or `"next"`                   |
| `move`   | playlist | `rows`: 1–50 playlist row ids; `where`: `"end"`, `"next"` or a row id    |
| `remove` | playlist | `rows`: 1–50 playlist row ids                                            |
| `park`, `restore` | playlist | `rows`: 1–50 eligible queued rows, with protected and fixed entries guarded |
| `undo`   | playlist | The device’s latest edit, if still current and at the head of the native undo history |
| `logout` | view     | Revoke this paired device on the station                                 |
| `next`   | live     | –                                                                        |
| `auto`   | live     | `on`: true/false                                                         |
| `cart`   | live     | `wall`: cartwall id; `slot`: 0–255                                       |
| `stop`   | stop     | –  (the studio hears a signal and has 5 s to cancel it)                  |

The answer to `/api/cmd` only says the request arrived; the result of every command (`ok`, or the reason it was
refused) comes back in the signed state (`acks`).

### Scheduler workspace

The existing live authorization gates the three-position `mode` command. Kind 0 is Manual, 1 is Live Assist and 2 is Auto. The older boolean `auto` command and saved setting values remain compatible.

Paired devices with playlist permission can request `schedule-hour`, `version-list`, `version-compare`, `correction-preview` and `report-hour`. The compact civil hour is `YYYYMMDDHH` in the station zone. Results are returned only in the requesting device’s signed `workspace` field. Reports and lists have explicit display bounds. The report CSV is generated by the shared native writer and downloaded on demand. Public reception remains unverified.

An approved `version-restore` or `correction-apply` must match that device’s latest corresponding preview. The host consumes the preview and rechecks the live playlist revision and native eligibility before committing. Corrections also rerun the native planner and compare all proposed moves and media metadata. Both changes apply to eligible future hours. After an unknown outcome, read the current playlist and request a new preview before acting again.

## State

The browser uses `GET /api/state` with `X-Eter-Dev`, `X-Eter-Ts`, `X-Eter-Sig` and `X-Eter-Challenge`. The challenge is a fresh base64url-encoded 16-byte browser value. Éter echoes it in the signed response. Foreground playback polls about once a second and idle polling uses three seconds. A suspended, hidden or offline page stops polling and resynchronizes on return. Requests time out and the browser uses jittered backoff with a retry limit. Éter answers `{payload, sig}`:

```json
{"v":1,"ts":…,"epoch":"…","seq":…,"revision":"…","challenge":"…","station":"…","live":true,"auto":true,
 "now":{"title":…,"artist":…,"player":"A","durMs":…,"posMs":…,"mixOutMs":…},
 "playlist":[…up to 60 rows…],"carts":[…up to 12 walls…],"devices":{"<id>":{"name":…,"rights":[…]}},
 "acks":[{"dev":"…","seq":…,"ok":true,"msg":"…"}],"search":{"<dev>":{"id":"…","items":[…]}}}
```

The browser verifies the pinned signature, the current challenge and an increasing sequence within the server epoch before enabling controls. A new epoch starts with a full snapshot. Rights, search results and acknowledgements are scoped to the requesting device. A lost acknowledgement leaves the command’s outcome uncertain. The browser never queues commands for later execution. Paired devices can refresh the served page to use this handshake without re-pairing.

The authenticated engineering view reports application uptime, local playback, encoder connection counts, recovery hold and marker conflicts. The studio also exposes the native clock offset, deck cue timing, bounded waveform summaries from the existing peak cache, and stereo deck measurements from the native meter update. These fields carry no audio streams. The authenticated preflight view reads the station journal and permits no remote acknowledgement. Connected encoders are technical evidence. Public reception and unverified ownership remain unknown. Keep Éter on an allowed private network. Where TLS is required, terminate it at an approved private gateway using trusted certificates and preserve the expected host and origin. Tailscale is optional. Existing pairing rights govern access.

## HTTP

| Method | Path               | What                                                        |
|--------|--------------------|-------------------------------------------------------------|
| GET    | `/`                | the page (strict Content-Security-Policy, no inline script)  |
| GET    | `/app.js`, `/connection.js`, `/app.css`, `/eter-crypto.js` | the page's files, from Éter's resources |
| GET    | `/studio.webmanifest`, `/studio-icon.png` | standalone app metadata and icon. Secure-context installation depends on browser support. No service worker is registered. |
| POST   | `/api/pair`        | pairing (10 attempts per minute per address)                 |
| GET    | `/api/pair-status` | pairing outcome, only for the pairing's own request          |
| POST   | `/api/cmd`         | a signed command                                             |
| GET    | `/api/state`       | the signed state (read signature needed)                     |

Every answer carries `Cache-Control: no-store`, `X-Content-Type-Options: nosniff`, `Referrer-Policy: no-referrer`,
`X-Frame-Options: DENY`; the page also `Content-Security-Policy: default-src 'none'; script-src 'self';
style-src 'self'; connect-src 'self'; img-src 'self'; manifest-src 'self'; frame-ancestors 'none'; base-uri 'none'; form-action 'none'`.
A request is refused when its `Host` is not an IP address, `localhost`, the computer's name or a name set in the
settings (421, against DNS rebinding), or when it has an `Origin` other than `http://<Host>` (403).

## Studio side

- *Settings → Remote control (browser)*: on/off, port (8770) and address, allowed networks, extra host names, the
  addresses to open, devices with rights, block and delete, pairing, protection settings, log.
- *Disable all remote control now*: a button there, a *Tools* menu item and a keyboard shortcut (Ctrl+Shift+F12 by
  default); the server stops at once.
- Status bar: how many devices are active, the last remote command, and the *Remote live* switch. Live commands
  (`next`, `auto`, `cart`, `stop`) work only while it is on; it is off after every start of Éter.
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
