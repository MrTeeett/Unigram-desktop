#pragma once

#include "unigram/contracts/unigram_connection_ledger_entry.h"
#include "unigram/contracts/unigram_network_policy.h"

#include <cstddef>
#include <vector>

namespace Unigram::ConnectionLedger {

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

} // namespace Unigram::ConnectionLedger
