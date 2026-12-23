#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Startup graphics options of gow3.ini (gpu/shim/gow3_graphics.h) for run.py.

The in-game menu and the launcher write them; run.py turns them into environment variables at
every start, so "Apply and restart" uses the new values. After a restart the game confirms them
(restart_unconfirmed=0) once it shows frames; when a launch never did, the next start goes back to
the last confirmed values.
"""
import json
import locale
import os
import time
from pathlib import Path

RESOLUTIONS = ('native', '480p', '720p', '1440p', '1800p', '4K')
RESOLUTION_PREFIX = 'Resolution Patch'
DEFAULTS = {'render_resolution': 'native', 'deferred_readback': '1',
            'stale_readback': '1', 'async_shaders': '1', 'vram_budget': 'auto'}


def read_text_any(path):
    """A settings file's text, whatever Notepad saved: UTF-8 (with or without the byte order mark) or the
    Windows code page ("ANSI", a game folder with an accent). Never raises on the bytes, only OSError."""
    data = Path(path).read_bytes()
    try:
        return data.decode('utf-8-sig')
    except UnicodeDecodeError:
        return data.decode(locale.getpreferredencoding(False) or 'latin-1', errors='replace')


def write_text_safe(path, text, tries=10):
    """Writes text as UTF-8 through a temporary file and a rename, so a crash or a full disk never
    leaves half a settings file. A target held open for a moment (antivirus, OneDrive, the indexer)
    is tried again for about a second; then the file is written in place. OSError."""
    path = Path(path)
    temp = path.with_name(f'{path.name}.{os.getpid()}.tmp')
    data = text.encode('utf-8')
    try:
        temp.write_bytes(data)
    except OSError:
        path.write_bytes(data)  # a folder that takes no new file may still take this one
        return
    for attempt in range(tries):
        try:
            os.replace(temp, path)
            return
        except PermissionError:
            if attempt == tries - 1:
                break
            time.sleep(0.1)
        except OSError:
            break
    try:
        path.write_bytes(data)
    finally:
        try:
            temp.unlink()
        except OSError:
            pass


def read_ini(path):
    values = {}
    try:
        lines = read_text_any(path).splitlines()
    except OSError:
        return values
    for line in lines:
        if '=' in line and not line.lstrip().startswith('#'):
            key, value = line.split('=', 1)
            values[key.strip()] = value.strip()
    return values


def write_keys(path, updates):
    """Rewrites `updates` in place and appends missing keys, keeping every other line."""
    path = Path(path)
    try:
        lines = read_text_any(path).splitlines()
    except OSError:
        lines = ['# gow3 settings (in-game menu: Insert / R3+L2)']
    done, out = set(), []
    for line in lines:
        key = line.split('=', 1)[0].strip() if '=' in line and not line.lstrip().startswith('#') else None
        if key in updates:
            out.append(f'{key}={updates[key]}')
            done.add(key)
        else:
            out.append(line)
    out += [f'{k}={v}' for k, v in updates.items() if k not in done]
    write_text_safe(path, '\n'.join(out) + '\n')


def startup_options(ini):
    """The startup options, normalized; unknown values fall back to the defaults."""
    options = {key: ini.get(key, value) for key, value in DEFAULTS.items()}
    if options['render_resolution'] not in RESOLUTIONS:
        options['render_resolution'] = 'native'
    for key in ('deferred_readback', 'stale_readback', 'async_shaders'):
        options[key] = '0' if options[key] == '0' else '1'
    options['vram_budget'] = vram_budget_mb(options['vram_budget'])
    return options


def vram_budget_mb(value):
    """'auto' or the video memory budget in MB ('4096'; a plain '4' or '4 GB' is read as GB): anything else,
    and numbers outside 256 MB .. 64 GB, are 'auto'."""
    text = str(value).strip().lower().replace('gb', '').replace('mb', '').strip()
    try:
        number = float(text)
    except ValueError:
        return 'auto'
    mb = int(round(number * 1024)) if 0 < number < 256 else int(round(number))
    return str(mb) if 256 <= mb <= 65536 else 'auto'


def prepare(config, state_path):
    """(options, reverted): the startup options of this launch, restoring the last confirmed
    ones when the previous launch after a restart never confirmed its own."""
    ini = read_ini(config)
    state = {}
    try:
        state = json.loads(Path(state_path).read_text(encoding='utf-8'))
    except (OSError, ValueError):
        pass
    if not isinstance(state, dict):
        state = {}
    options = startup_options(ini)
    reverted = False
    if ini.get('restart_unconfirmed') == '1':
        if state.get('attempt') and state.get('last_good'):
            options = startup_options(state['last_good'])
            write_keys(config, {**options, 'restart_unconfirmed': '0'})
            state['attempt'] = False
            reverted = True
        else:
            state['attempt'] = True
    else:
        state = {'last_good': options, 'attempt': False}
    Path(state_path).write_text(json.dumps(state, indent=2), encoding='utf-8')
    return options, reverted


def patch_names(names, options):
    """The launcher's patch list plus the game's own 720p patch when `options` choose 720p (the only
    classic resolution patch kept, for low-end GPUs; the larger ones broke the HUD and videos)."""
    names = [n for n in names if not n.startswith(RESOLUTION_PREFIX)]
    if options['render_resolution'] == '720p':
        names.append(f'{RESOLUTION_PREFIX} - 720p')
    return names


def restrict_to_available(names, available):
    """names without the patches this XML lacks (each one is reported)."""
    kept = [n for n in names if n in available]
    for name in names:
        if name not in available:
            print(f'Patches: {name} is not available for this game build: skipped', flush=True)
    return kept


def environment(options):
    env = {'GOW3_DEFERRED_READBACK': options['deferred_readback'],
           'GOW3_STALE_READBACK': options['stale_readback'],
           'GOW3_ASYNC_SHADERS': options['async_shaders']}
    # The player's video memory budget (launcher Graphics, 'Video memory budget'). The game lowers the
    # budget its texture cache and staging ring read (vk_instance.cpp ApplyVramBudget); 'auto' sets
    # nothing, so a value set by hand in the environment stays.
    if options.get('vram_budget', 'auto') != 'auto':
        env['GOW3_VRAM_BUDGET_MB'] = options['vram_budget']
    return env
