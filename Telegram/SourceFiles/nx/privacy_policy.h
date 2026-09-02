#pragma once

#include "nx/contracts/nx_network_purpose.h"
#include "nx/contracts/nx_telemetry_category.h"

namespace Nx {

using OptionalTelemetry = Contracts::TelemetryCategory;
using NetworkPurpose = Contracts::NetworkPurpose;

[[nodiscard]] bool IsMandatoryTelegramProtocol(
	NetworkPurpose purpose) noexcept;

[[nodiscard]] bool IsOptionalTelemetryAllowed(
	OptionalTelemetry category) noexcept;

[[nodiscard]] bool IsOptionalTelemetryAttemptAllowed(
	OptionalTelemetry category) noexcept;

} // namespace Nx
