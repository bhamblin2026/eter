# Cart numbers

A cart number identifies an item permanently. It does not depend on the file name or on the internal id, and it stays when the audio is replaced. A
number can have versions: `1204-1`, `1204-2`. Everything works without numbers too; new items get none until you ask for it.

## Settings → Numbering

These settings are stored in the database of the station, so they are the same on every computer.

- **Form of the number**: as it is (`1204-2`), or with leading zeros, up to 7 digits and 3 for the version (`0001204-002`). Only the display changes.
- **Ranges**: which numbers belong to which types or categories. A category's own range comes before the range of its type.
  In an *automatic* range new items get the next free number when they are imported or recorded. A *blocked* range is never given out, for example
  because another system uses it.
- **Rules**: the number of a deleted item is held for 90 days (adjustable); a question if a number typed by hand is outside the range of the item.
- **Where it is shown on this computer**: playlist, players, cartwall. In the library, right-click the header to turn on the *Number* column.

A number with its version can belong to one item only. The database enforces this with a key, so two computers cannot give out the same number, even at
the same moment.

## Giving numbers

- By hand in the item editor or the ad editor, with *Next free*.
- **Database → Manage numbers… → Assign…** gives numbers to every item without one (or to the selected ones). It can take the number from the start of the
  file name, and can make items with the same artist and title versions of one number. You see the result before anything changes.

## Manage numbers

![Manage numbers](screenshots/cart-numbers.png)

| Tab | What it shows |
|---|---|
| Occupancy | a map and a list of each range: items, free numbers, reservations, numbers of deleted items, missing files |
| Conflicts | the same number and version on several items. This can only come from before 0.144.0 or from a program that writes the database directly |
| Without a number | what has no number yet |
| History | bulk operations, which can be undone for a year; items that have got another number since then do not change |

*Renumber…* moves the selected numbers, with all their versions, to a new place. *Reserve numbers…* keeps numbers for something, with a note.
*Import…* and *Export…* use a CSV file with the columns `number; version; artist; title; category; file`. When importing, an item is found by its path,
then by its file name, then by artist and title. An ambiguous line is left out and reported.

## Using numbers

- The library search accepts `1204`, `1204-2` and `0001204-002`.
- **Load by number** (Ctrl+G): type the number, then Enter puts it into the playlist after the loaded items; it can also go to a player or to the cartwall.
  Without a version, the first version that may play now is used, or the [rotation](cart-rotation.md) chooses if it is switched on.

Remote editors see the form of the numbers and the ranges, but ranges and bulk operations are changed in the studio.
