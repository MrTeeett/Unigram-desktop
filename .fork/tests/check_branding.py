"""Check the platform icon set and theme mask coverage without compiling."""
from pathlib import Path
import runpy
import re
import struct
import xml.etree.ElementTree as E

ROOT = Path(__file__).resolve().parents[2]
png_blue = runpy.run_path(str(Path(__file__).with_name('check_cloud_icons.py')))['png_blue']
art = ROOT / 'Telegram/Resources/art'
for side in (16, 32, 48, 64, 128, 256, 512):
    for suffix, scale in (('', 1), ('@2x', 2)):
        data = (art / f'icon{side}{suffix}.png').read_bytes()
        assert data[:8] == b'\x89PNG\r\n\x1a\n'
        assert struct.unpack_from('>II', data, 16) == (side * scale,) * 2
ico = (art / 'icon256.ico').read_bytes()
assert struct.unpack_from('<HH', ico) == (0, 1)
sizes = {ico[6 + 16 * i] or 256 for i in range(struct.unpack_from('<H', ico, 4)[0])}
assert {16, 24, 32, 48, 64, 128, 256} <= sizes
for stem in ('ghost', 'unigram'):
    for suffix, scale in (('', 1), ('@2x', 2), ('@3x', 3)):
        width, height, blue = png_blue(ROOT / f'Telegram/Resources/icons/unigram/{stem}{suffix}.png')
        assert (width, height) == (24 * scale,) * 2
        assert min(blue) == 0 and max(blue) >= 192
        assert 0 < sum(value > 0 for value in blue) < width * height * 0.65
for name in ('ghost', 'tray-outline', 'tray-filled'):
    tree = E.parse(ROOT / f'.fork/branding/{name}.svg')
    paths = list(tree.iter('{http://www.w3.org/2000/svg}path'))
    assert paths and all(p.get('fill') == 'currentColor' for p in paths)
assert 'AppName = "Unigram Desktop"' in (ROOT / 'Telegram/SourceFiles/core/version.h').read_text()
version = (ROOT / 'Telegram/SourceFiles/core/version.h').read_text()
installer = (ROOT / 'Telegram/build/setup.iss').read_text()
application_id = re.search(r'#define MyAppId "([^"]+)"', installer).group(1)
executable = re.search(r'#define MyAppExeName "([^"]+)"', installer).group(1)
updater = (ROOT / 'Telegram/SourceFiles/_other/updater_win.cpp').read_text()
startup = (ROOT / 'Telegram/SourceFiles/_other/startup_task_win.cpp').read_text()
assert '{' + application_id + '}' in version and '{' + application_id + '}_is1' in updater
assert executable in updater and executable in startup
assert 'Telegram.exe' not in updater and 'Telegram.exe' not in startup
assert 'AppFile = "' + Path(executable).stem + '"' in version
app = Path(executable).stem
for workflow in ('mac', 'mac_packaged'):
    script = (ROOT / f'.github/workflows/{workflow}.yml').read_text()
    assert f'mv {app}.app artifact/' in script and 'Telegram.app' not in script
snap = (ROOT / 'snap/snapcraft.yaml').read_text()
assert f'usr/bin/{app}"' in snap and f'{{{app},telegram-desktop}}' in snap
assert 'org.unigram.desktop.desktop' in snap and 'org.unigram.desktop.metainfo.xml' in snap
assert 'org.telegram.desktop' not in snap
assert 'git rev-parse --short HEAD' in snap and 'version="$version-$revision"' in snap
docker = (ROOT / '.github/workflows/docker.yml').read_text()
assert 'ghcr.io/${GITHUB_REPOSITORY,,}/centos_env:latest' in docker
assert 'L"Unigram LLC"' in updater
assert '#define MyAppShortName "Unigram"' in installer
assert 'DefaultDirName={userappdata}\\UnigramDesktop' in installer
assert not any('Telegram Desktop' in line for line in installer.splitlines()
               if line.startswith('Type: '))
manifest = E.parse(ROOT / 'Telegram/Resources/uwp/AppX/AppxManifest.xml')
task = next(manifest.iter('{http://schemas.microsoft.com/appx/manifest/desktop/windows10}StartupTask'))
assert task.get('TaskId') in (ROOT / 'Telegram/SourceFiles/platform/win/windows_autostart_task.cpp').read_text()
print('Unigram Desktop branding, theme masks and installer/updater/startup identity passed')

# These keys address existing data; branding must never rename them.
legacy_storage = {'Telegram/SourceFiles/unigram/settings/bot_sync.cpp': ['nx_settings_v1',
                                                        'nx_settings_v2',
                                                        'nx_settings_v3',
                                                        'nx-bot-sync-',
                                                        'nx-bot-sync-enabled-',
                                                        'nx-bot-sync-cleanup-v3-'],
 'Telegram/SourceFiles/unigram/proxy/xray.cpp': ['nx-xray-state-v1'],
 'Telegram/SourceFiles/unigram/settings/cloud_sync_settings.cpp': ['nx-cloud-sync-server-'],
 'Telegram/SourceFiles/unigram/settings/server_setup.cpp': ['nx-sync-ssh-host-'],
 'Telegram/SourceFiles/unigram/settings/server_sync.cpp': ['nx-sync-enabled-'],
 'Telegram/SourceFiles/unigram/settings/server_sync_pairing.cpp': ['nx-sync-pairing-cleanup-'],
 'Telegram/SourceFiles/unigram/translation/translation_settings.cpp': ['nx-nagram-translation']}
for name, keys in legacy_storage.items():
    source = (ROOT / name).read_text(encoding='utf-8')
    assert all('"' + key + '"' in source for key in keys), 'Changed durable data key: ' + name
print('Legacy settings, SSH pins, history and CloudStorage identifiers preserved')
