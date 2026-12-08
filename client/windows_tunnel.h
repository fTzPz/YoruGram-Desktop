#pragma once
#include "service_protocol.h"
#include <QString>
#include <memory>

namespace AriVpnClient::Service {
class WindowsTunnel final {
public:
    WindowsTunnel();
    ~WindowsTunnel();
    bool initialize(const QString &coreDirectory);
    enum class Guard { Clear, Present, Unknown };
    Guard guard() const;
    bool blocked() const;
    bool createAdapter();
    // Replacement is one WFP transaction: failure aborts to the previous guard.
    bool arm(const QString &corePath, const QHostAddress &endpoint, quint16 port, const QStringList &prefixes, bool replaceExisting = false);
    bool release(); // Only explicit disconnect/recovery calls this.
    void removeAdapter();
    QString physicalInterface(const QHostAddress &endpoint) const;
    QString error() const;
private:
    struct Impl;
    std::unique_ptr<Impl> _impl;
};
bool TrustedServiceInstallation(const QString &executable);
bool ProtectedServiceDirectory(const QString &directory);
bool VerifiedFile(const QString &path, const QByteArray &sha256, qint64 maximum);
}
