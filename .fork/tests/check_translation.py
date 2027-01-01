#!/usr/bin/env python3
"""Offline integration/provenance gate, separate from C++ fixtures and builds."""
import hashlib
import json
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[2]
def read(path):
    return (ROOT / path).read_text()
def require(condition, message):
    if not condition:
        raise SystemExit(message)

manifest = json.loads(read('.fork/donor-translation.json'))
header = read('Telegram/SourceFiles/unigram/contracts/unigram_nagram_translation.h')
require(hashlib.sha256(header.encode()).hexdigest() == manifest['generatedHeaderSha256'], 'donor contract hash drift')
catalog = json.loads(''.join(re.findall(r'R"unigram\((.*?)\)unigram"', header)))
require(catalog['sourceRevision'] == manifest['revision'], 'donor revision drift')
require([row['id'] for row in catalog['providers']] == [1,3,4,5,6,7,8,9,10], 'donor provider order drift')
require(catalog['settings']['translationProvider']['default'] == 1, 'Google donor default lost')
require(len(catalog['presets']) == 10, 'AI presets missing')
require(len(catalog['strings']) == 15, 'donor localization missing')

feature = read('.fork/features/translation.yml')
hooks = read('.fork/hooks.yml')
cmake = read('Telegram/cmake/unigram.cmake')
source = ROOT / 'Telegram/SourceFiles'
bar = (source / 'history/view/history_view_translate_bar.cpp').read_text()
disable = bar.split('if (history->translatedTo() && cloudGranted)', 1)[1].split('return;', 1)[0]
require(disable.index('translateTo({})') < disable.index('CancelDialogTranslation('),
        'Clear the active target before notifying automatic translation observers')
tracker = (source / 'history/view/history_view_translate_tracker.cpp').read_text()
skip = tracker.split('void TranslateTracker::trackSkipLanguages()', 1)[1].split('void TranslateTracker::trackTranslationDisabled()', 1)[0]
require(skip.index('stopAndRevert()') < skip.index('CancelDialogTranslation('),
        'An ignored language must not requeue its translation')
for path in (source / 'unigram/translation').glob('*'):
    if path.suffix in ['.h', '.cpp']:
        require(path.relative_to(ROOT).as_posix() in feature, f'unowned translator file: {path.name}')
        require(path.relative_to(source).as_posix() in cmake, f'uncompiled translator file: {path.name}')
for path in ['boxes/translate_box.cpp', 'history/history_item.cpp',
             'history/view/history_view_context_menu.cpp', 'history/view/history_view_translate_tracker.cpp',
             'history/view/media/history_view_poll.cpp', 'history/view/controls/history_view_compose_controls.cpp',
             'menu/menu_send.cpp', 'iv/iv_instance.cpp', 'iv/markdown/iv_markdown_controller.cpp']:
    require('Telegram/SourceFiles/' + path in hooks, f'unregistered translator surface: {path}')
settings = read('Telegram/SourceFiles/unigram/settings/translation_settings_box.cpp')
require('Section<Translator>' in settings, 'translator must have its own settings page')
require('AddTranslationSectionButton(builder)' in read('Telegram/SourceFiles/unigram/settings/unigram_settings.cpp'), 'missing translator entry')
require('standing-scope' not in settings and 'configure credential first' not in settings, 'old replacement UI remains')
cloud = read('Telegram/SourceFiles/unigram/translation/cloud_translate_provider.cpp')
for marker in ['ScopeRevision', 'Cancellations()', 'DisableAiOptionalParameters', 'TranslationHtml', 'QPointer']:
    require(marker in cloud, f'missing lifecycle/protocol integration: {marker}')
require('CurrentHistory[field]() == history' in read('Telegram/SourceFiles/unigram/translation/input_translation.cpp'), 'draft can cross dialogs')
require('leavePage' in read('Telegram/SourceFiles/iv/markdown/iv_markdown_controller.cpp'), 'article navigation cancellation missing')
print('Donor translation integration checks passed; run native fixtures and client build separately.')
