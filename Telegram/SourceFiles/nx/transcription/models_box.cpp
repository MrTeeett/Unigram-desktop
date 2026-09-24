#include "nx/transcription/models_box.h"

#include "lang/lang_keys.h"
#include "nx/transcription/model_manager.h"
#include "ui/boxes/confirm_box.h"
#include "ui/layers/generic_box.h"
#include "ui/painter.h"
#include "ui/widgets/buttons.h"
#include "ui/widgets/labels.h"
#include "ui/wrap/slide_wrap.h"
#include "window/window_session_controller.h"

#include <QtCore/QFileInfo>

#include "styles/style_layers.h"
#include "styles/style_settings.h"
#include "styles/style_widgets.h"

namespace Nx::Transcription {
namespace {

QString Size(const Model &model) {
	return u"%1 MiB"_q.arg(model.size / (1024. * 1024.), 0, 'f', 1);
}

void ConfirmDownload(
		not_null<Window::SessionController*> controller,
		const Model *model) {
	controller->show(Ui::MakeConfirmBox({
		.text = Text(model->description) + u"\n\n"_q + Size(*model)
			+ '\n' + Text("LocalTranscriptionDownloadSource"),
		.confirmed = [=](Fn<void()> close) {
			close();
			ModelManager::Instance().download(*model);
		},
		.confirmText = Text("LocalTranscriptionDownloadAction"),
		.title = QString::fromLatin1(model->name),
	}));
}

void ModelActions(
		not_null<Window::SessionController*> controller,
		const Model *model) {
	auto &manager = ModelManager::Instance();
	if (manager.busy(*model)) {
		controller->show(Ui::MakeConfirmBox({
			.text = Text("LocalTranscriptionPauseDownloadConfirm"),
			.confirmed = [=](Fn<void()> close) {
				close();
				ModelManager::Instance().pause(*model);
			},
			.confirmText = Text("LocalTranscriptionPauseAction"),
		}));
	} else if (!Supported(*model)) {
		controller->show(Ui::MakeInformBox(Text("LocalTranscriptionModelRequires64Bit")));
	} else if (!Installed(*model) && QFileInfo(ModelPath(*model) + u".part"_q).size() <= 0) {
		ConfirmDownload(controller, model);
	} else {
		controller->show(Box([=](not_null<Ui::GenericBox*> box) {
			box->setTitle(QString::fromLatin1(model->name));
			box->addRow(object_ptr<Ui::FlatLabel>(box, Text(model->description), st::defaultFlatLabel));
			box->addButton(rpl::single(Text(Installed(*model)
				? "LocalTranscriptionUseModel" : "LocalTranscriptionResumeAction")),
				crl::guard(controller, [=] {
					box->closeBox();
					if (Installed(*model)) ModelManager::Instance().select(*model);
					else ConfirmDownload(controller, model);
				}));
			box->addLeftButton(tr::lng_box_delete(), crl::guard(controller, [=] {
				box->closeBox();
				controller->show(Ui::MakeConfirmBox({
					.text = Text("LocalTranscriptionDeleteModelConfirm"),
					.confirmed = [=](Fn<void()> close) {
						close();
						ModelManager::Instance().remove(*model);
					},
					.confirmText = tr::lng_box_delete(),
				}));
			}));
			box->addButton(tr::lng_cancel(), [=] { box->closeBox(); });
		}));
	}
}

} // namespace

void ShowModels(not_null<Window::SessionController*> controller) {
	controller->show(Box([=](not_null<Ui::GenericBox*> box) {
		box->setTitle(Text("LocalTranscriptionModels"));
		box->setWidth(st::boxWideWidth);
		auto &manager = ModelManager::Instance();
		for (const auto &entry : kModels) {
			const auto model = &entry;
			const auto button = box->addRow(object_ptr<Ui::SettingsButton>(
				box,
				rpl::single(QString::fromLatin1(model->name)),
				st::settingsButtonNoIcon));
			button->setClickedCallback(crl::guard(controller, [=] {
				ModelActions(controller, model);
			}));
			const auto label = box->addRow(object_ptr<Ui::FlatLabel>(box, QString(), st::defaultFlatLabel));
			const auto progress = box->addRow(object_ptr<Ui::SlideWrap<Ui::RpWidget>>(
				box,
				object_ptr<Ui::RpWidget>(box)));
			const auto bar = progress->entity();
			bar->resize(bar->width(), st::lineWidth * 4);
			bar->setAttribute(Qt::WA_TransparentForMouseEvents);
			bar->paintRequest() | rpl::on_next([=] {
				auto painter = QPainter(bar);
				auto hq = PainterHighQualityEnabler(painter);
				const auto rect = QRectF(bar->rect());
				const auto radius = bar->height() / 2.;
				painter.setPen(Qt::NoPen);
				painter.setBrush(st::boxDividerBg->c);
				painter.drawRoundedRect(rect, radius, radius);
				const auto fraction = ModelManager::Instance().downloadedBytes(*model) / double(model->size);
				painter.setBrush(st::checkboxFg->c);
				painter.drawRoundedRect(QRectF(0., 0., rect.width() * fraction, rect.height()), radius, radius);
			}, bar->lifetime());
			const auto update = [=] {
				auto &manager = ModelManager::Instance();
				const auto showProgress = manager.busy(*model)
					|| (!Installed(*model) && manager.downloadedBytes(*model) > 0);
				auto text = Text(model->description) + '\n' + Size(*model)
					+ u" — "_q + manager.status(*model);
				if (showProgress) text += '\n' + manager.downloadDetails(*model);
				label->setText(text);
				progress->toggle(showProgress, anim::type::instant);
				bar->update();
			};
			update();
			manager.changes() | rpl::on_next(update, label->lifetime());
		}
		box->addRow(object_ptr<Ui::FlatLabel>(box, Text("LocalTranscriptionModelsInfo"), st::defaultFlatLabel));
		manager.errors() | rpl::on_next([=](const QString &error) {
			box->showToast(error);
		}, box->lifetime());
		box->addButton(tr::lng_close(), [=] { box->closeBox(); });
	}));
}

} // namespace Nx::Transcription
