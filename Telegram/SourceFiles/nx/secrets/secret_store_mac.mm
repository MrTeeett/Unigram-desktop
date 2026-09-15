#include "nx/secrets/secret_store.h"
#import <Foundation/Foundation.h>
#import <Security/Security.h>

namespace Nx::Secrets {
namespace {
NSString *Name(Slot slot) {
	switch (slot) {
	case Slot::NagramTranslation: return @"nagram";
	case Slot::Caiyun: return @"caiyun";
	case Slot::DeepL: return @"deepl";
	case Slot::GoogleCloud: return @"google-cloud";
	case Slot::Microsoft: return @"microsoft";
	case Slot::YandexCloud: return @"yandex-cloud";
	}
	Unexpected("Unknown NX secret slot.");
}
NSMutableDictionary *Query(Slot slot) {
	return [NSMutableDictionary dictionaryWithDictionary:@{
		(id)kSecClass: (id)kSecClassGenericPassword,
		(id)kSecAttrService: @"NX translation",
		(id)kSecAttrAccount: Name(slot),
		(id)kSecUseAuthenticationUI: (id)kSecUseAuthenticationUIFail,
	}];
}
Status Convert(OSStatus status) {
	if (status == errSecSuccess) return Status::Success;
	if (status == errSecItemNotFound) return Status::Missing;
	if (status == errSecNotAvailable || status == errSecInteractionNotAllowed || status == errSecAuthFailed) return Status::Unavailable;
	return Status::Failed;
}
} // namespace
bool IsAvailable() noexcept { return true; }
ReadResult Read(Slot slot) {
	@autoreleasepool {
		auto query = Query(slot);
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
Status Write(Slot slot, Value value) {
	if (value.empty() || value.bytes().size() > 64 * 1024) return Status::InvalidValue;
	@autoreleasepool {
		auto query = Query(slot);
		auto data = [NSData dataWithBytes:value.bytes().constData() length:value.bytes().size()];
		auto status = SecItemUpdate((CFDictionaryRef)query, (CFDictionaryRef)@{ (id)kSecValueData: data });
		if (status == errSecItemNotFound) {
			query[(id)kSecValueData] = data;
			query[(id)kSecAttrLabel] = @"NX translation";
			status = SecItemAdd((CFDictionaryRef)query, nullptr);
		}
		return Convert(status);
	}
}
Status Remove(Slot slot) {
	@autoreleasepool { return Convert(SecItemDelete((CFDictionaryRef)Query(slot))); }
}
Status Contains(Slot slot) {
	@autoreleasepool { return Convert(SecItemCopyMatching((CFDictionaryRef)Query(slot), nullptr)); }
}
} // namespace Nx::Secrets
