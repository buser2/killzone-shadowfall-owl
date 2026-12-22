# SPDX-License-Identifier: GPL-2.0-or-later
"""The controller picture of the launcher's Controller page (web/img/pads/*.svg, drawn by
scripts/pad_art.py): which pad is connected, from its USB/Bluetooth vendor and product ids.

pad_kind() is the table (the same families the game's prompts follow, src/pad_family.h); detect()
lists the game controllers Windows has present (HID devices whose hardware ids say game
controller, so a Sony headset is not a DualShock). The page also reads the browser's Gamepad API
ids through the same table (page_script), for pads that only show up there."""
import json
import re
import sys

PADS = ('ds4', 'dualsense', 'xbox', 'steam', 'switch2pro', 'generic')
NAMES = {'ds4': 'DualShock 4', 'dualsense': 'DualSense', 'xbox': 'Xbox', 'steam': 'Steam Controller',
         'switch2pro': 'Switch 2 Pro Controller', 'generic': 'Controller'}

SONY, MICROSOFT, NINTENDO, VALVE = 0x054c, 0x045e, 0x057e, 0x28de
# (vendor, product) -> pad (SDL's usb_ids.h names in the comments).
IDS = {
    (SONY, 0x05c4): 'ds4', (SONY, 0x09cc): 'ds4', (SONY, 0x0ba0): 'ds4', (SONY, 0x05c5): 'ds4',  # DS4, SLIM, DONGLE
    (SONY, 0x0ce6): 'dualsense', (SONY, 0x0df2): 'dualsense',                                # DS5, DS5_EDGE
    (NINTENDO, 0x2069): 'switch2pro', (NINTENDO, 0x2009): 'switch2pro',                      # SWITCH2_PRO, SWITCH_PRO
    (NINTENDO, 0x2066): 'switch2pro', (NINTENDO, 0x2067): 'switch2pro', (NINTENDO, 0x2068): 'switch2pro',
    (NINTENDO, 0x2006): 'switch2pro', (NINTENDO, 0x2007): 'switch2pro', (NINTENDO, 0x2008): 'switch2pro',
    (VALVE, 0x1302): 'steam', (VALVE, 0x1303): 'steam', (VALVE, 0x1304): 'steam',          # STEAM_TRITON(_BLE), PROTEUS
    (VALVE, 0x1305): 'steam', (VALVE, 0x1205): 'steam',                                    # NEREID dongle, Steam Deck
    (VALVE, 0x1102): 'steam', (VALVE, 0x1142): 'steam',                                    # Steam Controller (2015)
}
# Product names, for a pad with ids this table does not know (lower case, first match wins).
NAME_HINTS = (('dualsense', 'dualsense'), ('dualshock', 'ds4'), ('wireless controller', 'ds4'),
              ('xbox', 'xbox'), ('xinput', 'xbox'), ('pro controller', 'switch2pro'), ('joy-con', 'switch2pro'),
              ('steam', 'steam'))
STEAM_VIRTUAL = (VALVE, 0x11ff)  # Steam Input's virtual Xbox pad: its real model is unknown here


def pad_kind(vendor, product, name=''):
    """The picture for a controller: one of PADS."""
    kind = IDS.get((vendor, product))
    if kind:
        return kind
    if (vendor, product) == STEAM_VIRTUAL:
        return 'xbox'
    if vendor == MICROSOFT:
        return 'xbox'
    if vendor == SONY:
        return 'ds4'
    if vendor == NINTENDO:
        return 'switch2pro'
    if vendor == VALVE:
        return 'steam'
    low = (name or '').lower()
    for hint, kind in NAME_HINTS:
        if hint in low:
            return kind
    return 'generic'


_ID = re.compile(r'VID[_&](?:0002|0001)?([0-9A-F]{4})[&_]PID[_&]([0-9A-F]{4})', re.I)


def parse_instance(instance):
    """(vendor, product) from a Windows device instance id (USB: VID_054C&PID_0CE6, Bluetooth:
    VID&0002054C_PID&0CE6), or None."""
    m = _ID.search(instance or '')
    return (int(m.group(1), 16), int(m.group(2), 16)) if m else None


def _rank(pad):
    # A real pad before Steam Input's virtual one, a known model before a generic one.
    return (pad['virtual'], pad['kind'] == 'generic')


def from_devices(devices):
    """Connected pads from (instance id, hardware/compatible ids, name) of present HID devices:
    those that are game controllers (HID_DEVICE_SYSTEM_GAME, or an XInput IG_ interface), one per
    pad."""
    pads, seen = [], set()
    for instance, compatible, name in devices:
        ids = ' '.join(compatible or ()).upper()
        if 'HID_DEVICE_SYSTEM_GAME' not in ids and '&IG_' not in (instance or '').upper():
            continue
        vp = parse_instance(instance)
        if not vp or vp in seen:
            continue
        seen.add(vp)
        kind = pad_kind(vp[0], vp[1], name)
        pads.append({'kind': kind, 'name': NAMES[kind], 'vid': f'{vp[0]:04x}', 'pid': f'{vp[1]:04x}',
                     'virtual': vp == STEAM_VIRTUAL})
    pads.sort(key=_rank)
    return pads


