#!/usr/bin/env python3
"""Check transcription packaging/provenance without invoking a compiler."""
from pathlib import Path
import hashlib
import json
import re
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]
WORKSPACE = ROOT.parent
PLATFORM = json.loads((ROOT / '.fork/upstream.json').read_text())['platform']


def require(condition, message):
    if not condition:
        raise SystemExit(message)


def read(path):
    return (ROOT / path).read_text()


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


provenance = json.loads(read('.fork/donor-transcription.json'))
runtime = provenance['runtime']
manifest = ROOT / runtime['hashes']
require(sha(manifest) == runtime['hashesSha256'], 'Changed runtime manifest')
recorded = set()
for line in manifest.read_text().splitlines():
    expected, name = line.split('  ', 1)
    path = ROOT / name
    require(path.is_relative_to(ROOT / runtime['path']) and '..' not in path.parts,
            'Unsafe runtime manifest path')
    require(name not in recorded and path.is_file() and not path.is_symlink(),
            'Duplicate or missing runtime source: ' + name)
    require(sha(path) == expected, 'Modified donor runtime: ' + name)
    recorded.add(name)
actual = {p.relative_to(ROOT).as_posix() for p in (ROOT / runtime['path']).rglob('*') if p.is_file()}
require(actual == recorded, 'Runtime manifest does not cover the vendor tree')
require(runtime['commit'] in read(runtime['provenance']), 'Runtime pin differs from UPSTREAM.md')
require((ROOT / runtime['path'] / 'LICENSE').is_file(), 'Missing MIT license')
patches = runtime.get('localPatches', [])
with tempfile.TemporaryDirectory(prefix='nx-whisper-patch-check-') as directory:
    staged = Path(directory)
    for patch in patches:
        artifact = ROOT / patch['path']
        require(sha(artifact) == patch['sha256'], 'Changed runtime patch')
        for name in re.findall(r'^--- a/(.+)$', artifact.read_text(), re.M):
            require(not Path(name).is_absolute() and '..' not in Path(name).parts,
                    'Unsafe runtime patch path')
            source = ROOT / runtime['path'] / name
            require(source.relative_to(ROOT).as_posix() in recorded, 'Unrecorded patch source')
            target = staged / name
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(source.read_bytes())
    # Patches form an ordered stack; reverse them only in temporary copies.
    for patch in reversed(patches):
        checked = subprocess.run(['git', 'apply', '--reverse', str(ROOT / patch['path'])],
                                 cwd=staged, capture_output=True, text=True)
        require(checked.returncode == 0, 'Runtime patch does not match sources: ' + checked.stderr)
require(sha(ROOT / provenance['generatedPath']) == provenance['generatedSha256'], 'Changed generated model catalog')
catalog_path = WORKSPACE / 'nx-shared/catalogs/local-transcription.v1.json'
if catalog_path.is_file():
    require(sha(catalog_path) == provenance['catalogSha256'], 'Stale shared catalog provenance')
    catalog = json.loads(catalog_path.read_text())
    require(catalog['runtimeCommit'] == runtime['commit'], 'Runtime commit mismatch')
    require(catalog['modelRevision'] == provenance['modelRevision'], 'Model revision mismatch')

if PLATFORM == 'android':
    package = 'TMessagesProj/src/main/java/org/nx/android/transcription/'
    native = read(package + 'LocalWhisperNative.java')
    jni = read('TMessagesProj/jni/whisper_jni.cpp')
    methods = set(re.findall(r'\bnative\s+\w+\s+(\w+)\(', native))
    exported = set(re.findall(r'Java_org_nx_android_transcription_LocalWhisperNative_(\w+)\(', jni))
    require(methods and methods == exported, 'JNI entry points do not match the Java native class')
    require('"nx_whisper"' in native, 'Java loads the wrong native target')
    require("'nx_whisper'" in read('TMessagesProj/build.gradle'), 'Native target missing from APK library build')
    require('LocalWhisperNative' in read('.fork/transcription/consumer-rules.pro'), 'JNI class is not retained by R8')
    require("consumerProguardFiles rootProject.file('.fork/transcription/consumer-rules.pro')" in read('TMessagesProj/build.gradle'), 'R8 rules not connected')
    require('nx_whisper.cmake' in read('TMessagesProj/jni/CMakeLists.txt'), 'Native build include missing')
    native_build = read('TMessagesProj/jni/nx_whisper.cmake')
    require('add_library(nx_whisper SHARED whisper_jni.cpp)' in native_build, 'JNI shared library not registered')
    require('max-page-size=16384' in native_build, 'Android 16 KiB page configuration missing')
    resources = {}
    for locale in ('values', 'values-ru-rRU'):
        values = ET.fromstring(read('TMessagesProj/src/main/res/' + locale + '/nx_transcription.xml'))
        names = [node.attrib['name'] for node in values]
        require(len(names) == len(set(names)), 'Duplicate transcription resource')
        resources[locale] = set(names)
    require(resources['values'] == resources['values-ru-rRU'], 'Transcription locales differ')
    used = set()
    for path in (ROOT / package).glob('*.java'):
        used.update(re.findall(r'R\.string\.(LocalTranscription\w+)', path.read_text()))
    require(used <= resources['values'], 'Missing Android transcription resources')
    worker = read(package + 'LocalWhisperTranscriber.java')
    require(not any(word in worker for word in ('okhttp', 'HttpURLConnection', 'sendRequest(')),
            'Inference worker contains a network transport')
