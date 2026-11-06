#include "unigram/settings/ghost_requests.h"

#include <cstdlib>
#include <iostream>

namespace {

using Request = MTP::details::SerializedRequest;
using Config = Unigram::Ghost::Contract::Config;
auto Checks = 0;

void Check(bool condition, const char *message) {
	++Checks;
	if (!condition) {
		std::cerr << message << '\n';
		std::exit(1);
	}
}

MTPInputPeer User(int64 id) {
	return MTP_inputPeerUser(MTP_long(id), MTP_long(123));
}

template <typename Method>
auto Reply(const Method &method, const Config &config) {
	auto request = Request::Serialize(method);
	const auto prepared = Unigram::Ghost::Prepare(config, request, 42, false);
	Check(bool(prepared.response), "Privacy request must receive a local response");
	auto from = prepared.response->constData();
	const auto end = from + prepared.response->size();
	auto result = typename Method::ResponseType();
	Check(result.read(from, end) && from == end, "Actual Telegram decoder must accept the local response");
	return result;
}

template <typename Method>
void Allowed(const Method &method, const Config &config) {
	auto request = Request::Serialize(method);
	const auto before = mtpBuffer(*request);
	const auto prepared = Unigram::Ghost::Prepare(config, request, 42, false);
	Check(!prepared.response && *request == before, "Allowed request remains byte identical");
}

MTPmessages_SendMessage Send(const MTPInputPeer &peer, bool scheduled) {
	return MTPmessages_SendMessage(
		MTP_flags(scheduled ? MTPmessages_SendMessage::Flags(MTPmessages_SendMessage::Flag::f_schedule_date)
			: MTPmessages_SendMessage::Flags()), peer, MTPInputReplyTo(), MTP_string("hello"),
		MTP_long(1), MTPReplyMarkup(), MTP_vector<MTPMessageEntity>(), MTP_int(123), MTP_int(0),
		MTPInputPeer(), MTPInputQuickReplyShortcut(), MTP_long(0), MTP_long(0), MTPSuggestedPost(), MTPInputRichMessage());
}

} // namespace

int main() {
	const auto hidden = Config{ 31, 0, true, {} };
	const auto off = Config();
	const auto exceptions = Config{ 31, 0, true, { { "user:7", 1 }, { "chat:7", 2 } } };
	const auto ids = MTP_vector<MTPint>(QVector<MTPint>{ MTP_int(10), MTP_int(11) });
	const auto read = MTPmessages_ReadHistory(User(8), MTP_int(99));
	const auto readReply = Reply(read, hidden);
	const auto &affected = readReply.c_messages_affectedMessages();
	Check(affected.vpts().v == -1 && affected.vpts_count().v == 0, "Local read must not advance server pts");
	Allowed(read, off);
	Allowed(MTPmessages_ReadHistory(User(7), MTP_int(99)), exceptions);
	auto authorized = Request::Serialize(read);
	Check(!Unigram::Ghost::Prepare(hidden, authorized, 42, true).response, "After-send read permit remains native");
	Reply(MTPmessages_ReadDiscussion(User(8), MTP_int(3), MTP_int(99)), hidden);
	const auto channel = MTP_inputChannel(MTP_long(7), MTP_long(123));
	Reply(MTPchannels_ReadHistory(channel, MTP_int(99)), exceptions);
	Reply(MTPchannels_ReadMessageContents(channel, ids), hidden);
	Reply(MTPmessages_ReadMessageContents(ids), hidden);
	auto contents = Request::Serialize(MTPmessages_ReadMessageContents(ids));
	const auto resolved = [](int32 id) { return id == 10 ? std::string("user:7") : std::string("user:8"); };
	Check(!Unigram::Ghost::Prepare(exceptions, contents, 42, false, resolved).response, "Content exception can still reach Telegram");
	auto from = contents->constData() + Request::kMessageBodyPosition + 1;
	auto filtered = MTPVector<MTPint>();
	Check(filtered.read(from, contents->constData() + contents->size()) && filtered.v.size() == 1
		&& filtered.v.front().v == 10, "Mixed content batch sends only excepted chats");
	const auto typing = MTPmessages_SetTyping(MTP_flags(MTPmessages_SetTyping::Flags()), User(7), MTP_int(0), MTP_sendMessageTypingAction());
	Reply(typing, exceptions);
	Allowed(MTPmessages_SetTyping(MTP_flags(MTPmessages_SetTyping::Flags()), MTP_inputPeerChat(MTP_long(7)), MTP_int(0), MTP_sendMessageUploadDocumentAction(MTP_int(50))), exceptions);
	Reply(MTPstories_ReadStories(User(8), MTP_int(9)), hidden);
	Reply(MTPstories_IncrementStoryViews(User(8), ids), hidden);
	Allowed(MTPstories_ReadStories(User(7), MTP_int(9)), exceptions);
	auto views = Request::Serialize(MTPmessages_GetMessagesViews(User(8), ids, MTP_bool(true)));
	Check(!Unigram::Ghost::Prepare(hidden, views, 42, false).response, "View count fetch remains native");
	Check(mtpTypeId(views->back()) == mtpc_boolFalse, "Do not increment views of a hidden read");
	Allowed(MTPmessages_GetMessagesViews(User(7), ids, MTP_bool(true)), exceptions);
	auto status = Request::Serialize(MTPaccount_UpdateStatus(MTP_bool(false)));
	Check(!Unigram::Ghost::Prepare(hidden, status, 42, false).response
		&& mtpTypeId(status->back()) == mtpc_boolTrue, "Send offline presence through normal request machinery");
	Allowed(MTPaccount_UpdateStatus(MTP_bool(false)), off);
	for (const auto scheduled : { false, true }) {
		auto send = Request::Serialize(Send(User(8), scheduled));
		const auto before = mtpBuffer(*send);
		const auto prepared = Unigram::Ghost::Prepare(hidden, send, 42, false);
		Check(!prepared.response && *send == before, "Normal/scheduled message payload remains unchanged");
		Check(bool(prepared.sentPeer) == !scheduled, "Only immediate sends trigger after-send behavior");
	}
	Allowed(MTPPing(MTP_long(1)), hidden);
	auto empty = Request();
	Check(!Unigram::Ghost::Relevant(empty) && !Unigram::Ghost::Prepare(hidden, empty, 42, false).response, "Empty request is safe");
	auto truncated = Request::Serialize(read);
	truncated->pop_back();
	Check(!Unigram::Ghost::Relevant(truncated) && !Unigram::Ghost::Prepare(hidden, truncated, 42, false).response, "Truncated storage is safe");
	auto padding = Request::Serialize(read);
	padding->push_back(1234);
	Check(bool(Unigram::Ghost::Prepare(hidden, padding, 42, false).response), "Parsing uses the body byte length rather than padded vector size");
	auto malformed = Request::Serialize(read);
	(*malformed)[Request::kMessageBodyPosition + 1] = mtpc_boolTrue;
	Check(!Unigram::Ghost::Prepare(hidden, malformed, 42, false).response, "Invalid peer is never parsed as a valid privacy request");
	std::cout << "PASS: Desktop actual serialized TL requests/replies, exceptions, mixed batches and scheduling: " << Checks << " assertions\n";
}
