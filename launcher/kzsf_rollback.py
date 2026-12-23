# SPDX-License-Identifier: GPL-2.0-or-later
"""Going back to OWL 1.2.0 (owl-tools/research/ROLLBACK-1.2.0.md).

1. The first time 1.3 starts over a setup of an older OWL, the old launcher.json and settings.ini are kept
   as launcher.json.owl-1.2.0.bak / settings.ini.owl-1.2.0.bak next to them: once, never overwritten.
2. "Go back to OWL 1.2.0" (Advanced): after the player's click on a page that names the exact file, its
   source and size, the launcher downloads that one file (or takes the zip the player downloaded), checks
   its SHA-256 against the value below (the one published in the v1.2.0 GitHub release), unpacks it into a NEW folder
   next to this one (OWL-1.2.0; never over this folder, never in the game's folders), puts the settings
   there (the kept 1.2.0 ones, else a copy of today's that 1.2.0 shows right) and COPIES the saves there:
   1.2.0 keeps its saves in its own user/ps4 folder and does not know a chosen save folder. Nothing in this
   folder or anywhere else is changed or deleted.

1.2.0 reads a launcher.json / settings.ini written by 1.3 without trouble (checked against the v1.2.0
sources: unknown keys are skipped, the prompt style is clamped, an unknown upscaler falls back to FSR 3.1).
The copy only maps the values 1.2.0 does not have to the nearest one it has, so its own page shows them.
"""
import hashlib
import json
import os
from pathlib import Path
import shutil

VERSION = '1.2.0'
NAME = 'KillzoneShadowFall-OWL-1.2.0-windows.zip'
URL = 'https://github.com/buser2/killzone-shadowfall-owl/releases/download/v1.2.0/' + NAME
PAGE = 'https://github.com/buser2/killzone-shadowfall-owl/releases/tag/v1.2.0'
SIZE = 119599238
SHA256 = 'b0aa1afe3765f91e02ef8cef9a59de760597658affb7841fbc6670008f3364a8'  # the v1.2.0 release body; GitHub's digest agrees
FOLDER = 'OWL-1.2.0'
LAUNCHER_EXE = 'Killzone Shadow Fall OWL.exe'
SUFFIX = '.owl-1.2.0.bak'
SETTINGS_FILES = ('launcher.json', 'settings.ini')
# Keys every 1.3 launcher.json has (LAUNCHER_DEFAULTS, saved whole): a file without them is an older OWL's.
KEYS_13 = ('cache_dir', 'save_dir')
# What 1.2.0 does not know, mapped to what it has (its page would show an empty choice otherwise).
SAFE_JSON = {'res_method': {'xess': 'upscale'}}
SAFE_INI = {'prompt_style': {'4': '2', '5': '0'}}  # DualSense -> PS4, Switch 2 Pro -> automatic
DROP_JSON = ('cache_dir', 'save_dir')  # the copy keeps its saves in its own folder
SAVE_PARTS = ('savedata', 'savedata_backups', 'screenshots', 'trophy')
SPACE = 1 << 30  # the zip, its unpacked files (~440 MB) and the saves, with room to spare

