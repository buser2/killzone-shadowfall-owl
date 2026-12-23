"""Where OWL keeps the shader cache and the saves (owl-tools/research/PATH-OPTIONS.md).

Two launcher.json settings, both empty by default (= the folders OWL always used):
  cache_dir   a folder the player picks; the shader cache then lives in <cache_dir>/OWL-shader-cache
  save_dir    a folder the player picks; saves, save backups, screenshots and trophy progress then live
              in <save_dir>/OWL-saves
OWL always works inside its own sub-folder, so "Clear cache" and the migration never touch anything
else the player keeps in the folder they picked. The game gets the final folders as GOW3_CACHE_DIR and
GOW3_SAVE_DIR (src/runtime_file.c, gpu/shadps4/common/path_util.cpp); with nothing chosen neither is set.

This module has no window code: validation, the plan for a move, the move itself (copy, verify, then
switch; nothing is ever deleted) and the fallback when a folder is not there. Links are never followed.
"""
import ctypes
import hashlib
import json
import os
from pathlib import Path
import shutil
import stat
import time

CACHE_NAME = 'OWL-shader-cache'
SAVE_NAME = 'OWL-saves'
JOURNAL = 'paths-move.json'
PART_SUFFIX = '.owl-part'
# What the save folder holds, relative to it. savedata/<user>/<title>/... is the game's own layout.
SAVE_PARTS = ('savedata', 'savedata_backups', 'screenshots', 'trophy/1')
# The game's paths are narrow (ANSI) strings with buffers of 600-700 bytes and appended names of up to ~90
# (savedata/<user>/<title>/<dir>.sce_sys/icon0.png); the cache adds <title>/<hash>.bin through wide calls.
MAX_SAVE_PATH = 150
MAX_CACHE_PATH = 200
SPACE_MARGIN = {'cache': 1 << 30, 'save': 256 << 20}
FILE_ATTRIBUTE_REPARSE_POINT = 0x400
DRIVE_REMOVABLE, DRIVE_REMOTE = 2, 4

