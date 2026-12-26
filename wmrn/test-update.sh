#!/usr/bin/env bash
set -euo pipefail
root=$(git rev-parse --show-toplevel)
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
export GIT_CONFIG_GLOBAL=/dev/null GIT_CONFIG_NOSYSTEM=1 GIT_ALLOW_PROTOCOL=file
unset GIT_DIR GIT_WORK_TREE GIT_INDEX_FILE
cd "$tmp"
git init -q -b main
git config user.name Fixture
git config user.email test@example.invalid
cp "$root/schema.sql" .
echo base > shared
git add .
git commit -qm base
base=$(git rev-parse HEAD)
git remote add origin "$tmp"
git config "url.$tmp.insteadOf" https://github.com/laczfy001/eter.git
git switch -qc wmrn-development
mkdir wmrn
cp "$root"/wmrn/{history-v1.sql,test_history.py} wmrn/
sed "s/5b4293475bed8794d4b4cf86ef639307ebf6f758/$base/g" "$root/wmrn/prepare-update.sh" > wmrn/prepare-update.sh
echo local > shared
git add .
git commit -qm downstream
dev=$(git rev-parse HEAD)
check() {
  local rc=0
  bash wmrn/prepare-update.sh || rc=$?
  test "$rc" = "$1"
  test "$(git rev-parse HEAD)" = "$dev"
  test -z "$(git status --porcelain)"
  test "$(git branch --list 'wmrn/candidate-*' | wc -l)" -eq "$2"
}
check 0 0
for scenario in clean conflict protected broken; do
  git switch -q main
  git reset --hard "$base" >/dev/null
  case "$scenario" in
    clean) echo upstream > new-file ;;
    conflict) echo upstream > shared ;;
    protected) mkdir -p wmrn; echo change > wmrn/new ;;
    broken) echo 'INVALID SQL;' >> schema.sql ;;
  esac
  git add .
  git commit -qm "$scenario"
  tip=$(git rev-parse HEAD)
  git switch -q wmrn-development
  case "$scenario" in
    clean) check 0 1
      candidate="wmrn/candidate-${tip:0:12}-${dev:0:12}"
      test "$(git show -s --format=%P "$candidate")" = "$dev $tip"
      test "$(git show "$candidate:new-file")" = upstream
      test "$(git show "$candidate:shared")" = local ;;
    conflict) check 4 1 ;;
    protected) check 3 1 ;;
    broken) check 1 1 ;;
  esac
done
echo "All five update scenarios passed"
