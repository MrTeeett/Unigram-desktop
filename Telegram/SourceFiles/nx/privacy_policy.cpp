#include "nx/privacy_policy.h"

#include "nx/network_gateway.h"

namespace Nx {

bool IsMandatoryTelegramProtocol(NetworkPurpose purpose) noexcept {
	return purpose == NetworkPurpose::kTelegramBootstrap
		|| purpose == NetworkPurpose::kTelegramMtproto;
}

bool IsOptionalTelemetryAllowed(OptionalTelemetry category) noexcept {
	const auto request = NetworkGateway::DefaultRequest(
		NetworkGateway::PurposeForTelemetry(category));
	const auto transport = NetworkGateway::Evaluate(request);
	return Contracts::kTelemetryDefaultAllowed && transport.allowed();
}

} // namespace Nx