def _windows_devices():
    """(instance id, hardware and compatible ids, description) of the present HID devices."""
    import ctypes
    from ctypes import wintypes
    setupapi = ctypes.WinDLL('setupapi', use_last_error=True)

    class DevInfo(ctypes.Structure):
        _fields_ = [('cbSize', wintypes.DWORD), ('ClassGuid', ctypes.c_byte * 16), ('DevInst', wintypes.DWORD),
                    ('Reserved', ctypes.c_void_p)]

    DIGCF_PRESENT, DIGCF_ALLCLASSES = 0x2, 0x4
    SPDRP_HARDWAREID, SPDRP_COMPATIBLEIDS, SPDRP_DEVICEDESC = 0x1, 0x2, 0x0
    setupapi.SetupDiGetClassDevsW.restype = ctypes.c_void_p
    setupapi.SetupDiGetClassDevsW.argtypes = [ctypes.c_void_p, wintypes.LPCWSTR, wintypes.HWND, wintypes.DWORD]
    setupapi.SetupDiEnumDeviceInfo.argtypes = [ctypes.c_void_p, wintypes.DWORD, ctypes.POINTER(DevInfo)]
    setupapi.SetupDiGetDeviceInstanceIdW.argtypes = [ctypes.c_void_p, ctypes.POINTER(DevInfo), wintypes.LPWSTR,
                                                     wintypes.DWORD, ctypes.POINTER(wintypes.DWORD)]
    setupapi.SetupDiGetDeviceRegistryPropertyW.argtypes = [
        ctypes.c_void_p, ctypes.POINTER(DevInfo), wintypes.DWORD, ctypes.POINTER(wintypes.DWORD),
        ctypes.c_void_p, wintypes.DWORD, ctypes.POINTER(wintypes.DWORD)]
    setupapi.SetupDiDestroyDeviceInfoList.argtypes = [ctypes.c_void_p]
    handle = setupapi.SetupDiGetClassDevsW(None, 'HID', None, DIGCF_PRESENT | DIGCF_ALLCLASSES)
    if not handle or handle == ctypes.c_void_p(-1).value:
        return []
    out = []
    try:
        info = DevInfo()
        info.cbSize = ctypes.sizeof(DevInfo)
        buffer = ctypes.create_unicode_buffer(1024)
        for index in range(512):
            if not setupapi.SetupDiEnumDeviceInfo(handle, index, ctypes.byref(info)):
                break
            if not setupapi.SetupDiGetDeviceInstanceIdW(handle, ctypes.byref(info), buffer, 1024, None):
                continue
            instance = buffer.value
            props = []
            for prop in (SPDRP_HARDWAREID, SPDRP_COMPATIBLEIDS, SPDRP_DEVICEDESC):
                raw = ctypes.create_string_buffer(4096)
                if setupapi.SetupDiGetDeviceRegistryPropertyW(handle, ctypes.byref(info), prop, None, raw, 4096, None):
                    props.append(raw.raw.decode('utf-16-le', 'replace').split('\0\0')[0].split('\0'))
                else:
                    props.append([])
            out.append((instance, props[0] + props[1], (props[2] or [''])[0]))
    finally:
        setupapi.SetupDiDestroyDeviceInfoList(handle)
    return out


def detect():
    """The game controllers connected now, best first (empty off Windows or on any error)."""
    if sys.platform != 'win32':
        return []
    try:
        return from_devices(_windows_devices())
    except (OSError, AttributeError, ValueError):
        return []


def page_script(web_dir):
    """The pictures and the id table for the page (web/pads.js reads them), as script text."""
    pads = {}
    for name in PADS:
        path = web_dir / 'img' / 'pads' / f'{name}.svg'
        if path.is_file():
            pads[name] = path.read_text(encoding='utf-8')
    table = {f'{v:04x}:{p:04x}': k for (v, p), k in IDS.items()}
    data = {'svgs': pads, 'ids': table, 'names': NAMES,
            'vendors': {f'{SONY:04x}': 'ds4', f'{MICROSOFT:04x}': 'xbox', f'{NINTENDO:04x}': 'switch2pro',
                        f'{VALVE:04x}': 'steam'},
            'hints': [list(h) for h in NAME_HINTS]}
    script = (web_dir / 'pads.js').read_text(encoding='utf-8') if (web_dir / 'pads.js').is_file() else ''
    # </script> cannot appear in the page's inline script.
    return 'window.KZ_PADS = ' + json.dumps(data).replace('</', '<\\/') + ';\n' + script + '\n'
