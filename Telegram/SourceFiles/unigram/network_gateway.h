#pragma once

#include "unigram/contracts/unigram_network_policy.h"
#include "unigram/contracts/unigram_telemetry_category.h"

namespace Unigram::NetworkGateway {

[[nodiscard]] Contracts::NetworkPolicyRequest DefaultRequest(
	Contracts::NetworkPurpose purpose) noexcept;

[[nodiscard]] Contracts::NetworkPolicyResult Evaluate(
	const Contracts::NetworkPolicyRequest &request) noexcept;

[[nodiscard]] Contracts::NetworkPolicyResult EvaluateAttempt(
	const Contracts::NetworkPolicyRequest &request) noexcept;

[[nodiscard]] Contracts::NetworkPurpose PurposeForTelemetry(
	Contracts::TelemetryCategory category) noexcept;

} // namespace Unigram::NetworkGateway
