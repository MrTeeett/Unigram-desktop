#pragma once
#include "ui/text/text_entity.h"
namespace Unigram::Translation {
[[nodiscard]] QString TranslationHtml(const TextWithEntities &source);
[[nodiscard]] TextWithEntities TranslationEntities(const QString &html, const TextWithEntities &source);
} // namespace Unigram::Translation
