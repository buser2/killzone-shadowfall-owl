# SPDX-License-Identifier: GPL-2.0-or-later
"""Share my shader list: the player's new shader recipes, prepared to send to the developer.

OWL ships a recipe list (warmup/variants.list.gz: H, V and P lines, read by the game's
vk_warmup_files.cpp) that pre-builds shaders on the first start. A player's cache
(user/ps4/cache/<TITLE_ID>/) knows recipes the list lacks. This module finds them and writes them in
the list's own format:

  H 1 280 7 5 <APP_VER> 8 <profile.bin, hex>          one header line
  V <pgm> <hw> <sw> <perm> <spv hash> <spec, hex>     one per shader stage (spv hash is a placeholder)
  P <pipeline key, hex>                               one per pipeline (.key file)

Only what the list needs leaves the PC: the pipeline keys, each stage's specialization (the first
bytes of its .meta, up to specend) and its program hash. Nothing after specend in a .meta (the rest is
a dump of memory that can hold anything), no .spv, no paths, no names. The launcher starts nothing on
its own: sending is the player's click.

core is the kzsf_launcher module (paths, version, language).
"""
import base64
import gzip
import hashlib
import os
from pathlib import Path
import re
import struct
import textwrap
import time
from urllib.parse import quote

MASK = (1 << 64) - 1
KEY_VERSION = 5
META_VERSION = 7
BINARY_VERSION = 8
KEY_SIZES = (16, 1600)  # compute, graphics; longer keys carry tessellation SPIR-V and are skipped
INFO_PGM_OFFSET = 6336  # the program hash in the Info dump, from specend: the only byte read after it
MOTION_FLAG = 100  # spec offset of runtime_info.hw.vs.motion_vectors (12 + 88)
HW_VERTEX, HW_GEOMETRY = 1, 2
VS_COPY = slice(132, 148)  # the geometry stage's vs_copy span (an address and a size): zeroed
SPV_PLACEHOLDER = '0' * 16
# RecompLauncher's Report a Problem attaches the last 60 lines of the newest game log, read from its last 64 KB.
LOG_LIMIT = 62000
LOG_LINES = 58
B64_LINE = 1200
PARTS_FILE = 'parts.txt'
LOG_NAME = 'owl-shader-list.log'
LOG_BEGIN = '-----BEGIN OWL SHADER LIST-----'
LOG_END = '-----END OWL SHADER LIST-----'
SHARE_DIR = 'shader-share'
# RecompLauncher's "Report to RecompLauncher" goes to RecompLauncher's team, not to OWL's developer,
# and only its reviews reach the developer: until the review route is built (OWL 1.3), GitHub only.
RL_ROUTE = False
SHARED_FILE = 'shared.txt'
ISSUE_URL = 'https://github.com/buser2/killzone-shadowfall-owl/issues/new'
ISSUE_TEMPLATE = 'shader-list.yml'  # blank issues are off: the link must name the form
TITLE_RE = re.compile(r'^[A-Z]{4}\d{5}$')
VERSION_RE = re.compile(r'^\d{2}\.\d{2}$')

