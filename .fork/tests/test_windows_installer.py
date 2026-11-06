"""Check the offline prerequisite and audited installer staging boundary."""
import importlib.util
import json
from pathlib import Path
import sys
import tempfile
import unittest
from unittest.mock import patch

TOOLS = Path(__file__).resolve().parents[1] / 'tools'
sys.path.insert(0, str(TOOLS))
spec = importlib.util.spec_from_file_location('windows_installer', TOOLS / 'windows_installer.py')
installer = importlib.util.module_from_spec(spec)
spec.loader.exec_module(installer)


class InstallerTests(unittest.TestCase):
    def test_webview2_rejects_bootstrapper_or_wrong_architecture(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / 'MicrosoftEdgeWebView2RuntimeInstallerX86.exe'
            path.write_bytes(b'bootstrapper')
            with self.assertRaisesRegex(ValueError, 'full offline .*X64.exe'):
                installer.verify_webview2(path, 0x8664)
            path = path.with_name('MicrosoftEdgeWebView2RuntimeInstallerX64.exe')
            path.write_bytes(b'bootstrapper')
            with self.assertRaisesRegex(ValueError, 'not the online bootstrapper'):
                installer.verify_webview2(path, 0x8664)

    def test_only_audited_payload_is_passed_to_compiler(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source = root / 'source'
            source.mkdir()
            (source / 'Unigram.exe').write_bytes(b'native app')
            (source / 'tdata').mkdir()
            (source / 'tdata/key_data').write_bytes(b'private profile')
            webview2 = root / 'MicrosoftEdgeWebView2RuntimeInstallerX64.exe'
            webview2.write_bytes(b'offline Microsoft payload')
            output = root / 'Unigram-Debug-Setup.exe'

            def compile_setup(arguments, check):
                self.assertTrue(check)
                payload = Path(next(arg.split('=', 1)[1] for arg in arguments if arg.startswith('/DReleasePath=')))
                self.assertEqual({path.name for path in payload.iterdir()}, {'Unigram.exe', 'dependencies.json'})
                report = json.loads((payload / 'dependencies.json').read_text())
                self.assertEqual(report['files']['Unigram.exe']['sha256'], installer.digest(source / 'Unigram.exe'))
                self.assertIn('/DUnigramDebugBuild', arguments)
                Path(next(arg[2:] for arg in arguments if arg.startswith('/O')), output.name).write_bytes(b'installer')

            with patch.object(installer, 'PortableExecutable') as pe, \
                    patch.object(installer, 'audit', return_value=({Path('Unigram.exe')}, {'modules': {}})), \
                    patch.object(installer, 'verify_webview2'), \
                    patch.object(installer.subprocess, 'run', side_effect=compile_setup):
                pe.return_value.machine = 0x8664
                installer.build(source, output, Path('iscc'), webview2, debug=True)
            self.assertEqual(output.read_bytes(), b'installer')


if __name__ == '__main__':
    unittest.main()
