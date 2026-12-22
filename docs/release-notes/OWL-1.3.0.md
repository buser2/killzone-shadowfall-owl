> [!IMPORTANT]
> **No game files are included.** You need your own dump of Killzone Shadow Fall, version **01.81**.

## OWL 1.3

Frame generation really adds frames now, the shader list that ships with OWL is more than twice as big, the
launcher knows more about your PC (video memory, add-ons, languages, Windows memory), and there are fixes for
memory crashes, black screens and a launcher window that stays black.

**Honest note first:** all of this was tested on one PC (GeForce RTX 4090, 32 GB RAM, Windows 11). Smaller PCs
were only *simulated* (a big card made to behave like a small one). Please tell us how it goes on yours.

### Frame generation
- **Frame generation adds its frames again** (DLSS and FSR 3.1; reports on RTX 4080 SUPER and RTX 5080). It was
  being skipped whenever HDR output was on, without saying so. Now frame generation wins: **HDR output is switched
  off while it is on** (the launcher and the in-game menu say so) and comes back when you turn it off. On my RTX 4090
  about 2 frames are shown per game frame. HDR together with frame generation is not possible yet.
- **The frame rate limit counts the frames you see.** A limit of 120 with 2x runs the game at 60 and shows 120.
- **Frames generated: 2x, 3x or 4x** (launcher and in-game menu), for DLSS. Only GeForce RTX 50 cards offer more
  than 2x. **3x and 4x are untested**: no RTX 50 card was available.

### Shaders
- **A much fuller shader list ships with OWL**: 9,274 shader variants and 11,977 pipelines (was 3,662 and 3,467),
  made from the lists 11 of you sent on GitHub, plus my own runs. Thank you! The goal is fewer waits for shaders to
  compile the first time a level shows something new.
- **First start after updating:** OWL adds what's missing to your shader cache once (about half a minute to a
  minute, with a progress bar). Nothing in your cache is changed or removed, and later starts don't repeat it.
- **Every start** takes about 20 seconds more with **Precompile shaders at startup** on (Advanced), because OWL
  prepares your shaders before the game opens. You can turn it off there if you'd rather skip the wait; the cost is a few small, brief waits (tens of milliseconds) when new things show up in a level.
- **On a PC with little free memory** the shader preparation is lighter or skipped (the launcher tells you), so
  the game can still start. Shaders then compile when needed.

### Memory
- **"Not enough memory" closes (issue #5, "error 3")**: the game no longer asks Windows for all of its memory at
  once when free memory is low, it takes it as it needs it. If Windows still says no, the game waits 2 seconds and
  tries again, and then closes cleanly with a message in plain words with the steps to fix it (turn on the
  automatically managed page file, close other programs). The shader preparation also keeps less in memory.
  On my test PC the peak need during a level load went from 17.7 to 15.0 GB at a 17 GB limit. **PCs with 8 GB of RAM
  are not supported**; 16 GB with the page file on automatic is what we suggest. Not tested on a real 16 GB PC.
- **Check my setup** shows your processor, RAM, free Windows virtual memory, and warns before you press Play if it
  looks too low. The game log now starts with a `Memory:` line with the numbers.

### Video memory and resolution
- **Video memory budget and greyed-out options.** The launcher reads your card's video memory and greys out options
  it probably can't handle, with the reason next to them. You can pick a smaller budget (Graphics page) if other
  programs use part of your card. The game keeps within the budget too. Tested only in simulation: a big card held
  to about 3.5 GB still played the first part of chapter 2 at 60 FPS (under 3 GB it fails). **No real 4 GB card has
  been tested**, and The Divide (issue #9) not yet.
- **Fewer "out of graphics memory" crashes on 8 GB cards while a level loads** (issue #18). Tested on an RTX 4090
  pretending to have 8 GB. **Not tested on a real 8 GB or AMD card.**
- **720p** in the Render resolution list: a speed option for weaker graphics cards (cutscenes fill the picture). It
  does **not** save video memory, and frame generation is off with it.

### Launcher
- **Check my setup** also shows an **add-ons (DLC) check** (what it found, and warnings for empty folders, add-ons
  from another game or region, incomplete or duplicate packs), the **languages of your copy** with a warning when
  the saved language isn't usable, and for a copy from another region it checks which of OWL's game features it can
  find (tested on the US copy only).
- **A backup for when the launcher window stays black.** OWL can show the same launcher in your web browser. It
  opens by itself when the window can't be used, or double-click **OWL launcher in browser.bat** in your OWL folder,
  or turn on **Advanced > Launcher > Open this launcher in my web browser**. Close the tab to close the launcher.
  **Not tested on a PC where the window really stays black.**
- **Turn off overlays** (Graphics > Compatibility, off by default): starts the game, and only the game, without
  layers left behind by ReShade, RivaTuner or recording tools, which can cause a black screen. **It also switches
  off a ReShade you installed on purpose.** Not yet confirmed to fix a black screen on a real PC.

### Fixes
- **A log line for the "error 3" at launch** (issue #19 and a RecompLauncher report): the game log now names the
  file the game asks for when it stops. This **does not fix** that crash (we couldn't reproduce it); it helps us
  find the cause. If it happens to you, please send your `game.log`.

### Known issues
- Not fixed in this release: some visual problems (see issues #95, #116, #117 and #126), and issue #19.
- Bullet holes don't stay on walls. EU copies (CUSA00002) may still close at the campaign start.
- Not tested: AMD and Intel graphics cards, Windows 10, real 4 GB, 6 GB or 8 GB cards, RTX 50 frame generation.

### Updating
Use the launcher's update button, or download the zip below and extract it over your OWL folder.
Your settings, saves and texture packs (the `user` folder) are kept.

### Virus scan
VirusTotal scan of the zip: https://www.virustotal.com/gui/file/SHA256
