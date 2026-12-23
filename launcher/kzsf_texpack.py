# SPDX-License-Identifier: GPL-2.0-or-later
"""Build texture pack (launcher): an AI-upscaled pack made from the player's own game files.

1. Tools, downloaded once from their official releases and checked against pinned SHA-256 hashes:
   texconv (Microsoft DirectXTex, MIT) and realesrgan-ncnn-vulkan with its models (BSD-3-Clause).
2. bin/kz_texextract.exe reads the game's localcachepink lumps and streams and writes every texture's
   top level (dump format) to user/texpack-work/source.
3. tools/texpack/build_pack.py (run inside the launcher executable, --script) upscales them into
   user/texpack/<pack name>, the folder the game's Texture pack option lists.
Every step resumes where it stopped.
"""
import functools
import hashlib
import http.client
import re
import shutil
import subprocess
import urllib.request
import zipfile
from pathlib import Path

import kzsf_vram

TEXCONV = ('https://github.com/microsoft/DirectXTex/releases/download/may2026/texconv.exe',
           'dcfdec10244e02cf5037fba089c55fb7e1326b1c8181742d77d15fa5cb5eef06')
REALESRGAN = ('https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/'
              'realesrgan-ncnn-vulkan-20220424-windows.zip',
              'abc02804e17982a3be33675e4d471e91ea374e65b70167abc09e31acb412802d')

PRESETS = ('quick', 'balanced', 'best')
PACK_NAMES = {'quick': 'OWL AI pack - Quick', 'balanced': 'OWL AI pack - Balanced', 'best': 'OWL AI pack - Best'}
NO_WINDOW = getattr(subprocess, 'CREATE_NO_WINDOW', 0)


class Stopped(Exception):
    pass


def tools_dir(port_dir):
    return Path(port_dir) / 'tools'


def texconv_path(port_dir):
    return tools_dir(port_dir) / 'texconv' / 'texconv.exe'


def upscaler_path(port_dir):
    return tools_dir(port_dir) / 'realesrgan' / 'realesrgan-ncnn-vulkan.exe'


def _download(url, sha256, dest, progress, stop):
    dest.parent.mkdir(parents=True, exist_ok=True)
    part = dest.with_suffix(dest.suffix + '.part')
    digest = hashlib.sha256()
    try:
        with urllib.request.urlopen(url, timeout=60) as response, open(part, 'wb') as out:
            total = int(response.headers.get('Content-Length') or 0)
            done = 0
            while True:
                if stop.is_set():
                    raise Stopped()
                chunk = response.read(1 << 20)
                if not chunk:
                    break
                out.write(chunk)
                digest.update(chunk)
                done += len(chunk)
                progress(done, total)
    except http.client.HTTPException as error:  # a connection cut mid-file (IncompleteRead) is not an OSError
        raise OSError(f'{dest.name}: download interrupted ({type(error).__name__})') from error
    if digest.hexdigest() != sha256:
        part.unlink(missing_ok=True)
        raise OSError(f'{dest.name}: the download does not match the expected file')
    part.replace(dest)


def download_tools(port_dir, progress, stop):
    """progress(text_key, done, total)."""
    tools = tools_dir(port_dir)
    if not texconv_path(port_dir).exists():
        _download(*TEXCONV, texconv_path(port_dir), lambda d, t: progress('texpack_dl_texconv', d, t), stop)
    if not upscaler_path(port_dir).exists():
        archive = tools / 'realesrgan.zip'
        _download(*REALESRGAN, archive, lambda d, t: progress('texpack_dl_upscaler', d, t), stop)
        target = tools / 'realesrgan'
        shutil.rmtree(target, ignore_errors=True)
        target.mkdir(parents=True)
        with zipfile.ZipFile(archive) as z:
            for info in z.infolist():
                name = Path(info.filename)
                # Only plain relative paths: the archive's files land inside target.
                if info.is_dir() or name.is_absolute() or '..' in name.parts:
                    continue
                dest = target / name
                dest.parent.mkdir(parents=True, exist_ok=True)
                with z.open(info) as src, open(dest, 'wb') as out:
                    shutil.copyfileobj(src, out)
        # Some archives wrap everything in one folder: lift it.
        exe = next(target.rglob('realesrgan-ncnn-vulkan.exe'), None)
        if exe and exe.parent != target:
            for item in exe.parent.iterdir():
                shutil.move(str(item), str(target / item.name))
        archive.unlink(missing_ok=True)
        if not upscaler_path(port_dir).exists():
            raise OSError('realesrgan-ncnn-vulkan.exe not found in the download')


