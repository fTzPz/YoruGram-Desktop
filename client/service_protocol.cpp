#include "service_protocol.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QUrlQuery>
#include <cmath>

namespace AriVpnClient::Service {
namespace {
bool Keys(const QJsonObject &o, const QStringList &expected) {
    const auto keys = o.keys();
    return QSet<QString>(keys.begin(), keys.end()) == QSet<QString>(expected.begin(), expected.end());
}
QString Uri(const Profile &p) {
    auto url = QUrl();
    url.setScheme(QStringLiteral("vless")); url.setHost(p.host); url.setPort(p.port); url.setUserName(p.uuid);
    auto query = QUrlQuery();
    for (const auto &item : QList<QPair<QString, QString>>{{"type", "tcp"}, {"security", "reality"},
        {"pbk", p.publicKey}, {"sni", p.serverName}, {"sid", p.shortId}, {"fp", "chrome"},
        {"flow", "xtls-rprx-vision"}, {"encryption", "none"}}) query.addQueryItem(item.first, item.second);
    url.setQuery(query);
    return url.toString(QUrl::FullyEncoded);
}
}

QStringList NormalizePrefixes(const QStringList &prefixes) {
    if (prefixes.isEmpty() || prefixes.size() > 64) return {};
    auto result = QStringList();
    for (const auto &text : prefixes) {
        if (text.size() > 64 || text.contains(u'%') || text != text.trimmed() || text.count(u'/') != 1) return {};
        const auto subnet = QHostAddress::parseSubnet(text);
        if (subnet.first.isNull() || subnet.second < 0) return {};
        const auto canonical = subnet.first.toString() + u'/' + QString::number(subnet.second);
        if (!result.contains(canonical)) result.push_back(canonical);
    }
    // DNS always travels through the tunnel, including split-prefix mode.
    for (const auto &dns : {QStringLiteral("1.1.1.1/32"), QStringLiteral("2606:4700:4700::1111/128")}) {
        if (!result.contains(dns)) result.push_back(dns);
    }
    return result;
}

std::optional<Request> ParseRequest(const QByteArray &data, qint64 now) {
    if (data.isEmpty() || data.size() > kMaximumMessage || !StrictJson(data)) return {};
    const auto document = QJsonDocument::fromJson(data);
    if (!document.isObject()) return {};
    const auto o = document.object();
    if (!o.value("version").isDouble() || o.value("version").toDouble() != 1) return {};
    const auto operation = o.value("operation").toString();
    if (operation != u"connect") {
        if (!Keys(o, {"version", "operation"})) return {};
        if (operation == u"status") return Request{Operation::Status};
        if (operation == u"disconnect") return Request{Operation::Disconnect};
        if (operation == u"recover") return Request{Operation::Recover};
        return {};
    }
    if ((!Keys(o, {"version", "operation", "uri", "expires_at", "prefixes"})
        && !Keys(o, {"version", "operation", "uri", "expires_at", "prefixes", "auto_reconnect"}))
        || !o.value("uri").isString() || !o.value("expires_at").isDouble()
        || !o.value("prefixes").isArray() || (o.contains("auto_reconnect") && !o.value("auto_reconnect").isBool())) return {};
    const auto number = o.value("expires_at").toDouble();
    if (number < 0 || number > 253402300799.0 || std::floor(number) != number) return {};
    const auto expiry = qint64(number);
    if (expiry && expiry <= now) return {};
    auto prefixes = QStringList();
    for (const auto &item : o.value("prefixes").toArray()) {
        if (!item.isString()) return {};
        prefixes.push_back(item.toString());
    }
    prefixes = NormalizePrefixes(prefixes);
    auto profile = ParseVless(o.value("uri").toString());
    if (!profile || prefixes.isEmpty()) return {};
    // The local service never grants an unlimited unattended session.
    return Request{Operation::Connect, std::move(profile), expiry ? qMin(expiry, now + 86400) : now + 86400, prefixes, o.value("auto_reconnect").toBool(false)};
}

QByteArray Command(const char *operation) {
    return QJsonDocument(QJsonObject{{"version", 1}, {"operation", QString::fromLatin1(operation)}}).toJson(QJsonDocument::Compact);
}
QByteArray ConnectRequest(const Profile &profile, qint64 expiresAt, const QStringList &prefixes, bool autoReconnect) {
    auto object = QJsonObject{{"version", 1}, {"operation", "connect"}, {"uri", Uri(profile)},
        {"expires_at", expiresAt}, {"prefixes", QJsonArray::fromStringList(prefixes)}};
    if (autoReconnect) object["auto_reconnect"] = true;
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QByteArray TunnelConfiguration(const Profile &profile, const QString &physicalInterface,
        const QStringList &prefixes, quint16 port, const QString &user, const QString &password) {
    auto root = QJsonDocument::fromJson(XrayConfiguration(profile, port, user, password)).object();
    auto inbounds = root.value("inbounds").toArray();
    inbounds.append(QJsonObject{{"tag", "system"}, {"protocol", "tun"}, {"settings", QJsonObject{
        {"name", QString::fromWCharArray(kAdapter)}, {"desc", "AriVPN"}, {"guid", kAdapterGuid}, {"mtu", 1400},
        {"gateway", QJsonArray{"198.18.25.1/30", "fd73:6172:6976:706e::1/126"}},
        {"dns", QJsonArray{"1.1.1.1", "2606:4700:4700::1111"}},
        {"autoSystemRoutingTable", QJsonArray::fromStringList(prefixes)},
        {"autoOutboundsInterface", physicalInterface}}}});
    root["inbounds"] = inbounds;
    // One encrypted outbound only. In particular there is no freedom fallback
    // or per-destination UDP routing whose decision could survive port reuse.
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}
}
