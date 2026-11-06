"""Prepare a build-only WebView2 proxy overlay, preserving the pinned submodule."""
import argparse
import os
from pathlib import Path
import subprocess
import tempfile

FILES = (
    "webview/webview_interface.h",
    "webview/webview_embed.h",
    "webview/webview_embed.cpp",
    "webview/platform/win/webview_win.cpp",
    "webview/platform/win/webview_windows_edge_chromium.cpp",
)


def prepare(source, output, git):
    source, output = source.resolve(), output.resolve()
    if source == output or output.is_relative_to(source):
        raise ValueError("Overlay must be outside the source submodule")
    patch = Path(__file__).resolve().parents[1] / "patches/xray-webview-proxy.patch"
    content = patch.read_bytes().replace(b"\r\n", b"\n")
    paths = [line[6:].decode() for line in content.splitlines() if line.startswith(b"+++ b/")]
    if set(paths) != set(FILES) or len(paths) != len(FILES):
        raise ValueError("Unexpected overlay patch paths")
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix="unigram-webview-", dir=output.parent) as directory:
        staging = Path(directory)
        for name in FILES:
            target = staging / name
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text((source / name).read_text(encoding="utf-8"), encoding="utf-8", newline="\n")
        environment = dict(os.environ, GIT_CONFIG_NOSYSTEM="1", GIT_CONFIG_GLOBAL=os.devnull,
                           GIT_CEILING_DIRECTORIES=str(staging.parent), GIT_TERMINAL_PROMPT="0")
        result = subprocess.run([str(git), "apply", "--whitespace=nowarn", "-"], cwd=staging,
                                input=content, stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=environment)
        if result.returncode:
            raise ValueError("Pinned WebView2 source no longer matches the proxy overlay")
        for name in FILES:
            target = output / name
            data = (staging / name).read_bytes()
            if not target.is_file() or target.read_bytes() != data:
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_bytes(data)
    print("Prepared WebView2 proxy overlay; original submodule unchanged")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--source", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--git", type=Path, required=True)
    arguments = parser.parse_args()
    prepare(arguments.source, arguments.output, arguments.git)
