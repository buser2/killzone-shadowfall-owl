> [!IMPORTANT]
> **No game files are included.** You need your own dump of Killzone Shadow Fall, version **01.81**.

## OWL 1.3

Frame generation now really generates frames, the shipped shader list is more than twice as big (fewer
stutters), the launcher checks more of your setup, and there are fixes for black screens, memory crashes and
a launcher window that stays black. (OWL 1.2.1 was never published on its own: its changes are in this release.)

### Frame generation
- **Frame generation adds its frames again** (DLSS and FSR 3.1; reports on RTX 4080 SUPER and RTX 5080).
  It was being skipped whenever HDR output was on, without saying so. Now frame generation wins: **HDR output
  is switched off while frame generation is on** (the launcher and the in-game menu say so) and comes back when
  you turn frame generation off. Measured on an RTX 4090: exactly 2 frames shown per game frame, with DLSS and
  with FSR 3.1. Real HDR together with frame generation is not there yet.
- **The frame rate limit counts the frames you see.** A limit of 120 with 2x frame generation runs the game
  at 60 and shows 120.
- **Frames generated: 2x, 3x or 4x** (launcher and in-game menu), for DLSS. Only GeForce RTX 50 cards offer more
  than 2x; on other cards it stays at 2x. **3x and 4x are untested**: no RTX 50 card was available.

### Shaders
- **A much fuller shipped shader list**: 8,464 shader variants and 10,501 pipelines (was 3,662 and 3,467), built
  from the lists many of you sent on GitHub, plus my own runs. Thank you! It means fewer stutters the first time a
  level shows something new. It is used on a new or cleared shader cache (the first start builds them once,
  about 1 minute on my RTX 4090). **If you already have a shader cache, OWL adds what is missing once, on the
  first start after the update** (about 30 seconds, with a progress bar); nothing in your cache is changed or
  removed, and the next start does nothing extra.
- A shader that came from a player's list is now rebuilt without being thrown away as "different".

### Launcher: Check my setup
- **Add-ons (DLC) check**: lists the add-ons it found and warns about an empty or missing folder, add-ons from
  another game or region, incomplete packs, or the same pack twice.
- **Languages of your copy**, each complete or incomplete, and a warning when the language saved in the launcher is
  not usable (OWL then picks another).
- **Windows virtual memory**: compares the free memory (RAM plus page file) with what the game needs. It is a
  warning only: Play always works.
- For a copy from another region than CUSA00190, it checks which of OWL's game features it can find and names
  any it can't. Tested on the US copy only.

### Launcher
- **A backup for when the launcher window stays black.** OWL can show the very same launcher page in your web
  browser instead. It opens by itself when the window can't be used, or you can double-click **OWL launcher in
  browser.bat** in your OWL folder, or turn on **Advanced > Launcher > Open this launcher in my web browser**.
  Close the browser tab to close the launcher. **Not tested on a PC where the window really stays black.**
- **Turn off overlays** (Graphics > Compatibility, off by default): starts the game, and only the game, without
  layers left behind by ReShade, RivaTuner or recording tools, which can cause a black screen. **It also
  switches off a ReShade you installed on purpose.** Not yet confirmed to fix any black screen on a real PC.

### Fixes
- **"Not enough memory" closes right after the shader warm-up** (issue #5, the "error 3"): when Windows refuses
  the game's memory, the game now waits 2 seconds and tries once more, and if it still fails it closes cleanly
  and the launcher explains in plain words what to do (turn on the automatically managed page file, close
  other programs). The game log now starts with a `Memory:` line with the numbers. This can't create memory
  a PC doesn't have.
- **Fewer "out of graphics memory" crashes on 8 GB cards while a level loads** (issue #18). Tested on an RTX 4090
  pretending to have 8 GB (chapter 2 now loads where it crashed before). **Not tested on a real 8 GB or AMD
  card.** Cards with 4 GB or less can still run out.
- **A clearer log line when the game is given a module path it can't read** (the "error 3" at launch seen
  through RecompLauncher). It helps find the cause; it is not a fix yet. If you see it, please send your game log.

### Known issues
- Bullet holes don't stay on walls: the impact debris shows, the lasting marks don't.
- EU copies (CUSA00002) may still close at the campaign start. If yours does, please send the game log
  (launcher **Logs** button).
- HDR output and frame generation can't be on together yet.

### Updating
Use the launcher's update button, or download the zip below and extract it over your OWL folder.
Your settings, saves and texture packs (the `user` folder) are kept.

### Virus scan
VirusTotal scan of the zip: https://www.virustotal.com/gui/file/b237eefbde8ebcc0e492516670360d1c1fcbc727b3e0771b77f1e9283d4aea89