def _run(cmd, on_line, stop, cwd=None):
    process = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                               encoding='utf-8', errors='replace', creationflags=NO_WINDOW, cwd=cwd)
    try:
        for line in process.stdout:
            if stop.is_set():
                process.terminate()
                raise Stopped()
            on_line(line.rstrip())
    finally:
        process.wait()
    if stop.is_set():
        raise Stopped()
    if process.returncode:
        raise OSError(f'{Path(cmd[0]).name} stopped with code {process.returncode}')


def build(core, game_dir, preset, progress, stop):
    """progress(text_key, done, total, eta_seconds). Returns the pack folder name."""
    port = Path(core.PORT_DIR)
    work = Path(core.USER_DIR) / 'texpack-work'
    source = work / 'source'
    extractor = port / 'bin' / 'kz_texextract.exe'
    script = port / 'tools' / 'texpack' / 'build_pack.py'
    if not (Path(game_dir) / 'localcachepink' / 'lumps').is_dir():
        raise OSError('the game folder has no localcachepink\\lumps')
    download_tools(port, lambda key, d, t: progress(key, d, t, None), stop)

    done_marker = source / 'complete'
    if not done_marker.exists():
        pattern = re.compile(r'progress (\d+)/(\d+) files')

        def extract_line(line):
            m = pattern.match(line)
            if m:
                progress('texpack_extracting', int(m.group(1)), int(m.group(2)), None)
        args = [str(extractor), str(game_dir), str(source)]
        if preset != 'best':
            args.append('--colour-only')
        _run(args, extract_line, stop)
        done_marker.write_text('ok', encoding='utf-8')

    pack = Path(core.USER_DIR) / 'texpack' / PACK_NAMES[preset]
    pattern = re.compile(r'progress (\d+)/(\d+) eta (\d+)')

    def build_line(line):
        m = pattern.match(line)
        if m:
            progress('texpack_building', int(m.group(1)), int(m.group(2)), int(m.group(3)))
    run = core.run_command()[:1] + ['--script'] if core.FROZEN else [core.sys.executable, '-I']
    _run(run + [str(script), str(source), str(pack), '--texconv', str(texconv_path(port)),
                '--upscaler', str(upscaler_path(port)), '--preset', preset], build_line, stop)
    return pack.name


def pack_index(core, name):
    """The game's texture_pack value for a pack folder (1-based, folders with index.txt, sorted)."""
    root = Path(core.USER_DIR) / 'texpack'
    names = sorted(p.name for p in root.iterdir() if (p / 'index.txt').exists()) if root.is_dir() else []
    return names.index(name) + 1 if name in names else 0


@functools.lru_cache(maxsize=1)
def suggested_preset():
    """Best for 12 GB of video memory or more, Balanced from 8 GB, Quick below (or unknown)."""
    try:
        out = subprocess.run(['nvidia-smi', '--query-gpu=memory.total', '--format=csv,noheader,nounits'],
                             capture_output=True, text=True, timeout=5, creationflags=NO_WINDOW).stdout
        mb = max(int(x) for x in out.split())
    except (OSError, ValueError, subprocess.SubprocessError):
        mb = _vram_from_registry()
    if mb >= 12000:
        return 'best'
    if mb >= 7500:
        return 'balanced'
    return 'quick' if mb else 'balanced'


def _vram_from_registry():
    try:
        import winreg
        key = r'SYSTEM\ControlSet001\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}'
        best = 0
        with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, key) as root:
            for i in range(32):
                try:
                    with winreg.OpenKey(root, f'{i:04d}') as sub:
                        value, _ = winreg.QueryValueEx(sub, 'HardwareInformation.qwMemorySize')
                        best = max(best, kzsf_vram.registry_mb(value))
                except OSError:
                    continue
        return best
    except OSError:
        return 0
