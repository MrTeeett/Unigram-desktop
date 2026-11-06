#pragma once

#include "unigram/contracts/unigram_ghost_mode.h"
#include "mtproto/details/mtproto_serialized_request.h"
#include <functional>

namespace Unigram::Ghost {

struct Prepared {
	std::optional<mtpBuffer> response;
	std::optional<MTPInputPeer> sentPeer;
};

[[nodiscard]] Prepared Prepare(
	const Contract::Config &config,
	MTP::details::SerializedRequest &request,
	int64 self,
	bool authorized,
	const std::function<std::string(int32)> &readPeer = {});

[[nodiscard]] bool Relevant(const MTP::details::SerializedRequest &request);

} // namespace Unigram::Ghost
