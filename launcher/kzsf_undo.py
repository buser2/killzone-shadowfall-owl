# SPDX-License-Identifier: GPL-2.0-or-later
"""Auto-undo after a failed start, for both launcher windows and --play.

Every start copies user/settings.ini and user/launcher.json, as that start uses them, to
user/undo/start/. A run that is still going after GOOD_SECONDS reached gameplay, so its copy becomes
user/undo/good/ ("the last start that worked"). When a run ends with an error and the options
differ from the good copy, the launcher offers to put that copy back.

core is the kzsf_launcher module (paths, language, texts).
"""
import json
import os
import shutil
import subprocess

GOOD_SECONDS = 60  # past the logos and the menu's loading; a bad option fails well before this
FILES = ('settings.ini', 'launcher.json')
SHOWN = 6  # changed options listed in the question

# Not compared and not restored: the player's taste in windows and overlays, never why a start fails.
KEPT_INI = {'menu_tab', 'show_fps', 'upscaling_from_menu', 'restart_unconfirmed'}
KEPT_INI_PREFIXES = ('overlay_', 'cheat_')
KEPT_LAUNCHER = {'language', 'launcher_theme', 'launcher_gpu', 'launcher_gpu_off_pending', 'check_updates',
                 'online_nickname', 'health_seen', 'shader_share', 'launcher_browser', 'launcher_quick_closes'}
# Written by the game from what the launcher passed it (environment): launcher.json says the same.
DERIVED_INI = {'upscaler', 'frame_gen', 'frame_gen_multiplier', 'output_res', 'live_resolution', 'jitter'}
# settings.ini keys a copy from an earlier version lacks: what their absence means.
INI_IMPLICIT = {'key_map': '', 'pad_map': '', 'light_strip': 'game', 'light_strip_color': '200,30,20',
                'adaptive_triggers': '0', 'adaptive_trigger_style': 'even', 'player_lights': 'player'}
# Keys launcher.json only has once the player touched them.
LAUNCHER_IMPLICIT = {'frame_gen': 'off', 'frame_gen_multiplier': '2', 'ultrawide': 'off', 'dlc_dirs': [], 'overlays_off': False}


TEXTS = {
    'es': {
        'question': '¿Restaurar las opciones del último inicio que funcionó?',
        'changed': 'Cambiaste desde entonces:', 'more': 'y {n} más', 'default': 'por defecto',
        'on': 'sí', 'off': 'no',
        'restore': 'Restaurar', 'not_now': 'Ahora no',
        'ended': 'El juego se cerró con un error (código {code}).',
        'restored': 'Opciones restauradas. Pulsá JUGAR para probar de nuevo.',
        'failed': 'No se pudieron restaurar las opciones.',
    },
    'en': {
        'question': 'Restore the settings from the last start that worked?',
        'changed': 'Changed since then:', 'more': 'and {n} more', 'default': 'default',
        'on': 'on', 'off': 'off',
        'restore': 'Restore', 'not_now': 'Not now',
        'ended': 'The game closed with an error (code {code}).',
        'restored': 'Settings restored. Press PLAY to try again.',
        'failed': 'The settings could not be restored.',
    },
}

# Settings key -> the launcher's text key for its name.
LABELS = {'render_resolution': 'render_res', 'rcas': 'sharpen', 'mip_lod_bias': 'mip_bias',
          'game_dir': 'game_folder', 'update_dir': 'update_folder'}
ON_OFF = {'vsync', 'frame_pacer', 'fast_loading', 'fsr1', 'rcas', 'smaa', 'hdr_output', 'motion_blur', 'depth_of_field', 'bloom', 'film_grain',
          'camera_shake', 'async_shaders', 'stale_readback', 'deferred_readback', 'smart_pending', 'precompile',
          'draw_pipe', 'nowait_writes', 'fast_locks', 'discord_rpc', 'mouse_look', 'mouse_invert',
          'quick_menu', 'quick_menu_hint', 'trophy_popups', 'owl_menu', 'third_person'}


def tr(core, key, **values):
    text = TEXTS.get(core.LANG, TEXTS['en'])[key]
    return text.format(**values) if values else text


def _folder(core, name):
    return core.USER_DIR / 'undo' / name


def _copy(source, target):
    """The two option files of source into target; files source does not have are removed there."""
    target.mkdir(parents=True, exist_ok=True)
    for name in FILES:
        if (source / name).is_file():
            shutil.copyfile(source / name, target / (name + '.new'))
            os.replace(target / (name + '.new'), target / name)
        else:
            (target / name).unlink(missing_ok=True)


def snapshot(core):
    """Before a start (the options are saved): what this run uses."""
    try:
        _copy(core.USER_DIR, _folder(core, 'start'))
    except OSError as error:
        print(f'Undo: the options of this start could not be kept: {error}', flush=True)


def wait(core, process):
    """process.wait(), keeping this run's options as good once it lasted GOOD_SECONDS. The exit code."""
    try:
        return process.wait(timeout=GOOD_SECONDS)
    except subprocess.TimeoutExpired:
        pass
    try:
        _copy(_folder(core, 'start'), _folder(core, 'good'))
        print(f'Undo: the game ran {GOOD_SECONDS} s; these options are the last that worked', flush=True)
    except OSError as error:
        print(f'Undo: the good options could not be kept: {error}', flush=True)
    code = process.wait()
    if code == 0:
        _add_new_keys(core)
    return code


