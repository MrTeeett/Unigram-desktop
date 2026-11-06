#pragma once

#include "unigram/contracts/unigram_local_folders.h"
#include "unigram/contracts/unigram_settings_file.h"
#include "data/data_chat_filters.h"

namespace Main { class Session; }
namespace Data { class Folder; }
namespace Dialogs { class Key; }

namespace Unigram::LocalFolders {

namespace Contract = Premium::Folders;
using Account = Sync::File::Account;

[[nodiscard]] bool Enabled(not_null<Main::Session*> session);
[[nodiscard]] QString FieldTitle(std::string_view key);
[[nodiscard]] QString Display(std::string_view key, std::string_view value);
[[nodiscard]] bool SetEnabled(not_null<Main::Session*> session, bool enabled);
[[nodiscard]] std::optional<std::string> State(const Account &account, std::string_view key);
[[nodiscard]] bool SetState(const Account &account, std::string_view key, std::string_view value, bool notify = true);
[[nodiscard]] bool Save(not_null<Main::Session*> session, const Data::ChatFilter &filter);
[[nodiscard]] bool Remove(not_null<Main::Session*> session, FilterId id);
[[nodiscard]] bool SaveOrder(not_null<Main::Session*> session, const std::vector<FilterId> &order);
[[nodiscard]] bool SavePins(not_null<Main::Session*> session, Data::Folder *folder);
[[nodiscard]] bool TogglePin(not_null<Main::Session*> session, Dialogs::Key key, bool pinned);
[[nodiscard]] bool Pinned(not_null<Main::Session*> session, Dialogs::Key key);
[[nodiscard]] bool Tags(not_null<Main::Session*> session);
[[nodiscard]] bool SetTags(not_null<Main::Session*> session, bool enabled);
[[nodiscard]] std::vector<Data::ChatFilter> Filters(not_null<Main::Session*> session);
void RestorePins(not_null<Main::Session*> session);
void Refresh(not_null<Main::Session*> session);

} // namespace Unigram::LocalFolders
