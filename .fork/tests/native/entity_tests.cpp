#include "unigram/translation/translation_entities.h"
#include <QtGui/QGuiApplication>
#include <cstdio>
#include <cstdlib>

// The standalone fixture supplies the host data holder constructor; the codec,
// entity declarations, Qt HTML parser and UTF-16 indexing are production code.
EntityInText::EntityInText(EntityType type, int offset, int length, const QString &data)
: _type(type), _offset(offset), _length(length), _data(data) { }

void Check(bool value, const char *message) {
	if (!value) { std::fprintf(stderr, "FAILED: %s\n", message); std::exit(1); }
}
bool Covers(const TextWithEntities &result, EntityType type, int offset, const QString &data = {}) {
	for (const auto &entity : result.entities) {
		if (entity.type() == type && entity.offset() <= offset && entity.offset() + entity.length() > offset && entity.data() == data) return true;
	}
	return false;
}
int main(int argc, char **argv) {
	const auto app = QGuiApplication(argc, argv);
	const auto text = u"Hi 😀 привет\nhttps://example.test/x?a=1&b=2\nx < y"_q;
	const auto emoji = text.indexOf(u"😀"_q);
	const auto russian = text.indexOf(u"привет"_q);
	const auto url = text.indexOf(u"https"_q);
	const auto code = text.indexOf(u"x < y"_q);
	const auto source = TextWithEntities{ text, {
		{ EntityType::Bold, 0, int(text.size()) },
		{ EntityType::CustomEmoji, int(emoji), 2, u"123456"_q },
		{ EntityType::Spoiler, int(russian), 6 },
		{ EntityType::Url, int(url), int(code - url - 1) },
		{ EntityType::Pre, int(code), 5, u"python"_q },
	} };
	const auto html = Unigram::Translation::TranslationHtml(source);
	Check(html.contains(u"translate=\"no\""_q) && html.contains(u"&lt;"_q), "protected content and escaping");
	const auto result = Unigram::Translation::TranslationEntities(html, source);
	Check(result.text == text, "Unicode, whitespace and line-break roundtrip");
	Check(Covers(result, EntityType::CustomEmoji, emoji, u"123456"_q), "custom emoji identity and UTF-16 offsets");
	Check(Covers(result, EntityType::Spoiler, russian), "spoiler overlapping bold");
	Check(Covers(result, EntityType::Bold, russian), "outer bold overlapping spoiler");
	Check(Covers(result, EntityType::Pre, code, u"python"_q), "preformatted language retained");
	Check(Covers(result, EntityType::CustomUrl, url, text.mid(url, code - url - 1)), "original URL target retained");
	const auto translated = Unigram::Translation::TranslationEntities(QString(html).replace(u"Hi"_q, u"Hello"_q), source);
	Check(translated.text.startsWith(u"Hello 😀"_q), "translated text parsed");
	Check(Covers(translated, EntityType::CustomEmoji, emoji + 3, u"123456"_q), "entity positions follow changed translation length");
	for (const auto &entity : translated.entities) Check(entity.validForText(translated.text.size()), "all output entity ranges valid");
	const auto bad = Unigram::Translation::TranslationEntities(u"<a href=\"unigram-entities:9999\">hello</a>"_q, source);
	Check(bad.text == u"hello"_q && bad.entities.empty(), "unknown entity reference ignored");
	Check(Unigram::Translation::TranslationEntities(u"plain <literal> & text"_q, {}).text == u"plain <literal> & text"_q, "unformatted text stays literal");
	std::puts("Entity roundtrip fixtures passed");
}
