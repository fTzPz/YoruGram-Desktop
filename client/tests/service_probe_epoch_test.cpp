#include "service_probe_epoch.h"
#include <cstdlib>
#include <iostream>

using namespace AriVpnClient::Service;
int main() {
    int checks = 0, ready = 0;
    const auto check = [&](bool value, const char *why) { if (!value) { std::cerr << why << '\n'; std::exit(1); } ++checks; };
    ProbeEpoch gate;
    auto old = gate.begin();
    const auto callback = [&](ProbeEpoch::Token token, bool verifying = true, bool running = true,
            bool stopping = false, bool shutdown = false) {
        if (gate.current(token, verifying, running, stopping, shutdown)) ++ready;
    };
    callback(old); check(ready == 1, "current real probe can produce ready");
    gate.cancel(); // fail -> stopCore -> recovering, guard and owner may still exist.
    callback(old); check(ready == 1, "failed probe cannot mark recovery ready");
    auto current = gate.begin();
    callback(old); check(ready == 1, "old TLS callback cannot complete a new probe");
    callback(current, false); check(ready == 1, "recovering/starting/idle state rejects TLS completion");
    callback(current, true, false); check(ready == 1, "core death rejects TLS completion before error handling");
    callback(current, true, true, true); check(ready == 1, "stop in progress dominates queued encrypted/readyRead");
    callback(current, true, true, false, true); check(ready == 1, "shutdown dominates queued result");
    callback(current); check(ready == 2, "fresh current TLS result accepted");
    gate.cancel(); // explicit Disconnect removes the interface/guard only after native stop.
    callback(current); check(ready == 2, "disconnect cancels late ready even with retained owner");
    current = gate.begin();
    callback(old); check(ready == 2, "old timeout cannot affect later explicit connect");
    callback(current); gate.cancel(); callback(current);
    check(ready == 3, "completed socket cannot publish twice after cancellation");
    std::cout << checks << " deterministic probe recovery/disconnect/epoch checks passed; no native TLS route claim\n";
}
