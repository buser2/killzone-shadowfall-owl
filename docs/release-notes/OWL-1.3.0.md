> [!IMPORTANT]
> **No game files are included.** You need your own dump of Killzone Shadow Fall, version **01.81**.

## OWL 1.3

OWL is Jan's fork of Lesca's Killzone Shadow Fall PC port, which is the base of everything here (GPL-2.0, credits
kept). 1.3 is the big one: frame generation really adds frames now, the shader list that ships with OWL is more than twice as big, the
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
- **A much fuller shader list ships with OWL**: 9,433 shader variants and 12,156 pipelines (was 3,662 and 3,467),
  made from the lists 12 of you sent on GitHub, plus my own runs. Thank you! The goal is fewer waits for shaders to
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
- **One launcher.** The old separate launcher is gone: the new one covers everything it did (it is the window you
  already see), and a backup that opens in your browser exists for the rare PC where the window stays black.
- **A backup for when the launcher window stays black.** OWL can show the same launcher in your web browser. It
  opens by itself when the window can't be used, or double-click **OWL launcher in browser.bat** in your OWL folder,
  or turn on **Advanced > Launcher > Open this launcher in my web browser**. Close the tab to close the launcher.
  **Not tested on a PC where the window really stays black.**
- **Turn off overlays** (Graphics > Compatibility, off by default): starts the game, and only the game, without
  layers left behind by ReShade, RivaTuner or recording tools, which can cause a black screen. **It also switches
  off a ReShade you installed on purpose.** Not yet confirmed to fix a black screen on a real PC.

### More that is in 1.3
- **The start of a level stalls much less.** The first frame used to create its upload buffers on the spot. Same
  flights on my PC, 3 runs each: the worst frame at the start of chapter 2 went from **766-825 ms to 295-328 ms**,
  chapter 5 from **527-586 to 264-376 ms**. The rest of the flights did not change. Not measured on 8 GB cards,
  16 GB PCs, AMD or Intel.
- **Button prompts follow your pad:** DualSense, DualShock 4, Xbox, Nintendo (letters where Nintendo prints them),
  Steam pads (Xbox set) and keyboard. **Auto** picks by pad. The Controller page shows a picture of your pad (our own
  art). Checked with test stand-ins; not every real pad.
- **Choose where the shader cache and saves live** (Advanced > Storage): pick a folder on another drive; OWL copies
  your data, checks the copy, and only then switches.
- **Frame generation, two more fixes:** no more idle/live flip every 60 frames in menus at Unlimited, and a frame
  generation that makes no frames no longer halves the frame limit.
- **Low VRAM mode** also turns on by itself for real 2-3 GB cards (simulated only).
- **Up-to-date video code:** 38 upstream shadPS4 fixes were taken. All 9,274 earlier shader variants still rebuild
  the same, every shader passes the validator for NVIDIA, AMD and Intel profiles (9,120 each, none failed), and 8
  scripted game runs held 60 FPS. (Tested on NVIDIA in the game; AMD and Intel only through the validator.)
