#include "nx/privacy_policy.h"

namespace Nx {

bool IsOptionalTelemetryAllowed(OptionalTelemetry) noexcept {
	return Contracts::kTelemetryDefaultAllowed;
}

} // namespace Nx
