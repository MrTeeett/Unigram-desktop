#pragma once

#include "nx/contracts/nx_network_policy.h"
#include "nx/contracts/nx_telemetry_category.h"

namespace Nx::NetworkGateway {

[[nodiscard]] Contracts::NetworkPolicyRequest DefaultRequest(
	Contracts::NetworkPurpose purpose) noexcept;

[[nodiscard]] Contracts::NetworkPolicyResult Evaluate(
	const Contracts::NetworkPolicyRequest &request) noexcept;

[[nodiscard]] Contracts::NetworkPolicyResult EvaluateAttempt(
	const Contracts::NetworkPolicyRequest &request) noexcept;

[[nodiscard]] Contracts::NetworkPurpose PurposeForTelemetry(
	Contracts::TelemetryCategory category) noexcept;

} // namespace Nx::NetworkGateway
