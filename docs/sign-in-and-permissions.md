# Sign-in, permissions and stations

## Sign-in

Éter can ask who is working before anything is changed. It is off by default, and nothing is limited then.

**Playout never needs a sign-in.** Automatic playout, timed events, MIDI, the mixing console, the browser remote and the remote editor work the same with
or without it. Remote devices have their own permissions.

### Turn it on

1. In *Settings → Users*, turn on **Workspaces per user** and add the [users](users-and-workspaces.md).
2. Select the user who will be the administrator, then tick **Signing in is needed to make changes** and give them a password.
3. Select the others one by one, and choose their role and password. Until then they can only watch.

![Sign-in window](screenshots/sign-in.png)

Passwords have at least 8 characters. Only a salted hash is stored, in the station's database. After five wrong passwords there is a 30-second wait.

**Keep me signed in on this computer** also works after a restart. Others are signed out after 30 minutes without input; this can be changed.
Without a signed-in user everything can be viewed: lists, pages, search and preview still work.

### Roles

![Roles and permissions](screenshots/roles.png)

*Roles and permissions…* changes what a role may do, and adds new roles. **Ask** means a confirmation and an entry in the log. The administrator can always
do everything, and at least one administrator remains.

The *Appearance* and *Tabs* pages of the settings are open to everyone, because they belong to the user's own interface.

### One-time permission

If someone tries something their role does not allow, a colleague who may do it can allow it with their own password. It is for that one action; in a
text or number field, until the field is left. The signed-in user does not change.

### Sign-in log

*Settings → Users → Sign-in log…* shows sign-ins, sign-outs, wrong passwords, permissions and changes of roles on this computer.

### Lost administrator password

Put an empty file named `disable-login.txt` in Éter's data folder (the exact path is shown under the settings) and restart. Signing in is turned off, and you
can set a new password. This also shows the limit of the feature: it protects against mistakes and unauthorised use of the interface, not against someone
who can open the files of the computer.

## Stations

*Settings → Stations*, or a double click on the station name next to the clock, lists the stations of this computer. Every station has its own database,
streams, users and settings, so nothing goes to the other station's stream by mistake.

- One station runs at a time. Changing it restarts Éter, and is not possible while something is playing.
- A new station starts with an empty library and the computer's current appearance and audio devices.
- Removing a station from the list keeps its files.
- To start a given station from a shortcut, use `eter --station <id>`. The id is the last part of the folder shown in the tooltip of the list.
