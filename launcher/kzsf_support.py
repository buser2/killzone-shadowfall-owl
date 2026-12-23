# SPDX-License-Identifier: GPL-2.0-or-later
"""Create support file: ONE zip with what a helper needs to understand a problem, written on the
player's PC and nowhere else (the launcher never uploads anything: the player attaches the zip to the
GitHub issue themselves).

What goes in (every file is listed in MANIFEST.txt, with what it is):
  README.txt                     plain words for the player
  MANIFEST.txt                   every file, what it is, how much of it was kept
  check-my-setup.txt             the "Check my setup" report (graphics card and driver, memory, processor,
                                 Windows, game version and files, DLC count)
  system.txt                     Windows, processor, graphics cards and drivers
  paths.txt                      the SHAPE of the folders (length, depth, spaces, accents, OneDrive): no names
  addons.txt                     the add-on (DLC) folders: folder names and sizes only
  shader-cache.txt               the shader cache: seeded or not, counts and sizes
  settings.ini, launcher.json    the options (secrets and nicknames removed)
  launcher.log                   what the launcher itself wrote
  logs/<run>/game.log, errors.log   the latest run and the one before it, the last 5 MB of each

What never goes in: saves, screenshots, game files, the trophy key, anything outside the OWL folder
(only system facts are asked of Windows), anything under the player's documents. Every text goes through
scrub() (kzsf_report.py): the Windows user name becomes <user> (C:\\Users\\<user>), the PC name <pc>,
network addresses <ip> / <mac>; e-mail addresses, tokens and passwords go, and so do the names of OneDrive
business folders.

The page's hooks (kzsf_web.py Api.support_*, app.js supportCard) are all this module needs; the new
launcher look can call the same four Api methods (support_prepare, support_show, support_create,
support_cancel) and show the same texts (texts(core): 'sf_*').

core is the kzsf_launcher module (paths, version, language).
"""
import ctypes
import json
import os
import re
import threading
import time
import zipfile
from pathlib import Path
from typing import NamedTuple

import kzsf_report
try:
    import kzsf_health
except ImportError:  # a build without the health check
    kzsf_health = None

LOG_CAP = 5 * 1024 * 1024       # of each log: its last 5 MB
SMALL_CAP = 1024 * 1024         # when the zip would still be too big for a GitHub attachment
ZIP_LIMIT = 20 * 1024 * 1024    # GitHub takes 25 MB per file
TEXT_CAP = 1024 * 1024          # settings, launcher.log and the like
WALK_LIMIT = 200000             # files counted per folder at most
NAME_LIMIT = 80                 # add-on folder names listed
OUT_ENV = 'KZSF_SUPPORT_DIR'          # tests: where the zip goes instead of the Desktop
NO_OPEN_ENV = 'KZSF_SUPPORT_NO_OPEN'   # tests: do not open Explorer
PREPARED_SECONDS = 600          # a preview older than this is built again before the file is made
LOG_NAMES = ('game.log', 'errors.log')
ZIP_PREFIX = 'OWL-support-'
WARMUP_LINE = re.compile(r'(?i)(pipeline warm-up|shader warm-up|warm-up:|pipeline startup|warm-up progress)')
WARMUP_DONE = re.compile(r'Pipeline warm-up: (\d+) of (\d+) pipelines')
WARMUP_LINES = 14
ONEDRIVE_ORG = kzsf_report.ONEDRIVE_ORG
SETTINGS_KEYS_DROPPED = re.compile(r'(?i)(token|passw|secret|api[_-]?key|credential|cookie|nickname|room[_-]?code'
                                   r'|trophy_key|commid)')