TEXTS = {
    'es': {
        'sec': 'Versión anterior',
        'label': 'Volver a OWL 1.2.0',
        'help': 'Si OWL 1.3 te da problemas, instala OWL 1.2.0 en una carpeta nueva al lado de esta, con tus partidas y '
                'ajustes copiados. Esta carpeta no se toca: puedes volver a 1.3 cuando quieras.',
        'button': 'Volver a 1.2.0…',
        'explain': 'Volver a OWL 1.2.0\n\n'
                   'OWL instala la versión 1.2.0 en una carpeta NUEVA al lado de esta:\n{target}\n\n'
                   '• Esta carpeta (OWL 1.3) no se cambia ni se borra.\n'
                   '• Tus partidas, sus copias, las capturas y el progreso de trofeos se COPIAN a la carpeta nueva. '
                   'Lo que juegues en 1.2.0 queda en 1.2.0; tus partidas de 1.3 siguen donde están.{save_note}\n'
                   '• Ajustes: {settings_note}\n'
                   '• La primera partida con 1.2.0 prepara los shaders otra vez (tarda un poco más).\n'
                   '• No se toca la carpeta del juego.\n\n'
                   'En el paso siguiente ves exactamente qué se descarga antes de que empiece.',
        'save_custom': '\n  Usas una carpeta propia para las partidas ({folder}): 1.2.0 no sabe usarla, por eso se '
                       'copian desde ahí a la carpeta nueva.',
        'settings_backup': 'se usan los de 1.2.0 que OWL guardó la primera vez que abriste 1.3.',
        'settings_copy': 'se copian los de ahora (lo que 1.2.0 no tiene, como XeSS, pasa a la opción más parecida).',
        'confirm': 'Se descargará UN archivo, solo después de tu clic:\n\n'
                   'Archivo: {name}\nTamaño: {size}\nDe: {url}\n(la versión 1.2.0 publicada en GitHub por Buser)\n\n'
                   'Antes de instalarlo, OWL comprueba que sea exactamente ese archivo (SHA-256 {sha}…). '
                   'Si no coincide, no instala nada.\n\n'
                   '¿Ya lo descargaste tú? Elige «Ya tengo el zip» y la carpeta donde está.',
        'download': 'Descargar e instalar', 'have_zip': 'Ya tengo el zip', 'next': 'Siguiente',
        'downloading': 'Descargando… {done} de {total}',
        'checking': 'Comprobando el archivo…', 'unpacking': 'Instalando en {target}…', 'copying': 'Copiando tus partidas…',
        'cancel': 'Cancelar', 'cancelled': 'Cancelado. No se instaló nada.',
        'done': 'Listo: OWL 1.2.0 está en\n{target}\n\nPara jugar con 1.2.0, abre esa carpeta y ejecuta «{exe}» '
                '(puedes crear su acceso directo desde su propio launcher). Para volver a 1.3, abre esta carpeta como '
                'siempre. 1.2.0 te ofrecerá actualizar a 1.3: dile que no mientras quieras quedarte en 1.2.0.',
        'open': 'Abrir la carpeta', 'close': 'Cerrar', 'page': 'Abrir la página de la versión',
        'failed': 'No se pudo instalar OWL 1.2.0: {error}\n\nNo se cambió nada en esta carpeta.',
        'manual': 'Sin conexión o con la descarga bloqueada, hazlo a mano, solo con clics:\n'
                  '1. «Abrir la página de la versión» y descarga {name}.\n'
                  '2. Vuelve aquí: «Volver a 1.2.0…», «Siguiente» y «Ya tengo el zip»; elige la carpeta de descargas.\n'
                  'OWL comprueba el archivo e instala 1.2.0 en la carpeta nueva con tus partidas, igual que arriba.',
        'no_zip': 'En esa carpeta no está {name}. Descárgalo desde la página de la versión sin cambiarle el nombre.',
        'bad_hash': 'El archivo no es el de OWL 1.2.0 publicado (su SHA-256 no coincide). No se instaló nada.',
        'bad_size': 'la descarga quedó incompleta',
        'busy_game': 'Cierra el juego antes de volver a 1.2.0.',
        'busy': 'Ya hay una instalación de 1.2.0 en curso.',
        'busy_update': 'Hay una actualización en curso.',
        'no_space': 'Hace falta al menos {need} libre en el disco de {where} (hay {free}).',
        'not_writable': 'OWL no puede crear una carpeta al lado de esta ({where}). Mueve OWL a una carpeta tuya '
                        '(no a Archivos de programa) o hazlo a mano: {manual}',
        'in_game_folder': 'La carpeta nueva quedaría dentro de la carpeta del juego ({folder}). Mueve OWL fuera de '
                          'la carpeta del juego primero.',
        'already': 'Ya hay una OWL 1.2.0 instalada al lado: {folder}',
        'already_q': '¿Instalar otra copia en una carpeta nueva?',
        'manual_short': 'descarga {name} desde {page}, haz clic derecho, «Extraer todo» en una carpeta nueva y copia '
                        'tu carpeta user\\ps4\\savedata a la misma ruta dentro de ella.',
    },
    'en': {
        'sec': 'Previous version',
        'label': 'Go back to OWL 1.2.0',
        'help': 'If OWL 1.3 gives you trouble, this installs OWL 1.2.0 in a new folder next to this one, with your saves '
                'and settings copied over. This folder stays as it is: you can go back to 1.3 any time.',
        'button': 'Go back to 1.2.0…',
        'explain': 'Go back to OWL 1.2.0\n\n'
                   'OWL installs version 1.2.0 in a NEW folder next to this one:\n{target}\n\n'
                   '• This folder (OWL 1.3) is not changed or deleted.\n'
                   '• Your saves, their backups, screenshots and trophy progress are COPIED to the new folder. '
                   'What you play in 1.2.0 stays in 1.2.0; your 1.3 saves stay where they are.{save_note}\n'
                   '• Settings: {settings_note}\n'
                   '• The first start of 1.2.0 prepares the shaders again (it takes a bit longer).\n'
                   '• The game folder is not touched.\n\n'
                   'The next step shows exactly what is downloaded before anything starts.',
        'save_custom': '\n  You keep your saves in a folder of your own ({folder}): 1.2.0 cannot use it, so they are '
                       'copied from there into the new folder.',
        'settings_backup': 'the 1.2.0 ones OWL kept the first time you opened 1.3 are used.',
        'settings_copy': 'today\'s are copied (what 1.2.0 does not have, like XeSS, becomes the nearest choice).',
        'confirm': 'ONE file will be downloaded, only after your click:\n\n'
                   'File: {name}\nSize: {size}\nFrom: {url}\n(the 1.2.0 release Buser published on GitHub)\n\n'
                   'Before installing it, OWL checks that it is exactly that file (SHA-256 {sha}…). '
                   'If it does not match, nothing is installed.\n\n'
                   'Downloaded it yourself already? Choose "I have the zip" and the folder it is in.',
        'download': 'Download and install', 'have_zip': 'I have the zip', 'next': 'Next',
        'downloading': 'Downloading… {done} of {total}',
        'checking': 'Checking the file…', 'unpacking': 'Installing in {target}…', 'copying': 'Copying your saves…',
        'cancel': 'Cancel', 'cancelled': 'Cancelled. Nothing was installed.',
        'done': 'Done: OWL 1.2.0 is in\n{target}\n\nTo play 1.2.0, open that folder and run "{exe}" (its own '
                'launcher can make a desktop shortcut). To go back to 1.3, open this folder as always. 1.2.0 will '
                'offer the update to 1.3: say no for as long as you want to stay on 1.2.0.',
        'open': 'Open the folder', 'close': 'Close', 'page': 'Open the release page',
        'failed': 'OWL 1.2.0 could not be installed: {error}\n\nNothing in this folder was changed.',
        'manual': 'Offline, or the download is blocked? Do it by hand, with clicks only:\n'
                  '1. "Open the release page" and download {name}.\n'
                  '2. Come back here: "Go back to 1.2.0…", "Next" and "I have the zip"; pick your downloads folder.\n'
                  'OWL checks the file and installs 1.2.0 in the new folder with your saves, as above.',
        'no_zip': '{name} is not in that folder. Download it from the release page without renaming it.',
        'bad_hash': 'This file is not the published OWL 1.2.0 (its SHA-256 does not match). Nothing was installed.',
        'bad_size': 'the download was incomplete',
        'busy_game': 'Close the game before going back to 1.2.0.',
        'busy': 'An install of 1.2.0 is already running.',
        'busy_update': 'An update is running.',
        'no_space': 'At least {need} must be free on the drive of {where} ({free} is free).',
        'not_writable': 'OWL cannot make a folder next to this one ({where}). Move OWL to a folder of your own (not '
                        'Program Files) or do it by hand: {manual}',
        'in_game_folder': 'The new folder would be inside the game folder ({folder}). Move OWL out of the game folder '
                          'first.',
        'already': 'An OWL 1.2.0 is already installed next to this one: {folder}',
        'already_q': 'Install another copy in a new folder?',
        'manual_short': 'download {name} from {page}, right-click it, "Extract All" into a new folder, and copy your '
                        'user\\ps4\\savedata folder to the same place inside it.',
    },
}


