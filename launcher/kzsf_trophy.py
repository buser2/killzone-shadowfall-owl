"""The "Trophy key" setting of both launcher windows (and the key check itself).

OWL shows the real PS4 trophy names when the player supplies the trophy key of their own PS4 (the one
shadPS4 asks for). The key is saved in user/ps4/trophy/key.txt, read by the game only (gpu/shim/
gow3_trophy_names.cpp) and never leaves the PC: it is not in the bug report, the logs or any release.
OWL ships no key and no trophy text.

The check below does the game's own first step against the player's own sce_sys/trophy/trophy00.trp:
find the game's NP Communication ID (NPWRnnnnn_00) that turns the key into the per-game key that
decrypts TROPCONF.ESFM's first block. The launcher bundles no AES library, so it carries a small one
(AES-128 only; FIPS-197 vectors are in tests/test_trophy_key.py)."""
import os
from pathlib import Path
import re
import struct

TEXTS = {
    'es': {
        'trophy_key': 'Clave de trofeos',
        'trophy_key_help': 'Opcional. Con la clave de trofeos de tu propia PS4, los trofeos muestran su nombre, '
                           'descripción y tipo reales (y el platino). La clave no viene con los archivos del juego: '
                           'se saca de tu PS4 (es la misma que usa shadPS4 para los trofeos). OWL no incluye ninguna '
                           'clave ni textos de Sony: lee tu propio archivo de trofeos y la guarda solo en esta PC '
                           '(user/ps4/trophy/key.txt), sin copiarla a ningún otro lado ni al reporte de errores.',
        'trophy_key_hint': '32 dígitos hexadecimales',
        'trophy_key_save': 'Guardar',
        'trophy_key_file': 'Elegir archivo…',
        'trophy_key_remove': 'Quitar',
        'trophy_key_where': '¿De dónde la saco?',
        'trophy_key_ok': 'La clave sirve: nombres reales de los trofeos',
        'trophy_key_mismatch': 'Esta clave no corresponde al archivo de trofeos de tu juego',
        'trophy_key_bad': 'La clave debe tener 32 dígitos hexadecimales (0-9, A-F)',
        'trophy_key_unchecked': 'Clave guardada. No se pudo comprobar con el archivo de trofeos (elegí la carpeta '
                                'del juego); se comprobará al jugar.',
        'trophy_key_saved': 'Hay una clave guardada',
        'trophy_key_checking': 'Comprobando la clave (unos segundos)…',
        'trophy_key_unreadable': 'No se pudo leer ese archivo.',
        'trophy_key_unwritable': 'No se pudo guardar la clave: {error}',
    },
    'en': {
        'trophy_key': 'Trophy key',
        'trophy_key_help': "Optional. With the trophy key of your own PS4, trophies show their real name, "
                           "description and grade (and the platinum). The key is not in the game files: it comes "
                           "from your own PS4 (the same key shadPS4 asks for trophies). OWL ships no key and no "
                           "Sony text: it reads your own trophy file and keeps the key on this PC only "
                           "(user/ps4/trophy/key.txt), never copied elsewhere or into the bug report.",
        'trophy_key_hint': '32 hexadecimal digits',
        'trophy_key_save': 'Save',
        'trophy_key_file': 'Choose a file…',
        'trophy_key_remove': 'Remove',
        'trophy_key_where': 'Where do I get this?',
        'trophy_key_ok': 'Key works: real trophy names',
        'trophy_key_mismatch': "This key doesn't match your game's trophy file",
        'trophy_key_bad': 'The key must be 32 hexadecimal digits (0-9, A-F)',
        'trophy_key_unchecked': "Key saved. It could not be checked against the trophy file (choose the game "
                                "folder first); it is checked when you play.",
        'trophy_key_saved': 'A key is saved',
        'trophy_key_checking': 'Checking the key (a few seconds)…',
        'trophy_key_unreadable': 'That file could not be read.',
        'trophy_key_unwritable': 'The key could not be saved: {error}',
    },
}

# shadPS4's own documentation on getting the trophy key from a PS4 (the only place OWL points to).
KEY_HELP_URL = 'https://github.com/shadps4-emu/shadPS4/wiki/I.-Quick-start-%5BUsers%5D#5-dumping-the-trophy-key'

