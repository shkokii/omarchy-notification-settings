# Shell mute support

Omnotify saves mute prefs under `~/.local/state/omarchy/omnotify/prefs.json`.
Omarchy’s stock notification daemon does not read that file yet
([PR #18915](https://github.com/omacom/omarchy/pull/18915)).

If you run a **cloned** notifications plugin (common on Omarchy), install the
hook so muted apps never toast:

```bash
bin/install-shell-mute
```

That patches `NotificationLogic.js` / `Service.qml` in each cloned
`omarchy.notifications` plugin under `~/.config/omarchy/plugins/`, then reloads
the shell. Omnotify can stay closed; the shell reads the prefs file on each
notification.