TEXTS = {
    'es': {
        'sec_storage': 'Almacenamiento',
        'cache_title': 'Carpeta de la caché de shaders',
        'save_title': 'Carpeta de partidas y ajustes',
        'cache_help': 'Dónde guarda OWL la caché de shaders (puede llegar a varios GB). Para ponerla en otro disco. '
                      'OWL crea dentro una carpeta propia ({name}); no toca nada más de la carpeta que elijas.',
        'save_help': 'Dónde guarda OWL tus partidas guardadas, sus copias de seguridad, las capturas y el progreso de '
                     'trofeos. OWL crea dentro una carpeta propia ({name}). Tu partida actual se copia, se comprueba y '
                     'solo entonces se cambia; la carpeta antigua no se borra nunca.',
        'default_folder': 'Carpeta por defecto',
        'custom_folder': 'Carpeta elegida',
        'change': 'Cambiar…', 'use_default': 'Volver a la carpeta por defecto', 'open': 'Abrir carpeta',
        'resume': 'Continuar el traslado', 'cancel': 'Cancelar', 'cancelled': 'Traslado cancelado. Lo copiado queda donde está y se puede continuar.',
        'confirm_move': 'Se copiarán {size} a:\n{target}\n\nDespués se comprueba la copia y solo entonces OWL cambia de carpeta. '
                        'La carpeta actual ({source}) no se borra: puedes borrarla tú cuando quieras. Espacio libre en el '
                        'destino: {free}.{extra}',
        'confirm_use': 'Esa carpeta ya tiene datos de OWL:\n{target}\n\nOWL la usará tal como está, sin copiar nada. Lo que hay en la '
                       'carpeta actual ({source}) queda ahí sin tocar.{extra}',
        'confirm_fresh': 'La carpeta nueva está vacía y no hay nada que copiar.\n{target}{extra}',
        'busy_game': 'Cierra el juego antes de cambiar esta carpeta.',
        'busy_move': 'Ya hay un traslado en curso.',
        'progress': 'Copiando… {done} de {total} archivos ({size} de {size_total})',
        'verifying': 'Comprobando la copia…',
        'done': 'Listo. OWL usa ahora:\n{target}\n\nLa carpeta anterior sigue en {source}; bórrala tú cuando estés seguro.',
        'done_links': ' (se omitieron {n} enlaces: OWL nunca los sigue)',
        'failed': 'No se pudo completar el traslado: {error}\n\nNada se borró y OWL sigue usando la carpeta anterior. '
                  'Puedes intentarlo de nuevo: continúa donde se quedó.',
        'verify_failed': 'La copia no coincide con el original ({n} archivos distintos o ausentes, p. ej. {first}). '
                         'OWL sigue usando la carpeta anterior.',
        'unfinished': 'Quedó un traslado a medias hacia {target}. OWL sigue usando la carpeta anterior hasta que termine.',
        'fallback_cache': 'La carpeta de la caché de shaders no está disponible ({folder}: {why}). Esta vez OWL usa la '
                          'carpeta por defecto; tus datos de la otra siguen intactos.',
        'fallback_save': 'La carpeta de partidas no está disponible ({folder}: {why}). OWL usará la carpeta por defecto, '
                         'que NO tiene tus partidas más recientes. Conecta la unidad y reinicia el launcher para ver tu partida.',
        'why_missing': 'no existe o la unidad no está conectada', 'why_write': 'no se puede escribir',
        'why_network': 'es una carpeta de red',
        'e_empty': 'Elige una carpeta.',
        'e_relative': 'Elige una carpeta con ruta completa (por ejemplo D:\\Juegos\\OWL).',
        'e_missing': 'Esa carpeta o su unidad no existe.',
        'e_notdir': 'Eso es un archivo, no una carpeta.',
        'e_network': 'Las carpetas de red (\\\\servidor\\… o unidades de red) hacen que el juego se congele si la red tarda. Elige un disco de este equipo.',
        'e_nonascii': 'La ruta tiene letras que el juego no puede leer con la configuración regional de Windows. Elige una carpeta con letras normales (a-z, 0-9).',
        'e_toolong': 'La ruta es demasiado larga ({n} caracteres; el máximo es {max}). Elige una carpeta más cerca de la raíz del disco.',
        'e_game': 'No elijas una carpeta dentro de la carpeta del juego o de sus actualizaciones o DLC.',
        'e_inside_own': 'No elijas una carpeta dentro de la carpeta actual de OWL ({other}) ni al revés.',
        'e_same': 'Esa ya es la carpeta que usa OWL.',
        'e_nested': 'No puedes elegir una carpeta dentro de la que se va a trasladar.',
        'e_write': 'OWL no puede escribir en esa carpeta.',
        'e_space': 'Falta espacio: se necesitan {need} y quedan {free}.',
        'e_links': 'La carpeta de partidas contiene enlaces (accesos directos de carpeta), p. ej. {first}. OWL no los sigue; '
                   'mueve esa parte tú o quita el enlace.',
        'w_removable': 'Es una unidad extraíble: si la desconectas, OWL usará la carpeta por defecto.',
        'w_onedrive': 'Está dentro de OneDrive: la sincronización puede bloquear o ralentizar archivos. Mejor fuera de OneDrive.',
        'w_links': ' Se omiten {n} enlaces que OWL no sigue.',
        'state_default': 'Por defecto', 'state_custom': 'Elegida', 'state_fallback': 'No disponible: usa la por defecto',
        'state_unfinished': 'Traslado a medias',
        'health_ok_default': 'Las carpetas de caché y partidas están en su sitio por defecto.',
        'health_ok_custom': 'Carpetas elegidas: caché {cache}; partidas {save}.',
    },
    'en': {
        'sec_storage': 'Storage',
        'cache_title': 'Shader cache folder',
        'save_title': 'Saves and settings folder',
        'cache_help': 'Where OWL keeps the shader cache (it can grow to several GB), for example on another drive. '
                      'OWL makes its own folder inside ({name}) and touches nothing else in the folder you pick.',
        'save_help': 'Where OWL keeps your saved games, their backups, screenshots and trophy progress. OWL makes its own '
                     'folder inside ({name}). Your current saves are copied, checked, and only then switched; the old '
                     'folder is never deleted.',
        'default_folder': 'Default folder',
        'custom_folder': 'Chosen folder',
        'change': 'Change…', 'use_default': 'Back to the default folder', 'open': 'Open folder',
        'resume': 'Resume the move', 'cancel': 'Cancel', 'cancelled': 'Move cancelled. What was copied stays where it is and the move can be resumed.',
        'confirm_move': '{size} will be copied to:\n{target}\n\nThe copy is then checked, and only then does OWL switch folders. '
                        'The current folder ({source}) is not deleted: delete it yourself whenever you like. Free space '
                        'at the destination: {free}.{extra}',
        'confirm_use': 'That folder already holds OWL data:\n{target}\n\nOWL will use it as it is, copying nothing. What is in the '
                       'current folder ({source}) stays there untouched.{extra}',
        'confirm_fresh': 'The new folder is empty and there is nothing to copy.\n{target}{extra}',
        'busy_game': 'Close the game before changing this folder.',
        'busy_move': 'A move is already running.',
        'progress': 'Copying… {done} of {total} files ({size} of {size_total})',
        'verifying': 'Checking the copy…',
        'done': 'Done. OWL now uses:\n{target}\n\nThe previous folder is still at {source}; delete it yourself when you are sure.',
        'done_links': ' ({n} links were skipped: OWL never follows them)',
        'failed': 'The move could not be completed: {error}\n\nNothing was deleted and OWL still uses the previous folder. '
                  'You can try again: it continues where it stopped.',
        'verify_failed': 'The copy does not match the original ({n} files differ or are missing, e.g. {first}). '
                         'OWL still uses the previous folder.',
        'unfinished': 'A move to {target} was left half done. OWL keeps using the previous folder until it finishes.',
        'fallback_cache': 'The shader cache folder is not available ({folder}: {why}). OWL uses the default folder this '
                          'time; your data in the other one is untouched.',
        'fallback_save': 'The saves folder is not available ({folder}: {why}). OWL will use the default folder, which does '
                         'NOT hold your latest saves. Plug the drive in and restart the launcher to see your saves.',
        'why_missing': 'it is missing or its drive is not connected', 'why_write': 'it cannot be written',
        'why_network': 'it is a network folder',
        'e_empty': 'Pick a folder.',
        'e_relative': 'Pick a folder with a full path (for example D:\\Games\\OWL).',
        'e_missing': 'That folder or its drive does not exist.',
        'e_notdir': 'That is a file, not a folder.',
        'e_network': 'Network folders (\\\\server\\... or mapped network drives) make the game freeze when the network is slow. Pick a drive in this PC.',
        'e_nonascii': 'The path has letters the game cannot read with your Windows regional settings. Pick a folder with plain letters (a-z, 0-9).',
        'e_toolong': 'The path is too long ({n} characters; the limit is {max}). Pick a folder closer to the root of the drive.',
        'e_game': 'Do not pick a folder inside the game folder, its update folder or DLC folders.',
        'e_inside_own': 'Do not pick a folder inside OWL\'s other data folder ({other}) or the other way round.',
        'e_same': 'That is the folder OWL already uses.',
        'e_nested': 'You cannot pick a folder inside the one being moved.',
        'e_write': 'OWL cannot write to that folder.',
        'e_space': 'Not enough space: {need} needed, {free} free.',
        'e_links': 'The saves folder contains links (folder shortcuts), e.g. {first}. OWL does not follow them; '
                   'move that part yourself or remove the link.',
        'w_removable': 'This is a removable drive: if it is unplugged OWL falls back to the default folder.',
        'w_onedrive': 'It is inside OneDrive: syncing can lock or slow files. A folder outside OneDrive is better.',
        'w_links': ' {n} links are skipped; OWL never follows them.',
        'state_default': 'Default', 'state_custom': 'Chosen', 'state_fallback': 'Not available: using the default',
        'state_unfinished': 'Move half done',
        'health_ok_default': 'The cache and saves folders are in their default place.',
        'health_ok_custom': 'Chosen folders: cache {cache}; saves {save}.',
    },
}


