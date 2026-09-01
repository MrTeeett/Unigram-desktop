#pragma once

#include "nx/contracts/nx_telemetry_category.h"

namespace Nx {

using OptionalTelemetry = Contracts::TelemetryCategory;

[[nodiscard]] bool IsOptionalTelemetryAllowed(
	OptionalTelemetry category) noexcept;

} // namespace Nx
