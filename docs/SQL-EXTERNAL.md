# Writing to the Éter SQL server from external tools

> **Server requirement:** MariaDB **10.5** or newer, or MySQL **8.0.13** or newer. Éter checks this when it connects and
> refuses an older server (for example MariaDB 10.1 from Ubuntu 18.04) with a clear message before it creates anything;
> see [SYSTEM-REQUIREMENTS.md](SYSTEM-REQUIREMENTS.md).

With the external SQL server enabled (*Settings → SQL server*), Éter mirrors its local database into `eter_*` tables on
MySQL / MariaDB. Since 0.91.0 the mirror works in both directions: changes your own programs write to the writable tables
are taken over by the running Éter, with no restart.

## Which tables may be written

Library and scheduling tables (the column names are the same as in the local SQLite, see `src/db/schema.sql`):

`eter_categories`, `eter_items`, `eter_item_categories`, `eter_clocks`, `eter_clock_slots`, `eter_clock_slot_weights`,
`eter_clock_injects`, `eter_week_grids`, `eter_week_grid_periods`, `eter_week_grid`, `eter_grid_overrides`,
`eter_transitions`, `eter_saved_playlists`, `eter_saved_playlist_items`, `eter_cartwalls`, `eter_carts`,
`eter_timed_events`, `eter_ad_campaigns`, `eter_ad_campaign_spots`, `eter_ad_groups`, `eter_ad_places`.

`ad_group_id` in `ad_campaigns`, `ad_places` and `clock_slots` is the block group (`ad_groups`); NULL is the default group. A campaign is only scheduled into
breaks of its own group.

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

# Server mode (0.105.0+): the server is the only database

With *Settings → SQL server → Operating mode → External server*, Éter uses the MariaDB / MySQL database directly; there
is no local SQLite file and no mirror. Everything above about `eter_*` tables applies only to the mirror (local) mode.

- **Table names have no prefix**: `items`, `categories`, `item_categories`, `clocks`, … – the same names and columns as
  in `schema.sql` (the MySQL form is `schema_mysql.sql`). Your scripts write them directly, in normal transactions.
- **Change detection**: triggers on the library and scheduling tables (the same list as the writable tables above,
  without the prefix) add a row to `change_log (id, tbl, row_id, origin, at)` for every change (`row_id` is the item id
  for `items` and `item_categories`, so Éter re-reads only those items). Éter tags its own connection
  (`SET @eter_client = '<id>'`), so rows with an empty `origin` – your scripts – are taken over within about 2 seconds.
  Changes are collected: while your script keeps writing, Éter waits for 2.5 s of quiet (at most 20 s) and applies them
  at once; more than 20 000 changed items are handled by reloading the library in the background.
  Rows of a transaction that commits later (with lower ids) are still picked up. The log is pruned after a day.
- **Without the TRIGGER privilege** (or when binary logging forbids triggers without `log_bin_trust_function_creators`),
  Éter adds a server-maintained `eter_mod TIMESTAMP(6) … ON UPDATE CURRENT_TIMESTAMP(6)` column to `items` and
  `item_categories` and checks it every 10 seconds (changes committed more than 5 minutes after they were made are
  missed in this mode); the small tables are compared with `CHECKSUM TABLE`. Granting TRIGGER is still recommended.
- **Text comparison is binary** (`utf8mb4_bin`), exactly like SQLite: `'Pop' <> 'pop'`.
- **Do not write** `playlists`, `playlist_entries`, `play_log`, `ad_plays`, `web_requests`, `settings`: they are the live
  state of the running playout and are kept in memory as well.
- **One writer**: `writer_lock` (one row, `client_id`, `client_name`, `heartbeat`) names the Éter installation that writes.
  Other Éter machines run read-only. Do not change this row from scripts.
- **Outage**: if the server drops out, the playout continues from the loaded playlist; play-log rows are queued on the
  playout machine and written in order when the server is back.
