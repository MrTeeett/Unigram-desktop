#pragma once

#include <QtCore/QJsonObject>
#include "rpl/producer.h"

namespace Unigram::Chats {

[[nodiscard]] QJsonObject Metadata(const QString &key);
[[nodiscard]] bool Available(const QString &key);
[[nodiscard]] QJsonValue Get(const QString &key);
[[nodiscard]] bool Bool(const QString &key);
[[nodiscard]] int Int(const QString &key);
[[nodiscard]] bool Set(const QString &key, const QJsonValue &value, bool notify = true);
void NotifySettingsImport();
[[nodiscard]] rpl::producer<> Changes();
[[nodiscard]] rpl::producer<QString> LocalChanges();
[[nodiscard]] QString Localized(const QJsonObject &labels);
[[nodiscard]] QString Title();
} // namespace Unigram::Chats
