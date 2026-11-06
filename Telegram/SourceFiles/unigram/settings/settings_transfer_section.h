#pragma once

namespace Settings::Builder { class SectionBuilder; }
namespace Window { class SessionController; }
namespace Unigram::Sync::File { struct Document; }

namespace Unigram::Settings {
void AddSettingsTransferSectionButton(::Settings::Builder::SectionBuilder &builder);
void ShowSettingsTransfer(not_null<Window::SessionController*> controller);
void ShowSettingsImportPreview(not_null<Window::SessionController*> controller, const Sync::File::Document &document, Fn<void()> preparing = nullptr, Fn<void()> applied = nullptr, Fn<void()> closed = nullptr);
} // namespace Unigram::Settings
