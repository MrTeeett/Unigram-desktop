#pragma once

#include "unigram/contracts/unigram_nagram_general.h"
#include "rpl/producer.h"

namespace Unigram::General {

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
// Native video choices outside the donor presets have selection index -1.
[[nodiscard]] QString NativeVideoQualityLabel();
[[nodiscard]] bool BlockAutomaticDownload(const QString &name, const QString &mime);

} // namespace Unigram::General
