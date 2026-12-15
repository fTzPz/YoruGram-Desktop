#include "profile.h"

#include <QDateTime>
#include <QCryptographicHash>
#include <QStringDecoder>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSet>
#include <QTimer>
#include <QUrlQuery>
#include <cmath>

namespace AriVpnClient {
namespace {
constexpr auto kMaxBytes = 1024 * 1024;

bool CleanText(const QString &text, int maximum) {
    if (text.isEmpty() || text.size() > maximum) return false;
    for (const auto c : text) {
        if (c.unicode() < 32 || c.unicode() == 127
            || c.category() == QChar::Other_Format) return false;
    }
    return true;
}

bool DnsName(const QString &text) {
    static const auto pattern = QRegularExpression(
        QStringLiteral("\\A(?=.{1,253}\\z)[a-zA-Z0-9](?:[a-zA-Z0-9-]{0,61}[a-zA-Z0-9])?(?:\\.[a-zA-Z0-9](?:[a-zA-Z0-9-]{0,61}[a-zA-Z0-9])?)+\\z"));
    return pattern.match(text).hasMatch();
}

bool ValidEndpoint(const Profile &profile) {
    static const auto uuid = QRegularExpression(QStringLiteral(
        "\\A[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}\\z"));
    static const auto keyPattern = QRegularExpression(QStringLiteral("\\A[A-Za-z0-9_-]{43}\\z"));
    static const auto shortPattern = QRegularExpression(QStringLiteral("\\A(?:[a-f0-9]{2}){1,8}\\z"));
    const auto encoded = profile.publicKey.toLatin1();
    const auto decoded = QByteArray::fromBase64(encoded, QByteArray::Base64UrlEncoding);
    return (DnsName(profile.host) || !QHostAddress(profile.host).isNull()) && !profile.host.contains(u'%')
        && profile.port >= 1 && profile.port <= 65535 && uuid.match(profile.uuid).hasMatch()
        && DnsName(profile.serverName) && QHostAddress(profile.serverName).isNull()
        && keyPattern.match(profile.publicKey).hasMatch() && decoded.size() == 32
        && decoded != QByteArray(32, '\0')
        && decoded.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals) == encoded
        && shortPattern.match(profile.shortId).hasMatch();
}

bool Keys(const QJsonObject &object, const QSet<QString> &expected) {
    const auto list = object.keys();
    return QSet<QString>(list.begin(), list.end()) == expected;
}

bool ReadChecks(Profile &profile, const QJsonValue &value, const QJsonValue &expiry, bool services) {
    static const auto networks = QSet<QString>{"wifi", "t2_mobile", "mts_mobile", "beeline_mobile",
        "megafon_mobile", "yota_mobile", "other_mobile"};
    auto scenarios = QSet<QString>{"access", "youtube", "messengers", "fast", "gaming"};
    if (services) scenarios.unite(QSet<QString>{"chatgpt", "tiktok", "discord", "telegram"});
    if (!value.isObject() || !expiry.isDouble()) return false;
    const auto deadline = expiry.toDouble();
    const auto checks = value.toObject();
    if (deadline < 0 || deadline > 253402300799.0 || std::floor(deadline) != deadline
        || (checks.isEmpty() != (deadline == 0))) return false;
    for (auto iter = checks.constBegin(); iter != checks.constEnd(); ++iter) {
        if (!networks.contains(iter.key()) || !iter.value().isArray()) return false;
        const auto entries = iter.value().toArray();
        if (entries.isEmpty() || entries.size() > scenarios.size()) return false;
        auto &selected = profile.checks[iter.key()];
        for (const auto &entry : entries) {
            const auto key = entry.toString();
            if (!scenarios.contains(key) || selected.contains(key)) return false;
            selected.append(key);
        }
    }
    profile.checksUntil = qint64(deadline);
    return true;
}

bool NoDuplicateKeys(const QByteArray &data) {
    struct Frame { bool object = false; bool wantsKey = false; QSet<QString> keys; };
    auto stack = QList<Frame>();
    for (auto i = 0; i < data.size(); ++i) {
        const auto c = data[i];
        if (c == '{' || c == '[') {
            if (stack.size() >= 16) return false;
            stack.push_back({c == '{', c == '{', {}});
        } else if (c == '}' || c == ']') {
            if (stack.isEmpty()) return false;
            stack.removeLast();
        } else if (c == ',' && !stack.isEmpty() && stack.last().object) {
            stack.last().wantsKey = true;
        } else if (c == '"') {
            const auto start = i;
            for (++i; i < data.size(); ++i) {
                if (data[i] == '\\') ++i;
                else if (data[i] == '"') break;
            }
            if (i >= data.size()) return false;
            if (!stack.isEmpty() && stack.last().object && stack.last().wantsKey) {
                const auto json = QJsonDocument::fromJson("[" + data.mid(start, i - start + 1) + "]");
                if (!json.isArray() || json.array().size() != 1) return false;
                const auto key = json.array().first().toString();
                if (stack.last().keys.contains(key)) return false;
                stack.last().keys.insert(key);
                stack.last().wantsKey = false;
            }
        }
    }
    return stack.isEmpty();
}

std::optional<Profile> ParseNativeNode(const QJsonObject &node) {
    if (!Keys(node, {QStringLiteral("id"), QStringLiteral("name"), QStringLiteral("country"),
        QStringLiteral("tier"), QStringLiteral("transport"), QStringLiteral("host"),
        QStringLiteral("port"), QStringLiteral("server_name"), QStringLiteral("public_key"),
        QStringLiteral("short_id"), QStringLiteral("uuid"), QStringLiteral("fingerprint"),
        QStringLiteral("flow")}) || node.value("fingerprint").toString() != u"chrome"
        || node.value("flow").toString() != u"xtls-rprx-vision") return {};
    auto profile = Profile{QString(), QString(), QString(), QString(), node.value("host").toString(),
        node.value("port").toInt(), node.value("uuid").toString(), node.value("server_name").toString(),
        node.value("public_key").toString(), node.value("short_id").toString()};
    if (!ValidEndpoint(profile)) return {};
    return profile;
}

}

