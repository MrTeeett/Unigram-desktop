#pragma once

namespace Settings::Builder {
class SectionBuilder;
} // namespace Settings::Builder

namespace Window {
class SessionController;
} // namespace Window

class QNetworkAccessManager;
class QNetworkReply;
class QNetworkRequest;

namespace Unigram::Updates {

[[nodiscard]] QString Target();
[[nodiscard]] bool SetProxy(QNetworkAccessManager &manager, const QUrl &url);
void ConfigureRequest(QNetworkRequest &request);
void LimitRedirects(QNetworkReply *reply);
void AddControls(::Settings::Builder::SectionBuilder &builder);
void CheckPortable(not_null<Window::SessionController*> controller, bool manual);

} // namespace Unigram::Updates
