#include "unigram/secrets/secret_store.h"

#include <utility>

namespace Unigram::Secrets {

bool IsValidScope(Slot slot, const QString &scope) {
	if (slot != Slot::DeviceProfile && slot != Slot::SettingsSync && slot != Slot::BotSettingsSync) return scope.isEmpty();
	if (scope.size() != 32) return false;
	for (const auto ch : scope) {
		const auto value = ch.unicode();
		if ((value < '0' || value > '9') && (value < 'a' || value > 'f')) return false;
	}
	return true;
}

namespace {

void SecureClear(QByteArray &bytes) noexcept {
	if (bytes.isEmpty()) {
		return;
	}
	bytes.detach();
	auto data = reinterpret_cast<volatile unsigned char*>(bytes.data());
	for (auto i = 0; i != bytes.size(); ++i) {
		data[i] = 0;
	}
	bytes.clear();
}

} // namespace

Value::Value(QByteArray bytes) : _bytes(std::move(bytes)) {
}

Value::Value(Value &&other) noexcept : _bytes(std::move(other._bytes)) {
}

Value &Value::operator=(Value &&other) noexcept {
	if (this != &other) {
		clear();
		_bytes = std::move(other._bytes);
	}
	return *this;
}

Value::~Value() {
	clear();
}

bool Value::empty() const {
	return _bytes.isEmpty();
}

const QByteArray &Value::bytes() const {
	return _bytes;
}

void Value::clear() noexcept {
	SecureClear(_bytes);
}

} // namespace Unigram::Secrets
