# Éter for Stream Deck

Stream Deck plugin for the Éter playout: Next, Auto, Stop, FADE + GO, END and cartwall buttons over Éter's remote-control protocol.
User guide: [docs/stream-deck.md](../docs/stream-deck.md).

```sh
npm ci
npm run build          # bin/plugin.js
npx streamdeck link hu.eter.streamdeck.sdPlugin    # load it into the Stream Deck application for development
sh ../scripts/build_streamdeck.sh                  # ../build/hu.eter.streamdeck-<version>.streamDeckPlugin
```

Tests (need a running Éter with remote control on; the first prints a pairing code that the test reads):

```sh
ETER_RCTL_TEST=/tmp/rc ETER_RCTL_FILL=1 eter --backend null a.wav b.wav c.wav &
npm test -- /tmp/rc                 # protocol client
node test/plugin-test.mjs /tmp/rc   # the built plugin, with a stand-in Stream Deck application (needs a fresh Éter start)
```
