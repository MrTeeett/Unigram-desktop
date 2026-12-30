# Updating Unigram Desktop

**Settings → Unigram → Unigram updates** contains **Update**, **Check automatically** and **Development builds (dev)**. Stable is the default. The choice is local. Manual checks work with automatic checks off. Switching channels never installs an older build.

Standalone clients built with an independent signing root use the native updater and Telegram Desktop's normal schedule. An available signed update downloads automatically. Click **Update** once more when it shows **Restart**. The client verifies the signed TDUP envelope, target, channel, build number and trust manifest before unpacking.

Without Unigram update keys or when an external package manager owns installation, the client checks on opening a session and periodically while running. After confirmation it opens the matching archive in a browser for manual installation. A browser uses its own network settings. A native Flatpak portal manages its own channel when enabled.

## Prepare a standalone release

1. Set up a dedicated signing root outside the checkout. The public directory contains **root-public.pem**, a root-signed **manifest.min.json** and its binary Ed25519 **manifest.sig**. Use the existing [manifest and signing example](../../Telegram/build/canary_test_fixtures.sh) as a format reference. Create separate production keys and signing groups for **stable** and **beta**. Use current issue and expiration times, increment the manifest version on rotation, and keep the root private key offline. Never ship private keys or use the fixture keys. **beta** is the signed package channel for the **dev** branch.
2. Add the following CMake flags to the regular standalone build. Increment **UNIGRAM_BUILD** across both channels for every distribution, including builds based on the same Telegram version. Without this option, the client uses the upstream numeric version, currently 7006000. Keep the compile-time channel set to stable for both. The selected channel is a runtime preference.

~~~sh
-DDESKTOP_APP_DISABLE_AUTOUPDATE=OFF -DUNIGRAM_UPDATE_KEYS=/absolute/path/to/public -DUNIGRAM_BUILD=7006001
~~~

3. Build the client, Updater and Packer. Package only the release files, including all required native libraries. Preserve the platform code signatures. For Linux, stage the Unigram binary under the internal name **Telegram** next to **Updater**. The installer maps it to the running filename. Give Packer each top-level file or directory as its own path so it does not add a staging directory. From a separate release directory, a minimal Linux example is

~~~sh
Packer -path stage/Telegram -path stage/Updater -version 7006001 -channel stable -keys-loc /absolute/path/to/public -local-key /secure/stable.pem -local-key-id stable-release
~~~

For Windows x64, include **-target win64** and stage **Unigram.exe**, **Updater.exe** and the packaged dependencies. For Windows ARM use **-target winarm**. For macOS specify **-arch arm64** or **-arch x86_64** with the signed app bundle. Use a valid signing key ID from the selected group. For dev packages pass **-channel beta** and the corresponding key. The native package must fit the client's 256 MiB transfer limit.

4. Leave the generated file named **td-update-linux-x64-7006001** (or **td-update-linux-x64-7006001-beta** for dev) in the distribution directory. From the repository root, generate a JSON manifest for each platform and channel. Use the same build number as in CMake and Packer. Include a standalone archive for users upgrading from builds without native keys.

~~~sh
python3 .fork/tools/package_update.py dist --channel stable --target linux-x64 --version 7.6.1 --build 7006001 --portable Unigram-7006001.tar.xz
python3 .fork/tools/package_update.py dist --channel dev --target win-x64 --version 7.6.1 --build 7006002 --portable Unigram-7006002.zip
~~~

The tool validates the native package header against the requested target, build and channel. Packer and the installed client perform the signature checks. An archive alone works only with manual installation. Supported targets are **linux-x64**, **win-x86**, **win-x64**, **win-arm**, **mac-x64** and **mac-arm**.

## Publish the feed

| Channel | Location of the generated target JSON, e.g. linux-x64.json | Location of the package and optional archive |
| --- | --- | --- |
| Stable | Attach to the [latest public release](https://docs.github.com/en/repositories/releasing-projects-on-github/linking-to-releases) in MrTeeett/Unigram-desktop | Attach to the same release |
| Dev | Commit under **updates/** on branch **dev** | Attach to the prerelease tagged **dev** |
| Dev with **--storage branch** | Commit under **updates/** on branch **dev** | Commit beside the JSON if the files fit [GitHub limits](https://docs.github.com/en/repositories/working-with-files/managing-large-files/about-large-files-on-github) |

Use unique asset filenames. Publish the artifacts first and the JSON last. Keep the dev prerelease separate from the latest stable release. The clients send no GitHub credentials. A missing or private feed reports a manual check failure. The tool does not upload anything.

## Verify

Enable **TDESKTOP_BUILD_UPDATE_TESTS** for the native verification and unpacking tests. To test the GitHub feed parser independently on Linux with Qt 6 installed, run

~~~sh
out=$(mktemp -d)
c++ -std=c++20 -ITelegram/SourceFiles .fork/tests/update_feed.cpp -o "$out/check-feed" $(pkg-config --cflags --libs Qt6Core)
"$out/check-feed"
~~~

Before publishing, test installation on each target from a lower build, a wrong-channel package and a same-version fallback. Confirm that the client retains the profile and a newer dev installation ignores an older stable release.
