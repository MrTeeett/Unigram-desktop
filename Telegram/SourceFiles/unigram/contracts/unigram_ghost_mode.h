#pragma once

#include <array>
#include <charconv>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace Unigram::Ghost::Contract {

inline constexpr auto kFieldId = std::string_view("ghost.State");
inline constexpr auto kRead = 1;
inline constexpr auto kStories = 2;
inline constexpr auto kOnline = 4;
inline constexpr auto kTyping = 8;
inline constexpr auto kAutoOffline = 16;
inline constexpr auto kAll = 31;
inline constexpr auto kMaxExceptions = 256;
inline constexpr auto kMaxBytes = 8192;
inline constexpr auto kMaxPeerId = int64_t(0xFFFFFFFFFFFF);

inline std::optional<int64_t> Number(std::string_view value) {
	if (value.empty()) return std::nullopt;
	auto result = int64_t(0);
	const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result);
	return parsed.ec == std::errc()
		&& parsed.ptr == value.data() + value.size()
		&& std::to_string(result) == value ? std::make_optional(result) : std::nullopt;
}

inline bool ValidPeer(std::string_view peer) {
	const auto separator = peer.find(':');
	if (separator == std::string_view::npos) return false;
	const auto kind = peer.substr(0, separator);
	if (kind != "user" && kind != "chat" && kind != "channel" && kind != "secret") return false;
	const auto id = Number(peer.substr(separator + 1));
	return id && *id > 0 && *id <= kMaxPeerId;
}

struct Config {
	int mask = 0;
	int locked = 0;
	bool readAfterSend = true;
	std::map<std::string, int> exceptions;

	[[nodiscard]] bool active() const { return (mask | locked) == kAll; }
	[[nodiscard]] bool hides(int flag) const { return (mask & flag) != 0; }
	[[nodiscard]] bool excludes(std::string_view peer, bool typing) const {
		const auto i = exceptions.find(std::string(peer));
		return i != exceptions.end() && (i->second & (typing ? 2 : 1)) != 0;
	}
	[[nodiscard]] bool blocksRead(std::string_view peer) const { return hides(kRead) && !excludes(peer, false); }
	[[nodiscard]] bool blocksStories(std::string_view peer) const { return hides(kStories) && !excludes(peer, false); }
	[[nodiscard]] bool blocksTyping(std::string_view peer) const { return hides(kTyping) && !excludes(peer, true); }
	[[nodiscard]] bool offlineAfterSend(std::string_view peer) const { return hides(kAutoOffline) && !excludes(peer, true); }
	[[nodiscard]] bool readsAfterSend(std::string_view peer) const { return readAfterSend && blocksRead(peer); }
	[[nodiscard]] Config toggle(bool enabled) const {
		auto result = *this;
		result.mask = (mask & locked) | (enabled ? kAll & ~locked : 0);
		return result;
	}
	[[nodiscard]] bool valid() const {
		if (mask < 0 || mask > kAll || locked < 0 || locked >= kAll
			|| exceptions.size() > kMaxExceptions) return false;
		for (const auto &[peer, flags] : exceptions) {
			if (!ValidPeer(peer) || flags < 1 || flags > 3) return false;
		}
		return serialize().size() <= kMaxBytes;
	}
	[[nodiscard]] std::string serialize() const {
		if (!mask && !locked && readAfterSend && exceptions.empty()) return {};
		auto result = "1|" + std::to_string(mask) + "|" + std::to_string(locked)
			+ (readAfterSend ? "|1|" : "|0|");
		for (const auto &[peer, flags] : exceptions) {
			if (result.back() != '|') result += ',';
			result += peer + '=' + std::to_string(flags);
		}
		return result;
	}
};

inline std::optional<Config> Parse(std::string_view value) {
	if (value.size() > kMaxBytes) return std::nullopt;
	if (value.empty()) return Config();
	auto parts = std::array<std::string_view, 5>();
	for (auto i = 0; i != 4; ++i) {
		const auto separator = value.find('|');
		if (separator == std::string_view::npos) return std::nullopt;
		parts[i] = value.substr(0, separator);
		value.remove_prefix(separator + 1);
	}
	parts[4] = value;
	const auto mask = Number(parts[1]);
	const auto locked = Number(parts[2]);
	if (parts[0] != "1" || !mask || !locked || *mask < 0 || *mask > kAll
		|| *locked < 0 || *locked >= kAll || (parts[3] != "0" && parts[3] != "1")) return std::nullopt;
	auto result = Config{ int(*mask), int(*locked), parts[3] == "1", {} };
	while (!value.empty()) {
		const auto separator = value.find(',');
		const auto entry = value.substr(0, separator);
		const auto equals = entry.find('=');
		if (equals == std::string_view::npos) return std::nullopt;
		const auto peer = entry.substr(0, equals);
		const auto flags = Number(entry.substr(equals + 1));
		if (!ValidPeer(peer) || !flags || *flags < 1 || *flags > 3
			|| !result.exceptions.emplace(std::string(peer), int(*flags)).second) return std::nullopt;
		if (separator == std::string_view::npos) break;
		value.remove_prefix(separator + 1);
		if (value.empty()) return std::nullopt;
	}
	const auto canonical = "1|" + std::to_string(*mask) + "|" + std::to_string(*locked)
		+ (result.readAfterSend ? "|1|" : "|0|") + std::string(parts[4]);
	return result.valid() && result.serialize() == canonical
		? std::make_optional(std::move(result)) : std::nullopt;
}

} // namespace Unigram::Ghost::Contract