TEXTS = {
    'es': {
        'card_title': 'Crear archivo de soporte',
        'card_help': 'Si algo no funciona (pantalla negra, el juego se cierra, poca VRAM), OWL junta en UN archivo '
                     'zip lo que necesita quien te ayuda. Se crea solo en tu PC: OWL no envía nada.',
        'button': 'Crear archivo de soporte',
        'preparing': 'Preparando… (unos segundos)',
        'title': 'Crear archivo de soporte',
        'intro': 'OWL va a crear UN archivo zip en tu {where}. Se crea solo en tu PC: OWL nunca lo envía a ningún '
                 'lado. Tú lo adjuntas a tu reporte de GitHub.',
        'in_title': 'Qué lleva:',
        'out_title': 'Qué NO lleva: tus partidas guardadas, capturas, archivos del juego, la clave de trofeos ni '
                     'nada fuera de la carpeta de OWL. Tu nombre de usuario de Windows y el nombre del PC se '
                     'reemplazan por <user> y <pc>, y las direcciones de red (IP) por <ip>.',
        'check': 'Compruébalo tú: «Ver qué se envía» abre la carpeta con los archivos exactos, para leerlos en '
                 'el Bloc de notas antes de crear el zip.',
        'steps_title': 'Después de crear el archivo:',
        'steps': '1. Se abre una carpeta con el archivo {name_hint}.\n'
                 '2. En tu reporte de GitHub, haz clic en el cuadro donde escribes.\n'
                 '3. Arrastra el archivo zip desde la carpeta hasta ese cuadro.\n'
                 '4. Espera a que aparezca como subido y pulsa «Comment» (Comentar).',
        'see': 'Ver qué se envía',
        'create': 'Crear archivo',
        'cancel': 'Cancelar',
        'desktop': 'Escritorio', 'owl_folder': 'carpeta de OWL',
        'done': 'Listo: {name}\n\nEstá en la carpeta que se abrió ({where}).\n\nAhora, en tu reporte de GitHub:\n'
                '1. Haz clic en el cuadro donde escribes.\n2. Arrastra ese archivo zip hasta el cuadro.\n'
                '3. Espera a que aparezca como subido y pulsa «Comment».\n\nOWL no lo envió a ningún lado.',
        'failed': 'No se pudo crear el archivo: {error}',
        'size': '{n} archivos, {size}',
        'too_big_note': 'Los registros se recortaron más para que el zip quepa en GitHub.',
        'readme_es': 'EN ESPAÑOL: este archivo lo creó OWL en tu PC para que quien te ayuda vea qué pasa. No '
                     'lleva partidas, capturas ni archivos del juego, y tu nombre de usuario de Windows está '
                     'reemplazado por <user>. Adjúntalo a tu reporte de GitHub arrastrándolo al cuadro de texto.',
    },
    'en': {
        'card_title': 'Create support file',
        'card_help': 'If something does not work (black screen, the game closes, low VRAM), OWL puts what a '
                     'helper needs into ONE zip file. It is created on your PC only: OWL sends nothing.',
        'button': 'Create support file',
        'preparing': 'Preparing… (a few seconds)',
        'title': 'Create support file',
        'intro': 'OWL is going to create ONE zip file on your {where}. It is created on your PC only: OWL never '
                 'sends it anywhere. You attach it to your GitHub issue yourself.',
        'in_title': 'What is in it:',
        'out_title': 'What is NOT in it: your saves, screenshots, game files, the trophy key, or anything outside '
                     'the OWL folder. Your Windows user name and PC name are replaced by <user> and <pc>, and network '
                     '(IP) addresses by <ip>.',
        'check': "Check it yourself: \"See what's sent\" opens the folder with the exact files, to read in "
                 'Notepad before the zip is made.',
        'steps_title': 'After the file is created:',
        'steps': '1. A folder opens with the file {name_hint}.\n'
                 '2. On your GitHub issue, click the box where you type.\n'
                 '3. Drag the zip file from the folder into that box.\n'
                 '4. Wait until it shows as uploaded, then click "Comment".',
        'see': "See what's sent",
        'create': 'Create file',
        'cancel': 'Cancel',
        'desktop': 'Desktop', 'owl_folder': 'OWL folder',
        'done': 'Done: {name}\n\nIt is in the folder that just opened ({where}).\n\nNow, on your GitHub issue:\n'
                '1. Click the box where you type.\n2. Drag that zip file into the box.\n'
                '3. Wait until it shows as uploaded, then click "Comment".\n\nOWL did not send it anywhere.',
        'failed': 'The file could not be created: {error}',
        'size': '{n} files, {size}',
        'too_big_note': 'The logs were cut shorter so the zip fits on GitHub.',
        'readme_es': '',
    },
}


