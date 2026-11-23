#!/usr/bin/env bash
set -euo pipefail

# Build the pinned cgo library against the same glibc as Unigram.
destination="$PWD/out/libxray-rocky8/libXray.so"
build_dir=$(mktemp -d)
trap 'rm -rf -- "$build_dir"' EXIT

go_archive="$build_dir/go.tar.gz"
wget -nv -O "$go_archive" https://go.dev/dl/go1.27.1.linux-amd64.tar.gz
printf '%s  %s\n' 63d339f0da5ab53635a56f2490a7984dfe12dfcff22ad749f63edaf590168445 "$go_archive" | sha256sum -c -
tar -xzf "$go_archive" -C "$build_dir"

git clone --quiet --depth=1 --branch v26.10.10 https://github.com/XTLS/libXray.git "$build_dir/libXray"
if [[ $(git -C "$build_dir/libXray" rev-parse HEAD) != c0cc8d4a86d32e71e2b4e9e6377723597a069a3d ]]; then
    echo 'Unexpected libXray v26.10.10 revision.' >&2
    exit 1
fi

(
    cd "$build_dir/libXray"
    export GOPATH="$build_dir/gopath" GOCACHE="$build_dir/go-cache" GOTOOLCHAIN=local
    export CGO_ENABLED=1 CC=gcc CXX=g++
    "$build_dir/go/bin/go" build -mod=readonly -modcacherw -trimpath -ldflags '-s -w' \
        -buildmode=c-shared -o "$build_dir/libXray.so" ./cgo_bridge
)

if ! dependencies=$(ldd "$build_dir/libXray.so") || grep -q 'not found' <<< "$dependencies"; then
    printf '%s\n' "$dependencies" >&2
    exit 1
fi
install -D -m 644 "$build_dir/libXray.so" "$destination"
