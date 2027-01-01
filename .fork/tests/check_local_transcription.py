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
    data = path.read_bytes()
    binary = {'.png', '.jpg', '.jpeg', '.gif', '.ico', '.gz', '.bin', '.onnx', '.wav', '.ogg', '.mp3', '.mp4', '.ttf', '.otf', '.woff', '.pdf', '.zip', '.so', '.dll', '.a', '.lib', '.exe', '.npy', '.gguf'}
    if path.suffix not in binary and b"\0" not in data:
        try:
            data.decode('utf-8')
            data = data.replace(b"\r\n", b"\n")
        except UnicodeDecodeError:
            pass
    return hashlib.sha256(data).hexdigest()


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
with tempfile.TemporaryDirectory(prefix='unigram-whisper-patch-check-') as directory:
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
gguf_runtime = provenance['ggufRuntime']
gguf_manifest = ROOT / gguf_runtime['hashes']
require(sha(gguf_manifest) == gguf_runtime['hashesSha256'], 'Changed GGUF runtime manifest')
gguf_recorded = set()
for line in gguf_manifest.read_text().splitlines():
    expected, name = line.split('  ', 1)
    path = ROOT / name
    require(path.is_relative_to(ROOT / gguf_runtime['path']) and '..' not in path.parts,
            'Unsafe GGUF runtime manifest path')
    require(name not in gguf_recorded and path.is_file() and not path.is_symlink(),
            'Duplicate or missing GGUF runtime source: ' + name)
    require(sha(path) == expected, 'Modified GGUF runtime: ' + name)
    gguf_recorded.add(name)
gguf_actual = {p.relative_to(ROOT).as_posix()
               for p in (ROOT / gguf_runtime['path']).rglob('*') if p.is_file()}
require(gguf_actual == gguf_recorded, 'GGUF manifest does not cover the vendor tree')
require(gguf_runtime['commit'] in read(gguf_runtime['provenance']),
        'GGUF runtime pin differs from UNIGRAM_UPSTREAM.md')
require((ROOT / gguf_runtime['path'] / 'LICENSE').is_file(), 'Missing GGUF MIT license')
require((ROOT / '.fork/transcription/model-licenses/NOTICES.md').is_file(),
        'Missing model license notices')
gguf_build = read('.fork/transcription/gguf/build.cmake')
require('UNIGRAM_GGUF_ADAPTER_DIR' in read(gguf_runtime['path'] + '/CMakeLists.txt'),
        'Vendor entry point does not recognize the client adapter switch')
require('--exclude-libs,ALL' in gguf_build and 'exports.map' in gguf_build,
        'GGUF runtime must hide its private GGML symbols')
require('CMAKE_SIZEOF_VOID_P LESS 8' in read('.fork/transcription/unigram_gguf.cmake'),
        'GGUF runtime lacks a 32-bit guard')
require(sha(ROOT / provenance['generatedPath']) == provenance['generatedSha256'], 'Changed generated model catalog')
catalog_path = WORKSPACE / 'nx-shared/catalogs/local-transcription.v1.json'
if catalog_path.is_file():
    require(sha(catalog_path) == provenance['catalogSha256'], 'Stale shared catalog provenance')
    catalog = json.loads(catalog_path.read_text())
    require(catalog['runtimeCommit'] == runtime['commit'], 'Runtime commit mismatch')
    require(catalog['modelRevision'] == provenance['modelRevision'], 'Model revision mismatch')
    require(catalog['ggufRuntime']['commit'] == gguf_runtime['commit'], 'GGUF runtime commit mismatch')

