# whisper.cpp vendoring metadata

- Upstream: `https://github.com/ggml-org/whisper.cpp`
- Version: `v1.9.3`
- Commit: `371b5a7561823ab2bb32142d2751e35e7534727b`
- License: MIT (`LICENSE`)
- Vendored scope: core whisper/parakeet source tree, ggml, public headers, and CMake support; models, examples, tests, and samples are deliberately excluded.
- Local patches: `whisper_init_state()` uses RAII and catches allocation/backend exceptions so partially initialized state is freed and no C++ exception crosses the C API; its `size_t` log format is also portable on 32-bit ABIs.

Only the Whisper target is linked by NagramX. Model weights are not bundled in the APK. The application downloads only a user-selected model from a pinned official Hugging Face revision and verifies its SHA-256 before installation.

## NX cancellation patch (2026-09-24)

`src/whisper.cpp` additionally installs the per-call abort callback on GGML
backends, including automatic language detection, and checks cancellation while
computing the mel spectrogram. An RAII scope clears the callback before the
caller's cancellation token can expire. The KV-cache failure path leaves the
state owned by its caller, clears freed buffer pointers and frees temporary
ggml contexts on allocation failure.

The exact diff against the donor snapshot is recorded in the client's
`.fork/transcription/whisper-cancellation.patch`; its hash and the original source
hash are recorded in `.fork/donor-transcription.json`. The base revision above
is unchanged; runtime-files.sha256 covers the patched sources.

NX also carries `.fork/transcription/whisper-vulkan.patch`: optional Vulkan with
runtime loader discovery (no hard Vulkan shared-library dependency on Android
API 21 or CPU-only systems), an active GPU context query, and serialized shader
compiler children. Build dependencies are host Vulkan-Hpp, glslc and SPIRV-Headers.