def tr(core, key, **values):
    text = TEXTS.get(core.LANG, TEXTS['en']).get(key) or TEXTS['en'][key]
    return text.format(**values) if values else text


def texts(core):
    """The page's own words (the language's, the English where it lacks one)."""
    return {f'sf_{k}': v for k, v in {**TEXTS['en'], **TEXTS.get(core.LANG, {})}.items()}


# -- redaction ------------------------------------------------------------------------------------

# The folders of the file being made (collect() sets them): <OWL_DIR>, <USER_DIR>, <GAME_DIR>, <UPDATE_DIR>,
# <DLC_DIR_n> (kzsf_report.folder_roots). Session.lock keeps one collect() at a time.
_roots = []


def redact(text):
    """text without the Windows user name, the PC name, e-mail addresses, tokens, passwords, network
    addresses and the names of OneDrive business folders; the folders OWL knows read as placeholders and
    every other absolute path keeps only its last part. C:\\Users\\name reads C:\\Users\\<user>; a profile
    folder elsewhere reads %USERPROFILE%."""
    return kzsf_report.scrub_all(text, _roots)


def long_path(path):
    """For reading files whose paths pass Windows' 260 character limit."""
    text = os.path.abspath(str(path))
    if os.name == 'nt' and not text.startswith('\\\\'):
        text = '\\\\?\\' + text
    return text


# -- pieces ---------------------------------------------------------------------------------------

class Entry(NamedTuple):
    name: str    # the name in the zip
    text: str    # already redacted
    what: str    # one line for the manifest
    kept: str    # how much of the source was kept ('' = all of it)


def human(n):
    n = float(n)
    for unit in ('bytes', 'KB', 'MB', 'GB'):
        if n < 1024 or unit == 'GB':
            return f'{int(n)} {unit}' if unit == 'bytes' else f'{n:.1f} {unit}'
        n /= 1024


def read_tail(path, cap):
    """(text, note) of a file: all of it, or its last `cap` bytes starting at a whole line. Raises OSError."""
    with open(long_path(path), 'rb') as f:
        size = f.seek(0, os.SEEK_END)
        if size <= cap:
            f.seek(0)
            return f.read().decode('utf-8', errors='replace'), ''
        f.seek(size - cap)
        data = f.read()
    cut = data.find(b'\n')
    if 0 <= cut < len(data) - 1:
        data = data[cut + 1:]
    note = f'last {human(len(data))} of {human(size)} kept (the earlier part is left out)'
    return (f'[... the first {human(size - len(data))} of this file are left out; only its last '
            f'{human(len(data))} follow ...]\n' + data.decode('utf-8', errors='replace')), note


def sessions(core):
    """The log folders of the runs, newest first."""
    return kzsf_report.sessions(core)


def path_facts(label, path):
    """A line about the SHAPE of a folder path, without the path: nothing personal, all that matters for
    long and accented paths (issue #19)."""
    text = str(path or '')
    if not text:
        return f'{label}: not set'
    parts = [p for p in re.split(r'[\\/]+', text) if p and not re.fullmatch(r'[A-Za-z]:', p)]
    facts = [f'{len(text)} characters', f'{len(parts)} folders deep',
             'has accents or non-English letters' if any(ord(c) > 127 for c in text) else 'plain ASCII',
             'has spaces' if ' ' in text else 'no spaces']
    if text.startswith('\\\\'):
        facts.append('network path')
    elif re.match(r'(?i)[A-Za-z]:', text):
        facts.append(f'drive {text[0].upper()}:')
    if re.search(r'(?i)onedrive', text):
        facts.append('inside OneDrive')
    if ';' in text:
        facts.append('has a ";"')
    if len(text) > 200:
        facts.append('LONG (the game adds about 60 more characters)')
    return f'{label}: ' + ', '.join(facts)