def _add_new_keys(core):
    """After a good run: keys the game wrote that the good copy lacks (its first save writes them all),
    so they do not show up later as changes of the player's."""
    from graphics_options import read_ini, write_keys
    good = _folder(core, 'good') / 'settings.ini'
    try:
        if good.is_file():
            old = read_ini(good)
            added = {k: v for k, v in read_ini(core.SETTINGS_FILE).items() if k not in old}
            if added:
                write_keys(good, added)
    except OSError:
        pass


def _read_json(path):
    try:
        data = json.loads(path.read_text(encoding='utf-8'))
    except (OSError, ValueError):
        return None
    return data if isinstance(data, dict) else None


def _kept_ini(key):
    return key in KEPT_INI or key.startswith(KEPT_INI_PREFIXES)


def _same(a, b):
    if a == b:
        return True
    try:  # the game writes "0.000" where the launcher wrote "0"
        return float(a) == float(b)
    except (TypeError, ValueError):
        return False


def changes(core):
    """[(key, value in the good copy or None, value now)] for the options that differ; [] without a
    good copy."""
    from graphics_options import read_ini
    good = _folder(core, 'good')
    found = {}
    old, new = _read_json(good / 'launcher.json'), _read_json(core.LAUNCHER_FILE)
    if old is not None and new is not None:
        implicit = {**core.LAUNCHER_DEFAULTS, **LAUNCHER_IMPLICIT}
        for key in sorted(set(old) | set(new)):
            if key in KEPT_LAUNCHER:
                continue
            before, after = old.get(key, implicit.get(key)), new.get(key, implicit.get(key))
            if not _same(before, after):
                found[key] = (before, after)
    if (good / 'settings.ini').is_file():
        old, new = read_ini(good / 'settings.ini'), read_ini(core.SETTINGS_FILE)
        for key in sorted(set(old) | set(new)):
            if _kept_ini(key) or key in DERIVED_INI or key in found:
                continue
            implicit = INI_IMPLICIT.get(key, core.GRAPHICS_DEFAULTS.get(key))
            before, after = old.get(key, implicit), new.get(key, implicit)
            if not _same(before, after):
                found[key] = (before, after)
    return [(key, before, after) for key, (before, after) in found.items()]


def _value_text(core, key, value):
    if value is None:
        return tr(core, 'default')
    if key in ON_OFF:
        return tr(core, 'off' if value in (False, 0, '0', 'off', '') else 'on')
    if key == 'present_mode' and value in core.PRESENT_MODES:
        return core.tr('present_modes')[core.PRESENT_MODES.index(value)]
    return tr(core, value) if value in ('on', 'off') else str(value)


def describe(core, key, before, after):
    label_key = LABELS.get(key, key)
    label = core.tr(label_key)
    if label == label_key:  # no text for it: the settings key itself
        label = key
    if key in ('key_map', 'pad_map', 'game_dir', 'update_dir', 'dlc_dirs'):
        return label  # too long to show
    return f'{label}: {_value_text(core, key, before)} → {_value_text(core, key, after)}'


def question(core):
    """What to ask after a run that ended with an error, or '' when there is nothing to restore."""
    if os.environ.get('KZSF_PRIVATE_HTTP'):  # a multiplayer room: its options are a copy made at start
        return ''
    try:
        found = changes(core)
    except OSError:
        return ''
    if not found:
        return ''
    lines = [f'• {describe(core, *change)}' for change in found[:SHOWN]]
    if len(found) > SHOWN:
        lines.append('• ' + tr(core, 'more', n=len(found) - SHOWN))
    return '\n'.join([tr(core, 'question'), '', tr(core, 'changed'), *lines])


def offer(core, code, run_dir):
    """The whole question after a run that ended with error code: what happened, then the restore
    question; '' when there is nothing to restore."""
    ask = question(core)
    if not ask:
        return ''
    hint = core.crash_hint(run_dir) if run_dir else ''
    return '\n\n'.join(text for text in (tr(core, 'ended', code=code), hint, ask) if text)


def restore(core):
    """Puts the good copy back; the KEPT keys stay as they are now, and a game or update folder that
    no longer exists does not come back. True when done. Reload the settings afterwards."""
    from graphics_options import read_ini, write_keys
    good = _folder(core, 'good')
    try:
        old = _read_json(good / 'launcher.json')
        if old is not None:
            now = _read_json(core.LAUNCHER_FILE) or {}
            for key in KEPT_LAUNCHER:
                old.pop(key, None)
                if key in now:
                    old[key] = now[key]
            for key in ('game_dir', 'update_dir'):
                if old.get(key) and not os.path.isdir(old[key]) and now.get(key):
                    old[key] = now[key]
            core.write_launcher_file(old)
        if (good / 'settings.ini').is_file():
            keep = {k: v for k, v in read_ini(core.SETTINGS_FILE).items() if _kept_ini(k)}
            shutil.copyfile(good / 'settings.ini', core.SETTINGS_FILE)
            write_keys(core.SETTINGS_FILE, {**keep, 'restart_unconfirmed': '0', 'upscaling_from_menu': '0'})
    except OSError as error:
        print(f'Undo: restore failed: {error}', flush=True)
        return False
    print('Undo: restored the options of the last start that worked', flush=True)
    return True
