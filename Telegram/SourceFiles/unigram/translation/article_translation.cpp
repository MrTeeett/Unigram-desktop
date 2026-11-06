#include "unigram/translation/article_translation.h"
#include "unigram/translation/translation_settings.h"
#include "unigram/translation/cloud_translate_provider.h"
#include "unigram/translation/rich_translation.h"
#include "boxes/translate_box.h"
#include "lang/translate_mtproto_provider.h"
#include "main/main_session.h"
#include "ui/widgets/popup_menu.h"
#include "window/window_session_controller.h"
#include "styles/style_menu_icons.h"
#include <QtCore/QPointer>

namespace Unigram::Translation {
ArticleTranslation::ArticleTranslation(not_null<Main::Session*> session) : _session(session) {
	Changes() | rpl::on_next([=] {
		const auto restore = _restore;
		cancel();
		_enabled = false;
		_translated = nullptr;
		if (restore) restore();
	}, _lifetime);
}
void ArticleTranslation::cancel() {
	++_request;
	_pending = false;
	_restore = nullptr;
	_provider.reset();
}
void ArticleTranslation::addMenu(not_null<Ui::PopupMenu*> menu,
		std::shared_ptr<const Iv::RichPage> source,
		Fn<void(std::shared_ptr<const Iv::RichPage>)> display) {
	if (!source) return;
	if (source != _source || _revision != Revision()) {
		cancel();
		_source = source;
		_translated = nullptr;
		_revision = Revision();
		_enabled = false;
	}
	_restore = [=] { display(source); };
	const auto weak = QPointer<ArticleTranslation>(this);
	menu->addAction(String(_enabled || _pending ? u"UndoTranslate"_q : u"Translate"_q), [=] {
		if (!weak) return;
		if (_enabled || _pending) {
			cancel();
			_enabled = false;
			display(source);
			return;
		}
		if (_translated && _revision == Revision()) {
			_enabled = true;
			display(_translated);
			return;
		}
		const auto provider = ArticleProvider();
		_provider = provider == Provider::kTelegram ? Ui::CreateMTProtoTranslateProvider(_session)
			: CreateCloudTranslateProvider(_session, provider);
		_pending = true;
		const auto request = ++_request;
		const auto target = Option(u"TransToLang"_q).toString();
		TranslateRichPage(_provider.get(), {}, target.isEmpty() ? Ui::ChooseTranslateTo(LanguageId())
			: LanguageId::FromName(target), source, [=](std::shared_ptr<const Iv::RichPage> page) {
			if (!weak || request != _request || _revision != Revision()) return;
			_pending = false;
			if (page) {
				_translated = page;
				_enabled = true;
				display(page);
			} else if (const auto window = _session->tryResolveWindow()) {
				window->showToast(String(u"TranslateFailed"_q));
			}
		});
	}, &st::menuIconTranslate);
}
} // namespace Unigram::Translation
