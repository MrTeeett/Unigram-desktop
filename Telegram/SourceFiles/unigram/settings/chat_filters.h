#pragma once

#include "unigram/settings/general_settings.h"
#include "data/data_chat_filters.h"

namespace Unigram::General {

[[nodiscard]] inline bool HideAllChats(
		const std::vector<Data::ChatFilter> &filters) {
	return filters.size() > 1 && Bool(u"HideAllTab"_q);
}

[[nodiscard]] inline std::vector<Data::ChatFilter> VisibleChatFilters(
		const std::vector<Data::ChatFilter> &filters) {
	if (!HideAllChats(filters)) {
		return filters;
	}
	auto result = std::vector<Data::ChatFilter>();
	for (const auto &filter : filters) {
		if (filter.id()) result.push_back(filter);
	}
	return result;
}

inline void RestoreHiddenAllChats(
		std::vector<FilterId> &order,
		const std::vector<Data::ChatFilter> &filters) {
	if (!HideAllChats(filters)) return;
	for (auto i = 0; i != int(filters.size()); ++i) {
		if (!filters[i].id()) {
			order.insert(begin(order) + std::min(i, int(order.size())), FilterId(0));
			return;
		}
	}
}

} // namespace Unigram::General
