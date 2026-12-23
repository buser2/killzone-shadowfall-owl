"""The launcher's Trophies page: the player's own trophies, read from their own sce_sys/trophy/trophy00.trp.

What it shows, and how (the game does the same in gpu/shim/gow3_trophy.cpp and gow3_trophy_names.cpp):
  * the saved unlocks, user/ps4/trophy/1/unlocked.txt ("id unix_time" lines, written by the game);
  * without a key, one grid of the file's icons ("#N");
  * with the player's own trophy key (kzsf_trophy.py), TROPCONF.ESFM and the language file are decrypted
    in memory: names, descriptions, grades (Platinum / Gold / Silver / Bronze), hidden ones and the DLC
    group's trophies.

OWL ships no Sony data. Names, descriptions and icons live in memory only, for this launcher run: nothing
here writes them to disk, to a log or to the bug report, and the key itself is never kept (only read, used
for the per-game key, and dropped). The one file written is the public Communication ID (commid.txt),
which the game caches in the same place."""
import base64
import os
from pathlib import Path
import re
import struct
import threading
import time

import kzsf_trophy as ktrophy

TEXTS = {
    'es': {
        'nav_trophies': 'Trofeos',
        'tr_key_format': '32 caracteres: dígitos 0–9 y letras A–F.',
        'tr_key_help': 'La clave no viene con los archivos del juego: se saca de tu propia PS4 (es la misma que usa '
                       'shadPS4 para los trofeos). Con ella, los trofeos muestran su nombre, descripción y tipo reales '
                       '(y el platino). OWL no incluye ninguna clave ni textos de Sony: lee tu propio archivo de '
                       'trofeos, lo descifra en memoria y guarda la clave solo en esta PC (user/ps4/trophy/key.txt), '
                       'sin copiarla a ningún otro lado ni al reporte de errores.',
        'tr_key_working': 'Clave guardada y funcionando',
        'tr_key_none': 'Sin clave: los trofeos se muestran como #N',
        'tr_key_unchecked_now': 'Hay una clave guardada, pero no se puede comprobar sin el archivo de trofeos '
                                '(elegí la carpeta del juego en Inicio).',
        'tr_key_saved_bad': 'La clave guardada no tiene 32 dígitos hexadecimales (0-9, A-F)',
        'tr_texts_unreadable': 'La clave sirve, pero no se pudieron leer los textos de los trofeos.',
        'tr_loading': 'Leyendo tus trofeos… (la primera vez con una clave nueva puede tardar unos segundos)',
        'tr_no_game': 'Elegí la carpeta del juego en Inicio: los trofeos se leen de tu propia copia del juego.',
        'tr_no_file': 'Esta copia del juego no trae archivo de trofeos (sce_sys/trophy/trophy00.trp): no hay nada '
                      'que mostrar.',
        'tr_unreadable': 'No se pudo leer el archivo de trofeos del juego.',
        'tr_list': 'Tus trofeos',
        'tr_total': '{earned} de {total} conseguidos',
        'tr_earned_of': '{earned} de {total} conseguidos',
        'tr_platinum_needs': 'El platino pide los {main} trofeos del juego principal; los {dlc} del contenido '
                             'descargable (DLC) no cuentan.',
        'tr_platinum_all': 'El platino pide los {main} trofeos del juego.',
        'tr_grade_P': 'Platino', 'tr_grade_G': 'Oro', 'tr_grade_S': 'Plata', 'tr_grade_B': 'Bronce',
        'tr_dlc': 'DLC',
        'tr_hidden': 'Trofeo oculto',
        'tr_earned_on': 'Conseguido el {date}',
        'tr_no_key_note': 'Agregá tu clave de trofeos arriba para ver los nombres, las descripciones y el tipo de '
                          'cada trofeo.',
    },
    'en': {
        'nav_trophies': 'Trophies',
        'tr_key_format': '32 characters, digits 0–9 and letters A–F.',
        'tr_key_help': "The key is not in the game files: it is dumped from your own PS4 (the same key shadPS4 "
                       "uses for trophies). With it, trophies show their real name, description and grade (and "
                       "the platinum). OWL ships no key and no Sony text: it reads your own trophy file, decrypts "
                       "it in memory and keeps the key on this PC only (user/ps4/trophy/key.txt), never copied "
                       "elsewhere or into the bug report.",
        'tr_key_working': 'Key saved and working',
        'tr_key_none': 'No key: trophies show as #N',
        'tr_key_unchecked_now': "A key is saved, but it can't be checked without the trophy file (choose the game "
                                "folder on Home).",
        'tr_key_saved_bad': 'The saved key is not 32 hexadecimal digits (0-9, A-F)',
        'tr_texts_unreadable': 'The key works, but the trophy texts could not be read.',
        'tr_loading': 'Reading your trophies… (the first time with a new key can take a few seconds)',
        'tr_no_game': "Choose the game folder on Home: trophies are read from your own copy of the game.",
        'tr_no_file': "This copy of the game has no trophy file (sce_sys/trophy/trophy00.trp), so there is "
                      "nothing to show.",
        'tr_unreadable': "The game's trophy file could not be read.",
        'tr_list': 'Your trophies',
        'tr_total': '{earned} of {total} earned',
        'tr_earned_of': '{earned} of {total} earned',
        'tr_platinum_needs': "The platinum needs the {main} main-game trophies; the {dlc} DLC ones don't count.",
        'tr_platinum_all': 'The platinum needs all {main} trophies of the game.',
        'tr_grade_P': 'Platinum', 'tr_grade_G': 'Gold', 'tr_grade_S': 'Silver', 'tr_grade_B': 'Bronze',
        'tr_dlc': 'DLC',
        'tr_hidden': 'Hidden trophy',
        'tr_earned_on': 'Earned {date}',
        'tr_no_key_note': 'Add your trophy key above to see the name, description and grade of each trophy.',
    },
}

