#include "unigram/settings/settings_transfer_selection.h"

#include <cstdlib>
#include <iostream>

namespace {

using namespace Unigram::Sync::Contracts;
namespace Policy = Unigram::SettingsTransfer::SelectionPolicy;

void Require(bool condition, std::string_view message) {
	if (!condition) {
		std::cerr << message << '\n';
		std::exit(1);
	}
}

} // namespace

int main() {
	auto cases = 0;
	for (const auto platform : { Platform::Android, Platform::Desktop }) {
		for (const auto replies : { true, false }) {
			auto ids = std::vector<std::string>();
			for (const auto &field : Fields()) {
				if (field.source == "premium" && (replies ? field.key.substr(0, 5) == "Reply"
					: field.key.substr(0, 6) == "Folder" || field.key == "ArchivePins")) ids.emplace_back(field.id);
			}
			Require(ids.size() == (replies ? 32 : 36), "Wrong grouped field set");
			for (auto mode = 0; mode < 5; ++mode) {
				auto before = Selection();
				before.categories["premium"] = Direction(mode);
				before.fields["premium.State"] = Direction::Receive;
				before.fields[ids[0]] = Direction::Send;
				const auto original = before;
				for (const auto enabled : { false, true }) {
					const auto after = Policy::WithFields(before, ids, platform, enabled);
					Require(after.has_value(), "Rejected grouped selection");
					for (const auto &field : Fields()) {
						const auto member = std::find(ids.begin(), ids.end(), field.id) != ids.end();
						Require(Policy::EffectiveDirection(field, platform, *after) == (member
							? enabled ? Direction::Both : Direction::Off : Policy::EffectiveDirection(field, platform, before)), field.id);
					}
				}
				auto invalid = ids; invalid.push_back("missing.State");
				Require(!Policy::WithFields(before, invalid, platform, true), "Accepted unknown field");
				Require(before.categories == original.categories && before.fields == original.fields, "Group mutated input on failure");
			}
		}
		for (const auto &target : Fields()) {
			if (Evaluate(target.id, platform, Operation::Export,
				true, false, false, Direction::Both, Direction::Both)
					!= Decision::Allow) continue;
			for (auto category = 0; category != 5; ++category) {
				for (auto field = 0; field != 5; ++field) {
					auto before = Selection();
					before.allowPlaintext = true;
					before.categories[std::string(target.category)] = Direction(category);
					before.fields[std::string(target.id)] = Direction(field);
					const auto original = before;
					for (const auto enabled : { false, true }) {
						const auto after = Policy::WithField(before, target, platform, enabled);
						Require(after.has_value(), "Rejected a transferable field");
						Require(after->enabled == before.enabled
							&& after->allowPlaintext == before.allowPlaintext, "Changed transport flags");
						Require(Policy::EffectiveDirection(target, platform, *after)
							== (enabled ? Direction::Both : Direction::Off), target.id);
						for (const auto &peer : Fields()) {
							if (peer.id == target.id) continue;
							Require(Policy::EffectiveDirection(peer, platform, before)
								== Policy::EffectiveDirection(peer, platform, *after), peer.id);
						}
						Require(before.categories == original.categories
							&& before.fields == original.fields, "Modified input selection");
						++cases;
					}
				}
			}
		}
		for (const auto &field : Fields()) {
			const auto defaults = Selection();
			if (field.secret) Require(!Policy::Selected(field, platform, defaults), "Secret enabled by default");
			if (Evaluate(field.id, platform, Operation::Export,
				true, false, false, Direction::Both, Direction::Both)
					== Decision::Allow) continue;
			Require(!Policy::WithField(defaults, field, platform, true), "Selected a local or unsupported field");
		}
	}
	std::cout << "PASS: " << cases
		<< " field toggles preserve every other field, legacy directions and secret defaults.\n";
}
