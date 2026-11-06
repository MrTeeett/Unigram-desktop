#pragma once

#include <QtCore/QByteArray>
#include <QtCore/QString>

namespace Unigram::Secrets {

enum class Slot {
	NagramTranslation,
	Caiyun,
	DeepL,
	GoogleCloud,
	Microsoft,
	YandexCloud,
	DeviceProfile,
	SettingsSync,
	BotSettingsSync,
};

enum class Status {
	Success,
	Missing,
	Unavailable,
	InvalidValue,
	Failed,
	Locked,
	NotConfigured,
};

class Value final {
public:
	Value() = default;
	explicit Value(QByteArray bytes);
	Value(Value &&other) noexcept;
	Value &operator=(Value &&other) noexcept;
	Value(const Value &other) = delete;
	Value &operator=(const Value &other) = delete;
	~Value();

	[[nodiscard]] bool empty() const;
	[[nodiscard]] const QByteArray &bytes() const;

private:
	void clear() noexcept;

	QByteArray _bytes;

};

struct ReadResult {
	Status status = Status::Failed;
	Value value;
};

[[nodiscard]] bool IsAvailable() noexcept;
#if !defined Q_OS_WIN && !defined Q_OS_MAC
[[nodiscard]] Status RequestAccess();
#endif
[[nodiscard]] bool IsValidScope(Slot slot, const QString &scope);
[[nodiscard]] ReadResult Read(Slot slot, const QString &scope = {});
[[nodiscard]] Status Write(Slot slot, Value value, const QString &scope = {});
[[nodiscard]] Status Remove(Slot slot, const QString &scope = {});
[[nodiscard]] Status Contains(Slot slot, const QString &scope = {});

} // namespace Unigram::Secrets
