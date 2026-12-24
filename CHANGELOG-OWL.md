# OWL fork changelog

OWL, by Buser, is a fork of [lesca-191204/killzone-shadowfall-pc](https://github.com/lesca-191204/killzone-shadowfall-pc)
v0.8.1 (GPL-2.0). All original credits and the licence stay. No game files are included or needed
to build.

## OWL 1.3.0 (2026-12-22)

Not tested (nobody has run these on real hardware): a PC where the launcher window really stays black, a real
4 GB, 6 GB or 8 GB graphics card, an AMD or Intel card, an RTX 50 card (3x and 4x frames generated), real HDR
together with frame generation, Windows 10, a PC with 8 GB of RAM (not supported), The Divide. Everything
measured here was measured on one PC (RTX 4090, 32 GB RAM, Windows 11); smaller PCs were simulated.

- Game: **OWL's settings inside the game's own Options menu** (an *OWL* tab in the main-menu Settings and in the
  pause menu's Options, drawn in the game's style). Every launcher setting that can change while playing has a page
  there; changes are live and saved to settings.ini with every other key kept. **On by default**; the launcher's
  *OWL tab in the game's Options* switch turns it off. Checked in the game from the main menu Settings; the pause
  menu is covered by the final QA of this release.
- Launcher: **Go back to OWL 1.2.0** (Advanced > Previous version, both looks, EN/ES). It installs 1.2.0 in a NEW
  folder next to this one (this folder is not changed), copies saves, backups, screenshots and trophy progress, and
  keeps your 1.2.0 settings from before the update. It shows the exact file (KillzoneShadowFall-OWL-1.2.0-windows.zip,
  114.1 MB, checked against its SHA-256) and downloads nothing until you click *Download and install*; or pick a zip
  you already have.
- Upscaler: **Intel XeSS works out of the box.** The zip ships Intel's own `libxess.dll` (from the XeSS SDK
  3.0.2, XeSS super resolution 2.0.2.68, signed by Intel, unmodified) in `bin\`, with Intel's licence and
  third-party notices in `licenses\` (`LICENSE-XeSS.txt`, `XeSS-third-party-programs.txt`). "Intel XeSS" in
  the launcher's upscaler list is no longer greyed out; it still is, with the reason, when the file is
  missing, cut short, or Microsoft's Visual C++ Redistributable (x64), which Intel's DLL needs, is not
  installed. On an Intel Arc card the help suggests trying XeSS; Auto's pick does not change (XeSS is not
  tested on Arc). No XeSS frame generation: Intel's SDK has it for DirectX 12 only (OWL runs on Vulkan).
  Unit tests in `tests/test_xess.py`; design and licence notes in `owl-tools/research/XESS-DESIGN.md`.
- Game: **the start of a level no longer stalls as long** (F2). The first frame of gameplay created the upload
  (staging) buffers on the spot; they are now filled during the loading screen. Same flights on an RTX 4090 +
  Ryzen 7 5800X3D, 1080p, 3 runs each: worst frame at the start of chapter 2 **766-825 ms before, 295-328 ms after**;
  chapter 5 **527-586 ms before, 264-376 ms after**; staging creation time 437-658 ms before, 74-143 ms after. The
  stream copies (F3a) are split across the copy threads from 1 MiB, which halves their share of the GPU thread
  (about 2.4 % to 1.4 %). The rest of the flights is unchanged within noise. Not measured: 8 GB cards, 16 GB RAM
  PCs, AMD/Intel, weaker CPUs. Later: 64 MiB prewarm blocks for the large first-frame copies and the buffer
  arena in 16 MiB slabs.
- Game: frame generation no longer flips between idle and live every 60 frames in menus at an Unlimited FPS
  limit, and frame generation that makes no frames no longer halves the FPS limit.
- Game: **Low VRAM mode also applies on Auto for real 2-3 GB cards** (GOW3_LOW_VRAM_MODE=off means off); the
  texture cache counts what a reduced image keeps on the device. Simulated cards only.
- Game + launcher: **button prompts follow the pad you use.** Automatic picks by pad family (DualShock 4 = the game's own
  PS4 icons, DualSense = the DualSense look, Switch and Switch 2 pads = Nintendo letters with A/B and X/Y where a
  Nintendo pad prints them, Xbox, Steam Controller/Deck and other pads = the Xbox set). You can also force
  Keyboard and mouse, PS4, Xbox, DualSense or Nintendo (launcher Controller page; in game Controls). All the PC art
  is drawn by OWL in code (no copied images, no logos). Checked in game in every set: the main menu legend and
  tabs, Options and its Controller tab, and the pause menu and its tabs. Also drawn now: the menus' small touchpad
  image, the arrow keys as arrows on the keyboard, and the HUD's stick hints (not yet seen in game: the chapter 2
  save shows none). A screen keeps the icons it was opened with until it is opened again after switching sets.
  The Controller page shows a picture of your pad (our own vector art) and lights the button of the binding you
  point at. Not tested: the touchpad-swipe tutorial hints and most real pads; checked with test stand-ins, unit tests
  and in-game screenshots of every set.
- Launcher: hardening of the settings files, saves, privacy of shared files and DLC folders with long paths; the
  shader warm-up note.
- Game: **shadPS4 catch-up (safe set)**: 38 upstream video-core fixes (29 shader recompiler fixes, 5 command
  processor/queue fixes, 4 buffer and sparse-memory fixes). Gates: all 9,274 shipped variants still rebuild with the
  same identity (9,274 of 9,274 keys match), every module passes spirv-val for an NVIDIA, an AMD and an Intel profile
  (9,120 modules each, 0 failed), and 8 scripted game runs (chapters 2 and 8, 1080p and 720p) held 60 FPS with no
  new error lines. The batch that changes shader output (B3) is not in this release.
- Fixed: the launcher's video memory budget was lost after quitting from the in-game menu (Exit game, Apply and
  restart, closing the Insert menu after a change): the game's save of its settings left it out, so the next
  launch used Auto.
- DualSense (all optional, defaults unchanged): **adaptive triggers can follow the weapon in your hands.**
  Launcher Controller > DualSense and in-game Controls > Trigger feel: "Even (every weapon)" (as before) or
  "Per weapon". Per weapon gives single-shot guns (pistol, sniper) a short break, shotguns and launchers a
  heavy wall, automatics a light pull that buzzes in step with the shots while you fire, beams a soft
  buzz, and L2 a light pull for aiming; the Adaptive triggers level (Light/Medium/Strong) scales all of
  it, Off turns everything off. The weapon is read when you fire (a read-only hook on the game's shot,
  player shots only, found by signature; nothing the game does is changed): its class name, weapon id,
  magazine and charge time pick the feel, and the first pulls learn single shot or automatic. Keys
  `adaptive_trigger_style` (even/weapon), env `GOW3_ADAPTIVE_TRIGGER_STYLE`.
- DualSense: **the five player lights under the touchpad can show the magazine or your health** (Player
  number / Ammo / Health; key `player_lights`, env `GOW3_PLAYER_LIGHTS`, default Player number = unchanged).
  Health uses the game's own light-bar gauge (green at full health, red when low; the PS4 game already
  drives the light bar from health). The player number comes back when you switch to it and when the game
  closes. `GOW3_DUALSENSE_LOG=1` prints every DualSense packet. Trigger modes after Nielk1's
  TriggerEffectGenerator (MIT), player-light bits after SDL (zlib). Unit test `tests/test_pad_weapon.c`;
  research in `owl-tools/research/DUALSENSE-DEEP.md`.

- Upscaler: **motion vectors now include the camera jitter** (#95). Killzone's velocity buffer leaves out
  the current frame's sub-pixel jitter; OWL now adds it back before the upscaler reads it. Measured with
  DLSS (performance) on an RTX 4090, scripted camera turns, 5-10 recorded takes per setting, medians,
  lower is better: with frame generation on, the unevenness of the turn went from 0.027 to 0.002 and the
  shimmer of a still image from 1.57 to 0.89; with frame generation off no difference was measured
  (0.027 vs 0.029 and 1.30 vs 1.32). Tested on NVIDIA only. GOW3_VELOCITY_JITTER_FIX=0 brings back the old
  behaviour.

- Launcher + game: **choose where the shader cache and the saves live** (Advanced > Storage). Pick a folder on another drive; OWL makes its own sub-folder in it (OWL-shader-cache / OWL-saves), copies your data, checks the copy and only then switches. The old folder is never deleted; a half-done move can be resumed; network folders, game folders and paths the game cannot read are refused; an unplugged drive falls back to the default folder with a visible warning. Nothing changes unless you choose a folder. Saves folder = saves, backups, screenshots, trophy progress.

- Launcher: **Check my setup > Create support file.** One click builds ONE zip (OWL-support-DATE-TIME.zip, on the
  Desktop or in the OWL folder, and opens that folder) with the logs of the last two runs (last 5 MB of each),
  settings.ini, launcher.json, the Check my setup report, the shader cache status and a MANIFEST.txt, for the
  GitHub issue. "See what's sent" opens the exact files first. Made on your PC only, never sent by OWL; your
  Windows user name and PC name read <user> and <pc>; no saves, screenshots, game files or trophy key.
- Game: **the pipeline warm-up no longer eats the memory the game needs afterwards** (issue #5: GTX 1070, 16 GB
  RAM, "cannot create 5632 MiB of guest memory (error 1450)" right after the shader build). The warm-up kept
  every pipeline it built alive in the driver: with the shipped list (10,216 pipelines) that was up to 28 GiB
  of commit on the test PC (private bytes; the "peak process memory" line only shows the working set). Now it
  reads free commit and RAM while it works: pipelines it builds when little is free only fill the driver's
  pipeline cache (the game builds them from it in milliseconds when it needs them) and are not kept; threads
  go down with free RAM; on a PC with under 12 GB of free commit at the start there is no seed and no
  preload ("Warm-up: low memory mode", shaders compile when needed, never a crash). A PC with plenty of
  memory keeps what it kept before, until 14 GB of commit are left. game.log shows "Warm-up memory ..." per phase.
  `GOW3_WARMUP_MEMORY=off|low` and `GOW3_WARMUP_KEEP=all|none` override (tests).
- Game, low memory (issue #5, error 1450): **when Windows has little free memory, the game now commits its
  guest memory as it allocates it** instead of all 5632 MiB at start. Windows charged the whole pool to RAM +
  page file at once, whether the game used it or not (Killzone maps only 288 of the 1024 MiB flexible
  span). With less than 6 GiB of free commit beyond the pool, or when Windows refuses the section twice, the
  game creates it as a reserve section and commits each range as the game allocates it (game.log says "guest
  memory is committed as the game allocates it" and counts every 512 MiB). If a later commit is refused, the
  game gets a normal "out of memory" answer for that allocation, with the numbers in errors.log, instead of
  failing before the title. PCs with room are unchanged (all at once, as before). `GOW3_LAZY_COMMIT=1` or `0`
  forces it. Measured: a 64 MiB allocation charges +86 MiB of commit on demand, +5654 MiB all at once;
  `GOW3_TEST_POOL_FAIL` is now 1 = retry works, 2 = falls back to commit on demand, 3 = clean exit 21.
- Game, low memory: **the host staging buffers stop growing when Windows has under 2 GiB of free commit.** The
  upload rings added a 16 MiB block whenever the GPU still held the others (1.9 GiB in the chapter 2 level
  load) and gave them back after 50 s idle. Below the threshold the ring now waits for its oldest block and
  trims after 2 s with 64 MiB kept; game.log says "Low free memory". PCs with room are unchanged.
  `GOW3_HOST_LOW_MB=N` sets the threshold (0 off, 100000 forces it for testing).
- Tools: `tools\commit_limit.py` (emulates a smaller Windows commit limit to test 16 GB / 8 GB PCs) and
  `tools\ram_trace.ps1` (logs commit, working set and peaks of the game's processes every few seconds).

- Game: **frame generation shows its generated frames again when HDR output is on** (reports: RTX 4080 SUPER,
  RTX 5080, issue #11). With DLSS or FSR 3.1 frame generation on, nothing was generated and the Pacing line
  showed as many presents as game frames: the frame generator was skipped whenever HDR output was on,
  because generated frames are SDR, and nothing said so. Now frame generation wins: HDR output is switched
  off while it is on (game.log says "HDR output is off while frame generation is on", the Insert menu and the
  launcher say it too) and comes back when frame generation is turned off. Real HDR together with frame
  generation is a later piece of work. Measured on an RTX 4090, chapter 2, 144 Hz display: presents are
  exactly 2.00 per game frame with DLSS and with FSR 3.1 frame generation.
- Game: **the frame rate limit now counts the frames you see** while frame generation is on. A limit of 120
  with 2x frame generation runs the game at 60 and shows 120; a limit of 60 runs the game at 30 (with 3x
  or 4x, a third or a quarter). Before, the limit counted game frames, so a 60 limit with frame generation
  silently showed up to 120 FPS and a display-capped limit added jitter. With no limit, the display's
  refresh rate is the cap (a little under it, for the display's own timing). The Pacing line in game.log now
  ends each frame-generation window with "(N shown per game frame)".
- Launcher and Insert menu: **Frames generated** (2x / 3x / 4x) next to Frame generation, for DLSS. Only a
  GeForce RTX 50 (DLSS multi frame generation) offers more than 2x; on any other card the row shows 2x and
  is greyed. Not tested above 2x: no RTX 50 card was available. Changing it in the Insert menu applies at
  once and is kept by the launcher.
- Game: the Insert menu's Frame generation list offered "DLSS" on cards that cannot generate frames (its
  check on the card's limit was off by one); it now offers it only where DLSS frame generation is available.
- Launcher, Check my setup: **add-ons (DLC) check.** It lists the add-ons found (name and type: maps, co-op,
  unlocks) and warns about a DLC folder that is missing or empty, add-ons from another region or game
  (ignored), an incomplete pack (its info file is there but its data is missing, empty or has 0-byte
  files) and the same pack found twice. With co-op add-ons it says co-op (Intercept) is played online. With
  no DLC folders it says so as information only, not a warning.
- Launcher, Check my setup: **languages of your copy**, each complete or incomplete (a language counts only
  if it has assets_description.defaultsp_defaultsp_speech.core, as in 1.2), and a **warning when the saved
  game language is incomplete or not in your copy** (OWL then uses another one). Not detected: the language
  stored in the game's own profile (save data); an existing save keeps it, and the warning says to try a new
  profile if the game closes at the start.
- Launcher, Check my setup: for a copy from another region (not CUSA00190), **OWL's game features are
  searched in that copy's eboot.bin** (mouse look, FOV, aim settings, level of detail, free camera,
  cheats) and any that are not found are named, with a note that the rest of the game works. The signatures come
  from the game code itself (`tools/make_hook_table.py` writes `launcher/data/hook_signatures.json`; a test
  fails when it is out of date). Tested on the US copy only: no other region's eboot.bin was available.
- Check my setup lists several lines in one item now (the item text keeps its line breaks).
- Game, **"cannot create 5632 MiB of guest memory (error 1450)"** (issue #5, GTX 1070 PC: the game closed right after
  the shader warm-up and the launcher said "code 3"). Windows refuses the game's memory when RAM + page file
  (the "commit") are too small at that moment. Four small changes, none of which can create memory a PC lacks:
  the game now **waits 2 s and asks once more** (Windows may be growing the page file; game.log says it retried);
  if it still fails it **flushes the logs and ends with exit code 21** (before, the teardown crashed in ntdll and
  showed as code 3); the launcher then **explains it in plain words with click-only steps** (turn on the
  automatically managed page file, close other programs); and **game.log starts with a `Memory:` line** (RAM,
  commit limit and free commit, page file size, pool needed) so the next report has the facts. Testing switch:
  `GOW3_TEST_POOL_FAIL=n` makes the first n attempts fail (1 shows the retry, 2 the fall-back to memory on demand, 3 the clean exit).
- Launcher, Check my setup and before PLAY: a new **Windows virtual memory** item compares the free commit (RAM +
  page file) with what the game needs, and the free space of the Windows drive when the page file would have to
  grow. It is a warning only: PLAY always works.
- Game: **a much fuller shipped shader list** (fewer stutters the first time a level shows something new). The
  list now holds 9,433 shader variants and 12,156 pipelines (was 3,662 and 3,467), made from the lists
  players sent on GitHub (issues #6 to #18 and #20) plus the developer's own runs, including a sweep of every
  section of all ten chapters. Recipes only: hashes, offsets and
  pipeline settings, no game code and no compiled shaders; the file is 753 KB (and 196 KB of locations). It applies to a new or cleared
  shader cache (Launcher > Clear shader cache; the first start then builds them once, about 1 minute on an
  RTX 4090). A cache seeded by an older list picks up what the new list adds, once, on the first start
  after an update (about 30 s to read the game files, with the same progress as the first seed): only the
  missing shaders and pipelines are written, nothing the player's cache has is changed or removed, and the
  second start does nothing. Players' lists are now merged by program and
  shader settings, not by the numbers each game gave its variants, so two players' copies of the same shader
  count once and the game no longer logs "Cached permutation ... conflicts". One list (game version 01.00, not
  01.81) and some entries whose shaders are not in the game files were left out.
- Game: a shader recipe that came from a player's list (it has no recorded SPIR-V hash) is now rebuilt without
  comparing, also on a PC like the developer's; before, it was thrown away as "SPIR-V differs".
- Developer tools: **automated chapter runs and a scripted free-camera fly-through** to record shaders for
  every level without waiting for players (`tools/shader_coverage.ps1`, `GOW3_FLY_ROUTE`, `GOW3_FLY_RECORD`,
  `scripts/shader_cache_export.py`; see `docs/shader-coverage.md`). `scripts/shader_list_import.py` can now
  drop recipes whose shaders are not in the game files and extend `warmup/ship-locations.tsv`.
- Render resolution **720p** is back for low-end graphics cards (a GTX 980M player ran out of video memory
  in The Divide). It is the game's own 1280 x 720 patch (Lesca's, the only classic resolution patch kept):
  launcher Display > Render resolution > 720p. The game draws at 1280 x 720, so it needs less video memory
  and is softer; frame generation is off with it. The bigger classic sizes stay retired (HUD counters,
  zoomed videos), and a saved "Classic" method still becomes DLSS.
  Story videos and the Chapter 2 cutscene fill the whole picture at 720p (the game sized them from the
  1280 x 720 render size but projected them with the fixed 1920 x 1080 menu matrix, so they covered only the
  top left two thirds; the port now stretches that one draw). The in-game Render resolution row shows 1280 x 720.
- Launcher and game, **video memory budget and greyed-out options.** The launcher reads your card's video memory
  (Graphics page: Video memory budget, Auto by default; pick a smaller value if other programs use part of it) and
  greys out options the card probably cannot handle, with the reason next to each ("4K: needs about 8 GB, you
  have 4 GB"). The table is `launcher/data/vram_tiers.json` (Auto preset: Low under 6 GB, Medium from 6 GB, High from
  10 GB, Ultra from 16 GB). On cards of 3 to 5 GB, 1080p and DLSS/FSR 4 stay selectable with a "tight" warning;
  frame generation and 1440p are greyed under 5 GB, 4K under 7.5 GB, texture pack Balanced under 7.5 GB and Best
  under 12 GB. The game uses the budget too (`GOW3_VRAM_BUDGET_MB`): the texture cache and the staging buffers
  stay under it. Measured only in simulation on the RTX 4090 (a cap that makes it behave like a smaller card):
  chapter 2 held 60 FPS at 1080p with about 3.5 GB free; under 3 GB it fails. **No real 4 GB card has been
  tested**, and The Divide (issue #9) was not tried. 720p does not save video memory.
- Launcher, Check my setup and next to Play: a note when the free memory makes the shader warm-up lighter or
  skipped (see the first item of this release).
- Check my setup now lists the processor (name, cores and threads), the RAM and the free virtual memory; game.log
  starts with a "CPU: name, n cores / m threads" line. The FPS log line also shows the 99.9th percentile frame time.
- Game, **issue #19 / RecompLauncher "code 3"**: every `sceKernelLoadStartModule` request is now written to the log
  (the path and where in the game it came from) before it is served, so a log from an affected PC names the file
  the game was asking for. This is a diagnostic, **not a fix**: the crash is not understood yet (it could not be
  reproduced).

- Launcher: **a backup for PCs where the launcher window stays black** (Edge WebView2 problems; reported on an
  RTX 5090 PC on Windows build 26300). The same launcher page now opens in your web browser, served by a small
  server inside the launcher that only listens on 127.0.0.1 and needs a random key for every request. It
  looks and works the same, including the folder pickers (Windows' own dialogs). It opens by itself when
  WebView2 is missing, when the window never draws its page with GPU drawing already off, or after the window
  was closed twice within seconds without being used (it asks first). By hand: double-click
  **OWL launcher in browser.bat**, or turn on Advanced > Launcher > "Open this launcher in my web browser"
  (`"launcher_browser": true` in `user\launcher.json`, or `KZSF_LAUNCHER_UI=browser`). Closing the tab closes
  the launcher. A window that draws only black while its page runs cannot be detected from inside the page:
  that case relies on the .bat, the switch, or the close-twice offer.
- Launcher: **Turn off overlays** (Graphics > Compatibility, off by default). The game, and only the game,
  starts with `VK_LOADER_LAYERS_DISABLE=~implicit~`, which switches off implicit Vulkan layers such as
  ReShade, RivaTuner and recorder hooks (the black screen on Intel Arc with a leftover ReShade layer). Check my
  setup now mentions it when it finds those layers.

- Game: a clearer error when the game is handed an unreadable module path. `sceKernelLoadStartModule` and
  `sceKernelDlsym` now check the text pointer the game passes before reading it. A pointer that cannot be read
  logs "Runtime: sceKernelLoadStartModule called with an unreadable path pointer ..." (game.log and errors.log,
  with the address in the game it came from) and the call fails with an error code, instead of the game
  closing in the C library (the "error 3" at launch that a RecompLauncher user reported). This is a
  diagnostic: it does not find out why the game passed a bad pointer, the next log will.
- Game: fewer "out of graphics memory" crashes on 8 GB cards while a level loads (issue #18, RX 9060 XT).
  The graphics-memory staging buffers used for texture copies grew without limit during a level load (1.9 GB
  on the test PC); near the memory budget they now wait for the oldest one and reuse it. Tested on an RTX 4090
  with the graphics memory capped to a simulated 8 GB card (new test switch `GOW3_VRAM_LIMIT_MB`): chapter 2
  loads with 5000 and 4400 MiB, where it crashed before. Not yet tested on a real AMD or 8 GB card. A card
  with 4 GB or less (issue #9) still runs out. The log line for a failed graphics allocation now names the
  memory type, and the "system memory" fallback of the buffer arena only counts when it really is system memory.

## OWL 1.2.0 (2026-12-16)

- Launcher: **Help make OWL smoother**. The first time you press Play, the launcher asks if it may prepare a
  list of the shader IDs your game built (no personal data, no game files, no screenshots). If you say yes,
  the Home page shows how many shader pipelines your game has built that OWL's own list doesn't have yet, and
  you can send them on GitHub (the launcher prepares the file and opens the form), so the next release
  pre-builds them and everyone gets fewer stutters. **See what's sent** opens the exact list in Notepad first.
  Nothing is ever sent by itself. You can change your answer in
  Advanced, Maintenance.

- Launcher: a **120 FPS** frame rate limit, between 60 and 144, as in the in-game menu (Insert).
  Like 144 / 240 / unlimited it is experimental and needs a restart. A limit of 120 chosen in the
  game is no longer reset to the default when the launcher opens. Not tested in game.

- Aiming options, separately for mouse and keyboard and for the controller (launcher Controls and
  the in-game menu, Mouse & keyboard and Controller tabs; live):
  - **Turn smoothing**: the game eases every turn in, like a thumbstick, so quick mouse flicks
    turned less than the hand moved (issue #3). Off by default for the mouse (1:1 turns), on for
    the controller (as on PS4).
  - **Aim assist**: the game's slowdown and tracking near enemies. Off by default for the mouse, on
    for the controller. One switch covers both; zoom-snap is not affected.
  - **Aim-down-sights sensitivity** (20-300 %, default 100 %): mouse or stick sensitivity while
    aiming (right mouse button / L2, whatever it is bound to).
  - **Sprint turn speed** (100-500 %, default 100 % = the game's own): turning while sprinting.
  The ramp, aim assist and sprint turn hooks are adapted from pearlxcore's Killzone Shadow Fall PC
  port ([pearlxcore/KillzoneShadowFall-PC](https://github.com/pearlxcore/KillzoneShadowFall-PC),
  GPL-2.0-or-later: `src/kzsf_aim_controls_win.h`, `src/kzsf_sprint_turn_win.h`); the
  aim-down-sights setting follows the same idea in their port. Thanks, pearlxcore.

- Launcher: a Trophies page. The trophy key card moves from Home to a new Trophies page, with a format
  example, a link to where to get the key (shadPS4's wiki) and the key state. Below it, your own trophies are
  read from your `trophy00.trp` (the update's first): with a working key, sections Platinum, Gold, Silver and
  Bronze with names, descriptions, earned dates, and hidden and DLC trophies; without one, a grid of icons
  numbered #N. Earned ones in colour, the rest greyed. Names and icons are kept in memory only; just the
  public Communication ID is cached on disk, as the game does. Also fixes the Communication ID file to
  sit in `user/ps4/trophy`, like the game's. Not tested in game.

- Radeon RX 5000/6000: the Auto graphics preset now plays at native rendering (no FSR 3.1 upscaling,
  frame generation off), because Lesca's v0.8.1 still loses the graphics card ("device lost", error 23) with
  FSR 3.1 and FSR frame generation on those cards (his issues #102, #107, #41, #68, #73, #80). Check my
  setup warns when one of them has FSR 3.1 upscaling or frame generation chosen, with a button to switch
  to native rendering. RX 7000 keeps FSR 3.1, RX 9000 keeps FSR 4, GeForce RTX keeps DLSS. A workaround,
  not the fix. Multiplayer rooms still use FSR as anti-aliasing. Not tested in game.

- A game language counts only when its `localcachepink/lumps/<language>` folder holds
  `assets_description.defaultsp_defaultsp_speech.core` (or its `.core.patch`, in the game or the update
  folder). The European release (CUSA00002) stops at the start of the campaign without that file; Auto and
  the Game language list now skip such languages, a saved incomplete one falls back like Auto, and Check my
  setup names the incomplete languages (Lesca's issues #47, #53, #108). Not tested in game.

- The launcher and Check my setup read "already 01.81" from the files when `param.sfo` says otherwise: a
  merged dump that kept the 1.00 `param.sfo` no longer asks for the update (Lesca's issue #114). The
  partial-update warning appears only when the update's content is really absent (no `.core.patch` lumps and
  `eboot.bin` is not the 01.81 one), no longer merely when `sce_discmap_patch.plt` is missing, which some
  merge tools never write. Not tested in game.

- Keypad keys in the on-screen button prompts (Lesca issue #112): a prompt bound to a keypad key
  ("Keypad 8", "Keypad +", ...) kept the PlayStation icon, because SDL names those keys with more
  than the 8 characters a label may have. They now show a short label: `KP0` to `KP9`, `KP+`,
  `KP-`, `KP*`, `KP/` and `KP.`. The label font gains `+`, `*` and `/` for that. Keypad Enter still
  shows ENTER; other keypad keys (`=`, `,`, `00`...) keep the PlayStation icon. Unit test in
  `tests/test_pad.c` (which keys give which label, and that the font draws every character).

- Button prompts follow a rebind at once (Lesca issue #112): after a key or button is changed in the
  Insert menu, the on-screen key icons and menu legends show the new key without a restart (they kept
  the old key until then). Each prompt copy is drawn again on its next use, into a new texture that the
  icons already on screen switch to. Unit test in `tests/test_pad.c`. Not tested in game.
  Not tested in game.

- The Hong Kong / Asia release (CUSA00065, Traditional Chinese) is accepted as an untested region, like
  Europe, Latin America and Japan: the launcher, Check my setup, the save copy and the patch file's title
  list know it (Lesca's issues #22, #58, #71, #121). The built-in patches were written against the US
  release (CUSA00190), so on other regions they may not be found. Not tested in game.

- Tidying, nothing changes in the game: startup no longer asks for the texture fix and frame rate
  patches Killzone does not have (two "skipped" lines gone from every game log), and code, imports
  and developer scripts that nothing used are removed.

- Killzone has no frame rate patch, so the "Engine frame rate" setting and its code are gone (the
  menu already hid it; an old `engine_fps` line in settings.ini is ignored and dropped at the next
  save). The 14 classic resolution patches, which the launcher stopped applying in OWL 1.0, are gone
  from the patch file with the code that chose between them; the "Scene memory" patches that
  ultrawide scenes use stay (regenerated from the game file: identical).

- Removed eight developer-only trace switches nobody uses: `GOW3_TRACE_MAP`, `GOW3_TRACE_SEMA`,
  `GOW3_FONT_TRACE`, `GOW3_MOD_TRACE`, `GOW3_AUDIO_STATS`, `GOW3_AUDIO_DUMP`, `GOW3_UI_DEBUG` and
  `GOW3_WARN_META_TEXTURE`. The first few memory and semaphore log lines stay; the rest are no
  longer printable. The ones the flicker and decal investigations use (`GOW3_TRACE_ADDR`,
  `GOW3_TRACE_DEPTH`, `GOW3_DIAG_ADDRS`, `GOW3_STREAMOUT_LOG`, `GOW3_PRESENT_DUMP_*`) and
  `GOW3_LIGHTBAR_LOG` stay.

- The classic (Tk) launcher window and its `Classic launcher.bat` are gone: the launcher is the web
  window only. On a PC where Edge WebView2 is missing or the window cannot open, the launcher now
  says so in a message with the download page instead of opening the old window; the game itself
  does not need WebView2. Also removed: the leftover God of War III readmes and plans in `docs/`,
  the Omega icons, and a few unused functions and texts.

- The developer-only resolution census (`GOW3_RES_CENSUS`) is removed: it needed a resolution patch
  to start, so it could no longer run.

## OWL 1.1.0 (2026-12-14)

- Cleanup of what was left from the God of War III port and never ran on Killzone: the orb and
  damage multipliers and the enemy health bar (their code was never found in Killzone), the
  God of War III patch file, its Windows readme and "Play" launcher, the AppImage scripts and the
  Steam shortcut script. Their settings.ini keys are dropped at the next save.

- First-run shader warm-up from your own game files, on by default: an empty shader cache is filled
  before the game from a shipped list (hashes, offsets and pipeline state, no game code) and then
  precompiled. Tested as a new player (empty OWL and NVIDIA driver caches, RTX card): 3296
  pipelines built before the first frame, about 45 s once. A cache that already holds something is
  left alone. `GOW3_WARMUP_SEED=0` turns it off; `GOW3_WARMUP_VERIFY=1` checks the rebuild against
  your cache. Adapted from Mevlock's first-run warm-up in
  [uncharted_pc](https://github.com/Mevlock/uncharted_pc-dev) (GPL-2.0-or-later).
- Fixed: the startup precompile deleted the cache records of every object-motion pipeline. The
  newest copy of each is now kept.
- DLC: "DLC folders" in the launcher; add-ons found by their param.sfo, reported as installed,
  their folders mounted (map packs, co-op packs, skins and unlocks from the player's own dumps).
- In-game menu (Insert) reorganised: new Image, Sound, Mouse & keyboard and Controller tabs.
- Key and controller-button bindings can be changed in the game menu; they apply at once and are
  the same settings the launcher uses (on-screen key icons can show the old key until a restart).
  The launcher reloads the settings after a game run, so in-game changes are not overwritten.
- DualSense / DualShock 4 light strip: the game's colours, your own colour, or off (menu and
  launcher). `GOW3_LIGHTBAR_LOG=1` logs every colour the game sends.
- Fixed: controller remaps to South/East/West/North or the back paddles were ignored.
- Controller: OWL stick aiming (on by default). The game's own right-stick curve turns 6 deg/s at
  half deflection and 55 at 95%, then jumps to 123 deg/s at the edge (measured with a scripted
  stick, `GOW3_MOUSE_TEST_STICK=1`). The right stick now goes through the same linear look path as
  the mouse: stick sensitivity 20-400% (100% = about 200 deg/s at full tilt) and a response curve
  (1.0 linear to 3.0, 1.6 default). Off restores the game's own curve. In-game menu and launcher.
- Photo mode (F8): free camera on, the world frozen, the HUD hidden; F8 again puts everything
  back.
- Sound output: Auto / Stereo / 7.1 surround. 7.1 sends the game's full 7.1 mix through Windows
  spatial sound (Dolby Atmos for Headphones, Windows Sonic, DTS Headphone:X).
- Frame pacing: frames shown on an even rhythm (flip pacer, adapted from tabnul's pacer in the
  Shadow of the Colossus PC port, GPL-2.0), and no frame cap on loading screens.
- Present mode setting: Auto / VSync (FIFO) / Mailbox / Immediate, live from the Insert menu and
  in the launcher.
- Thread placement on Intel hybrid CPUs: the GPU threads get performance cores of their own
  (before, pinning turned itself off on CPUs like the 14900K). Windows efficiency mode (EcoQoS)
  off and 1 ms timer resolution for the game process (`GOW3_POWER_TWEAKS=0` turns both off).
- Launcher "Check my setup": game files and version/region, paths, driver, Vulkan, VRAM, disk
  space, WebView2, overlays, each with a fix in plain words.
- Launcher "Make bug report" (a zip of logs and settings, user folder paths removed) and a
  benchmark view.
- Launcher auto-undo: when the game ends with an error and the options changed since the last run
  that lasted 60 s, the launcher offers to restore them.
- Launcher: the AI texture pack in use is shown in Current setup.
- RecompLauncher support (`recomplauncher.json`): it installs and updates OWL (OWL's own updates
  are off then), passes your game and update folders, offers the main graphics settings, backs up
  saves, and in Big Picture starts straight into the game. `launcher.log` is still written, and
  game folders with non-Western letters no longer stop the launcher.
- Hardware-report issue form; bug-report forms ask for the right log files.
- Release check script (`packaging/windows/release_check.sh`).
- Tests: the C/C++ tests build and pass on Windows again (new `runtime-test` and `sema-test`
  targets; out-of-date expectations brought up to the current behaviour).

## OWL 1.0.4 (2026-12-13)

- Issue #5 ("error 20", black screen): some PKG extractors leave the system module `dlcldr.prx`
  in the game root; the game loaded it and stopped on an import OWL doesn't provide
  (`4qL3yyKEXoM#dlcldr`). `/app0/dlcldr.prx` is now hidden from the game. The launcher also warns
  when the 01.81 update was only partly copied into the game folder (`sce_discmap_patch.plt` missing).
