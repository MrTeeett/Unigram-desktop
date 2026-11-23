#!/usr/bin/env bash
set -euo pipefail

export CONFIG=Release CMAKE_BUILD_PARALLEL_LEVEL=2 CARGO_BUILD_JOBS=2
# The image disables ccache, and the companion builds need the compiler paths.
export CC=gcc CXX=g++
: "${TELEGRAM_APP_ID:?Set TELEGRAM_APP_ID}"
: "${TELEGRAM_APP_HASH:?Set TELEGRAM_APP_HASH}"

bash Telegram/build/docker/centos_env/build.sh \
    -D CMAKE_CONFIGURATION_TYPES=Release \
    -D DESKTOP_APP_ENABLE_LTO=OFF \
    -D DESKTOP_APP_DISABLE_AUTOUPDATE=ON \
    -D TDESKTOP_API_TEST=OFF \
    -D "UNIGRAM_XRAY_LIBRARY=$PWD/out/libxray-rocky8/libXray.so" \
    -D "TDESKTOP_API_ID=$TELEGRAM_APP_ID" \
    -D "TDESKTOP_API_HASH=$TELEGRAM_APP_HASH"

out=out/Release
bundle=linux-portable/Unigram
mkdir -p "$bundle" release-packages
install -m 755 "$out/Unigram" "$bundle/Unigram"
install -m 644 "$out"/libunigram_gguf{,_avx2}.so "$out"/libunigram_whisper_avx2.so "$bundle/"
cp -r "$out/unigram-xray" "$bundle/"
install -m 644 LICENSE "$bundle/LICENSE"

for binary in "$bundle/Unigram" "$bundle"/*.so "$bundle/unigram-xray/libXray.so"; do
    dependencies="$(ldd "$binary")"
    if grep -q 'not found' <<< "$dependencies"; then
        echo "$dependencies" >&2
        exit 1
    fi
done
tar -C linux-portable -cJf release-packages/Unigram-Linux-x64.tar.xz Unigram
