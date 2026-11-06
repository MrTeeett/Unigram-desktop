#pragma once
#include "iv/iv_rich_page.h"
#include "lang/translate_provider.h"

namespace Unigram::Translation {
// Owns a copy of the document; URLs, media and structural metadata stay intact.
void TranslateRichPage(
	not_null<Ui::TranslateProvider*> provider,
	Ui::TranslateProviderRequest request,
	LanguageId to,
	std::shared_ptr<const Iv::RichPage> source,
	Fn<void(std::shared_ptr<const Iv::RichPage>)> done);
} // namespace Unigram::Translation
