#pragma once
#include "ui/text/text_entity.h"
namespace Nx::Translation {
[[nodiscard]] QString TranslationHtml(const TextWithEntities &source);
[[nodiscard]] TextWithEntities TranslationEntities(const QString &html, const TextWithEntities &source);
} // namespace Nx::Translation