- Issue #2: files unpacked from a downloaded zip carry Windows' Mark of the Web, and .NET Framework
  then refuses to load the launcher's WebView2 assemblies, so the classic window opened. The
  launcher removes the mark from its own .dll/.pyd/.exe files at start, and `user\launcher.log`
  now gives the actual reason (with the WebView2 Runtime and .NET versions) when it can't.
- Issue #3: measured the view's turn rate under synthetic mouse input (GOW3_MOUSE_TEST): linear up
  to 2000 deg/s, no cap, but 150 ms flicks lost ~20% to the game's turn acceleration ramp. The
  mouse's acceleration factor is now 1000 (was 50): no ramp. Sensitivity range 0.2-10 (was 4).
- Issue #4: new Music setting (0-100%, launcher Advanced > Game and the Insert menu). The game's
  menu stops at 50%; below 100% OWL writes the game's music volume directly (0% = off), at 100%
  the game's own value is restored.
- CUSA00008 (North America) accepted like the other untested regions.

## OWL 1.0.3 (2026-12-12)

- Browse no longer freezes in the launcher's classic window either (issue #2, second report). On PCs
  where the new window can't open (no working Edge WebView2), the classic window opens instead, and
  it ran on a main thread that the check for the new window had made multi-threaded (MTA) by loading
  .NET; there Windows' folder picker can hang. The launcher now sets single-threaded COM (STA) at
  start, before anything loads .NET.
