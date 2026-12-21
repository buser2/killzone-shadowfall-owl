> [!IMPORTANT]
> **No game files are included.** You need your own dump of Killzone Shadow Fall, version **01.81**.

## OWL 1.2.1

A small update with fixes for black screens and graphics-memory crashes, plus a backup way to open the
launcher. If OWL 1.2.0 works well for you, nothing here is urgent.

### Launcher
- **A backup for when the launcher window stays black.** On some PCs the launcher's own window opens
  but shows nothing. OWL can now show the very same launcher page in your web browser instead. It looks
  and works the same, including picking folders and files. It opens by itself when the window can't be
  used, and you can start it by hand in two ways:
  - Double-click **OWL launcher in browser.bat** in your OWL folder, or
  - turn on **Advanced > Launcher > Open this launcher in my web browser**.

  Close the browser tab to close the launcher. The page is only reachable from your own PC.
  Not tested yet on a PC where the window really stays black: if that's you, please tell us if it helps.
- **Turn off overlays** (Graphics > Compatibility, off by default). Programs like ReShade, RivaTuner and
  recording tools can leave a layer behind that makes the game start with a black screen. This switch starts
  the game, and only the game, without those layers. **Note:** it also switches off a ReShade you installed
  on purpose. **Check my setup** now mentions it when it finds such layers.

### Fixes
- **Fewer "out of graphics memory" crashes on 8 GB cards while a level loads.** The game used to keep
  piling up copy buffers in graphics memory during a level load; now it reuses the oldest one when memory
  gets tight. Tested on an RTX 4090 pretending to have 8 GB (chapter 2 now loads where it crashed before).
  **Not yet tested on a real 8 GB or AMD card**, so please report back. Cards with 4 GB or less can still
  run out.
- **A clearer error when the game is given a module path it can't read.** Instead of closing with a
  bare "error 3", the log now says which call it was and where it came from. This helps us find the cause;
  it is not a fix for it yet. If you see this, please send your game log (launcher **Logs** button).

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

### Virus scan
VirusTotal scan of the zip: https://www.virustotal.com/gui/file/1dd8f599b6e40497da64d7c9abe361f53b56f6e5b936303f40fe35e6355cde01
