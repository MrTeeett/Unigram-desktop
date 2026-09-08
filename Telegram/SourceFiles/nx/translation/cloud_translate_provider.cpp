#include "nx/translation/cloud_translate_provider.h"

#include "boxes/abstract_box.h"
#include "core/application.h"
#include "core/core_settings.h"
#include "lang/translate_provider.h"
#include "nx/network_gateway.h"
#include "nx/translation/translation_credentials.h"
#include "nx/translation/translation_settings.h"
#include "ui/boxes/confirm_box.h"

#include <QtCore/QJsonArray>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QPointer>
#include <QtCore/QStringList>
#include <QtCore/QUrl>
#include <QtCore/QUrlQuery>
#include <QtCore/QUuid>
#include <QtGui/QTextDocument>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkProxy>
#include <QtNetwork/QNetworkProxyFactory>
#include <QtNetwork/QNetworkProxyQuery>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

#include <array>
#include <memory>
#include <utility>
#include <vector>

namespace Nx::Translation {
namespace {

constexpr auto kRequestTimeout = 15 * 1000;
constexpr auto kMaxRequestBytes = 64 * 1024;
constexpr auto kMaxResponseBytes = 1024 * 1024;

struct PreparedRequest {
	QUrl url;
	Secrets::Value body;
	QByteArray contentType = "application/json; charset=utf-8";
	struct Header {
		QByteArray name;
		Secrets::Value value;
	};
	std::vector<Header> headers;
};

struct ResponseState {
	QByteArray body;
	bool overflow = false;
};

struct PendingConsent {
	Ui::TranslateProviderRequest request;
	LanguageId to;
	Fn<void(Ui::TranslateProviderResult)> done;
	uint64 generation = 0;
	bool finished = false;
};

struct BatchState {
	std::vector<Ui::TranslateProviderRequest> requests;
	LanguageId to;
	Fn<void(int, Ui::TranslateProviderResult)> doneOne;
	Fn<void()> doneAll;
	std::vector<bool> finished;
	int next = 0;
	int running = 0;
	int completed = 0;
};

class CloudTranslateProvider final
	: public QObject
	, public Ui::TranslateProvider {
public:
	explicit CloudTranslateProvider(
		Contracts::TranslationProviderId provider);
	CloudTranslateProvider(
		not_null<Main::Session*> session,
		PeerId peerId,
		Contracts::TranslationProviderId provider,
		Fn<bool(const Ui::TranslateProviderRequest &, LanguageId)>
			automaticRequestValid);
	~CloudTranslateProvider() override;

	[[nodiscard]] bool supportsMessageId() const override;
	void request(
		Ui::TranslateProviderRequest request,
		LanguageId to,
		Fn<void(Ui::TranslateProviderResult)> done) override;
	void requestBatch(
		std::vector<Ui::TranslateProviderRequest> requests,
		const LanguageId &to,
		Fn<void(int, Ui::TranslateProviderResult)> doneOne,
		Fn<void()> doneAll) override;

private:
	void performRequest(
		Ui::TranslateProviderRequest request,
		LanguageId to,
		Fn<void(Ui::TranslateProviderResult)> done);
	[[nodiscard]] bool consumePendingConsent(
		const std::shared_ptr<PendingConsent> &state);
	void cancelPendingConsent(bool notifyFailure);
	void pumpAutomaticBatch(const std::shared_ptr<BatchState> &state);
	[[nodiscard]] std::optional<std::string_view> applyNetworkRoute(
		const QUrl &url);
	[[nodiscard]] std::optional<std::string_view> applyExactProxy(
		const QNetworkProxy &proxy);
	void cancelActiveRequests();

	const Contracts::TranslationProviderId _provider;
	Main::Session *_session = nullptr;
	PeerId _peerId;
	bool _automatic = false;
	Fn<bool(const Ui::TranslateProviderRequest &, LanguageId)>
		_automaticRequestValid;
	QNetworkAccessManager _network;
	std::shared_ptr<PendingConsent> _pendingConsent;
	base::weak_qptr<Ui::GenericBox> _pendingConsentBox;
	uint64 _consentGeneration = 0;
	std::shared_ptr<BatchState> _automaticBatch;

};

[[nodiscard]] Ui::TranslateProviderResult Failure() {
	return {
		.error = Ui::TranslateProviderError::Unknown,
	};
}

[[nodiscard]] QString FromUtf8(std::string_view value) {
	return QString::fromUtf8(value.data(), int(value.size()));
}

[[nodiscard]] Secrets::Value HeaderValue(
		const Secrets::Value &value,
		const QByteArray &prefix = QByteArray()) {
	return Secrets::Value(prefix + value.bytes());
}

[[nodiscard]] bool IsValidLanguageCode(const QString &code) {
	if (code.size() < 2 || code.size() > 16) {
		return false;
	}
	auto previousHyphen = false;
	for (const auto character : code) {
		const auto asciiLetter = (character >= 'A' && character <= 'Z')
			|| (character >= 'a' && character <= 'z');
		if (!asciiLetter && character != '-') {
			return false;
		}
		if (character == '-') {
			if (previousHyphen) {
				return false;
			}
			previousHyphen = true;
		} else {
			previousHyphen = false;
		}
	}
	return !previousHyphen;
}

[[nodiscard]] QString DeepLTarget(QString code) {
	code = code.toLower().replace('_', '-');
	const auto base = code.section('-', 0, 0);
	if (base == u"en"_q) {
		return (code == u"en-gb"_q) ? u"EN-GB"_q : u"EN-US"_q;
	} else if (base == u"pt"_q) {
		return (code == u"pt-br"_q) ? u"PT-BR"_q : u"PT-PT"_q;
	} else if (code == u"zh"_q
		|| code == u"zh-cn"_q
		|| code == u"zh-sg"_q
		|| code == u"zh-hans"_q) {
		return u"ZH-HANS"_q;
	} else if (code == u"zh-tw"_q
		|| code == u"zh-hk"_q
		|| code == u"zh-mo"_q
		|| code == u"zh-hant"_q) {
		return u"ZH-HANT"_q;
	} else if (base == u"no"_q || base == u"nb"_q) {
		return u"NB"_q;
	}
	return base.toUpper();
}

[[nodiscard]] std::optional<QString> CaiyunTarget(QString code) {
	code = code.toLower().replace('_', '-');
	const auto simplified = std::array{
		u"zh"_q,
		u"zh-cn"_q,
		u"zh-hans"_q,
	};
	if (ranges::contains(simplified, code)) {
		return u"zh"_q;
	}
	const auto traditional = std::array{
		u"zh-tw"_q,
		u"zh-hk"_q,
		u"zh-hant"_q,
	};
	if (ranges::contains(traditional, code)) {
		return u"zh-Hant"_q;
	}
	const auto base = code.section('-', 0, 0);
	const auto supported = std::array{
		u"en"_q,
		u"ja"_q,
		u"ko"_q,
	};
	return ranges::contains(supported, base)
		? std::make_optional(base)
		: std::nullopt;
}

[[nodiscard]] std::optional<QString> ProviderTarget(
		Contracts::TranslationProviderId provider,
		QString code) {
	code = code.toLower().replace('_', '-');
	using Id = Contracts::TranslationProviderId;
	if (provider == Id::kCaiyunV1) {
		return CaiyunTarget(code);
	} else if (provider == Id::kDeeplFree || provider == Id::kDeeplPro) {
		return DeepLTarget(code);
	} else if (provider == Id::kGoogleCloudV2
		|| provider == Id::kGoogleWeb) {
		return (code.section('-', 0, 0) == u"nb"_q) ? u"no"_q : code;
	} else if (provider == Id::kYandexCloudV2) {
		const auto base = code.section('-', 0, 0);
		return (base == u"nb"_q) ? u"no"_q : base;
	} else if (provider == Id::kMicrosoftV3
		&& code.section('-', 0, 0) == u"no"_q) {
		return u"nb"_q;
	}
	return code;
}

[[nodiscard]] std::optional<PreparedRequest> PrepareRequest(
		Contracts::TranslationProviderId provider,
		const Contracts::TranslationProviderPolicy &policy,
		const Credential &credential,
		const QString &text,
		const QString &to) {
	auto result = PreparedRequest{
		.url = QUrl(FromUtf8(policy.fixedEndpoint)),
	};
	if (!result.url.isValid()
		|| result.url.scheme() != u"https"_q
		|| result.url.hasQuery()) {
		return std::nullopt;
	}
	using Id = Contracts::TranslationProviderId;
	auto body = QJsonDocument();
	switch (provider) {
	case Id::kCaiyunV1:
		result.headers.push_back({
			.name = "X-Authorization",
			.value = HeaderValue(credential.key, "token "),
		});
		body = QJsonDocument(QJsonObject{
			{ u"source"_q, QJsonArray{ text } },
			{ u"trans_type"_q, u"auto2"_q + to },
			{ u"detect"_q, true },
			{ u"media"_q, u"text"_q },
			{ u"request_id"_q, QUuid::createUuid().toString(
				QUuid::WithoutBraces) },
		});
		break;
	case Id::kDeeplFree:
	case Id::kDeeplPro:
		result.headers.push_back({
			.name = "Authorization",
			.value = HeaderValue(credential.key, "DeepL-Auth-Key "),
		});
		body = QJsonDocument(QJsonObject{
			{ u"text"_q, QJsonArray{ text } },
			{ u"target_lang"_q, to },
		});
		break;
	case Id::kGoogleCloudV2:
		result.headers.push_back({
			.name = "X-Goog-Api-Key",
			.value = HeaderValue(credential.key),
		});
		body = QJsonDocument(QJsonObject{
			{ u"q"_q, text },
			{ u"target"_q, to },
			{ u"format"_q, u"text"_q },
		});
		break;
	case Id::kGoogleWeb: {
		auto query = QUrlQuery();
		query.addQueryItem(u"dj"_q, u"1"_q);
		query.addQueryItem(u"sl"_q, u"auto"_q);
		query.addQueryItem(u"tl"_q, to);
		query.addQueryItem(u"ie"_q, u"UTF-8"_q);
		query.addQueryItem(u"oe"_q, u"UTF-8"_q);
		query.addQueryItem(u"client"_q, u"at"_q);
		query.addQueryItem(u"dt"_q, u"t"_q);
		query.addQueryItem(u"otf"_q, u"2"_q);
		result.url.setQuery(query);
		auto form = QUrlQuery();
		form.addQueryItem(u"q"_q, text);
		result.body = Secrets::Value(
			form.toString(QUrl::FullyEncoded).toUtf8());
		result.contentType = "application/x-www-form-urlencoded; charset=utf-8";
		break;
	}
	case Id::kMicrosoftV3: {
		auto query = QUrlQuery();
		query.addQueryItem(u"api-version"_q, u"3.0"_q);
		query.addQueryItem(u"to"_q, to);
		result.url.setQuery(query);
		result.headers.push_back({
			.name = "Ocp-Apim-Subscription-Key",
			.value = HeaderValue(credential.key),
		});
		if (!credential.context.empty()) {
			result.headers.push_back({
				.name = "Ocp-Apim-Subscription-Region",
				.value = HeaderValue(credential.context),
			});
		}
		body = QJsonDocument(QJsonArray{
			QJsonObject{ { u"Text"_q, text } },
		});
		break;
	}
	case Id::kYandexCloudV2:
		result.headers.push_back({
			.name = "Authorization",
			.value = HeaderValue(credential.key, "Api-Key "),
		});
		body = QJsonDocument(QJsonObject{
			{ u"folderId"_q, QString::fromUtf8(
				credential.context.bytes()) },
			{ u"targetLanguageCode"_q, to },
			{ u"texts"_q, QJsonArray{ text } },
		});
		break;
	case Id::kLocalCt2:
	case Id::kTelegram:
	case Id::kUnknown:
		return std::nullopt;
	}
	if (result.body.empty()) {
		result.body = Secrets::Value(body.toJson(QJsonDocument::Compact));
	}
	return (result.body.bytes().size() <= kMaxRequestBytes)
		? std::make_optional(std::move(result))
		: std::nullopt;
}

void ConsumeResponse(
		not_null<QNetworkReply*> reply,
		const std::shared_ptr<ResponseState> &state) {
	if (state->overflow) {
		return;
	}
	const auto remaining = kMaxResponseBytes - state->body.size();
	const auto chunk = reply->read(qint64(remaining) + 1);
	if (chunk.size() > remaining || reply->bytesAvailable() > 0) {
		state->overflow = true;
		reply->abort();
		return;
	}
	state->body.append(chunk);
}

[[nodiscard]] std::optional<QString> ParseResponse(
		Contracts::TranslationProviderId provider,
		const QByteArray &body) {
	const auto parsed = QJsonDocument::fromJson(body);
	using Id = Contracts::TranslationProviderId;
	if (provider == Id::kCaiyunV1) {
		const auto target = parsed.object().value(u"target"_q).toArray();
		if (target.size() != 1) {
			return std::nullopt;
		}
		auto translated = QStringList();
		translated.reserve(target.size());
		for (const auto &value : target) {
			if (!value.isString()) {
				return std::nullopt;
			}
			translated.push_back(value.toString());
		}
		const auto text = translated.join('\n');
		return text.isEmpty() ? std::nullopt : std::make_optional(text);
	} else if (provider == Id::kDeeplFree || provider == Id::kDeeplPro) {
		const auto list = parsed.object().value(u"translations"_q).toArray();
		const auto text = (list.size() == 1)
			? list.at(0).toObject().value(u"text"_q).toString()
			: QString();
		return text.isEmpty() ? std::nullopt : std::make_optional(text);
	} else if (provider == Id::kGoogleCloudV2) {
		const auto data = parsed.object().value(u"data"_q).toObject();
		const auto list = data.value(u"translations"_q).toArray();
		const auto encoded = (list.size() == 1)
			? list.at(0).toObject().value(
				u"translatedText"_q).toString()
			: QString();
		if (encoded.isEmpty()) {
			return std::nullopt;
		}
		auto document = QTextDocument();
		document.setHtml(encoded);
		return document.toPlainText();
	} else if (provider == Id::kGoogleWeb) {
		const auto sentences = parsed.object().value(u"sentences"_q).toArray();
		if (sentences.isEmpty()) {
			return std::nullopt;
		}
		auto encoded = QString();
		for (const auto &sentence : sentences) {
			const auto translated = sentence.toObject().value(u"trans"_q);
			if (!translated.isString()) {
				return std::nullopt;
			}
			encoded.append(translated.toString());
		}
		if (encoded.isEmpty()) {
			return std::nullopt;
		}
		auto document = QTextDocument();
		document.setHtml(encoded);
		return document.toPlainText();
	} else if (provider == Id::kMicrosoftV3) {
		const auto root = parsed.array();
		const auto list = (root.size() == 1)
			? root.at(0).toObject().value(u"translations"_q).toArray()
			: QJsonArray();
		const auto text = (root.size() == 1 && list.size() == 1)
			? list.at(0).toObject().value(u"text"_q).toString()
			: QString();
		return text.isEmpty() ? std::nullopt : std::make_optional(text);
	} else if (provider == Id::kYandexCloudV2) {
		const auto list = parsed.object().value(u"translations"_q).toArray();
		const auto text = (list.size() == 1)
			? list.at(0).toObject().value(u"text"_q).toString()
			: QString();
		return text.isEmpty() ? std::nullopt : std::make_optional(text);
	}
	return std::nullopt;
}

[[nodiscard]] QString PreviewText(
		const Contracts::TranslationProviderPolicy &policy,
		int characters) {
	const auto endpoint = QUrl(FromUtf8(policy.fixedEndpoint));
	auto result = u"Provider: %1\nEndpoint: %2\nText: %3 characters\n\n"
		u"The message text will be sent only after you confirm. "
		u"NX will not switch to another provider if this request fails."_q
		.arg(FromUtf8(policy.displayName))
		.arg(endpoint.toString(QUrl::FullyEncoded))
		.arg(characters);
	if (policy.provider == Contracts::TranslationProviderId::kCaiyunV1) {
		result.append(
			u"\n\nTranslation provided by Caiyun LingoCloud · "
				u"数据来自-彩云小译"_q);
	} else if (policy.provider == Contracts::TranslationProviderId::kGoogleWeb) {
		result.append(
			u"\n\nThis no-key compatibility endpoint is experimental, is not "
			u"the supported Google Cloud Translation API, and may stop working "
			u"without notice."_q);
	}
	return result;
}

CloudTranslateProvider::CloudTranslateProvider(
	Contracts::TranslationProviderId provider)
: _provider(provider) {
}

CloudTranslateProvider::CloudTranslateProvider(
		not_null<Main::Session*> session,
		PeerId peerId,
		Contracts::TranslationProviderId provider,
		Fn<bool(const Ui::TranslateProviderRequest &, LanguageId)>
			automaticRequestValid)
: _provider(provider)
, _session(session)
, _peerId(peerId)
, _automatic(true)
, _automaticRequestValid(std::move(automaticRequestValid)) {
}

CloudTranslateProvider::~CloudTranslateProvider() {
	++_consentGeneration;
	_automaticBatch.reset();
	cancelPendingConsent(false);
	const auto replies = _network.findChildren<QNetworkReply*>();
	for (const auto reply : replies) {
		QObject::disconnect(reply, nullptr, this, nullptr);
		reply->abort();
	}
}

bool CloudTranslateProvider::supportsMessageId() const {
	return false;
}

void CloudTranslateProvider::request(
		Ui::TranslateProviderRequest request,
		LanguageId to,
		Fn<void(Ui::TranslateProviderResult)> done) {
	if (_automatic) {
		performRequest(std::move(request), to, std::move(done));
		return;
	}
	const auto generation = ++_consentGeneration;
	const auto weak = QPointer<CloudTranslateProvider>(this);
	cancelActiveRequests();
	if (!weak) {
		return;
	} else if (weak->_consentGeneration != generation) {
		done(Failure());
		return;
	}
	cancelPendingConsent(true);
	if (!weak) {
		return;
	} else if (weak->_consentGeneration != generation) {
		done(Failure());
		return;
	}
	const auto policy = Contracts::PolicyForTranslationProvider(_provider);
	const auto textSize = request.text.text.size();
	if (!policy.isCloud()
		|| textSize <= 0
		|| textSize > policy.maxTextCharacters
		|| !IsValidLanguageCode(to.twoLetterCode())) {
		done(Failure());
		return;
	}
	const auto state = std::make_shared<PendingConsent>(PendingConsent{
		.request = std::move(request),
		.to = to,
		.done = std::move(done),
		.generation = generation,
	});
	_pendingConsent = state;
	_pendingConsentBox = Ui::show(
		Ui::MakeConfirmBox({
			.text = PreviewText(policy, textSize),
			.confirmed = [=](Fn<void()> close) {
				if (!weak || !weak->consumePendingConsent(state)) {
					return;
				}
				auto pendingRequest = std::move(state->request);
				const auto pendingTo = state->to;
				auto pendingDone = std::move(state->done);
				close();
				if (weak
					&& weak->_consentGeneration == state->generation) {
					weak->performRequest(
						std::move(pendingRequest),
						pendingTo,
						std::move(pendingDone));
				} else {
					pendingDone(Failure());
				}
			},
			.cancelled = [=](Fn<void()> close) {
				if (!weak || !weak->consumePendingConsent(state)) {
					return;
				}
				auto pendingDone = std::move(state->done);
				close();
				pendingDone(Failure());
			},
			.confirmText = u"Send for translation"_q,
		}),
		Ui::LayerOption::KeepOther);
}

void CloudTranslateProvider::requestBatch(
		std::vector<Ui::TranslateProviderRequest> requests,
		const LanguageId &to,
		Fn<void(int, Ui::TranslateProviderResult)> doneOne,
		Fn<void()> doneAll) {
	if (!_automatic || _automaticBatch) {
		for (auto i = 0; i != int(requests.size()); ++i) {
			doneOne(i, Failure());
		}
		doneAll();
		return;
	} else if (requests.empty()) {
		doneAll();
		return;
	}
	const auto state = std::make_shared<BatchState>(BatchState{
		.requests = std::move(requests),
		.to = to,
		.doneOne = std::move(doneOne),
		.doneAll = std::move(doneAll),
	});
	state->finished.resize(state->requests.size());
	_automaticBatch = state;
	pumpAutomaticBatch(state);
}

void CloudTranslateProvider::performRequest(
		Ui::TranslateProviderRequest request,
		LanguageId to,
		Fn<void(Ui::TranslateProviderResult)> done) {
	const auto automaticGrant = _automatic
		? AutomaticCloudGrantFor(_session, _peerId, _provider)
		: std::optional<AutomaticCloudGrant>();
	if ((_automatic && !automaticGrant)
		|| (_automatic
			&& (!_automaticRequestValid
				|| !_automaticRequestValid(request, to)))
		|| (!_automatic && SelectedProvider() != _provider)) {
		done(Failure());
		return;
	}
	const auto providerPolicy = Contracts::PolicyForTranslationProvider(
		_provider);
	const auto textSize = request.text.text.size();
	if (!providerPolicy.isCloud()
		|| textSize <= 0
		|| textSize > providerPolicy.maxTextCharacters
		|| !IsValidLanguageCode(to.twoLetterCode())) {
		done(Failure());
		return;
	}
	auto credential = std::optional<Credential>();
	const auto slot = CredentialSlot(_provider);
	if (slot) {
		const auto stored = Secrets::Read(*slot);
		if (stored.status == Secrets::Status::Success) {
			credential = ParseCredential(stored.value, _provider);
		}
	} else if (ProviderUsesNoCredential(_provider)) {
		credential.emplace();
	}
	if (!credential) {
		done(Failure());
		return;
	}
	const auto target = ProviderTarget(_provider, to.twoLetterCode());
	if (!target || !IsValidLanguageCode(*target)) {
		done(Failure());
		return;
	}
	const auto prepared = PrepareRequest(
		_provider,
		providerPolicy,
		*credential,
		request.text.text,
		*target);
	if (!prepared) {
		done(Failure());
		return;
	}
	const auto route = applyNetworkRoute(prepared->url);
	if (!route) {
		done(Failure());
		return;
	}
	const auto freshAutomaticGrant = _automatic
		? AutomaticCloudGrantFor(_session, _peerId, _provider)
		: std::optional<AutomaticCloudGrant>();
	if (_automatic
		&& (!freshAutomaticGrant
			|| !_automaticRequestValid
			|| !_automaticRequestValid(request, to)
			|| freshAutomaticGrant->provider != automaticGrant->provider
			|| freshAutomaticGrant->binding != automaticGrant->binding
			|| freshAutomaticGrant->explicitOptIn
				!= automaticGrant->explicitOptIn
			|| freshAutomaticGrant->consent != automaticGrant->consent
			|| freshAutomaticGrant->previewShown
				!= automaticGrant->previewShown)) {
		done(Failure());
		return;
	}
	const auto purpose = _automatic
		? Contracts::NetworkPurpose::kAutomaticTranslation
		: Contracts::NetworkPurpose::kTranslation;
	auto policy = NetworkGateway::DefaultRequest(purpose);
	policy.enabled = true;
	policy.selected = true;
	policy.userAction = !_automatic;
	policy.explicitOptIn = freshAutomaticGrant
		? freshAutomaticGrant->explicitOptIn
		: false;
	policy.consent = freshAutomaticGrant ? freshAutomaticGrant->consent : true;
	policy.previewShown = freshAutomaticGrant
		? freshAutomaticGrant->previewShown
		: true;
	policy.endpointClass = providerPolicy.endpointClass;
	policy.route = *route;
	if (!NetworkGateway::EvaluateAttempt(policy).allowed()) {
		done(Failure());
		return;
	}
	if (_automatic
		&& (!_automaticRequestValid
			|| !_automaticRequestValid(request, to))) {
		done(Failure());
		return;
	}
	auto networkRequest = QNetworkRequest(prepared->url);
	networkRequest.setRawHeader("Content-Type", prepared->contentType);
	networkRequest.setAttribute(
		QNetworkRequest::RedirectPolicyAttribute,
		QNetworkRequest::ManualRedirectPolicy);
	networkRequest.setTransferTimeout(kRequestTimeout);
	for (const auto &header : prepared->headers) {
		networkRequest.setRawHeader(header.name, header.value.bytes());
	}
	const auto reply = _network.post(networkRequest, prepared->body.bytes());
	reply->setReadBufferSize(64 * 1024);
	const auto response = std::make_shared<ResponseState>();
	QObject::connect(reply, &QNetworkReply::readyRead, this, [=] {
		ConsumeResponse(reply, response);
	});
	QObject::connect(reply, &QNetworkReply::finished, this, [=] {
		ConsumeResponse(reply, response);
		const auto status = reply->attribute(
			QNetworkRequest::HttpStatusCodeAttribute).toInt();
		const auto translated = (reply->error() == QNetworkReply::NoError
			&& status >= 200
			&& status < 300
			&& !response->overflow)
			? ParseResponse(_provider, response->body)
			: std::nullopt;
		reply->deleteLater();
		done(translated
			? Ui::TranslateProviderResult{
				.text = TextWithEntities{ .text = *translated },
			}
			: Failure());
	});
}

void CloudTranslateProvider::pumpAutomaticBatch(
		const std::shared_ptr<BatchState> &state) {
	constexpr auto kMaxConcurrentAutomaticRequests = 1;
	if (_automaticBatch != state) {
		return;
	}
	while (state->running < kMaxConcurrentAutomaticRequests
		&& state->next < int(state->requests.size())) {
		const auto index = state->next++;
		++state->running;
		const auto weak = QPointer<CloudTranslateProvider>(this);
		performRequest(
			std::move(state->requests[index]),
			state->to,
			[=](Ui::TranslateProviderResult result) {
				if (!weak
					|| weak->_automaticBatch != state
					|| state->finished[index]) {
					return;
				}
				state->finished[index] = true;
				--state->running;
				++state->completed;
				const auto failed = !result.text.has_value();
				state->doneOne(index, std::move(result));
				if (!weak || weak->_automaticBatch != state) {
					return;
				}
				if (failed) {
					while (state->next < int(state->requests.size())) {
						const auto skipped = state->next++;
						state->finished[skipped] = true;
						++state->completed;
						state->doneOne(skipped, Failure());
						if (!weak || weak->_automaticBatch != state) {
							return;
						}
					}
				}
				weak->pumpAutomaticBatch(state);
			});
	}
	if (state->completed == int(state->requests.size())
		&& _automaticBatch == state) {
		_automaticBatch.reset();
		auto doneAll = std::move(state->doneAll);
		doneAll();
	}
}

bool CloudTranslateProvider::consumePendingConsent(
		const std::shared_ptr<PendingConsent> &state) {
	if (!_pendingConsent
		|| _pendingConsent != state
		|| state->finished
		|| state->generation != _consentGeneration) {
		return false;
	}
	state->finished = true;
	_pendingConsent.reset();
	_pendingConsentBox.reset();
	return true;
}

void CloudTranslateProvider::cancelPendingConsent(bool notifyFailure) {
	const auto state = base::take(_pendingConsent);
	if (!state) {
		return;
	}
	state->finished = true;
	const auto box = _pendingConsentBox;
	_pendingConsentBox.reset();
	if (box) {
		box->closeBox();
	}
	if (notifyFailure) {
		auto done = std::move(state->done);
		done(Failure());
	}
}

auto CloudTranslateProvider::applyNetworkRoute(const QUrl &url)
-> std::optional<std::string_view> {
	const auto &settings = Core::App().settings().proxy();
	if (settings.isDisabled()) {
		return applyExactProxy(QNetworkProxy::NoProxy);
	} else if (settings.isSystem()) {
		const auto proxies = QNetworkProxyFactory::systemProxyForQuery(
			QNetworkProxyQuery(url));
		return proxies.isEmpty()
			? std::nullopt
			: applyExactProxy(proxies.front());
	} else if (!settings.isEnabled()) {
		return std::nullopt;
	}
	const auto selected = settings.selected();
	using Type = MTP::ProxyData::Type;
	if (selected.type != Type::Socks5 && selected.type != Type::Http) {
		return std::nullopt;
	}
	return applyExactProxy(MTP::ToNetworkProxy(selected));
}

auto CloudTranslateProvider::applyExactProxy(const QNetworkProxy &proxy)
-> std::optional<std::string_view> {
	switch (proxy.type()) {
	case QNetworkProxy::Socks5Proxy:
	case QNetworkProxy::HttpProxy:
		_network.setProxy(proxy);
		return "proxy";
	case QNetworkProxy::NoProxy:
		_network.setProxy(proxy);
		return "direct";
	case QNetworkProxy::DefaultProxy:
	case QNetworkProxy::HttpCachingProxy:
	case QNetworkProxy::FtpCachingProxy:
		return std::nullopt;
	}
	return std::nullopt;
}

void CloudTranslateProvider::cancelActiveRequests() {
	const auto replies = _network.findChildren<QNetworkReply*>();
	for (const auto reply : replies) {
		reply->abort();
	}
}

} // namespace

std::unique_ptr<Ui::TranslateProvider> CreateCloudTranslateProvider(
		Contracts::TranslationProviderId provider) {
	return std::make_unique<CloudTranslateProvider>(provider);
}

std::unique_ptr<Ui::TranslateProvider>
CreateAutomaticCloudTranslateProvider(
		not_null<Main::Session*> session,
		PeerId peerId,
		Contracts::TranslationProviderId provider,
		Fn<bool(const Ui::TranslateProviderRequest &, LanguageId)>
			automaticRequestValid) {
	return std::make_unique<CloudTranslateProvider>(
		session,
		peerId,
		provider,
		std::move(automaticRequestValid));
}

} // namespace Nx::Translation
