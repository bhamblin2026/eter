# Versions and rotation

A cart number can have several versions: three cuts of the same ad, a studio and a live take of a song. With rotation switched on, Éter chooses which one
plays. Without it, every row plays the version that was put into the playlist, exactly as before.

![Versions and rotation](screenshots/cart-rotation.png)

Open the window by right-clicking an item in the library or a row in the playlist (**Versions and rotation…**), from *Database → Manage numbers…*
(**Versions…**), or from the ad editor (**Rotation…**).

## Selection

| Mode | Which version plays |
|---|---|
| no rotation | the one in the playlist |
| in order | the next one after the last played, then from the start again |
| random | any of them |
| weighted | in proportion to the weights, spread out evenly |

*Never play the same one twice in a row* applies to the random and weighted modes. A version that is switched off, expired, not yet valid, outside its
dayparts or missing its file is left out. The window shows the next ten plays with the settings on the screen, before you save them.

## In the playlist

- A rotating row shows `⟳` and the number of the **expected** version. The version is decided when the row is loaded into a player; from then on the row
  shows `✓`. The play log and the reports contain the version that really played.
- If a version expires or is switched off while the row is waiting, the expected version changes by itself.
- Right-click → **Fix version** keeps one version in that row; **Back to rotation** undoes it.
- **Load by number**: `1204` rotates, `1204-2` always plays version 2.
- When you switch rotation on, Éter asks whether the rows already waiting should rotate too.

## If no version can play

| Setting | What happens |
|---|---|
| the row is skipped | the row is marked in advance; at its turn it is skipped with a warning and the next one plays |
| another number plays instead | a version of the given number |
| the most recently valid version plays | for songs and jingles; an expired ad is never played |

If only the files are missing (for example a network drive is offline), the usual handling of missing files applies.

## Elsewhere

- **Scheduler**: a rotating number is one candidate, however many versions it has. The time before a fixed point is filled using the lengths of the expected
  versions, by the same rule as before. A row that is cut at the fixed point keeps its version.
- **Ad campaigns**: versions of a rotating number count as one spot, and the rotation chooses between them. Without rotation the spots alternate as before.
- **Cartwall**: each press plays the next version.
- **Scheduled programmes** play exactly the items you gave them; they do not rotate.
- Renumbering takes the rotation along. The remote editor shows the versions, but rotation is set in the studio.