def walk_size(folder, limit=WALK_LIMIT):
    """(files, bytes, cut short) of a folder tree; never raises."""
    files = size = 0
    stack = [long_path(folder)]
    while stack:
        try:
            with os.scandir(stack.pop()) as it:
                for entry in it:
                    try:
                        if entry.is_dir(follow_symlinks=False):
                            stack.append(entry.path)
                        elif entry.is_file(follow_symlinks=False):
                            files += 1
                            size += entry.stat().st_size
                    except OSError:
                        continue
                    if files >= limit:
                        return files, size, True
        except OSError:
            continue
    return files, size, False


def count_text(files, size, cut):
    return f'{files}{"+" if cut else ""} files, {human(size)}{" or more" if cut else ""}'


# -- the files ------------------------------------------------------------------------------------

def collect_system(core):
    return Entry('system.txt', redact(kzsf_report.system_text(core)),
                 'Windows version, processor and graphics cards with driver versions', '')


def collect_check(core, settings, graphics, health):
    """The Check my setup report as the page shows it."""
    if health is None:
        health = kzsf_health.report_text if kzsf_health else None
    text = str(health(core, settings, graphics)) if health else 'The setup check is not in this build.\n'
    return Entry('check-my-setup.txt', redact(text),
                 'the "Check my setup" report: graphics card, driver and VRAM, memory and free commit, processor, '
                 'Windows, game version and files, DLC count', '')


def collect_paths(core, settings):
    lines = ['The shape of the folders OWL uses: the length, depth and kinds of characters. The names are not '
             'included.', '']
    lines.append(path_facts('OWL folder', core.PORT_DIR))
    lines.append(path_facts('OWL user data folder', core.USER_DIR))
    lines.append(path_facts('Game folder', settings.get('game_dir')))
    lines.append(path_facts('Update folder', settings.get('update_dir')))
    for i, folder in enumerate(core.kzsf_dlc.folders(settings), 1):
        lines.append(path_facts(f'DLC folder {i}', folder))
    lines.append(f'Python: OWL runs as {"a packaged program" if getattr(core, "FROZEN", False) else "a script"}')
    return Entry('paths.txt', redact('\n'.join(lines) + '\n'), 'the shape of the folder paths (no names)', '')


def collect_addons(core, settings):
    """DLC count and the add-on folder layout: names and sizes only."""
    folders = core.kzsf_dlc.folders(settings)
    lines = [f'DLC folders chosen: {len(folders)}', '']
    for i, folder in enumerate(folders, 1):
        root = Path(folder)
        lines.append(f'DLC folder {i} ({"found" if root.is_dir() else "NOT FOUND"})')
        try:
            with os.scandir(long_path(root)) as it:
                children = sorted((e for e in it), key=lambda e: e.name.lower())
        except OSError as error:
            lines += [f'  cannot be read: {type(error).__name__}', '']
            continue
        lines.append(f'  {len(children)} entries')
        for entry in children[:NAME_LIMIT]:
            try:
                if entry.is_dir():
                    n, size, cut = walk_size(entry.path, 20000)
                    has_sfo = os.path.isfile(os.path.join(entry.path, 'sce_sys', 'param.sfo'))
                    lines.append(f'  [folder] {entry.name}: {count_text(n, size, cut)}, '
                                 f'{"has" if has_sfo else "NO"} sce_sys/param.sfo')
                else:
                    lines.append(f'  [file]   {entry.name}: {human(entry.stat().st_size)}')
            except OSError:
                lines.append(f'  {entry.name}: cannot be read')
        if len(children) > NAME_LIMIT:
            lines.append(f'  ... and {len(children) - NAME_LIMIT} more')
        lines.append('')
    return Entry('addons.txt', redact('\n'.join(lines) + '\n'),
                 'the add-on (DLC) folders: folder names, file counts and sizes only (see check-my-setup.txt '
                 'for the add-ons found)', '')