if PLATFORM == 'android':
    package = 'TMessagesProj/src/main/java/org/unigram/android/transcription/'
    native = read(package + 'LocalWhisperNative.java')
    jni = read('TMessagesProj/jni/whisper_jni.cpp')
    methods = set(re.findall(r'\bnative\s+\w+\s+(\w+)\(', native))
    exported = set(re.findall(r'Java_org_unigram_android_transcription_LocalWhisperNative_(\w+)\(', jni))
    require(methods and methods == exported, 'JNI entry points do not match the Java native class')
    require('"unigram_whisper"' in native, 'Java loads the wrong native target')
    require("'unigram_whisper'" in read('TMessagesProj/build.gradle'), 'Native target missing from APK library build')
    require('LocalWhisperNative' in read('.fork/transcription/consumer-rules.pro'), 'JNI class is not retained by R8')
    require("consumerProguardFiles rootProject.file('.fork/transcription/consumer-rules.pro')" in read('TMessagesProj/build.gradle'), 'R8 rules not connected')
    require('unigram_whisper.cmake' in read('TMessagesProj/jni/CMakeLists.txt'), 'Native build include missing')
    native_build = read('TMessagesProj/jni/unigram_whisper.cmake')
    require('add_library(unigram_whisper SHARED whisper_jni.cpp)' in native_build, 'JNI shared library not registered')
    require('max-page-size=16384' in native_build, 'Android 16 KiB page configuration missing')
    resources = {}
    for locale in ('values', 'values-ru-rRU'):
        values = ET.fromstring(read('TMessagesProj/src/main/res/' + locale + '/unigram_transcription.xml'))
        names = [node.attrib['name'] for node in values]
        require(len(names) == len(set(names)), 'Duplicate transcription resource')
        resources[locale] = set(names)
    require(resources['values'] == resources['values-ru-rRU'], 'Transcription locales differ')
    used = set()
    for path in (ROOT / package).glob('*.java'):
        used.update(re.findall(r'R\.string\.(LocalTranscription\w+)', path.read_text()))
    require(used <= resources['values'], 'Missing Android transcription resources')
    telegram = 'TMessagesProj/src/main/java/org/telegram/'
    route = read(package + 'UnigramLocalTranscription.java')
    button = read(telegram + 'ui/Components/TranscribeButton.java')
    require('integer("TranscribeProvider") == 6' in route and 'provider == 5 || provider == 6' in route,
            'Local provider IDs changed')
    fallback = button.index('else if (UnigramLocalTranscription.tinyAsrSelected() || UnigramLocalTranscription.handles(')
    require(fallback < button.index('new TLMethod_messages_transcribeAudio()')
            and 'localFailed(messageObject)' in button[fallback:button.index('} else', fallback)],
            'Explicit local transcription must not fall through to a cloud request')
    require('final boolean share = !UnigramLocalTranscription.tinyAsrSelected()' in button
            and 'if (share && !UnigramLocalTranscription.offlineSelected())' in button,
            'Shared text must be disabled both at start and at publication')
    require('cancelRunOnUIThread(publish)' in button and 'localCancels.remove(key)' in button,
            'The delayed publication must be cancellable')
    require('messageObject.messageOwner.voiceTranscriptionLocal' in read(telegram + 'messenger/TranslateController.java'),
            'Exempt local transcripts from automatic chat translation')
    helper = read('TMessagesProj/src/main/java/org/unigram/android/translation/donor/helpers/MessageHelper.java')
    require('!messageObject.messageOwner.voiceTranscriptionLocal' in helper,
            'Local transcripts may not be used as translation context')
    failure = button.split('private static void localFailed(', 1)[1].split('}', 1)[0]
    require('clearPartialTranscription(messageObject)' in failure, 'Clear failed partial transcripts')
    dictation = read(telegram + 'ui/Dictation/DictationAsr.java')
    after_wait = dictation.split('DictationLid.awaitLoad(LID_WAIT_MS)', 1)[1].split('DictationLid.predictNow(', 1)[0]
    require('decoder.interrupt()' in dictation and 'cancelled.get()' in after_wait,
            'Do not identify a cancelled recording after waiting for TinyLID')
    require('if (n < 0) throw new java.io.IOException' in dictation
            and 'if (r < 0)' in read('TMessagesProj/jni/tinyasr_jni.c'),
            'Do not treat an Opus decoder error as end of audio')
    worker = read(package + 'LocalWhisperTranscriber.java')
    require(not any(word in worker for word in ('okhttp', 'HttpURLConnection', 'sendRequest(')),
            'Inference worker contains a network transport')