bool StrictJson(const QByteArray &data) {
    return NoDuplicateKeys(data) && !QJsonDocument::fromJson(data).isNull();
}

std::optional<Profile> ParseVless(const QString &uri) {
    if (uri.size() > 4096 || uri.contains(u'\n') || uri.contains(u'\r')) return {};
    const auto url = QUrl(uri, QUrl::StrictMode);
    if (!url.isValid() || url.scheme() != u"vless" || !url.password().isEmpty() || !url.path().isEmpty()) return {};
    const auto items = QUrlQuery(url).queryItems(QUrl::FullyDecoded);
    auto query = QMap<QString, QString>();
    for (const auto &item : items) {
        if (query.contains(item.first)) return {};
        query.insert(item.first, item.second);
    }
    const auto expected = QSet<QString>{QStringLiteral("type"), QStringLiteral("security"),
        QStringLiteral("pbk"), QStringLiteral("sni"), QStringLiteral("sid"), QStringLiteral("fp"),
        QStringLiteral("flow"), QStringLiteral("encryption")};
    const auto list = query.keys();
    if (QSet<QString>(list.begin(), list.end()) != expected
        || query.value("type") != u"tcp" || query.value("security") != u"reality"
        || query.value("fp") != u"chrome" || query.value("flow") != u"xtls-rprx-vision"
        || query.value("encryption") != u"none") return {};
    auto name = url.fragment(QUrl::FullyDecoded);
    if (name.isEmpty()) name = url.host();
    if (!CleanText(name, 80)) return {};
    auto profile = Profile{QString(), name, QString(), QString(), url.host(), url.port(),
        url.userName(), query.value("sni"), query.value("pbk"), query.value("sid")};
    if (!ValidEndpoint(profile)) return {};
    return profile;
}

