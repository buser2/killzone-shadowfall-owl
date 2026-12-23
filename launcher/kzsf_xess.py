# SPDX-License-Identifier: GPL-2.0-or-later
"""Intel XeSS in the launcher: is Intel's libxess.dll where the game will look for it, and if not, why.

The game loads libxess.dll at run time from the folder in GOW3_XESS_DIR (gpu vk_xess.cpp,
xess_loader.cpp). The DLL is Intel's, under Intel's own licence: OWL (GPL-2.0) never puts it in git or
in the release zip. The player places it in the XeSS folder (by default 'xess' next to the port; the
launcher setting 'xess_dir' or GOW3_XESS_DIR in the environment name another one).

This module never loads Intel's code: it reads the file's PE header and export table only, so the
launcher can grey out "Intel XeSS" in the upscaler list with a plain reason. owl-tools/research/
XESS-DESIGN.md has the whole design, the licence notes and the pending download decision.
"""
from pathlib import Path
import os
import struct

DLL_NAME = 'libxess.dll'
# Entry points the game resolves (xess_loader.cpp); a DirectX-only XeSS 1.x lacks the xessVK* ones.
REQUIRED_EXPORTS = (
    'xessGetVersion', 'xessDestroyContext', 'xessGetOptimalInputResolution', 'xessSetJitterScale',
    'xessSetVelocityScale', 'xessSetLoggingCallback', 'xessIsOptimalDriver',
    'xessVKGetRequiredInstanceExtensions', 'xessVKGetRequiredDeviceExtensions',
    'xessVKGetRequiredDeviceFeatures', 'xessVKCreateContext', 'xessVKInit', 'xessVKExecute',
)
MIN_VERSION = (1, 3)  # the first XeSS with Vulkan

# Reason keys (TEXTS) for status(): 'ready' or why XeSS cannot be chosen.
READY = 'ready'
TEXTS = {
    'en': {
        'label': 'Intel XeSS (any recent card)',
        'ready': 'XeSS {version} found in {folder}',
        'ready_nover': 'XeSS found in {folder}',
        'no_folder': 'XeSS is not installed: put Intel\'s libxess.dll in {folder} (OWL cannot include it)',
        'no_dll': 'XeSS is not installed: put Intel\'s libxess.dll in {folder} (OWL cannot include it)',
        'unreadable': 'libxess.dll in {folder} could not be read',
        'not_x64': 'libxess.dll in {folder} is not a 64-bit Windows DLL',
        'no_vulkan': 'libxess.dll in {folder} is too old or DirectX-only: XeSS 1.3 or newer is needed',
        'old': 'libxess.dll in {folder} is version {version}: XeSS 1.3 or newer is needed',
        'short_missing': 'not installed',
        'short_bad': 'wrong file',
        'help': 'Intel XeSS: like FSR 3.1, on most cards from the last years (Intel Arc, GeForce GTX 10 '
                'and newer, Radeon RX 5000 and newer). The DLL is Intel\'s and is not part of OWL.',
    },
    'es': {
        'label': 'Intel XeSS (cualquier placa reciente)',
        'ready': 'XeSS {version} encontrado en {folder}',
        'ready_nover': 'XeSS encontrado en {folder}',
        'no_folder': 'XeSS no está instalado: poné el libxess.dll de Intel en {folder} (OWL no puede incluirlo)',
        'no_dll': 'XeSS no está instalado: poné el libxess.dll de Intel en {folder} (OWL no puede incluirlo)',
        'unreadable': 'No se pudo leer libxess.dll en {folder}',
        'not_x64': 'libxess.dll en {folder} no es una DLL de Windows de 64 bits',
        'no_vulkan': 'libxess.dll en {folder} es viejo o solo DirectX: hace falta XeSS 1.3 o más nuevo',
        'old': 'libxess.dll en {folder} es la versión {version}: hace falta XeSS 1.3 o más nuevo',
        'short_missing': 'no instalado',
        'short_bad': 'archivo incorrecto',
        'help': 'Intel XeSS: como FSR 3.1, en la mayoría de las placas de los últimos años (Intel Arc, '
                'GeForce GTX 10 y posteriores, Radeon RX 5000 y posteriores). La DLL es de Intel y no es parte de OWL.',
    },
}


def text(key, lang='en', **fields):
    texts = TEXTS.get(lang, TEXTS['en'])
    return texts.get(key, TEXTS['en'][key]).format(**fields)


def folder(port_dir, settings=None, environ=None):
    """The XeSS folder: GOW3_XESS_DIR, else the launcher setting 'xess_dir', else 'xess' next to the port."""
    environ = os.environ if environ is None else environ
    if environ.get('GOW3_XESS_DIR'):
        return Path(environ['GOW3_XESS_DIR'])
    if settings and settings.get('xess_dir'):
        return Path(settings['xess_dir'])
    return Path(port_dir) / 'xess'