def warmup_lines(log_text):
    return [line for line in log_text.splitlines() if WARMUP_LINE.search(line)][:WARMUP_LINES]


def collect_shaders(core, latest_log):
    """The shader cache: seeded or not, and counts. latest_log is the text of the newest game.log or ''."""
    lines = []
    cache = Path(core.PS4_DIR) / 'cache'
    titles = []
    try:
        titles = sorted(p for p in cache.iterdir() if p.is_dir())
    except OSError:
        pass
    total = 0
    for folder in titles:
        by_ext = {}
        size = files = 0
        try:
            with os.scandir(long_path(folder)) as it:
                for entry in it:
                    if entry.is_file():
                        ext = os.path.splitext(entry.name)[1].lower() or '(none)'
                        by_ext[ext] = by_ext.get(ext, 0) + 1
                        files += 1
                        size += entry.stat().st_size
        except OSError:
            pass
        total += files
        lines.append(f'Shader cache of {folder.name}: {files} files, {human(size)}')
        lines.append('  ' + (', '.join(f'{n} {ext}' for ext, n in sorted(by_ext.items())) or 'empty'))
    if not titles:
        lines.append('Shader cache: none yet (the game has not built any shaders on this PC)')
    out = Path(core.USER_DIR) / 'out'
    if out.is_dir():
        n, size, cut = walk_size(out)
        lines.append(f'Driver pipeline cache (user/out): {count_text(n, size, cut)}')
    done = [m for m in map(WARMUP_DONE.search, latest_log.splitlines()) if m]
    if not latest_log:
        seeded = 'unknown (no game log: the game has not run)'
    elif done and int(done[-1][1]) > 0:
        seeded = f'yes: the last warm-up built {done[-1][1]} of {done[-1][2]} pipelines'
    elif any('low memory mode' in line or 'Warm-up: low memory' in line for line in latest_log.splitlines()):
        seeded = 'no: the warm-up was skipped because free memory was low'
    else:
        seeded = 'no warm-up result in the latest game.log'
    lines.insert(0, f'Seeded from the shipped list (warm-up done): {seeded}')
    lines.append('')
    lines.append('Warm-up lines of the latest game.log:')
    lines += ['  ' + line for line in warmup_lines(latest_log)] or ['  (none)']
    return Entry('shader-cache.txt', redact('\n'.join(lines) + '\n'),
                 'the shader cache: seeded or not, file counts and sizes (no shader data)', '')


def settings_text(path):
    """settings.ini or launcher.json without the lines that could hold a secret or a nickname."""
    text, _ = read_tail(path, TEXT_CAP)
    if Path(path).suffix == '.json':
        try:
            data = json.loads(text)
            if isinstance(data, dict):
                data = {k: v for k, v in data.items() if not SETTINGS_KEYS_DROPPED.search(str(k))}
            text = json.dumps(data, indent=2, ensure_ascii=False) + '\n'
        except ValueError:
            pass
    else:
        text = '\n'.join(line for line in text.splitlines() if not SETTINGS_KEYS_DROPPED.search(line.split('=')[0])) + '\n'
    return text


def collect_file(path, name, what, cap, text_fn=None):
    """One file as an Entry; None when it is not there."""
    if not os.path.isfile(long_path(path)):
        return None
    if kzsf_report.never_in_report(name) or kzsf_report.never_in_report(path):
        return None
    if text_fn:
        text, note = text_fn(path), ''
    else:
        text, note = read_tail(path, cap)
    return Entry(name, redact(text), what, note)


class Bundle:
    """What would go in the zip: entries, what was missing and what failed, and when it was built."""

    def __init__(self, cap=LOG_CAP):
        self.cap = cap
        self.entries = []
        self.missing = []   # (what, why)
        self.problems = []  # (what, error)
        self.built = time.time()
        self.when = time.localtime()
        self.owl = ''
        self.shortened = False

    def add(self, entry):
        if entry is not None:
            self.entries.append(entry)

    def size(self):
        return sum(len(e.text.encode('utf-8')) for e in self.entries)


