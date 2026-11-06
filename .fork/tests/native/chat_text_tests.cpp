#include "unigram/settings/chat_text.h"
#include <cstdio>
#include <cstdlib>
#include <limits>

namespace {
bool Enabled = true;

void Check(bool value, const char *message) {
	if (!value) {
		std::fprintf(stderr, "FAILED: %s\n", message);
		std::exit(1);
	}
}
} // namespace

bool Unigram::Chats::Bool(const QString &key) {
	Check(key == u"ZalgoFilter"_q, "filter reads its own preference");
	return Enabled;
}

EntityInText::EntityInText(
	EntityType type,
	int offset,
	int length,
	const QString &data)
: _type(type), _offset(offset), _length(length), _data(data) {
}

int main() {
	using Unigram::Chats::FilterZalgo;
	const auto ordinary = u"Cafe\u0301 — й 😀 a\u0301\u0302\u0303"_q;
	Check(FilterZalgo(ordinary) == ordinary, "ordinary accents remain intact");
	const auto input = TextWithEntities{
		u"😀A\u0301\u0302\u0303\u0304BC"_q,
		{
			{ EntityType::Bold, 2, 7 },
			{ EntityType::CustomEmoji, 0, 2, u"123"_q },
			{ EntityType::CustomUrl, 7, 2, u"https://example.test"_q },
			{ EntityType::Italic, 3, 4 },
		},
	};
	Enabled = false;
	const auto unchanged = FilterZalgo(input);
	Check(unchanged.text == input.text && unchanged.entities == input.entities,
		"disabled filter preserves text and entities");
	Enabled = true;
	const auto output = FilterZalgo(input);
	Check(output.text == u"😀ABC"_q, "excessive marks removed");
	Check(output.entities.size() == 3, "empty mark-only entity removed");
	Check(output.entities[0].offset() == 2 && output.entities[0].length() == 3,
		"overlapping bold range adjusted in UTF-16 units");
	Check(output.entities[1].offset() == 0 && output.entities[1].length() == 2
		&& output.entities[1].data() == u"123"_q, "custom emoji preserved");
	Check(output.entities[2].offset() == 3 && output.entities[2].length() == 2
		&& output.entities[2].data() == u"https://example.test"_q,
		"link moved while keeping its target");
	Check(FilterZalgo(u"A\U0001D185\U0001D185\U0001D185\U0001D185B"_q)
		== u"AB"_q, "supplementary-plane combining marks removed together");
	const auto longText = input.text + QString(2048, QChar('a'));
	Check(FilterZalgo(longText) == longText, "long message bound preserved");
	const auto malformed = FilterZalgo(TextWithEntities{
		input.text, {
			{ EntityType::Bold, 2, std::numeric_limits<int>::max() },
			{ EntityType::Italic, std::numeric_limits<int>::max(), 10 },
		},
	});
	Check(malformed.entities.size() == 1
		&& malformed.entities[0].offset() == 2
		&& malformed.entities[0].length() == 3, "invalid entity bounds cannot overflow");
	std::puts("Chat text/entity cases passed");
}