def pe_exports(path):
    """(machine, [export names]) of a PE file, read from its headers; raises ValueError when it is not one."""
    with open(path, 'rb') as f:
        data = f.read(4096)
        if data[:2] != b'MZ' or len(data) < 64:
            raise ValueError('not a PE file')
        pe = struct.unpack_from('<I', data, 0x3C)[0]
        f.seek(pe)
        head = f.read(24)
        if head[:4] != b'PE\0\0':
            raise ValueError('not a PE file')
        machine, sections, _, _, _, optional_size, _ = struct.unpack_from('<HHIIIHH', head, 4)
        optional = f.read(optional_size)
        magic = struct.unpack_from('<H', optional, 0)[0]
        # Export directory: data directory 0 (PE32+ at 112, PE32 at 96).
        base = 112 if magic == 0x20B else 96
        if len(optional) < base + 8:
            return machine, []
        export_rva, export_size = struct.unpack_from('<II', optional, base)
        table = f.read(40 * sections)
        spans = [struct.unpack_from('<IIII', table, 40 * i + 8) for i in range(sections)]  # vsize, va, rawsize, raw

        def offset(rva):
            for vsize, va, rawsize, raw in spans:
                if va <= rva < va + max(vsize, rawsize):
                    return raw + rva - va
            raise ValueError('address outside the file')

        if not export_rva:
            return machine, []
        f.seek(offset(export_rva))
        directory = f.read(40)
        count, names_rva = struct.unpack_from('<I', directory, 24)[0], struct.unpack_from('<I', directory, 32)[0]
        f.seek(offset(names_rva))
        rvas = struct.unpack(f'<{count}I', f.read(4 * count))
        names = []
        for rva in rvas:
            f.seek(offset(rva))
            raw = f.read(128)
            names.append(raw.split(b'\0', 1)[0].decode('ascii', 'replace'))
        return machine, names


def file_version(path):
    """(major, minor, patch, build) from the DLL's version resource on Windows, else None."""
    if os.name != 'nt':
        return None
    try:
        import ctypes
        from ctypes import wintypes
        version = ctypes.WinDLL('version', use_last_error=True)
        size = version.GetFileVersionInfoSizeW(str(path), None)
        if not size:
            return None
        buffer = ctypes.create_string_buffer(size)
        if not version.GetFileVersionInfoW(str(path), 0, size, buffer):
            return None
        info = ctypes.c_void_p()
        length = wintypes.UINT()
        if not version.VerQueryValueW(buffer, '\\', ctypes.byref(info), ctypes.byref(length)) or length.value < 52:
            return None
        ms, ls = struct.unpack_from('<II', ctypes.string_at(info.value, 52), 8)
        return ms >> 16, ms & 0xFFFF, ls >> 16, ls & 0xFFFF
    except (OSError, AttributeError, ValueError):
        return None


def status(xess_folder):
    """{'ok': bool, 'reason': key in TEXTS, 'folder': str, 'version': str}: whether the game can load XeSS
    from the folder. Never loads the DLL."""
    xess_folder = Path(xess_folder)
    result = {'ok': False, 'reason': 'no_folder', 'folder': str(xess_folder), 'version': ''}
    dll = xess_folder / DLL_NAME
    if not xess_folder.is_dir():
        return result
    if not dll.is_file():
        result['reason'] = 'no_dll'
        return result
    try:
        machine, names = pe_exports(dll)
    except (OSError, ValueError, struct.error):
        result['reason'] = 'unreadable'
        return result
    if machine != 0x8664:
        result['reason'] = 'not_x64'
        return result
    if any(name not in names for name in REQUIRED_EXPORTS):
        result['reason'] = 'no_vulkan'
        return result
    version = file_version(dll)
    if version:
        result['version'] = '.'.join(str(part) for part in version)
        if version[:2] < MIN_VERSION:
            result['reason'] = 'old'
            return result
    result.update(ok=True, reason=READY)
    return result


def describe(state, lang='en'):
    """The plain-language line for a status()."""
    key = 'ready_nover' if state['reason'] == READY and not state['version'] else state['reason']
    return text(key, lang, folder=state['folder'], version=state['version'] or '?')


def grey_options(options, state, lang='en'):
    """The upscaler list's [value, label(, state)] entries with 'xess' greyed out and its reason when
    XeSS cannot run (the page draws state 'off' greyed, 'why' as the tooltip, 'short' after the label)."""
    out = []
    for entry in options:
        value, label = entry[0], entry[1]
        extra = dict(entry[2]) if len(entry) > 2 and entry[2] else {}
        if value == 'xess' and not state['ok']:
            short = 'short_missing' if state['reason'] in ('no_folder', 'no_dll') else 'short_bad'
            extra.update(off=True, why=describe(state, lang), short=text(short, lang))
        out.append([value, label, extra] if extra or len(entry) > 2 else [value, label])
    return out


def game_env(state):
    """The environment the game needs for XeSS ({} when it cannot run: the game then keeps FSR 3.1)."""
    return {'GOW3_XESS_DIR': state['folder']} if state['ok'] else {}


def download(*_args, **_kwargs):
    """DECISION PENDING (Jan, owl-tools/research/BACKLOG-RANKED.md section 10, question 2): download Intel's
    libxess.dll only after the player accepts Intel's licence text, with a pinned URL and SHA-256 like the
    FSR 4 files (kzsf_fsr4.py). Not implemented on purpose: nothing is ever fetched from Intel today."""
    raise NotImplementedError('XeSS download is not implemented: the player places libxess.dll by hand')
