#!/usr/bin/env bash
set -euo pipefail

app=linux-flatpak
id=org.unigram.desktop
mkdir -p "$app/files/bin" "$app/files/share/applications" \
    "$app/files/share/metainfo" "$app/files/share/icons/hicolor/256x256/apps"
cp -r linux-portable/Unigram/. "$app/files/bin/"
sed 's/^DBusActivatable=true/DBusActivatable=false/' "lib/xdg/$id.desktop" > "$app/files/share/applications/$id.desktop"
install -m 644 "lib/xdg/$id.metainfo.xml" "$app/files/share/metainfo/$id.metainfo.xml"
install -m 644 Telegram/Resources/art/icon256.png "$app/files/share/icons/hicolor/256x256/apps/$id.png"
cat > "$app/metadata" <<'EOF'
[Application]
name=org.unigram.desktop
runtime=org.gnome.Platform/x86_64/50
sdk=org.gnome.Sdk/x86_64/50
command=Unigram
EOF
# The GNOME runtime supplies WebKitGTK as well as the desktop system libraries.
flatpak build-finish "$app" --command=Unigram --share=network --share=ipc \
    --socket=wayland --socket=fallback-x11 --socket=pulseaudio --device=dri \
    --talk-name=org.freedesktop.Notifications --talk-name=org.kde.StatusNotifierWatcher
# Validate our checked-in icon on builders without nested user namespaces.
flatpak build-export --disable-sandbox --arch=x86_64 flatpak-repo "$app" dev
flatpak build-bundle --arch=x86_64 --runtime-repo=https://flathub.org/repo/flathub.flatpakrepo \
    flatpak-repo release-packages/Unigram-Linux-x64.flatpak "$id" dev
