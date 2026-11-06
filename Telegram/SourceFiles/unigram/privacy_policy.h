#pragma once

#include "unigram/contracts/unigram_network_purpose.h"
#include "unigram/contracts/unigram_telemetry_category.h"

namespace Unigram {

using OptionalTelemetry = Contracts::TelemetryCategory;
using NetworkPurpose = Contracts::NetworkPurpose;

[[nodiscard]] bool IsMandatoryTelegramProtocol(
	NetworkPurpose purpose) noexcept;

[[nodiscard]] bool IsOptionalTelemetryAllowed(
	OptionalTelemetry category) noexcept;

[[nodiscard]] bool IsOptionalTelemetryAttemptAllowed(
	OptionalTelemetry category) noexcept;

} // namespace Unigram
