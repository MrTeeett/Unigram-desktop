"""Exercise real PE import tables and the portable archive boundary."""
import importlib.util
import json
from pathlib import Path
import struct
import tempfile
import unittest
import zipfile

spec = importlib.util.spec_from_file_location('windows_portable', Path(__file__).resolve().parents[1] / 'tools/windows_portable.py')
portable = importlib.util.module_from_spec(spec)
spec.loader.exec_module(portable)


def pe(path, imports=(), delayed=(), machine=0x8664):
    data = bytearray(8192)
    data[:2] = b'MZ'
    struct.pack_into('<I', data, 0x3c, 128)
    data[128:132] = b'PE\0\0'
    struct.pack_into('<HH', data, 132, machine, 1)
    struct.pack_into('<H', data, 148, 240)
    struct.pack_into('<H', data, 152, 0x20b)
    struct.pack_into('<Q', data, 176, 0x140000000)
    struct.pack_into('<I', data, 212, 512)
    struct.pack_into('<I', data, 260, 16)
    struct.pack_into('<IIII', data, 400, 4096, 4096, 4096, 512)
    strings = 2048
    for index, names, start, stride, name_field in ((1, imports, 512, 20, 12), (13, delayed, 1024, 32, 4)):
        if not names:
            continue
        struct.pack_into('<II', data, 264 + index * 8, start + 3584, (len(names) + 1) * stride)
        for i, name in enumerate(names):
            if index == 13:
                struct.pack_into('<I', data, start + i * stride, 1)
            struct.pack_into('<I', data, start + i * stride + name_field, strings + 3584)
            encoded = name.encode() + b'\0'
            data[strings:strings + len(encoded)] = encoded
            strings += len(encoded)
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)


class PortableTests(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.source = self.root / 'build'
        self.system = self.root / 'system'
        self.system.mkdir()
        (self.system / 'kernel32.dll').write_bytes(b'OS fixture')
        pe(self.source / 'Unigram.exe', ['unigram_gguf.dll'], ['kernel32.dll'])
        pe(self.source / 'modules/x64/TelegramWidgetHelper.exe', ['kernel32.dll'])
        pe(self.source / 'unigram_gguf.dll', ['kernel32.dll'])
        pe(self.source / 'unigram-xray/libXray.dll', ['api-ms-win-crt-runtime-l1-1-0.dll'])
        for name in portable.NOTICES:
            (self.source / 'unigram-xray' / name).write_text('notice')

    def test_widget_helper_matches_application_architecture(self):
        pe(self.source / 'modules/x64/TelegramWidgetHelper.exe', machine=0xaa64)
        with self.assertRaisesRegex(ValueError, 'Architecture mismatch'):
            portable.audit(self.source, self.system)

    def test_direct_and_delayed_imports(self):
        self.assertEqual(portable.PortableExecutable(self.source / 'Unigram.exe').dependencies(), {'unigram_gguf.dll', 'kernel32.dll'})

    def test_transitive_missing_import_fails(self):
        pe(self.source / 'unigram_gguf.dll', delayed=['missing.dll'])
        with self.assertRaisesRegex(ValueError, 'unigram_gguf.dll requires missing missing.dll'):
            portable.audit(self.source, self.system)

    def test_static_runtime_required_even_when_dll_installed(self):
        for name in ('MSVCP140D.dll', 'VCRUNTIME140.dll', 'ucrtbased.dll', 'MSVCR120.dll', 'MFC140U.dll', 'vccorlib140.dll', 'ATL100.dll'):
            with self.subTest(name=name):
                pe(self.source / 'unigram_gguf.dll', delayed=[name])
                (self.system / name.lower()).write_bytes(b'installed runtime')
                with self.assertRaisesRegex(ValueError, 'static MSVC runtime'):
                    portable.audit(self.source, self.system)

    def test_wrong_architecture_fails(self):
        pe(self.source / 'unigram_gguf.dll', machine=0xaa64)
        with self.assertRaisesRegex(ValueError, 'Architecture mismatch'):
            portable.audit(self.source, self.system)

    def test_installed_third_party_dll_is_not_a_windows_component(self):
        pe(self.source / 'unigram_gguf.dll', ['python313.dll'])
        (self.system / 'python313.dll').write_bytes(b'installed third-party runtime')
        with self.assertRaisesRegex(ValueError, 'requires missing python313.dll'):
            portable.audit(self.source, self.system)

    def test_managed_module_fails(self):
        module = self.source / 'unigram_gguf.dll'
        data = bytearray(module.read_bytes())
        struct.pack_into('<II', data, 264 + 14 * 8, 4096, 72)
        module.write_bytes(data)
        with self.assertRaisesRegex(ValueError, 'Unexpected .NET module'):
            portable.audit(self.source, self.system)

    def test_missing_explicit_xray_fails(self):
        (self.source / 'unigram-xray/libXray.dll').unlink()
        with self.assertRaisesRegex(ValueError, 'Missing bundled module'):
            portable.audit(self.source, self.system)

    def test_archive_contains_only_payload_and_report(self):
        (self.source / 'Telegram.pdb').write_text('symbols')
        (self.source / 'log.txt').write_text('private log')
        (self.source / 'tdata').mkdir()
        (self.source / 'tdata/key_data').write_text('private profile')
        target = self.root / 'portable.zip'
        portable.package(self.source, target, self.system)
        with zipfile.ZipFile(target) as archive:
            names = archive.namelist()
            self.assertFalse(any(name.endswith(('.pdb', 'log.txt', 'key_data')) for name in names))
            self.assertEqual(len(names), 8)
            self.assertIn('Unigram/modules/x64/TelegramWidgetHelper.exe', names)
            self.assertTrue(all(name.startswith('Unigram/') for name in names))
            report = json.loads(archive.read('Unigram/dependencies.json'))
            self.assertEqual(len(report['files']), 7)
            self.assertIn('unigram_gguf.dll', report['modules'])


if __name__ == '__main__':
    unittest.main()
