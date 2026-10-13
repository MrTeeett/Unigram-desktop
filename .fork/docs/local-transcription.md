# Local Whisper transcription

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

Open NX Settings → Chats → Transcription service → Local Whisper (offline).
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

Desktop uses the vendored Whisper library, native FFmpeg loader and the encrypted media cache or downloaded file. Text remains in Api::Transcribes memory for the session. Models are stored under tdata/nx-transcription/models. Selected SOCKS5/HTTP or system proxy settings are respected; unsupported proxies fail without a direct fallback.

The donor snapshot is NagramX-Privacy-dev, compared against
c67c50df153a6a07ac42190f4c32a8fc23268b8c; exact source hashes and revision match
flags are in `.fork/donor-transcription.json`. The donor runtime base is
whisper.cpp v1.9.3 (371b5a7561823ab2bb32142d2751e35e7534727b), including its
RAII allocation-failure patch. GPL-3.0 donor text is retained at
`.fork/translation/COPYING`; runtime MIT notices are in the vendored tree.

The recorded NX patch `.fork/transcription/whisper-cancellation.patch` adds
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

CPU compilation is controlled by `NX_WHISPER_CPU_PROFILE`: `portable` (the
default, without optional x86 SIMD requirements) or `avx2` (AVX2, AVX, FMA,
F16C, SSE4.2 and BMI2). This is a build-time choice, not runtime dispatch.
An AVX2 binary must only run on CPUs/OSes supporting these instructions.
ARM and universal macOS builds reject that profile. AVX-512, AMX, native host
tuning and dynamic backend modules stay disabled in either profile.
For a local build, `${CMAKE_BINARY_DIR}/nx-whisper.local.cmake` may set
`nx_whisper_default_cpu_profile`; an explicit cached `NX_WHISPER_CPU_PROFILE`
takes precedence. The current workspace's `out/nx-whisper.local.cmake` selects
AVX2 for the inspected i5-10400. New build directories default to portable.
The next user build will reconfigure automatically after the wrapper change;
look for `NX Whisper CPU profile: avx2` and `-mavx2 -mfma -mf16c` in GGML flags.
Do not distribute that local binary as a portable build. Reconfigure with
`-DNX_WHISPER_CPU_PROFILE=portable` when a portable binary is needed.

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
and Large v3 Turbo 5 minutes on 64-bit only. GPU is optional through Vulkan; inference never starts external processes. These are input limits, not a hard application RAM guarantee.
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
python3 -B ../nx-shared/tools/nx_transcription.py --check
python3 -B ../nx-shared/tools/nx_chats.py --check
```

These check source registration, vendor hashes, generated catalogs and hook
budgets only. They do not prove that the decoder, JNI or Qt code compiles or runs.
Any future compilation requires a verified OS-level process-tree memory limit
of at most 4 GiB and one job; the user has requested no builds in this session.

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

NX Settings → Chats → Voice transcription exposes these controls for local Whisper:

- **Recognition device**: CPU (default), Auto (GPU when available, CPU fallback
  during model initialization), GPU (requires an active hardware backend).
  A CPU-only build explains the limitation and omits the explicit GPU option.
  Missing/incompatible drivers produce a local error in explicit GPU mode;
  the app does not silently present CPU inference as GPU inference.
- **CPU threads**: Auto retains the previous per-platform limit (desktop 6,
  Android 4, leaving one logical processor free when possible); manual 1–16 is
  capped by available logical processors. This bounds Whisper CPU workers,
  including CPU stages in GPU mode, not all Telegram/driver threads or RAM.
- **Recognition mode**: Fast uses greedy decoding without temperature retries;
  Balanced retains greedy decoding with Whisper's existing retry defaults;
  Thorough uses beam search with five candidates and best-of-five retries.
  Thorough may improve difficult passages but can be substantially slower.
- **Save memory (Flash Attention)**: off by default; changes the actual attention
  kernels on CPU/GPU. Speed and memory savings depend on hardware/model.

Values are captured once per transcription; changes do not mutate a running
operation. Cached contexts are reused only when model, device mode and attention
mode match. Model/idle settings and cancellation retain their existing behavior.
Changing CPU threads or decoding quality does not require reloading weights.

## Optional Vulkan build support

Both wrappers accept `NX_WHISPER_VULKAN=AUTO` (default), `ON` (required) or `OFF`.
AUTO probes host Vulkan-Hpp headers, `glslc`, and the `SPIRV-Headers` CMake package;
missing dependencies leave the CPU build usable. ON fails clearly when any are
missing. `VULKAN_SDK` is supported. No dependencies are downloaded by the build.
Vulkan headers are staged separately during Android cross-compilation so host
libc headers never enter the target include search path. Android keeps minSdk 21.

On Fedora, install build prerequisites before the next configure/build:

```sh
sudo dnf install vulkan-headers glslc spirv-headers-devel
```

Package sources: [Vulkan headers](https://packages.fedoraproject.org/pkgs/vulkan-headers/vulkan-headers/),
[glslc](https://packages.fedoraproject.org/pkgs/shaderc/glslc/),
[SPIR-V headers](https://packages.fedoraproject.org/pkgs/spirv-headers/spirv-headers-devel/).
Vulkan is discovered again on CMake regeneration; `NX Whisper Vulkan backend: ON`
confirms inclusion. If already configured while the dependencies were absent,
reconfigure before rebuilding to refresh the AUTO probe. Runtime also needs a
hardware Vulkan 1.2 GPU/driver supporting GGML's required capabilities. Choosing
GPU is not a promise of better speed, particularly on integrated graphics.

The recorded `.fork/transcription/whisper-vulkan.patch` follows the cancellation
patch. It uses Vulkan-Hpp's dynamic loader instead of a mandatory Vulkan link,
so CPU mode remains loadable where Vulkan is absent (including older Android).
The loader has process lifetime to outlive cached model/backend destruction.
The added `whisper_ctx_uses_gpu()` checks actual context backends for strict GPU
mode. Shader compiler children and the host generator build are serialized;
outer build parallelism still controls how many shader rules run together.

Validation for these settings used catalog tests, provenance/source checks and
12 isolated CMake `-P` cases with dependency/target commands stubbed out. No
project configuration, compiler, shader compiler, build or on-device inference
was run. Manual acceptance: compare CPU/Auto/GPU; test missing Vulkan and GPU
allocation failure; change device/attention with a warm model; compare 1/Auto/12
threads; cancel and quit during GPU work; verify CPU mode on pre-Vulkan Android.

## User-reported acceptance (2026-09-24)

The user confirmed that the implementation and added recognition settings work
and requested committing the changes. Earlier desktop feedback confirmed fast
recognition with the largest offered model after CPU optimization. This records
user testing; the agent performed source/catalog checks without running builds.
The detailed hardware/backend matrix above remains a manual regression checklist.

После исправлений от 6 октября 2026 загрузка только для распознавания не создаёт
plaintext-копию медиа: Desktop получает данные в память, Android использует
отдельную зашифрованную загрузку и MediaDataSource. Временные файлы Android
удаляются при завершении/отмене. Ранее явно скачанные пользователем файлы
продолжают использоваться. Подробности и границы проверки:
[защита профиля](device-profile.md).