GRADES = 'PGSB'  # Platinum, Gold, Silver, Bronze: the order of the sections

SLOTS = 128  # the game tracks trophy ids 0..127 (gow3_trophy.h kSlots)
MAX_ICON = 8 << 20
PNG_SIGNATURE = b'\x89PNG\r\n\x1a\n'

# The PS4 system language ids of TROP_nn.ESFM, for the launcher's languages; and the sibling a file may hold
# instead of the one it lacks (English / UK English ...), as gow3_trophy_names.cpp does.
LAUNCHER_LANGUAGES = {'en': 1, 'es': 3}
SIBLING_LANGUAGE = {1: 18, 18: 1, 3: 20, 20: 3, 2: 22, 22: 2, 7: 17, 17: 7, 10: 11, 11: 10}


def texts(core):
    """The page's own words."""
    table = {**TEXTS['en'], **TEXTS.get(core.LANG, {})}
    return table


def tr(core, key, **values):
    text = TEXTS.get(core.LANG, TEXTS['en']).get(key) or TEXTS['en'][key]
    return text.format(**values) if values else text


def language_entries(lang):
    """The file names to try for the launcher's language, in the game's order: its own, its sibling, then the
    default (TROP.ESFM)."""
    ident = LAUNCHER_LANGUAGES.get(lang, 1)
    names = ['TROP_%02d.ESFM' % ident]
    if ident in SIBLING_LANGUAGE:
        names.append('TROP_%02d.ESFM' % SIBLING_LANGUAGE[ident])
    names.append('TROP.ESFM')
    return names


# -- the player's files ----------------------------------------------------------------------------

def trophy_dir(core):
    return core.USER_DIR / 'ps4' / 'trophy'


def progress_dir(core):
    """Where the game writes the unlocks: the save folder's trophy/ (kzsf_paths), user/ps4/trophy by default."""
    return core.save_root() / 'trophy' if hasattr(core, 'save_root') else trophy_dir(core)


