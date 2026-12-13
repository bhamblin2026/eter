#!/bin/sh
# Builds the Stream Deck plugin: build/hu.eter.streamdeck-<version>.streamDeckPlugin (double-click it, or drop it on the
# Stream Deck application, to install). Needs Node.js 20 or newer and npm.
set -e
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
mkdir -p "$ROOT/build"
cd "$ROOT/streamdeck"
npm ci --no-audit --no-fund
npm run build
VERSION="$(sed -n 's/.*"Version": *"\([0-9.]*\)".*/\1/p' hu.eter.streamdeck.sdPlugin/manifest.json | head -n 1)"
rm -f "$ROOT"/build/hu.eter.streamdeck*.streamDeckPlugin hu.eter.streamdeck.streamDeckPlugin
npx streamdeck pack hu.eter.streamdeck.sdPlugin --output "$ROOT/build" --force
mv "$ROOT/build/hu.eter.streamdeck.streamDeckPlugin" "$ROOT/build/hu.eter.streamdeck-$VERSION.streamDeckPlugin"
ls -la "$ROOT"/build/hu.eter.streamdeck-*.streamDeckPlugin
