> [!IMPORTANT]
> **No game files are included.** You need your own dump of Killzone Shadow Fall, version **01.81**.

## OWL 1.0.3

A follow-up fix for bug report [#2](https://github.com/buser2/killzone-shadowfall-owl/issues/2).

### Fixed
- **Browse no longer freezes in the launcher's classic window.** On PCs where the new launcher
  window can't open (usually because Microsoft's Edge WebView2 component is missing), the older
  classic window opens instead, and 1.0.2's fix didn't cover it. Both windows are fixed now.

### New
- **`user\launcher.log`:** the launcher now writes its own log, including why the classic window
  was used. Please attach it to launcher bug reports.

**Tip:** if you see the classic window (tabs along the top instead of a sidebar), installing
Microsoft's free **Edge WebView2 Runtime** brings up the new launcher.

### Updating
Use the launcher's update button, or download the zip below and extract it over your OWL folder.
Your settings, saves and texture packs (the `user` folder) are kept.
