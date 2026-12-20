# WMRN development checkpoint

- Active directive **v3.0**. Branch `development/wmrn-broadcast-edition` in `bhamblin2026/eter`. Baseline for this batch `8284bcb`. Preserve native Éter layout, controls, preferences and accessibility.
- **Version capture** commits native queue edits, authenticated remote edits, scheduler generation, external log imports, queued fixed events, manual timing corrections and their affected-hour versions together. Existing approved repair/restore paths retain atomic history. Current and committed hours are guarded during regeneration. New remote clients send a session revision and receive a stale-edit error. Legacy clients use row/commit checks. Runtime housekeeping, external database mirroring and library-only item metadata edits do not create playlist versions.
- **As-played reconciliation** in Playback and the hour menu reads schema 33 evidence and exports CSV. It records stable log and entry IDs, scheduled/forecast and local timestamps, locally mixed duration, encoder counts at start, mode, source and revision/recovery relationships. Queue outcomes survive row deletion. Completion evidence excludes known zero-duration play. Forecast timestamps are estimates. Non-queue carts, microphones and standalone voice tracks remain in the original play log. Public reception requires independent evidence.
- **Ownership** has a portable lease and receiving-output simulation. It rejects expired and superseded fences and fails closed after loss of authority. Production failover still requires an authenticated independent authority with a durable linearizable generation, clock and audit history, plus a shared ingest/output gateway that enforces each grant, rejects stale frames or sessions and revokes the previous sender. The existing encoder feed and external streaming endpoints have no such integration. Unattended encoder recovery remains disabled.
- Verified portable C++20/UBSan broadcast workflow tests and disposable SQLite migration, concurrent-write, history rollback, duplicate completion and durable-outcome checks. The earlier 30-day simulation was outside this change’s verification. Full Qt compilation, native remote operations, audio-device checks and Windows protected playout are pending.
- Next: run the native Windows suite, then implement incremental preflight with persistent issue acknowledgement and resolution.

## Resume

```sh
git status -sb
mkdir -p build/schedule-check
c++ -std=c++20 -Wall -Wextra -Werror -pedantic -fsanitize=undefined -fno-sanitize-recover=all -Isrc tests/broadcast_workflows.cpp -o build/schedule-check/broadcast
build/schedule-check/broadcast
python3 tests/playlist_recovery_sql.py
```

On isolated Windows, run `powershell -NoProfile -File scripts/verify_windows_scheduling.ps1 -MsysRoot C:\msys64` from the development checkout. From MSYS2 UCRT64, the equivalent is `sh scripts/verify_windows_scheduling.sh`. Approve and install any missing packages listed in `scripts/build_windows.sh` plus MSYS2 `python` separately. Verification blocks package installation. The wrapper stores logs in `build/verification/`. Successful builds produce `build/win/eter.exe` and `build/Eter-0.99.2-win64.zip`. Fixtures use synthetic media, a disposable database and null audio.

## Upstream integration

The configured `origin` is the WMRN fork. The original project is `laczfy001/eter`. When integrating an approved upstream revision, fetch its exact branch or tag from `https://github.com/laczfy001/eter.git` without replacing `origin`. Record the reviewed SHA and compare from the merge base. Review changes in a separate integration branch or worktree, preserving the native UI and reconciling overlapping scheduling, database and playback changes. Run portable and Windows regressions with disposable media and databases before promoting the integration. Abort unresolved merges. Revert committed integration on the development branch and restore a verified database backup if a migration requires it. Production installation requires separate authorization.
