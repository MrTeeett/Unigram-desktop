# Windows portable build

Run from an initialized, configured Windows checkout:

```powershell
.\.fork\tools\build_windows_portable.cmd C:\Project\Telegramm\nx-desktop\out-qt6 Debug
```

The script initializes the installed MSVC x64 environment if needed, uses the
CMake executable recorded in the build cache, and builds `unigram_windows_portable`
with one worker. The target builds Telegram and its native modules, verifies
the GGUF/automatic CPU ABI and DLL search flags, audits dependencies, then writes
`Unigram-Debug-portable.zip` into that build directory. Release and RelWithDebInfo
are supported by supplying a separately configured matching build directory and
configuration. Existing workspace process/resource wrappers can wrap this CMD.
Compiler output/PDB locks require closing that checkout's running client first.

The shared GGUF ExternalProject inherits CMAKE_MSVC_RUNTIME_LIBRARY from its
parent. Standard Unigram Windows builds select /MTd for Debug and /MT for Release;
the baseline and automatic AVX2 variant both inherit it. Static CRT dependencies
must be rebuilt together. This removes the accidental MSVCP140D/VCRUNTIME140D/
ucrtbased dependency (and their release equivalents) from unigram_gguf.dll.
Setting the option on Telegram alone cannot change an external DLL already built.

The archive contains Unigram.exe, an available Updater.exe, recursively imported
application DLLs, explicit Xray and automatic CPU modules, Xray notices, and a
dependencies.json manifest with SHA256 and dependency edges. Both ordinary and
delay-load PE imports are inspected. Missing local modules, mixed architectures,
any imported MSVC runtime DLL and managed .NET modules fail packaging, even when that runtime happens
to be installed on the developer's computer. The ZIP is replaced atomically only
after validation and a source-file consistency check. Profiles, logs, caches and
PDB files are never collected. Send the ZIP and extract its Unigram directory intact.

Only known Windows system DLLs and API sets stay OS components; installing a
third-party DLL into the developer's System32 cannot make it pass the audit.
This is a portable folder,
not a single EXE: unigram_gguf.dll and unigram-xray/libXray.dll retain their separate module
boundaries in the same application process. WebView2 is installed by the offline
Setup below; the portable ZIP alone requires it to be already installed for
mini-apps. Hardware drivers are supplied by Windows. A check on the developer's OS does not prove startup
on every Windows release. Test the final archive on a designated clean supported
Windows 10/11 system separately; do not copy Microsoft debug runtime DLLs as a
deployment workaround.

## Offline Setup for a clean Windows installation

Use Windows 10 2004 (build 19041) or later, or Windows 11. The native application
does not require .NET, a Qt installation, Python, Java, PyTorch, CUDA, or a separate
Visual C++ Redistributable. Whisper is linked into the application; GGUF
Parakeet/Nemotron/Whisper use unigram_gguf.dll. With the default `auto` CPU profile,
the portable baseline and the isolated AVX2 DLLs are packaged together; runtime
CPU detection selects acceleration only when supported. Xray's libXray.dll and
its notices are included; a separate Xray or Go installation is unnecessary.

Model weights remain an explicit in-app download, checked against their pinned
size and SHA-256 before use. They are not libraries or automatically installed
with Setup. After the chosen weights are downloaded, local inference is offline.
Unigram's app-owned Xray configuration does not use geodata, TUN or file
certificates; those options cannot be imported through proxy subscriptions.

Download Microsoft's architecture-matched **Evergreen Standalone Installer**
(the full offline EXE, not the small online bootstrapper) from the
[official WebView2 page](https://developer.microsoft.com/en-us/microsoft-edge/webview2/).
Then run, from the repository root through the normal resource-limited build job:

```powershell
python -B .fork/tools/windows_installer.py --source out-qt6/Debug/native-ui --output out-qt6/Unigram-Debug-Setup.exe --compiler C:/path/to/ISCC.exe --webview2-installer C:/path/to/MicrosoftEdgeWebView2RuntimeInstallerX64.exe --debug
```

The builder checks the Microsoft signature and rejects the bootstrapper, copies
only the audited payload into temporary staging, verifies SHA-256 consistency,
and compiles the existing Inno Setup script. It embeds WebView2 and installs it
silently for the current user only when its documented registration is absent.
If installation does not establish that registration, Setup stops before
installing or launching Unigram. Installation needs no network download. WebView2
keeps Microsoft's normal update behavior and is retained when Unigram is removed.
See Microsoft's [distribution instructions](https://learn.microsoft.com/en-us/microsoft-edge/webview2/concepts/distribution).

`--debug` creates an unsigned test installer without an updater; it does not
turn a Debug client into a release build. Production builds retain signing and
require Updater.exe. `Telegram/build/build.bat` uses the same audited builder;
set `UnigramWebView2Installer` to the matching full Microsoft installer first.

PE checks and successful installer compilation do not replace a clean-machine
installation test, model inference, Xray connection, or mini-app runtime test.

For a read-only audit of an existing build:

```powershell
python .fork/tools/windows_portable.py --source out-qt6/Debug/native-ui --audit-only
```

References: [MSVC runtime options](https://learn.microsoft.com/en-us/cpp/build/reference/md-mt-ld-use-run-time-library),
[CMake runtime selection](https://cmake.org/cmake/help/latest/variable/CMAKE_MSVC_RUNTIME_LIBRARY.html).
