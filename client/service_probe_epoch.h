#pragma once
#include <cstdint>

namespace AriVpnClient::Service {
// Every TLS socket/deadline captures its own token. Cancel invalidates even queued callbacks.
class ProbeEpoch final {
public:
    using Token = std::uint64_t;
    Token begin() { _active = true; return ++_generation; }
    void cancel() { _active = false; ++_generation; }
    bool current(Token token, bool verifying, bool coreRunning, bool stopping, bool shuttingDown) const {
        return _active && token == _generation && verifying && coreRunning && !stopping && !shuttingDown;
    }
private:
    Token _generation = 0;
    bool _active = false;
};
}
