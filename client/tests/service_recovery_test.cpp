#include "service_recovery.h"
#include <iostream>
#include <cstdlib>

using namespace AriVpnClient::Service;
int main() {
    auto checks = 0;
    const auto check = [&](bool value, const char *why) { if (!value) { std::cerr << why << '\n'; std::exit(1); } ++checks; };
    RecoveryBudget budget;
    check(!budget.schedule(0, true, true, true), "recovery defaults OFF");
    budget.reset(true);
    check(!budget.schedule(0, false, true, true) && budget.attempts() == 0, "expiry/heartbeat denial cannot consume or authorize start");
    check(!budget.schedule(0, true, false, true) && budget.attempts() == 0, "unknown/absent guard forbids retry");
    check(!budget.schedule(0, true, true, false) && budget.attempts() == 0, "native stop acknowledgement required");
    std::int64_t now = 100;
    for (int attempt = 0; attempt < RecoveryBudget::MaximumAttempts; ++attempt) {
        check(budget.schedule(now, true, true, true), "schedule one bounded retry");
        const auto due = now + (5000LL << attempt);
        check(budget.pending() && budget.attempts() == attempt + 1 && budget.due() == due, "exponential delay and consumption");
        check(!budget.schedule(now + 1, true, true, true) && budget.attempts() == attempt + 1, "duplicate failure cannot queue another retry");
        check(!budget.begin(due - 1, true, true), "backoff cannot be skipped");
        check(!budget.begin(due, false, true) && !budget.begin(due, true, false), "lease and guard rechecked at attempt boundary");
        check(budget.begin(due, true, true) && !budget.pending(), "one authorized attempt begins");
        check(!budget.begin(due, true, true), "attempt consumed exactly once");
        now = due + 30'000; // Even a long healthy interval does not refill the budget.
    }
    check(!budget.schedule(now, true, true, true) && budget.attempts() == 6, "six attempt limit survives temporary recovery");
    budget.reset(true); check(budget.schedule(now, true, true, true), "only new explicit connect resets budget");
    budget.cancel(); check(!budget.begin(now + 500'000, true, true) && !budget.schedule(now, true, true, true), "OFF/logout/expiry cancels queued and future starts");
    budget.reset(false); check(!budget.schedule(now, true, true, true), "new default connection stays manual");
    std::cout << checks << " deterministic finite recovery budget checks passed; no native WFP claim\n";
}
