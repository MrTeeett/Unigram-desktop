#include "unigram/network_gateway.h"

#include "unigram/connection_ledger.h"

namespace Unigram::NetworkGateway {

Contracts::NetworkPolicyRequest DefaultRequest(
		Contracts::NetworkPurpose purpose) noexcept {
	const auto policy = Contracts::PolicyForNetworkPurpose(purpose);
	auto result = Contracts::NetworkPolicyRequest();
	result.purpose = purpose;
	result.enabled = policy.defaultEnabled;
	result.endpointClass = policy.endpointClass;
	return result;
}

Contracts::NetworkPolicyResult Evaluate(
		const Contracts::NetworkPolicyRequest &request) noexcept {
	return Contracts::EvaluateNetworkPolicy(request);
}

Contracts::NetworkPolicyResult EvaluateAttempt(
		const Contracts::NetworkPolicyRequest &request) noexcept {
	const auto result = Evaluate(request);
	ConnectionLedger::RecordAttempt(request, result);
	return result;
}

Contracts::NetworkPurpose PurposeForTelemetry(
		Contracts::TelemetryCategory category) noexcept {
	switch (category) {
	case Contracts::TelemetryCategory::kCrashReportUpload:
		return Contracts::NetworkPurpose::kCrashReport;
	case Contracts::TelemetryCategory::kCallDebugUpload:
	case Contracts::TelemetryCategory::kPremiumAppLog:
	case Contracts::TelemetryCategory::kReadMetrics:
		return Contracts::NetworkPurpose::kTelegramMtproto;
	}
	return Contracts::NetworkPurpose::kUnknown;
}

} // namespace Unigram::NetworkGateway
