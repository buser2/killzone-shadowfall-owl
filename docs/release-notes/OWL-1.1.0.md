> [!IMPORTANT]
> **No game files are included.** You need your own dump of Killzone Shadow Fall, version **01.81**.

## OWL 1.1

**First-run shader warm-up.** A new player's first start now builds about 3,300 shader pipelines
from their own game files before the first frame: about 45 seconds, once (measured on an RTX
card). Those are then ready when you reach them, instead of compiling while you play. No game data
ships with OWL, only a list of what to build and where it is in your files.

In the same stretch of the first level, a fresh install used to compile 452 pipelines while playing;
with the warm-up it compiled 41.

The warm-up only fills an empty shader cache. If you already have one from an earlier version, it
is left as it is. `GOW3_WARMUP_SEED=0` turns the warm-up off.

### DLC
- **DLC folders.** Add the folders with your own extracted add-ons in the launcher: map packs,
  co-op packs, skins and other unlocks. The game and DLC folders are only read.
- Multiplayer is still a beta. Don't open the Co-op (Intercept) tab: it doesn't work yet and closes
  the game.

### Controller
- **OWL stick aiming** (on by default). The right stick turns in step with how far you push it,
  like the mouse, with its own sensitivity (20-400%) and response curve. Off gives you the game's
  own stick curve.
- **Light strip** (DualSense / DualShock 4): the game's colours, your own colour, or off.
- **Fixed:** remaps to A / B / X / Y (South, East, West, North) or the back paddles were ignored.

### Menu
- **New tabs** in the Insert menu: Image, Sound, Mouse & keyboard and Controller.
- **Change key and controller-button bindings in game.** They apply at once and are the same
  settings the launcher uses.

### Photo mode
- **F8** turns on the free camera, freezes the world and hides the HUD. F8 again puts everything
  back.

### Sound
- **7.1 surround** for spatial sound on headphones: turn on Windows Sonic, Dolby Atmos for
  Headphones or DTS Headphone:X in Windows, then pick **Sound output > 7.1 surround**.

### Smoothness
- **Even frame pacing**: frames reach the screen on a steadier rhythm.
- **Loading screens are no longer frame-capped.**
- **Present mode**: Auto, VSync (FIFO), Mailbox or Immediate.

### Launcher
- **Check my setup**: game files, version and region, paths, driver, Vulkan, video memory, disk
  space and more, each problem with a fix in plain words.
- **Make bug report**: one zip with your logs, options and PC parts, without your Windows user
  name or PC name. Please attach it to bug reports.
- **Benchmark results** from your last session (play with the performance overlay on).
- **Auto-undo:** if the game fails right after you change options, the launcher offers to restore
  the last settings that worked.
- The AI texture pack in use now shows in **Current setup**.
- **RecompLauncher** can install and update OWL, pass it your game folders and start it from Big
  Picture.

### CPU
- **Intel hybrid CPUs** (12th gen and later): the graphics threads now get performance cores of
  their own.
- Windows efficiency mode is turned off for the game, and it runs with a 1 ms timer.
  `GOW3_POWER_TWEAKS=0` turns both off.

### Known limitations
- The warm-up covers what its recorded list holds. Other shaders, and the motion-vector and
  tessellation pipelines, still compile while you play.
- On-screen key icons can show the old key after you change a binding, until a restart.

### Updating
Use the launcher's update button, or download the zip below and extract it over your OWL folder.
Your settings, saves and texture packs (the `user` folder) are kept.

### Credits
- **Mevlock**: the shader warm-up is adapted from the first-run warm-up in
  [uncharted_pc](https://github.com/Mevlock/uncharted_pc-dev) (GPL-2.0-or-later).
- **tabnul**: the frame pacer follows the flip pacer in the
  [Shadow of the Colossus PC port](https://github.com/AjncSystem/ShadowOfTheColossus-PC) (GPL-2.0).
- **Marakesch**: the private multiplayer prototype, which the map pack mounting comes from.

### Virus scan
VirusTotal scan of the download link (0 of 93 engines flag it): https://www.virustotal.com/gui/url/29db50d9be63c1c5a87fd7d42538f2fb7ed3640620a180cad82bcaca01bf57e7

SHA-256 of the zip: `aa3ed1f454de981e841a1a712414e44be0b5f27e5aa8b41d02ff53aa374c086e`
