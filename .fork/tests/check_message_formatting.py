#!/usr/bin/env python3
"""Check native editor targets and the formatter model in a configured tree."""
from pathlib import Path
import json
import os
import re
import shlex
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[2]
group = next(line[3:] for line in Path('/proc/self/cgroup').read_text().splitlines() if line.startswith('0::'))
control = Path('/sys/fs/cgroup') / group.lstrip('/')
limit = (control / 'memory.max').read_text().strip()
if limit == 'max' or not 0 < int(limit) <= 4294967296 or (control / 'memory.swap.max').read_text().strip() != '0':
    raise SystemExit('Run inside a verified MemoryMax <= 4 GiB / MemorySwapMax=0 cgroup.')


def compile_flags(relative, target, *, model=False):
    source = ROOT / 'Telegram/SourceFiles' / relative
    object_path = f'Telegram/CMakeFiles/{target}.dir/Debug/SourceFiles/{relative}.o'
    commands = subprocess.check_output(['ninja', '-f', 'build-Debug.ninja', '-t', 'commands', object_path], cwd=ROOT / 'out', text=True)
    command = next(shlex.split(line) for line in reversed(commands.splitlines()) if str(source) in shlex.split(line) and '-c' in shlex.split(line))
    flags = []
    index = 0
    while index < len(command):
        arg = command[index]
        if arg in ('-o', '-MF', '-MT', '-MQ'):
            index += 2
            continue
        if arg in ('-MD', '-MMD', '-c') or arg == str(source) or (model and arg.startswith('-DLANG_KEYS_SUBSET=')):
            index += 1
            continue
        flags.append(arg)
        index += 1
    return flags


environment = dict(os.environ, CCACHE_DISABLE='1')
memory_flags = ['-g0', '--param', 'ggc-min-expand=10', '--param', 'ggc-min-heapsize=32768']
targets = (
    ('iv/editor/iv_editor_widget.cpp', 'td_iv'),
    ('iv/editor/iv_editor_session.cpp', 'Telegram'),
)
for relative, target in (() if '--model-only' in sys.argv else targets):
    print(f'Checking {relative} with its {target} target flags', flush=True)
    result = subprocess.run(compile_flags(relative, target) + memory_flags + ['-fsyntax-only',
        str(ROOT / 'Telegram/SourceFiles' / relative)], cwd=ROOT / 'out', env=environment,
        text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if result.returncode:
        raise SystemExit(result.stdout[-12000:])
    print(f'PASS: {target} editor integration compiles', flush=True)

base = compile_flags('unigram/settings/message_formatting.cpp', 'Telegram', model=True)
with tempfile.TemporaryDirectory(prefix='unigram-message-format-') as directory:
    executable = Path(directory) / 'formatting'
    native = (ROOT / 'Telegram/SourceFiles/iv/iv_rich_page.cpp').read_text()

    def native_function(signature, source=native):
        start = source.index(signature)
        opening = source.index('{', start)
        end, depth = opening + 1, 1
        while depth:
            depth += (source[end] == '{') - (source[end] == '}')
            end += 1
        return source[start:end]

    native_text = (ROOT / 'Telegram/lib_ui/ui/text/text.cpp').read_text()
    fields = (ROOT / 'Telegram/lib_ui/ui/widgets/fields/input_field.cpp').read_text()
    (Path(directory) / 'native_simple_text.h').write_text(
        '#include "base/platform/base_platform_info.h"\nnamespace Ui::Text {\n'
        + '\n'.join(native_function('bool ' + name + '(QChar ch)', native_text)
                    for name in ('IsBad', 'IsSpace', 'IsTrimmed')) + '\n}\n'
        + 'namespace Iv { namespace { using Block = RichPage::Block; using BlockKind = RichPage::BlockKind;\n'
        + native_function('void AppendSimpleBlock(') + '\n}\n'
        + native_function('RichPage SplitTextIntoRichPage(TextWithEntities text)') + '\n}\n')
    (Path(directory) / 'native_input_tags.h').write_text(
        '#include "ui/widgets/fields/input_field.h"\n#include "base/qt/qt_common_adapters.h"\nnamespace Ui { namespace {\n'
        + '\n'.join(native_function('bool ' + name + '(QStringView link)', fields)
                    for name in ('IsValidMarkdownLink', 'IsCustomEmojiLink', 'IsCustomDateLink')) + '\n}\n'
        + '\n'.join(re.findall(r'^const QString InputField::[^\n]+;', fields, re.M)) + '\n'
        + '\n'.join(native_function(signature, fields) for signature in (
            'bool InputField::IsValidMarkdownLink(QStringView link)',
            'bool InputField::IsCustomEmojiLink(QStringView link)',
            'bool InputField::IsCustomDateLink(QStringView link)',
            'bool InputField::IsInstantViewEditorTag(QStringView tag)',
            'bool InputField::IsInstantViewAnchorLink(QStringView link)',
            'QString InputField::CustomEmojiEntityData(QStringView link)')) + '\n}\n')
    report = json.loads((ROOT.parent / 'nx-shared/vectors/message-report.v1.json').read_text())
    (Path(directory) / 'message_report.h').write_text(
        'inline const auto kReportMarkdown = u' + json.dumps(report['markdown'], ensure_ascii=False) + '_q;\n'
        + 'inline const auto kReportPlain = u' + json.dumps(report['plain'], ensure_ascii=False) + '_q;\n')
    flags = ['-g0', '-O0', '-ffunction-sections', '-fdata-sections', '--param', 'ggc-min-expand=10', '--param', 'ggc-min-heapsize=32768']
    libraries = shlex.split(subprocess.check_output(['pkg-config', '--libs', 'Qt6Core', 'Qt6Gui', 'Qt6Widgets'], text=True))
    result = subprocess.run(base + flags + ['-I' + directory, str(ROOT / '.fork/tests/native/message_formatting_tests.cpp'),
        str(ROOT / 'Telegram/SourceFiles/iv/editor/iv_editor_clipboard_import.cpp'),
        str(ROOT / 'Telegram/SourceFiles/iv/editor/iv_editor_text_entities.cpp'),
        str(ROOT / 'Telegram/lib_ui/ui/text/text_entity.cpp'),
        str(ROOT / 'Telegram/lib_ui/ui/text/text_utilities.cpp'), '-Wl,--gc-sections', '-o', str(executable), *libraries],
        cwd=ROOT / 'out', env=environment, text=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    if result.returncode:
        raise SystemExit(result.stdout[-12000:])
    subprocess.run([str(executable)], check=True)