TEXTS = {
    'es': {
        'ask_title': 'Ayuda a que OWL vaya más fluido para todos',
        'ask_what': 'Qué: una lista de ID de shaders que tu juego construyó. Sin datos personales, sin archivos '
                    'del juego, sin capturas.',
        'ask_why': 'Para qué: así la próxima versión de OWL los construye de antemano y todos tienen menos '
                   'tirones.',
        'ask_how': 'Cómo: OWL la prepara solo; la envías con un clic cuando quieras.',
        'ask_check': 'Compruébalo tú: antes de enviar nada, «Ver qué se envía» abre el archivo exacto en el '
                     'Bloc de notas.',
        'see': 'Ver qué se envía',
        'see_head': 'Esto es exactamente lo que OWL envía ({n} pipelines), sin comprimir. Cada línea es un ID '
                    'de shader o los ajustes de un pipeline en hexadecimal: sin nombres, rutas, datos '
                    'personales, archivos del juego ni capturas. El archivo enviado es esta misma lista '
                    'comprimida (gzip).',
        'ask_yes': 'Sí, prepararla automáticamente (recomendado)', 'ask_no': 'No, gracias',
        'toggle': 'Preparar mi lista de shaders',
        'toggle_help': 'OWL prepara en segundo plano la lista de shaders que tu juego construyó y que la lista '
                       'de OWL aún no tiene. No se envía nada solo: la envías tú, desde Inicio.',
        'card_title': 'Ayuda a que OWL vaya más fluido',
        'card_count': 'Tu juego construyó {n} pipelines de shaders que la lista de OWL todavía no tiene.',
        'card_why': 'Si los envías, la próxima versión de OWL los construye de antemano y todos tienen menos '
                    'tirones.',
        'card_counting': 'Mirando tu caché de shaders…',
        'card_thanks': 'Gracias: tu juego no tiene shaders nuevos para OWL por ahora.',
        'send_rl': 'Enviar con RecompLauncher', 'send_github': 'Enviar en GitHub', 'sent': 'Ya la envié',
        'busy': 'Preparando la lista…',
        'rl_done': 'La lista está lista (parte {part}: {n} pipelines{more}).\n\nEn RecompLauncher, abre Killzone '
                   'Shadow Fall OWL, pulsa Más (...), luego Solucionar problemas > Informar a RecompLauncher..., '
                   'elige «Algo falló», escribe «Shader list» y pulsa Enviar. Hazlo antes de volver a jugar: un '
                   'log nuevo del juego reemplazaría la lista.\n\nDespués, en OWL, pulsa «Ya la envié».',
        'rl_more': ', quedan {rest} para la próxima parte',
        'card_parts': 'Con RecompLauncher se envía en partes: ahora toca la parte {part} de unas {parts}.',
        'github_done': 'La lista ({n} pipelines) está en la carpeta que se abrió. En la página de GitHub que se '
                       'abre, arrastra ese archivo al cuadro de texto y envía el reporte.\n\nDespués, pulsa «Ya la '
                       'envié».',
        'sent_done': 'Anotado. Gracias: la próxima cuenta solo mostrará lo más nuevo.',
        'failed': 'No se pudo preparar la lista: {error}',
        'issue_title': 'Lista de shaders (OWL {owl}, {n} pipelines)',
        'issue_body': 'Arrastra aquí el archivo {name} (está en la carpeta que se abrió) y envía el reporte.\n\n'
                      'Contiene IDs y ajustes de shaders de {n} pipelines que construyó mi juego. Sin datos '
                      'personales, sin archivos del juego y sin capturas.',
    },
    'en': {
        'ask_title': 'Help make OWL smoother for everyone',
        'ask_what': 'What: a list of shader IDs your game built. No personal data, no game files, no '
                    'screenshots.',
        'ask_why': 'Why: it lets the next OWL release pre-build them, so everyone gets fewer stutters.',
        'ask_how': 'How: OWL prepares it automatically; you send it with one click when you want.',
        'ask_check': 'Check it yourself: before anything is sent, "See what\'s sent" opens the exact file in '
                     'Notepad.',
        'see': "See what's sent",
        'see_head': 'This is exactly what OWL sends ({n} pipelines), uncompressed. Each line is a shader ID or '
                    "a pipeline's settings in hex: no names, paths, personal data, game files or screenshots. "
                    'The file that is sent is this same list, compressed (gzip).',
        'ask_yes': 'Yes, prepare it automatically (recommended)', 'ask_no': 'No thanks',
        'toggle': 'Prepare my shader list',
        'toggle_help': "OWL prepares, in the background, the list of shaders your game built that OWL's list "
                       "doesn't have yet. Nothing is sent by itself: you send it from Home.",
        'card_title': 'Help make OWL smoother',
        'card_count': "Your game has built {n} shader pipelines OWL's list doesn't have yet.",
        'card_why': 'If you send them, the next OWL release pre-builds them and everyone gets fewer stutters.',
        'card_counting': 'Looking at your shader cache…',
        'card_thanks': 'Thank you: your game has no new shaders for OWL right now.',
        'send_rl': 'Send with RecompLauncher', 'send_github': 'Send on GitHub', 'sent': 'I sent it',
        'busy': 'Preparing the list…',
        'rl_done': 'The list is ready (part {part}: {n} pipelines{more}).\n\nIn RecompLauncher, open Killzone '
                   'Shadow Fall OWL, press More (...), then Troubleshoot > Report to RecompLauncher..., choose '
                   'Something Broke, type "Shader list", and press Send It. Do this before you play again: a new '
                   'game log would replace the list.\n\nThen, in OWL, press "I sent it".',
        'rl_more': ', {rest} more wait for the next part',
        'card_parts': 'With RecompLauncher it goes in parts: this one is part {part} of about {parts}.',
        'github_done': 'The list ({n} pipelines) is in the folder that just opened. On the GitHub page that '
                       'opens, drag that file into the text box and submit the report.\n\nThen press "I sent it".',
        'sent_done': 'Noted. Thank you: the next count will only show newer ones.',
        'failed': 'The list could not be prepared: {error}',
        'issue_title': 'Shader list (OWL {owl}, {n} pipelines)',
        'issue_body': 'Drag the file {name} (it is in the folder that just opened) here and submit.\n\n'
                      'It contains the IDs and settings of the shaders of {n} pipelines my game built. No '
                      'personal data, no game files and no screenshots.',
    },
}


