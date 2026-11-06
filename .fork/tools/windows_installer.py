"""Build an offline Windows installer from an audited native application folder."""
import argparse
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

from windows_portable import PortableExecutable, audit, digest


def verify_webview2(path, machine):
    architecture = {0x14c: 'X86', 0x8664: 'X64', 0xaa64: 'ARM64'}[machine]
    expected = 'MicrosoftEdgeWebView2RuntimeInstaller' + architecture + '.exe'
    if path.name.lower() != expected.lower() or path.stat().st_size < 20 * 1024 * 1024:
        raise ValueError('Supply the full offline ' + expected + ', not the online bootstrapper')
    environment = dict(os.environ, UNIGRAM_WEBVIEW2_SETUP=str(path))
    command = r"""
Import-Module "$PSHOME\Modules\Microsoft.PowerShell.Security\Microsoft.PowerShell.Security.psd1" -ErrorAction Stop
$signature = Get-AuthenticodeSignature -LiteralPath $env:UNIGRAM_WEBVIEW2_SETUP
if ($signature.Status -ne 'Valid' -or
    $signature.SignerCertificate.Subject -notmatch '^CN=Microsoft Corporation,') {
    throw 'WebView2 installer must have a valid Microsoft Authenticode signature'
}
"""
    subprocess.run(['powershell.exe', '-NoProfile', '-NonInteractive', '-Command', command],
                   env=environment, check=True)


def build(source, output, compiler, webview2, debug=False):
    source, output, webview2 = source.resolve(), output.resolve(), webview2.resolve()
    if output.suffix.lower() != '.exe':
        raise ValueError('Installer output must be an EXE')
    executable = PortableExecutable(source / 'Unigram.exe')
    machine = executable.machine
    del executable
    files, report = audit(source)
    verify_webview2(webview2, machine)
    if not debug and Path('Updater.exe') not in files:
        raise ValueError('The production installer requires Updater.exe')
    if debug:
        files.discard(Path('Updater.exe'))
        report['modules'].pop('Updater.exe', None)
    report['files'] = {name.as_posix(): {'sha256': digest(source / name), 'bytes': (source / name).stat().st_size}
                       for name in sorted(files)}
    report['webview2'] = {'file': webview2.name, 'sha256': digest(webview2), 'bytes': webview2.stat().st_size,
                          'deployment': 'Embedded Evergreen Standalone Installer, installed only when absent'}
    repository = Path(__file__).resolve().parents[2]
    version = dict(line.split() for line in (repository / 'Telegram/build/version').read_text().splitlines())['AppVersionStr']
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='unigram-setup-', dir=output.parent) as temporary:
        payload = Path(temporary) / 'payload'
        for relative, details in report['files'].items():
            target = payload / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copyfile(source / relative, target)
            if digest(target) != details['sha256']:
                raise ValueError('Build output changed while staging: ' + relative)
        (payload / 'dependencies.json').write_text(json.dumps(report, indent=2) + '\n', encoding='utf-8')
        installer = Path(temporary) / webview2.name
        shutil.copyfile(webview2, installer)
        if digest(installer) != report['webview2']['sha256']:
            raise ValueError('WebView2 installer changed while staging')
        arguments = [str(compiler), '/Qp', '/O' + temporary, '/DMyAppVersion=' + version,
                     '/DMyAppVersionFull=' + version, '/DMyOutputBaseFilename=' + output.stem,
                     '/DMyBuildTarget=' + {0x14c: 'win', 0x8664: 'win64', 0xaa64: 'winarm'}[machine],
                     '/DReleasePath=' + str(payload), '/DMyWebView2Installer=' + str(installer)]
        if debug:
            arguments.append('/DUnigramDebugBuild')
        subprocess.run(arguments + [str(repository / 'Telegram/build/setup.iss')], check=True)
        os.replace(Path(temporary) / output.name, output)
    print(f'Offline installer: {output} ({output.stat().st_size} bytes); SHA256 {digest(output)}')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', required=True, type=Path)
    parser.add_argument('--output', required=True, type=Path)
    parser.add_argument('--compiler', default='iscc', type=Path)
    parser.add_argument('--webview2-installer', required=True, type=Path)
    parser.add_argument('--debug', action='store_true')
    args = parser.parse_args()
    try:
        build(args.source, args.output, args.compiler, args.webview2_installer, args.debug)
    except (ValueError, OSError, subprocess.CalledProcessError) as failure:
        raise SystemExit('INSTALLER BUILD FAILED: ' + str(failure))


if __name__ == '__main__':
    main()
