#!/usr/bin/env bash
# Run with bash from a full Git 2.38+ clone. Never pushes, installs or deploys.
set -euo pipefail
cd "$(git rev-parse --show-toplevel)"
git fetch --no-tags origin refs/heads/wmrn-development
base=$(git rev-parse FETCH_HEAD)
git fetch --no-tags https://github.com/laczfy001/eter.git refs/heads/main
tip=$(git rev-parse FETCH_HEAD)
echo "Development: $base  Upstream: $tip"
git merge-base --is-ancestor 5b4293475bed8794d4b4cf86ef639307ebf6f758 "$tip" || exit 2
if git merge-base --is-ancestor "$tip" "$base"; then
  echo 'Already current; no candidate needed.'
  exit 0
fi
git log --oneline "$base..$tip"
git diff --stat "$base...$tip"
# Do not run tests supplied by an incoming update.
if ! git diff --quiet "$base...$tip" -- wmrn; then
  echo 'Incoming WMRN changes require manual review.' >&2
  exit 3
fi
tree=$(git merge-tree --write-tree "$base" "$tip") || { echo "$tree" >&2; exit 4; }
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
mkdir "$tmp/wmrn"
git show "$tree:schema.sql" > "$tmp/schema.sql"
for file in test_history.py history-v1.sql; do
  git show "$base:wmrn/$file" > "$tmp/wmrn/$file"
done
python3 -I "$tmp/wmrn/test_history.py" -v
name="wmrn/candidate-${tip:0:12}-${base:0:12}"
commit=$(git commit-tree "$tree" -p "$base" -p "$tip" -m "Rehearse upstream $tip on WMRN $base")
git branch "$name" "$commit"
echo "Local candidate: $name ($commit). Review changes and build before promotion."
