#pragma once

#include "rpl/producer.h"
#include <QtCore/QJsonArray>
#include <optional>


namespace Unigram::Xray {

void Start();
void Finish();
void ConnectionChanged();
void ProxyChanged();
void SetEnabled(bool enabled);
void SetAutomatic(bool enabled);
void SetAutoUpdate(bool enabled);
void SetIntervalHours(int hours);
void SetAutoDelaySeconds(int seconds);
void SetWebviews(bool enabled);
void Edit(const QString &key, QString text);
void ResetEdit(const QString &key);
[[nodiscard]] QString EditText(const QString &key);
void CheckNodes(const QString &key = {});
[[nodiscard]] std::optional<int> Delay(const QString &key);
[[nodiscard]] bool Checking();
[[nodiscard]] bool Webviews();
[[nodiscard]] bool WebviewsSupported();
[[nodiscard]] int AutoDelaySeconds();
void Add(QString input);
void UpdateSourceUrl(const QString &id, QString url);
void Refresh();
void CancelUpdate();
void Remove(const QString &id);
void Select(const QString &key);
[[nodiscard]] bool Supported();
[[nodiscard]] bool Enabled();
[[nodiscard]] bool Automatic();
[[nodiscard]] bool Active();
[[nodiscard]] bool AutoUpdate();
[[nodiscard]] bool Busy();
[[nodiscard]] int IntervalHours();
[[nodiscard]] QString Status();
[[nodiscard]] QString Selected();
[[nodiscard]] QJsonArray Sources();
[[nodiscard]] rpl::producer<> Changes();

} // namespace Unigram::Xray
