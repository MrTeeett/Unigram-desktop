"""Audit Windows PE dependencies and package only application binaries/notices."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import struct
import tempfile
import zipfile


class PortableExecutable:
    def __init__(self, path):
        self.path = Path(path)
        self.data = self.path.read_bytes()
        if self.data[:2] != b'MZ':
            raise ValueError('Not a PE file: ' + str(path))
        pe = self.u32(0x3c)
        if self.data[pe:pe + 4] != b'PE\0\0':
            raise ValueError('Invalid PE header: ' + str(path))
        self.machine = self.u16(pe + 4)
        optional = pe + 24
        magic = self.u16(optional)
        if magic not in (0x10b, 0x20b):
            raise ValueError('Unsupported PE format: ' + str(path))
        self.image_base = struct.unpack_from('<Q' if magic == 0x20b else '<I', self.data,
                                             optional + (24 if magic == 0x20b else 28))[0]
        self.headers_size = self.u32(optional + 60)
        self.directories = optional + (112 if magic == 0x20b else 96)
        self.directory_count = self.u32(self.directories - 4)
        table = optional + self.u16(pe + 20)
        self.sections = [(self.u32(table + i * 40 + 12), self.u32(table + i * 40 + 16),
                          self.u32(table + i * 40 + 20)) for i in range(self.u16(pe + 6))]

    def u16(self, offset):
        return struct.unpack_from('<H', self.data, offset)[0]

    def u32(self, offset):
        return struct.unpack_from('<I', self.data, offset)[0]

    def offset(self, rva, size=1):
        if 0 <= rva < self.headers_size and rva + size <= len(self.data):
            return rva
        for address, length, raw in self.sections:
            if address <= rva and rva + size <= address + length and raw + rva - address + size <= len(self.data):
                return raw + rva - address
        raise ValueError('Unmapped PE address: ' + str(self.path))

    def name(self, rva):
        offset = self.offset(rva)
        end = self.data.index(b'\0', offset, min(offset + 1024, len(self.data)))
        name = self.data[offset:end].decode('ascii').lower()
        if not re.fullmatch(r'[a-z0-9_.-]+\.dll', name):
            raise ValueError('Invalid dependency name in ' + str(self.path))
        return name

    def imports(self, index, stride, name_field):
        if index >= self.directory_count:
            return set()
        rva, size = struct.unpack_from('<II', self.data, self.directories + index * 8)
        if not rva:
            return set()
        result = set()
        for relative in range(0, size, stride):
            position = self.offset(rva + relative, stride)
            if not any(self.data[position:position + stride]):
                return result
            name = self.u32(position + name_field)
            if index == 13 and not self.u32(position) & 1:
                name -= self.image_base
            result.add(self.name(name))
        raise ValueError('Unterminated PE import directory: ' + str(self.path))

    def dependencies(self):
        return self.imports(1, 20, 12) | self.imports(13, 32, 4)

    def managed(self):
        return self.directory_count > 14 and self.u32(self.directories + 14 * 8) != 0


MSVC_DLL = re.compile(r'(?i)(?:msvc[pr]\d+.*|vcruntime\d+.*|vccorlib\d+.*|concrt\d+.*|vcomp\d+.*|mfcm?\d+.*|atl\d+.*|ucrtbased)\.dll$')
NOTICES = ('libxray-MIT.txt', 'xray-core-MPL-2.0.txt', 'xray-NOTICE.txt')
WINDOWS_DLLS = set(('''
    advapi32 authz avrt bcrypt cabinet cfgmgr32 comctl32 comdlg32 crypt32 cryptbase
    cryptsp d2d1 d3d11 d3d12 d3dcompiler_47 dbghelp dhcpcsvc dnsapi dwmapi dwrite dxgi
    dxva2 gdi32 gdiplus hid icu imm32 iphlpapi kernel32 kernelbase mf mfplat mfreadwrite
    mpr msacm32 msvcrt ncrypt netapi32 normaliz ntdll ole32 oleacc oleaut32 opengl32
    powrprof propsys psapi rasapi32 rpcrt4 secur32 setupapi shcore shell32 shlwapi
    strmiids tbs ucrtbase uiautomationcore urlmon user32 userenv usp10 uxtheme version
    winhttp wininet winmm winspool wintrust wlanapi ws2_32 wtsapi32
''').split())


def audit(source, system_directory=None):
    source = Path(source).resolve()
    system_directory = Path(system_directory or Path(os.environ['SystemRoot']) / 'System32')
    executable = PortableExecutable(source / 'Unigram.exe')
    if executable.machine not in (0x14c, 0x8664, 0xaa64):
        raise ValueError('Unsupported executable architecture')
    queued = [Path('Unigram.exe')]
    if (source / 'Updater.exe').is_file():
        queued.append(Path('Updater.exe'))
    if executable.machine != 0x14c:
        queued.append(Path('unigram-xray/libXray.dll'))
    if b'unigram_whisper_avx2.dll' in executable.data:
        queued.extend((Path('unigram_gguf_avx2.dll'), Path('unigram_whisper_avx2.dll')))
    del executable
    files, modules = set(), {}
    machine = None
    while queued:
        relative = queued.pop(0)
        if relative in files:
            continue
        path = source / relative
        if not path.is_file() or not path.resolve().is_relative_to(source):
            raise ValueError('Missing bundled module: ' + relative.as_posix())
        module = PortableExecutable(path)
        if machine is None:
            machine = module.machine
        if module.machine != machine:
            raise ValueError('Architecture mismatch: ' + relative.as_posix())
        if module.managed():
            raise ValueError('Unexpected .NET module: ' + relative.as_posix())
        dependencies = module.dependencies()
        del module
        local, system = [], []
        for name in sorted(dependencies):
            if MSVC_DLL.fullmatch(name):
                raise ValueError(f'{relative.as_posix()} requires {name}; rebuild this module with static MSVC runtime (/MT or /MTd)')
            candidates = (relative.parent / name, Path(name))
            found = next((item for item in candidates if (source / item).is_file()), None)
            if found is not None:
                local.append(found.as_posix())
                queued.append(found)
            elif name.startswith(('api-ms-win-', 'ext-ms-win-')) or (
                    name[:-4] in WINDOWS_DLLS and (system_directory / name).is_file()):
                system.append(name)
            else:
                raise ValueError(f'{relative.as_posix()} requires missing {name}; it is neither bundled nor a Windows system DLL')
        modules[relative.as_posix()] = {'bundled': local, 'windows': system}
        files.add(relative)
    if any(path.parts[0] == 'unigram-xray' for path in files):
        for name in NOTICES:
            path = Path('unigram-xray') / name
            if not (source / path).is_file() or not (source / path).resolve().is_relative_to(source):
                raise ValueError('Missing Xray notice: ' + path.as_posix())
            files.add(path)
    return files, {'architecture': hex(machine), 'modules': modules,
                   'system_requirement': 'Windows 10 build 19041 or later, or Windows 11, matching the application architecture; Windows system DLLs/API sets remain OS components.',
                   'scope': 'Native static and delay imports, explicit Unigram CPU/Xray modules; no external MSVC or .NET runtime. The offline Setup additionally installs WebView2; model weights are downloaded in the app. Hardware drivers remain OS components.'}


def digest(path):
    value = hashlib.sha256()
    with Path(path).open('rb') as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b''):
            value.update(chunk)
    return value.hexdigest()


def package(source, output, system_directory=None, webview2_runtime=None):
    source, output = Path(source).resolve(), Path(output).resolve()
    if output.suffix.lower() != '.zip':
        raise ValueError('Output must be a ZIP archive')
    files, report = audit(source, system_directory)
    payload = {name: source / name for name in files}
    if webview2_runtime is not None:
        runtime = webview2_runtime.resolve()
        browser = runtime / 'msedgewebview2.exe'
        if PortableExecutable(browser).machine != int(report['architecture'], 16):
            raise ValueError('Bundled WebView2 architecture must match Unigram.exe')
        for path in runtime.rglob('*'):
            if path.is_symlink() or not path.resolve().is_relative_to(runtime):
                raise ValueError('Unexpected link inside the WebView2 runtime')
            if path.is_file():
                payload[Path('WebView2') / path.relative_to(runtime)] = path
        report['webview2'] = 'Bundled Microsoft Fixed Version fallback for systems without an installed runtime'
    report['files'] = {name.as_posix(): {'sha256': digest(path), 'bytes': path.stat().st_size}
                       for name, path in sorted(payload.items())}
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='unigram-portable-', dir=output.parent) as temporary:
        archive = Path(temporary) / 'package.zip'
        with zipfile.ZipFile(archive, 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=6, strict_timestamps=False) as bundle:
            for relative, path in sorted(payload.items()):
                bundle.write(path, 'Unigram/' + relative.as_posix())
            bundle.writestr('Unigram/dependencies.json', json.dumps(report, ensure_ascii=False, indent=2) + '\n')
        for relative, path in payload.items():
            if digest(path) != report['files'][relative.as_posix()]['sha256']:
                raise ValueError('Build output changed while packaging: ' + relative.as_posix())
        os.replace(archive, output)
    print(f'Portable archive: {output} ({output.stat().st_size} bytes); {len(payload)} files')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', required=True, type=Path)
    parser.add_argument('--output', type=Path)
    parser.add_argument('--webview2-runtime', type=Path)
    parser.add_argument('--audit-only', action='store_true')
    args = parser.parse_args()
    try:
        if args.audit_only:
            files, report = audit(args.source)
            print(json.dumps(report, indent=2))
            print(f'PASS: {len(files)} bundled files; no external MSVC runtime DLLs')
        elif args.output:
            package(args.source, args.output, webview2_runtime=args.webview2_runtime)
        else:
            parser.error('--output is required unless --audit-only is set')
    except (ValueError, OSError, struct.error) as failure:
        raise SystemExit('PORTABLE CHECK FAILED: ' + str(failure))


if __name__ == '__main__':
    main()