def tr(core, key, **values):
    text = TEXTS.get(getattr(core, 'LANG', 'en'), TEXTS['en']).get(key) or TEXTS['en'][key]
    return text.format(**values) if values else text


class Rejected(Exception):
    """A folder that cannot be used; .key is the text key, .values its numbers."""

    def __init__(self, key, **values):
        super().__init__(key)
        self.key, self.values = key, values


# -- platform checks (replaced in the tests) ------------------------------------------------------

def drive_type(path):
    """Windows' GetDriveTypeW of the path's drive: 2 removable, 3 fixed, 4 network, 0/1 unknown; 3 elsewhere."""
    if os.name != 'nt':
        return 3
    drive = os.path.splitdrive(os.path.abspath(str(path)))[0]
    if drive.startswith('\\\\'):
        return DRIVE_REMOTE
    return int(ctypes.windll.kernel32.GetDriveTypeW(drive + '\\')) if drive else 0


def ansi_ok(text):
    """True when the text survives the narrow (ANSI) strings the game uses for its folders."""
    if os.name != 'nt':
        return True
    try:
        return str(text).encode('mbcs').decode('mbcs') == str(text)
    except (UnicodeError, LookupError):
        return False


def free_bytes(path):
    path = Path(path)
    while not path.exists() and path != path.parent:
        path = path.parent
    return shutil.disk_usage(path).free


