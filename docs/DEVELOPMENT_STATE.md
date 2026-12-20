# WMRN development checkpoint

- Branch: `development/wmrn-broadcast-edition` in `bhamblin2026/eter`. Previous checkpoint: `9b9cb26`.
- Recovery: the primary local playout stores a bounded, atomic sidecar beside its database. It records the active and next entry, queue revision and position, local media identity, automation mode, and pending or deferred fixed commitments. SQLite's event claims and playback statuses remain authoritative for completed entries and committed repairs. Unchanged idle checkpoints are skipped. Clean exits write a clean checkpoint.
- **Playback → Recovery after an unexpected shutdown** defaults to manual hold. Opt in to exact resume or exact resume with a verified next-recording fallback. Exact recovery consumes one automatic attempt, validates the revision and file, and waits for the decoder to confirm the seek. Crash startup suppresses encoder auto-start. Backup takeover and external SQL startup keep their existing paths. Interrupted live inputs and earlier outgoing decks are outside exact recovery.
- **Preview hour correction** now reports timing before, between and after hard and soft commitments. It carries projected delays downstream and preserves protected material and custom transition boundaries. The preview includes original and proposed sequences and flags missing media, disabled items, invalid duration, and possible or separately committed repeats.
- **Accept parking proposal** applies eligible parking-only windows or an eligible whole-hour proposal explicitly. The transaction verifies the captured revision, preserves active and cued entries, and records original positions. **Restore parked recordings** checks positions and a fresh revision. One active parking batch per hour is supported. Filler additions, replacements, and moves remain preview-only.
- Verified: strict C++20/UBSan tests for 30 simulated broadcast days, multiple timing windows, and recovery policy. Disposable SQLite regression passed for stale revisions, rollback, parked restoration, retained markers, and duplicate claims. No full application or Qt test build ran in Cloud.
- Remaining: run the Windows checkpoint and protected-playout fixture. Cross-hour fixed-entry moves still depend on the existing civil-hour storage. End-of-queue timed-event claims and stale orphan reconciliation without a matching checkpoint remain open. Next implementation target is transactional filler and replacement application with committed-queue and transition validation.

## Resume

```sh
git status -sb
mkdir -p build/schedule-check
c++ -std=c++20 -Wall -Wextra -Werror -pedantic -Isrc tests/schedule_precision.cpp src/sched/PrecisionFill.cpp -o build/schedule-check/precision
build/schedule-check/precision
python3 tests/playlist_recovery_sql.py
```

On isolated Windows, install the MSYS2 UCRT64 prerequisites in `scripts/build_windows.sh`, then run `sh scripts/verify_windows_scheduling.sh`. It validates prerequisites, builds Éter, runs CTest, and runs a two-process crash and resume fixture with synthetic WAVs, an isolated database and settings, and the null audio backend. If built, the Windows executable is `build/win/eter.exe` and the package is `build/Eter-0.99.2-win64.zip`. The native fixture does not verify Windows audio-device recovery.