- New `user\launcher.log`: the launcher's own messages, including why the classic window was used.

## OWL 1.0.2 (2026-12-12)

- Launcher no longer freezes on Browse (issue #2): Windows' file and folder dialogs now run on a
  single-threaded (STA) COM thread of their own. They were opened from the launcher's API thread,
  which .NET makes multi-threaded (MTA); there the shell dialog can hang for good on some PCs,
  leaving a busy cursor and no error. Also applies to the online-play connection file dialogs.
  A saved folder that no longer exists is no longer used as the dialog's start folder.

## OWL 1.0.1 (2026-12-11)

- Incomplete game dumps: the launcher now checks the game folder against the 01.81 release's
  stream file names and warns with the number of missing files and what to do (copy the game
  again to a short folder path). Issue #1: a dump missing the 34 stream files with the longest
  names (most likely cut off at Windows' 260-character path limit) made the game retry them
  without end (518,000 failed opens in one session), so the big outdoor areas stuttered and
  some of their textures never loaded.
- Each missing game file is logged once (plus a count every 10,000 failed opens) instead of on
  every retry: that session's log was 100 MB.

## OWL 1.0 (2026-12-11)

### Launcher and in-game menu
- Clearer layout: the old Graphics page is now **Display** (screen, output resolution, frame rate, HDR) and
  **Graphics** (preset, upscaler, image quality, effects). Shorter help text, with the details behind "More".
- HDR output (with its brightness), NVIDIA Reflex and SMAA can now be set in the launcher too, not only in game.
- Home shows the current setup (preset, resolution, upscaler, quality, frame generation, HDR); a row opens its page.
- Plainer names: "Output resolution", "Upscaler", "Upscaling quality"; the upscaler help names the one suggested
  for your graphics card. Out-of-date text about the retired classic method and 720p is gone.
- Advanced → Performance: plain names and one line of help per switch. Multiplayer: numbered steps, bug reports
  go to the OWL GitHub page.
- Graphics presets: Auto / Low / Medium / High / Ultra / Custom at the top of the Graphics page.
  Auto reads the graphics card (nvidia-smi, else the Windows registry): DLSS on GeForce RTX, FSR 4
  on Radeon RX 9000, FSR 3.1 otherwise; Ultra from 16 GB of video memory, High from 10, Medium
  from 6. Ultra = full resolution (DLAA), 16x filtering, texture sharpness 0, detail distance
  300%. Changing one of those options by hand makes the preset Custom. The in-game menu (Image)
  has Low / Medium / High / Ultra buttons.
- Resolution labels: both windows listed five labels for the four sizes left after 720p, so
  each size showed the previous one's name.
- Credits: "OWL 1.0 by Buser, based on Lesca's port v0.8.1" in both launcher windows, the
  README and the bundled readme; the bundled readme describes presets, true 4K and texture packs.

### Image quality
- Texture packs: BC1 files with texconv's legacy "DXT1" header load (504 Best pack files were
  refused), and the builder rejects blank results: the AI upscaler and texconv's GPU encoder can
  return one flat colour without an error when the GPU runs short, which turned the player's gun
  black. Blank results are encoded again on the CPU or resized without the AI.
- Removed the stream-out diagnostics (GOW3_STREAMOUT_DIAG) used to find the bullet-hole bug.
- Removed the old God of War III launcher (gow3_launcher_win.py and its language, asset and Vulkan
  helpers), its package script, the Linux AppImage packaging, the two CI workflows that built them
  and their 17 tests. The Killzone launcher and package_kzsf.sh are unchanged; a Linux build
  around the Killzone launcher comes with the Bazzite step.
- Classic game resolution patch retired (Buser, 2026-12-10). It made the game itself render above
  1080p and broke the HUD counters (half size, wrong place) and zoomed the videos. The launcher no
  longer offers "Classic: game patch" or the 720p size; a saved "patch" method becomes DLSS (which
  falls back to FSR 3.1 by itself), run.py never selects a Resolution Patch, and the in-game
  Render resolution row is information only. True-resolution scenes: FSR / DLSS quality "Full
  resolution (DLAA)".
- True 4K scene (step 20): FSR / DLSS quality "Full resolution (DLAA)" (launcher Graphics, in-game
  Upscaling quality). The 3D scene renders at the output size through the scene-size hook (the
  quality modes' path) with the game's video memory grown by the "Scene memory" patch, while the
  HUD, menus and videos stay on the port's output-size UI path; FSR / DLSS then only anti-alias
  (DLSS 3840x2160 -> 3840x2160). Unlike the classic 4K game patch, the HUD stays right (that
  patch draws ammo and grenade counts half size in the wrong place). Checked at 4K on the chapter
  2 checkpoint: HUD correct, light shafts present, sharper than "Native" (which renders the scene
  at 1080p at a 4K output), no lighting flashes standing still (0.1 flash frames/s, recorded at
  60 fps), no camera-following shadow band in a slow turn. Back to the size a launch started at
  now switches live in the in-game menu.

### Performance
- AI texture pack from the game files (step 16, second part): launcher > Graphics > AI texture
  pack, presets Quick / Balanced / Best (suggested from the graphics card's memory). No
  playthrough: bin\kz_texextract.exe reads the PS4 files (lumps: LZ4 blocks; texture records give
  size, format, sRGB flag and where the large levels sit in the .corestream files), undoes the
  PS4 8x8-block tiling and writes each texture's top level under the key the port computes in
  game (95% of the keys recorded at the chapter 2 checkpoint match; ~14,000 textures). The
  launcher downloads texconv (DirectXTex, MIT) and realesrgan-ncnn-vulkan (BSD-3), hash-checked,
  into tools\, then builds into user\texpack\OWL AI pack - <preset> and selects it; stopping and
  pressing Build again continues. build_pack.py: whole batches per upscaler run, the next batch
  decoded while one upscales, encoding on worker threads, BC1 kept as BC1 (half the size of BC7;
  the pack loader now takes BC1), flat and normal-map-looking textures skipped; Best also
  enlarges surface and material maps 2x with a plain cubic resize (values kept, no AI).
  ~1.5-2.5 s per colour texture on an RTX 4090 (was 5.7 s).
- Texture packs (step 16, first part): Insert menu > Image > Textures > Texture pack (off by
  default; packs go in user\texpack\<name>\). Sampled-only bindings of a texture with a pack entry
  read the pack image instead (game memory and files untouched); loads on a worker, only into video
  memory the game leaves free. Ported from The Last Guardian port's loader (tabnul, GPL-2.0+),
  same index format as ps4-texturepack-generator. New for Killzone: GOW3_TEXPACK_DUMP=<dir> writes
  every block-compressed texture the game samples (948 textures / 2.4 GB at the chapter 2
  checkpoint), and tools\texpack\build_pack.py turns a dump into a pack (texconv + Real-ESRGAN
  ncnn, 4x up to 4096 px). Killzone clamps views of textures whose top level has not streamed in
  to LOD >= 1, and that level's memory holds other data (pieces of other textures, noise): such
  views are keyed, dumped and replaced from the first level they may sample (a first pack built
  from level 0 put glowing grids on the gun). Only sRGB colour textures are upscaled by
  default: its plain BC1/BC3 textures include masks and packed normals, which a photo upscaler
  turned into wrong materials (green scope). Not shipped: no pack is included yet.
  Checked with a 281-texture colour pack (3.2 GB on disk) at the chapter 2 checkpoint: gun and HUD
  unchanged, soldier and wall textures slightly crisper; 2.2 GB of video memory, ~3% lower FPS
  (133 vs 137), and a deeper dip while the pack loads at the checkpoint (41 vs 90 FPS for 5 s).
- HDR highlight boost keeps the HUD at paper white when DLSS or FSR runs: the post-process pass
  compares the picture with the HUD-free copy (the one frame generation uses; it is now captured
  for HDR boost too) and does not boost pixels where they differ. 4K DLSS, boost 60%, paper white
  200: HUD white 666 -> 199 nits, scene highlights still up to ~1860 nits. Without an upscaler there
  is no HUD-free copy and the HUD is boosted as before (the menu tooltip says so).
- HDR output: the frame between the game's picture and the screen is now 10-bit in HDR
  (A2B10G10R10, like the HDR swapchain) instead of RGBA8, so the PQ signal is no longer cut to
  8 bits (banding in dark gradients). The post-process pass has a pipeline for each format.
  Measured from 16-bit desktop captures at paper white 200: HUD white 195 -> 199 nits, overlay
  202.8 both (unchanged); distinct levels among dark pixels 8061 -> 10017 (the capture passes
  through Windows' compositor, so this only indicates the change). Frame generation (RGBA8) was
  already off in HDR.
- CPU speed (step 13): about 17-22% higher frame rate. Re-measured with DLSS really on (1080p scene
  -> 4K output, uncapped, 2 alternating runs each): ~102.5 FPS before vs ~120.5 FPS after. The first
  measurement below ran without the upscaler (the launcher settings overrode the 4K test env):
  chapter 2 checkpoint, uncapped by env but at the 144 FPS limit of settings.ini: standing 114 FPS
  before vs 134-136 FPS after, 139 FPS with core pinning; walking 115 vs 134-139; 99th-percentile
  frame time ~11.3 ms vs ~9.6 ms (alternating runs, 2 per variant). Profiling first showed the GPU
  idle ~4 of 9.5 ms per frame and the port's three GPU-pipeline threads (command processor, draw
  recorder, Vulkan recorder) at ~95% CPU: the command processor is the limit, the other two spin
  while waiting. Taken from BlackPope215's fork (cherry-picked, `-x` notes in the commits):
  - GPU-written images kept instead of written back and evicted under memory pressure
    (SpartanPort #1374; the write-back stalled a frame).
  - No draw-pipe drain for memory the GPU never mapped; device-local staging blocks from the start.
  - Pipeline-cache programs on a Windows SRW lock; draw preparation wakes one worker per buffer.
  - Guest threads and rwlocks found in their lists move to the front (`GOW3_REGISTRY_FRONT=0`: old).
  - Dirty register blocks scanned 64 bits at a time.
  - Shader binary info position remembered per frame and recent permutations compared first
    (`GOW3_PARAMS_CACHE=0`, `GOW3_PERM_MRU=0` turn them off).
  - A compile job a draw waits for and no worker has started runs on the waiting thread
    (`GOW3_WAIT_RUNS_JOB=0`: wait as before): shorter shader-compile stalls in new areas.
  - Core pinning: the three GPU-pipeline threads get a physical core each, everything else stays
    off those cores (Windows CPU sets). OWL makes it the default where the CPU has SMT and 6+
    cores; `GOW3_PIN=0` turns it off.
  - Flat per-function profile for chosen threads (`GOW3_PROFILE_FLAT`).
  Checked after the change: lighting-flash metric at the flicker spot 0.00-0.27 flash frames/s (old
  bug ~4/s), bullet-hole decal captures keeping triangles 78 of 148 vs 74 of 141 before, no new
  errors in the log.
- SMAA 1x (Medium: luma edges, threshold 0.1, 8 search steps), written for the port from the
  published algorithm (Jimenez et al. 2012) with the reference area/search lookup textures
  (`gpu/third_party/smaa`, MIT). Image tab -> Sharpening -> Anti-aliasing (SMAA), `smaa` in
  settings.ini, `GOW3_SMAA=0|1`. Off by default. Runs on the game's picture before FSR 1 / RCAS,
  only when no upscaler (DLSS / FSR) runs: those antialias on their own, and the menu says so.
  Measured at the chapter 2 checkpoint, upscaler off, 1080p game image shown at 4K (two
  alternating off/on pairs): pixels with a hard luma step 0.157-0.158% off vs 0.117% on (-26%),
  FPS unchanged within noise (~108-109 both). The game draws its HUD into the picture, so HUD
  text gets slightly softer too.
- Profile-guided build: about 10-13% higher frame rate. The build script already supported
  `GOW3_PGO=generate` / `use`; the profile (`pgo/kzsf.profdata`, from 5 minutes of chapter 2:
  menu, load, standing and walking) is now in place and `bash build.sh` uses it automatically
  (`pgo/` is not in git: keep the file, or delete it for a normal build). Measured with the new
  benchmark logger at the chapter 2 checkpoint, uncapped, NVIDIA card (24 GB): standing 97.0 FPS
  normal vs 105.8-110.0 PGO, walking 100.7-103.9 vs 111.1-115.2; 99th-percentile frame time
  ~13.4 ms vs 11.3-12.3 ms. Retrain after large code changes (functions whose code changed lose
  their profile).
- The profile-guided build crashed at start: NVIDIA's `vkGetPipelineKeyKHR` returns with `rdi`
  zeroed, a register the Win64 ABI says it must keep, and the optimized code kept the key's
  address there. Both calls now go through `GetPipelineKey`, a wrapper that saves and restores
  those registers itself.
- NVIDIA Reflex (VK_NV_low_latency2, written from the Vulkan specification): Image tab ->
  NVIDIA Reflex (Off / On / On + Boost; NVIDIA GPUs only), `reflex` in settings.ini,
  `GOW3_REFLEX=0|1|2`. Off by default. The guest's flip call sleeps until the driver says the
  next frame should start; frames carry Reflex markers and present ids. Measured with the
  driver's own timings (`GOW3_REFLEX_LOG=1`), chapter 2 checkpoint:
  - at a reached 60 FPS limit, latency from frame start to GPU end 53.8-54.2 ms off vs
    31.3-31.9 ms on (5 runs each side), 60 FPS either way; the 99th-percentile frame time rises
    from ~17.3 to ~20.6-21.8 ms (the queue that evened out the port's variable command
    translation is gone). Boost and letting only one limiter pace (tried) did not change that.
  - when the GPU limits the frame rate (144 limit, ~110 FPS) it never sleeps and changes nothing
    (~30 ms either way): most of that latency is the port's GPU thread translating the frame
    (~14 ms), which Reflex cannot shorten.
- HDR output (HDR10 / PQ) of the game's SDR picture: Image tab -> HDR output, HDR paper white
  (80-500 nits, default 200), HDR highlight boost (0-100 %, default 0), HDR peak brightness
  (400-4000 nits, default 1000); settings.ini `hdr_output`, `hdr_paper_white`, `hdr_boost`,
  `hdr_peak`; `GOW3_HDR_OUTPUT` etc. Shown when the display takes HDR10 (turn HDR on in Windows
  first). The picture is decoded with a 2.2 power curve (Windows' own SDR-in-HDR uses the sRGB
  curve, which lifts the blacks), put at the paper white, and with a boost the top quarter
  bends smoothly toward the peak. The game draws its HUD into the picture, so a boost brightens
  the HUD's whites too; that is why it is off by default. The port's own menu and FPS counter
  are converted to PQ at the paper white (its pipeline is rebuilt for the HDR format).
  Frame generation stays off with HDR, as before. Measured from a 16-bit desktop capture
  (scRGB) at the chapter 2 checkpoint, paper white 200: HUD white 195 nits, FPS counter
  203 nits; with a 60 % boost (peak 1000) HUD white 653 nits (expected 680). Same FPS as SDR.
- `GOW3_FPS_LOG=1`: "FPS log:" lines in game.log every 5 s (average FPS, average and
  99th-percentile frame time). Used for the benchmark above.

### Fixes
- One-frame lighting flashes (~3-5/s: a bright frame, a slightly bright one, then a dark one) are
  fixed. The SSAO pass samples a 128x1 table the game writes into recycled per-frame memory. When
  another effect's table had been uploaded at the same address in between, the texture cache's
  "maybe written" check compared memory with its previous check instead of with what it last
  uploaded, declared the image unchanged and kept the other table: the AO came out as 1.0 (no
  occlusion) for that frame. Small images are now compared, all bytes, with their last upload.
  Measured in game: 0-0.4 flash frames/s with the fix, 3.5-4.4 without (toggle bit 59 restores
  the upstream check). Found with read-time input dumps (`GOW3_DIAG_INPUTS`).
  The same fix ends the "flashing light haze near lamps" listed under known issues: in a hazy
  tunnel with lamps (chapter 2) the fix gave 0 flash events in two still 10 s segments, the
  upstream check 26 and 30, most of them around the lamp. The dust specks under lamps are the
  game's own effect (they match a PS4 recording of the same chapter) and are not a bug.
- Guest mip counts are clamped to the image's full mip chain (from upstream shadPS4 pull request
  #5453); "Mip clamp:" log lines name affected textures (none seen in Killzone so far).

### Diagnostics (lighting flicker hunt)
- `GOW3_CAPTURE_DETAIL_PS=<hex>,...`: views (format, mips, swizzle, layout), samplers (raw S#,
  LOD bias) and push data of those pixel shaders' draws in the capture.
- `GOW3_DIAG_INPUTS=1`: also dumps every image those draws sampled, when their pass ends
  (what the pass read, at the time it read it).
- Predication packets are logged ("Predication:" lines, capture events); the port ignores them.
- `GOW3_CAPTURE_FRAMES=N`: one frame-capture trigger records N consecutive frames.
- Capture files list the host image id and flags of every sampled texture, and a
  "TEXTURE CACHE EVENTS" section (CPU writes, re-uploads, new/deleted images, alias copies) per pass.
- `GOW3_DIAG_ADDRS=<hex>,...` limits `GOW3_DIAG_IMAGES` dumps to those targets.
### Performance (from upstream pull request #119 by Arsh Kumar Singh, not merged upstream)
- Kernel semaphores without per-call logging or condition variables.
- Direct memory allocation in one sorted pass; far fewer log lines from the game threads.
- Mutex statistics counted per thread in batches.
- Large stream copies split across the copy threads (`GOW3_KZ_COPY_PARALLEL=0` restores one copy).
- Diagnostics: counts the geometry-shader draws the port cannot do ("Geometry shaders:" log lines).

Each commit keeps its author and records the original commit hash.
`tests/test_sema_stress.c` passed 20 of 20 runs on Windows (Ryzen 7 5800X3D). The PR author's speed
figures have not been reproduced here.

### DLSS
- Render preset selector: Driver default, J, K, L, M. Menu Image > DLSS preset, settings key
  `dlss_preset` (0, 10-13), environment `GOW3_DLSS_PRESET`. Default is unchanged behaviour.

### DualSense
- Optional adaptive triggers (the same even resistance on L2 and R2; an earlier R2 break point did not feel smooth), the same for every weapon.
  Menu Controls > Adaptive triggers, key `adaptive_triggers` (0 off .. 3 strong), default off.
  Released while the menu is open and when the window is closed.
  Packet layout after [SpartanPort](https://github.com/FelipePrado0/SpartanPort) `src/dualsense.h`
  (GPL-2.0-or-later). Unit test `tests/test_pad_dualsense.c`.
- The game's light bar colour now reaches the controller (the call was accepted and ignored).
- Optional gyro aiming, off by default: menu Controls > Gyro aiming (Off / While aiming (L2) /
  Always), Gyro sensitivity 0.2-4, Invert gyro up/down; keys `gyro_aim`, `gyro_sens`, `gyro_invert`
  (env `GOW3_GYRO_AIM`, `_SENS`, `_INVERT`; `GOW3_GYRO_X`/`_Y` scale or flip an axis). The turn rate
  goes into the game's look routine through the direct-mouse path, so mouse look must be on.
  Unit test `tests/test_pad_gyro.c`. Axis signs and the 2 rad/s = full stick scale are first guesses.

### Stream-out (from [BlackPope215's fork](https://github.com/BlackPope215/killzone-shadowfall-pc), after arshkumarsingh's work)
- The geometry-shader stream-out draw the port used to skip now runs through
  `VK_EXT_transform_feedback`, with captures copied back for the CPU. It is **on by default**
  (`GOW3_STREAMOUT=0` turns it off).
- **Bullet holes appear now.** The game tests level triangles against a small box around each
  impact on the GPU (geometry shader `80558465`: flag 0 = touches the box) and its CPU builds the
  decal from the flagged triangles (image+0x3aeb50 / +0x3aeda0 skip any triangle whose flag is not
  0). Every triangle came back unflagged because the decal geometry itself was garbage, thousands
  of metres from its object: pipelines restored from the pipeline cache load their stages in order,
  and the geometry stage of an ES+GS pipeline overwrote the export stage's fetch shader with none,
  so no vertex buffer was bound and the ES read an unfed input. Only a stage that has a fetch shader
  sets it now (`vk_pipeline_serialization.cpp`, `GOW3_SERIALIZED_FETCH_FIX=0` restores the old
  load). A/B on the chapter 2 checkpoint, same scripted route and 10 shots at a tunnel wall: fix on,
  266 of 646 captures keep triangles and the shots leave dark impact marks; old load, 23 of 722 and
  no marks. Whether the marks look exactly as on PS4 is not checked.
- The fence a guest waits on also waits for captures copied back so far (toggle bit 60 restores
  the old timing).
- Diagnostics: `GOW3_STREAMOUT_LOG=N` logs the first N captures with triangles kept, the impact
  box, GPU output bounds and the bounds the CPU expects from guest memory; ES fetch shader, V# and
  the vertex inputs bound for geometry-shader draws.
- 20 commits cherry-picked with `-x` (original hashes recorded). Left out: two logging-only commits
  (8727554, 45c8fbe), unrelated hunks from the fork's other features, and its report document.
- Checked on RTX 4090: builds, loads chapter 2, no "Geometry shaders:" skips, no errors in a short run.
- `tests/test_copy_shader_streamout.cpp` is NOT run: its shared stubs do not compile on Windows
  (`sigjmp_buf`).

### Launcher
- Branded as OWL (window title, header, footer; Lesca credited) and the program is now
  `Killzone Shadow Fall OWL.exe`. The update check reads OWL's own
  releases only (buser2/killzone-shadowfall-owl, `KillzoneShadowFall-OWL-<version>-windows.zip`,
  compared with OWL's version), so the original port's releases can never replace OWL.
- The launcher's PayPal button and the readme's support line go to Buser's PayPal; the Discord
  button and links (the original author's server) are removed, and bug reports point to OWL's
  GitHub issues.

## Building (Windows)
MSYS2 CLANG64 with the packages in `packaging/windows/README.md`, then `bash build.sh`.
- Check out submodules with `core.autocrlf=false`, or the FSR patches do not apply.
- `launcher/kzsf.ico` must exist (made from your own game's icon; never commit it).
- Visual Studio is only needed to rebuild the DLSS bridge.
Tested with clang 23.1.7 and CMake 4.5.1.

## Known issues
- Above 60 FPS, Killzone runs at its own frame rate: there is no frame rate patch to apply (the old "120 FPS
  patch" line was a God of War III leftover). Frame generation works since 1.3.
- Bullet holes don't stay on walls: the impact debris shows, the lasting marks don't. Still open in
  OWL 1.3.
- EU copies (CUSA00002) may still close at the campaign start whatever the language. If yours does,
  please send the game log (launcher Logs button).

## Before publishing
- Commits made on this PC use the neutral identity "OWL fork <owl@localhost>".
- Re-check every borrowed file's licence and credit.
- Do not publish `launcher/kzsf.ico`, NVIDIA DLLs outside their licence terms, or any game data.
