# Users and workspaces

Everyone can work with their own interface. When you switch user, the pages, panels, colours and columns change with you. The broadcast,
the players and the playlist carry on. If a transition or a fixed point is due within 6 seconds, the switch waits for it.

It is off by default. Without it Éter works as before: one interface per computer.

## Turn it on

1. *Settings → Users*: tick **Workspaces per user**.
2. Decide what happens to the current interface: it becomes the station's default and the first user's, or only the first user's.
3. Give the first user a name. A PIN is optional.
4. Add the others with **New…** (they start from the station's workspace) or **Copy…** (they start from another user's).

This is a setting of the station, so it applies to every computer that uses the same database. The interface of another computer does not
change until somebody selects a user there.

## Switch user

Click the name in the header, then **Switch user…** (or Ctrl+Shift+F). If the user has a PIN, Éter asks for it.

A dot after the name means that the workspace has unsaved changes. Changes are not saved by themselves: use **Save changes** in the same
menu, or answer the question when you switch. **Back to the saved state** drops them.

One user can have several workspaces, for example *Morning show* and *Voice tracking*.

At startup a computer can use the last user, ask, or always show the station's workspace (*Settings → Users*). It never asks in automatic
mode, and the question never holds up the playout.

## What changes with the user

| Setting | By default decided by |
|---|---|
| Pages and their order | the user |
| Panel layout, saved layouts, clean or classic window | the user |
| Interface profile (Full, Simple, your own) | the user |
| Playlist view, columns, library tree, saved filters | the user |
| Colour scheme | the user |
| Font size | the user |
| Status colours | the station |
| Keyboard shortcuts | the station |
| Window position, screen, scaling | the computer |
| Audio devices, MIDI, streams | the computer |

*Settings → Station workspace* changes who decides in the first eight rows. If the station decides, the setting is the same for everyone.
When you change such a setting, Éter asks on closing the settings whether everyone should get it.

## Good to know

- The PIN protects a workspace from being changed by accident. It does not limit what a user can do; for that, use
  [sign-in and permissions](sign-in-and-permissions.md). A
  forgotten PIN can be deleted in *Settings → Users*; this is written to the error log.
- The workspaces are in the station's database, so they are in the backups too. With an SQL server they are the same on every computer.
  Computers that only read the database can save workspaces as well.
- Custom icon image files are not copied to other computers. The original icon shows there.
- Before the first workspace is loaded on a computer, its own interface is kept. *Settings → Users → Back to this computer's earlier
  interface* restores it.
- A workspace can be exported to a file and imported at another station (*Actions* under the list of workspaces).