# -- links and sizes ------------------------------------------------------------------------------

def is_link(path):
    """A symbolic link, a junction or any other reparse point; never followed anywhere in this module."""
    try:
        st = os.lstat(path)
    except OSError:
        return False
    return stat.S_ISLNK(st.st_mode) or bool(getattr(st, 'st_file_attributes', 0) & FILE_ATTRIBUTE_REPARSE_POINT)


def walk(root):
    """(relative path, is_dir, size, mtime_ns) for everything under root, depth first; links come back as
    ('link', path) entries and are not entered. Unreadable folders are skipped."""
    root = Path(root)
    stack = ['']
    while stack:
        rel = stack.pop()
        try:
            entries = sorted(os.scandir(root / rel if rel else root), key=lambda e: e.name)
        except OSError:
            continue
        for entry in entries:
            sub = f'{rel}/{entry.name}' if rel else entry.name
            if is_link(entry.path):
                yield 'link', sub, 0, 0
                continue
            try:
                st = entry.stat(follow_symlinks=False)
            except OSError:
                continue
            if entry.is_dir(follow_symlinks=False):
                yield 'dir', sub, 0, 0
                stack.append(sub)
            else:
                yield 'file', sub, st.st_size, st.st_mtime_ns


def tree_stats(root):
    """(files, bytes, links[]) of a folder; zeros for one that is not there."""
    files = size = 0
    links = []
    if is_link(root):
        return 0, 0, [str(root)]
    if Path(root).is_dir():
        for kind, rel, n, _ in walk(root):
            if kind == 'file':
                files += 1
                size += n
            elif kind == 'link':
                links.append(rel)
    return files, size, links


# -- where things are -----------------------------------------------------------------------------

def default_cache(core):
    return Path(core.PS4_DIR) / 'cache'


def default_save(core):
    return Path(core.PS4_DIR)


def chosen_to_folder(kind, chosen):
    """The folder OWL works in for the folder the player picked (their pick when it already is OWL's)."""
    name = CACHE_NAME if kind == 'cache' else SAVE_NAME
    path = Path(chosen)
    return path if path.name == name else path / name


def kind_parts(kind):
    return ('',) if kind == 'cache' else SAVE_PARTS


def is_inside(child, parent):
    try:
        child, parent = os.path.normcase(os.path.abspath(child)), os.path.normcase(os.path.abspath(parent))
        return os.path.commonpath([child, parent]) == parent
    except ValueError:
        return False


def blocked_roots(core, settings):
    """Folders a data folder must not be inside: the game, its update and DLC folders, OWL's prepared image."""
    roots = [settings.get('game_dir'), settings.get('update_dir'), *(settings.get('dlc_dirs') or [])]
    return [Path(r) for r in roots if r] + [Path(core.USER_DIR) / 'out']


