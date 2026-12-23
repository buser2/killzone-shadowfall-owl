# SPDX-License-Identifier: GPL-2.0-or-later
"""Intel XeSS in the launcher (launcher/kzsf_xess.py): finding the player's libxess.dll without loading it,
the plain reasons when it cannot run (missing, damaged, no C++ runtime), the greyed upscaler option, the
Intel Arc note, the game's environment (XeSS only when chosen and present; a launch without XeSS is
unchanged) and that Intel's files are never in git (the zip ships them from a local cache).
Synthetic PE files stand in for Intel's DLL: no Intel code is needed or used."""
from paths import ROOT  # noqa: F401  (puts scripts/ on the path)
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(ROOT / 'launcher'))
import kzsf_launcher as core  # noqa: E402
import kzsf_web  # noqa: E402
import kzsf_xess as xess  # noqa: E402


def fake_pe(names, machine=0x8664):
    """A minimal PE32+ image with one section holding an export table of `names`."""
    va, raw = 0x1000, 0x400
    export = bytearray(40)
    names_rva = va + 40
    strings_rva = names_rva + 4 * len(names)
    blob = b''
    rvas = []
    for name in names:
        rvas.append(strings_rva + len(blob))
        blob += name.encode() + b'\0'
    struct.pack_into('<I', export, 24, len(names))
    struct.pack_into('<I', export, 32, names_rva)
    section_data = bytes(export) + struct.pack(f'<{len(names)}I', *rvas) + blob
    dos = bytearray(0x40)
    dos[:2] = b'MZ'
    struct.pack_into('<I', dos, 0x3C, 0x40)
    coff = b'PE\0\0' + struct.pack('<HHIIIHH', machine, 1, 0, 0, 0, 240, 0x2022)
    optional = bytearray(240)
    struct.pack_into('<H', optional, 0, 0x20B)
    struct.pack_into('<II', optional, 112, va, len(section_data))
    section = bytearray(40)
    section[:6] = b'.edata'
    struct.pack_into('<IIII', section, 8, len(section_data), va, len(section_data), raw)
    head = bytes(dos) + coff + bytes(optional) + bytes(section)
    return head + b'\0' * (raw - len(head)) + section_data


class XessFolderTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)

    def dll(self, data, sub='xess'):
        folder = self.root / sub
        folder.mkdir(exist_ok=True)
        (folder / xess.DLL_NAME).write_bytes(data)
        return folder

    def test_folder_order(self):
        port = self.root / 'port'
        self.assertEqual(xess.folder(port, {}, {}), port / 'bin')
        # The 1.3 beta place still works when only it has the DLL; the shipped bin\\ copy wins.
        (port / 'xess').mkdir(parents=True)
        (port / 'xess' / xess.DLL_NAME).write_bytes(b'x')
        self.assertEqual(xess.folder(port, {}, {}), port / 'xess')
        (port / 'bin').mkdir()
        (port / 'bin' / xess.DLL_NAME).write_bytes(b'x')
        self.assertEqual(xess.folder(port, {}, {}), port / 'bin')
        self.assertEqual(xess.folder(port, {'xess_dir': 'D:/x'}, {}), Path('D:/x'))
        self.assertEqual(xess.folder(port, {'xess_dir': 'D:/x'}, {'GOW3_XESS_DIR': 'E:/y'}), Path('E:/y'))

    def test_every_reason(self):
        self.assertEqual(xess.status(self.root / 'nowhere')['reason'], 'no_folder')
        (self.root / 'empty').mkdir()
        self.assertEqual(xess.status(self.root / 'empty')['reason'], 'no_dll')
        self.assertEqual(xess.status(self.dll(b'not a dll', 'junk'))['reason'], 'unreadable')
        self.assertEqual(xess.status(self.dll(fake_pe(xess.REQUIRED_EXPORTS, 0x14C), 'x86'))['reason'], 'not_x64')
        dx_only = [n for n in xess.REQUIRED_EXPORTS if not n.startswith('xessVK')] + ['xessD3D12Init']
        self.assertEqual(xess.status(self.dll(fake_pe(dx_only), 'dx'))['reason'], 'no_vulkan')
        good = xess.status(self.dll(fake_pe(list(xess.REQUIRED_EXPORTS) + ['xessD3D12Init'])))
        self.assertTrue(good['ok'])
        self.assertEqual(good['reason'], xess.READY)
        cut = xess.status(self.dll(fake_pe(xess.REQUIRED_EXPORTS)[:-8], 'cut'))
        self.assertEqual((cut['ok'], cut['reason']), (False, 'damaged'))
        self.assertIn('damaged', xess.describe(cut))

    @unittest.skipUnless(os.name == 'nt', 'the C++ runtime check is for Windows')
    def test_missing_cpp_runtime(self):
        folder = self.dll(fake_pe(xess.REQUIRED_EXPORTS))
        empty = self.root / 'windows'
        (empty / 'System32').mkdir(parents=True)
        with mock.patch.dict('os.environ', {'SystemRoot': str(empty)}):
            self.assertEqual(xess.vc_runtime_missing(folder), list(xess.VC_RUNTIME))
            state = xess.status(folder)
            self.assertEqual((state['ok'], state['reason']), (False, 'no_vcredist'))
            self.assertIn(xess.VC_REDIST_URL, xess.describe(state, 'es'))
            self.assertEqual(xess.grey_options([['xess', 'XeSS']], state)[0][2]['short'], 'needs Visual C++')
            # Next to the DLL is enough (Windows looks there first).
            for name in xess.VC_RUNTIME:
                (folder / name).write_bytes(b'x')
            self.assertTrue(xess.status(folder)['ok'])

    def test_old_version_is_refused(self):
        folder = self.dll(fake_pe(xess.REQUIRED_EXPORTS))
        with mock.patch.object(xess, 'file_version', return_value=(1, 2, 0, 5)):
            state = xess.status(folder)
        self.assertEqual((state['ok'], state['reason'], state['version']), (False, 'old', '1.2.0.5'))
        self.assertIn('1.2.0.5', xess.describe(state))
        with mock.patch.object(xess, 'file_version', return_value=(2, 0, 2, 68)):
            self.assertTrue(xess.status(folder)['ok'])

    def test_plain_reasons_in_both_languages(self):
        state = xess.status(self.root / 'nowhere')
        for lang in ('en', 'es'):
            line = xess.describe(state, lang)
            self.assertIn(str(self.root / 'nowhere'), line)
            self.assertIn('libxess.dll', line)
        self.assertIn('unpack the OWL zip again', xess.describe(state, 'en'))
        self.assertEqual(xess.describe(state, 'xx'), xess.describe(state, 'en'))

    @unittest.skipUnless(os.name == 'nt', 'Windows system DLL')
    def test_export_reader_on_a_real_dll(self):
        machine, names = xess.pe_exports(Path(os.environ.get('SystemRoot', 'C:/Windows')) / 'System32' / 'kernel32.dll')
        self.assertEqual(machine, 0x8664)
        self.assertIn('CreateFileW', names)
        self.assertGreater(len(names), 500)

    def test_greyed_option(self):
        options = [['upscale', 'FSR 3.1'], ['fsr4', 'FSR 4', {'off': True, 'why': 'vram'}], ['dlss', 'DLSS'],
                   ['xess', 'XeSS']]
        missing = xess.grey_options(options, xess.status(self.root / 'nowhere'))
        self.assertEqual(missing[0], ['upscale', 'FSR 3.1'])
        self.assertEqual(missing[1], ['fsr4', 'FSR 4', {'off': True, 'why': 'vram'}])
        self.assertTrue(missing[3][2]['off'])
        self.assertIn('libxess.dll', missing[3][2]['why'])
        self.assertEqual(missing[3][2]['short'], 'not installed')
        bad = xess.grey_options(options, xess.status(self.dll(b'junk', 'junk')))
        self.assertEqual(bad[3][2]['short'], 'wrong file')
        ready = xess.grey_options(options, xess.status(self.dll(fake_pe(xess.REQUIRED_EXPORTS))))
        self.assertEqual(ready[3], ['xess', 'XeSS'])

    def test_intel_files_are_never_in_git(self):
        try:
            tracked = subprocess.run(['git', 'ls-files'], cwd=ROOT, capture_output=True, text=True, check=True).stdout
        except (OSError, subprocess.CalledProcessError):
            self.skipTest('no git checkout')
        names = [line.rsplit('/', 1)[-1].lower() for line in tracked.splitlines()]
        for intel in ('libxess.dll', 'libxess_fg.dll', 'libxell.dll', 'xess.h', 'xess_vk.h', 'license-xess.txt'):
            self.assertNotIn(intel, names)
        self.assertFalse(hasattr(xess, 'download'))

    def test_intel_arc_names(self):
        for name in ('Intel(R) Arc(TM) A770 Graphics', 'Intel(R) Arc(TM) B580 Graphics', 'Intel(R) Arc(TM) 140V GPU'):
            self.assertTrue(xess.is_intel_arc(name), name)
        for name in ('NVIDIA GeForce RTX 4090', 'AMD Radeon RX 7900 XTX', 'Intel(R) UHD Graphics 770', '', None):
            self.assertFalse(xess.is_intel_arc(name), name)


