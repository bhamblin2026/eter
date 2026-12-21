# Éter development

- WMRN engineering directive v3.0 and Remote Studio directives through v3.3.1 are active. Keep updated native Éter layout, Qt widgets, menus, themes, shortcuts, preferences and accessibility. Extend workflows through native controls and optional settings. Keep station branding optional and avoid replica interfaces.
- Present Manual | Live Assist | Auto in that order. Keep the compact, two-line NEXT/PLAY button and the existing theme, standby deck and shortcut information through upstream merges. Keep Remote Live authorization separate from operating mode.
- Follow native Éter studio hierarchy in the browser. Use bounded authoritative telemetry and authenticated, read-only preflight reporting.
- Reuse native remote permissions and revision-checked mutations. Require fresh signed state after reconnect and never replay uncertain transport commands. Keep production authority and encoder fencing separate.
- Use the upstream review and rollback procedure in [docs/DEVELOPMENT_STATE.md](docs/DEVELOPMENT_STATE.md). Keep the configured fork remote and review upstream changes in isolation.

- Read [docs/DEVELOPMENT_STATE.md](docs/DEVELOPMENT_STATE.md) and the WMRN section of [docs/ROADMAP.md](docs/ROADMAP.md) before exploring. Preserve existing upstream workflows and the fork's WMRN changes.
- Work in the verified WMRN fork on a dedicated development branch. Check Git status first and preserve existing edits. Keep work local unless separately authorized to publish or deploy.
- Finish one coherent milestone at a time. Use targeted reads, reuse existing code and build caches, and run the relevant regression checks. Use C++20 and Qt6, follow adjoining code conventions, and regenerate translations from the catalogs.
- Keep development disconnected from production playout, streaming, media, databases, synchronization, and emergency services. Use disposable databases and synthetic media. Preserve recording IDs and originals. Version and test additive schema changes and verify rollback or restoration.
- Only call a result verified at the level actually tested. Before stopping, record the baseline, checks, unresolved limitations, next objective, and minimal commands in the checkpoint. Commit coherent verified work locally.
