> [!IMPORTANT]
> **No game files are included.** You need your own dump of Killzone Shadow Fall, version **01.81**.

## OWL 1.2

**Help make OWL smoother for everyone: share your shader list.** OWL ships a list of shaders it
builds before you play, but it doesn't cover every level yet. The first time you press Play, the
launcher asks whether it may prepare a list of the shader pipelines your game has built that OWL's
list doesn't have yet. If you say yes, the Home page shows how many you have, and **Send on GitHub**
prepares the file and opens a ready-made issue form: drag the file in and submit. The next release
builds those shaders ahead of time, so everyone gets fewer stutters.

- **See what's sent** opens the exact list in Notepad before anything leaves your PC: shader IDs and
  pipeline settings in hex, with no names, paths, personal data, game files or screenshots.
- Nothing is ever sent by itself. You can change your answer in Advanced, Maintenance.

### Launcher
- **Trophies page**: the trophy key, and every trophy by grade.
- **120 FPS** frame rate limit, between 60 and 144, as in the in-game menu (Insert).

### Controls
- **Aiming options**, separately for mouse and keyboard and for the controller.
- **Keypad keys** now show in the on-screen button prompts (KP8 and so on).
- **Prompts follow a rebind at once**, with no restart.

### Fixes
- A game language only counts as installed when its speech files are complete, so Auto language
  no longer picks an incomplete one (a likely cause of campaign crashes on some EU copies; not yet
  confirmed on an EU copy).
- The launcher reads the game version from the files when `param.sfo` disagrees, so there is no
  false "update needed" warning.
- Radeon RX 5000/6000: the Auto preset plays at native resolution.
- The Hong Kong / Asia release (CUSA00065) is accepted, as an untested region.
- Tidying: leftover God of War III options (texture fix, engine frame rate patch), unused developer
  switches and the old classic launcher window are gone.

### Known issues
- **Frame generation (DLSS and FSR 3.1) adds no frames yet**: it caps the game a little under half
  your refresh rate (58 FPS at 120 Hz), so it runs slower than with it off. Turn it off until the
  fix in OWL 1.3.
- Bullet holes don't stay on walls: the impact debris shows, the lasting marks don't. Being looked
  into for OWL 1.3.
- EU copies (CUSA00002) may still close at the campaign start. If yours does, please send the game
  log (launcher **Logs** button).

### Updating
Use the launcher's update button, or download the zip below and extract it over your OWL folder.
Your settings, saves and texture packs (the `user` folder) are kept.