def validate(core, settings, kind, chosen, current=None):
    """Checks a folder for `kind` ('cache'|'save'). Returns {'folder': the OWL folder, 'warnings': [text keys with
    values]}; raises Rejected(key, **values). `current` is the folder in use now (default: the effective one)."""
    text = str(chosen or '').strip()
    if not text:
        raise Rejected('e_empty')
    if not os.path.isabs(text) or (os.name == 'nt' and not os.path.splitdrive(text)[0]):
        raise Rejected('e_relative')
    if text.startswith('\\\\') or text.startswith('//'):
        raise Rejected('e_network')
    if drive_type(text) == DRIVE_REMOTE:
        raise Rejected('e_network')
    pick = Path(text)
    if pick.exists() and not pick.is_dir():
        raise Rejected('e_notdir')
    anchor = Path(pick.anchor) if pick.anchor else pick
    if not anchor.exists():
        raise Rejected('e_missing')
    folder = chosen_to_folder(kind, pick)
    if not ansi_ok(str(folder)):
        raise Rejected('e_nonascii')
    limit = MAX_CACHE_PATH if kind == 'cache' else MAX_SAVE_PATH
    if len(str(folder)) > limit:
        raise Rejected('e_toolong', n=len(str(folder)), max=limit)
    for root in blocked_roots(core, settings):
        if is_inside(folder, root):
            raise Rejected('e_game')
    other_kind = 'save' if kind == 'cache' else 'cache'
    other = effective(core, settings)[other_kind]
    if is_inside(folder, other) or is_inside(other, folder):
        raise Rejected('e_inside_own', other=str(other))
    current = Path(current) if current else effective(core, settings)[kind]
    if os.path.normcase(os.path.abspath(folder)) == os.path.normcase(os.path.abspath(current)):
        raise Rejected('e_same')
    if is_inside(folder, current):
        raise Rejected('e_nested')
    if not writable(pick if pick.is_dir() else nearest_existing(pick)):
        raise Rejected('e_write')
    warnings = []
    if drive_type(text) == DRIVE_REMOVABLE:
        warnings.append(('w_removable', {}))
    if 'onedrive' in text.lower():
        warnings.append(('w_onedrive', {}))
    return {'folder': folder, 'warnings': warnings}


def nearest_existing(path):
    path = Path(path)
    while not path.exists() and path != path.parent:
        path = path.parent
    return path


def writable(folder):
    try:
        probe = Path(folder) / f'.owl-write-test-{os.getpid()}'
        probe.write_bytes(b'x')
        probe.unlink()
        return True
    except OSError:
        return False


def effective(core, settings):
    """{'cache': Path, 'save': Path, 'fallback': {kind: text key}} for these settings. A chosen folder that is not
    there (unplugged drive) or not writable gives the default one and an entry in 'fallback'."""
    result = {'cache': default_cache(core), 'save': default_save(core), 'fallback': {}}
    for kind in ('cache', 'save'):
        chosen = (settings.get(kind + '_dir') or '').strip()
        if not chosen:
            continue
        folder = chosen_to_folder(kind, chosen)
        why = None
        if os.name == 'nt' and (chosen.startswith('\\\\') or drive_type(chosen) == DRIVE_REMOTE):
            why = 'why_network'
        elif not Path(Path(chosen).anchor or chosen).exists() or not Path(chosen).is_dir():
            why = 'why_missing'
        elif not writable(folder if folder.is_dir() else chosen):
            why = 'why_write'
        if why:
            result['fallback'][kind] = why
        else:
            result[kind] = folder
    return result


def activate(core, settings):
    """Makes the launcher's own readers (core.cache_root / core.save_root) follow the settings."""
    found = effective(core, settings)
    custom = {k: bool((settings.get(k + '_dir') or '').strip()) and k not in found['fallback'] for k in ('cache', 'save')}
    core.CACHE_ROOT = found['cache'] if custom['cache'] else None
    core.SAVE_ROOT = found['save'] if custom['save'] else None
    core.PATHS_FALLBACK = found['fallback']
    return found


def game_env(core, settings):
    """GOW3_CACHE_DIR / GOW3_SAVE_DIR for the chosen (and available) folders; empty when nothing is chosen."""
    found = effective(core, settings)
    env = {}
    if (settings.get('cache_dir') or '').strip() and 'cache' not in found['fallback']:
        env['GOW3_CACHE_DIR'] = str(found['cache'])
    if (settings.get('save_dir') or '').strip() and 'save' not in found['fallback']:
        env['GOW3_SAVE_DIR'] = str(found['save'])
    return env


def fallback_texts(core, settings):
    """The visible warnings (one per folder that is not available) as plain text."""
    found = effective(core, settings)
    out = []
    for kind, why in found['fallback'].items():
        folder = chosen_to_folder(kind, settings.get(kind + '_dir'))
        out.append(tr(core, 'fallback_' + kind, folder=folder, why=tr(core, why)))
    return out


# -- the move -------------------------------------------------------------------------------------

def journal_path(core):
    return Path(core.USER_DIR) / JOURNAL


def read_journal(core):
    try:
        data = json.loads(journal_path(core).read_text(encoding='utf-8'))
        return data if isinstance(data, dict) and data.get('kind') in ('cache', 'save') else None
    except (OSError, ValueError):
        return None


