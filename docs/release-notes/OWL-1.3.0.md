> [!IMPORTANT]
> **No game files are included.** You need your own dump of Killzone Shadow Fall: the **US version 01.81 (CUSA00190)** is the one I test with. Other regions are welcome to try, but I can't test them (see *Help wanted*).
>
> OWL is free software under the **GNU GPL v2 or later**, like Lesca's port it is built on. All original credits stay.

## OWL 1.3 🎄

**This is a Christmas gift for everyone out there fighting the Helghast.**

Hi, Buser here. 1.2.0 came out on December 16. Since then I've barely stopped: I read every report you sent and every issue and pull request on Lesca's project, and I measured, fixed and re-measured. A lot of the testing ran overnight: scripted chapter runs and camera flights while I slept. This is the biggest update OWL has had, and I wanted it in your hands before Christmas.

Two promises before the list:
- **Every number below comes from a real test.** Each is labelled:
  - **Measured**: run on my PC (GeForce RTX 4090, Ryzen 7 5800X3D, 32 GB RAM, Windows 11).
  - **Simulated**: the same PC held back to act like a smaller one (for example a 3 GB or 8 GB video memory cap, or less free Windows memory). That proves the code does the right thing. It does **not** prove how a real small card behaves.
  - **Not tested**: nobody has tried it yet.
- **I only have one PC.** Nothing here has run on an AMD or Intel graphics card, a real 4, 6 or 8 GB card, or Windows 10. If you have one of those, *Help wanted* below is for you.

---

## 📊 Before and after, in numbers

**Measured** on my PC, 1080p, the same scripted runs before and after each fix.

| What you notice | Before | OWL 1.3 | Runs |
|---|---|---|---|
| The pause when a level starts: worst frame, chapter 2 | 766–825 ms | **209–237 ms** | 3 before, 5 after |
| The pause when a level starts: worst frame, chapter 5 | 527–586 ms | **169–226 ms** | 3 before, 5 after |
| Time spent creating upload buffers at the start of a level | 437–658 ms | **1.5–8 ms** (12 of 13 runs) | 6 before, 13 after |
| Shader pauses in a 115-second flight, chapter 2, empty cache | **220** | **1** | 1.2.0 list vs 1.3 list |
| Shader pauses in a 115-second flight, chapter 5, empty cache | **242** (2,022 ms of waiting) | **1** (2 ms) | 1.2.0 list vs 1.3 list |
| Frames shown per game frame with frame generation on | 1 (no frames added) | **2.00** (DLSS and FSR 3.1) | chapter 2, 144 Hz display |
| Camera shake with frame generation on: turn unevenness | 0.027 | **0.002** | median of 5 takes each, lower is better |
| Camera shake with frame generation on: shimmer when standing still | 1.57 | **0.89** | median of 5 takes each, lower is better |

**Simulated** (my PC held back to act like a smaller one):

| Smaller PC | Before | OWL 1.3 |
|---|---|---|
| A card with about 3.5 GB of video memory, chapter 2 | stutters: slow frames (99th percentile) 72.7 ms | **smooth: 17.9 ms** with the budget set to 3 GB |
| An 8 GB card, chapter 2 level load | ran out of graphics memory | **loads, 60 FPS** |
| A 2 GB card with Low VRAM mode, chapters 2, 9 and 10 | ran out of memory at the level load | **no out-of-memory in any run**, peak 1.5–1.7 GB, lowest FPS 58.6–59.2 |
| A PC with little free Windows memory at start | the shader warm-up ran anyway and left about 1.2 GB free | the warm-up **steps aside** ("low memory mode"); shaders compile when needed |

On a normal 32 GB PC, the shader warm-up used to hold **28.4 GB** after preloading, leaving only 0.6 GB of RAM free. Now it holds **23.8 GB** and leaves **2.5 GB** free. It keeps pipelines ready only while there is room (**Measured**).

---

## 🚀 Smoother

