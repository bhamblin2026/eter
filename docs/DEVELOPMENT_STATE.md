# WMRN development checkpoint

- Active directive **v3.0 with v3.1 Remote Studio amendment**. Branch `development/wmrn-broadcast-edition` in `bhamblin2026/eter`. Baseline for this batch `e1960fa`. Preserve native Éter layout, controls, preferences and accessibility.
- **Version capture** commits native queue edits, authenticated remote edits, scheduler generation, external log imports, queued fixed events, manual timing corrections and their affected-hour versions together. Existing approved repair/restore paths retain atomic history. Current and committed hours are guarded during regeneration. New remote clients send a session revision and receive a stale-edit error. Legacy clients use row/commit checks. Runtime housekeeping, external database mirroring and library-only item metadata edits do not create playlist versions.
- **As-played reconciliation** in Playback and the hour menu reads schema 33 evidence and exports CSV. It records stable log and entry IDs, scheduled/forecast and local timestamps, locally mixed duration, encoder counts at start, mode, source and revision/recovery relationships. Queue outcomes survive row deletion. Completion evidence excludes known zero-duration play. Forecast timestamps are estimates. Non-queue carts, microphones and standalone voice tracks remain in the original play log. Public reception requires independent evidence.
- **Ownership** has a portable lease and receiving-output simulation. It rejects expired and superseded fences and fails closed after loss of authority. Production failover still requires an authenticated independent authority with a durable linearizable generation, clock and audit history, plus a shared ingest/output gateway that enforces each grant, rejects stale frames or sessions and revokes the previous sender. The existing encoder feed and external streaming endpoints have no such integration. Unattended encoder recovery remains disabled.
- Verified portable C++20/UBSan broadcast workflow tests and disposable SQLite migration, concurrent-write, history rollback, duplicate completion and durable-outcome checks. The earlier 30-day simulation was outside this change’s verification. Full Qt compilation, native remote operations, audio-device checks and Windows protected playout are pending.
- **Browser Remote Studio** uses challenge-bound signed state, monotonic snapshot expiry and station revisions for writes. Existing device pairing and live permissions remain in effect. Device-specific state, revoke control and native versioned browser edits extend the existing responsive console. Reconnect is bounded and suspended/offline pages require fresh state before controls return. Basic engineering status reports local playback, encoder connections, uptime, recovery hold and marker conflicts. Persistent accounts, privilege templates, incremental state deltas and preflight issue tracking remain open. See [Remote protocol](remote-control.md).
- **v3.1 checks**: deterministic browser connection tests and portable snapshot tests under UBSan passed. The isolated Chromium fixture passed signed sync, uncertain-command handling, offline recovery, server restart, page refresh and revocation. The native remote command suite is included in Windows verification. Native Qt, Safari/iOS and end-to-end hardware verification remain pending.
- Next: run native Windows verification, then add incremental broadcast preflight with persistent acknowledgements and remote read-only visibility.

## Resume

```sh
git status -sb
mkdir -p build/schedule-check
node tests/remote_connection.cjs
node tests/remote_browser.cjs  # Optional local Playwright and Chromium fixture
c++ -std=c++20 -Wall -Wextra -Werror -pedantic -fsanitize=undefined -Isrc tests/remote_snapshot.cpp -o build/schedule-check/remote-snapshot
build/schedule-check/remote-snapshot
```

On isolated Windows, run `powershell -NoProfile -File scripts/verify_windows_scheduling.ps1 -MsysRoot C:\msys64` from the development checkout. From MSYS2 UCRT64, the equivalent is `sh scripts/verify_windows_scheduling.sh`. Approve and install any missing packages listed in `scripts/build_windows.sh` plus MSYS2 `python` separately. Verification blocks package installation. The wrapper stores logs in `build/verification/`. Successful builds produce `build/win/eter.exe` and `build/Eter-0.99.2-win64.zip`. Fixtures use synthetic media, a disposable database and null audio.

## Upstream integration

The configured `origin` is the WMRN fork. The original project is `laczfy001/eter`. When integrating an approved upstream revision, fetch its exact branch or tag from `https://github.com/laczfy001/eter.git` without replacing `origin`. Record the reviewed SHA and compare from the merge base. Review changes in a separate integration branch or worktree, preserving the native UI and reconciling overlapping scheduling, database and playback changes. Run portable and Windows regressions with disposable media and databases before promoting the integration. Abort unresolved merges. Revert committed integration on the development branch and restore a verified database backup if a migration requires it. Production installation requires separate authorization.
