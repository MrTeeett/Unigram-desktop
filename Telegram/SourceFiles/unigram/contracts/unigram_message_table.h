#pragma once

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

namespace Unigram::Premium::MessageTable {

inline constexpr auto kColumns = 36;

inline bool FixedWidth(char16_t c) {
	return (c >= 0x20 && c <= 0x7e)
		|| (c >= 0xa0 && c <= 0x24f && c != 0xad)
		|| (c >= 0x370 && c <= 0x52f)
		|| (c >= 0x2010 && c <= 0x2027)
		|| (c >= 0x20a0 && c <= 0x20cf);
}

inline std::optional<std::u16string> Grid(
		const std::vector<std::vector<std::u16string>> &rows,
		bool header) {
	if (rows.empty() || rows.size() > 200) return std::nullopt;
	const auto count = rows.front().size();
	if (!count || count > 20 || rows.size() * count > 2000) return std::nullopt;
	auto widths = std::vector<std::size_t>(count, 1);
	for (const auto &row : rows) {
		if (row.size() != count) return std::nullopt;
		for (auto c = std::size_t(0); c < count; ++c) {
			const auto &text = row[c];
			if (text.size() > kColumns
				|| !std::all_of(text.begin(), text.end(), FixedWidth)) return std::nullopt;
			widths[c] = std::max(widths[c], text.size());
		}
	}
	auto total = 3 * (count - 1);
	for (const auto width : widths) total += width;
	if (total > kColumns) return std::nullopt;
	auto out = std::u16string();
	for (auto r = std::size_t(0); r < rows.size(); ++r) {
		if (r) out += u'\n';
		for (auto c = std::size_t(0); c < count; ++c) {
			if (c) out += u" | ";
			const auto &text = rows[r][c];
			out += text;
			if (c + 1 < count) out.append(widths[c] - text.size(), u' ');
		}
		if (!r && header) {
			out += u'\n';
			for (auto c = std::size_t(0); c < count; ++c) {
				if (c) out += u"-+-";
				out.append(widths[c], u'-');
			}
		}
	}
	return out;
}

} // namespace Unigram::Premium::MessageTable
