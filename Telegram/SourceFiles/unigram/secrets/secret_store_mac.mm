#include "unigram/secrets/secret_store.h"
#import <Foundation/Foundation.h>
#import <Security/Security.h>

namespace Unigram::Secrets {
namespace {
NSString *Name(Slot slot) {
	switch (slot) {
	case Slot::NagramTranslation: return @"nagram";
	case Slot::Caiyun: return @"caiyun";
	case Slot::DeepL: return @"deepl";
	case Slot::GoogleCloud: return @"google-cloud";
	case Slot::Microsoft: return @"microsoft";
	case Slot::YandexCloud: return @"yandex-cloud";
	case Slot::DeviceProfile: return @"device-profile";
	case Slot::SettingsSync: return @"settings-sync";
	case Slot::BotSettingsSync: return @"bot-settings-sync";
	}
	Unexpected("Unknown Unigram secret slot.");
}
NSMutableDictionary *Query(Slot slot, const QString &scope) {
	auto result = [NSMutableDictionary dictionaryWithDictionary:@{
		(id)kSecClass: (id)kSecClassGenericPassword,
		(id)kSecAttrService: slot == Slot::BotSettingsSync ? @"Unigram bot settings sync" : slot == Slot::SettingsSync ? @"Unigram settings sync" : slot == Slot::DeviceProfile ? @"Unigram device profile" : @"Unigram translation",
		(id)kSecAttrAccount: (slot == Slot::DeviceProfile || slot == Slot::SettingsSync || slot == Slot::BotSettingsSync)
			? [NSString stringWithUTF8String:scope.toUtf8().constData()] : Name(slot),
		(id)kSecUseAuthenticationUI: (id)kSecUseAuthenticationUIFail,
	}];
	if (slot == Slot::DeviceProfile || slot == Slot::SettingsSync || slot == Slot::BotSettingsSync) result[(id)kSecAttrSynchronizable] = @NO;
	return result;
}
Status Convert(OSStatus status) {
	if (status == errSecSuccess) return Status::Success;
	if (status == errSecItemNotFound) return Status::Missing;
	if (status == errSecNotAvailable || status == errSecInteractionNotAllowed || status == errSecAuthFailed) return Status::Unavailable;
	return Status::Failed;
}
} // namespace
bool IsAvailable() noexcept { return true; }
ReadResult Read(Slot slot, const QString &scope) {
	if (!IsValidScope(slot, scope)) return { .status = Status::InvalidValue };
	@autoreleasepool {
		auto query = Query(slot, scope);
		query[(id)kSecReturnData] = @YES;
		query[(id)kSecMatchLimit] = (id)kSecMatchLimitOne;
		auto result = CFTypeRef(nullptr);
		const auto status = SecItemCopyMatching((CFDictionaryRef)query, &result);
		if (status != errSecSuccess) return { .status = Convert(status) };
		if (!result || CFGetTypeID(result) != CFDataGetTypeID()) {
			if (result) CFRelease(result);
			return { .status = Status::InvalidValue };
		}
		const auto data = (CFDataRef)result;
		auto bytes = QByteArray((const char*)CFDataGetBytePtr(data), CFDataGetLength(data));
		CFRelease(result);
		return bytes.isEmpty() ? ReadResult{ .status = Status::InvalidValue }
			: ReadResult{ .status = Status::Success, .value = Value(std::move(bytes)) };
	}
}
Status Write(Slot slot, Value value, const QString &scope) {
	if (!IsValidScope(slot, scope)) return Status::InvalidValue;
	if (value.empty() || value.bytes().size() > 64 * 1024) return Status::InvalidValue;
	@autoreleasepool {
		auto query = Query(slot, scope);
		auto data = [NSData dataWithBytes:value.bytes().constData() length:value.bytes().size()];
		auto status = SecItemUpdate((CFDictionaryRef)query, (CFDictionaryRef)@{ (id)kSecValueData: data });
		if (status == errSecItemNotFound) {
			query[(id)kSecValueData] = data;
			query[(id)kSecAttrLabel] = slot == Slot::BotSettingsSync ? @"Unigram bot settings sync" : slot == Slot::SettingsSync ? @"Unigram settings sync" : slot == Slot::DeviceProfile ? @"Unigram device profile" : @"Unigram translation";
			status = SecItemAdd((CFDictionaryRef)query, nullptr);
		}
		return Convert(status);
	}
}
Status Remove(Slot slot, const QString &scope) {
	if (!IsValidScope(slot, scope)) return Status::InvalidValue;
	@autoreleasepool { return Convert(SecItemDelete((CFDictionaryRef)Query(slot, scope))); }
}
Status Contains(Slot slot, const QString &scope) {
	if (!IsValidScope(slot, scope)) return Status::InvalidValue;
	@autoreleasepool { return Convert(SecItemCopyMatching((CFDictionaryRef)Query(slot, scope), nullptr)); }
}
} // namespace Unigram::Secrets
