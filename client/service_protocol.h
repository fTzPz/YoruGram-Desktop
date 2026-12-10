#pragma once

#include "profile.h"
#include <QHostAddress>
#include <QStringList>

namespace AriVpnClient::Service {
constexpr int kMaximumMessage = 16384;
constexpr int kHeartbeatSeconds = 15;
inline constexpr auto kPipe = "AriVPN.Service.v1";
inline constexpr auto kName = L"AriVPNSystemTunnel";
inline constexpr auto kAdapter = L"AriVPN System";
inline constexpr auto kAdapterGuid = "b93de988-8e3c-4a2e-84b2-0ae9c3aa8635";

enum class Operation { Connect, Disconnect, Status, Recover };
struct Request {
    Operation operation = Operation::Status;
    std::optional<Profile> profile;
    qint64 expiresAt = 0;
    QStringList prefixes;
    bool autoReconnect = false;
};
std::optional<Request> ParseRequest(const QByteArray &data, qint64 now);
QByteArray ConnectRequest(const Profile &profile, qint64 expiresAt, const QStringList &prefixes, bool autoReconnect = false);
QByteArray Command(const char *operation);
QByteArray TunnelConfiguration(const Profile &profile, const QString &physicalInterface,
    const QStringList &prefixes, quint16 healthPort, const QString &healthUser, const QString &healthPassword);
QStringList NormalizePrefixes(const QStringList &prefixes);
}
