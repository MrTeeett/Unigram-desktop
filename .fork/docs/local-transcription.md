# Local speech transcription

## Telegram TinyASR

In Unigram Settings → Chats → Transcription service, choose **Telegram TinyASR (offline)**.
Open **Transcription models** to manage speech languages in Telegram's speech settings.
Download the required languages while connected. Language availability depends on the
Telegram account and the client’s speech catalog. Audio must also be on the device.

The explicit TinyASR option runs the Telegram recognizer locally. If a language,
model or message is unavailable, the client does not retry through cloud transcription.
The provider selection and downloaded files stay on this device. Choose **Local (offline)**
for the separate Whisper and GGUF model list. Changing services keeps downloaded files.

To verify, download a language and a voice message, disconnect, open the transcript,
cancel an in-progress request and retry. Repeat with a round video and a missing
language. Check that the missing language prompts for setup or fails locally.

## Russian model additions — 2026-10-14

Both clients now offer Parakeet TDT 0.6B v3 (Q4_K_M and Q8_0), Nemotron 3.5
ASR 0.6B (Q4_K_M), Whisper Small (GGUF Q8_0), and Whisper Large v3 Turbo
(GGUF Q8_0). All five support Russian, require a 64-bit client, and accept
up to five minutes of audio. All existing model identifiers and files remain supported.
Open Unigram Settings → Chats → Transcription service → Local (offline), then
download/select a model in Transcription models.

The main 64-bit choices are Parakeet Q8 (first, explicitly recommended),
Parakeet Q4 (smaller download), Whisper Turbo GGUF Q8 (accuracy) and the original
Whisper Turbo Q5 (beam/Flash Attention compatibility). Tiny, Base, Small,
Nemotron and Whisper Small GGUF are excluded from this main list. Previously
selected, installed or partially downloaded models remain in Other models;
selection and model files are never migrated or deleted automatically.
Both clients consume this architecture-specific policy from the shared catalog.

The additional engine is transcribe.cpp 0.4.0, pinned to
`f1dcd15858c4bbba87ca97862b4e448b2cf15b8f`. It is built from static dependencies
inside a separate `unigram_gguf` shared library that exports the three adapter
functions and `unigram_gguf_cpu_profile()` diagnostics. Its GGML symbols remain private to avoid collisions with the existing
Whisper/GGML runtime. The canonical C adapter and CMake helper live in
`nx-shared/native/transcription`; the shared catalog generator mirrors them
into both clients. Each model has its own immutable URL, byte size and SHA-256.
Model license texts and attribution are in `.fork/transcription/model-licenses`.

The GGUF runtime inherits the parent CMake configuration for both single- and
multi-configuration generators, including the MSVC runtime library selection.
Unigram uses the static /MTd Debug or /MT Release runtime in the GGUF DLL as in the
application; rebuilding removes the need for external MSVC runtime DLLs.
See [Windows portable packaging](windows-portable.md) for the build script and
recursive dependency checks. Debug keeps its inference optimizations;
Release, RelWithDebInfo and MinSizeRel use their normal compiler flags. Library
outputs are separated by configuration, including import libraries on Windows.
From the workspace root, `make desktop BUILD_TYPE=Release` selects Release for
the app, `tg_owt` and native modules; `BUILD_TYPE=Debug` selects Debug.

These five additions and the existing Whisper models run on CPU only. The thread and unload settings apply to both engines.
Parakeet/Nemotron use their own decoders; Whisper beam-search and Flash Attention
controls apply to the existing Whisper models. For GGUF Whisper, Fast disables
temperature retries; Balanced and Thorough currently use the engine's same
default greedy decoder. The model screen identifies which engine supports these controls.
Inference cancellation reaches the CPU compute backend as well as the public
session callback; both callbacks are cleared before returning, including errors.
Model initialization can still delay cancellation until allocation/loading ends.

Android uses the same MediaCodec decoder and JNI entry points; Desktop uses the
same FFmpeg decoder and serial worker. Existing model caching, account/media
restrictions, offline behavior and proxy/download policy continue to apply.
32-bit builds use a stub for the unavailable additional engine; the main
choices are Whisper Base (recommended) and Small.

Windows x64 and ARM64 require `unigram_gguf.dll` alongside `Telegram.exe`.
The DLL comes from the same build as the executable. The Windows build target
restores it even when the executable does not need relinking; CI artifacts,
the installer, portable ZIP, update payload and AppX packaging include it.
Moving just the executable produces the Windows missing-DLL startup error.
The 32-bit stub does not require this DLL.

