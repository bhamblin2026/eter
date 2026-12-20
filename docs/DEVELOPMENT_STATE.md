# WMRN development checkpoint

- Branch: `development/wmrn-broadcast-edition` in `bhamblin2026/eter`. Previous checkpoint: `a20eb95`. This commit extends its timing foundation and starts Milestone 2.
- Milestone 1: scheduler, imports, timed events, and Control Room resolve civil slots consistently. For America/New_York the first fall occurrence owns the slot. The spring gap generates no slot. The database retains one playlist per civil date and hour, so a separate second fall clock is unavailable. Existing stored recording cues remain available.
- Protected recordings bypass automatic segues, leading-silence trimming and silence-triggered cuts. Soft markers preserve the preceding queue, and the Control Room warns about protected and simultaneous fixed commitments. Due commitments held behind protected programming remain queued across hour boundaries during the run.
- Fixed timed events now commit the occurrence claim, queue entries and mode metadata in one SQLite transaction. A restart rebuilds starts from persisted pending entries. Resuming an interrupted recording at its previous position, persisting deferred scheduled markers across a crash, and making end-of-queue timed events transactional remain open.
- Milestone 2: right-click a Control Room hour separator and choose **Preview hour correction**. Select a filler category, tolerance and maximum imaging run. The bounded planner previews eligible combinations, parking or replacement and the before/after discrepancy. It preserves fixed commitments and evaluates the editable tail after the last one. It makes no changes, uses estimated transitions and treats the primary filler category as higher priority than a secondary assignment.
- Verified: C++20 timing and precision tests, a seven-day mixed-duration simulation, both New York DST fixtures against IANA data, and disposable SQLite checks of fixed-event claims, rollback, retry and integrity. Source reviewed with `git diff --check`. The Qt adapter test and application runtime remain unverified.
- Build: Cloud still lacks CMake, Qt6 development files and the project FFmpeg build. The Windows test script reuses existing UCRT64 build dependencies and the project FFmpeg cache. No workflow ran and no application artifact was built.
- Next: run the native Windows scheduling tests and an isolated protected-playout smoke test. Continue Milestone 2 with transition-aware corrections before fixed markers, then feed the preview into Milestone 3 snapshot and parking validation.

## Resume

```sh
git switch development/wmrn-broadcast-edition
git status -sb
mkdir -p build/schedule-check
c++ -std=c++20 -Isrc tests/schedule_timing.cpp -o build/schedule-check/timing
c++ -std=c++20 -Isrc tests/schedule_precision.cpp src/sched/PrecisionFill.cpp -o build/schedule-check/precision
build/schedule-check/timing && build/schedule-check/precision
```

For native verification, install the packages listed in the header of `scripts/build_windows.sh` in an isolated MSYS2 UCRT64 development environment. Run `sh scripts/verify_windows_scheduling.sh`. Use a disposable Windows account or VM and database, a null audio backend, and synthetic media for the existing `ETER_FIXCUT_TEST` and `ETER_ADJUST_TEST` fixtures and the protected-playout smoke test.
