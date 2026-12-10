# omnotify

Per-app notification settings for [Omarchy](https://omarchy.org/).

Checkout on this machine: `~/dev/omnotify` (GitHub: [shkokii/omarchy-notification-settings](https://github.com/shkokii/omarchy-notification-settings)).

Lists installed apps (from `.desktop` launchers) plus anything in notification
history, and lets you choose for each one:

- Notifications on
- Mute for 1 hour
- Mute for 1 day
- Always mute

Also toggles Omarchy’s global silence (Do Not Disturb) and opens notification history.

## Why this exists

Omarchy today has global DND (`omarchy toggle notification silencing`) and an open core change for always-mute per app ([PR #18915](https://github.com/omacom/omarchy/pull/18915), [discussion #17100](https://github.com/omacom/omarchy/discussions/17100)). This app is the settings UI: it writes prefs that match that shape, and adds timed mutes.

Prefs are saved under `~/.local/state/omarchy/omnotify/prefs.json` and mirrored into `notifications/quiet.json` (`muted` / `muted_until`).

**Enforcement:** stock Omarchy does not mute per app yet ([PR #18915](https://github.com/omacom/omarchy/pull/18915)). If you use a cloned notifications plugin (Omarchy’s usual path), install the hook so mutes actually suppress toasts:

```bash
bin/install-shell-mute
```

Omnotify only writes prefs; the notifications plugin enforces them. **You can close the app** — mutes keep working. After installing the hook once, a shell restart (or `omarchy-shell shell reloadPlugins`) picks it up.

When `omarchy-notification-mute` is on `PATH`, the app also drives that CLI.

## Shortcuts

| Key | Action |
|-----|--------|
| ↑ ↓ | Move between apps |
| 1 | Notifications on |
| 2 | Mute for 1 hour |
| 3 | Mute for 1 day |
| 4 | Always mute |
| D | Toggle silence all |
| H | Open notification history |
| U | Unmute all apps |
| R | Refresh |
| / | Filter |
| ? | Shortcuts |
| Q | Quit |

## Build

```bash
bin/build
bin/test
cmake --install build --prefix ~/.local
```

Then open **Notification Settings** from the app launcher (`Super + Space`).

## License

MIT
