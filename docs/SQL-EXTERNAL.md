# Writing to the Éter SQL server from external tools

With the external SQL server enabled (*Settings → SQL server*), Éter mirrors its local database into `eter_*` tables on
MySQL / MariaDB. Since 0.91.0 the mirror works in both directions: changes your own programs write to the writable tables
are taken over by the running Éter, with no restart.

## Which tables may be written

Library and scheduling tables (the column names are the same as in the local SQLite, see `src/db/schema.sql`):

`eter_categories`, `eter_items`, `eter_item_categories`, `eter_clocks`, `eter_clock_slots`, `eter_clock_slot_weights`,
`eter_clock_injects`, `eter_week_grids`, `eter_week_grid_periods`, `eter_week_grid`, `eter_grid_overrides`,
`eter_transitions`, `eter_saved_playlists`, `eter_saved_playlist_items`, `eter_cartwalls`, `eter_carts`,
`eter_timed_events`, `eter_ad_campaigns`, `eter_ad_campaign_spots`, `eter_ad_places`.

Read-only for external tools (Éter's live state; anything written there is overwritten or ignored):
`eter_playlists`, `eter_playlist_entries`, `eter_play_log`, `eter_web_requests`, `eter_settings`, `eter_online_meta`.

## How changes are detected

* Every writable table has an `eter_modified TIMESTAMP(6)` column that the server fills on INSERT and UPDATE
  (`DEFAULT CURRENT_TIMESTAMP(6) ON UPDATE CURRENT_TIMESTAMP(6)`). You do not set it. No triggers are needed.
* Éter polls it every few seconds (only the writer machine does) and applies new or changed rows.
* **Deletions** are found by comparing the key sets every 30 seconds. As a safety guard a table that is empty on the
  server, or one that would lose more than a quarter of its rows (and more than 25), is not treated as deleted.
* **Refresh now:** write any new value into `eter_meta` (`k = 'refresh_request'`, `v` = e.g. a timestamp). Éter then
  re-reads all writable tables and compares the keys at once. *Settings → SQL server → Refresh now* does the same.

## Rules

* **The server wins.** A row that differs from the local one is overwritten locally. Local edits that have not been
  uploaded yet are not overwritten: the pull waits until they are uploaded.
* Tables with a single `id` key get an `AUTO_INCREMENT` starting at 1 000 000 000, so inserts from outside do not collide
  with local ids. Columns you leave empty (`NULL`) get Éter's local defaults on insert; a `NULL` never overwrites a
  mandatory local column.
* Insert parents before children (a category before its items). A row with a broken reference is retried once and then
  skipped; the reason is in the error log.
* Éter stores text as UTF-8: use `utf8mb4` for the connection.
* Switch the pull off in *Settings → SQL server* ("take over changes made by external tools") if only Éter writes.
