# WMRN development checkpoint

- Active directive: **v3.0**. Branch: `development/wmrn-broadcast-edition` in `bhamblin2026/eter`. Previous checkpoint: `69af167`.
- Native Éter is the permanent interface. Keep its Qt shell, layouts, menus, controls, typography, spacing, themes, shortcuts, accessibility and user-selected options. The Control Room opens the native workspace. The former classic preset's guarded cue and transport actions are available in native menus.
- **Preview hour correction** supports explicit atomic filler, replacement and parking repairs, including restoration. Originals remain in the playlist as parked rows. Approval reruns the planner and checks the revision, media, eligibility, fixed deadlines, and loaded queue. A persistent proposal journal rejects repeat submissions even after restoration. One active repair batch per hour is supported. Operational order and committed identities are preserved. Transition timing remains estimated.
- **Playback → Broadcast preflight** uses the queue forecast for the next recording or 15-minute to seven-day horizons. It reports severity for media, cue, duration, repeat, coverage and marker conflicts. **Recovery assessment and journal** report exact or safe queue availability, reconciliation, emergency readiness or manual intervention. Missing/stale checkpoints never authorize a guessed seek. The incident journal retains the last 48 assessments. Exact and verified-next playback remain opt-in; standby, conditional and emergency choices hold while ownership is unverified. Encoder auto-start stays disabled after detected crashes.
- Verified: strict portable C++20/UBSan tests, 30-day scheduling simulation, and disposable SQLite combined apply, stale rejection, duplicate prevention, rollback and restoration. Full Qt application compilation and Windows protected-playout verification remain outstanding.
- Remaining: native verification, exact live transition recalculation, ownership integration for unattended recovery, and transactional end-of-queue timed-event claims. Next implementation target is durable approved playlist versions and full reconciliation of conflicting recovery history.

## Resume

```sh
git status -sb
mkdir -p build/schedule-check
c++ -std=c++20 -Wall -Wextra -Werror -pedantic -fsanitize=undefined -Isrc tests/schedule_precision.cpp src/sched/PrecisionFill.cpp -o build/schedule-check/precision
build/schedule-check/precision
python3 tests/playlist_recovery_sql.py
```

In isolated Windows MSYS2 UCRT64, install the packages in `scripts/build_windows.sh` plus MSYS2 `python` and run `sh scripts/verify_windows_scheduling.sh`. This builds the app and runs CTest, SQLite repair regression, and the two-process protected-playout fixture with the null backend. A successful build produces `build/win/eter.exe` and `build/Eter-0.99.2-win64.zip`.

## Upstream integration

The configured `origin` is the WMRN fork. The original project is `laczfy001/eter`. When integrating an approved upstream revision, fetch its exact branch or tag from `https://github.com/laczfy001/eter.git` without replacing `origin`. Record the reviewed SHA and compare from the merge base. Review changes in a separate integration branch or worktree, preserving the native UI and reconciling overlapping scheduling, database and playback changes. Run the portable and Windows regressions with disposable media and databases before promoting the integration. Abort an unresolved merge. For a committed integration, revert it on the development branch and restore a verified database backup if a migration requires it. Production installation requires separate authorization.