def tr(core, key, **values):
    text = TEXTS.get(core.LANG, TEXTS['en']).get(key) or TEXTS['en'][key]
    return text.format(**values) if values else text


def texts(core):
    """The page's own words (the language's, the English where it lacks one)."""
    return {f'ss_{k}': v for k, v in {**TEXTS['en'], **TEXTS.get(core.LANG, {})}.items()}


# -- the recipe list ------------------------------------------------------------------------------

def hash_combine(seed, value):
    """The game's HashCombine(pgm, perm): the stage's perm hash, which names its .meta."""
    return (seed ^ ((value + 0x9e3779b9 + ((seed << 12) & MASK) + (seed >> 4)) & MASK)) & MASK


class ShippedList:
    """warmup/variants.list.gz: the header, the V keys (pgm, perm) and the P keys it has."""

    def __init__(self, header, v_lines, p_lines):
        self.header = header  # the H line's words
        self.v_lines = v_lines  # (pgm, perm) -> line
        self.p_lines = p_lines  # key hex -> line

    @classmethod
    def parse(cls, text):
        header, v_lines, p_lines = None, {}, {}
        for line in text.split('\n'):
            kind = line[:2]
            if kind == 'H ' and header is None:
                header = line.split()
            elif kind == 'V ':
                words = line.split()
                try:
                    v_lines[(int(words[1], 16), int(words[4]))] = line
                except (IndexError, ValueError):
                    continue
            elif kind == 'P ':
                p_lines[line[2:].strip()] = line
        return cls(header, v_lines, p_lines)

    @classmethod
    def load(cls, path):
        with gzip.open(path, 'rt', encoding='ascii', errors='replace', newline='') as f:
            return cls.parse(f.read())


def shipped_path(core):
    """The list the release carries: warmup/ in the install folder (the repository's own, from source)."""
    return Path(core.PORT_DIR) / 'warmup' / 'variants.list.gz'


# -- the player's cache ---------------------------------------------------------------------------

def find_cache(core):
    """(title id, folder) of the title under user/ps4/cache with the most .key files; None without one."""
    root = core.cache_root() if hasattr(core, 'cache_root') else Path(core.PS4_DIR) / 'cache'
    best = None
    try:
        folders = [p for p in root.iterdir() if p.is_dir() and TITLE_RE.match(p.name)]
    except OSError:
        return None
    for folder in folders:
        try:
            count = sum(1 for e in os.scandir(folder) if e.name.endswith('.key'))
        except OSError:
            continue
        if count and (best is None or count > best[0]):
            best = (count, folder.name, folder)
    return (best[1], best[2]) if best else None