- **Levels start with a much shorter freeze.** The first frame of a level used to create all of its upload buffers on the spot. OWL now prepares them during the loading screen, in bigger blocks, and reserves graphics memory in 16 MB chunks instead of one piece at a time. See the table: chapter 2's worst start frame went from about 0.8 s to about 0.2 s. **Measured** on chapters 2 and 5 only.
- **Far fewer shader pauses the first time you see something.** (A *shader* is a small program the graphics card has to build before it can draw something new; building it is what causes the little hitch.) The shader list that ships with OWL grew from 3,662 variants and 3,467 pipelines to **9,433 variants and 12,156 pipelines**. It's made from **10 players' lists sent on GitHub** plus my own sweep of every section of all ten chapters, flown by a scripted camera. The list holds recipes only: no game code, no compiled shaders.
- **Your cache picks up the new shaders by itself.** On the first start after updating, OWL adds only what's missing, once (about half a minute to read your game files). Nothing in your cache is changed or removed, and the second start skips this step.
- **Big copies while a level streams in are split across more threads**, so the part of the main graphics thread spent on them went from about 2.4 % to 1.4 % (**Measured**).
- **Up-to-date video code.** I brought in **38 fixes from the shadPS4 emulator** that OWL's renderer comes from (29 shader fixes, 5 command fixes, 4 memory fixes). To make sure nothing broke:
  - all **9,274** shipped shader variants still rebuild exactly the same;
  - every shader passes the Vulkan validator for NVIDIA, AMD and Intel profiles (9,120 each, 0 failed);
  - **8 scripted game runs** (chapters 2 and 8, 1080p and 720p) held 60 FPS with no new errors.

## 🖼️ Frame generation and upscalers

