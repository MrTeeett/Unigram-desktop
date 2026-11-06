#pragma once

#include "unigram/settings/chat_settings.h"
#include "ui/text/text_entity.h"
#include <QtCore/QRegularExpression>

namespace Unigram::Chats {

[[nodiscard]] inline TextWithEntities FilterZalgo(TextWithEntities source) {
	if (!Bool(u"ZalgoFilter"_q) || source.text.size() < 4 || source.text.size() > 2048) return source;
	static const auto excessive = QRegularExpression(u"\\p{M}{4}"_q);
	static const auto marks = QRegularExpression(u"\\p{M}+"_q);
	if (!excessive.match(source.text).hasMatch()) return source;
	auto removed = std::vector<bool>(source.text.size(), false);
	for (auto matches = marks.globalMatch(source.text); matches.hasNext();) {
		const auto match = matches.next();
		std::fill(removed.begin() + match.capturedStart(), removed.begin() + match.capturedEnd(), true);
	}
	auto offsets = std::vector<int>(source.text.size() + 1);
	auto result = TextWithEntities();
	result.text.reserve(source.text.size());
	for (auto i = 0; i < source.text.size(); ++i) {
		if (!removed[i]) result.text += source.text[i];
		offsets[i + 1] = result.text.size();
	}
	for (const auto &entity : source.entities) {
		const auto start = std::clamp(entity.offset(), 0, int(source.text.size()));
		const auto end = int(std::clamp<qint64>(
			qint64(entity.offset()) + entity.length(),
			start,
			source.text.size()));
		if (offsets[end] > offsets[start]) {
			result.entities.emplace_back(entity.type(), offsets[start], offsets[end] - offsets[start], entity.data());
		}
	}
	return result;
}

[[nodiscard]] inline QString FilterZalgo(QString text) {
	return FilterZalgo(TextWithEntities{ std::move(text) }).text;
}

} // namespace Unigram::Chats
