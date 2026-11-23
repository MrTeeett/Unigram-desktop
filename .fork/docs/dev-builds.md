# Desktop dev builds

The Unigram Desktop dev workflow builds Release binaries on pushes to `main`
and `test`. It updates `dev` from `main` and `dev-test` from `test` once both
platform builds pass. The workflow needs the repository secrets
`TELEGRAM_APP_ID` and `TELEGRAM_APP_HASH`.

- Windows x64 uses a portable ZIP. Extract the full archive and run
  `Unigram.exe`. It includes the native transcription and Xray libraries and
  Microsoft WebView2 Fixed Version as a fallback for mini apps. Windows 10
  build 19041 or newer provides the system DLLs.
- Linux x64 has a portable archive and a Flatpak. The archive includes the
  transcription and Xray libraries, and uses the Linux desktop's system
  libraries, including WebKitGTK for mini apps. The Flatpak fetches the GNOME
  runtime, including WebKitGTK, through Flatpak.

Unigram downloads speech model weights when you choose a model in the app.
The release notes link the exact source revision and the package checksums.

The default builders use GitHub's Visual Studio 2026 Windows image with
CMake 4.4.5 and Ubuntu 24.04 with Telegram's Rocky Linux 8 build container.
The Linux workflow builds libXray from its pinned source in that container
to match the portable package's glibc baseline. A repository variable
`UNIGRAM_WINDOWS_RUNNER` or `UNIGRAM_LINUX_RUNNER` can select a larger runner for
dependency preparation and linking.
