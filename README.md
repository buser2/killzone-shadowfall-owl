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

**Fixes**
- **Bullet holes appear again.** Pipelines restored from the cache lost their vertex input, so the
  game never found a surface to put a decal on.
- **No more one-frame lighting flashes** (a stale texture-cache bug that made lamps and the ambient
  light flicker several times a second).

**Speed and feel**
- **Profile-guided build:** the game's code is optimised for how it actually runs (about 10-13% more
  FPS), plus CPU speed fixes taken from BlackPope215's fork (about 17-22% more FPS in our tests).
- **NVIDIA Reflex** for lower input delay.
- **DualSense:** optional adaptive triggers, gyro aiming, and the game's light bar colour.

**Launcher**
- A clearer launcher: *Display* and *Graphics* pages, short help on every option, the current setup
  on the Home page, and HDR, Reflex and SMAA next to everything else.
- The launcher's updates come from OWL's own releases only.

The [changelog](CHANGELOG-OWL.md) has every change, with how each one was found and measured.

<p align="center"><img src="docs/images/owl/launcher-graphics.png" alt="The OWL launcher: Graphics page with the Ultra preset" width="800"></p>

## Getting started

| | |
|---|---|
| System | Windows 10 (1903+) or 11, 64-bit |
| Graphics | Vulkan 1.3. About 6 GB of video memory for 1080p-1440p, 8 GB or more for 4K; the AI texture pack needs more |
| Memory | 16 GB |
| Game | Your own dump of Killzone Shadow Fall, **version 01.81** (CUSA00190 tested; other regions untested) |
| Tested on | GeForce RTX 4090 at 4K: true 4K (DLAA) with the Best texture pack runs at about 77-93 FPS in chapter 2 |

1. Download the latest zip from [Releases](../../releases/latest) and unzip it anywhere outside
   "Program Files".
2. Open **Killzone Shadow Fall OWL.exe** and choose your dump's folder (the one holding `eboot.bin`).
3. Leave the graphics preset on **Auto**, or pick one.
4. Optional: *Graphics → AI texture pack → Build*. It downloads two free tools once (texconv, about
   1 MB, and Real-ESRGAN, about 45 MB) and runs in the background.
5. Press **PLAY**. In game, **Insert** (or **R3 + L2** on a controller) opens the OWL menu.

Your saves and settings live in `user\` next to the launcher, and updates never touch them.

## How OWL was made

- **The base:** Lesca's port runs the game's own PS4 code natively on the PC's CPU and translates its
  graphics to Vulkan with the [shadPS4](https://github.com/shadps4-emu/shadPS4) video core. It grew out
  of the native-port technique of the Bloodborne, Uncharted, inFAMOUS and God of War III PC ports.
- **Built with:** C and C++ (clang, MSYS2 CLANG64), Vulkan, Python with pywebview for the launcher,
  AMD FSR 3.1 / FSR 4, NVIDIA DLSS and Reflex, and Real-ESRGAN plus Microsoft's texconv for the
  texture packs.
- **Made with Claude.** OWL was developed by Buser with [Claude Code](https://claude.com/claude-code),
  Anthropic's AI coding assistant. Buser set the goals and priorities, played and tested every
  build, and approved each change. Claude wrote the code and the fixes, reverse-engineered the
  bugs (frame captures, disassembly, A/B benchmarks), and wrote the documentation. Commits co-written
  with Claude say so in their message.
- **Measured, not guessed:** speed changes were benchmarked with alternating runs at the same spot,
  and picture fixes were checked with captures before and after. The numbers are in the changelog.

## What's next (OWL 1.1)

1. **Sharper sun shadows**, then spot-light shadows and longer shadow distance.
2. **More quality options:** volumetric light and particle lighting quality, and a built-in benchmark.
3. **Launcher:** a first-run setup (game folder, preset, texture pack) and a restyle of the launcher
   and the in-game menu in Shadow Fall's own look.
4. **Controllers:** button prompts for Xbox, Nintendo and Steam controllers, a DualSense look for
   DualSense players, and touchpad actions on controllers without a touchpad.
5. **Fixes:** a comparison with the latest shadPS4 for fixes OWL is missing, and the remaining
   visual bugs (faces turning black, sun rays, fire, some lights and shadows).
6. **Per-weapon adaptive triggers** on the DualSense.
7. **Linux / Steam Deck (Bazzite)** with FSR 4 for Radeon.
8. Last, and only if it's realistic: **ray tracing**.

## Known issues

- Faces can turn black in some scenes, and sun rays, fire and some lights or shadows can look wrong
  (inherited from the original port; on the 1.1 list).
- The first time you reach an area, effects can appear a moment late while their shaders compile.
- FSR 4 freezes for a few seconds the first time you enter a level.
- Multiplayer is a beta, tested between copies on one PC; don't open the Co-op (Intercept) tab.
- Tested on NVIDIA only so far; AMD and Intel reports are very welcome.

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
  of Lesca's port (its README is in [docs/gow3_pc](docs/gow3_pc/README.md)).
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
  ([DLSS SDK](https://github.com/NVIDIA/DLSS); NVIDIA's licence is in `licenses\`),
  **Real-ESRGAN** (BSD-3-Clause) and **texconv** / DirectXTex (MIT), downloaded by the launcher
  when you build a texture pack.

## License

GNU GPL v2 or later ([LICENSE](LICENSE)), like the port it is based on. Third-party components keep
their own licences. Killzone Shadow Fall itself is not covered: it belongs to Sony Interactive
Entertainment, and you need your own copy.
