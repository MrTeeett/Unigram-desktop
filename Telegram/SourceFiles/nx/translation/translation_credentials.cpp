#include "nx/translation/translation_credentials.h"

#include <QtCore/QtEndian>

#include <array>
#include <cstring>
#include <limits>
#include <utility>

namespace Nx::Translation {
namespace {

constexpr auto kMagic = std::array{ 'N', 'X', 'C', '1' };
constexpr auto kHeaderSize = int(kMagic.size() + (2 * sizeof(quint32)));
constexpr auto kMaxKeySize = 2 * 1024;
constexpr auto kMaxContextSize = 256;

[[nodiscard]] bool ValidHeaderValue(const QByteArray &value, int limit) {
	return !value.isEmpty()
		&& value.size() <= limit
		&& !value.contains('\r')
		&& !value.contains('\n')
		&& !value.contains('\0');
}

[[nodiscard]] bool ContextRequired(
		Contracts::TranslationProviderId provider) {
	return provider == Contracts::TranslationProviderId::kYandexCloudV2;
}

[[nodiscard]] bool ContextAllowed(
		Contracts::TranslationProviderId provider) {
	return provider == Contracts::TranslationProviderId::kYandexCloudV2
		|| provider == Contracts::TranslationProviderId::kMicrosoftV3;
}

void AppendSize(QByteArray &result, int size) {
	const auto encoded = qToBigEndian(quint32(size));
	result.append(
		reinterpret_cast<const char*>(&encoded),
		sizeof(encoded));
}

[[nodiscard]] std::optional<int> ReadSize(
		const QByteArray &bytes,
		int offset) {
	if (offset < 0 || offset + int(sizeof(quint32)) > bytes.size()) {
		return std::nullopt;
	}
	auto encoded = quint32();
	std::memcpy(&encoded, bytes.constData() + offset, sizeof(encoded));
	const auto decoded = qFromBigEndian(encoded);
	return (decoded <= quint32(std::numeric_limits<int>::max()))
		? std::make_optional(int(decoded))
		: std::nullopt;
}

} // namespace

std::optional<Secrets::Slot> CredentialSlot(
		Contracts::TranslationProviderId provider) {
	using Id = Contracts::TranslationProviderId;
	switch (provider) {
	case Id::kCaiyunV1: return Secrets::Slot::Caiyun;
	case Id::kDeeplFree:
	case Id::kDeeplPro: return Secrets::Slot::DeepL;
	case Id::kGoogleCloudV2: return Secrets::Slot::GoogleCloud;
	case Id::kMicrosoftV3: return Secrets::Slot::Microsoft;
	case Id::kYandexCloudV2: return Secrets::Slot::YandexCloud;
	case Id::kGoogleWeb:
	case Id::kLocalCt2:
	case Id::kTelegram:
	case Id::kUnknown: return std::nullopt;
	}
	return std::nullopt;
}

bool ProviderUsesNoCredential(
		Contracts::TranslationProviderId provider) {
	const auto policy = Contracts::PolicyForTranslationProvider(provider);
	return provider == Contracts::TranslationProviderId::kGoogleWeb
		&& policy.isCloud()
		&& policy.credentialSlot.empty()
		&& policy.credentialLocation == "none";
}

Secrets::Value SerializeCredential(
		Secrets::Value key,
		Secrets::Value context) {
	const auto &keyBytes = key.bytes();
	const auto &contextBytes = context.bytes();
	if (!ValidHeaderValue(keyBytes, kMaxKeySize)
		|| contextBytes.size() > kMaxContextSize
		|| contextBytes.contains('\r')
		|| contextBytes.contains('\n')
		|| contextBytes.contains('\0')) {
		return Secrets::Value();
	}
	auto result = QByteArray();
	result.reserve(kHeaderSize + keyBytes.size() + contextBytes.size());
	result.append(kMagic.data(), int(kMagic.size()));
	AppendSize(result, keyBytes.size());
	AppendSize(result, contextBytes.size());
	result.append(keyBytes);
	result.append(contextBytes);
	return Secrets::Value(std::move(result));
}

std::optional<Credential> ParseCredential(
		const Secrets::Value &serialized,
		Contracts::TranslationProviderId provider) {
	const auto &bytes = serialized.bytes();
	if (bytes.size() < kHeaderSize
		|| std::memcmp(bytes.constData(), kMagic.data(), kMagic.size()) != 0) {
		return std::nullopt;
	}
	const auto keySize = ReadSize(bytes, int(kMagic.size()));
	const auto contextSize = ReadSize(
		bytes,
		int(kMagic.size() + sizeof(quint32)));
	if (!keySize
		|| !contextSize
		|| *keySize > kMaxKeySize
		|| *contextSize > kMaxContextSize
		|| *keySize > bytes.size() - kHeaderSize
		|| *contextSize != bytes.size() - kHeaderSize - *keySize) {
		return std::nullopt;
	}
	auto result = Credential{
		.key = Secrets::Value(QByteArray(
			bytes.constData() + kHeaderSize,
			*keySize)),
		.context = Secrets::Value(QByteArray(
			bytes.constData() + kHeaderSize + *keySize,
			*contextSize)),
	};
	if (!ValidHeaderValue(result.key.bytes(), kMaxKeySize)
		|| (ContextRequired(provider) && result.context.empty())
		|| (!ContextAllowed(provider) && !result.context.empty())
		|| (!result.context.empty()
			&& !ValidHeaderValue(
				result.context.bytes(),
				kMaxContextSize))) {
		return std::nullopt;
	}
	return std::make_optional(std::move(result));
}

} // namespace Nx::Translation