class Cancelled(Exception):
    pass


class RollbackError(Exception):
    """A reason to show; key and values index TEXTS."""

    def __init__(self, key, **values):
        super().__init__(key)
        self.key, self.values = key, values


def tr(core, key, **values):
    text = TEXTS.get(core.LANG, TEXTS['en']).get(key) or TEXTS['en'][key]
    return text.format(**values) if values else text


def texts(core):
    """The page's strings (rollback.js), prefixed rb_."""
    return {'rb_' + k: tr(core, k) for k in ('download', 'have_zip', 'next', 'cancel', 'open', 'close', 'page')}


# -- 1. the old settings, kept once --------------------------------------------------------------------

def keep_old_settings(user_dir):
    """Keeps launcher.json and settings.ini of an older OWL as *.owl-1.2.0.bak: only when launcher.json is
    an older OWL's (none of KEYS_13), only once (a .bak that exists is never replaced). Returns the copies."""
    user_dir = Path(user_dir)
    launcher = user_dir / 'launcher.json'
    if not launcher.is_file() or any((user_dir / (n + SUFFIX)).exists() for n in SETTINGS_FILES):
        return []
    try:
        data = json.loads(launcher.read_bytes().decode('utf-8-sig'))
    except (OSError, ValueError):
        return []  # unreadable: kzsf_launcher keeps a broken file as launcher.broken-*.json
    if not isinstance(data, dict) or any(k in data for k in KEYS_13):
        return []
    made = []
    for name in SETTINGS_FILES:
        source = user_dir / name
        if not source.is_file():
            continue
        try:
            with open(user_dir / (name + SUFFIX), 'xb') as out:  # 'x': never over an existing copy
                out.write(source.read_bytes())
            made.append(user_dir / (name + SUFFIX))
        except OSError:
            pass
    return made