TRP_MAGIC = 0xDCA24D00
ENTRY_SIZE = 0x40
MAX_ENTRY = 4 << 20


# -- the key's files -----------------------------------------------------------------------------

_last_result = {}  # the classic window's last check message, kept over the section's redraw


def key_file(core):
    return core.USER_DIR / 'ps4' / 'trophy' / 'key.txt'  # the game's user root is user/ps4


def commid_file(core):
    return core.USER_DIR / 'trophy' / 'commid.txt'


def parse_key(text):
    """The 16 key bytes of 32 hex digits (spaces, line breaks and a leading 0x allowed), or None."""
    text = re.sub(r'\s+', '', str(text or ''))
    if text[:2].lower() == '0x':
        text = text[2:]
    if len(text) != 32 or not re.fullmatch(r'[0-9A-Fa-f]{32}', text):
        return None
    return bytes.fromhex(text)


def has_key(core):
    return key_file(core).is_file()


def save_key(core, key):
    """Writes user/ps4/trophy/key.txt (key: the 16 bytes); OSError."""
    path = key_file(core)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(key.hex().upper() + '\n', encoding='ascii')
    # The old ID may belong to another key; the game finds it again.
    try:
        commid_file(core).unlink()
    except OSError:
        pass


def remove_key(core):
    _last_result.clear()
    for path in (key_file(core), commid_file(core)):
        try:
            path.unlink()
        except OSError:
            pass


def read_key_file(path):
    """The key text of a file the player chose (a few hundred bytes at most); None if unreadable."""
    try:
        with open(path, 'rb') as f:
            return f.read(512).decode('ascii', 'ignore')
    except OSError:
        return None


# -- the trophy file -----------------------------------------------------------------------------

