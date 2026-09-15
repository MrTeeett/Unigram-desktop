#pragma once

#include <QtCore/QByteArray>

namespace Nx::Secrets {

enum class Slot {
	NagramTranslation,
	Caiyun,
	DeepL,
	GoogleCloud,
	Microsoft,
	YandexCloud,
};

enum class Status {
	Success,
	Missing,
	Unavailable,
	InvalidValue,
	Failed,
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
[[nodiscard]] ReadResult Read(Slot slot);
[[nodiscard]] Status Write(Slot slot, Value value);
[[nodiscard]] Status Remove(Slot slot);
[[nodiscard]] Status Contains(Slot slot);

} // namespace Nx::Secrets
