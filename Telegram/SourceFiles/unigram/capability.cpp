#include "unigram/capability.h"

namespace Unigram {

CapabilityLevel ResolveCapability(
		CapabilityStrategy strategy,
		CapabilityAvailability availability) noexcept {
	switch (strategy) {
	case CapabilityStrategy::Local:
		return availability.localImplemented
			? CapabilityLevel::kLocal
			: CapabilityLevel::kUnavailable;
	case CapabilityStrategy::ServerOnly:
		return availability.serverEntitled
			? CapabilityLevel::kServer
			: CapabilityLevel::kUnavailable;
	case CapabilityStrategy::ServerOrLocal:
		if (availability.serverEntitled) {
			return CapabilityLevel::kServer;
		}
		return availability.localImplemented
			? CapabilityLevel::kLocal
			: CapabilityLevel::kUnavailable;
	case CapabilityStrategy::ServerOrAlternative:
		if (availability.serverEntitled) {
			return CapabilityLevel::kServer;
		}
		return availability.alternativeImplemented
			? CapabilityLevel::kAlternative
			: CapabilityLevel::kUnavailable;
	}
	return CapabilityLevel::kUnavailable;
}

} // namespace Unigram