namespace {

// Local imports are intentionally separate from authenticated network manifests.
std::optional<Subscription> ParseLocalList(QByteArray text) {
    if (!text.startsWith("vless://")) {
        text.replace(" ", "").replace("\t", "").replace("\r", "").replace("\n", "");
        static const auto alphabet = QRegularExpression(QStringLiteral("\\A[A-Za-z0-9+/_-]+={0,2}\\z"));
        if (!alphabet.match(QString::fromLatin1(text)).hasMatch()) return {};
        const auto standard = text.contains('+') || text.contains('/');
        const auto urlSafe = text.contains('-') || text.contains('_');
        if (standard && urlSafe) return {};
        const auto encoding = urlSafe ? QByteArray::Base64UrlEncoding : QByteArray::Base64Encoding;
        const auto decoded = QByteArray::fromBase64Encoding(text, encoding | QByteArray::AbortOnBase64DecodingErrors);
        if (!decoded) return {};
        const auto canonical = decoded.decoded.toBase64(encoding);
        const auto unpadded = decoded.decoded.toBase64(encoding | QByteArray::OmitTrailingEquals);
        if (text != canonical && text != unpadded) return {};
        text = decoded.decoded.trimmed();
    }
    if (!text.startsWith("vless://")) return {};
    auto utf8 = QStringDecoder(QStringDecoder::Utf8);
    const QString decodedText = utf8(text);
    if (utf8.hasError()) return {};
    auto result = Subscription{QStringLiteral("VLESS"), 0, {}};
    auto ids = QSet<QString>();
    for (const auto &line : decodedText.split(u'\n')) {
        const auto trimmed = line.trimmed();
        if (trimmed.isEmpty()) continue;
        auto profile = ParseVless(trimmed);
        if (!profile || result.profiles.size() >= 1024) return {};
        const auto identity = (profile->host + u':' + QString::number(profile->port)
            + u'/' + profile->serverName + u'/' + profile->publicKey).toUtf8();
        profile->id = QString::fromLatin1(QCryptographicHash::hash(identity, QCryptographicHash::Sha256).toHex());
        if (ids.contains(profile->id)) return {};
        ids.insert(profile->id);
        result.profiles.push_back(*profile);
    }
    if (result.profiles.isEmpty()) return {};
    return result;
}

std::optional<Subscription> ParseManifest(const QByteArray &data, qint64 now, bool native) {
    if (data.isEmpty() || data.size() > kMaxBytes) return {};
    const auto trimmed = data.trimmed();
    if (!NoDuplicateKeys(trimmed)) return {};
    const auto document = QJsonDocument::fromJson(trimmed);
    if (!document.isObject()) return {};
    const auto root = document.object();
    const auto services = root.value("version").toDouble() == 3;
    const auto orbit = services || root.value("version").toDouble() == 2;
    if (!Keys(root, {QStringLiteral("version"), QStringLiteral("title"),
        QStringLiteral("expires_at"), QStringLiteral("servers")})
        || !root.value("version").isDouble() || (!orbit && root.value("version").toDouble() != 1)
        || !CleanText(root.value("title").toString(), 80)
        || !root.value("expires_at").isDouble() || !root.value("servers").isArray()) return {};
    const auto expires = root.value("expires_at").toDouble();
    if (expires <= now || expires > 253402300799.0 || std::floor(expires) != expires) return {};
    const auto servers = root.value("servers").toArray();
    if (servers.isEmpty() || servers.size() > 512) return {};
    auto result = Subscription{root.value("title").toString(), qint64(expires), {}};
    auto ids = QSet<QString>();
    static const auto idPattern = QRegularExpression(QStringLiteral("\\A[a-z0-9][a-z0-9-]{0,31}\\z"));
    static const auto countryPattern = QRegularExpression(QStringLiteral("\\A[A-Z]{2}\\z"));
    for (const auto &entry : servers) {
        if (!entry.isObject()) return {};
        auto node = entry.toObject();
        const auto checks = orbit ? node.take(QStringLiteral("checks")) : QJsonValue();
        const auto checksUntil = orbit ? node.take(QStringLiteral("checks_until")) : QJsonValue();
        if ((!native && !Keys(node, {QStringLiteral("id"), QStringLiteral("name"), QStringLiteral("country"),
            QStringLiteral("tier"), QStringLiteral("transport"), QStringLiteral("uri")}))
            || node.value("transport").toString() != u"vless_reality"
            || !idPattern.match(node.value("id").toString()).hasMatch()
            || ids.contains(node.value("id").toString())
            || !CleanText(node.value("name").toString(), 80)
            || !countryPattern.match(node.value("country").toString()).hasMatch()
            || (node.value("tier").toString() != u"FREE" && node.value("tier").toString() != u"PREMIUM")) return {};
        auto profile = native ? ParseNativeNode(node) : ParseVless(node.value("uri").toString());
        if (!profile) return {};
        if (orbit && !ReadChecks(*profile, checks, checksUntil, services)) return {};
        profile->id = node.value("id").toString();
        profile->name = node.value("name").toString();
        profile->country = node.value("country").toString();
        profile->tier = node.value("tier").toString();
        ids.insert(profile->id);
        result.profiles.push_back(*profile);
    }
    return result;
}

}

