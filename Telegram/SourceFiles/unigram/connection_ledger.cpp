#include "unigram/connection_ledger.h"

#include <chrono>
#include <deque>
#include <mutex>
#include <optional>
#include <utility>

namespace Unigram::ConnectionLedger {
namespace {

struct State {
	std::mutex mutex;
	std::deque<Entry> entries;
	std::uint64_t nextSequence = 1;
};

[[nodiscard]] State &LedgerState() {
	static const auto result = new State();
	return *result;
}

[[nodiscard]] std::int64_t NowSeconds() {
	const auto elapsed = std::chrono::system_clock::now().time_since_epoch();
	const auto result = std::chrono::duration_cast<std::chrono::seconds>(
		elapsed).count();
	return (result < 0) ? 0 : result;
}

} // namespace

void RecordAttempt(
		const Contracts::NetworkPolicyRequest &request,
		const Contracts::NetworkPolicyResult &result) noexcept {
	try {
		auto &state = LedgerState();
		const auto lock = std::lock_guard(state.mutex);
		auto normalized = Contracts::NormalizeConnectionLedgerEntry(
			state.nextSequence,
			NowSeconds(),
			Contracts::ToWireName(request.purpose),
			request.endpointClass,
			request.route,
			Contracts::IsKnownConnectionLedgerDecision(result.decision)
				? std::optional{ Contracts::ToWireName(result.decision) }
				: std::nullopt,
			Contracts::IsKnownConnectionLedgerReason(result.reason)
				? std::optional{ Contracts::ToWireName(result.reason) }
				: std::nullopt);
		if (!normalized.accepted()) {
			return;
		}
		state.entries.push_back(std::move(*normalized.entry));
		++state.nextSequence;
		if (state.entries.size() > Contracts::kConnectionLedgerCapacity) {
			state.entries.pop_front();
		}
	} catch (...) {
		// Diagnostics must never change or crash a fail-closed policy result.
	}
}

std::vector<Entry> Snapshot() {
	auto &state = LedgerState();
	const auto lock = std::lock_guard(state.mutex);
	return { state.entries.begin(), state.entries.end() };
}

Summary CurrentSummary() {
	auto &state = LedgerState();
	const auto lock = std::lock_guard(state.mutex);
	return state.entries.empty()
		? Summary{}
		: Summary{
			.entryCount = state.entries.size(),
			.hasEntries = true,
			.lastReason = state.entries.back().reason,
		};
}

void Clear() {
	auto &state = LedgerState();
	const auto lock = std::lock_guard(state.mutex);
	state.entries.clear();
	state.nextSequence = 1;
}

} // namespace Unigram::ConnectionLedger
