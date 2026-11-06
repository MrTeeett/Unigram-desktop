#pragma once

#include "unigram/settings/server_sync_wire.h"

namespace Unigram::ServerSync::Recovery {

[[nodiscard]] Wire::Object Backup(
	const Wire::Object &config,
	Sync::File::Account account,
	const Wire::Object &remote);
[[nodiscard]] Wire::Object Enroll(
	Wire::Object &config,
	Sync::File::Account account,
	const Wire::Object &remote);

} // namespace Unigram::ServerSync::Recovery
