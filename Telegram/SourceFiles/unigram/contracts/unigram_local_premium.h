#pragma once

#include <array>
#include <charconv>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace Unigram::Premium::Contract {

inline constexpr auto kFieldId = std::string_view("premium.State");
inline constexpr auto kBadge = 1;
inline constexpr auto kStatus = 2;
inline constexpr auto kColors = 4;
inline constexpr auto kAnimatedAvatars = 8;
inline constexpr auto kEditor = 16;
inline constexpr auto kAiEditor = 32;
inline constexpr auto kHideSponsored = 64;
inline constexpr auto kAutoConvert = 128;
inline constexpr auto kAll = 255;
inline constexpr auto kDefaultFlags = 63;
inline constexpr auto kMaxBytes = 256;

struct Config {
	bool enabled = false;
	int flags = kDefaultFlags;
	int64_t emojiId = 0;
	int until = 0;
	int nameColor = -1;
	int profileColor = -1;
	int64_t replyEmojiId = 0;
	int64_t profileEmojiId = 0;

	[[nodiscard]] bool has(int flag) const {
		return (flags & flag) && ((flag & (kEditor | kAiEditor | kAutoConvert)) || enabled);
	}
	[[nodiscard]] bool autoConvert(bool premium) const {
		return !premium && has(kEditor) && has(kAutoConvert);
	}
	[[nodiscard]] int64_t status(int64_t now) const {
		return has(kStatus) && (!until || until > now) ? emojiId : 0;
	}
	[[nodiscard]] bool valid() const {
		return flags >= 0 && flags <= kAll && emojiId >= 0 && until >= 0
			&& nameColor >= -1 && nameColor <= 63 && profileColor >= -1 && profileColor <= 63
			&& replyEmojiId >= 0 && profileEmojiId >= 0 && (emojiId || !until);
	}
	[[nodiscard]] std::string serialize() const {
		if (!enabled && flags == kDefaultFlags && !emojiId && !until
			&& nameColor == -1 && profileColor == -1 && !replyEmojiId && !profileEmojiId) return {};
		return std::string("1|") + (enabled ? "1|" : "0|") + std::to_string(flags)
			+ '|' + std::to_string(emojiId) + '|' + std::to_string(until)
			+ '|' + std::to_string(nameColor) + '|' + std::to_string(profileColor)
			+ '|' + std::to_string(replyEmojiId) + '|' + std::to_string(profileEmojiId);
	}
};

inline std::optional<Config> Parse(std::string_view value) {
	if (value.size() > kMaxBytes) return std::nullopt;
	if (value.empty()) return Config();
	const auto original = value;
	auto parts = std::array<std::string_view, 9>();
	for (auto i = 0; i != 8; ++i) {
		const auto separator = value.find('|');
		if (separator == std::string_view::npos) return std::nullopt;
		parts[i] = value.substr(0, separator);
		value.remove_prefix(separator + 1);
	}
	parts[8] = value;
	if (parts[0] != "1" || (parts[1] != "0" && parts[1] != "1")) return std::nullopt;
	auto numbers = std::array<int64_t, 7>();
	for (auto i = 0; i != 7; ++i) {
		const auto part = parts[i + 2];
		const auto parsed = std::from_chars(part.data(), part.data() + part.size(), numbers[i]);
		if (parsed.ec != std::errc() || parsed.ptr != part.data() + part.size()
			|| std::to_string(numbers[i]) != part) return std::nullopt;
	}
	if (numbers[0] < 0 || numbers[0] > kAll || numbers[2] < 0 || numbers[2] > INT32_MAX
		|| numbers[3] < -1 || numbers[3] > 63 || numbers[4] < -1 || numbers[4] > 63) return std::nullopt;
	auto result = Config{ parts[1] == "1", int(numbers[0]), numbers[1], int(numbers[2]),
		int(numbers[3]), int(numbers[4]), numbers[5], numbers[6] };
	return result.valid() && result.serialize() == original ? std::make_optional(result) : std::nullopt;
}

} // namespace Unigram::Premium::Contract
