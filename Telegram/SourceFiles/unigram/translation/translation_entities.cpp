#include "unigram/translation/translation_entities.h"
#include <QtGui/QTextDocument>
#include <QtGui/QTextBlock>
#include <QtGui/QTextFragment>
#include <set>

namespace Unigram::Translation {
namespace {
bool Protected(EntityType type) {
	switch (type) {
	case EntityType::Url:
	case EntityType::Email:
	case EntityType::Mention:
	case EntityType::MentionName:
	case EntityType::Hashtag:
	case EntityType::Cashtag:
	case EntityType::BotCommand:
	case EntityType::CustomEmoji:
	case EntityType::Code:
	case EntityType::Pre: return true;
	default: return false;
	}
}
QString Tag(EntityType type) {
	switch (type) {
	case EntityType::Bold: return u"b"_q;
	case EntityType::Italic: return u"i"_q;
	case EntityType::Underline: return u"u"_q;
	case EntityType::StrikeOut: return u"s"_q;
	case EntityType::Code:
	case EntityType::Pre: return u"code"_q;
	default: return {};
	}
}
} // namespace

QString TranslationHtml(const TextWithEntities &source) {
	auto boundaries = std::set<int>{ 0, int(source.text.size()) };
	for (const auto &entity : source.entities) {
		if (!entity.validForText(source.text.size())) continue;
		boundaries.insert(entity.offset());
		boundaries.insert(entity.offset() + entity.length());
	}
	auto result = QString();
	auto from = 0;
	for (const auto to : boundaries) {
		if (from == to) continue;
		auto ids = QStringList();
		auto tags = QString();
		auto close = QString();
		auto protect = false;
		for (auto i = 0; i < source.entities.size(); ++i) {
			const auto &entity = source.entities[i];
			if (!entity.validForText(source.text.size()) || entity.offset() > from || entity.offset() + entity.length() < to) continue;
			ids.push_back(QString::number(i));
			protect = protect || Protected(entity.type());
			const auto tag = Tag(entity.type());
			if (!tag.isEmpty()) { tags += '<' + tag + '>'; close.prepend(u"</"_q + tag + '>'); }
		}
		if (!ids.empty()) result += u"<a href=\"unigram-entities:%1\"%2>"_q.arg(ids.join(','))
			.arg(protect ? u" translate=\"no\""_q : QString());
		result += tags + source.text.mid(from, to - from).toHtmlEscaped().replace('\n', u"<br>"_q) + close;
		if (!ids.empty()) result += u"</a>"_q;
		from = to;
	}
	return result;
}

TextWithEntities TranslationEntities(const QString &html, const TextWithEntities &source) {
	if (source.entities.empty()) return { .text = html };
	auto document = QTextDocument();
	document.setHtml(u"<html><body style=\"white-space: pre-wrap\">"_q + html + u"</body></html>"_q);
	auto result = TextWithEntities{ .text = document.toPlainText() };
	for (auto block = document.begin(); block.isValid(); block = block.next()) {
		for (auto it = block.begin(); !it.atEnd(); ++it) {
			const auto fragment = it.fragment();
			if (!fragment.isValid()) continue;
			const auto format = fragment.charFormat();
			const auto add = [&](EntityType type, const QString &data = QString()) {
				result.entities.push_back(EntityInText(type, fragment.position(), fragment.length(), data));
			};
			const auto href = format.anchorHref();
			if (href.startsWith(u"nx-entities:"_q)) {
				for (const auto &id : href.mid(12).split(',')) {
					auto valid = false;
					const auto index = id.toInt(&valid);
					if (!valid || index < 0 || index >= source.entities.size()) continue;
					const auto &original = source.entities[index];
					if (!original.validForText(source.text.size())) continue;
					if (original.type() == EntityType::Url) {
						add(EntityType::CustomUrl, source.text.mid(original.offset(), original.length()));
					} else {
						add(original.type(), original.data());
					}
				}
			} else {
				if (format.fontWeight() >= QFont::Bold) add(EntityType::Bold);
				if (format.fontItalic()) add(EntityType::Italic);
				if (format.fontUnderline() && href.isEmpty()) add(EntityType::Underline);
				if (format.fontStrikeOut()) add(EntityType::StrikeOut);
				if (format.fontFixedPitch() || format.fontFamilies().toStringList().contains(u"monospace"_q)) add(EntityType::Code);
				if (!href.isEmpty()) add(EntityType::CustomUrl, href);
			}
		}
	}
	return result;
}
} // namespace Unigram::Translation