def find_trophy_file(core, settings):
    """The player's own trophy00.trp: the update's when the launcher knows an update folder with one, else the
    game's (the game reads the update's first). None when there is none."""
    folders = []
    update = settings.get('update_dir')
    if update:
        root = getattr(core, 'update_folder_root', None)
        folders.append(root(update) if root else Path(update))
    if settings.get('game_dir'):
        folders.append(Path(settings['game_dir']))
    for folder in folders:
        path = Path(folder) / 'sce_sys' / 'trophy' / 'trophy00.trp'
        if path.is_file():
            return path
    return None


def read_unlocks(core):
    """{id: unix time} from the game's unlocked.txt (later lines win, like the game's reader); {} when none."""
    unlocked = {}
    try:
        text = (progress_dir(core) / '1' / 'unlocked.txt').read_text(encoding='ascii', errors='ignore')
    except OSError:
        return unlocked
    for line in text.splitlines():
        parts = line.split()
        if len(parts) < 2:
            continue
        try:
            ident, when = int(parts[0]), int(parts[1])
        except ValueError:
            continue
        if 0 <= ident < SLOTS and when > 0:
            unlocked[ident] = when
    return unlocked


def format_date(when):
    try:
        return time.strftime('%Y-%m-%d', time.localtime(when))
    except (OverflowError, OSError, ValueError):
        return ''


# -- the TRP file ----------------------------------------------------------------------------------

