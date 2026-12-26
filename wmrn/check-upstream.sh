#!/usr/bin/env bash
set -euo pipefail
# Run from a full clone with Git 2.38+. No checkout, push or deployment.
git fetch --no-tags https://github.com/laczfy001/eter.git refs/heads/main
tip=$(git rev-parse FETCH_HEAD)
echo "Upstream: $tip"
git merge-base --is-ancestor 5b4293475bed8794d4b4cf86ef639307ebf6f758 "$tip" || { echo "Check upstream history or shallow clone"; exit 2; }
git log --oneline HEAD.."$tip"
git merge-tree --write-tree HEAD "$tip"
echo "Clean Git rehearsal only. Database migration, Windows build and playback tests still required."
