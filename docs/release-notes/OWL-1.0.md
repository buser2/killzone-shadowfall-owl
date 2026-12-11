**OWL 1.0**: the first release of Buser's fork of Lesca's Killzone Shadow Fall PC port.

> [!IMPORTANT]
> **No game files are included.** You need your own legally obtained copy of Killzone Shadow Fall,
> dumped from your own PS4 (version **01.81**, CUSA00190 tested). OWL is not affiliated with Sony
> Interactive Entertainment or Guerrilla Games.

### Install
1. Download **KillzoneShadowFall-OWL-1.0-windows.zip** below and unzip it anywhere outside "Program Files".
2. Open **Killzone Shadow Fall OWL.exe** and choose your dump's folder (the one holding `eboot.bin`).
3. Leave the graphics preset on **Auto**, or pick one, and press **PLAY**. **Insert** (or **R3 + L2**) opens the in-game menu.

### What's new compared with Lesca's v0.8.1
- **True 4K:** "Full resolution (DLAA)" draws the 3D scene at full output size with a correct HUD.
- **AI texture pack built on your PC** from your own game files (Quick / Balanced / Best), no playthrough needed.
- **HDR output**, **SMAA**, **NVIDIA Reflex**.
- **Graphics presets** (Auto, Low, Medium, High, Ultra, Custom) in the launcher and the in-game menu.
- **Bullet holes appear again**, and the one-frame **lighting flashes are fixed**.
- **Faster:** profile-guided build (about 10-13%) plus CPU speed fixes from BlackPope215's fork (about 17-22% in our tests).
- **Clearer launcher:** Display and Graphics pages, short help on every option, current setup on Home.
- The classic resolution patch (broken HUD counters, zoomed videos above 1080p) is retired.

Full details: [CHANGELOG-OWL.md](https://github.com/buser2/killzone-shadowfall-owl/blob/main/CHANGELOG-OWL.md).

### Known issues
- Faces can turn black in some scenes; sun rays, fire and some lights or shadows can look wrong (from the original port; planned for 1.1).
- Effects can appear a moment late the first time you reach an area while shaders compile.
- Tested on NVIDIA (RTX 4090) only so far: AMD and Intel reports are very welcome.

### Coming in 1.1
Sharper sun shadows and longer shadow distance, more quality options and a built-in benchmark,
a first-run setup and a Shadow Fall-styled launcher and in-game menu, controller-specific button
prompts, and fixes for the remaining visual bugs.

Found a bug? [Open an issue](https://github.com/buser2/killzone-shadowfall-owl/issues) with your
graphics card, driver and the session's folder from `user\logs\` (launcher **Logs** button).

Made by Buser with [Claude Code](https://claude.com/claude-code). Based on Lesca's port and the
projects credited in the README.