The Windows x64/ARM64 executable uses `/DEPENDENTLOADFLAG:0xA00`, allowing
its own directory and System32 for imported DLLs. The toolkit's default
`0x800` searches only System32 and rejects the bundled runtime even when
the DLL is beside the executable. Other toolkit targets retain that default;
the current directory and PATH are excluded. After building or unpacking,
check both packaging and the executable's search flags:

```powershell
python -B .fork/tests/check_windows_runtime.py out-qt6/Debug
```

See [Microsoft's linker documentation](https://learn.microsoft.com/en-us/cpp/build/reference/dependentloadflag).

Measured results and complete transcripts:
[2026-10-14 benchmark report](https://github.com/MrTeeett/Progect-NX-Shared/blob/main/docs/local-transcription-benchmarks-2026-10-14.md).

The notes below describe the original port and its regression checklist.


## Windows verification — 2026-10-14

The Windows Qt6 Debug build was checked with the production FFmpeg decoder and
Whisper path on an OGG speech recording, including native cancellation. The local
build used the existing AVX2 CPU profile, six threads, balanced recognition and
Flash Attention off. The distribution default remains the portable CPU profile.

Pending transcription now shows downloading, verification, audio preparation,
model loading and recognition stages with elapsed time. A media download that
stops reporting progress for 90 seconds returns a retryable download error.
MSVC Debug inference kernels explicitly enable inlining with `/Ob2`.

The port notes below record the original handoff. Current build resource budgets
follow the applicable `AGENTS.md` instructions.

Source implementation added on 2026-09-24. The user will build both clients;
no compilation or client runtime checks were run during this port.

Open Unigram Settings → Chats → Transcription service → Local Whisper (offline).
Open Transcription models, explicitly download and select a model, then tap
the native transcription button on a voice or round video message. Missing
message media is downloaded through Telegram's native downloader and transcribed
automatically after completion, with the button pending throughout both stages.
Errors leave the same button available for retry. Cancellation requests a stop
and detaches download observers; shared media downloads remain available
to playback and other views. Model installation remains an explicit settings action.
Media above the native in-memory cache limit uses the account's temporary
directory and normal document location tracking, without a save dialog.
Tap again to cancel. The language accepts `auto` or a Whisper code (`ru`, `en`).
Telegram remains the default provider. Local errors never trigger a cloud request.

The transcription settings include **Unload model from memory**: immediately
(the default), or after 1, 5, 15 or 30 idle minutes. A nonzero interval reuses one
native context per process. The deadline runs from the last completed
transcription and responds to settings changes without restarting idle time.
Inference and background release run on one serial worker queue. Operation tokens
prevent an old account's timer from freeing a newer operation's context.
Errors, cancellation, model/provider changes, deletion and session destruction
release the context after active inference exits. Model files remain on disk.

Desktop verifies each model's full SHA-256 once per process and retains the
successful verification independently of the loaded inference context. Later
voice messages still open the model and check its exact size, native file
identity, modification time and change time. An unchanged file skips both the
full read and the verification stage, including with immediate model unloading.
Changing or replacing the file invalidates verification and the loaded context;
restarting Unigram also requires a fresh full check. Filesystems without the required
native metadata retain the full check for each request. Cancellation or a file
change during hashing cannot establish a reusable verification. Completed
downloads still undergo the mandatory full checksum check before installation.

After rebuilding, compare two voice messages with the same selected model and
immediate unloading: only the first should show verification. Repeat with model
retention enabled, then delete/download the model and check that verification
returns. A same-size file edit or replacement with a preserved modification
time must also force verification; an invalid checksum keeps the existing
error and deletion behavior. Cancel the initial check and retry: the retry must
verify fully. Source changes alone do not establish the resulting wall time.

Desktop uses the vendored Whisper library, native FFmpeg loader and the encrypted media cache or downloaded file. Text remains in Api::Transcribes memory for the session. Models are stored under tdata/unigram-transcription/models. Selected SOCKS5/HTTP or system proxy settings are respected; unsupported proxies fail without a direct fallback.

The donor snapshot is NagramX-Privacy-dev, compared against
c67c50df153a6a07ac42190f4c32a8fc23268b8c; exact source hashes and revision match
flags are in `.fork/donor-transcription.json`. The donor runtime base is
whisper.cpp v1.9.3 (371b5a7561823ab2bb32142d2751e35e7534727b), including its
RAII allocation-failure patch. GPL-3.0 donor text is retained at
`.fork/translation/COPYING`; runtime MIT notices are in the vendored tree.

The recorded Unigram patch `.fork/transcription/whisper-cancellation.patch` adds
per-call GGML abort callbacks, including language detection, and cancellation
checks during mel preparation. Callbacks are cleared on every return/exception
so a cached context never keeps an expired cancellation token. The patch also
preserves caller ownership on KV-cache allocation failure. Donor source and
patch hashes are recorded separately; the runtime manifest covers patched files.

The desktop CMake wrapper raises the imported policy floor to at least 3.10
on CMake 4. This addresses the user's configure failure caused by Whisper's
3.5 policy version with deprecation errors enabled. The override is local to
the dependency function and preserves a higher caller-supplied floor; vendored
files and global warning settings are unchanged. Reconfiguration has not been
run by the agent; confirmation remains with the user's next build.

The media-download subscription uses this checkout's `rpl::on_next` API;
the unsupported `rpl::start_with_next` call from the earlier patch was removed.

Whisper and GGML are optimized in Debug too (`-O3`, or `/O2` with MSVC).
Previously the generated Debug commands had no optimization, including the
CPU kernels, causing very slow inference even with a small model. The override
is scoped to the dependency function; Debug symbols and ABI are retained.
MSVC runtime checks and inlining-disable flags are removed for that dependency.
Telegram's own Debug flags are unchanged.
The user confirmed fast desktop inference even with Large v3 Turbo after the
AVX2/thread optimization; no independent timing benchmark was run by the agent.

CPU compilation is controlled by `UNIGRAM_WHISPER_CPU_PROFILE`: `auto` (the new
Desktop default), `portable`, or `avx2`. The workspace Makefile also defaults to
`WHISPER_CPU_PROFILE=auto`; its runner forwards that value unchanged, overriding
an old cached fixed profile. Both Debug and Release use runtime selection.

On x86 Desktop, `auto` compiles a portable main executable and portable GGUF
library, plus isolated AVX2 modules for both engines. Before loading a module,
Unigram checks SSE4.2, BMI2, AVX, AVX2, FMA, F16C, XSAVE/OSXSAVE and OS-enabled XMM/YMM
state. A supported machine uses the accelerated module; older CPUs/OSes and
missing, invalid or incompatible modules use the built-in portable runtime.
Selection happens once per engine/process, so model allocation, inference and
release always use the same implementation. Modules stay loaded for the process
lifetime. Models are shared unchanged and are never duplicated for CPU profiles.

The loader accepts only named siblings of its own module/executable, using an
absolute canonical path; it never searches the current directory or PATH.
Windows module dependencies are restricted to the DLL directory and System32.
Whisper exposes one versioned function table and GGUF only its C adapter API;
each module hides its GGML implementation to prevent cross-version collisions.
Both Whisper variants disable GPU backends and run on CPU.

The build copies all required runtime libraries even if Telegram does not need
relinking, and Linux installation / Linux and Windows CI artifacts / Linux archive and
update payload / Windows
installer, portable, updater and AppX packaging include the accelerated modules.
On x64 Windows these are `unigram_gguf_avx2.dll` and `unigram_whisper_avx2.dll`; on Linux
`libunigram_gguf_avx2.so` and `libunigram_whisper_avx2.so`; Intel macOS uses `.dylib`
siblings inside the application bundle. Preserve these libraries when copying
the application. ARM, universal macOS and 32-bit builds keep their existing
architecture baseline; they do not receive x86 AVX2 modules. Android keeps its
existing per-ABI CPU configuration, including the 32-bit GGUF stub.

Explicit `portable` and `avx2` builds remain available for diagnostics. A fixed
AVX2 build requires those instructions on every machine running it. A local
`${CMAKE_BINARY_DIR}/unigram-whisper.local.cmake` may override the default; an explicit
cache/Makefile value takes precedence. AVX-512, AMX and native-host tuning remain
disabled. `auto` does not select optimizations from the build machine's CPU.

For diagnosis, `UNIGRAM_INFERENCE_FORCE_PORTABLE=1` disables accelerated module
loading without rebuilding. Startup/inference diagnostics show the selected
`Unigram Whisper CPU profile` and `Unigram GGUF CPU profile`. Run the shared
`python3 -B ../nx-shared/tools/check_cpu_dispatch.py` under a verified 4 GiB
cgroup with one worker to exercise CPU/OS masks, automatic selection, fallback,
module path isolation, configuration switching and installed bundles.

On 16 October 2026, the same 44.953-second audio and Whisper Large v3 Turbo
GGUF Q8_0 model were measured through the production `unigram_gguf` adapter on the
i5-10400. With six threads, Russian, balanced quality and a verified 4 GiB
cgroup (swap disabled), inference took 25.330 seconds in the existing AVX2 Debug
library, 108.784 seconds in portable Release, and 18.607 seconds after rebuilding
Release with AVX2. Model loading was excluded. With runtime CPU selection, a fresh production-module test on the same audio
automatically selected AVX2 and took 23.565 seconds (1.142 seconds model loading,
excluded from inference). Both engines also passed forced portable and installed
bundle checks. These are individual local runs,
not a cross-platform benchmark. Switching AVX2 → portable → AVX2 in an existing
build now explicitly updates all six GGML CPU flags rather than retaining old
ON values in the child CMake cache.

The shared catalog is `../nx-shared/catalogs/local-transcription.v1.json`.
Models use an immutable Hugging Face revision, exact byte sizes and SHA-256.
Downloads support pause/resume/delete, HTTPS host allowlists, five redirects
and checksum verification before installation. Network authorization uses the
existing ModelDownload policy with explicit user consent and a pinned manifest;
`integrityVerified` denotes the pinned catalog at request time, while downloaded
bytes are verified separately before installation. Pure policy evaluation does
not opt users into logging allowed requests in Connection Ledger.

By default one inference per process uses 1–6 CPU threads, leaving at least
one logical CPU free when more than one is available. Manual limits are configurable. Encoded input is capped at
128 MiB; Tiny/Base permit 30 minutes on 64-bit or 10 on 32-bit, Small 15/5,
and Large v3 Turbo 5 minutes on 64-bit only. Recognition uses CPU only; inference never starts external processes. These are input limits, not a hard application RAM guarantee.
Model hashing, model-file reads, mel preparation, inference and decoding check
cancellation. Native allocations can delay the stop until they return; the UI shows Cancelling until the
worker has stopped and released its context, then Cancelled. A tap during this
wait requests a fresh attempt on the same serial queue, without a busy error.
Per-attempt generations prevent old stop acknowledgements from clearing the
new attempt, including repeated cancel/retry clicks and account changes.
At the first quit-state transition (tray Quit, Ctrl+Q or system shutdown), all
session transcribers receive cancellation before windows/accounts are destroyed.
New work is refused after this transition, and queued work observes its cancelled
token. Context release stays on the serial worker; no thread is forcibly killed.
The model screen shows a progress bar, downloaded/total bytes, percentage,
transfer speed and estimated remaining time (h:mm:ss). Speed is the average
for the current transfer, excluding previously downloaded bytes on resume.
Estimation starts after one second; after five seconds without data, the screen
shows a waiting state instead of an outdated ETA. Connecting, pausing and
checksum verification have separate statuses. Paused downloads retain their
byte count and progress. Native transcription pending indicators are shown.
TTL/view-once and other ineligible messages retain their native restrictions.

## Static checks

```sh
python3 -B .fork/tests/check_local_transcription.py
python3 -B ../nx-shared/tools/unigram_transcription.py --check
python3 -B ../nx-shared/tools/unigram_chats.py --check
```

These check source registration, vendor hashes, generated catalogs and hook
budgets only. They do not prove that the decoder, JNI or Qt code compiles or runs.
Compilation requires the verified OS-level process-tree memory budget and
parallelism specified by the current AGENTS.md/user instructions. Build and
device checks for the additions above are recorded in the benchmark report.

## Manual acceptance after the user builds

- Confirm the Debug compile commands for Whisper and GGML C/C++ sources include
  optimization, then time the same 12-second recording with Tiny, first with a
  cold model and again before its idle timeout. Verify cancellation still works.
- On the i5-10400 local AVX2 build, repeat the same recording with Base and Small
  and compare against the portable build. Test auto/fixed recognition language,
  cancellation and quit; confirm the six-worker limit. A portable build must
  omit AVX/FMA/F16C/BMI2 requirements; validate it separately on an older CPU.
- Quit through the tray during model reads, automatic language detection and
  inference, including queued retries and multiple accounts. Verify CPU activity
  stops and the process exits. Repeat with a cached model and then without any
  transcription; merely hiding the window must retain normal tray behavior.
- Install Base, pause/resume, change model, delete installed and partial files;
  cover insufficient space, corrupt hashes, interrupted downloads and proxy failure.
- Transcribe Russian/English voice and round video with auto/fixed language;
  repeat offline, without Premium, and after reopening a chat with cached audio.
- Cancel, retry an error, start another message/account, log out or close the
  window while pending; late results must not reach another account/message.
- Disable media auto-download and transcribe an undownloaded voice/round video
  with one tap. Repeat with an existing download, a failed/cancelled download,
  a partial cache entry, an input above 10 MiB, and immediate cancel/retry;
  stale callbacks must not affect the new operation.
- Exercise empty/corrupt/oversized/long audio, unsupported 32-bit models and TTL
  messages. Ensure local failure never initiates Telegram/cloud transcription.
- Verify immediate/one-minute unloading, reuse before expiry, a fresh interval
  after another message, and interval changes while idle/busy. Check model
  replacement/deletion and logout; an older account's timer must not evict the
  context used by a newer operation in another account.
- Start a voice/round-video transcription, tap to cancel, and immediately retry.
  Repeat cancel/retry before the first stop is acknowledged. Check cancellation
  during hashing, initialization, inference and message download: the latest
  attempt must finish, with no stale busy error, cancellation text or result.

Full workspace handoff: `../docs/LOCAL_TRANSCRIPTION_PORT.md` from the repository root.
External cloud recognizers remain deferred as P6-CHAT-002.

## Inference settings

Unigram Settings → Chats → Voice transcription exposes these controls for local Whisper:

- Recognition uses **CPU only**. The former device selector is hidden, and stored
  device preferences are ignored.
- **CPU threads**: the slider offers Auto and 1–16, capped by available logical
  processors. Dragging changes the pending value; Save applies it once and Cancel
  leaves the saved value unchanged. Auto retains the previous per-platform limit
  (desktop 6, Android 4, leaving one logical processor free when possible).
  This bounds recognition workers, not all application threads or RAM.
- **Recognition mode**: Fast uses greedy decoding without temperature retries;
  Balanced retains greedy decoding with Whisper's existing retry defaults;
  Thorough uses beam search with five candidates and best-of-five retries.
  Thorough may improve difficult passages but can be substantially slower.
- **Save memory (Flash Attention)**: off by default; changes the actual attention
  kernels on CPU. Speed and memory savings depend on hardware/model.

Values are captured once per transcription; changes do not mutate a running
operation. Cached contexts are reused only when model and attention mode match. Model/idle settings and cancellation retain their existing behavior.
Changing CPU threads or decoding quality does not require reloading weights.

## CPU build and validation

The application wrappers force CPU on and GPU backends off. There is no Vulkan
build selector. The frozen vendor tree and historical Vulkan patch are retained
for provenance; they do not enable GPU recognition in Unigram.

Regression acceptance: compare Auto and manual thread limits, Save and Cancel,
change attention with a warm model, cancel and quit during recognition, and
check that a previously stored GPU preference still runs on CPU. Host checks
cover controller state and source contracts; inference, thermals and drawing
still require testing on the target device.

## User-reported acceptance (2026-09-24)

The user confirmed that the implementation and added recognition settings work
and requested committing the changes. Earlier desktop feedback confirmed fast
recognition with the largest offered model after CPU optimization. This records
user testing; the agent performed source/catalog checks without running builds.
The detailed hardware checks above remain a manual regression checklist.

После исправлений от 6 октября 2026 загрузка только для распознавания не создаёт
plaintext-копию медиа: Desktop получает данные в память, Android использует
отдельную зашифрованную загрузку и MediaDataSource. Временные файлы Android
удаляются при завершении/отмене. Ранее явно скачанные пользователем файлы
продолжают использоваться. Подробности и границы проверки:
[защита профиля](device-profile.md).

## Android-style voice loading indicator

Ordinary voice messages use the Android transcription outline: the same Material
segment timing (7200 ms cycle), 250 ms easing and scaled 1.5-pixel stroke, with
the matching shimmer across the waveform. Local recognition with no text keeps
the transcript collapsed until text or an error is available. Playback waveform,
theme colors, native icons and reduced-motion settings remain supported. The
loading clock stops immediately when recognition ends; the finite fade drives
the remaining repaints even if the message is offscreen.

After rebuilding, check light/dark themes and display scaling, slow scrolling
during Parakeet/GigaAM recognition, cancel/error/retry, playback while recognizing,
leaving the chat before completion and reopening the result. Reduced motion
must show a static indicator. Final transcript translation and premium/trial
controls still need to work; round-video and summary controls retain their
native animation. This visual/runtime acceptance has not been run on a new build.