def app_version(core, settings):
    """APP_VER of the game's param.sfo (the update's when there is one), 01.81 when unreadable."""
    folders = []
    try:
        update = core.update_folder_root(settings.get('update_dir', '')) if settings.get('update_dir') else None
    except Exception:  # noqa: BLE001  (a folder that cannot be read: the game's own)
        update = None
    if update:
        folders.append(Path(update))
    if settings.get('game_dir'):
        folders.append(Path(settings['game_dir']))
    for folder in folders:
        sfo = core.read_sfo(folder / 'sce_sys' / 'param.sfo')
        version = str((sfo or {}).get('APP_VER', '')).strip()
        if VERSION_RE.match(version):
            return version
    return core.GAME_VERSION


def specend(meta):
    """Where the specialization ends in a .meta (see vk_pipeline_serialization.cpp); None if it does not fit."""
    try:
        p = 24 + 12 + 280
        p += 8 + struct.unpack_from('<Q', meta, p)[0]
        flag = struct.unpack_from('<Q', meta, p)[0]
        p += 8
        if flag:
            p += 6
            count = struct.unpack_from('<Q', meta, p)[0]
            p += 8 + 9 * count
        for size in (12, 12, 24, 8, 1):
            count = struct.unpack_from('<Q', meta, p)[0]
            p += 8 + count * size
    except struct.error:
        return None
    return p if 0 < p <= len(meta) else None


def read_stage(path, perm_hash):
    """The V line's parts of one .meta: (pgm, hw, sw, perm, spec bytes), 'motion' for a motion-vector
    vertex shader, None for a file this build cannot use."""
    try:
        meta = Path(path).read_bytes()
    except OSError:
        return None
    if len(meta) < 40:
        return None
    version, binary, name_hash, perm = struct.unpack_from('<IIQQ', meta)
    if (version, binary, name_hash) != (META_VERSION, BINARY_VERSION, perm_hash):
        return None
    end = specend(meta)
    if end is None or end + INFO_PGM_OFFSET + 8 > len(meta) or end - 24 < MOTION_FLAG + 1:
        return None
    pgm = struct.unpack_from('<Q', meta, end + INFO_PGM_OFFSET)[0]
    if hash_combine(pgm, perm) != perm_hash:
        return None
    sw, hw = struct.unpack_from('<II', meta, 36)
    spec = bytearray(meta[24:end])  # nothing after end is ever read
    if hw == HW_VERTEX and spec[MOTION_FLAG]:
        return 'motion'
    if hw == HW_GEOMETRY and len(spec) >= VS_COPY.stop:
        spec[VS_COPY] = bytes(16)
    return pgm, hw, sw, perm, bytes(spec)


def v_line(stage):
    pgm, hw, sw, perm, spec = stage
    return f'V {pgm:x} {hw} {sw} {perm} {SPV_PLACEHOLDER} {spec.hex()}'


def key_stages(key):
    """The stage perm hashes a pipeline key names; None for a key this reader does not take."""
    if len(key) not in KEY_SIZES or struct.unpack_from('<I', key, 0)[0] != KEY_VERSION:
        return None
    compute = struct.unpack_from('<I', key, 4)[0]
    if compute == 1 and len(key) == 16:
        return [struct.unpack_from('<Q', key, 8)[0]]
    if compute == 0 and len(key) == 1600:
        return [h for h in struct.unpack_from('<6Q', key, 8) if h]
    return None


def line_sha1(p_line):
    return hashlib.sha1(p_line.encode('ascii')).hexdigest()


def shared_set(core):
    try:
        text = (Path(core.USER_DIR) / SHARE_DIR / SHARED_FILE).read_text(encoding='ascii', errors='ignore')
    except OSError:
        return set()
    return {w for w in text.split() if re.fullmatch(r'[0-9a-f]{40}', w)}


def mark_shared(core, p_lines):
    """Records the P lines as sent: one sha1 each in user/shader-share/shared.txt."""
    folder = Path(core.USER_DIR) / SHARE_DIR
    folder.mkdir(parents=True, exist_ok=True)
    known = shared_set(core)
    new = sorted({line_sha1(line) for line in p_lines} - known)
    with open(folder / SHARED_FILE, 'a', encoding='ascii', newline='\n') as f:
        f.writelines(h + '\n' for h in new)
    return len(new)


