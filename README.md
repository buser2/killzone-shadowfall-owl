# Killzone Shadow Fall OWL

**A community PC port of Killzone Shadow Fall (PS4), rebuilt for 2026: true 4K, AI-upscaled textures
made from your own game files, HDR, DLSS and FSR, graphics presets, and fixes the original port
didn't have.**

OWL is **Buser's fork** of [Lesca's native Windows port](https://github.com/lesca-191204/killzone-shadowfall-pc)
(v0.8.1). The OWL launcher and everything listed in [CHANGELOG-OWL.md](CHANGELOG-OWL.md) are the
work of Buser; the port underneath is Lesca's and the open-source projects it builds on (see
[Credits](#credits)).

> [!IMPORTANT]
> **This project does not include, and will never provide, any game files.** No game code, art,
> audio, video or other data from Killzone Shadow Fall is in this repository or its releases, and
> none is downloaded by the launcher. To play you need **your own legally obtained copy** of the
> game, dumped from your own PS4 (version **01.81**, CUSA00190 tested). Everything OWL builds from
> the game, such as the AI texture pack, is made on your PC from your own files and stays there.
>
> OWL is not affiliated with, endorsed by or connected to Sony Interactive Entertainment or
> Guerrilla Games. Killzone and Killzone Shadow Fall are trademarks of Sony Interactive Entertainment.

| The PS4's resolution (1080p scene shown at 4K) | OWL: true 4K (Full resolution, DLAA) + AI texture pack |
|:---:|:---:|
| <img src="docs/images/owl/before-ps4-resolution.jpg" alt="Before: the 3D scene at the PS4's 1080p" width="400"> | <img src="docs/images/owl/after-owl-true-4k.jpg" alt="After: the same moment with OWL at true 4K" width="400"> |

<sub>Chapter 9 (Old Pyrrhus), the same moment from both runs: a crop of the 4K screenshots, enlarged 2×. After = true 4K with the AI texture pack (Best). GeForce RTX 4090.</sub>

## What OWL adds

**Picture**
- **True 4K.** "Full resolution (DLAA)" draws the 3D scene at the full output size, with the HUD,
  menus and videos still drawn correctly. The original port's resolution patch, which broke the HUD
  counters and zoomed videos above 1080p, is retired.
- **AI texture pack, built on your PC.** The launcher reads the textures straight out of your game
  files (no playthrough needed) and upscales them with Real-ESRGAN: *Quick*, *Balanced* or *Best*.
  Best also resizes surface bump and material maps, without AI, so lighting stays correct. A full
  Best pack is about 18,600 textures and takes a few hours on a fast graphics card; you can stop it
  and carry on later.
- **HDR output** (HDR10), with an adjustable paper white.
- **SMAA** edge smoothing for when no upscaler runs.
- **Graphics presets:** *Auto* reads your graphics card and picks the upscaler (DLSS on GeForce RTX,
  FSR 4 on Radeon RX 9000, FSR 3.1 elsewhere) and a preset for its video memory. *Low*, *Medium*,
  *High*, *Ultra* and *Custom* are there too, in the launcher and in the in-game menu.
- **Intel XeSS** upscaling in the upscaler list, on most recent graphics cards (made for Intel Arc;
  Auto does not pick it, as it is not tested on Arc yet). Upscaling only: Intel's XeSS frame
  generation exists for DirectX 12 only, and OWL runs on Vulkan.

**Fixes**
- **No more one-frame lighting flashes** (a stale texture-cache bug that made lamps and the ambient
  light flicker several times a second).

**Smoothness**
- **Shaders built ahead of time:** OWL ships a list of 9,433 shader variants and 12,156 pipelines (made from players'
  lists and a sweep of every chapter) and builds them from your own game files before the first frame: about a
  minute once, then about 20 seconds more at each start (it can be switched off). That means fewer compile pauses
  when a level shows something new; it does not remove every stutter.
- **Share your shader list** (see below): each release builds more shaders ahead of time.
- **Frame generation** (DLSS and FSR 3.1) that really adds frames: about twice the FPS on screen. HDR output is switched
  off while it is on. 3x and 4x are offered on GeForce RTX 50 cards and are untested.
- **Even frame pacing**, uncapped loading screens, and on Intel hybrid CPUs (12th gen and later) the
  graphics threads get performance cores of their own.

**Speed and feel**
- **Profile-guided build:** the game's code is optimised for how it actually runs (about 10-13% more
  FPS), plus CPU speed fixes taken from BlackPope215's fork (about 17-22% more FPS in our tests).
- **NVIDIA Reflex** for lower input delay.
- **DualSense:** optional adaptive triggers, gyro aiming, and the light strip (the game's colours,
  your own, or off).

**Controls**
- **Mouse aiming that feels like a PC shooter:** turn smoothing off for the mouse (1:1 turns), aim
  assist, aim-down-sights sensitivity and sprint turn speed, set separately for mouse and keyboard
  and for the controller.
- **OWL stick aiming:** the right stick turns in step with how far you push it, like the mouse.
- **Rebind keys and buttons in game** (Insert menu); button prompts follow at once, keypad keys
  included.

**Extras**
- **Photo mode (F8):** free camera, frozen world, no HUD.
- **7.1 surround** for spatial sound on headphones (Windows Sonic, Dolby Atmos, DTS Headphone:X).
- **DLC folders:** add your own extracted map packs, co-op packs and unlocks.
- **Trophies:** earn them in game with a PS4-style pop-up and chime (you can turn pop-ups off in the Insert menu). A new Trophies page in the launcher lists them by grade, with the date you earned each one. Trophy names and descriptions need your own trophy key, entered on the Trophies page (it links to where to find it). Without the key, trophies still unlock, but show as "Trophy #12" and so on instead of their real names.

**Launcher**
- A clearer launcher: *Graphics* and *Display & sound* pages, short help on every option, the current
  setup on the Play page, and HDR, Reflex and SMAA next to everything else.
- **Check my setup:** game files, version and region, paths, driver, video memory, disk space and
  more, each problem with a fix in plain words.
- **Create support file** (Help & setup): one zip with your logs, options and PC parts, without your
  Windows user or PC name. **Benchmark results** from your last session, and **auto-undo** if new options break
  the game.
- Frame rate limits of 30, 60, 120, 144, 240 or unlimited.
- **RecompLauncher** can install, update and start OWL.
- The launcher's updates come from OWL's own releases only.

The [changelog](CHANGELOG-OWL.md) has every change, with how each one was found and measured.

<p align="center"><img src="docs/images/owl/launcher-graphics.png" alt="The OWL launcher: Graphics page with the Ultra preset" width="800"></p>

## Screenshots

| | |
|:---:|:---:|
| <img src="docs/images/owl/gallery-vekta-city.jpg" alt="Vekta City from the free camera: white towers and a helipad in afternoon sun, no HUD" width="400"> | <img src="docs/images/owl/gallery-firefight.jpg" alt="A forest firefight frozen in photo mode, with Helghast soldiers in sun rays" width="400"> |
| Vekta City, free camera (chapter 4) | A firefight frozen in photo mode (chapter 2) |
| <img src="docs/images/owl/gallery-owl-tab.png" alt="The pause menu's OWL tab listing its nine pages, from Display to Check my setup" width="400"> | <img src="docs/images/owl/gallery-frame-generation.jpg" alt="A firefight with frame generation on; the OWL counter in the corner reads 120 FPS" width="400"> |
| The OWL tab in the pause menu | Frame generation 2x: 60 rendered frames, 120 on screen |
| <img src="docs/images/owl/gallery-button-prompts.png" alt="The main menu with PS4, Xbox, Nintendo, DualSense and keyboard button icons, and the launcher setting that picks them" width="400"> | <img src="docs/images/owl/gallery-photo-mode.jpg" alt="The same moment twice: the normal view with the HUD, and photo mode with the HUD hidden" width="400"> |
| Button icons for PS4, Xbox, Nintendo, DualSense or keyboard | Photo mode (F8): time stops and the HUD goes away |
| <img src="docs/images/owl/gallery-launcher-controller.png" alt="The launcher's Controls page with the DualSense options: adaptive triggers and player lights" width="400"> | <img src="docs/images/owl/gallery-launcher-xess.png" alt="The launcher's upscaler list opened: AMD FSR 3.1, AMD FSR 4, NVIDIA DLSS and Intel XeSS" width="400"> |
| DualSense options in the launcher | New in 1.3: Intel XeSS joins FSR and DLSS |

<sub>OWL 1.3.0 on a GeForce RTX 4090 at 2560x1440, Ultra, DLSS Full resolution (DLAA).</sub>

## What you need

OWL runs on Windows PCs with a Vulkan 1.3 graphics card. So far it has been tested on one PC, so the table says honestly what was really tried.
"Simulated" means a big card was made to behave like a smaller one for a test; "estimate" means a careful guess from how the game works, not a test.

| | Minimum | Recommended | Best |
|---|---|---|---|
| Aim | It starts and plays at 1080p on the Low preset. No promises. | 1080p, aiming for 60 FPS | 1440p or 4K, upscalers, the AI texture pack |
| Graphics card | Vulkan 1.3, 6 GB of video memory. *4 GB: simulated only, experimental.* | Vulkan 1.3, 8 GB of video memory. *Simulated; not yet confirmed on a real 8 GB card.* | 12 GB or more. *Tested on a GeForce RTX 4090 only.* |
| Processor | 6 cores / 12 threads (about Ryzen 5 3600 or Core i5-10400). *Estimate.* 4-core processors are not recommended; reports welcome. | 8 cores. *Estimate.* | Ryzen 7 5800X3D or faster. *Tested (the only processor tried).* |
| Memory (RAM) | 16 GB, Windows page file on automatic. *8 GB not tested.* | 16 GB | 32 GB. *Tested.* |
| Disk space | About 55 GB for the game dump, plus OWL (about 0.4 GB) and its shader cache (about 19 GB on disk, in about 33,000 files, once the full shipped list has been built; measured on one PC; it can live on another drive: Advanced > Storage) | same | plus the AI texture pack (size: to measure) |
| System | Windows 10 (1903+) 64-bit. *Not tested on Windows 10.* | Windows 11 64-bit | Windows 11 64-bit |
| Game | Your own dump of Killzone Shadow Fall, version 01.81 (US, CUSA00190). Other versions and regions are untested. | | |

- **Tested on:** GeForce RTX 4090, Ryzen 7 5800X3D, 32 GB RAM, Windows 11. True 4K (DLAA) with the Best texture pack runs at about 77-93 FPS in chapter 2. We cannot say what other hardware will do. **NVIDIA is what we tested; AMD and Intel reports are welcome.**
- **Small graphics cards:** with a 4090 held to 4 GB, the first part of chapter 2 ran at 60 FPS without running out of memory. That is a simulation: a real 4 GB card may still struggle or close.
- **720p:** the *Render resolution* list has 720p. It makes the game lighter for the graphics card's speed; it does not save video memory.
- **Windows memory:** the game asks Windows for about 5.5 GB at start and needs a lot of free virtual memory (RAM plus page file) while a level loads, up to about 15-18 GB on our PC. If the game closes with "error 1450", turn on *Automatically manage paging file size for all drives* (Settings > System > About > Advanced system settings > Advanced > Performance Settings > Advanced > Virtual memory) and restart, and keep some free space on drive C:. With little free memory the first-run shader warm-up is shortened or skipped on its own.
- The launcher's **Check my setup** shows your video memory, free disk space and Windows virtual memory, and greys out options your card probably cannot handle. Leave the preset on **Auto**.

## Getting started

1. Download the latest zip from [Releases](../../releases/latest) and unzip it anywhere outside
   "Program Files". (RecompLauncher can install and update OWL too, but it can take a little while
   to show a new version; the Releases page always has the newest.)
2. Open **Killzone Shadow Fall OWL.exe** and choose your dump's folder (the one holding `eboot.bin`).
3. Leave the graphics preset on **Auto**, or pick one.
4. Optional: *Graphics → AI texture pack → Build*. It downloads two free tools once (texconv, about
   1 MB, and Real-ESRGAN, about 45 MB) and runs in the background.
5. Press **PLAY**. In game, open the **OWL** tab in the main menu's Settings or the pause menu's
   Options, or press **Insert** (**R3 + L2** on a controller) for the OWL menu.

Your saves and settings live in `user\` next to the launcher, and updates never touch them.

## How OWL was made

- **The base:** Lesca's port runs the game's own PS4 code natively on the PC's CPU and translates its
  graphics to Vulkan with the [shadPS4](https://github.com/shadps4-emu/shadPS4) video core. It grew out
  of the native-port technique of the Bloodborne, Uncharted, inFAMOUS and God of War III PC ports.
- **Built with:** C and C++ (clang, MSYS2 CLANG64), Vulkan, Python with pywebview for the launcher,
  AMD FSR 3.1 / FSR 4, NVIDIA DLSS and Reflex, Intel XeSS, and Real-ESRGAN plus Microsoft's texconv
  for the texture packs.
- **Made with Claude.** OWL was developed by Buser with [Claude Code](https://claude.com/claude-code),
  Anthropic's AI coding assistant. Buser set the goals and priorities, played and tested every
  build, and approved each change. Claude wrote the code and the fixes, reverse-engineered the
  bugs (frame captures, disassembly, A/B benchmarks), and wrote the documentation. Commits co-written
  with Claude say so in their message.
- **Measured, not guessed:** speed changes were benchmarked with alternating runs at the same spot,
  and picture fixes were checked with captures before and after. The numbers are in the changelog.

## Help make OWL smoother: share your shader list

OWL ships a list of shaders it builds before you play, but it doesn't cover every level yet. Since
1.2, the launcher can prepare a list of the shader pipelines your game built that OWL's list lacks.
Press **Send on GitHub** on the Home page: it saves the file and opens a ready-made issue form, where
you drag the file in and submit. **See what's sent** shows the exact list first (shader IDs and
settings in hex, no personal data or game files). Each release then builds more shaders ahead of
time, so everyone gets fewer stutters.

## What's next

1. **Real-hardware tests:** 4, 6 and 8 GB graphics cards, AMD and Intel, Windows 10, RTX 50 frame generation (3x/4x).
2. **More shader and stutter work:** the rest of the freeze when a level starts, the shaders a level
   builds in its first frames, and more coverage from the lists players send.
3. **Updates from shadPS4 and AMD:** the remaining safe shadPS4 changes, AMD-focused shader fixes,
   and FSR 4.1.2 (that needs a Radeon tester).
4. **Visual bugs:** the over-bright room, close-up NPC faces, the lighting pulses when enemies fire
   (Lesca's issues #116, #117, #126).
5. **Real HDR with frame generation**, and real XeSS upscaling in play.
6. **Sun shadow quality** and **controller extras** (touchpad swipes for pads without a touchpad).
7. **Looking into:** a third-person camera (experimental), more bots and co-op (research only),
   and Linux and Steam Deck once Windows is solid.

## Known issues

- Not fixed: the visual problems above, and issue #19 (the game closing right after the shader step on one
  PC; OWL 1.3 adds a log line to help find it).
- Bullet marks: shots leave dark marks (decals, not see-through holes) that stay on walls and floors; tested on concrete for over a minute; on metal they can be faint or missing. One test, 1080p only.
- Lighting: some players may still see small brightness pulses when enemies fire and distant lights flickering in firefights; not traced yet.
- EU copies (CUSA00002) may still close at the campaign start: please send the game log.
- The first time you reach an area, effects can appear a moment late while their shaders compile (fewer than before).
- HDR output is not possible together with frame generation yet.
- FSR 4 freezes for a few seconds the first time you enter a level.
- Multiplayer is a beta, tested between copies on one PC; don't open the Co-op (Intercept) tab.
- Tested on one PC (NVIDIA RTX 4090); AMD and Intel reports are very welcome. PCs with 8 GB of RAM are not tested.

## Reporting bugs

Open an [issue](../../issues) with what happened and where (chapter), your graphics card, CPU and
driver, and the session's folder from `user\logs\` (launcher **Logs** button). For crashes or
picture errors, first try with *Advanced → Performance* turned off and say whether it still happens.

## Building from source

Windows with MSYS2 CLANG64: `bash build.sh` builds the game program (it uses the profile in `pgo\`
when there is one), and `bash packaging/windows/package_kzsf.sh` builds the release zip. The full
steps, including the icon made from your own dump and the optional DLSS bridge (Visual Studio 2022
and the NVIDIA DLSS SDK), are in [packaging/windows/README.md](packaging/windows/README.md) and the
[changelog's build notes](CHANGELOG-OWL.md#building-windows).

## Credits

- **Buser**: the OWL fork and launcher.
- **Claude** (Anthropic), through Claude Code: code, fixes and documentation for OWL, under Buser's direction.
- **Lesca**: the Killzone Shadow Fall PC port OWL is built on: module loader, PS4 clock fix,
  tessellation and texture fixes, fonts, VRAM reduction, shader stutter fix, FSR / DLSS, frame
  generation, mouse aim, FOV, in-game and quick menus, FSR 4, ultrawide, cheats and free camera,
  multiplayer beta and the original launcher. Its full documentation is in
  [docs/ORIGINAL-PORT-README.md](docs/ORIGINAL-PORT-README.md).
- **BlackPope215** ([fork](https://github.com/BlackPope215/killzone-shadowfall-pc)) and
  **Arsh Kumar Singh**: the geometry-shader stream-out work and CPU speed fixes OWL took in.
- **Felipe Prado**: [gow3_pc / SpartanPort](https://github.com/FelipePrado0/SpartanPort), the base
  of Lesca's port.
- **Supermedo** and **deadinside28**: [bloodborne_pc](https://github.com/deadinside28/bloodborne_pc),
  the original native port technique, and [uncharted_pc](https://github.com/Supermedo/uncharted_pc).
- **Mevlock**: [uncharted_pc](https://github.com/Mevlock/uncharted_pc-dev), the first-run shader
  warm-up from the player's own game files that OWL's is adapted from (GPL-2.0-or-later).
- **HayatoG**: [iss_pc](https://github.com/HayatoG/iss_pc) (shader permutation and cache fixes,
  driver pipeline cache, texture LOD bias).
- **shadPS4 team**: the [shadPS4](https://github.com/shadps4-emu/shadPS4) video core.
- **clearfeather**, **pearlxcore** ([KillzoneShadowFall-PC](https://github.com/pearlxcore/KillzoneShadowFall-PC))
  and **Marakesch** (the private multiplayer prototype): contributions to Lesca's port.
- **AMD** FidelityFX FSR 3.1 ([FSR-Vulkan](https://github.com/FireBurn/FSR-Vulkan)) and FSR 4
  ([FireBurn/Q2RTX](https://github.com/FireBurn/Q2RTX), MIT), **NVIDIA** DLSS and Reflex
  ([DLSS SDK](https://github.com/NVIDIA/DLSS); NVIDIA's licence is in `licenses\`), **Intel** XeSS
  super resolution ([XeSS SDK](https://github.com/intel/xess): Intel's `libxess.dll`, shipped
  unmodified under the Intel Simplified Software License, in `licenses\LICENSE-XeSS.txt` with its
  third-party notices; OWL is not endorsed by Intel),
  **Real-ESRGAN** (BSD-3-Clause) and **texconv** / DirectXTex (MIT), downloaded by the launcher
  when you build a texture pack.

## License

GNU GPL v2 or later ([LICENSE](LICENSE)), like the port it is based on. Third-party components keep
their own licences. Killzone Shadow Fall itself is not covered: it belongs to Sony Interactive
Entertainment, and you need your own copy.
