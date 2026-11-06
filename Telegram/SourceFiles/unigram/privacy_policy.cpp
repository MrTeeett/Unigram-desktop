#include "unigram/privacy_policy.h"

#include "unigram/network_gateway.h"

namespace Unigram {

bool IsMandatoryTelegramProtocol(NetworkPurpose purpose) noexcept {
	return purpose == NetworkPurpose::kTelegramBootstrap
		|| purpose == NetworkPurpose::kTelegramMtproto;
}

bool IsOptionalTelemetryAllowed(OptionalTelemetry category) noexcept {
	auto request = NetworkGateway::DefaultRequest(
		NetworkGateway::PurposeForTelemetry(category));
	request.enabled = request.enabled && Contracts::kTelemetryDefaultAllowed;
	return NetworkGateway::Evaluate(request).allowed();
}

bool IsOptionalTelemetryAttemptAllowed(OptionalTelemetry category) noexcept {
	auto request = NetworkGateway::DefaultRequest(
		NetworkGateway::PurposeForTelemetry(category));
	request.enabled = request.enabled && Contracts::kTelemetryDefaultAllowed;
	return NetworkGateway::EvaluateAttempt(request).allowed();
}

} // namespace Unigram