def collect(core, settings, graphics, health=None, cap=LOG_CAP):
    """The Bundle. Every part is separate: one that fails is named in the manifest and the rest goes on.
    health(core, settings, graphics) -> text defaults to the Check my setup report."""
    bundle = Bundle(cap)
    bundle.owl = str(core.OWL_VERSION)
    _roots[:] = kzsf_report.folder_roots(core, settings)
    runs = sessions(core)
    latest_log = ''

    def part(what, function):
        try:
            result = function()
        except Exception as error:  # noqa: BLE001  (a broken part must not stop the file)
            bundle.problems.append((what, f'{type(error).__name__}'))
            return None
        return result

    for name, function in (
            ('system facts', lambda: collect_system(core)),
            ('setup check', lambda: collect_check(core, settings, graphics, health)),
            ('paths', lambda: collect_paths(core, settings)),
            ('add-on folders', lambda: collect_addons(core, settings))):
        bundle.add(part(name, function))
    for source, name, what in ((core.SETTINGS_FILE, 'settings.ini', 'the game options (secrets removed)'),
                               (core.LAUNCHER_FILE, 'launcher.json', 'the launcher options (secrets and '
                                'nicknames removed)')):
        entry = part(name, lambda: collect_file(source, name, what, TEXT_CAP, settings_text))
        if entry is None and not os.path.isfile(long_path(source)):
            bundle.missing.append((name, 'not there yet (the options were never saved)'))
        bundle.add(entry)
    log = part('launcher.log', lambda: collect_file(Path(core.USER_DIR) / 'launcher.log', 'launcher.log',
                                                    'what the launcher itself wrote last time it ran', cap))
    if log is None:
        bundle.missing.append(('launcher.log', 'not there'))
    bundle.add(log)
    if not runs:
        bundle.missing.append(('game.log, errors.log', 'no game run yet: the game never started on this PC'))
    for index, run in enumerate(runs[:2]):
        label = 'the latest run' if index == 0 else 'the run before it'
        for name in LOG_NAMES:
            entry = part(f'{run.name}/{name}', lambda: collect_file(
                run / name, f'logs/{run.name}/{name}', f'{name} of {label}', cap))
            if entry is None:
                bundle.missing.append((f'logs/{run.name}/{name}', 'not there'))
                continue
            if index == 0 and name == 'game.log':
                latest_log = entry.text
            if not entry.text.strip():
                bundle.missing.append((f'logs/{run.name}/{name}', 'empty: the game stopped before it wrote anything'))
            bundle.add(entry)
    bundle.add(part('shader cache', lambda: collect_shaders(core, latest_log)))
    return bundle


# -- manifest and readme --------------------------------------------------------------------------

README = """OWL support file
================

This file was made by the OWL launcher on your PC ({stamp}, OWL {owl}).
It holds the information a helper needs to understand why OWL or the game does not work for you:
your graphics card and driver, your memory, Windows, the game's logs and your OWL options.

It was NOT sent anywhere. OWL never sends it. You choose whether to share it.

How to share it (click only)
  1. Open your issue on GitHub.
  2. Click the box where you type your comment.
  3. Drag this zip file from its folder into that box.
  4. Wait until the file shows as uploaded, then click "Comment".

What is NOT inside
  Your saves, screenshots, game files, the trophy key, and anything outside the OWL folder.
  Your Windows user name is replaced by <user> and your PC name by <pc>. E-mail addresses,
  passwords, tokens and network (IP and MAC) addresses are removed. Open MANIFEST.txt to see every file and what it is.
  You can open every file in this zip with Notepad before you share it.
{spanish}"""


def readme_text(core, bundle):
    spanish = tr(core, 'readme_es') if core.LANG == 'es' else ''
    return README.format(stamp=time.strftime('%Y-%m-%d %H:%M', bundle.when), owl=bundle.owl,
                         spanish=('\n' + spanish + '\n') if spanish else '')


