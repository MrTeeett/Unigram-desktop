#include "unigram/settings/app_updates.h"

#include "base/platform/base_platform_info.h"
#include "base/unixtime.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "core/core_settings_proxy.h"
#include "core/launcher.h"
#include "core/update_channel.h"
#include "core/update_checker.h"
#include "core/update_unigram.h"
#include "settings.h"
#include "settings/settings_builder.h"
#include "storage/localstorage.h"
#include "ui/boxes/confirm_box.h"
#include "unigram/network_gateway.h"
#include "unigram/settings/general_settings.h"
#include "unigram/settings/settings_row.h"
#include "window/window_session_controller.h"

#include <QtCore/QPointer>
#include <QtGui/QDesktopServices>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkProxyFactory>
#include <QtNetwork/QNetworkReply>
#include <ksandbox.h>

namespace Unigram::Updates {
namespace {

using Checker = Core::UpdateChecker;
using Phase = Checker::Phase;
QPointer<QNetworkReply> PortableRequest;

QString Text(const QString &ru, const QString &en) {
	return General::Localized({ { u"ru"_q, ru }, { u"en"_q, en } });
}

QString Status(Checker::Status status) {
	switch (status.phase) {
	case Phase::Checking: return Text(u"Проверка…"_q, u"Checking…"_q);
	case Phase::Loading: return Text(u"Загрузка…"_q, u"Downloading…"_q);
	case Phase::Unpacking: return Text(u"Подготовка…"_q, u"Preparing…"_q);
	case Phase::Ready: return Text(u"Перезапустить"_q, u"Restart"_q);
	case Phase::Latest: return Text(u"Последняя версия"_q, u"Up to date"_q);
	case Phase::Failed: return Text(u"Ошибка проверки"_q, u"Check failed"_q);
	default: return QString::fromLatin1(AppVersionStr) + u" (%1)"_q.arg(Core::UpdateBuild);
	}
}

void Check(not_null<Window::SessionController*> controller) {
	if (Core::UpdaterDisabled()) {
		CheckPortable(controller, true);
		return;
	}
	auto checker = Checker();
	if (checker.state() == Checker::State::Ready) {
		Core::checkReadyUpdate();
		Core::Restart();
	} else if (!checker.checkNow(Checker::Origin::Manual)) {
		controller->showToast(Text(u"Проверка недоступна"_q, u"Update check unavailable"_q));
	}
}

} // namespace

QString Target() {
	const auto target = Core::Updates::TargetFromPlatformKey(Platform::AutoUpdateKey().toLatin1());
	if (!target) return {};
	return QString::fromLatin1(Core::Updates::OsName(target->os))
		+ u"-"_q + QString::fromLatin1(Core::Updates::ArchName(target->arch));
}

bool SetProxy(QNetworkAccessManager &manager, const QUrl &url) {
	if (!Core::IsAppLaunched()) return false;
	const auto &settings = Core::App().settings().proxy();
	auto proxy = QNetworkProxy(QNetworkProxy::NoProxy);
	if (settings.isSystem()) {
		const auto options = QNetworkProxyFactory::systemProxyForQuery(QNetworkProxyQuery(url));
		if (options.empty()) return false;
		proxy = options.front();
	} else if (settings.isEnabled()) {
		const auto selected = settings.selected();
		using Type = MTP::ProxyData::Type;
		if (selected.type != Type::Socks5 && selected.type != Type::Http) return false;
		proxy = MTP::ToNetworkProxy(selected);
	} else if (!settings.isDisabled()) {
		return false;
	}
	if (proxy.type() != QNetworkProxy::NoProxy && proxy.type() != QNetworkProxy::HttpProxy
		&& proxy.type() != QNetworkProxy::Socks5Proxy) return false;
	auto policy = NetworkGateway::DefaultRequest(Contracts::NetworkPurpose::kUpdater);
	policy.proxyOnly = settings.isEnabled();
	policy.route = proxy.type() == QNetworkProxy::NoProxy ? "direct" : "proxy";
	policy.integrityVerified = Allowed(url);
	if (!NetworkGateway::EvaluateAttempt(policy).allowed()) return false;
	manager.setProxy(proxy);
	return true;
}

void ConfigureRequest(QNetworkRequest &request) {
	request.setTransferTimeout(30000);
	request.setMaximumRedirectsAllowed(5);
	request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
	request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
	request.setRawHeader("Accept-Encoding", "identity");
}

void LimitRedirects(QNetworkReply *reply) {
	QObject::connect(reply, &QNetworkReply::redirected, reply, [=](const QUrl &url) {
		if (Allowed(reply->url().resolved(url))) reply->redirectAllowed();
		else reply->abort();
	});
}

// Package-managed builds must not replace their own executables. Offer the
// matching archive to the user and leave installation to the package owner.
void CheckPortable(not_null<Window::SessionController*> controller, bool manual) {
	const auto now = base::unixtime::now();
	const auto elapsed = now - cLastUpdateCheck();
	if (!manual && (!cAutoUpdate() || (elapsed >= 0 && elapsed < 6 * 3600))) return;
	if (PortableRequest) {
		if (!manual) return;
		auto previous = PortableRequest.data();
		PortableRequest = nullptr;
		previous->abort();
	}
	const auto dev = cInstallBetaVersion();
	const auto target = Target();
	const auto url = ManifestUrl(dev, target);
	const auto manager = new QNetworkAccessManager();
	const auto failed = crl::guard(controller, [=] {
		if (manual) controller->showToast(Text(u"Не удалось проверить обновления"_q, u"Update check failed"_q));
	});
	cSetLastUpdateCheck(now);
	Local::writeSettings();
	if (target.isEmpty() || !SetProxy(*manager, url)) {
		manager->deleteLater();
		failed();
		return;
	}
	if (manual) controller->showToast(Text(u"Проверка обновлений…"_q, u"Checking for updates…"_q));
	auto request = QNetworkRequest(url);
	ConfigureRequest(request);
	const auto reply = manager->get(request);
	PortableRequest = reply;
	LimitRedirects(reply);
	reply->setReadBufferSize(MaxMetadata + 1);
	QObject::connect(reply, &QNetworkReply::readyRead, reply, [=] {
		if (reply->bytesAvailable() > MaxMetadata) reply->abort();
	});
	const auto weak = base::make_weak(controller);
	QObject::connect(reply, &QNetworkReply::finished, manager, [=] {
		manager->deleteLater();
		if (PortableRequest != reply) return;
		PortableRequest = nullptr;
		if (!weak || dev != cInstallBetaVersion() || (!manual && !cAutoUpdate())) return;
		const auto data = (reply->error() == QNetworkReply::NoError
			&& reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == 200)
			? Parse(reply->read(MaxMetadata + 1), dev, target)
			: std::nullopt;
		if (!data) {
			failed();
		} else if (data->build <= Core::UpdateBuild) {
			if (manual) controller->showToast(Text(u"Установлена последняя версия"_q, u"You are up to date"_q));
		} else if (!Core::App().passcodeLocked() && !Core::App().screenIsLocked()) {
			const auto link = data->portable.isEmpty()
				? QUrl(dev ? u"https://github.com/MrTeeett/Unigram-desktop/tree/dev/updates"_q
					: u"https://github.com/MrTeeett/Unigram-desktop/releases/latest"_q)
				: data->portable;
			controller->show(Ui::MakeConfirmBox({
				.text = rpl::single(Text(
					u"Доступен Unigram %1 (%2). Открыть загрузку в браузере для ручной установки?"_q,
					u"Unigram %1 (%2) is available. Open the download in your browser to install manually?"_q
				).arg(data->version).arg(data->build)),
				.confirmed = [=](Fn<void()> close) {
					close();
					if (cInstallBetaVersion() == dev) QDesktopServices::openUrl(link);
				},
			}));
		}
	});
}

void AddControls(::Settings::Builder::SectionBuilder &builder) {
	const auto controller = builder.controller();
	builder.addSkip();
	builder.addSubsectionTitle({
		.id = u"unigram/updates"_q,
		.title = rpl::single(Text(u"Обновления Unigram"_q, u"Unigram updates"_q)),
	});
	const auto enabled = !Core::UpdaterDisabled();
	rpl::producer<QString> status = rpl::single(Status({}));
	if (enabled && controller) {
		status = Checker().statusValue() | rpl::map([](Checker::Status value) {
			return Status(value);
		});
	}
	Settings::AddSettingsRow(builder, {
		.id = u"unigram/updates/check"_q,
		.title = rpl::single(Text(u"Обновить"_q, u"Update"_q)),
		.label = std::move(status),
		.onClick = [=] { Check(controller); },
		.keywords = { u"update"_q, u"обновления"_q, u"version"_q },
	});
	const auto automatic = Settings::AddSettingsRow(builder, {
		.id = u"unigram/updates/auto"_q,
		.title = rpl::single(Text(u"Проверять автоматически"_q, u"Check automatically"_q)),
		.toggled = rpl::single(cAutoUpdate()),
	});
	if (automatic) {
		automatic->toggledChanges() | rpl::on_next([=](bool value) {
			cSetAutoUpdate(value);
			Local::writeSettings();
			if (enabled) {
				auto checker = Checker();
				const auto state = checker.status();
				if (value) {
					checker.start();
				} else if (state.origin == Checker::Origin::Automatic
						&& (state.phase == Phase::Checking || state.phase == Phase::Loading)) {
					checker.stop();
				}
			} else if (value) {
				CheckPortable(controller, false);
			}
		}, automatic->lifetime());
	}
	if (enabled && KSandbox::isFlatpak()) return;
	const auto channel = Settings::AddSettingsRow(builder, {
		.id = u"unigram/updates/dev"_q,
		.title = rpl::single(Text(u"Тестовые сборки (dev)"_q, u"Development builds (dev)"_q)),
		.toggled = rpl::single(cInstallBetaVersion()),
		.keywords = { u"канал"_q, u"стабильные"_q, u"stable"_q, u"channel"_q },
	});
	if (channel) {
		channel->toggledChanges() | rpl::on_next([=](bool value) {
			if (value == cInstallBetaVersion()) return;
			if (enabled) {
				auto checker = Checker();
				const auto phase = checker.status().phase;
				if (phase == Phase::Ready || phase == Phase::Unpacking) {
					channel->setChecked(cInstallBetaVersion());
					controller->showToast(Text(u"Сначала завершите обновление"_q, u"Finish the pending update first"_q));
					return;
				}
				checker.stop();
			}
			cSetInstallBetaVersion(value);
			Core::Launcher::Instance().writeInstallBetaVersionsSetting();
			cSetLastUpdateCheck(0);
			Local::writeSettings();
			if (PortableRequest) PortableRequest->abort();
			if (enabled) Checker().start();
			else CheckPortable(controller, false);
		}, channel->lifetime());
	}
	builder.addDividerText(rpl::single(Text(
		u"По умолчанию устанавливаются стабильные релизы. В dev изменения доступны раньше, но возможны ошибки. Смена канала не понижает версию."_q,
		u"Stable releases are the default. Dev builds have newer changes and may contain bugs. Switching channels never downgrades the app."_q)));
}

} // namespace Unigram::Updates
