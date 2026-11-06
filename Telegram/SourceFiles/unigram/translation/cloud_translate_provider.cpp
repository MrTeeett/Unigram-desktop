#include "unigram/translation/cloud_translate_provider.h"
#include "unigram/translation/message_translation.h"
#include "unigram/translation/donor_protocol.h"
#include "unigram/translation/translation_entities.h"
#include "unigram/translation/translation_http.h"
#include "lang/translate_provider.h"
#include "main/main_session.h"
#include <QtNetwork/QNetworkReply>
#include <QtCore/QPointer>
#include <QtCore/QTimer>
#include <deque>
namespace Unigram::Translation {
namespace {
struct Task {
	Ui::TranslateProviderRequest source;
	LanguageId target;
	Provider provider = Provider::kGoogle;
	QString query;
	bool html = false;
	QString context;
	QJsonObject bing;
	int phase = 0;
	int retries = 0;
	uint64 revision = 0;
	uint64 scopeRevision = 0;
	bool finished = false;
	Fn<void(Ui::TranslateProviderResult)> done;
};
class CloudTranslateProvider final : public QObject, public Ui::TranslateProvider {
public:
	CloudTranslateProvider(not_null<Main::Session*> session, Provider provider, bool automatic,
		Fn<bool(const Ui::TranslateProviderRequest &, LanguageId)> valid = nullptr)
	: _session(session), _provider(provider), _automatic(automatic), _valid(std::move(valid)) {
		Changes() | rpl::on_next([=] { _http.cancel(); }, _lifetime);
		Cancellations() | rpl::on_next([=](Cancellation event) {
			if (event.accountId == _session->uniqueId()) _http.cancel(event.peerId);
		}, _lifetime);
	}
	bool supportsMessageId() const override { return false; }
	void request(Ui::TranslateProviderRequest source, LanguageId to,
			Fn<void(Ui::TranslateProviderResult)> done) override {
		auto task = std::make_shared<Task>();
		task->source = std::move(source);
		task->target = to;
		task->provider = _provider;
		task->revision = Revision();
		task->scopeRevision = ScopeRevision(_session, task->source.peerId);
		if (_provider == Provider::kAI) {
			task->context = MessageContext(
				_session,
				task->source.peerId,
				task->source.msgId,
				_automatic);
		}
		task->done = std::move(done);
		task->html = !task->source.text.entities.empty() && Option(u"TranslatorKeepMarkdown"_q).toBool(true);
		task->query = task->html ? TranslationHtml(task->source.text) : task->source.text.text;
		_queue.push_back(task);
		pump();
	}
private:
	void pump() {
		const auto weak = QPointer<CloudTranslateProvider>(this);
		while (_running < 5 && !_queue.empty()) {
			const auto task = _queue.front();
			_queue.pop_front();
			++_running;
			perform(task);
			if (!weak) return;
		}
	}
	bool valid(const std::shared_ptr<Task> &task) const {
		return task->revision == Revision()
			&& task->scopeRevision == ScopeRevision(_session, task->source.peerId) && (!_valid || _valid(task->source, task->target));
	}
	void finish(const std::shared_ptr<Task> &task, QString translated = QString()) {
		if (task->finished) return;
		task->finished = true;
		--_running;
		const auto weak = QPointer<CloudTranslateProvider>(this);
		const auto success = valid(task) && !translated.isEmpty();
		auto result = Ui::TranslateProviderResult{ .error = Ui::TranslateProviderError::Unknown };
		if (success) {
			result.error = Ui::TranslateProviderError::None;
			result.text = Option(u"TranslatorKeepMarkdown"_q).toBool(true)
				? TranslationEntities(translated, task->source.text) : TextWithEntities{ .text = translated };
		}
		task->done(std::move(result));
		if (weak) weak->pump();
	}
	void perform(const std::shared_ptr<Task> &task) {
		if (!valid(task)) {
			finish(task);
			return;
		}
		PrepareProviderSecrets(task->provider, crl::guard(this, [=] {
			performReady(task);
		}));
	}
	void performReady(const std::shared_ptr<Task> &task) {
		if (!valid(task) || task->source.text.text.isEmpty()
				|| (task->provider == Provider::kAI && !AiAvailable())) { finish(task); return; }
		const auto wire = PrepareDonorRequest(task->provider, task->query,
			task->target.twoLetterCode(), task->phase, task->bing, task->context, task->html);
		const auto reply = _http.send(wire, [=](QByteArray body, int status, QUrl finalUrl) {
			if (!valid(task)) { finish(task); return; }
			if (task->provider == Provider::kMicrosoft && task->phase == 0) {
				task->bing = ParseBingConfig(body);
				if (status < 200 || status >= 300 || task->bing.empty()) { finish(task); return; }
				const auto host = finalUrl.host();
				if (host != u"www.bing.com"_q && host != u"cn.bing.com"_q) { finish(task); return; }
				task->bing.insert(u"host"_q, host);
				task->phase = 1;
				perform(task);
				return;
			}
			const auto translated = status >= 200 && status < 300 ? ParseDonorResponse(task->provider, body) : QString();
			if (!translated.isEmpty()) {
				finish(task, task->provider == Provider::kGoogle && task->phase == 0
					&& Option(u"GoogleTranslateExp"_q).toBool(true) && task->target.twoLetterCode().startsWith(u"zh"_q)
					? FixChineseNewlines(task->query, translated) : translated);
				return;
			}
			if (task->provider == Provider::kAI && status == 400 && !AiOptionalParametersDisabled()) {
				DisableAiOptionalParameters();
				perform(task);
			} else if (task->provider == Provider::kMicrosoft && task->phase == 1) {
				task->phase = 2;
				perform(task);
			} else if (task->provider == Provider::kGoogle && task->phase == 0 && Option(u"GoogleTranslateExp"_q).toBool(true)) {
				task->phase = 1;
				perform(task);
			} else if (task->provider == Provider::kAI && (status < 400 || status >= 500 || status == 429)) {
				if (++task->retries < 3) {
					QTimer::singleShot(1000 << (task->retries - 1), this, [=] { perform(task); });
				} else {
					task->provider = Provider::kGoogle;
					task->phase = 0;
					perform(task);
				}
			} else { finish(task); }
		});
		if (reply) reply->setProperty("unigramTranslationPeer", QVariant::fromValue(qulonglong(task->source.peerId)));
	}
	not_null<Main::Session*> _session;
	Provider _provider;
	bool _automatic = false;
	Fn<bool(const Ui::TranslateProviderRequest &, LanguageId)> _valid;
	TranslationHttp _http;
	std::deque<std::shared_ptr<Task>> _queue;
	int _running = 0;
	rpl::lifetime _lifetime;
};
} // namespace
std::unique_ptr<Ui::TranslateProvider> CreateCloudTranslateProvider(not_null<Main::Session*> session, Provider provider, bool automatic) {
	return std::make_unique<CloudTranslateProvider>(session, provider, automatic);
}
std::unique_ptr<Ui::TranslateProvider> CreateAutomaticCloudTranslateProvider(
		not_null<Main::Session*> session, PeerId, Provider provider,
		Fn<bool(const Ui::TranslateProviderRequest &, LanguageId)> valid) {
	return std::make_unique<CloudTranslateProvider>(session, provider, true, std::move(valid));
}
} // namespace Unigram::Translation