class XessLaunchTests(unittest.TestCase):
    """The game's environment: XeSS only when chosen and its DLL is there; everything else as before."""

    def setUp(self):
        self.root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, self.root, True)
        self.graphics = {**core.GRAPHICS_DEFAULTS, 'render_resolution': '4K'}
        self.base = {**core.LAUNCHER_DEFAULTS, 'game_dir': 'x', 'upscale_quality': 'quality'}
        patcher = mock.patch.dict('os.environ', {})
        patcher.start()
        self.addCleanup(patcher.stop)
        os.environ.pop('GOW3_XESS_DIR', None)
        runtime = mock.patch.object(xess, 'vc_runtime_missing', return_value=[])
        runtime.start()
        self.addCleanup(runtime.stop)

    def env(self, **settings):
        return core.game_env({**self.base, **settings}, dict(self.graphics), False)

    def ready_folder(self):
        folder = self.root / 'xess'
        folder.mkdir()
        (folder / xess.DLL_NAME).write_bytes(fake_pe(xess.REQUIRED_EXPORTS))
        return folder

    def test_xess_is_a_method(self):
        self.assertIn('xess', core.RES_METHODS)
        self.assertEqual(core.RES_METHODS[:3], ('upscale', 'fsr4', 'dlss'))

    def test_other_methods_are_unchanged(self):
        for method, upscaler in (('upscale', 'fsr3'), ('fsr4', 'fsr4'), ('dlss', 'dlss')):
            env = self.env(res_method=method, xess_dir=str(self.ready_folder()) if method == 'dlss' else '')
            self.assertEqual(env['GOW3_UPSCALER'], upscaler)
            self.assertNotIn('GOW3_XESS_DIR', env)
            shutil.rmtree(self.root / 'xess', True)

    def test_missing_dll_keeps_fsr3(self):
        env = self.env(res_method='xess', xess_dir=str(self.root / 'nowhere'))
        self.assertEqual(env['GOW3_UPSCALER'], 'fsr3')
        self.assertNotIn('GOW3_XESS_DIR', env)
        self.assertEqual(core.fsr3_in_use({**self.base, 'res_method': 'xess', 'xess_dir': str(self.root / 'nowhere')},
                                          self.graphics), (True, False))

    def test_present_dll_selects_xess(self):
        folder = self.ready_folder()
        env = self.env(res_method='xess', xess_dir=str(folder))
        self.assertEqual(env['GOW3_UPSCALER'], 'xess')
        self.assertEqual(env['GOW3_XESS_DIR'], str(folder))
        self.assertEqual(core.fsr3_in_use({**self.base, 'res_method': 'xess', 'xess_dir': str(folder)},
                                          self.graphics), (False, False))

    def test_a_stale_environment_folder_does_not_reach_other_methods(self):
        folder = self.ready_folder()
        os.environ['GOW3_XESS_DIR'] = str(folder)
        self.assertNotIn('GOW3_XESS_DIR', self.env(res_method='upscale'))
        self.assertEqual(self.env(res_method='xess')['GOW3_XESS_DIR'], str(folder))
        native = core.game_env({**self.base, 'res_method': 'upscale', 'upscale_quality': 'native'},
                               dict(core.GRAPHICS_DEFAULTS), False)
        self.assertNotIn('GOW3_XESS_DIR', native)