else:
    native_build = read('Telegram/cmake/nx_whisper.cmake')
    require('nx_whisper.cmake' in read('Telegram/cmake/nx.cmake'), 'Whisper CMake include missing')
    require('target_link_libraries(Telegram PRIVATE whisper)' in native_build, 'Whisper not linked into desktop')
    cmake = read('Telegram/cmake/nx.cmake')
    for path in (ROOT / 'Telegram/SourceFiles/nx/transcription').iterdir():
        require(path.relative_to(ROOT / 'Telegram/SourceFiles').as_posix() in cmake,
                'Unregistered transcription translation unit: ' + path.name)
    worker = read('Telegram/SourceFiles/nx/transcription/local_transcriber.cpp')
    require('cache().get(document->cacheKey()' in worker, 'Downloaded audio in the local cache is not handled')
    require(not any(word in worker for word in ('QNetwork', 'MTPmessages_', 'QProcess')),
            'Inference worker contains a network transport or external process')

require('GGML_NATIVE' in native_build and 'GGML_BACKEND_DL' in native_build
        and 'set(${option} OFF)' in native_build, 'Portable CPU configuration missing')

# Use the existing policy parser when run in the NX workspace. Git commands
# below only read diffs; they never configure or compile either client.
checker = WORKSPACE / 'nx-release/tools/upstream_touch_budget.py'
if checker.is_file():
    sys.path.insert(0, str(checker.parent))
    import upstream_touch_budget as policy
    hooks = policy._validate_hooks(policy.parse_yaml_subset(read('.fork/hooks.yml').encode()), PLATFORM)
    by_id = {hook['id']: hook for hook in hooks}
    owned = set()
    for path in (ROOT / '.fork/features').glob('*.yml'):
        feature = policy._validate_feature(policy.parse_yaml_subset(path.read_bytes()), str(path), PLATFORM)
        require(not (owned & set(feature['owned_paths'])), 'Duplicate feature ownership')
        owned.update(feature['owned_paths'])
        for name in feature['owned_paths']:
            require((ROOT / name).is_file(), 'Missing declared source: ' + name)
        for hook_id in feature['hooks']:
            require(hook_id in by_id and feature['id'] in by_id[hook_id]['features'], 'Unrelated feature hook')
    upstream = json.loads(read('.fork/upstream.json'))['integrated']['commit']
    for hook in hooks:
        if 'local-transcription' not in hook['features']:
            continue
        diff = subprocess.check_output(['git', '-C', str(ROOT), 'diff', '--no-ext-diff',
                                       '--no-textconv', '--diff-algorithm=myers', '--unified=0',
                                       upstream, '--', hook['path']], text=True)
        added = [line[1:] for line in diff.splitlines() if line.startswith('+') and not line.startswith('+++')]
        require(any(hook['anchor'] in line for line in added), 'Hook anchor absent: ' + hook['path'])
        require(len(added) <= hook['budget']['max_added_lines'], 'Added-line budget exceeded: ' + hook['path'])
        require(len(re.findall(r'^@@ ', diff, re.M)) <= hook['budget']['max_hunks'], 'Hunk budget exceeded: ' + hook['path'])
    require(recorded <= owned, 'Vendored runtime lacks feature ownership')

print(f'NX {PLATFORM}: transcription source checks passed; {len(recorded)} runtime files verified. No compilation performed.')
