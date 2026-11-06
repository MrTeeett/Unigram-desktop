"""Offline checks for the mandatory pinned core dependency."""

import hashlib
import importlib.util
import io
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch
import zipfile

SPEC = importlib.util.spec_from_file_location("unigram_fetch_xray", Path(__file__).parents[1] / "tools/fetch_xray.py")
FETCH = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(FETCH)


def archive(entries):
    data = io.BytesIO()
    with zipfile.ZipFile(data, "w") as output:
        for name, content in entries:
            output.writestr(name, content)
    return data.getvalue()


class XrayArtifactTests(unittest.TestCase):
    def test_hash_mismatch_never_replaces_existing_binary(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            target = root / "libXray.aar"
            target.write_bytes(b"existing")
            source = root / "download.zip"
            source.write_bytes(archive([("libXray.aar", b"untrusted")]))
            with self.assertRaises(ValueError):
                FETCH.fetch("android", target, source)
            self.assertEqual(target.read_bytes(), b"existing")

    def test_only_expected_library_is_read_without_extracting_paths(self):
        data = archive([("../../unexpected", b"bad"), ("release/libXray.aar", b"library")])
        self.assertEqual(FETCH.library(data, ".aar"), b"library")

    def test_ambiguous_library_rejected(self):
        data = archive([("one/libXray.aar", b"one"), ("two/libXray.aar", b"two")])
        with self.assertRaises(ValueError):
            FETCH.library(data, ".aar")

    def test_offline_verified_artifact_is_atomic_and_repeatable(self):
        data = archive([("release/libXray.aar", b"verified-library")])
        saved = FETCH.ARTIFACTS["android"]
        try:
            FETCH.ARTIFACTS["android"] = ("fixture.zip", hashlib.sha256(data).hexdigest(), ".aar")
            with tempfile.TemporaryDirectory() as directory:
                root = Path(directory)
                source = root / "fixture.zip"
                source.write_bytes(data)
                target = root / "nested/libXray.aar"
                FETCH.fetch("android", target, source)
                first = target.stat().st_mtime_ns
                FETCH.fetch("android", target, source)
                self.assertEqual(target.read_bytes(), b"verified-library")
                self.assertEqual(target.stat().st_mtime_ns, first)
                cached = target.parent / "fixture.zip"
                self.assertEqual(cached.read_bytes(), data)
                with patch.object(FETCH.urllib.request, "urlopen", side_effect=AssertionError("Unexpected network request")):
                    FETCH.fetch("android", target)
                self.assertEqual(target.stat().st_mtime_ns, first)
                self.assertEqual(set(target.parent.iterdir()), {target, cached})
        finally:
            FETCH.ARTIFACTS["android"] = saved


if __name__ == "__main__":
    unittest.main()
