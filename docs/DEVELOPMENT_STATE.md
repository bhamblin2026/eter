# WMRN development checkpoint

- Active directive: **v3.0**. Branch: `development/wmrn-broadcast-edition` in `bhamblin2026/eter`. Previous checkpoint: `4beaa69`. Preserve native Éter layouts, themes, controls, preferences and accessibility.
- **Playlist versions** runs from Playback or the hour context menu. Schema 32 records immutable, checksum-verified snapshots with parent, source, operator and timestamp. Approved repairs and reconciliation write versions atomically. Native undo-tracked edits record an observed before/after version. Operators can compare saved versions, pin up to six per hour, and configure unpinned retention. Restoration previews and rechecks the live revision and only changes fully pending, future, uncommitted programming. It preserves fixed/protected anchors and linked transitions. Existing timed claims, item metadata unrelated to the queue, remote edits outside undo tracking, and scheduler generation are outside version restoration.
- **Reconcile playout history** compares scheduled entries, deferred markers, checkpoint revision, recent repair and persistent as-played evidence. It classifies interrupted, missed, duplicate or uncertain events. Only a single confirmed completion matching the durable entry, recording and fixed offset can be approved. The transaction marks the pending entry completed without launching audio. Local as-played context survives queue-row cleanup and records the civil slot, latest saved version, log times/mode and recovery relationship. Logged local elapsed time does not establish encoder transmission or public reception.
- Startup cleanup preserves the interrupted hour and open local events until checkpoint revision validation. Legacy evidence with no durable context cannot approve completion. Existing manual recovery, exact-position validation, and crash encoder hold remain in place.
- Backup heartbeat loss no longer triggers automatic takeover. Manual takeover still requires operator confirmation, and the takeover starts with encoders held. Automatic operation needs an authenticated independent authority, a durable committed epoch, and a fencing token enforced by the shared broadcast output.
- Verified: portable C++20/UBSan and established 30-day fixture, with ownership and reconciliation cases. Disposable SQLite tests covered v31→v32 migration, version/retention integrity, concurrent stale changes, interrupted restoration rollback, recovery startup retention, durable event IDs, and duplicate completion rejection. Bash scripts passed syntax checks. Full Qt compilation, PowerShell execution and Windows protected playout remain outstanding.
- Next: native Windows verification, then broader transactional version capture for remote/generated edits and independently enforced ownership.

## Resume

```sh
git status -sb
mkdir -p build/schedule-check
c++ -std=c++20 -Wall -Wextra -Werror -pedantic -fsanitize=undefined -Isrc tests/schedule_precision.cpp src/sched/PrecisionFill.cpp -o build/schedule-check/precision
build/schedule-check/precision
python3 tests/playlist_recovery_sql.py
```

On isolated Windows, run `powershell -NoProfile -File scripts/verify_windows_scheduling.ps1 -MsysRoot C:\msys64` from the development checkout. From MSYS2 UCRT64, the equivalent is `sh scripts/verify_windows_scheduling.sh`. Approve and install any missing packages listed in `scripts/build_windows.sh` plus MSYS2 `python` separately. Verification blocks package installation. The wrapper stores logs in `build/verification/`. Successful builds produce `build/win/eter.exe` and `build/Eter-0.99.2-win64.zip`. Fixtures use synthetic media, a disposable database and null audio.

## Upstream integration

The configured `origin` is the WMRN fork. The original project is `laczfy001/eter`. When integrating an approved upstream revision, fetch its exact branch or tag from `https://github.com/laczfy001/eter.git` without replacing `origin`. Record the reviewed SHA and compare from the merge base. Review changes in a separate integration branch or worktree, preserving the native UI and reconciling overlapping scheduling, database and playback changes. Run portable and Windows regressions with disposable media and databases before promoting the integration. Abort unresolved merges. Revert committed integration on the development branch and restore a verified database backup if a migration requires it. Production installation requires separate authorization.
