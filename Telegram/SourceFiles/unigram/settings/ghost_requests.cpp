#include "unigram/settings/ghost_requests.h"

namespace Unigram::Ghost {
namespace {

struct Body {
	const mtpPrime *from;
	const mtpPrime *end;
};

std::optional<Body> RequestBody(const MTP::details::SerializedRequest &request) {
	using Request = MTP::details::SerializedRequest;
	if (!request || request->size() <= Request::kMessageBodyPosition) return std::nullopt;
	const auto bytes = uint32(request->at(Request::kMessageLengthPosition));
	if (!bytes || bytes % sizeof(mtpPrime)) return std::nullopt;
	const auto words = bytes / sizeof(mtpPrime);
	if (words > uint32(request->size() - Request::kMessageBodyPosition)) return std::nullopt;
	const auto from = request->constData() + Request::kMessageBodyPosition;
	return Body{ from, from + words };
}

std::string Key(const MTPInputPeer &peer, int64 self) {
	switch (peer.type()) {
	case mtpc_inputPeerSelf: return "user:" + std::to_string(self);
	case mtpc_inputPeerUser: return "user:" + std::to_string(peer.c_inputPeerUser().vuser_id().v);
	case mtpc_inputPeerUserFromMessage: return "user:" + std::to_string(peer.c_inputPeerUserFromMessage().vuser_id().v);
	case mtpc_inputPeerChat: return "chat:" + std::to_string(peer.c_inputPeerChat().vchat_id().v);
	case mtpc_inputPeerChannel: return "channel:" + std::to_string(peer.c_inputPeerChannel().vchannel_id().v);
	case mtpc_inputPeerChannelFromMessage: return "channel:" + std::to_string(peer.c_inputPeerChannelFromMessage().vchannel_id().v);
	default: return {};
	}
}

std::string Key(const MTPInputChannel &peer) {
	switch (peer.type()) {
	case mtpc_inputChannel: return "channel:" + std::to_string(peer.c_inputChannel().vchannel_id().v);
	case mtpc_inputChannelFromMessage: return "channel:" + std::to_string(peer.c_inputChannelFromMessage().vchannel_id().v);
	default: return {};
	}
}

template <typename Request>
bool Valid(Body body) {
	auto from = body.from;
	auto value = Request();
	return value.read(from, body.end) && from == body.end;
}

std::optional<MTPInputPeer> Peer(Body body, bool flags) {
	auto from = body.from + 1;
	if (flags) {
		if (from == body.end) return std::nullopt;
		++from;
	}
	auto peer = MTPInputPeer();
	return peer.read(from, body.end) ? std::make_optional(std::move(peer)) : std::nullopt;
}

std::optional<MTPInputChannel> Channel(Body body) {
	auto from = body.from + 1;
	auto peer = MTPInputChannel();
	return peer.read(from, body.end) ? std::make_optional(std::move(peer)) : std::nullopt;
}

template <typename Reply>
mtpBuffer Response(const Reply &reply) {
	auto result = mtpBuffer();
	tl::boxed<Reply>(reply).write(result);
	return result;
}

} // namespace

bool Relevant(const MTP::details::SerializedRequest &request) {
	const auto body = RequestBody(request);
	if (!body) return false;
	switch (mtpTypeId(*body->from)) {
	case mtpc_account_updateStatus:
	case mtpc_messages_setTyping:
	case mtpc_messages_readHistory:
	case mtpc_messages_readMessageContents:
	case mtpc_messages_readDiscussion:
	case mtpc_channels_readHistory:
	case mtpc_channels_readMessageContents:
	case mtpc_messages_getMessagesViews:
	case mtpc_stories_readStories:
	case mtpc_stories_incrementStoryViews:
	case mtpc_messages_sendMessage:
	case mtpc_messages_sendMedia:
	case mtpc_messages_sendMultiMedia:
	case mtpc_messages_sendInlineBotResult: return true;
	default: return false;
	}
}

Prepared Prepare(
		const Contract::Config &config,
		MTP::details::SerializedRequest &request,
		int64 self,
		bool authorized,
		const std::function<std::string(int32)> &readPeer) {
	auto result = Prepared();
	const auto body = RequestBody(request);
	if (!body || !Relevant(request)) return result;
	const auto position = MTP::details::SerializedRequest::kMessageBodyPosition;
	const auto type = mtpTypeId(request->at(position));
	const auto local = [](mtpBuffer reply) { return Prepared{ .response = std::move(reply) }; };
	const auto affected = [] { return Response(MTP_messages_affectedMessages(MTP_int(-1), MTP_int(0))); };
	const auto peer = Peer(*body, type == mtpc_messages_setTyping || type == mtpc_messages_sendMessage
		|| type == mtpc_messages_sendMedia || type == mtpc_messages_sendMultiMedia || type == mtpc_messages_sendInlineBotResult);
	const auto key = peer ? Key(*peer, self) : std::string();
	switch (type) {
	case mtpc_account_updateStatus:
		if (config.hides(Contract::kOnline) && Valid<MTPaccount_UpdateStatus>(*body)) {
			(*request)[position + 1] = mtpc_boolTrue;
		}
		break;
	case mtpc_messages_setTyping:
		if (peer && config.blocksTyping(key) && Valid<MTPmessages_SetTyping>(*body)) return local(Response(MTP_bool(true)));
		break;
	case mtpc_messages_readHistory:
		if (!authorized && peer && config.blocksRead(key) && Valid<MTPmessages_ReadHistory>(*body)) return local(affected());
		break;
	case mtpc_messages_readMessageContents:
		if (!authorized && config.hides(Contract::kRead) && Valid<MTPmessages_ReadMessageContents>(*body)) {
			auto from = body->from + 1;
			auto ids = MTPVector<MTPint>();
			if (!ids.read(from, body->end)) break;
			auto allowed = QVector<MTPint>();
			for (const auto &id : ids.v) {
				if (readPeer && !config.blocksRead(readPeer(id.v))) allowed.push_back(id);
			}
			if (allowed.isEmpty()) return local(affected());
			if (allowed.size() != ids.v.size()) {
				request = MTP::details::SerializedRequest::Serialize(MTPmessages_ReadMessageContents(MTP_vector<MTPint>(allowed)));
			}
		}
		break;
	case mtpc_messages_readDiscussion:
		if (!authorized && peer && config.blocksRead(key) && Valid<MTPmessages_ReadDiscussion>(*body)) return local(Response(MTP_bool(true)));
		break;
	case mtpc_channels_readHistory:
	case mtpc_channels_readMessageContents:
		if (!authorized) {
			const auto channel = Channel(*body);
			const auto valid = type == mtpc_channels_readHistory ? Valid<MTPchannels_ReadHistory>(*body)
				: Valid<MTPchannels_ReadMessageContents>(*body);
			if (channel && valid && config.blocksRead(Key(*channel))) return local(Response(MTP_bool(true)));
		}
		break;
	case mtpc_messages_getMessagesViews:
		if (peer && config.blocksRead(key) && Valid<MTPmessages_GetMessagesViews>(*body)) {
			(*request)[position + (body->end - body->from) - 1] = mtpc_boolFalse;
		}
		break;
	case mtpc_stories_readStories:
		if (peer && config.blocksStories(key) && Valid<MTPstories_ReadStories>(*body)) return local(Response(MTP_vector<MTPint>(QVector<MTPint>())));
		break;
	case mtpc_stories_incrementStoryViews:
		if (peer && config.blocksStories(key) && Valid<MTPstories_IncrementStoryViews>(*body)) return local(Response(MTP_bool(true)));
		break;
	case mtpc_messages_sendMessage:
	case mtpc_messages_sendMedia:
	case mtpc_messages_sendMultiMedia:
	case mtpc_messages_sendInlineBotResult:
		if (peer) {
			const auto valid = type == mtpc_messages_sendMessage ? Valid<MTPmessages_SendMessage>(*body)
				: type == mtpc_messages_sendMedia ? Valid<MTPmessages_SendMedia>(*body)
				: type == mtpc_messages_sendMultiMedia ? Valid<MTPmessages_SendMultiMedia>(*body)
				: Valid<MTPmessages_SendInlineBotResult>(*body);
			if (valid && !(uint32(request->at(position + 1)) & (1U << 10))) result.sentPeer = *peer;
		}
		break;
	}
	return result;
}

} // namespace Unigram::Ghost
