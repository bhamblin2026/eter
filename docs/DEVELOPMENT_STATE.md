# WMRN development checkpoint

- Branch: `development/wmrn-broadcast-edition`. Fork: `bhamblin2026/eter`. Baseline: `f63878e` from `feature/wmrn-broadcast-workflow`, which contains the classic Control Room work.
- Milestone 1, implemented: shared millisecond timing for cue points, mix points, and estimated overlaps. The Control Room reports queued time, projected next start, remaining time and carryover on hour separators. Rotation estimates account for fixed starts, carryover, and parked rows.
- Use the playlist recording context menu to opt into protection from automatic schedule skips and fixed-time cuts. The Control Room flags protected overlaps with hard markers. Startup cleanup preserves these queued recordings. The setting uses existing SQLite storage without a migration.
- Main code: `src/sched/ScheduleTiming.h`, `src/sched/Scheduler.cpp`, `src/db/Database.cpp`, and `src/ui/MainWindow{,Timing}.cpp`.
- Verified: standalone C++20 timing test with warnings as errors, including a simulated day crossing midnight. Disposable SQLite schema checks covered protected and unprotected startup cleanup, exact ID matching, retry, rollback on a forced delete failure, and integrity. `git diff --check` passed.
- Outstanding: full Qt build, native Windows playout and Control Room smoke tests. Cloud lacks CMake, Qt6 development files and the project's FFmpeg build. Daylight saving fall-back still has one database slot per date and local hour. Hour forecasts use estimated transitions. The protection option covers automatic queue cleanup, timing adjustments and fixed cuts. Ordinary segues, manual edits, and explicit schedule regeneration keep their existing behavior.
- Next: finish Milestone 1 with native fixed-marker protection and DST transition verification, including a repeated-hour storage decision. Then extend the existing filler and correction logic in Milestone 2.

## Resume

```sh
git switch development/wmrn-broadcast-edition
git status -sb
mkdir -p build
c++ -std=c++20 -Wall -Wextra -Werror -pedantic -Isrc tests/schedule_timing.cpp -o build/schedule-timing
./build/schedule-timing
```

For the Windows build use `scripts/build_windows.sh` in the project's MSYS2 UCRT64 environment. Run `ETER_FIXCUT_TEST` and `ETER_ADJUST_TEST` with disposable configuration and synthetic media. Check protection in an isolated Control Room before treating the integration as verified.