def backups(user_dir):
    found = {n: Path(user_dir) / (n + SUFFIX) for n in SETTINGS_FILES}
    return found if found['launcher.json'].is_file() else {}


# -- 2. the plan -----------------------------------------------------------------------------------------

def target_folder(port_dir):
    """OWL-1.2.0 next to this folder, or OWL-1.2.0 (2), (3)… when that name is taken."""
    parent = Path(port_dir).resolve().parent
    for n in range(1, 100):
        folder = parent / (FOLDER if n == 1 else f'{FOLDER} ({n})')
        if not folder.exists():
            return folder
    raise RollbackError('not_writable', where=parent, manual='')


def installed(port_dir):
    """An earlier OWL-1.2.0 next to this folder (its launcher exe is there), or None."""
    folder = Path(port_dir).resolve().parent / FOLDER
    return folder if (folder / LAUNCHER_EXE).is_file() else None


def _inside(path, folder):
    try:
        Path(path).resolve().relative_to(Path(folder).resolve())
        return True
    except (ValueError, OSError):
        return False


def plan(core, settings):
    """What would happen: target, settings source, save folder. RollbackError when it cannot."""
    target = target_folder(core.PORT_DIR)
    game_folders = [settings.get('game_dir'), settings.get('update_dir'), *(settings.get('dlc_dirs') or [])]
    for folder in filter(None, game_folders):
        if isinstance(folder, str) and folder.strip() and _inside(target, folder):
            raise RollbackError('in_game_folder', folder=folder)
    parent = target.parent
    if not os.access(parent, os.W_OK):
        raise RollbackError('not_writable', where=parent, manual=manual_short(core))
    free = shutil.disk_usage(parent).free
    saves = core.save_root()
    need = SPACE + _size(saves)
    if free < need:
        raise RollbackError('no_space', need=core.human_size(need), where=parent, free=core.human_size(free))
    custom = bool((settings.get('save_dir') or '').strip())
    return {'target': target, 'saves': saves, 'custom_saves': custom,
            'settings': 'backup' if backups(core.USER_DIR) else 'copy', 'already': installed(core.PORT_DIR)}


def manual_short(core):
    return tr(core, 'manual_short', name=NAME, page=PAGE)


def explain(core, the_plan):
    note = tr(core, 'save_custom', folder=the_plan['saves']) if the_plan['custom_saves'] else ''
    text = tr(core, 'explain', target=the_plan['target'], save_note=note,
              settings_note=tr(core, 'settings_backup' if the_plan['settings'] == 'backup' else 'settings_copy'))
    if the_plan['already']:
        text = tr(core, 'already', folder=the_plan['already']) + '\n' + tr(core, 'already_q') + '\n\n' + text
    return text


def confirm_text(core):
    return tr(core, 'confirm', name=NAME, size=f'{core.human_size(SIZE)} ({SIZE:,} bytes)', url=URL, sha=SHA256[:16])


# -- 3. the work ------------------------------------------------------------------------------------------