def manifest_text(bundle, extra=()):
    """Every file in the zip, with what it is and how much of it was kept."""
    rows = [('README.txt', 'plain words for the player: what this is and how to share it', ''),
            ('MANIFEST.txt', 'this list', '')] + [(e.name, e.what, e.kept) for e in bundle.entries]
    rows += list(extra)
    sizes = {e.name: len(e.text.encode('utf-8')) for e in bundle.entries}
    lines = ['OWL support file: MANIFEST', f'Made: {time.strftime("%Y-%m-%d %H:%M", bundle.when)}, OWL {bundle.owl}', '',
             f'Size limits: each log keeps its last {human(bundle.cap)} (a longer log is cut at a line start and '
             f'says so at its top); other files at most {human(TEXT_CAP)}.']
    if bundle.shortened:
        lines.append(f'This zip would have been over {human(ZIP_LIMIT)}, so the logs were cut to {human(bundle.cap)}.')
    lines += ['Every text is redacted: the Windows user name reads <user> (C:\\Users\\<user>), the PC name <pc>, '
              'e-mail addresses, tokens, passwords and network (IP and MAC) addresses are removed.', '',
              'Files in this zip:', '']
    for name, what, kept in rows:
        size = f' [{human(sizes[name])}]' if name in sizes else ''
        lines.append(f'  {name}{size}')
        lines.append(f'      {what}')
        if kept:
            lines.append(f'      NOTE: {kept}')
    if bundle.missing:
        lines += ['', 'Not in this zip (missing on this PC):']
        lines += [f'  {name}: {why}' for name, why in bundle.missing]
    if bundle.problems:
        lines += ['', 'Could not be collected (the rest is complete):']
        lines += [f'  {what}: {error}' for what, error in bundle.problems]
    lines += ['', 'Never included: saves, screenshots, game files, the trophy key, anything outside the OWL folder '
              '(only system facts are read from Windows).']
    return '\n'.join(lines) + '\n'


def files_of(core, bundle):
    """The final list [(zip name, text)] in zip order: README, MANIFEST, then the entries."""
    names = [e.name for e in bundle.entries]
    assert len(set(names)) == len(names), 'duplicate names'
    return [('README.txt', readme_text(core, bundle)), ('MANIFEST.txt', manifest_text(bundle))] + \
           [(e.name, e.text) for e in bundle.entries]


# -- preview, zip ---------------------------------------------------------------------------------

def write_preview(core, bundle):
    """user/support/what-is-sent/: the exact files of the zip, to read before it is made. Returns the folder."""
    root = Path(core.USER_DIR) / 'support' / 'what-is-sent'
    if root.is_dir():
        for old in sorted(root.rglob('*'), reverse=True):
            try:
                old.unlink() if old.is_file() else old.rmdir()
            except OSError:
                pass
    for name, text in files_of(core, bundle):
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(text.encode('utf-8'))  # byte for byte what the zip holds
    return root


def desktop_folder():
    """The player's Desktop (it may be in OneDrive), or None."""
    if os.name == 'nt':
        try:
            from ctypes import wintypes

            class GUID(ctypes.Structure):
                _fields_ = [('d1', wintypes.DWORD), ('d2', wintypes.WORD), ('d3', wintypes.WORD),
                            ('d4', ctypes.c_ubyte * 8)]
            guid = GUID(0xB4BFCC3A, 0xDB2C, 0x424C, (ctypes.c_ubyte * 8)(0xB0, 0x29, 0x7F, 0xE9, 0x9A, 0x87, 0xC6, 0x41))
            pointer = ctypes.c_wchar_p()
            shell = ctypes.windll.shell32
            shell.SHGetKnownFolderPath.argtypes = [ctypes.POINTER(GUID), wintypes.DWORD, wintypes.HANDLE,
                                                   ctypes.POINTER(ctypes.c_wchar_p)]
            if shell.SHGetKnownFolderPath(ctypes.byref(guid), 0, None, ctypes.byref(pointer)) == 0:
                path = pointer.value
                ctypes.windll.ole32.CoTaskMemFree(pointer)
                if path and os.path.isdir(path):
                    return Path(path)
        except (OSError, AttributeError, ValueError):
            pass
    fallback = Path.home() / 'Desktop'
    return fallback if fallback.is_dir() else None


