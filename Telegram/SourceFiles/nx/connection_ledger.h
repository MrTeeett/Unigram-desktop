#pragma once

#include "nx/contracts/nx_connection_ledger_entry.h"
#include "nx/contracts/nx_network_policy.h"

#include <cstddef>
#include <vector>

namespace Nx::ConnectionLedger {

using Entry = Contracts::ConnectionLedgerEntry;

struct Summary {
	std::size_t entryCount = 0;
	bool hasEntries = false;
	Contracts::NetworkDecisionReason lastReason =
		Contracts::NetworkDecisionReason::kInvalidRequest;
};

void RecordAttempt(
	const Contracts::NetworkPolicyRequest &request,
	const Contracts::NetworkPolicyResult &result) noexcept;

[[nodiscard]] std::vector<Entry> Snapshot();
[[nodiscard]] Summary CurrentSummary();
void Clear();

} // namespace Nx::ConnectionLedger
