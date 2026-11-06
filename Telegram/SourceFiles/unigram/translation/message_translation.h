#pragma once
#include "unigram/translation/translation_settings.h"
#include "ui/text/text_entity.h"
#include "data/data_msg_id.h"
#include "spellcheck/spellcheck_types.h"
class HistoryItem;
namespace Iv { struct RichPage; }
namespace Ui { class PopupMenu; }
namespace Window { class SessionController; }
namespace Unigram::Translation {
[[nodiscard]] TextWithEntities MessageSource(not_null<const HistoryItem*> item);
[[nodiscard]] bool HasAuxiliarySource(not_null<const HistoryItem*> item);
[[nodiscard]] bool IsMessageTranslationPending(not_null<const HistoryItem*> item);
[[nodiscard]] TextWithEntities AuxiliaryText(not_null<const HistoryItem*> item, const TextWithEntities &source);
[[nodiscard]] TextWithEntities WithOriginal(const TextWithEntities &source, TextWithEntities translated, bool manual);
[[nodiscard]] const TextWithEntities *ManualText(not_null<const HistoryItem*> item);
[[nodiscard]] std::shared_ptr<const Iv::RichPage> ManualRichPage(not_null<const HistoryItem*> item);
[[nodiscard]] const TextWithEntities &PollText(not_null<const HistoryItem*> item, const QByteArray &option, const TextWithEntities &original);
[[nodiscard]] uint64 PollTranslationVersion(not_null<const HistoryItem*> item);
void TranslateMessage(not_null<HistoryItem*> item, LanguageId to, Provider provider, bool manual, Fn<void(bool)> done = nullptr);
void AddMessageTranslationActions(not_null<Ui::PopupMenu*> menu, not_null<Window::SessionController*> controller, not_null<HistoryItem*> item);
void AddSelectedTranslationAction(not_null<Ui::PopupMenu*> menu, not_null<Window::SessionController*> controller, std::vector<FullMsgId> ids);
[[nodiscard]] QString MessageContext(not_null<Main::Session*> session, uint64 peerId, int64 msgId, bool automatic);
} // namespace Unigram::Translation