def target_folder(core, folder=None):
    """(folder, label): where the zip goes: the Desktop when it can be written, else the OWL folder.
    KZSF_SUPPORT_DIR (tests) names another folder."""
    for candidate, label in ((folder, 'folder'), (os.environ.get(OUT_ENV), 'folder'), (desktop_folder(), 'desktop')):
        if candidate and os.access(str(candidate), os.W_OK) and Path(candidate).is_dir():
            return Path(candidate), label
    Path(core.USER_DIR).mkdir(parents=True, exist_ok=True)
    return Path(core.USER_DIR), 'owl'


def zip_name(now=None):
    return f'{ZIP_PREFIX}{time.strftime("%Y%m%d-%H%M", now or time.localtime())}.zip'


def write_zip(core, bundle, folder=None):
    """Writes the zip; returns (path, 'desktop'|'owl'|'folder'). OSError. Never overwrites: a second file in
    the same minute gets -2, -3."""
    folder, label = target_folder(core, folder)
    base = zip_name(bundle.when)
    target = folder / base
    n = 1
    while target.exists():
        n += 1
        target = folder / f'{base[:-4]}-{n}.zip'
    stamp = tuple(bundle.when[:6])
    with zipfile.ZipFile(long_path(target), 'w', zipfile.ZIP_DEFLATED) as z:
        for name, text in files_of(core, bundle):
            info = zipfile.ZipInfo(name, date_time=stamp)
            info.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(info, text.encode('utf-8'))
    return target, label


def zip_size_estimate(core, bundle):
    import io
    buffer = io.BytesIO()
    with zipfile.ZipFile(buffer, 'w', zipfile.ZIP_DEFLATED) as z:
        for name, text in files_of(core, bundle):
            z.writestr(name, text.encode('utf-8'))
    return buffer.tell()


def build(core, settings, graphics, health=None):
    """collect(), cut shorter when the zip would be over GitHub's limit."""
    bundle = collect(core, settings, graphics, health)
    if zip_size_estimate(core, bundle) > ZIP_LIMIT:
        bundle = collect(core, settings, graphics, health, cap=SMALL_CAP)
        bundle.shortened = True
    return bundle


def view(core, bundle):
    """What the page's dialog shows: the files, in the player's words."""
    rows = [{'name': 'README.txt', 'what': 'plain words: what this is and how to share it'},
            {'name': 'MANIFEST.txt', 'what': 'the list of every file here'}]
    rows += [{'name': e.name, 'what': e.what + (f' ({e.kept})' if e.kept else '')} for e in bundle.entries]
    total = bundle.size()
    return {'files': rows, 'missing': [f'{n}: {w}' for n, w in bundle.missing],
            'size': tr(core, 'size', n=len(rows), size=human(total)),
            'where': tr(core, 'desktop' if target_folder(core)[1] == 'desktop' else 'owl_folder'),
            'name_hint': zip_name(bundle.when), 'shortened': bundle.shortened}


class Session:
    """The Api's side: one prepared bundle at a time. Thread-safe."""

    def __init__(self, core, health=None):
        self.core, self.health = core, health
        self.bundle = None
        self.lock = threading.Lock()

    def prepare(self, settings, graphics):
        with self.lock:
            self.bundle = build(self.core, dict(settings), dict(graphics), self.health)
            write_preview(self.core, self.bundle)
            return view(self.core, self.bundle)

    def preview_folder(self):
        return Path(self.core.USER_DIR) / 'support' / 'what-is-sent'

    def create(self, settings, graphics, folder=None):
        """(path, label). The prepared bundle is the one written: what the player looked at is what goes in."""
        with self.lock:
            if self.bundle is None or time.time() - self.bundle.built > PREPARED_SECONDS:
                self.bundle = build(self.core, dict(settings), dict(graphics), self.health)
                write_preview(self.core, self.bundle)
            result = write_zip(self.core, self.bundle, folder)
            return result

    def cancel(self):
        self.bundle = None