- **Launcher safety:** sturdier settings and save files, privacy for shared files, DLC folders with long paths.
- **A new launcher look** (with the old one one click away: *Classic view*). Same pages and settings.
- **Less shimmer with frame generation (issue #95):** the upscaler now gets the camera jitter back in its motion
  vectors. Measured on my RTX 4090 with DLSS: the unevenness of a camera turn with frame generation on went from
  0.027 to 0.002 and the shimmer of a still image from 1.57 to 0.89; with frame generation off nothing changed.
  Tested on NVIDIA only. Set `GOW3_VELOCITY_JITTER_FIX=0` to bring back the old behaviour.
- **Intel XeSS** as an upscaler choice (upscaling only; Intel's frame generation is DirectX 12 only). Intel's own
  `libxess.dll` ships in the zip, unmodified, with Intel's licence in `licenses\`. Auto never picks it; it is not
  tested on Intel Arc.
- **OWL settings inside the game's Options menu:** an *OWL* tab in the main-menu Settings and in the pause menu's
  Options, in the game's style. On by default; the launcher can turn it off.
- **Go back to OWL 1.2.0** (Advanced > Previous version): installs 1.2.0 in a new folder, copies your saves, and
  downloads only after you click *Download and install* (114.1 MB, checked against its SHA-256).
- **DualSense extras (all off by default):** adaptive triggers that follow the weapon, and the player lights showing
  your ammo or health. Checked with a connected DualSense over USB on my PC; Bluetooth and the Edge pad were not.
- **Experimental, off by default: third-person camera** (a launcher toggle on Controls). It switches on and
  engages in the game (checked in the log); other weapon classes, cutscenes, ziplines and the drone were not
  checked.
<!-- PENDING: complete controller prompts for every pad set (claude/13-pads2), after its own game check. -->
### Fixes
- **The video memory budget is no longer lost after quitting from the in-game menu** (Exit game, Apply and restart,
  or closing the Insert menu after a change): it used to fall back to Auto at the next launch.
- **A log line for the "error 3" at launch** (issue #19 and a RecompLauncher report): the game log now names the
  file the game asks for when it stops. This **does not fix** that crash (we couldn't reproduce it); it helps us
  find the cause. If it happens to you, please send your `game.log`.

### Known issues
- Not fixed in this release: some visual problems (see issues #116, #117 and #126), and issue #19.
- Bullet holes don't stay on walls. EU copies (CUSA00002) may still close at the campaign start.
- Not tested: AMD and Intel graphics cards, Windows 10, real 4 GB, 6 GB or 8 GB cards, RTX 50 frame generation, a DualSense over Bluetooth or the Edge pad, the third-person camera with other weapon classes, cutscenes, ziplines or the drone, the launcher .exe at a real 125 % screen scale, Steam Deck or Linux.

### How this release was tested, and what we fixed
All numbers are from one PC (GeForce RTX 4090, Ryzen 7 5800X3D, 32 GB RAM, Windows 11). Where a smaller PC was
**simulated**, it says so.
- **Frame generation:** root cause found (HDR output silently skipped it). Checked with DLSS 2x: about 1.98 frames
  shown per game frame, and the log says when HDR is switched off for it.
- **Shaders:** the list now comes from **12 player lists plus a full sweep of all 10 chapters**: **9,433 variants and
  12,156 pipelines** (1.2.0: 3,662 and 3,467). In a 115-second flight with an empty cache, compile waits went from
  **220 to 1** in chapter 2 and from **242 to 1** in chapter 5. A build test against the game files: 9,276
  identical (3 more with another descriptor guess), 0 differing, 0 failed. That means **fewer compile pauses**, not a smoother game: level-streaming
  hitches are a separate thing we are still investigating. Cost: a fresh cache is filled once (about 1 minute),
  and every start takes about 20 seconds more with **Precompile shaders at startup** on (it can be switched off,
  which costs about 10 very small waits, 36 ms each, in a chapter 5 flight).
- **Issue #5, "error 1450" / not enough memory:** reproduced with a tool that emulates a Windows memory limit. The
  cause was the shader warm-up holding up to 28 GB. Fixed with a memory check before the warm-up, memory that is
  taken as needed, and smaller upload buffers: peak need **17.7 to 15.0 GB at a 17 GB limit** (simulated). If Windows
  still says no, you get a plain message with click steps.
- **720p is back**, a cutscene bug was found and fixed, checked windowed and fullscreen.
- **Video memory:** card detection, greyed options with a one-line reason, and a budget the game honours.
  **Simulated** ~3.5 GB-free card: the slowest frames went from 73 to 18 ms. Chapters 8 to 10 measured at 59.7 FPS.
- **Low VRAM mode** (budget 3 GB or less, and real 2-3 GB cards on Auto): 9 simulated runs across chapters 2, 9 and
  10 down to a **2 GB** card, no out-of-memory in any (peak 1.5-1.8 GB); before, the same 3 GB and 2 GB cases ran out.
  The price: at 2 GB big walls and rocks look clearly softer; at 3 GB it is hard to tell.
- **Level start:** staging buffers filled during the loading screen: worst start frame 766-825 to 295-328 ms
  (chapter 2) and 527-586 to 264-376 ms (chapter 5), 3 runs each.
- **Settings:** the video memory budget survived quitting from the in-game menu after a one-line fix with a test
  that fails on the old code and passes on the new.
- **Create support file** (Check my setup): one zip for a GitHub issue, made on your PC only, with a preview, your
  Windows user name replaced, no saves or game files.
- **Launcher:** the add-on (DLC) check, and Check my setup shows CPU, RAM and free memory.
- **Issue #19:** looked at on 4 folder layouts, not reproduced; a log line was added to help find it.
- **Issue #95:** root cause found, parked (the gain would be 0 to 10 %).
- **Final check of the release zip**, from a fresh extraction with the real launcher: chapter 2 at 1080p held 60 FPS
  with errors.log clean, the second start recognised the seeded cache, and 720p ran at 60 FPS.

**Not tested:** real 4 GB, 6 GB and 8 GB cards (and real 2-3 GB cards), every real controller model, AMD and Intel graphics cards in the game (the shader validator was run for them), RTX 50 (3x and 4x), Windows 10,
8 GB of RAM, The Divide (issue #9), a PC where the launcher window really stays black, real HDR with frame
generation, other regions' game copies. **Not fixed:** #95, #116, #117, #126, and #19.

### Help make it smoother: share your shader list
Play a few chapters first, with some combat and cutscenes, then on the launcher's Home page find **Help make OWL
smoother** and press **Send on GitHub**: it opens a ready-made form where you drag the file in. **See what's sent** opens the exact file in Notepad before anything leaves your PC: only shader IDs, no
personal data, no game files. **AMD and Intel lists are especially welcome.**
Seeing a stutter? Attach your `game.log` and tell us the chapter. The log's shader wait counters tell a compile
pause from level streaming.

Thank you to everyone who sent a shader list: @mocha452, @riverrage, @MonoPhantom, @YacobMantle, @Mobeeuz, @IsamuDysonFCP, @J0hnMatrix, @TheMancini, @challengeriver and @akrasnobaev. And thank you to those whose logs and reports led to fixes in this release: @gitsjd (#5), @Kindrede-Lab (#14), @challengeriver (#18), @markusdev (#19, where the new log line should help us find the cause) and @akrasnobaev (#20). Thanks also to Lesca for the port this stands on.

### Updating
Use the launcher's update button, or download the zip below and extract it over your OWL folder.
Your settings, saves and texture packs (the `user` folder) are kept.

### Virus scan
VirusTotal scan of the zip: https://www.virustotal.com/gui/file/00bc755573564062738e87c22cd9a2a30216e41c99a6c1cba0fa140e293e2f8e