bool Profile::matchesChecks(const QString &network, const QString &scenario, qint64 now) const {
    if (network.isEmpty() && scenario.isEmpty()) return true;
    if (now >= checksUntil) return false;
    if (!network.isEmpty()) {
        const auto iter = checks.constFind(network);
        return iter != checks.cend() && (scenario.isEmpty() || iter.value().contains(scenario));
    }
    for (const auto &entries : checks) if (entries.contains(scenario)) return true;
    return false;
}

std::optional<Subscription> ParseSubscription(const QByteArray &data, qint64 now) {
    if (data.isEmpty() || data.size() > kMaxBytes) return {};
    const auto trimmed = data.trimmed();
    if (trimmed.startsWith('{')) return ParseManifest(trimmed, now, false);
    return ParseLocalList(trimmed);
}

std::optional<Subscription> ParseNativeSubscription(const QByteArray &data, qint64 now) {
    return ParseManifest(data, now, true);
}

QUrl SubscriptionUrl(const QString &input, const QString &origin) {
    const auto base = QUrl(origin, QUrl::StrictMode);
    const auto url = QUrl(input.trimmed(), QUrl::StrictMode);
    static const auto pathPattern = QRegularExpression(QStringLiteral("\\A/v1/vpn/sub/[A-Za-z0-9_-]{43}\\z"));
    if (!base.isValid() || base.scheme() != u"https" || !DnsName(base.host())
        || !base.userInfo().isEmpty() || base.port() == 0 || !base.path().isEmpty()
        || base.hasQuery() || base.hasFragment() || !url.isValid()
        || url.scheme() != base.scheme() || url.host() != base.host()
        || url.port() != base.port() || !url.userInfo().isEmpty() || url.hasFragment()
        || !pathPattern.match(url.path(QUrl::FullyEncoded)).hasMatch()) return {};
    const auto query = QUrlQuery(url).queryItems(QUrl::FullyDecoded);
    if (!query.isEmpty() && (query.size() != 1 || query[0].first != u"format"
        || (query[0].second != u"arigram" && query[0].second != u"vless" && query[0].second != u"plain"))) return {};
    auto result = url;
    result.setQuery(QStringLiteral("format=arigram"));
    return result;
}