def _size(folder):
    total = 0
    for part in SAVE_PARTS:
        for root, _, files in os.walk(Path(folder) / part):
            for name in files:
                try:
                    total += os.stat(os.path.join(root, name)).st_size
                except OSError:
                    pass
    return total


def sha256(path):
    digest = hashlib.sha256()
    with open(path, 'rb') as f:
        while chunk := f.read(1 << 20):
            digest.update(chunk)
    return digest.hexdigest()


def find_zip(folder):
    """The release zip in a folder the player picked (or the file itself)."""
    folder = Path(folder)
    if folder.is_file() and folder.name.lower() == NAME.lower():
        return folder
    match = folder / NAME
    return match if match.is_file() else None


def safe_settings(core, settings, ini_text):
    """1.2.0-friendly copies of today's launcher.json and settings.ini (see SAFE_JSON / SAFE_INI)."""
    data = {k: v for k, v in settings.items() if k not in DROP_JSON}
    for key, mapping in SAFE_JSON.items():
        if data.get(key) in mapping:
            data[key] = mapping[data[key]]
    lines = []
    for line in ini_text.splitlines():
        key, eq, value = line.partition('=')
        if eq and key.strip() in SAFE_INI and value.strip() in SAFE_INI[key.strip()]:
            line = f'{key}={SAFE_INI[key.strip()][value.strip()]}'
        lines.append(line)
    return json.dumps(data, indent=2, ensure_ascii=False), '\n'.join(lines) + ('\n' if lines else '')


def run(core, settings, the_plan, work, zip_path=None, download=None, progress=None, cancelled=lambda: False):
    """Download (unless zip_path), check, unpack into the plan's NEW folder, settings, saves. Returns the folder.
    `download(release, folder, progress)` is kzsf_update.download (tests pass their own)."""
    work = Path(work)
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir(parents=True)
    say = progress or (lambda *a: None)
    target = Path(the_plan['target'])
    made = False
    try:
        if zip_path is None:
            def step(done, total):
                if cancelled():
                    raise Cancelled()
                say('download', done, total or SIZE)
            try:
                zip_path = download({'url': URL, 'name': NAME, 'size': SIZE}, work, step)
            except OSError as error:
                if 'incomplete' in str(error):
                    raise RollbackError('failed', error=tr(core, 'bad_size')) from error
                raise
        say('checking', 0, 0)
        if sha256(zip_path) != SHA256:
            if Path(zip_path).parent == work:
                Path(zip_path).unlink(missing_ok=True)
            raise RollbackError('bad_hash')
        if cancelled():
            raise Cancelled()
        say('unpacking', 0, 0)
        source = core.kzsf_update.extract(zip_path, work / 'unpacked', LAUNCHER_EXE)
        if target.exists():  # taken since the plan: never into a folder that is there
            raise RollbackError('already', folder=target)
        target.mkdir(parents=False)
        made = True
        for item in source.iterdir():
            shutil.move(str(item), str(target / item.name))
        user = target / 'user'
        user.mkdir(exist_ok=True)
        kept = backups(core.USER_DIR)
        if kept:
            for name, path in kept.items():
                if path.is_file():
                    shutil.copyfile(path, user / name)
        else:
            ini = core.SETTINGS_FILE.read_bytes().decode('utf-8', 'replace') if core.SETTINGS_FILE.is_file() else ''
            launcher_json, ini_text = safe_settings(core, settings, ini)
            (user / 'launcher.json').write_text(launcher_json, encoding='utf-8')
            if ini_text:
                (user / 'settings.ini').write_text(ini_text, encoding='utf-8')
        say('copying', 0, 0)
        saves = Path(the_plan['saves'])
        for part in SAVE_PARTS:
            if (saves / part).is_dir():
                shutil.copytree(saves / part, user / 'ps4' / part, dirs_exist_ok=True)
        key = core.PS4_DIR / 'trophy' / 'key.txt'  # the trophy key stays in user/ps4 even with a chosen save folder
        if key.is_file() and not (user / 'ps4' / 'trophy' / 'key.txt').exists():
            (user / 'ps4' / 'trophy').mkdir(parents=True, exist_ok=True)
            shutil.copyfile(key, user / 'ps4' / 'trophy' / 'key.txt')
        return target
    except BaseException:
        if made:
            shutil.rmtree(target, ignore_errors=True)  # only the folder this call made
        raise
    finally:
        shutil.rmtree(work, ignore_errors=True)
