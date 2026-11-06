#pragma once

#include "unigram/settings/server_sync_wire.h"

namespace Unigram::ServerSync::Resume {

[[nodiscard]] bool CanRestore(
	const Wire::Object &config,
	const Wire::Object &metadata,
	const Wire::Object &serverState);

[[nodiscard]] Sync::Client::Entries ReceiveEnvelope(
	const Wire::Object &config,
	const Wire::Object &envelope,
	const Wire::Object &head,
	const std::map<std::string, QByteArray> &writers,
	Wire::Object &metadata,
	bool restore);

} // namespace Unigram::ServerSync::Resume
