"""Check that the build-only WebView overlay is reproducible and preserves source."""
import hashlib
import importlib.util
from pathlib import Path
import shutil
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location("unigram_prepare_webview", ROOT / ".fork/tools/prepare_xray_webview.py")
PREPARE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(PREPARE)


class WebviewOverlayTests(unittest.TestCase):
    def test_overlay_is_repeatable_without_changing_submodule(self):
        source = ROOT / "Telegram/lib_webview"
        before = {name: hashlib.sha256((source / name).read_bytes()).digest() for name in PREPARE.FILES}
        with tempfile.TemporaryDirectory() as directory:
            output = Path(directory) / "overlay"
            PREPARE.prepare(source, output, shutil.which("git"))
            edge = (output / "webview/platform/win/webview_windows_edge_chromium.cpp").read_text()
            self.assertIn("--disable-features=ElasticOverscroll,AutofillAiWalletPrivatePasses", edge)
            self.assertIn("--proxy-bypass-list=<-loopback> --disable-quic", edge)
            self.assertIn("if (config.proxy) return nullptr", (output / "webview/platform/win/webview_win.cpp").read_text())
            stamps = {name: (output / name).stat().st_mtime_ns for name in PREPARE.FILES}
            PREPARE.prepare(source, output, shutil.which("git"))
            self.assertEqual(stamps, {name: (output / name).stat().st_mtime_ns for name in PREPARE.FILES})
        self.assertEqual(before, {name: hashlib.sha256((source / name).read_bytes()).digest() for name in PREPARE.FILES})

    def test_source_drift_fails_without_replacing_existing_overlay(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            source, output = root / "source", root / "overlay"
            for name in PREPARE.FILES:
                target = source / name
                target.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(ROOT / "Telegram/lib_webview" / name, target)
            PREPARE.prepare(source, output, shutil.which("git"))
            header = source / "webview/webview_interface.h"
            header.write_text(header.read_text().replace("struct Config {", "struct ChangedConfig {"))
            before = (output / "webview/webview_interface.h").read_bytes()
            with self.assertRaises(ValueError):
                PREPARE.prepare(source, output, shutil.which("git"))
            self.assertEqual(before, (output / "webview/webview_interface.h").read_bytes())

    def test_overlay_cannot_replace_pinned_source(self):
        source = ROOT / "Telegram/lib_webview"
        with self.assertRaises(ValueError):
            PREPARE.prepare(source, source / "generated", shutil.which("git"))


if __name__ == "__main__":
    unittest.main()
