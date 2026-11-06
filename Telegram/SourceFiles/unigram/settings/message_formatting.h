#pragma once

#include "iv/iv_rich_page.h"

namespace Unigram::MessageFormatting {

[[nodiscard]] std::optional<Iv::RichPage> ParseMarkdown(
	not_null<Main::Session*> session,
	const TextWithTags &text);
[[nodiscard]] TextWithEntities ToSimple(const Iv::RichPage &page);
[[nodiscard]] std::optional<TextWithEntities> ToSimple(const Iv::RichPage &page, int lengthLimit);
[[nodiscard]] std::optional<Iv::RichPage> ToOrdinary(const Iv::RichPage &page);

} // namespace Unigram::MessageFormatting
