#pragma once
#include "iv/iv_rich_page.h"
#include "lang/translate_provider.h"
#include <QtCore/QObject>
namespace Ui { class PopupMenu; }
namespace Unigram::Translation {
class ArticleTranslation final : public QObject {
public:
	explicit ArticleTranslation(not_null<Main::Session*> session);
	void addMenu(not_null<Ui::PopupMenu*> menu,
		std::shared_ptr<const Iv::RichPage> source,
		Fn<void(std::shared_ptr<const Iv::RichPage>)> display);
	void cancel();
private:
	not_null<Main::Session*> _session;
	std::unique_ptr<Ui::TranslateProvider> _provider;
	std::shared_ptr<const Iv::RichPage> _source;
	std::shared_ptr<const Iv::RichPage> _translated;
	uint64 _revision = 0;
	uint64 _request = 0;
	bool _enabled = false;
	bool _pending = false;
	Fn<void()> _restore;
	rpl::lifetime _lifetime;
};
} // namespace Unigram::Translation
