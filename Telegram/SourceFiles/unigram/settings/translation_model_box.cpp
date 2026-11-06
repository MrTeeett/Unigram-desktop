#include "unigram/settings/translation_model_box.h"
#include "unigram/settings/settings_row.h"
#include "unigram/translation/donor_protocol.h"
#include "unigram/translation/translation_http.h"
#include "unigram/translation/translation_settings.h"
#include "ui/boxes/confirm_box.h"
#include "ui/layers/generic_box.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/fields/input_field.h"
#include "ui/wrap/vertical_layout.h"
#include "window/window_session_controller.h"
#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include <QtCore/QElapsedTimer>
#include <QtCore/QJsonArray>
#include <QtCore/QPointer>

namespace Unigram::Settings {
using namespace Translation;

void ShowTranslationModels(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(String(u"LlmModelName"_q));
		box->setWidth(st::boxWideWidth);
		const auto modelKey = AiPreset()[u"modelKey"_q].toString();
		const auto model = box->addRow(object_ptr<Ui::InputField>(box, st::defaultInputField,
			rpl::single(String(u"LlmModelName"_q)), AiModel()));
		const auto search = box->addRow(object_ptr<Ui::InputField>(box, st::defaultInputField,
			rpl::single(String(u"Search"_q))));
		const auto list = box->addRow(object_ptr<Ui::VerticalLayout>(box));
		const auto network = new TranslationHttp(box);
		const auto models = std::make_shared<QStringList>();
		const auto limit = std::make_shared<int>(50);
		const auto weakBox = QPointer<Ui::GenericBox>(box);
		const auto update = std::make_shared<Fn<void()>>();
		const auto weakUpdate = std::weak_ptr<Fn<void()>>(update);
		*update = [=] {
			list->clear();
			const auto filter = search->getLastText().trimmed();
			auto count = 0;
			for (const auto &name : *models) {
				if (!IsTextGenerationModel(name) || !name.contains(filter, Qt::CaseInsensitive)) continue;
				if (++count > *limit) continue;
				const auto row = list->add(object_ptr<SettingsRow>(
					list,
					rpl::single(name),
					nullptr,
					nullptr,
					nullptr,
					false,
					&st::settingsButtonNoIcon));
				row->setClickedCallback([=] { model->setText(name); });
			}
			if (count > *limit) {
				const auto more = list->add(object_ptr<Ui::SettingsButton>(list,
					rpl::single(String(u"ShowMore"_q)), st::settingsButtonNoIcon));
				more->setClickedCallback([=] {
					*limit += 50;
					if (const auto callback = weakUpdate.lock()) (*callback)();
				});
			}
		};
		search->changes() | rpl::on_next([=] { *limit = 50; (*update)(); }, search->lifetime());
		const auto fetch = [=] {
			auto request = WireRequest();
			request.url = QUrl(AiEndpoint(AiUrl(), u"models"_q));
			request.get = true;
			request.headers.insert("Authorization", "Bearer " + AiKey().section(',', 0, 0).trimmed().toUtf8());
			network->send(std::move(request), [=](QByteArray body, int status, QUrl) {
				if (!weakBox) return;
				const auto entries = ParseDonorModels(body);
				if (status < 200 || status >= 300 || entries.empty()) {
					box->showToast(String(u"LlmModelsLoadFailed"_q) + u" (HTTP %1)"_q.arg(status));
					return;
				}
				models->clear();
				models->push_back(AiModel());
				for (const auto &entry : entries) {
					auto name = entry;
					if (AiUrl().contains(u"generativelanguage.googleapis.com"_q) && name.startsWith(u"models/"_q)) name = name.mid(7);
					if (!name.isEmpty() && !models->contains(name)) models->push_back(name);
				}
				std::sort(models->begin() + 1, models->end(), [=](const QString &a, const QString &b) {
					if (AiUrl().contains(u"openrouter.ai"_q) && a.endsWith(u":free"_q) != b.endsWith(u":free"_q)) return a.endsWith(u":free"_q);
					return a.compare(b, Qt::CaseInsensitive) < 0;
				});
				(*update)();
			});
		};
		box->addLeftButton(rpl::single(String(u"Refresh"_q)), fetch);
		const auto test = box->addRow(object_ptr<Ui::SettingsButton>(box,
			rpl::single(String(u"LlmTest"_q)), st::settingsButtonNoIcon));
		test->setClickedCallback([=] {
			test->setDisabled(true);
			const auto timer = std::make_shared<QElapsedTimer>();
			timer->start();
			const auto name = model->getLastText().trimmed();
			const auto url = AiUrl();
			const auto revision = Revision();
			const auto perform = std::make_shared<Fn<void()>>();
			const auto weakPerform = std::weak_ptr<Fn<void()>>(perform);
			*perform = [=] {
				const auto keepAlive = weakPerform.lock();
				if (!keepAlive || !weakBox || revision != Revision()) return;
				auto request = WireRequest();
				request.url = QUrl(AiEndpoint(url, u"chat/completions"_q));
				request.headers.insert("Authorization", "Bearer " + AiKey().section(',', 0, 0).trimmed().toUtf8());
				request.body = QJsonDocument(AiChatBody(name, QJsonArray{
					QJsonObject{ { u"role"_q, u"user"_q }, { u"content"_q, u"This is a test. Reply with a single word: OK"_q } } })).toJson(QJsonDocument::Compact);
				network->send(std::move(request), [=](QByteArray body, int status, QUrl) {
					if (!weakBox) return;
					if (revision != Revision()) { test->setDisabled(false); return; }
					if (status == 400 && !AiOptionalParametersDisabled(name)) {
						DisableAiOptionalParameters(name);
						(*keepAlive)();
						return;
					}
					test->setDisabled(false);
					const auto text = status >= 200 && status < 300 ? ParseDonorResponse(Provider::kAI, body) : QString();
					const auto report = String(u"LlmModelName"_q) + u": "_q + name + '\n'
						+ String(u"LlmTestResultHttpStatusCode"_q) + u": "_q + QString::number(status) + '\n'
						+ String(u"LlmTestResultDuration"_q) + u": %1 ms\n\n"_q.arg(timer->elapsed())
						+ String(u"LlmTestResultResponse"_q) + u":\n"_q
						+ (text.isEmpty() ? String(u"TranslateFailed"_q) : text);
					controller->show(Ui::MakeInformBox({ .text = report, .title = String(u"LlmTest"_q) }));
				});
			};
			(*perform)();
		});
		box->addButton(rpl::single(String(u"Save"_q)), [=] {
			if (SetOption(modelKey, model->getLastText().trimmed())) box->closeBox();
		});
		box->addButton(rpl::single(String(u"Cancel"_q)), [=] { box->closeBox(); });
		fetch();
	}));
}
} // namespace Unigram::Settings