def read_table(path):
    """{NAME: (offset, length)} of a TRP file's entries (names upper case), or None if it is no TRP."""
    try:
        with open(path, 'rb') as f:
            header = f.read(0x60)
            if len(header) < 0x60 or struct.unpack('>I', header[:4])[0] != ktrophy.TRP_MAGIC:
                return None
            count, entry_size = struct.unpack('>II', header[16:24])
            if entry_size != ktrophy.ENTRY_SIZE or count > 1024:
                return None
            table = f.read(count * ktrophy.ENTRY_SIZE)
            size = os.fstat(f.fileno()).st_size
    except (OSError, struct.error):
        return None
    entries = {}
    for i in range(len(table) // ktrophy.ENTRY_SIZE):
        entry = table[i * ktrophy.ENTRY_SIZE:(i + 1) * ktrophy.ENTRY_SIZE]
        name = entry[:32].split(b'\0', 1)[0].decode('ascii', 'ignore').upper()
        offset, length = struct.unpack('>QQ', entry[32:48])
        if name and length and offset <= size and length <= size - offset:
            entries.setdefault(name, (offset, length))
    return entries


def read_range(path, offset, length):
    try:
        with open(path, 'rb') as f:
            f.seek(offset)
            data = f.read(length)
    except OSError:
        return None
    return data if len(data) == length else None


def icon_ids(table):
    """The trophy numbers that have a TROPnnn.PNG."""
    found = []
    for name, (offset, length) in table.items():
        m = re.fullmatch(r'TROP(\d{3})\.PNG', name)
        if m and length <= MAX_ICON and int(m.group(1)) < SLOTS:
            found.append(int(m.group(1)))
    return sorted(found)


# -- ESFM text -------------------------------------------------------------------------------------

def decrypt_esfm(game_key, data):
    """The text of an encrypted .ESFM entry (IV + AES-128-CBC) under the per-game key, or None."""
    if len(data) < 32 or len(data) > ktrophy.MAX_ENTRY:
        return None
    dw = ktrophy.decrypt_keys(ktrophy.expand_key(game_key))
    previous = data[:16]
    out = []
    for i in range(16, 16 + (len(data) - 16) // 16 * 16, 16):
        block = data[i:i + 16]
        plain = ktrophy.decrypt_block(dw, block)
        out.append((int.from_bytes(plain, 'big') ^ int.from_bytes(previous, 'big')).to_bytes(16, 'big'))
        previous = block
    text = b''.join(out).rstrip(b'\0').decode('utf-8', 'replace')
    return text.lstrip('﻿')


_XML_TEXT = re.compile(r'<!\[CDATA\[(.*?)(?:\]\]>|\Z)|&(#[xX][0-9a-fA-F]+|#[0-9]+|amp|lt|gt|quot|apos);|\r\n?', re.S)
_ENTITIES = {'amp': '&', 'lt': '<', 'gt': '>', 'quot': '"', 'apos': "'"}


def xml_text(raw):
    """Some text as the XML says it: the five predefined entities, numeric ones, CDATA, CRLF -> LF."""
    def replace(m):
        if m.group(0).startswith('<!'):
            return m.group(1)
        if m.group(2) is None:
            return '\n'
        entity = m.group(2)
        if entity in _ENTITIES:
            return _ENTITIES[entity]
        number = int(entity[2:], 16) if entity[1] in 'xX' else int(entity[1:])
        return chr(number) if 0 < number <= 0x10FFFF and not 0xD800 <= number <= 0xDFFF else m.group(0)
    return _XML_TEXT.sub(replace, raw)


def attribute(tag, name):
    m = re.search(r'\s' + name + r'\s*=\s*(?:"([^"]*)"|\'([^\']*)\')', tag)
    return None if m is None else (m.group(1) if m.group(1) is not None else m.group(2))


def each_trophy(xml):
    """(tag text, body) of every <trophy ...>body</trophy> (or self-closing <trophy .../>)."""
    at = 0
    while True:
        m = re.compile(r'<trophy(?=[\s/>])').search(xml, at)
        if m is None:
            return
        end = xml.find('>', m.end())
        if end < 0:
            return
        tag = xml[m.start():end]
        if tag.endswith('/'):
            yield tag, ''
            at = end + 1
            continue
        close = xml.find('</trophy>', end)
        if close < 0:
            return
        yield tag, xml[end + 1:close]
        at = close + 9


def element(body, name):
    m = re.search('<%s>(.*?)</%s>' % (name, name), body, re.S)
    return None if m is None else xml_text(m.group(1))


def to_int(text):
    try:
        return int(text)
    except (TypeError, ValueError):
        return None


def parse_conf(xml):
    """The trophies of TROPCONF.ESFM: [{id, grade, hidden, pid, gid}] by id (a repeated id: the first wins)."""
    found = {}
    for tag, _ in each_trophy(xml):
        ident = to_int(attribute(tag, 'id'))
        if ident is None or not 0 <= ident < SLOTS or ident in found:
            continue
        grade = attribute(tag, 'ttype')
        pid = to_int(attribute(tag, 'pid'))
        found[ident] = {'id': ident, 'grade': grade if grade in ('B', 'S', 'G', 'P') else 'B',
                        'hidden': (attribute(tag, 'hidden') or '') in ('yes', '1', 'true'),
                        'pid': -1 if pid is None else pid, 'gid': attribute(tag, 'gid'),
                        'name': '', 'detail': ''}
    return [found[i] for i in sorted(found)]


def parse_texts(xml, trophies):
    """Fills name and detail of `trophies` from a TROP_nn.ESFM text; how many names it filled."""
    by_id = {t['id']: t for t in trophies}
    filled = 0
    for tag, body in each_trophy(xml):
        trophy = by_id.get(to_int(attribute(tag, 'id')))
        if trophy is None:
            continue
        name, detail = element(body, 'name'), element(body, 'detail')
        if name is not None:
            trophy['name'] = name
            filled += 1
        if detail is not None:
            trophy['detail'] = detail
    return filled


def mark_dlc(trophies):
    """Sets 'dlc' on every trophy and returns the platinum's id (or -1). A trophy of another group than the
    base set (the platinum's own: its trophies point to it with pid) is an add-on's, like on a PS4: it does not
    count for the platinum."""
    platinum = next((t['id'] for t in trophies if t['grade'] == 'P'), -1)
    linked = any(t['grade'] != 'P' and t['pid'] == platinum for t in trophies) and platinum >= 0
    for t in trophies:
        if t['grade'] == 'P':
            t['dlc'] = False
        elif linked:
            t['dlc'] = t['pid'] != platinum
        else:
            t['dlc'] = (t['gid'] or '000') not in ('000', '0')
    return platinum


# -- the page's data -------------------------------------------------------------------------------

def file_stamp(path):
    try:
        info = Path(path).stat()
    except OSError:
        return None
    return (info.st_size, info.st_mtime_ns)


class Parsed:
    """What one trophy file gives with the player's key (or without): kept in memory for the launcher's run."""

    def __init__(self, path, table, key_state):
        self.path = path
        self.table = table
        self.icon_ids = icon_ids(table)
        self.key_state = key_state  # none | working | unchecked | mismatch | bad | texts
        self.trophies = []          # with a working key
        self.platinum = -1


def load_parsed(core, trp, lang):
    """Reads the file once: the table, and with the player's key the decrypted names. The key is only read here,
    used for the per-game key and dropped; nothing is written but the public Communication ID."""
    table = read_table(trp)
    if table is None:
        return None
    key_file = ktrophy.key_file(core)
    if not key_file.is_file():
        return Parsed(trp, table, 'none')
    key = ktrophy.parse_key(ktrophy.read_key_file(key_file))
    if key is None:
        return Parsed(trp, table, 'bad')
    conf = table.get('TROPCONF.ESFM')
    data = read_range(trp, *conf) if conf else None
    if data is None or len(data) > ktrophy.MAX_ENTRY:
        return Parsed(trp, table, 'unchecked')
    commid = ktrophy.commid_file(core)
    try:
        cached = commid.read_text(encoding='ascii').strip()
    except (OSError, UnicodeError):
        cached = None
    found = ktrophy.find_comm_id(key, data, cached)
    if not found:
        return Parsed(trp, table, 'mismatch')
    if found != cached:  # the ID is public game data, not the key; the game caches it the same way
        try:
            commid.parent.mkdir(parents=True, exist_ok=True)
            commid.write_bytes(found.encode('ascii'))
        except OSError:
            pass
    game_key = ktrophy.game_key(ktrophy.expand_key(key), found)
    del key
    result = Parsed(trp, table, 'texts')
    xml = decrypt_esfm(game_key, data)
    trophies = parse_conf(xml) if xml and ktrophy.looks_like_xml(xml.encode('utf-8', 'replace')[:8]) else []
    if trophies:
        filled = 0
        for name in language_entries(lang):
            entry = table.get(name)
            text = read_range(trp, *entry) if entry else None
            text = decrypt_esfm(game_key, text) if text else None
            if text:
                filled = parse_texts(text, trophies)
                if filled:
                    break
        if filled:
            result.trophies = trophies
            result.platinum = mark_dlc(trophies)
            result.key_state = 'working'
    return result


def build_view(core, parsed, unlocked):
    """The view of the page for the saved unlocks (cheap: runs on every refresh)."""
    lang = core.LANG
    view = {'state': 'ready', 'key': parsed.key_state, 'earned': 0, 'total': 0, 'sections': [], 'grid': [],
            'hidden_locked': []}
    if parsed.key_state != 'working':
        for ident in parsed.icon_ids:
            when = unlocked.get(ident, 0)
            view['grid'].append({'id': ident, 'earned': bool(when), 'date': format_date(when) if when else ''})
        view['total'] = len(parsed.icon_ids)
        view['earned'] = sum(1 for item in view['grid'] if item['earned'])
        view['mode'] = 'grid'
        return view
    view['mode'] = 'names'
    sections = {grade: [] for grade in GRADES}
    for t in parsed.trophies:
        when = unlocked.get(t['id'], 0)
        hidden = t['hidden'] and not when
        sections[t['grade']].append({
            'id': t['id'], 'name': tr(core, 'tr_hidden') if hidden else (t['name'] or '#%d' % t['id']),
            'detail': '' if hidden else t['detail'], 'hidden': hidden, 'earned': bool(when),
            'date': format_date(when) if when else '', 'dlc': t['dlc'],
            'icon': not hidden and ('TROP%03d.PNG' % t['id']) in parsed.table})
        if hidden:
            view['hidden_locked'].append(t['id'])
    for grade in GRADES:
        items = sections[grade]
        if items:
            view['sections'].append({'grade': grade, 'title': tr(core, 'tr_grade_' + grade), 'total': len(items),
                                     'earned': sum(1 for i in items if i['earned']), 'trophies': items})
    everything = [i for s in view['sections'] for i in s['trophies']]
    view['total'] = len(everything)
    view['earned'] = sum(1 for i in everything if i['earned'])
    main = [t for t in parsed.trophies if t['grade'] != 'P' and not t['dlc']]
    dlc = [t for t in parsed.trophies if t['dlc']]
    if parsed.platinum >= 0 and main:
        view['platinum_note'] = (tr(core, 'tr_platinum_needs', main=len(main), dlc=len(dlc)) if dlc
                                 else tr(core, 'tr_platinum_all', main=len(main)))
    return view


class TrophyPage:
    """One per launcher window: the parsed trophy file, kept in memory. load() is slow the first time (it may
    search the key's Communication ID and decrypt the texts) and cheap after: call it from a thread."""

    def __init__(self):
        self._lock = threading.Lock()
        self._signature = None
        self._parsed = None
        self._icons = {}           # id -> data URL, made when the page asks
        self._hidden_locked = set()
        self._serial = 0

    def begin(self):
        """A number for one load(): a newer load makes the older one's answer stale."""
        self._serial += 1
        return self._serial

    def current(self, serial):
        return serial == self._serial

    def forget(self):
        """The key or the folders changed."""
        with self._lock:
            self._signature = None
            self._parsed = None
            self._icons.clear()

    def load(self, core, settings):
        """The page's view (a dict for the page) as it is now; the unlocks are read again every time."""
        with self._lock:
            game = settings.get('game_dir')
            trp = find_trophy_file(core, settings) if game else None
            if not game:
                return {'state': 'no_game', 'key': self._key_state(core, None), 'message': tr(core, 'tr_no_game')}
            if trp is None:
                return {'state': 'no_file', 'key': self._key_state(core, None), 'message': tr(core, 'tr_no_file')}
            key_file = ktrophy.key_file(core)
            signature = (str(trp), file_stamp(trp), file_stamp(key_file) if key_file.is_file() else None, core.LANG)
            if signature != self._signature:
                self._parsed = load_parsed(core, trp, core.LANG)
                self._signature = signature
                self._icons.clear()
            if self._parsed is None:
                return {'state': 'unreadable', 'key': self._key_state(core, None), 'message': tr(core, 'tr_unreadable')}
            view = build_view(core, self._parsed, read_unlocks(core))
            self._hidden_locked = set(view.pop('hidden_locked'))
            view['token'] = '%x-%x' % (hash(signature) & 0xFFFFFFFF, self._parsed.table.get('ICON0.PNG', (0, 0))[1])
            return view

    @staticmethod
    def _key_state(core, parsed):
        if parsed is not None:
            return parsed.key_state
        return 'unchecked' if ktrophy.has_key(core) else 'none'

    def icons(self, ids):
        """{id: data URL} of the icons asked for (a list of trophy numbers): from the file already read, never a
        hidden trophy that is not earned yet. Kept in memory only."""
        out = {}
        with self._lock:
            parsed = self._parsed
            if parsed is None:
                return out
            for ident in ids if isinstance(ids, (list, tuple)) else []:
                if not isinstance(ident, int) or isinstance(ident, bool) or not 0 <= ident < SLOTS:
                    continue
                if ident in self._hidden_locked:
                    continue
                if ident not in self._icons:
                    entry = parsed.table.get('TROP%03d.PNG' % ident)
                    data = read_range(parsed.path, *entry) if entry and entry[1] <= MAX_ICON else None
                    if data is None or not data.startswith(PNG_SIGNATURE):
                        continue
                    self._icons[ident] = 'data:image/png;base64,' + base64.b64encode(data).decode('ascii')
                out[ident] = self._icons[ident]
        return out