def read_entry(trp_path, name):
    """The bytes of the entry `name` of a TRP file (not decrypted), or None."""
    try:
        with open(trp_path, 'rb') as f:
            header = f.read(0x60)
            if len(header) < 0x60 or struct.unpack('>I', header[:4])[0] != TRP_MAGIC:
                return None
            count, entry_size = struct.unpack('>II', header[16:24])
            if entry_size != ENTRY_SIZE or count > 1024:
                return None
            table = f.read(count * ENTRY_SIZE)
            size = os.fstat(f.fileno()).st_size
            for i in range(len(table) // ENTRY_SIZE):
                entry = table[i * ENTRY_SIZE:(i + 1) * ENTRY_SIZE]
                if entry[:32].split(b'\0', 1)[0].upper() != name.upper().encode('ascii'):
                    continue
                offset, length = struct.unpack('>QQ', entry[32:48])
                if length == 0 or length > MAX_ENTRY or offset > size or length > size - offset:
                    return None
                f.seek(offset)
                data = f.read(length)
                return data if len(data) == length else None
    except (OSError, struct.error):
        return None
    return None


# -- AES-128 (FIPS-197), the little the check needs -----------------------------------------------

def _mul(a, b):
    result = 0
    while b:
        if b & 1:
            result ^= a
        a = ((a << 1) ^ (0x11B if a & 0x80 else 0)) & 0xFF
        b >>= 1
    return result


def _make_tables():
    sbox = [0] * 256
    p = q = 1
    while True:
        p = (p ^ (p << 1) ^ (0x11B if p & 0x80 else 0)) & 0xFF   # p *= 3
        q = (q ^ (q << 1)) & 0xFF                                 # q /= 3
        q = (q ^ (q << 2)) & 0xFF
        q = (q ^ (q << 4)) & 0xFF
        if q & 0x80:
            q ^= 0x09
        rot = lambda v, n: ((v << n) | (v >> (8 - n))) & 0xFF  # noqa: E731
        sbox[p] = q ^ rot(q, 1) ^ rot(q, 2) ^ rot(q, 3) ^ rot(q, 4) ^ 0x63
        if p == 1:
            break
    sbox[0] = 0x63
    inverse = [0] * 256
    for i, v in enumerate(sbox):
        inverse[v] = i
    ror = lambda w, n: ((w >> n) | (w << (32 - n))) & 0xFFFFFFFF  # noqa: E731
    te0 = [(_mul(s, 2) << 24) | (s << 16) | (s << 8) | _mul(s, 3) for s in sbox]
    td0 = [(_mul(s, 14) << 24) | (_mul(s, 9) << 16) | (_mul(s, 13) << 8) | _mul(s, 11) for s in map(inverse.__getitem__, range(256))]
    return (sbox, inverse, te0, [ror(w, 8) for w in te0], [ror(w, 16) for w in te0], [ror(w, 24) for w in te0],
            td0, [ror(w, 8) for w in td0], [ror(w, 16) for w in td0], [ror(w, 24) for w in td0])


SB, ISB, TE0, TE1, TE2, TE3, TD0, TD1, TD2, TD3 = _make_tables()


def expand_key(key):
    """The 44 round-key words of a 16-byte key."""
    w = list(struct.unpack('>4I', key))
    rcon = 1
    for i in range(4, 44):
        t = w[i - 1]
        if i % 4 == 0:
            t = ((SB[(t >> 16) & 255] << 24) | (SB[(t >> 8) & 255] << 16) | (SB[t & 255] << 8) | SB[t >> 24]) ^ (rcon << 24)
            rcon = ((rcon << 1) ^ (0x11B if rcon & 0x80 else 0)) & 0xFF
        w.append(w[i - 4] ^ t)
    return w


def encrypt_block(w, block):
    """One 16-byte block under the expanded key `w` (ECB; the same as CBC with a zero IV for one block)."""
    s0, s1, s2, s3 = (x ^ k for x, k in zip(struct.unpack('>4I', block), w[:4]))
    for r in range(4, 40, 4):
        t0 = TE0[s0 >> 24] ^ TE1[(s1 >> 16) & 255] ^ TE2[(s2 >> 8) & 255] ^ TE3[s3 & 255] ^ w[r]
        t1 = TE0[s1 >> 24] ^ TE1[(s2 >> 16) & 255] ^ TE2[(s3 >> 8) & 255] ^ TE3[s0 & 255] ^ w[r + 1]
        t2 = TE0[s2 >> 24] ^ TE1[(s3 >> 16) & 255] ^ TE2[(s0 >> 8) & 255] ^ TE3[s1 & 255] ^ w[r + 2]
        t3 = TE0[s3 >> 24] ^ TE1[(s0 >> 16) & 255] ^ TE2[(s1 >> 8) & 255] ^ TE3[s2 & 255] ^ w[r + 3]
        s0, s1, s2, s3 = t0, t1, t2, t3
    out = []
    for a, b, c, d, k in ((s0, s1, s2, s3, w[40]), (s1, s2, s3, s0, w[41]), (s2, s3, s0, s1, w[42]), (s3, s0, s1, s2, w[43])):
        out.append(((SB[a >> 24] << 24) | (SB[(b >> 16) & 255] << 16) | (SB[(c >> 8) & 255] << 8) | SB[d & 255]) ^ k)
    return struct.pack('>4I', *out)


def decrypt_keys(w):
    """The round keys of the equivalent inverse cipher."""
    dw = list(w[40:44])
    for r in range(9, 0, -1):
        for j in range(4):
            k = w[4 * r + j]
            dw.append(TD0[SB[k >> 24]] ^ TD1[SB[(k >> 16) & 255]] ^ TD2[SB[(k >> 8) & 255]] ^ TD3[SB[k & 255]])
    return dw + list(w[0:4])


def decrypt_block(dw, block, words=4):
    """One block under the decrypt round keys `dw` (decrypt_keys); `words` limits how many of the four
    32-bit output words are computed (the search only needs the first one or two)."""
    s0, s1, s2, s3 = (x ^ k for x, k in zip(struct.unpack('>4I', block), dw[:4]))
    for r in range(4, 40, 4):
        t0 = TD0[s0 >> 24] ^ TD1[(s3 >> 16) & 255] ^ TD2[(s2 >> 8) & 255] ^ TD3[s1 & 255] ^ dw[r]
        t1 = TD0[s1 >> 24] ^ TD1[(s0 >> 16) & 255] ^ TD2[(s3 >> 8) & 255] ^ TD3[s2 & 255] ^ dw[r + 1]
        t2 = TD0[s2 >> 24] ^ TD1[(s1 >> 16) & 255] ^ TD2[(s0 >> 8) & 255] ^ TD3[s3 & 255] ^ dw[r + 2]
        t3 = TD0[s3 >> 24] ^ TD1[(s2 >> 16) & 255] ^ TD2[(s1 >> 8) & 255] ^ TD3[s0 & 255] ^ dw[r + 3]
        s0, s1, s2, s3 = t0, t1, t2, t3
    rows = ((s0, s3, s2, s1, dw[40]), (s1, s0, s3, s2, dw[41]), (s2, s1, s0, s3, dw[42]), (s3, s2, s1, s0, dw[43]))
    out = [((ISB[a >> 24] << 24) | (ISB[(b >> 16) & 255] << 16) | (ISB[(c >> 8) & 255] << 8) | ISB[d & 255]) ^ k
           for a, b, c, d, k in rows[:words]]
    return struct.pack('>%dI' % len(out), *out)


# -- the check -----------------------------------------------------------------------------------

def comm_id(number):
    return 'NPWR%05d_00' % number


def game_key(master_words, identifier):
    """The per-game key: AES-128-CBC (IV zero) of the ID, zero padded to 16 bytes, under the player's key."""
    return encrypt_block(master_words, identifier.encode('ascii').ljust(16, b'\0'))


def looks_like_xml(first8):
    return first8[:5] == b'<?xml' or first8[:7] == b'<!--Sce'


# The IDs to try, likeliest first (PS4 games are mostly NPWR03000..NPWR29999); all of 0..99999 follow.
SEARCH_ORDER = (range(3000, 30000), range(0, 3000), range(30000, 100000))


def _matches(master, identifier, cipher_words, iv_words):
    """Does the key derived from `identifier` decrypt the first block to "<?xml" / "<!--Sce"? The whole
    derive-expand-decrypt chain in one function (locals only): it runs up to 100000 times."""
    s0, s1, s2, s3 = struct.unpack('>4I', identifier.encode('ascii').ljust(16, b'\0'))
    s0 ^= master[0]; s1 ^= master[1]; s2 ^= master[2]; s3 ^= master[3]
    te0, te1, te2, te3, sb = TE0, TE1, TE2, TE3, SB
    for r in range(4, 40, 4):
        t0 = te0[s0 >> 24] ^ te1[(s1 >> 16) & 255] ^ te2[(s2 >> 8) & 255] ^ te3[s3 & 255] ^ master[r]
        t1 = te0[s1 >> 24] ^ te1[(s2 >> 16) & 255] ^ te2[(s3 >> 8) & 255] ^ te3[s0 & 255] ^ master[r + 1]
        t2 = te0[s2 >> 24] ^ te1[(s3 >> 16) & 255] ^ te2[(s0 >> 8) & 255] ^ te3[s1 & 255] ^ master[r + 2]
        t3 = te0[s3 >> 24] ^ te1[(s0 >> 16) & 255] ^ te2[(s1 >> 8) & 255] ^ te3[s2 & 255] ^ master[r + 3]
        s0, s1, s2, s3 = t0, t1, t2, t3
    w = [((sb[s0 >> 24] << 24) | (sb[(s1 >> 16) & 255] << 16) | (sb[(s2 >> 8) & 255] << 8) | sb[s3 & 255]) ^ master[40],
         ((sb[s1 >> 24] << 24) | (sb[(s2 >> 16) & 255] << 16) | (sb[(s3 >> 8) & 255] << 8) | sb[s0 & 255]) ^ master[41],
         ((sb[s2 >> 24] << 24) | (sb[(s3 >> 16) & 255] << 16) | (sb[(s0 >> 8) & 255] << 8) | sb[s1 & 255]) ^ master[42],
         ((sb[s3 >> 24] << 24) | (sb[(s0 >> 16) & 255] << 16) | (sb[(s1 >> 8) & 255] << 8) | sb[s2 & 255]) ^ master[43]]
    # w[0:4] is the per-game key; the rest of its schedule.
    rcon = 1
    for i in range(4, 44, 4):
        t = w[i - 1]
        t = ((sb[(t >> 16) & 255] << 24) | (sb[(t >> 8) & 255] << 16) | (sb[t & 255] << 8) | sb[t >> 24]) ^ (rcon << 24)
        rcon = ((rcon << 1) ^ (0x11B if rcon & 0x80 else 0)) & 0xFF
        a = w[i - 4] ^ t
        b = w[i - 3] ^ a
        c = w[i - 2] ^ b
        w += (a, b, c, w[i - 1] ^ c)
    td0, td1, td2, td3, isb = TD0, TD1, TD2, TD3, ISB
    s0 = cipher_words[0] ^ w[40]; s1 = cipher_words[1] ^ w[41]; s2 = cipher_words[2] ^ w[42]; s3 = cipher_words[3] ^ w[43]
    for r in range(36, 0, -4):  # the equivalent inverse cipher's key: InvMixColumns of the round key
        k0, k1, k2, k3 = w[r], w[r + 1], w[r + 2], w[r + 3]
        t0 = (td0[sb[k0 >> 24]] ^ td1[sb[(k0 >> 16) & 255]] ^ td2[sb[(k0 >> 8) & 255]] ^ td3[sb[k0 & 255]])
        t1 = (td0[sb[k1 >> 24]] ^ td1[sb[(k1 >> 16) & 255]] ^ td2[sb[(k1 >> 8) & 255]] ^ td3[sb[k1 & 255]])
        t2 = (td0[sb[k2 >> 24]] ^ td1[sb[(k2 >> 16) & 255]] ^ td2[sb[(k2 >> 8) & 255]] ^ td3[sb[k2 & 255]])
        t3 = (td0[sb[k3 >> 24]] ^ td1[sb[(k3 >> 16) & 255]] ^ td2[sb[(k3 >> 8) & 255]] ^ td3[sb[k3 & 255]])
        u0 = td0[s0 >> 24] ^ td1[(s3 >> 16) & 255] ^ td2[(s2 >> 8) & 255] ^ td3[s1 & 255] ^ t0
        u1 = td0[s1 >> 24] ^ td1[(s0 >> 16) & 255] ^ td2[(s3 >> 8) & 255] ^ td3[s2 & 255] ^ t1
        u2 = td0[s2 >> 24] ^ td1[(s1 >> 16) & 255] ^ td2[(s0 >> 8) & 255] ^ td3[s3 & 255] ^ t2
        u3 = td0[s3 >> 24] ^ td1[(s2 >> 16) & 255] ^ td2[(s1 >> 8) & 255] ^ td3[s0 & 255] ^ t3
        s0, s1, s2, s3 = u0, u1, u2, u3
    p0 = (((isb[s0 >> 24] << 24) | (isb[(s3 >> 16) & 255] << 16) | (isb[(s2 >> 8) & 255] << 8) | isb[s1 & 255]) ^ w[0]) ^ iv_words[0]
    if p0 != 0x3C3F786D and p0 != 0x3C212D2D:  # "<?xm", "<!--"
        return False
    p1 = (((isb[s1 >> 24] << 24) | (isb[(s0 >> 16) & 255] << 16) | (isb[(s3 >> 8) & 255] << 8) | isb[s2 & 255]) ^ w[1]) ^ iv_words[1]
    return (p0 == 0x3C3F786D and (p1 >> 24) == 0x6C) or (p0 == 0x3C212D2D and (p1 >> 8) == 0x536365)  # "l", "Sce"


def find_comm_id(key, conf, first=None, numbers=None, progress=None):
    """The NP Communication ID for which `key` decrypts TROPCONF.ESFM's first block to trophy XML, or
    None (the key is not the one for this file). `conf` is the encrypted entry (IV + data); `first`
    an ID to try before the search (the game's cached one); `numbers` the IDs to try (default:
    SEARCH_ORDER). progress(done): called now and then."""
    if len(conf) < 32:
        return None
    iv_words, cipher_words = struct.unpack('>4I', conf[:16]), struct.unpack('>4I', conf[16:32])
    master = expand_key(key)
    if first and re.fullmatch(r'NPWR\d{5}_00', first) and _matches(master, first, cipher_words, iv_words):
        return first
    done = 0
    for span in (SEARCH_ORDER if numbers is None else (numbers,)):
        for number in span:
            if progress and done % 5000 == 0:
                progress(done)
            done += 1
            identifier = comm_id(number)
            if identifier != first and _matches(master, identifier, cipher_words, iv_words):
                return identifier
    return None


def check_key(core, key_text, trp_path, numbers=None, progress=None):
    """What a key text is worth against the player's trophy00.trp: 'bad' (not 32 hex digits),
    'unchecked' (no trophy file to try it on), 'mismatch' or 'ok'."""
    key = parse_key(key_text)
    if key is None:
        return 'bad'
    conf = read_entry(trp_path, 'TROPCONF.ESFM') if trp_path else None
    if conf is None:
        return 'unchecked'
    cached = None
    try:
        cached = commid_file(core).read_text(encoding='ascii').strip()
    except (OSError, UnicodeError, AttributeError):
        pass
    return 'ok' if find_comm_id(key, conf, cached, numbers, progress) else 'mismatch'


def apply_key(core, settings, key_text, progress=None):
    """Checks a key against the player's own trophy file and, unless it is wrong, saves it.
    Returns {'state': 'ok'|'mismatch'|'bad'|'unchecked'|'unwritable', 'message': text, 'saved': bool}."""
    game = settings.get('game_dir')
    trp = Path(game) / 'sce_sys' / 'trophy' / 'trophy00.trp' if game else None
    state = check_key(core, key_text, trp, progress=progress)
    if state in ('bad', 'mismatch'):
        return {'state': state, 'message': core.tr('trophy_key_' + ('bad' if state == 'bad' else 'mismatch')), 'saved': False}
    try:
        save_key(core, parse_key(key_text))
    except OSError as error:
        return {'state': 'unwritable', 'message': core.tr('trophy_key_unwritable', error=error), 'saved': False}
    return {'state': state, 'message': core.tr('trophy_key_ok' if state == 'ok' else 'trophy_key_unchecked'),
            'saved': True}


def view(core):
    """What both windows show."""
    return {'saved': has_key(core), 'help_url': KEY_HELP_URL}


def tk_section(window, core, parent):
    """Draws the setting into parent (the classic window's game tab); redraws on every change."""
    import threading
    for child in parent.winfo_children():
        child.destroy()
    tk, px, settings = window.tk, window.px, window.settings
    status = {'text': core.tr('trophy_key_saved') if has_key(core) else '', 'color': core.OK}
    if has_key(core) and _last_result.get('text'):
        status.update(_last_result)
    box = {}

    def show(text, color):
        status['text'], status['color'] = text, color
        note.config(text=text, fg=color)

    def poll():
        # The check runs on its own thread (a few seconds); Tk is only touched from this one.
        if 'result' not in box:
            window.root.after(150, poll)
            return
        result = box.pop('result')
        show(result['message'], core.OK if result['state'] == 'ok' else core.WARN)
        if result['saved']:
            _last_result.update(status)
            tk_section(window, core, parent)  # now with the Remove button

    def submit(text):
        if 'running' in box:
            return
        show(core.tr('trophy_key_checking'), core.MUTED)
        box['running'] = True

        def work():
            try:
                box['result'] = apply_key(core, settings, text)
            finally:
                box.pop('running', None)

        threading.Thread(target=work, daemon=True).start()
        poll()

    def choose():
        path = window.filedialog.askopenfilename(title=core.tr('trophy_key'), parent=window.root)
        if not path:
            return
        text = read_key_file(path)
        if text is None:
            show(core.tr('trophy_key_unreadable'), core.WARN)
        else:
            submit(text)

    def remove():
        remove_key(core)
        tk_section(window, core, parent)  # the frame is drawn again without the Remove button

    window.heading(parent, core.tr('trophy_key'), pady=(16, 6))
    row = tk.Frame(parent, bg=core.PANEL)
    row.pack(fill='x', pady=(0, px(4)))
    entry = tk.Entry(row, bg=core.FIELD, fg=core.TEXT, insertbackground=core.TEXT, relief='flat', show='•',
                     font=window.font(10))
    entry.pack(side='left', fill='x', expand=True, ipady=px(5))
    window.button(row, core.tr('trophy_key_save'), lambda: submit(entry.get())).pack(side='left', padx=(px(8), 0))
    window.button(row, core.tr('trophy_key_file'), choose).pack(side='left', padx=(px(8), 0))
    if has_key(core):
        window.button(row, core.tr('trophy_key_remove'), remove).pack(side='left', padx=(px(8), 0))
    note = window.note(parent, status['text'] or core.tr('trophy_key_hint'), color=status['color'])
    window.note(parent, core.tr('trophy_key_help'))
    window.button(parent, core.tr('trophy_key_where'), lambda: __import__('webbrowser').open(KEY_HELP_URL)).pack(anchor='w')