class Export:
    """The new recipes: header, V lines by (pgm, perm), and P entries (line, sha1, stage keys) in order."""

    def __init__(self, title='', app_ver='', header='', v_lines=None, entries=None, skipped=0, dropped=0):
        self.title, self.app_ver, self.header = title, app_ver, header
        self.v_lines = v_lines or {}
        self.entries = entries or []
        self.skipped = skipped  # keys that are not 16 or 1600 bytes (tessellation) or not version 5
        self.dropped = dropped  # new pipelines with a stage this build cannot read or use
        self.error = ''

    @property
    def pipelines(self):
        return len(self.entries)

    @property
    def stages(self):
        return len(self.v_lines)

    def text(self, count=None):
        """H, V and P lines of the first `count` pipelines (all by default), '\\n' after each."""
        entries = self.entries if count is None else self.entries[:count]
        needed = sorted({k for e in entries for k in e[2]})
        lines = [self.header] + [self.v_lines[k] for k in needed] + [e[0] for e in entries]
        return '\n'.join(lines) + '\n'

    def stages_of(self, count=None):
        entries = self.entries if count is None else self.entries[:count]
        return len({k for e in entries for k in e[2]})

    def gz(self, count=None):
        return gzip.compress(self.text(count).encode('ascii'), 9, mtime=0)


def build_export(cache_dir, shipped, shared, app_ver, title=''):
    """The recipes in cache_dir that `shipped` (a ShippedList) and `shared` (sha1 set) lack. Reads the
    .key files and only the .meta files the new keys name."""
    cache_dir = Path(cache_dir)
    export = Export(title=title, app_ver=app_ver)
    try:
        profile = (cache_dir / 'profile.bin').read_bytes()
    except OSError:
        profile = b''
    if not profile and shipped.header and len(shipped.header) >= 8:
        profile_hex = shipped.header[7]
    else:
        profile_hex = profile.hex()
    if not 0 < len(profile_hex) <= 4096:
        export.error = 'profile.bin'
        return export
    export.header = f'H 1 280 {META_VERSION} {KEY_VERSION} {app_ver} {BINARY_VERSION} {profile_hex}'
    try:
        names = sorted(e.name for e in os.scandir(cache_dir) if e.name.endswith('.key'))
    except OSError:
        return export
    stage_cache = {}
    found = {}
    for name in names:
        try:
            key = (cache_dir / name).read_bytes()
        except OSError:
            continue
        stages = key_stages(key)
        if stages is None:
            export.skipped += 1
            continue
        p_line = 'P ' + key.hex()
        if key.hex() in shipped.p_lines or line_sha1(p_line) in shared:
            continue
        parsed = []
        for perm_hash in stages:
            if perm_hash not in stage_cache:
                stage_cache[perm_hash] = read_stage(cache_dir / f'0x{perm_hash:016x}.meta', perm_hash)
            parsed.append(stage_cache[perm_hash])
        if not stages or any(not isinstance(s, tuple) for s in parsed):
            export.dropped += 1
            continue
        keys = [(s[0], s[3]) for s in parsed]
        for stage_key, stage in zip(keys, parsed):
            found[stage_key] = stage
        export.entries.append((p_line, line_sha1(p_line), keys))
    needed = {k for e in export.entries for k in e[2]}
    export.v_lines = {k: v_line(found[k]) for k in sorted(needed) if k not in shipped.v_lines}
    # A stage the list has already needs no V line; the entries still name it.
    for entry in export.entries:
        entry[2][:] = [k for k in entry[2] if k in export.v_lines]
    return export


def compute(core, settings):
    """The export for this player: Export (error set when there is nothing to read or compare with)."""
    found = find_cache(core)
    if not found:
        return Export()
    title, folder = found
    try:
        shipped = ShippedList.load(shipped_path(core))
    except (OSError, EOFError, ValueError):
        export = Export(title=title)
        export.error = 'list'
        return export
    return build_export(folder, shipped, shared_set(core), app_version(core, settings), title)


