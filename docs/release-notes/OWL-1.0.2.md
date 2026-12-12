> [!IMPORTANT]
> **No game files are included.** You need your own dump of Killzone Shadow Fall, version **01.81**.

## OWL 1.0.2

A small fix release, from bug report [#2](https://github.com/buser2/killzone-shadowfall-owl/issues/2).

### Fixed
- **The launcher no longer freezes when you click Browse.** On some PCs, choosing the game folder
  left the launcher stuck on a busy cursor. Windows' folder picker was opened from the wrong kind of
  thread, which hangs depending on what is installed (for example cloud-drive add-ons). It now gets a
  thread of its own. The same fix covers the online-play "choose/save host connection" dialogs.

### Reminder
OWL needs the game at **version 01.81** (the base game plus its 01.81 update). If your copy is v1.00,
the launcher asks for the update folder as well.

### Updating
Use the launcher's update button, or download the zip below and extract it over your OWL folder.
Your settings, saves and texture packs (the `user` folder) are kept.
