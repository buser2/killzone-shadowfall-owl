# gow3 on Windows

The port builds and runs natively on 64-bit Windows 10 (1903+) / 11 with the same sources as
on Linux. Players: see `README-Windows.txt` (it ships in the package).

## Build

Install [MSYS2](https://www.msys2.org) (`winget install MSYS2.MSYS2`), open the
**MSYS2 CLANG64** shell and install the toolchain and libraries (the counterpart of
`shell.nix`):

```bash
pacman -S --needed git patch \
  mingw-w64-clang-x86_64-{toolchain,cmake,ninja,pkgconf,python} \
  mingw-w64-clang-x86_64-{vulkan-headers,vulkan-loader,vulkan-memory-allocator,glslang} \
  mingw-w64-clang-x86_64-{sdl3,fmt,boost,robin-map,xxhash,ffmpeg,zydis} \
  mingw-w64-clang-x86_64-{spirv-tools,spirv-headers,spirv-cross}
```

magic_enum, miniz and xbyak (not packaged by MSYS2) are submodules under `gpu/third_party/`.
Before packaging, also install Windows Python 3.10+ from python.org with Tk support; the
packaging script uses it to create its private Python environment.
Then, in the repository, build with MSYS2 CLANG64:

```bash
git submodule update --init --recursive
bash build.sh                           # out/gow3-probe.exe (the game), out/kz_texextract.exe
bash packaging/windows/package_kzsf.sh  # out/kzsf-stage/: Killzone Shadow Fall OWL.exe + DLLs
```

DLSS (optional): `DLSS_SDK_ROOT=<NVIDIA/DLSS checkout> bash packaging/windows/build_dlss_kzsf.sh`
(Visual Studio 2022) builds `gow3_dlss.dll` and copies NVIDIA's DLLs and licence for the package.

The launcher is `launcher/kzsf_launcher.py` (web window `launcher/kzsf_web.py` + `launcher/web/`,
classic Tk window with `KZSF_LAUNCHER_UI=tk`). The package freezes it with PyInstaller into
`Killzone Shadow Fall OWL.exe`, which also runs `run.py` (`--run`) and the preparation scripts
(`--script`): players need no Python. `run.py` is the Windows `run.sh`; from a source tree it
adds `C:\msys64\clang64\bin` (or `$MSYS2_ROOT`) to `PATH` for DLLs.
`scripts/patches.py` finds the game's patch sites by signature rather than one `eboot.bin` hash;
each unmatched patch is skipped and reported.

The old God of War III launcher (`gow3_launcher_win.py`), its package script and the Linux
AppImage packaging were removed from the OWL fork (2026-12-10); a Linux build around the Killzone
launcher is planned (Bazzite).

## Releasing

1. Set `OWL_VERSION` (launcher), the first line of `LEEME-README.txt`, the `## OWL <version>` entry
   in `CHANGELOG-OWL.md` and `docs/release-notes/OWL-<version>.md` (from `TEMPLATE.md`); commit.
2. `bash packaging/windows/package_kzsf.sh`
3. `bash packaging/windows/release_check.sh` (only reads; prints PASS / WARN / FAIL).
4. Upload the zip to VirusTotal by hand, **paste the scan link into the release notes**, commit and
   run the check again.
5. Tag, push and create the GitHub release (the check prints the commands).

## What is different from Linux

| Linux | Windows |
|---|---|
| `mov rax, fs:[0]` rewritten to `gs:[0]`, GS base set with `arch_prctl` | GS is the TEB and cannot move. The loader rewrites the displacement to `gs:[0x1480 + 8*slot]` (the TEB's `TlsSlots[slot]`, same 9-byte instruction) and each guest thread keeps its TCB in that TLS slot. The slot is claimed first thing in `main` (Vulkan drivers take many). |
| One memfd for direct + flexible memory, `mmap(MAP_FIXED)` views | A pagefile-backed section; the PS4 range 64 GiB–1 TiB is reserved as one placeholder and views replace placeholders (`VirtualAlloc2`/`MapViewOfFile3`, as in shadPS4). Partial unmaps split views and restore page protections (GPU tracking). |
| `-no-pie`, heap below 1 TiB | `--disable-high-entropy-va`: heaps and thread stacks stay low and out of the PS4 range. |
| SIGSEGV handler, `sigsetjmp` recovery | Vectored exception handler; `gow3_setjmp`/`gow3_longjmp` (`src/compat_win.c`) restore all Win64 callee-saved registers without SEH unwinding (guest frames have no unwind data; clang's `__builtin_longjmp` restores a wrong frame pointer on Win64). |
| Guest thread stacks from `runtime_low_map` | Windows allocates them, fully committed (`pthread_attr_setstacksize`): guest code has no stack probes and would skip the guard page. The main thread stack is 16 MiB committed. |
| glibc `nanosleep`, monotonic condition variables | High-resolution waitable timers (`compat_sleep_ns`; winpthreads' sleep rounds to 15.6 ms); semaphore deadlines use `CLOCK_REALTIME` (winpthreads rejects monotonic condition variables). |
| `libgow3gpu.so` | `libgow3gpu.a`, linked into `gow3-probe.exe` by CMake (`gpu/CMakeLists.txt`), with a manifest for UTF-8 paths and long paths. |
| `execlp bash run.sh` (in-game restart) | `run.py` puts its command line in `GOW3_RESTART_COMMAND`; the new launch waits for the old process (`--after PID`). The launcher keeps the game in a job object. |
| Mod overlay with symlinks | Symlinks when allowed (Developer Mode), else junctions for folders and hard links for files. |

Diagnostics added on the way: `GOW3_FRAME_DUMP_TRIGGER=<file>` writes the guest display buffer
and the presented image of the next frame to `GOW3_DUMP_DIR` (raw 32-bit pixels), which also
works for menus and movies.

Linux-specific features include watchdog/`--timeout` thread dumps (Linux signals), userfaultfd
tracking (`GOW3_UFFD`), MangoHud and PGO (GCC flags). Many Python and C/C++ tests run on Windows;
some tests still require Linux APIs. See the root README and `gpu/CMakeLists.txt` for test commands.