else:
    native_build = read('Telegram/cmake/unigram_whisper.cmake')
    require('unigram_whisper.cmake' in read('Telegram/cmake/unigram.cmake'), 'Whisper CMake include missing')
    require('target_link_libraries(Telegram PRIVATE whisper)' in native_build, 'Whisper not linked into desktop')
    require('aarch64-pc-windows-msvc' in native_build and 'clang-cl' in native_build
            and '${unigram_arm_compilers}' in native_build
            and '${unigram_arm_compilers}' in read('.fork/transcription/unigram_gguf.cmake'),
            'Both GGML builds on Windows ARM64 require clang-cl')
    runtime = read('.fork/transcription/runtime/CMakeLists.txt')
    require(runtime.index('if (UNIGRAM_WHISPER_ARM64)') < runtime.index('GGML_AVX2'),
            'ARM64 Whisper must skip x86 optimizations')
    cmake = read('Telegram/cmake/unigram.cmake')
    for path in (ROOT / 'Telegram/SourceFiles/unigram/transcription').iterdir():
        require(path.relative_to(ROOT / 'Telegram/SourceFiles').as_posix() in cmake,
                'Unregistered transcription translation unit: ' + path.name)
    transcribes = read('Telegram/SourceFiles/api/api_transcribes.cpp')
    tiny = transcribes.split('else if (Unigram::Transcription::TinyAsrEnabled()) {', 1)[1].split('} else', 1)[0]
    require('transcribeLocally(item)' in tiny and 'load(item)' not in tiny,
            'Explicit TinyASR must stay on the device')
    require('providerChanged' in transcribes and 'cancel()' in transcribes,
            'Switching engines must invalidate pending requests')
    require('voice.local || voice.unigram' in read('Telegram/SourceFiles/unigram/translation/message_translation.cpp'),
            'Exempt local transcripts from automatic chat translation')
    context = read('Telegram/SourceFiles/unigram/translation/message_translation.cpp').split('QString MessageContext(', 1)[1]
    require('LocalTranscript(item)' in context, 'Exclude local transcripts from translation context')
    worker = read('Telegram/SourceFiles/unigram/transcription/local_transcriber.cpp')
    require('cache().get(document->cacheKey()' in worker, 'Downloaded audio in the local cache is not handled')
    require(not any(word in worker for word in ('QNetwork', 'MTPmessages_', 'QProcess')),
            'Inference worker contains a network transport or external process')

require('LocalTranscriptionDevice' not in worker, 'Legacy device selection still controls local inference')
require('UNIGRAM_WHISPER_VULKAN' not in native_build, 'CPU-only builds must not expose a GPU selector')
if PLATFORM == 'android':
    require('params.use_gpu = false;' in jni and 'nativeGpuBuilt' not in native, 'Android inference must create CPU contexts')
else:
    require('contextParams.use_gpu = false;' in worker, 'Desktop inference must create CPU contexts')

require('GGML_NATIVE' in native_build and 'GGML_BACKEND_DL' in native_build
        and 'set(${option} OFF)' in native_build, 'Portable CPU configuration missing')
require('unigram_gguf' in native_build, 'GGUF adapter is not linked into the client')
print(f'Unigram {PLATFORM}: runtime/catalog/JNI source checks passed; '
      f'{len(recorded)} Whisper and {len(gguf_recorded)} GGUF files verified.', flush=True)

# Use the existing policy parser when run in the Unigram workspace. Git commands
# below only read diffs; they never configure or compile either client.
checker = WORKSPACE / 'nx-release/tools/upstream_touch_budget.py'
if checker.is_file():
    sys.path.insert(0, str(checker.parent))
    import upstream_touch_budget as policy
    hooks = policy._validate_hooks(policy.parse_yaml_subset(read('.fork/hooks.yml').encode()), PLATFORM)
    by_id = {hook['id']: hook for hook in hooks}
    owned = set()
    feature_paths = subprocess.check_output(
        ['git', 'ls-files', '--cached', '--others', '--exclude-standard', '-z', '--', '.fork/features/*.yml'],
        cwd=ROOT).decode('utf-8').split('\0')
    for name in sorted(set(filter(None, feature_paths))):
        path = ROOT / name
        if not path.is_file():
            continue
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
    require(gguf_recorded <= owned, 'Vendored GGUF runtime lacks feature ownership')

print(f'Unigram {PLATFORM}: transcription source checks passed; {len(recorded)} runtime files verified. No compilation performed.')
