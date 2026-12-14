> [!IMPORTANT]
> **No game files are included.** You need your own dump of Killzone Shadow Fall, version **01.81**.

## OWL 1.0.4

Fixes for bug reports [#2](https://github.com/buser2/killzone-shadowfall-owl/issues/2) and
[#5](https://github.com/buser2/killzone-shadowfall-owl/issues/5) and the requests in
[#3](https://github.com/buser2/killzone-shadowfall-owl/issues/3) and
[#4](https://github.com/buser2/killzone-shadowfall-owl/issues/4).

### Fixed
- **Black screen and "error 20" at start (#5).** Some PKG extractors leave a system file,
  `dlcldr.prx`, in the game folder. The game tried to load it and OWL stopped. OWL now hides it.
- **The new launcher window opens from a downloaded zip (#2).** Windows marks files unpacked from
  a downloaded zip as "from the internet", and that stopped the new launcher window from loading,
  so the classic window appeared. The launcher now clears that mark on its own files. If it still
  can't open the new window, `user\launcher.log` says exactly why.

### Improved
- **Faster mouse turning (#3).** The game ramps every turn up to speed, like a thumbstick; a quick
  flick lost part of its turn to that ramp. With the mouse, turns now start at full speed.
  Mouse sensitivity now goes up to 10 (was 4).
- **Music volume (#4).** The game's own Music slider stops at 50%. A new **Music** setting
  (launcher: Advanced > Game; in game: Insert menu) goes from 0% (off) to 100% (the game's own
  setting).
- **Update check:** the launcher warns when the 01.81 update was only partly copied into the game folder.
- **North American copies (CUSA00008)** are accepted like the other regions. Other regions than
  CUSA00190 are still untested: reports welcome.

### Updating
Use the launcher's update button, or download the zip below and extract it over your OWL folder.
Your settings, saves and texture packs (the `user` folder) are kept.
