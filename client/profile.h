#pragma once

#include <QByteArray>
#include <QList>
#include <QMap>
#include <QString>
#include <QStringList>
#include <QUrl>
#include <functional>
#include <optional>

class QNetworkAccessManager;

namespace AriVpnClient {

inline constexpr auto OrbitAccept = "application/vnd.arivpn.orbit.services+json, application/vnd.arivpn.orbit+json, application/json";

struct Profile {
    QString id;
    QString name;
    QString country;
    QString tier;
    QString host;
    int port = 0;
    QString uuid;
    QString serverName;
    QString publicKey;
    QString shortId;
    QMap<QString, QStringList> checks;
    qint64 checksUntil = 0;
    bool matchesChecks(const QString &network, const QString &scenario, qint64 now) const;
    bool operator==(const Profile &) const = default;
};

struct Subscription {
    QString title;
    qint64 expiresAt = 0;
    QList<Profile> profiles;
    bool operator==(const Subscription &) const = default;
};

struct ImportedSubscription {
    Subscription subscription;
    QByteArray payload;
};

bool StrictJson(const QByteArray &data);
std::optional<Profile> ParseVless(const QString &uri);
std::optional<Subscription> ParseSubscription(const QByteArray &data, qint64 now);
std::optional<Subscription> ParseNativeSubscription(const QByteArray &data, qint64 now);
QUrl SubscriptionUrl(const QString &input, const QString &origin);
QUrl ExternalSubscriptionUrl(const QString &input);
void FetchSubscription(QNetworkAccessManager *manager, const QUrl &url,
    std::function<void(std::optional<ImportedSubscription>, QString)> done, bool external = false);
QByteArray XrayConfiguration(const Profile &profile, quint16 port,
    const QString &user, const QString &password);

}
