# Locks, log import and versions

All of this is in **Log → Playlist editor → Generated days**. Locks are also in the right-click menu of the control room playlist.

![Generated day with a locked hour, a locked item and a locked order](screenshots/locks-day.png)

## Locking

Select one or more rows and choose **Lock…** from the right-click menu, use the **⋯** menu of an hour, or the **Lock day…** button.

| What | What stays |
|---|---|
| **The selected items** | The items. Their place may change if other items are put around them. |
| **The order of the selected items** | The items and their order; nothing is put between them. |
| **The block** | Every item of the block, in order. |
| **The hour** | Everything in it. |
| **The whole day** | All its remaining hours. Hours that are not generated yet stay empty, and there is silence there unless you fill them. |

You can add a note. The lock shows who locked it and when: the current [user](users-and-workspaces.md), or the name of the computer.

What a lock does:

- **The scheduler** does not rebuild or overwrite a locked hour. If an hour only has locked items, the rest of it is rebuilt around them: they
  return close to their old time, and about as much new music is left out as their length.
- **Automatic adjustment before fixed points** does not swap or remove locked items. It may still add a song before the fixed point, because the
  alternative is silence.
- **Song requests** are placed after a locked hour and never inside a locked order.
- **Watched external playlists** do not replace hours that are locked or have locked items.

What it does not do:

- **A hard fixed point starts on time and may fade out a locked song.** If nothing may interrupt it, use a
  [protected programme](protected-programmes.md). A locked item that would not start before the point plays after it.
- Timed events still start in a locked hour.
- The operator can still skip, stop or load anything into a player.
- Transitions, notes and item properties can still be edited.
- An ad break cannot be locked by itself, because it follows its campaign. In a locked hour it stays where it is.

## Changing something locked

![The window that asks before changing a locked hour](screenshots/locks-unlock.png)

Moving, deleting, swapping, skipping or adding in a locked part asks first. Anyone who may edit the playlist can choose:

- **Unlock the hour** makes the change and removes the lock,
- **Change it now** makes the change; the part stays locked unless you clear the box,
- **Cancel**, the default.

The state before the change is saved among the versions, and the change is written to the log. Remote editors and the browser remote cannot change
locked parts: they get a message, and the studio can unlock them. Locking clears the undo steps made before it.

## Importing a log

**Import log…** reads the playlist of a day, or of some hours, from a file: CSV, TSV, other delimited text, JSON or extended M3U.

![First step: the file and its columns](screenshots/log-import-file.png)

1. Choose the file, the day and the hours. Only these hours change, and only those that have rows in the file.
2. Check what each column means. Éter recognises common column names in five languages. If the file comes regularly, save the columns as a
   **format**.
3. Choose how to find the items: by file name or path, by artist and title, or both. A file that is not in the library but can be read is added
   to it when you install the log. The path mapping of *Settings → External playlists* is used here too.

| Column | Values |
|---|---|
| **Start** | `18:02`, `18:02:30`, `6:02 PM`, or with a date: `2026-12-31 18:02:30` |
| **Fixed point** | `hard`, `soft`, `yes` or `x` (your general setting), or a time |
| **File** | full path, path relative to the log file, or file name |
| **Artist**, **Title** | text; `Artist - Title` in the title column works too |
| **Category** | used for files that are added to the library |
| **Length** | seconds or `m:ss`; only used if there are no start times |
| **Transition** | `in:out`, for example `cut:auto`; in: `auto`, `after`, `outro`, `cut`; out: `auto`, `after`, `intro` |
| **Never dropped** | `yes` |
| **Time stretching** | `no` turns it off for the item |
| **Lock** | `item` or `order` |
| **Note** | shown above the row |
| **Protected programme name** | rows with the same name, one after the other, become one protected programme |

- **Ad breaks**: a row with the title `AD BREAK` and no file marks the place of an ad break. The spots always come from your campaigns. A break
  without a marked place stays near its own time.
- **Without start times** (M3U, for example) the rows are placed one after the other from the first hour, by their length.
- In JSON a list of objects is expected; it may be grouped by hours.

**Save the day as CSV…** writes the current playlist of the day with all these columns. Use it as a sample for another program, or edit the file
and import it again.

### Comparing

![Second step: comparing the file with the current day](screenshots/log-import-compare.png)

Nothing has changed yet. The left side shows each hour, the current items next to the new ones. Clear the box of an hour that should stay. Locked
hours, and hours with locked items, only change if you ask for it.

The right side lists what to check:

- items that are not in the library: they are left out, or choose one yourself,
- disabled or expired items, and missing files: they are imported, but will not play,
- timed events at the time of a fixed point or during a protected programme,
- songs that come back sooner than your rule allows,
- hours that are more than a minute too short or too long.

**Install** changes all chosen hours in one step. In the current hour the playing and the loaded item stay. Other days and hours do not change.

## Versions

**Versions…** lists the earlier states of a day. Éter saves one:

- when the day has been generated completely for the first time,
- before importing a log, regenerating, changing something locked, and restoring,
- when you press **Save the current state as a version…**.

![Versions of a day](screenshots/log-versions.png)

Each hour shows how the saved state differs from the current one; **View item by item…** shows every row. Choose the hours and press
**Restore**. The current hour and past hours cannot be restored.

- A protected programme that is there now is taken out of a restored hour, and one from the saved state comes back.
- Ad breaks keep their current content. A break that has been deleted since comes back if its campaign is still active.
- Items that were deleted from the library since cannot come back; they are listed.
- Versions are kept for 30 days, and at most 60 automatic ones for each day.

## Good to know

- Locks and versions are stored in the database, so every computer that uses the same database sees them.
- Remote editors do not show locks, versions and log import yet.
- Lookup by cart number is planned for a later version.
