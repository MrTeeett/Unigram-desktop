#pragma once

#include "unigram/contracts/unigram_settings_sync.h"

namespace Unigram::SettingsTransfer::SelectionPolicy {

inline Sync::Contracts::Direction EffectiveDirection(
		const Sync::Contracts::Field &field,
		Sync::Contracts::Platform platform,
		const Sync::Contracts::Selection &selection) {
	using namespace Sync::Contracts;
	const auto category = selection.categories.find(std::string(field.category));
	const auto direction = selection.fields.find(std::string(field.id));
	const auto categoryMode = category == selection.categories.end()
		? Direction::Inherit : category->second;
	const auto fieldMode = direction == selection.fields.end()
		? Direction::Inherit : direction->second;
	const auto send = Evaluate(field.id, platform, Operation::Export,
		true, false, false, categoryMode, fieldMode) == Decision::Allow;
	const auto receive = Evaluate(field.id, platform, Operation::Import,
		true, false, false, categoryMode, fieldMode) == Decision::Allow;
	return send ? (receive ? Direction::Both : Direction::Send)
		: (receive ? Direction::Receive : Direction::Off);
}

inline bool Selected(
		const Sync::Contracts::Field &field,
		Sync::Contracts::Platform platform,
		const Sync::Contracts::Selection &selection) {
	return EffectiveDirection(field, platform, selection)
		!= Sync::Contracts::Direction::Off;
}

inline std::optional<Sync::Contracts::Selection> WithField(
		const Sync::Contracts::Selection &selection,
		const Sync::Contracts::Field &field,
		Sync::Contracts::Platform platform,
		bool enabled) {
	using namespace Sync::Contracts;
	if (Evaluate(field.id, platform, Operation::Export,
		true, false, false, Direction::Both, Direction::Both)
			!= Decision::Allow) {
		return std::nullopt;
	}
	auto result = selection;
	for (const auto &peer : Fields()) {
		if (peer.category == field.category
			&& Evaluate(peer.id, platform, Operation::Export,
				true, false, false, Direction::Both, Direction::Both)
					== Decision::Allow) {
			result.fields[std::string(peer.id)] = EffectiveDirection(
				peer,
				platform,
				selection);
		}
	}
	result.categories[std::string(field.category)] = Direction::Both;
	result.fields[std::string(field.id)] = enabled
		? Direction::Both : Direction::Off;
	return result;
}

inline std::optional<Sync::Contracts::Selection> WithFields(
		const Sync::Contracts::Selection &selection,
		const std::vector<std::string> &ids,
		Sync::Contracts::Platform platform,
		bool enabled) {
	auto result = std::optional(selection);
	for (const auto &id : ids) {
		const auto field = Sync::Contracts::Find(id);
		if (!field) return std::nullopt;
		result = WithField(*result, *field, platform, enabled);
		if (!result) return std::nullopt;
	}
	return result;
}

} // namespace Unigram::SettingsTransfer::SelectionPolicy
