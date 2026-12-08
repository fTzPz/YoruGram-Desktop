#pragma once
#include <cstdint>

namespace AriVpnClient::Service {
// In-memory, opt-in and finite. A successful probe never replenishes this budget.
class RecoveryBudget final {
public:
    static constexpr int MaximumAttempts = 6;
    void reset(bool enabled) { _enabled = enabled; _pending = false; _attempts = 0; _due = 0; }
    void cancel() { _enabled = false; _pending = false; _due = 0; }
    bool schedule(std::int64_t now, bool leaseValid, bool guardPresent, bool coreStopped) {
        if (!_enabled || _pending || !leaseValid || !guardPresent || !coreStopped || _attempts >= MaximumAttempts) return false;
        _due = now + (5000LL << _attempts++); _pending = true; return true;
    }
    bool begin(std::int64_t now, bool leaseValid, bool guardPresent) {
        if (!_enabled || !_pending || !leaseValid || !guardPresent || now < _due) return false;
        _pending = false; return true;
    }
    bool pending() const { return _pending; }
    int attempts() const { return _attempts; }
    std::int64_t due() const { return _due; }
private:
    bool _enabled = false, _pending = false;
    int _attempts = 0;
    std::int64_t _due = 0;
};
}
