<p align="center">
  <img src=".fork/branding/app.svg" width="112" height="112" alt="Unigram">
</p>
<h1 align="center">Unigram Desktop</h1>
<p align="center">An unofficial Telegram desktop client with translation, on-device transcription, and settings sync.</p>
<p align="center">
  <a href="https://github.com/MrTeeett/Unigram-desktop/releases">Releases</a> ·
  <a href="https://github.com/MrTeeett/Unigram-desktop/issues">Feedback</a> ·
  <a href="https://github.com/MrTeeett/Unigram-android">Android</a>
</p>

Unigram is in development. Published builds will appear on the Releases page.

## Features

- [Check for updates](.fork/docs/app-updates.md) automatically or on demand and choose stable releases or the dev branch in Unigram settings.
- Choose a translation service or configure an AI translation provider.
- [Transcribe voice messages on the device](.fork/docs/local-transcription.md) with Telegram TinyASR, Whisper or Parakeet.
- Hide the news feed under Unigram Settings → General → Hide news feed. You can still open individual channels.
- [Pair devices with a QR code](.fork/docs/settings-sync.md) and sync selected settings between Desktop and Android using your own server.
- [Use an embedded Xray proxy](.fork/docs/xray-proxy.md) for Telegram connections.

## Windows portable build

The portable x64 ZIP targets Windows 10 build 19041 or later and Windows 11. Extract the entire folder and run `Unigram.exe`. WebView2 is required for Mini Apps. Speech models are downloaded in the app.

## Build from source

```sh
git clone --recurse-submodules https://github.com/MrTeeett/Unigram-desktop.git
cd Unigram-desktop
```

Follow the [Windows build guide](docs/building-win.md) for the toolchain and library setup, using the Unigram checkout. Get your own [Telegram API credentials](https://core.telegram.org/api/obtaining_api_id) and set `TDESKTOP_API_ID` and `TDESKTOP_API_HASH` when configuring the build.

See [portable packaging](.fork/docs/windows-portable.md) for producing the Windows ZIP. The upstream [Linux](docs/building-linux.md) and [macOS](docs/building-mac.md) guides cover the toolchains for those platforms.

## Upstream and license

Based on [Telegram Desktop](https://github.com/telegramdesktop/tdesktop). The source is licensed under the GNU GPLv3 with the OpenSSL exception described in the [license](LICENSE). See the [Telegram API](https://core.telegram.org/api) and [MTProto documentation](https://core.telegram.org/mtproto).
