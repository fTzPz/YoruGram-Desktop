#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QUrl>
#include <functional>
#include <optional>

class QNetworkAccessManager;

namespace AriVpnClient {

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
void FetchSubscription(QNetworkAccessManager *manager, const QUrl &url,
    std::function<void(std::optional<ImportedSubscription>, QString)> done);
QByteArray XrayConfiguration(const Profile &profile, quint16 port,
    const QString &user, const QString &password);

}