QUrl ExternalSubscriptionUrl(const QString &input) {
    if (input.size() > 2048) return {};
    const auto url = QUrl(input.trimmed(), QUrl::StrictMode);
    if (!url.isValid() || url.scheme() != u"https" || !DnsName(url.host())
        || !QHostAddress(url.host()).isNull() || !url.userInfo().isEmpty()
        || url.port() != -1 || url.hasFragment() || url.path().size() < 2
        || url.path(QUrl::FullyDecoded).startsWith(u"/v1/vpn/sub/")) return {};
    return url;
}

void FetchSubscription(QNetworkAccessManager *manager, const QUrl &url,
        std::function<void(std::optional<ImportedSubscription>, QString)> done, bool external) {
    auto request = QNetworkRequest(url);
    request.setRawHeader("Accept", external ? "text/plain, application/octet-stream" : OrbitAccept);
    request.setRawHeader("Accept-Encoding", "identity");
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    request.setRawHeader("Cache-Control", "no-store");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual);
    const auto reply = manager->get(request);
    reply->setReadBufferSize(kMaxBytes + 1);
    QObject::connect(reply, &QNetworkReply::readyRead, reply, [reply] {
        if (reply->bytesAvailable() > kMaxBytes) reply->abort();
    });
    QObject::connect(reply, &QNetworkReply::finished, manager, [reply, done = std::move(done), external] {
        const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        auto result = std::optional<ImportedSubscription>();
        if (reply->error() == QNetworkReply::NoError && status == 200) {
            auto payload = reply->readAll();
            const auto now = QDateTime::currentSecsSinceEpoch();
            auto parsed = external && !payload.trimmed().startsWith('{')
                ? ParseSubscription(payload, now)
                : external ? std::optional<Subscription>() : ParseManifest(payload, now, false);
            if (parsed && (!external || parsed->expiresAt == 0)) {
                result = ImportedSubscription{std::move(*parsed), std::move(payload)};
            }
        }
        const auto reason = external ? QStringLiteral("Внешний список не загружен или содержит неподдерживаемые профили.")
            : status == 503 ? QStringLiteral("Узлы ещё не подтвердили доступ. Обновите позже.")
            : (status == 404 || status == 410) ? QStringLiteral("Ссылка недействительна или срок доступа истёк.")
            : QStringLiteral("Подписка не загружена. Проверьте источник, срок и соединение.");
        reply->deleteLater();
        done(std::move(result), reason);
    });
    QTimer::singleShot(8000, reply, [reply] { if (!reply->isFinished()) reply->abort(); });
}

QByteArray XrayConfiguration(const Profile &profile, quint16 port,
        const QString &user, const QString &password) {
    const auto account = QJsonObject{{"id", profile.uuid}, {"encryption", "none"}, {"flow", "xtls-rprx-vision"}};
    const auto reality = QJsonObject{{"serverName", profile.serverName}, {"fingerprint", "chrome"},
        {"password", profile.publicKey}, {"shortId", profile.shortId}};
    const auto stream = QJsonObject{{"network", "raw"}, {"security", "reality"}, {"realitySettings", reality}};
    const auto outbound = QJsonObject{{"tag", "vpn"}, {"protocol", "vless"},
        {"settings", QJsonObject{{"vnext", QJsonArray{QJsonObject{{"address", profile.host},
            {"port", profile.port}, {"users", QJsonArray{account}}}}}}}, {"streamSettings", stream}};
    const auto inbound = QJsonObject{{"tag", "local"}, {"listen", "127.0.0.1"},
        {"port", int(port)}, {"protocol", "socks"},
        {"settings", QJsonObject{{"auth", "password"}, {"accounts", QJsonArray{
            QJsonObject{{"user", user}, {"pass", password}}}}, {"udp", false}}}};
    return QJsonDocument(QJsonObject{{"log", QJsonObject{{"loglevel", "none"}}},
        {"inbounds", QJsonArray{inbound}}, {"outbounds", QJsonArray{outbound}}}).toJson(QJsonDocument::Compact);
}

}
