#pragma once

#include "unigram/contracts/unigram_settings_file.h"
#include "unigram/settings/settings_transfer_state.h"

#include <QtCore/QString>
#include "rpl/producer.h"

namespace Main { class Session; }

namespace Unigram::SettingsTransfer {

[[nodiscard]] bool RecoverBeforeStartup();
[[nodiscard]] std::optional<Sync::Contracts::Selection> Selection();
[[nodiscard]] bool Select(std::string id, bool category, Sync::Contracts::Direction direction);
[[nodiscard]] bool Selected(const Sync::Contracts::Field &field, const Sync::Contracts::Selection &selection);
[[nodiscard]] bool SetSelected(std::string id, bool enabled);
[[nodiscard]] bool SetSelected(const std::vector<std::string> &ids, bool enabled);
[[nodiscard]] rpl::producer<> SelectionChanges();
[[nodiscard]] bool Transferable(const Sync::Contracts::Field &field);
[[nodiscard]] QString FieldTitle(const Sync::Contracts::Field &field);
[[nodiscard]] QString SelectionTitle(const Sync::Contracts::Field &field);
[[nodiscard]] QString Display(const Sync::Contracts::Field &field, std::string_view value);
[[nodiscard]] Sync::File::Account Account(not_null<Main::Session*> session);
[[nodiscard]] std::optional<Sync::File::Document> Snapshot(not_null<Main::Session*> session);
[[nodiscard]] std::optional<Sync::File::Document> SyncSnapshot(not_null<Main::Session*> session);
[[nodiscard]] std::optional<Sync::File::Preview> SyncPreview(
	not_null<Main::Session*> session,
	const Sync::File::Document &document,
	const std::set<std::string> &deleted);
[[nodiscard]] std::optional<Sync::File::Preview> Preview(
	not_null<Main::Session*> session,
	const Sync::File::Document &document,
	const std::set<std::string> &replace);
[[nodiscard]] Sync::File::ApplyResult Apply(
	not_null<Main::Session*> session,
	const Sync::File::Preview &preview,
	const std::set<std::string> &approved);

} // namespace Unigram::SettingsTransfer