def write_journal(core, data):
    path = journal_path(core)
    path.parent.mkdir(parents=True, exist_ok=True)
    temp = path.with_name(path.name + '.new')
    temp.write_text(json.dumps(data, indent=2, ensure_ascii=False) + '\n', encoding='utf-8')
    os.replace(temp, path)


def clear_journal(core):
    try:
        journal_path(core).unlink()
    except OSError:
        pass


def pairs(kind, source, target):
    """(source part, target part) for each thing the kind moves."""
    return [(Path(source) / p if p else Path(source), Path(target) / p if p else Path(target)) for p in kind_parts(kind)]


def plan(core, settings, kind, chosen):
    """What choosing this folder would do: {'folder', 'source', 'mode': 'move'|'use'|'fresh', 'files', 'bytes',
    'free', 'warnings': [(key, values)], 'links': n}. Raises Rejected."""
    checked = validate(core, settings, kind, chosen)
    return plan_for(core, settings, kind, checked['folder'], checked['warnings'])


def plan_for(core, settings, kind, folder, warnings=()):
    source = effective(core, settings)[kind]
    files = size = 0
    links = []
    for part, _ in pairs(kind, source, folder):
        f, b, l = tree_stats(part)
        files, size, links = files + f, size + b, links + [str(part / x) for x in l]
    if kind == 'save' and links:
        raise Rejected('e_links', first=links[0])
    target_files = sum(tree_stats(t)[0] for _, t in pairs(kind, folder, folder))
    journal = read_journal(core)
    resuming = bool(journal and journal.get('kind') == kind and os.path.normcase(journal.get('target', '')) == os.path.normcase(str(folder)))
    if files == 0:
        mode = 'fresh' if target_files == 0 else 'use'
    elif target_files and not resuming:
        # Data in both places and no move of ours in between: never merge two sets of saves.
        mode = 'use'
    else:
        mode = 'move'
    if mode == 'move':
        need = size + SPACE_MARGIN[kind]
        free = free_bytes(folder)
        if free < need:
            raise Rejected('e_space', need=core.human_size(need), free=core.human_size(free))
    else:
        free = free_bytes(folder)
    out = list(warnings)
    if links:
        out.append(('w_links', {'n': len(links)}))
    return {'folder': folder, 'source': source, 'mode': mode, 'files': files, 'bytes': size, 'free': free,
            'warnings': out, 'links': len(links), 'resuming': resuming}


class Cancelled(Exception):
    pass


def _same(a, b):
    return a.st_size == b.st_size and abs(a.st_mtime_ns - b.st_mtime_ns) < 2_000_000_000  # FAT keeps 2 s


def _hash(path):
    digest = hashlib.blake2b(digest_size=16)
    with open(path, 'rb') as handle:
        for block in iter(lambda: handle.read(1 << 20), b''):
            digest.update(block)
    return digest.digest()


def copy_tree(source, target, progress=None, cancel=None):
    """Copies source's files into target (made when needed): a file already there with the same size and
    time is kept (that is what makes a move resumable); a different one is replaced, because by now the
    target holds only our own earlier partial copy. Links are skipped. Returns (files, bytes, links[]).
    A file is written as name.owl-part and renamed when complete; the copy is always writable."""
    source, target = Path(source), Path(target)
    done = nbytes = 0
    links = []
    if is_link(source):
        return 0, 0, [str(source)]
    if not source.is_dir():
        return 0, 0, links
    target.mkdir(parents=True, exist_ok=True)
    for kind, rel, size, _ in walk(source):
        if cancel and cancel():
            raise Cancelled()
        if kind == 'link':
            links.append(rel)
            continue
        dest = target / rel
        if kind == 'dir':
            dest.mkdir(parents=True, exist_ok=True)
            continue
        src = source / rel
        try:
            if dest.exists() and _same(os.stat(src), os.stat(dest)):
                done, nbytes = done + 1, nbytes + size
                if progress:
                    progress(done, nbytes, rel)
                continue
            dest.parent.mkdir(parents=True, exist_ok=True)
            part = dest.with_name(dest.name + PART_SUFFIX)
            if dest.exists():
                os.chmod(dest, stat.S_IWRITE | stat.S_IREAD)
            if part.exists():
                os.chmod(part, stat.S_IWRITE | stat.S_IREAD)
            shutil.copyfile(src, part)
            st = os.stat(src)
            os.utime(part, ns=(st.st_atime_ns, st.st_mtime_ns))
            os.replace(part, dest)
        except OSError as error:
            raise OSError(f'{rel}: {error}') from error
        done, nbytes = done + 1, nbytes + size
        if progress:
            progress(done, nbytes, rel)
    return done, nbytes, links


