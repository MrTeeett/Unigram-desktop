#include "unigram/translation/rich_translation.h"

namespace Unigram::Translation {
namespace {
void Collect(std::vector<Iv::RichPage::Block> &blocks,
		std::vector<TextWithEntities*> &texts) {
	const auto add = [&](TextWithEntities &text) {
		if (!text.text.trimmed().isEmpty()) texts.push_back(&text);
	};
	for (auto &block : blocks) {
		if (block.kind != Iv::RichPage::BlockKind::Code
				&& block.kind != Iv::RichPage::BlockKind::Math) add(block.text.text);
		add(block.caption.text);
		Collect(block.blocks, texts);
		for (auto &item : block.listItems) {
			add(item.text.text);
			Collect(item.blocks, texts);
		}
		for (auto &row : block.tableRows) {
			for (auto &cell : row.cells) add(cell.text.text);
		}
		for (auto &button : block.buttons) add(button.text.text);
	}
}
} // namespace

void TranslateRichPage(not_null<Ui::TranslateProvider*> provider,
		Ui::TranslateProviderRequest request, LanguageId to,
		std::shared_ptr<const Iv::RichPage> source,
		Fn<void(std::shared_ptr<const Iv::RichPage>)> done) {
	if (!source) { done(nullptr); return; }
	struct State {
		std::shared_ptr<Iv::RichPage> page;
		std::vector<TextWithEntities*> texts;
		bool failed = false;
	};
	const auto state = std::make_shared<State>();
	state->page = std::make_shared<Iv::RichPage>(*source);
	Collect(state->page->blocks, state->texts);
	if (state->texts.empty()) { done(state->page); return; }
	auto requests = std::vector<Ui::TranslateProviderRequest>();
	for (const auto text : state->texts) {
		auto part = request;
		part.msgId = 0;
		part.text = *text;
		requests.push_back(std::move(part));
	}
	provider->requestBatch(std::move(requests), to,
		[=](int index, Ui::TranslateProviderResult result) {
			if (index < 0 || index >= state->texts.size() || !result.text
					|| result.error != Ui::TranslateProviderError::None) {
				state->failed = true;
			} else {
				*state->texts[index] = std::move(*result.text);
			}
		}, [=] {
			state->page->rtl = Iv::DetermineRichPageRtl(*state->page);
			done(state->failed ? nullptr : state->page);
		});
}
} // namespace Unigram::Translation
