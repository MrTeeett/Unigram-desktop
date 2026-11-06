#pragma once

namespace Window { class SessionController; }
namespace Ui { class Show; }
namespace Settings::Builder { class SectionBuilder; }

namespace Unigram::Settings {

void AddXraySectionButton(
	::Settings::Builder::SectionBuilder &builder,
	not_null<Window::SessionController*> controller);
QString XrayLabel(const QString &ru, const QString &en);
void ShowXrayInput(std::shared_ptr<Ui::Show> show, int mode, const QString &key = {});
void CheckXrayNodes(std::shared_ptr<Ui::Show> show, const QString &key = {});
void ShowXraySubscriptions(std::shared_ptr<Ui::Show> show);
void ShowXrayQrImport(std::shared_ptr<Ui::Show> show);

} // namespace Unigram::Settings