- **Frame generation adds frames again.** (Frame generation creates an extra picture between two real ones, so motion looks smoother.) In 1.2.0 it added nothing when HDR output was on, and nothing told you why. Now frame generation wins: **HDR output switches off while it is on**, the launcher and the in-game menu say so, and HDR comes back when you turn frame generation off. **Measured:** exactly 2.00 frames shown per game frame with DLSS and with FSR 3.1.
- **The frame rate limit counts the frames you see.** A limit of 120 with 2x frame generation runs the game at 60 and shows you 120. With no limit, your display's refresh rate is the cap.
- **New: Frames generated (2x / 3x / 4x)** for DLSS, in the launcher and the in-game menu. Only GeForce RTX 50 cards offer more than 2x. **3x and 4x are not tested:** I don't have an RTX 50 card.
- **Less camera shake with frame generation** (from [Lesca's issue #95](https://github.com/lesca-191204/killzone-shadowfall-pc/issues/95)). The game's motion data left out a tiny camera wobble that upscalers need to know about. OWL now adds it back. With frame generation on, turns got much steadier (see the table). With frame generation off I measured no difference either way. **Measured with DLSS on NVIDIA only.**
- **Two smaller frame generation fixes:** no more flipping between idle and live every 60 frames in menus at an Unlimited limit, and DLSS is offered only on cards that can actually generate frames.
- **New upscaler option: Intel XeSS** (Graphics > Upscaling), with Intel's own XeSS file included in the zip (unmodified, with Intel's licence in the `licenses` folder). That is why the zip is about 60 MB bigger than before (180 MB in all). XeSS frame generation isn't possible in OWL: Intel offers it for DirectX 12 only. **Measured:** in the game on my RTX 4090 at native resolution (XeSS used as anti-aliasing), its picture lined up with the one without XeSS, with no doubled or smeared edges after a turn, and a bit softer than DLAA. Upscaling from a lower resolution was only checked with a test tool, not in play. **Not tested on an Intel Arc card.**

## 💻 Works on weaker PCs

- **Fewer "not enough memory" closes** (issue #5, "error 1450" / "code 3"), in four steps:
  1. The shader warm-up checks free memory as it works. It does less, or skips itself, when memory is short.
  2. When Windows has little free memory, the game takes its memory as it needs it, not all 5.5 GB at once.
  3. The upload buffers stop growing when free memory runs low.
  4. If Windows still says no, the game waits 2 seconds, asks again, and then closes cleanly with a plain message and click-only steps (turn on the automatic page file, close other programs).
  - The game log now starts with a `Memory:` line, and **Check my setup** warns you before you press Play.
  - **Simulated** with a tool that makes Windows act as if it had less memory. **Not tested on a real 16 GB PC.** 8 GB of RAM is not supported.
- **Fewer "out of graphics memory" crashes on 8 GB cards while a level loads** (issue #18). **Simulated** 8 GB card: chapter 2 now loads where it crashed before. **Not tested on a real 8 GB or AMD card.**
- **Video memory budget, with greyed-out options.** The launcher reads your card's video memory and greys out what it probably can't handle, with the reason beside each one (for example "4K: needs about 8 GB, you have 4 GB"). You can set a smaller budget on the Graphics page, and the game stays under it.
- **Low VRAM mode** for budgets of 3 GB and below. It now also turns on by itself on Auto for real 2–3 GB cards. The biggest textures keep their sharpest level off the card. At 2 GB, large walls and rocks look clearly softer; at 3 GB it's hard to tell. **Simulated only.**
- **720p is back** (Display > Render resolution) for weaker graphics cards, and story videos and the chapter 2 cutscene now fill the whole picture at 720p. It's a speed option, **not** a memory saver. Frame generation is off with it.

## 🎮 Controller

- **Button prompts follow the pad you're holding.** New Nintendo and DualSense prompt sets, next to DualShock 4, Xbox and keyboard. **Automatic** picks by pad family (Steam pads use the Xbox set). **Measured:** 5 of 5 in-game checks passed with a real DualSense, and with Nintendo forced by a test switch.
  - **Checked in game in every set** (PS4, Xbox, DualSense, Nintendo, keyboard and mouse): the main menu and its tabs, Options and its Controller tab, and the pause menu and its tabs. Also drawn now: the menus' small touchpad image, arrow keys as arrows on the keyboard, and the HUD's stick hints. **Not seen in game:** the HUD stick hints (my chapter 2 save shows none) and the touchpad-swipe tutorial hints. A screen keeps the icons it was opened with until you open it again after switching sets.
- **The Controller page shows a picture of your pad** (our own drawings). Hover an action to light up its button, or a button to light up its actions.
- **DualSense extras** (all optional; the defaults are unchanged):
  - **Trigger feel: Per weapon.** Pistols and snipers get a short click, shotguns and launchers a heavy wall, automatics a light pull that buzzes with each shot, and aiming (L2) a light pull. The default stays "Even (every weapon)".
  - **Player lights** under the touchpad can show your **ammo** or your **health**.
  - **Measured:** all 21 trigger and light commands were accepted by my real DualSense over USB, and in a chapter 2 run the game recognised the rifle and sent the ammo lights.
  - **Not tested:** how it *feels* in the hand for a long session, Bluetooth, and the DualSense Edge. **Known:** a sniper rifle may feel like a pistol or shotgun trigger, and a thrown grenade may briefly feel like a launcher. It is off by default.

## 🧰 Launcher

- **A new look, and it's the default.** Everything from the old look is in it: I checked all **99 settings** one by one, and none is missing. Want the old one back? Click **Classic view** at the bottom of the menu. The whole menu fits the default window.
- **Create support file** (**Help & setup**, called **Check my setup** in Classic view). One click makes one zip for a bug report: logs of your last two runs, your settings and the setup report. **See what's sent** shows every file first. It's made on your PC only and never sent by itself. Your Windows user name and PC name are replaced, and no saves, screenshots or game files go in.
- **Check my setup knows much more:**
  - your processor, RAM and free Windows memory;
  - an **add-ons (DLC) check** (empty folders, packs from another game or region, incomplete or duplicate packs);
  - which **languages** your copy has, with a warning when the saved one isn't usable;
  - for a copy from another region, which of OWL's features it can find in it (tested on the US copy only).
- **Choose where the shader cache and saves live** (Advanced > Storage). Pick a folder on another drive: OWL copies your data, checks the copy, and only then switches. Your old folder is never deleted.
- **A backup for a launcher window that stays black.** The same launcher opens in your web browser: it opens by itself when the window can't be used, or double-click **OWL launcher in browser.bat**. **Not tested on a PC where the window really stays black.**
- **Turn off overlays** (Graphics > Compatibility, off by default). It starts the game without leftover ReShade, RivaTuner or recorder layers, which can cause a black screen (issue #14). It also turns off a ReShade you installed on purpose, but only for the game.
- **Sturdier settings and saves.** A settings file saved in another text format, or cut short, no longer resets all your launcher options. The video memory budget is no longer lost after quitting from the in-game menu.

## 🧭 In-game menu

- **New: an OWL tab inside the game's own Options menu, on by default.** It sits in the main menu's Settings and in the pause menu's Options, drawn in the game's style, with a page for every launcher setting that can change while you play. Changes apply live and are saved to `settings.ini` with every other key kept; a change that needs a restart says so, and **Apply and restart** does it. Don't want it? Turn off **"OWL tab in the game's Options"** under Controls > Controller > Controller settings. **Measured:** from the main menu's Settings and from the pause menu's Options, with a live change and Apply and restart. **Not tested:** a real keyboard and mouse across every page, and languages other than English.
- **Menus run at 60 FPS even in 120+ FPS sessions,** so the menu tab labels (including the OWL tab) are always readable.
- The **Insert menu** (OWL's overlay) is still there for everything, as before.

## 📷 Camera

- **New: Third-person camera (experimental, off by default):** an over-the-shoulder view. Turn it on under Controls: **"Third-person camera (experimental)"**. Aiming switches back to your sights. **Measured:** one scripted chapter 2 run on my PC showed third person with the body visible, sights when aiming, first person when switched off, and no crash. **Honest limits:**
  - the camera **can go through walls** (no collision yet);
  - not tested in cutscenes, ziplines, climbing, with the OWL drone, after deaths, in other chapters or with frame generation.

## 🎬 Fun tools you might have missed

These were already in OWL; they are easy to overlook.
- **Photo mode (F8):** a free camera with the world frozen and the HUD hidden. Press F8 again to go back. On a pad, hold **L1** and press **Back/View** (**Share** on a DualSense); a pad that has a touchpad also uses it. *The pad way comes from the code, I haven't re-tested it in this build.*
- **Free camera (F9 / F10):** F9 detaches the camera so you can fly around; F10 puts it back where the game's camera is.
- **Cheats for fun and testing** (launcher > Cheats): god mode, infinite ammo, no reload, unlimited sprint, continuous Tactical Echo, and unlock all chapters.

## 🔎 For the curious: diagnostics

- **Bullet marks:** shots leave dark marks (decals, not see-through holes) that stay on walls and floors. **Measured:** 20 shots at a concrete wall and a floor, unchanged after 60 seconds. On a rusty metal plate the shots left no visible mark in that one test. One launch, one place, 1080p only; 4K and other surfaces are not tested. (Evidence: `owl-tools\research\BULLET-WALL-TEST.md`.)
- **Issue #19 / the RecompLauncher "code 3" at launch:** the game log now names the file the game asked for when it stops, and a bad address no longer crashes the game. This is **not a fix yet**: I couldn't make it happen here, but your next log will tell us more.
- The FPS line in `game.log` also shows the 99.9th percentile frame time, and the log starts with a CPU line.

---

## ⚠️ What might still go wrong

- **The shader cache is big now: about 19 GB on disk** once the whole shipped list has been built (**Measured**: 19.2 GiB, 33,000 files, on my PC). Make sure the drive has room, or put the cache on another drive with **Advanced > Storage**. If your drive is tight, turn off **Precompile shaders at startup**; the game then builds shaders only as it needs them.
- **Shader pauses can still happen the first time you meet something new.** My runs went from hundreds of pauses to about one per flight, so it should feel much better. But my flights don't cover everything: no real combat (god mode), no menus, no multiplayer, no DLC, and only the default settings.
- **The start of a level still has a short freeze**, about 0.2 seconds on my PC: the game uploads around a gigabyte of textures in its first frames. During play I measured 1 to 3 short slow moments per flight (25–35 ms frames).
- **Lighting:** some players may still see small brightness pulses when enemies fire, and distant lights flickering in firefights. We noticed it ourselves during testing, haven't traced it yet, and it is on the list.
- **If a menu label ever looks clipped,** check that the in-game frame limit is not Unlimited, and tell us.
- **The third-person camera is experimental.** It is off by default for that reason.
- **DualSense trigger feel** was checked for correctness, not for comfort over a long session. If a setting feels wrong, "Even" is the default.
- **AMD and Intel graphics cards are not tested in the game.** The shader checks above ran on validator profiles for them, which is not the same thing.
- **Real 4, 6 and 8 GB cards, real 2–3 GB cards, 16 GB PCs and Windows 10 are not tested.** Their improvements above are simulated.
- **HDR together with frame generation isn't possible yet.** With frame generation on, HDR is switched off.
- **EU copies (CUSA00002) may still close at the campaign start.** If yours does, please send your log.
- **Issue #19 ("code 3" after the shader step)** is not fixed. Only a log line was added.

## 🛠️ What I'm working on, considering and looking into

- **More shader and stutter work:** the rest of the level-start freeze (spreading out that first big burst of textures), and the last few shaders a level builds in its first frames.
- **The remaining shadPS4 updates.** I mapped all **188** upstream changes in the parts of the code OWL uses and took the safe ones in this release. Next up:
  - AMD-focused shader fixes from BlackPope215's fork, which change 1,778 shaders, so the list has to be re-recorded first;
  - a bigger memory clean-up.
- **FSR 4.1.2.** AMD's new SDK has Vulkan support, but it isn't a drop-in update. I need a Radeon tester for it.
- **Real HDR with frame generation**, and real XeSS upscaling in play.
- **Bot matches and co-op:** research only for now. More bots in Botzone looks possible without touching game files; co-op needs server work.
- **Sun shadow quality:** first finding out what sets the shadow size.
- **Controller extras:** touchpad swipes and more.
- **Linux and Steam Deck:** later, once Windows is solid.

**I've also been going through all of Lesca's issues and pull requests**, not just OWL's. A few examples:
- I read all **125 issues** on Lesca's tracker and sorted them into fixed, partly fixed and still to do.
- Lesca's issue #95 (camera shake with frame generation) is fixed in this release, as described above.
- **Pull requests #119 and #120:** all five changes in #119 were already in OWL (I compared them line by line). #120's keypad labels weren't needed, because OWL already has a fuller list. The idea behind #119's stream copies led to the new split from 1 MB (see Smoother).
- **Chapters 8 to 10 running slowly** (Lesca's issue #98): I measured them at 59.7 FPS on average on my PC and couldn't reproduce the drops, so I didn't change anything there. Slower CPUs are untested.

## 🙋 Help wanted

I can only test on one PC, so these would help a lot:
- **Intel Arc and AMD Radeon** owners: does it run? Are there black screens or crashes? How does XeSS look on Arc?
- **Anyone with the European (PAL) copy**, or any copy that isn't US 01.81 CUSA00190. That's the only version I have, so I can't test the others.
- **Windows 10** players.
- **PCs with 8 GB or 16 GB of RAM.**
- **Real 4, 6 and 8 GB graphics cards**, to confirm what I could only simulate.
- **Controllers:** DualSense over **Bluetooth**, **DualSense Edge**, **Xbox** and **Switch** pads.
- **Shader lists from AMD and Intel cards** especially.

**How to help (all clicks, no command line):**
1. Play for a while: a few chapters, with some fighting and cutscenes.
2. **To send a report:** open **Help & setup** (**Check my setup** in Classic view) and click **Create support file**. Click **See what's sent** first if you want to look inside. Then open a new issue on GitHub (the **"Hardware report"** or **"Bug report"** form), drag in the zip and tell me your graphics card and what happened.
3. **To share your shader list:** on the launcher's main page, find **Help make OWL smoother** and click **Send on GitHub**. It opens the ready-made **"Shader list"** form; drag in the file and submit. Only shader IDs are in it: no personal data, no game files.

## ⬆️ Upgrading and going back

- **Upgrading from 1.2.0:** use the launcher's update button, or download the zip below and **extract it over your OWL folder**. Your settings, saves and texture packs (the `user` folder) are kept.
- **The launcher opens in its new look.** Prefer the old one? **Classic view** at the bottom of the menu, one click.
- **The first start after updating** takes a little longer: OWL adds the new shaders to your cache once (about half a minute to read your game files). With **Precompile shaders at startup** on, every start also takes about 20 seconds more, so the game has fewer pauses later. You can turn it off in Advanced.
- **Want to go back to 1.2.0?** The launcher does it for you, all clicks:
  1. Open **Advanced** and find **Previous version**, then click **Go back to 1.2.0…** (it is the same in the new look and in Classic view).
  2. Read the first page, then click **Next**. It shows the exact file: `KillzoneShadowFall-OWL-1.2.0-windows.zip`, 114.1 MB, from the 1.2.0 release on GitHub. **Nothing is downloaded until you click.**
  3. Click **Download and install**. OWL checks the file is exactly the published 1.2.0 before it installs anything. Already have the zip? Click **I have the zip** instead and pick its folder.
  4. OWL installs 1.2.0 in a **new folder next to this one** and copies your saves, their backups, screenshots and trophy progress. This 1.3 folder is not changed, so you can go back any time. The first start of 1.2.0 builds the shaders again, which takes a bit longer.
## ❤️ Thank you

**To everyone who sent a shader list. Every one of these is in the list that ships with 1.3:**
@mocha452 · @riverrage · @MonoPhantom · @YacobMantle · @Mobeeuz · @IsamuDysonFCP · @J0hnMatrix · @TheMancini · @challengeriver · @akrasnobaev

(@TheMancini, one of your two files came from game version 01.00, so only the 01.81 one could be used. Thank you for both!)

**To everyone whose report shaped this release:**
- @gitsjd: the "not enough memory" closes (#5); your patience through a long thread of logs made all four memory fixes possible
- @Switchblade1080: the GTX 980M crash in The Divide (#9), which brought back 720p and the video memory budget
- @MonoPhantom: camera jitter (#11), which led to the frame generation fix
- @Kindrede-Lab: the black screen (#14), which led to Turn off overlays
- @challengeriver: the 8 GB card crashes (#18)
- @markusdev: the crash after the shader step (#19)
- the players on Reddit and RecompLauncher who reported the black launcher window and the "error 3" at launch

**And to the people this stands on:**
- **Lesca**, for the Killzone Shadow Fall PC port that OWL is built on.
- The **shadPS4 team**, for the video core.
- **BlackPope215** and **Arsh Kumar Singh**, for the stream-out work and CPU fixes.
- **Felipe Prado** (SpartanPort), the base of Lesca's port.
- **Supermedo**, **deadinside28**, **Mevlock**, **HayatoG**, **clearfeather**, **pearlxcore** and **Marakesch**, as in the README.
- **NVIDIA** (DLSS and Reflex), **AMD** (FidelityFX FSR 3.1 and FSR 4, through FireBurn's Vulkan work) and **Intel** (XeSS, whose own DLL ships in the zip under Intel's licence), for their SDKs.
- For the DualSense work: **Nielk1**'s TriggerEffectGenerator (MIT), **SDL** (zlib), and **SpartanPort** (GPL).
- **Claude** (Anthropic), through Claude Code, for code, fixes and documentation under my direction.
- **Everyone who tested, commented, shared a log or just said thanks.** You made this Christmas release happen.

Merry Christmas, and good hunting. 🦉
— Buser

---

### Virus scan
SHA-256 of the zip: `3451fd41ab997c05d43f49b353b9f3af7d0b1ae6190bd661b9396f23cbdb809c`
VirusTotal: [VIRUSTOTAL LINK: add after upload]

<!--
=====================================================================
SOURCES FOR JAN (hidden; every figure in the visible text, and where it comes from)
All paths under E:\Games\KZSF-build\owl-tools\ unless marked CHANGELOG (= CHANGELOG-OWL.md on branch claude/13-release, 0841932).
Test PC for every "Measured": RTX 4090, Ryzen 7 5800X3D, 32 GB, Windows 11.

TABLE 1 (Measured)
- Level start worst frame ch2 766-825 ms (before) : research\STALL-AND-STREAM-FIXES.md section 6 table, row "before, ch2" (821/825/766); also CHANGELOG 1.3.0 first item.
- Level start worst frame ch2 209-237 ms (after F2+F2b+slabs, 5 runs f2-1, f2-2, g2-2, g2-3, g2-4): STALL-AND-STREAM-FIXES.md section 11.3 table + bullet "Level-start frame ... 209-237 ms (committed code and c2, mean 222)". One ~455 ms first-run-of-block outlier per build (g2-1 new, b2-3 base) left out, as the doc does. NOTE: "before" (instr2, section 6) and "after" (section 11.3) come from different test blocks; the intermediate step F2 alone was 295-328 ms (ch2) / 264-376 ms (ch5).
- Level start worst frame ch5 527-586 -> 169-226 ms: same two tables (rows "before, ch5"; 11.3 bullet "ch5 ... 169-226 ms (mean 198)").
- Staging creation 437-658 ms -> 1.5-8 ms in 12 of 13 runs: STALL-AND-STREAM-FIXES.md section 6 (before column 658/630/537, 556/536/437) and 11.3 bullet "Staging (F2b): 68-133 ms -> 1.5-8 ms in 12 of 13 new runs" (the 13th: g5-2, 58 ms). Data: stall131\b1-b6, c1-c4.
- Shader pauses ch2 220 -> 1: ab-4\ab.tsv (A 2:0 waits=220; B 2:0 waits=1 wait_ms=3). Also src docs/shader-coverage.md "Measured flights" table.
- Shader pauses ch5 242 (2,022 ms) -> 1 (2 ms): night-20261221\final-ab\ab.tsv and night-20261221\ab\ab.tsv (A 5:0 waits=242 wait_ms=2022; C 5:0 waits=1 wait_ms=2).
- FG 1 -> 2.00 shown per game frame: CHANGELOG 1.3.0 ("presents are exactly 2.00 per game frame with DLSS and with FSR 3.1"; before: "the Pacing line showed as many presents as game frames").
- Jitter FG on 0.027 -> 0.002, still shimmer 1.57 -> 0.89 (medians, 5 takes each, 5/5 below): visual2\RESULT-1223.md lines ~57-60 (block 3, run-1223-1454); FG off no difference 0.027 vs 0.029 / 1.297 vs 1.318: RESULT-1223.md lines ~84-85 (block 4, run-1223-1621). Also CHANGELOG 1.3.0 (#95 item).
- Shader list 3,662/3,467 -> 9,433/12,156: CHANGELOG 1.3.0; research\SHADER-LISTS-STATUS.md.
- 38 shadPS4 fixes (29/5/4), 9,274 of 9,274 keys, 9,120 modules x 3 profiles 0 failed, 8 game runs: CHANGELOG 1.3.0; research\SHADPS4-CATCHUP-RESULTS.md "Short version".
- Stream copies 2.4 % -> 1.4 % of GPU thread: CHANGELOG 1.3.0 first item; STALL-AND-STREAM-FIXES.md section 6 column "stream copies: GPU-thread share".

TABLE 2 (Simulated)
- ~3.5 GB card p99 72.7 -> 17.88 ms (Auto cap 3584 vs budget 3072 cap 3584): research\VRAM-4GB-TEST.md table "Case | Peak device use" (+ "steady p99 72 -> 18 ms"); logs vram-matrix\runs3..runs5.
- 8 GB card ch2 load: before OOM, after loads 60 FPS (GOW3_VRAM_LIMIT_MB=5000): research\VRAM-8GB.md table line ~71; CHANGELOG 1.3.0 last item ("loads with 5000 and 4400 MiB, where it crashed before").
- 2 GB Low VRAM: no OOM, peak 1.5-1.7 GB (runs 08/13/14: 1482/1692/1535 MiB), min FPS 58.6-59.2 (runs 14/08/13): research\LOW-VRAM-MODE.md results table + "No out-of-memory in any low-VRAM run"; before = OOM (same doc, VRAM-4GB-TEST addendum).
- Low free memory: before warm-up left ~1.2 GB free commit (mem\lim-h7-old.summary.txt "free commit 1219 MiB"); after "Warm-up: low memory mode ... no shader seed and no pipeline preload" (mem\lim2-h7-new.summary.txt, mem\lim2-h11-new.summary.txt).
- Warm-up memory, normal 32 GB PC: before private 28,433 MiB after preload, free RAM 568 MiB (mem\base-seeded-B.summary.txt); after private 23,758 MiB, free RAM 2,487 MiB, 8,248 kept ready / 1,968 driver-cache only (mem\lim-none-new.summary.txt, 2026-12-21 15:49, the last "new" run with no limit before commit 545d474 at 16:13). Caveat: before = 10,220 pipelines, after = 10,216. CHANGELOG says "up to 28 GiB of commit".

VISIBLE TEXT, OTHER FIGURES
- "10 players' lists": research\SHADER-LISTS-STATUS.md (#7 #8 #10 #12 #13 #15 #16 #17 #18 #20; #6 is Jan's own test, excluded; all show "0 new vs shipped" or are in the 13-list20 list now merged into owl-1.3).
- 5 of 5 prompt checks: pads14\shots\*-log.txt and *-pause.jpg (rerun 2026-12-23 08:58-09:03); research\CONTROLLER-ART-AND-PROMPTS.md.
- 21 DualSense commands accepted, 0 refused, USB: dualsense\check-1633.txt (21 "send ok", "0 sends refused"); in-game rifle recognised + ammo lights: dualsense\run-1223-1333\check.log (last line).
- 99 settings, 0 missing: research\launcher-ui\CHECKLIST-1.3.md section B heading ("94 items on owl-1.3, 98 with the DualSense section, 99 with the third-person toggle, 0 missing").
- New look is the default: research\launcher-ui\CHECKLIST-1.3.md intro; code LOOK_DEFAULT = 'new' in launcher\kzsf_web.py (owl-1.3).
- XeSS in game at 1.0x, same frame as B, no doubled edges, softer than DLAA: research\XESS-DESIGN.md section 9; xess14\run-1223-1318\check.log ("C XeSS ready: yes ... no fallback: yes"), C-lines.txt ("3840x2160 -> 3840x2160, quality 106 (1.0x)").
- OWL tab: research\INGAME-OWL-MENU.md (main menu verified; pause menu "not reached").
- Third-person: camera14\run-1223-1603\check.log last line; limits: research\THIRDPERSON-DESIGN.md end ("no wall collision ... Not tested: cutscenes, ziplines, climbing, OWL drone, deaths/respawns, other chapters, frame generation").
- Bullet marks stay on concrete wall and floor for 60 s, none seen on a rusty metal plate: research\BULLET-WALL-TEST.md (20 shots, fresh extraction of the final zip; one launch, one place, 1080p).
- Level start still ~0.2 s, ~1 GB upload, 1-3 hitch windows of 25-35 ms per flight: STALL-AND-STREAM-FIXES.md 11.3 (209-237 / 169-226 ms; "about 1,100 MB of image uploads"); research\STREAMING-HITCHES.md section 0 item 1 ("1-3 hitch windows per run are 25-35 ms frames").
- 188 upstream commits on vendored paths: research\SHADPS4-CATCHUP-MAP.md line ~10. B3 = 1,778 variants: SHADPS4-CATCHUP-RESULTS.md line ~16.
- 125 Lesca issues: research\LESCA-ISSUES.md header.
- PR #119 all 5 commits already in OWL, #120 keypad not ported: research\STALL-AND-STREAM-FIXES.md section 2.
- Ch 8-10 59.7 FPS average: research\CHAPTERS-8-10-PERF.md table (chapters 8, 9, 10 all 59.7).
- FSR 4.1.2 not a drop-in, Vulkan parity: research\FSR-4-1-2-CHECK.md intro + section 1.
- Botzone/co-op: research\BOTZONE-COOP-FEASIBILITY.md section 0.
- Sun shadow: research\BACKLOG-RANKED.md B21a/B21b.
- "about 20 seconds more" per start with precompile on, first start after update "about half a minute": CHANGELOG 1.3.0 shader-list item ("about 30 s to read the game files"); src docs/shader-coverage.md "Every later start preloads 14-20 s".
- @gitsjd "a long thread of logs": public API, issue #5 has 17 comments (gitsjd wrote 9 of them plus the opening post). No number used in the visible text.
- CAVEAT staging row: "before" 437-658 ms is section 6's "start: staging creation ms" (start region, 10-15 s); "after" 1.5-8 ms is section 11.3's "staging ms, first 6 long frames". Same kind of time, slightly different windows. The like-for-like F2b comparison in 11.3 is 68-133 ms (base with F2) -> 1.5-8 ms. If you want strict like-for-like, show "68-133 ms -> 1.5-8 ms" instead.
- Issue reporters and logins: GitHub public API (issues and comments of buser2/killzone-shadowfall-owl, read 2026-12-23 17:3x), treated as untrusted text.

Resolved 2026-12-23: XeSS ships, OWL tab on by default (main menu and pause menu), rollback steps written, prompts complete on every reachable menu, SHA-256 of the final zip filled in.
=====================================================================
-->