def verify_tree(source, target, deep=False, cancel=None):
    """Files of source missing or different in target: [relative path]. deep compares contents."""
    bad = []
    for kind, rel, size, _ in walk(source):
        if cancel and cancel():
            raise Cancelled()
        if kind != 'file':
            continue
        dest = Path(target) / rel
        try:
            if not dest.is_file() or not _same(os.stat(Path(source) / rel), os.stat(dest)):
                bad.append(rel)
            elif deep and _hash(Path(source) / rel) != _hash(dest):
                bad.append(rel)
        except OSError:
            bad.append(rel)
    return bad


def move(core, settings, kind, folder, progress=None, cancel=None, save=None):
    """Copy, verify, switch. `folder` is the OWL folder (plan()['folder']). Returns {'ok': True, 'source', 'target',
    'links'} or raises OSError / Rejected-free exceptions: Cancelled (nothing switched) or RuntimeError('verify', ...).
    `save(settings)` is called to write launcher.json once the copy is verified; the old folder is left alone."""
    source = effective(core, settings)[kind]
    folder = Path(folder)
    write_journal(core, {'kind': kind, 'source': str(source), 'target': str(folder), 'state': 'copying',
                         'started': time.strftime('%Y-%m-%d %H:%M:%S')})
    links = []
    total_files = total_bytes = 0
    for part, _ in pairs(kind, source, folder):
        f, b, _l = tree_stats(part)
        total_files, total_bytes = total_files + f, total_bytes + b
    base = {'files': 0, 'bytes': 0}

    def report(done, nbytes, rel):
        if progress:
            progress({'done': base['files'] + done, 'total': total_files, 'bytes': base['bytes'] + nbytes,
                      'bytes_total': total_bytes, 'current': rel})

    for src, dst in pairs(kind, source, folder):
        files, nbytes, found = copy_tree(src, dst, report, cancel)
        base['files'] += files
        base['bytes'] += nbytes
        links += found
    write_journal(core, {'kind': kind, 'source': str(source), 'target': str(folder), 'state': 'verifying'})
    if progress:
        progress({'verifying': True})
    bad = []
    for src, dst in pairs(kind, source, folder):
        bad += verify_tree(src, dst, deep=(kind == 'save'), cancel=cancel)
    if bad:
        raise RuntimeError('verify', len(bad), bad[0])
    switch(core, settings, kind, folder, save)
    return {'ok': True, 'source': str(source), 'target': str(folder), 'links': len(links)}


def switch(core, settings, kind, folder, save=None):
    """Points the setting at the folder (its parent, which is what the player picked) and ends the journal."""
    folder = Path(folder)
    default = default_cache(core) if kind == 'cache' else default_save(core)
    if os.path.normcase(os.path.abspath(folder)) == os.path.normcase(os.path.abspath(default)):
        settings[kind + '_dir'] = ''
    else:
        settings[kind + '_dir'] = str(folder.parent if folder.name in (CACHE_NAME, SAVE_NAME) else folder)
    if save:
        save(settings)
    activate(core, settings)
    clear_journal(core)


def reset_plan(core, settings, kind):
    """Back to the default folder: the same plan, with the default as the target."""
    target = default_cache(core) if kind == 'cache' else default_save(core)
    return plan_for(core, settings, kind, target)


def unfinished(core):
    """The move a crash or a cancel left half done, or None."""
    journal = read_journal(core)
    return journal if journal and journal.get('state') in ('copying', 'verifying') else None


def report_lines(core, settings):
    """For Check my setup / the support file: {'cache','save','fallback':[text],'unfinished':text|''}."""
    found = effective(core, settings)
    journal = unfinished(core)
    return {'cache': str(found['cache']), 'save': str(found['save']),
            'custom': {k: bool((settings.get(k + '_dir') or '').strip()) for k in ('cache', 'save')},
            'fallback': fallback_texts(core, settings),
            'unfinished': tr(core, 'unfinished', target=journal.get('target', '')) if journal else ''}