# -- the two ways to send -------------------------------------------------------------------------

def parts_sent(core):
    try:
        return max(0, int((Path(core.USER_DIR) / SHARE_DIR / PARTS_FILE).read_text(encoding='ascii').strip()))
    except (OSError, ValueError):
        return 0


def add_part(core):
    """One more RecompLauncher part is sent."""
    folder = Path(core.USER_DIR) / SHARE_DIR
    folder.mkdir(parents=True, exist_ok=True)
    (folder / PARTS_FILE).write_text(f'{parts_sent(core) + 1}\n', encoding='ascii')


def log_text(core, export, count=None, part=1):
    """The log's text for the first `count` pipelines: lines of at most B64_LINE characters."""
    n = export.pipelines if count is None else count
    b64 = base64.b64encode(export.gz(n)).decode('ascii')
    body = [b64[i:i + B64_LINE] for i in range(0, len(b64), B64_LINE)]
    head = ['OWL shader list v1',
            f'owl={core.OWL_VERSION} title={export.title} app_ver={export.app_ver} part={part} pipelines={n} '
            f'stages={export.stages_of(n)} remaining={export.pipelines - n}']
    return '\n'.join(head + [LOG_BEGIN] + body + [LOG_END]) + '\n'


def fits(text):
    return len(text.encode('ascii')) <= LOG_LIMIT and text.count('\n') <= LOG_LINES


def fit_count(core, export, part=1):
    """The most pipelines (in order) one log part holds."""
    low, high = 0, export.pipelines
    while low < high:
        middle = (low + high + 1) // 2
        if fits(log_text(core, export, middle, part)):
            low = middle
        else:
            high = middle - 1
    return low


def parts_estimate(core, export):
    """(this part's number, about how many parts in all) for the card."""
    part = parts_sent(core) + 1
    fit = fit_count(core, export, part) if export.pipelines else 0
    rest = -(-export.pipelines // fit) if fit else 1
    return part, part - 1 + rest


def write_log(core, export):
    """user/logs/owl-shader-list.log: the next part, as many pipelines as fit in LOG_LIMIT bytes and
    LOG_LINES lines. Returns (path, pipelines in it)."""
    part = parts_sent(core) + 1
    count = fit_count(core, export, part)
    folder = Path(core.LOGS_DIR)
    folder.mkdir(parents=True, exist_ok=True)
    path = folder / LOG_NAME
    path.write_bytes(log_text(core, export, count, part).encode('ascii'))
    os.utime(path, None)  # the newest log: what a report picks up
    return path, count


def write_gz(core, export):
    """user/shader-share/owl-shaders-<date>.gz with every new pipeline."""
    folder = Path(core.USER_DIR) / SHARE_DIR
    folder.mkdir(parents=True, exist_ok=True)
    path = folder / f"owl-shaders-{time.strftime('%Y-%m-%d_%H-%M-%S')}.gz"
    path.write_bytes(export.gz())
    return path


def write_preview(core, export):
    """user/shader-share/what-is-sent.txt: the whole list as plain text, for the player to read."""
    folder = Path(core.USER_DIR) / SHARE_DIR
    folder.mkdir(parents=True, exist_ok=True)
    path = folder / 'what-is-sent.txt'
    head = '\n'.join('# ' + line for line in textwrap.wrap(tr(core, 'see_head', n=export.pipelines), 96))
    path.write_text(head + '\n\n' + export.text(), encoding='utf-8', newline='\r\n')
    return path


def issue_url(core, export, name):
    title = tr(core, 'issue_title', owl=core.OWL_VERSION, n=export.pipelines)
    body = tr(core, 'issue_body', name=name, n=export.pipelines)
    return f'{ISSUE_URL}?template={ISSUE_TEMPLATE}&title={quote(title, safe="")}&body={quote(body, safe="")}'


def rl_message(core, count, rest, part):
    return tr(core, 'rl_done', n=count, part=part, more=tr(core, 'rl_more', rest=rest) if rest else '')


def p_lines_of(export, count=None):
    return [e[0] for e in (export.entries if count is None else export.entries[:count])]
