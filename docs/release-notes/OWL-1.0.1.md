> [!IMPORTANT]
> **No game files are included.** You need your own dump of Killzone Shadow Fall, version **01.81**.

## OWL 1.0.1

A small fix release, from the first bug report ([#1](https://github.com/buser2/killzone-shadowfall-owl/issues/1)).

### Fixed
- **Incomplete game copies are now detected.** The launcher checks your game folder and warns
  when game files are missing, with the number and what to do. In #1 the copy lacked 34 texture
  files with very long names, most likely cut off by Windows' 260-character path limit while the
  game was being copied or extracted. The game kept retrying them, so the big outdoor areas
  stuttered and some textures never loaded.
- **Much smaller logs with a broken copy:** each missing file is now logged once instead of on
  every retry (that log was 100 MB).

**If the launcher shows the warning:** copy the game files again into a folder with a short path,
for example `C:\Games\KZ`, or extract them with a tool that supports long paths.

### Updating
Use the launcher's update button, or download the zip below and extract it over your OWL folder.
Your settings, saves and texture packs (the `user` folder) are kept.