class XessPageTests(unittest.TestCase):
    def test_upscaler_list_greys_xess_with_the_reason(self):
        root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, root, True)
        fake = mock.Mock(_core=core, _settings={'xess_dir': str(root / 'nowhere')})
        item = {'options': [['upscale', 'a'], ['fsr4', 'b'], ['dlss', 'c'], ['xess', 'd']], 'help': 'Pick one.'}
        out = kzsf_web.Api._xess_select(fake, item)
        self.assertTrue(out['options'][3][2]['off'])
        self.assertIn('libxess.dll', out['options'][3][2]['why'])
        self.assertTrue(out['help'].startswith('Pick one. '))
        self.assertIn(str(root / 'nowhere'), out['help'])
        for lang in ('en', 'es'):
            self.assertIn('Intel XeSS', kzsf_web.WEB_TEXTS[lang]['res_method_xess'])
        ready = xess.status(root)  # no DLL in the temporary folder itself
        self.assertEqual(xess.describe({**ready, 'ok': True, 'reason': xess.READY}), f'XeSS found in {root}')

    def test_intel_arc_note_and_auto_unchanged(self):
        root = Path(tempfile.mkdtemp())
        self.addCleanup(shutil.rmtree, root, True)
        (root / xess.DLL_NAME).write_bytes(fake_pe(xess.REQUIRED_EXPORTS))
        item = lambda: {'options': [['upscale', 'a'], ['xess', 'd']], 'help': ''}
        with mock.patch.object(xess, 'vc_runtime_missing', return_value=[]):
            for card, note in (('Intel(R) Arc(TM) A770 Graphics', True), ('NVIDIA GeForce RTX 4090', False)):
                fake = mock.Mock(_core=core, _settings={'xess_dir': str(root)})
                fake._card.return_value = (card, 16384)
                self.assertEqual(xess.text('arc_note', core.LANG) in kzsf_web.Api._xess_select(fake, item())['help'], note, card)
            # No note while XeSS cannot start, and a failing card lookup never breaks the page.
            fake = mock.Mock(_core=core, _settings={'xess_dir': str(root / 'nowhere')})
            fake._card.return_value = ('Intel(R) Arc(TM) A770 Graphics', 16384)
            self.assertNotIn(xess.text('arc_note', core.LANG), kzsf_web.Api._xess_select(fake, item())['help'])
            fake = mock.Mock(_core=core, _settings={'xess_dir': str(root)})
            fake._card.side_effect = OSError('no card')
            self.assertNotIn(xess.text('arc_note', core.LANG), kzsf_web.Api._xess_select(fake, item())['help'])
        # Auto does not pick XeSS on Arc (not tested there): FSR 3.1 as before.
        self.assertEqual(core.auto_preset(('Intel(R) Arc(TM) A770 Graphics', 16384))[1], 'upscale')


if __name__ == '__main__':
    unittest.main()
