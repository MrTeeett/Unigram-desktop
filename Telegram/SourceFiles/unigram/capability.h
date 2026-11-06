#pragma once

#include "unigram/contracts/unigram_capability_resolution.h"

namespace Unigram {

using CapabilityLevel = Contracts::CapabilityResolution;

enum class CapabilityStrategy {
	Local,
	ServerOnly,
	ServerOrLocal,
	ServerOrAlternative,
};

struct CapabilityAvailability {
	bool serverEntitled = false;
	bool localImplemented = false;
	bool alternativeImplemented = false;
};

[[nodiscard]] CapabilityLevel ResolveCapability(
	CapabilityStrategy strategy,
	CapabilityAvailability availability) noexcept;

} // namespace Unigram
