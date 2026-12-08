#include "engine.h"
#include <QCoreApplication>
#include <QDateTime>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSslCertificate>
#include <QTextStream>
#include <QTimer>
#include <iostream>

using namespace AriVpnClient;

int main(int argc, char **argv) {
    auto app = QCoreApplication(argc, argv);
    const auto args = app.arguments();
    if (args.size() == 6 && (args[1] == u"--probe" || args[1] == u"--hold")) {
        auto file = QFile(args[2]);
        if (!file.open(QIODevice::ReadOnly)) return 4;
        const auto subscription = ParseSubscription(file.readAll(), QDateTime::currentSecsSinceEpoch());
        if (!subscription) return 4;
        auto tls = QSslConfiguration::defaultConfiguration();
        if (args[5] != u"system") {
            const auto ca = QSslCertificate::fromPath(args[5]);
            if (ca.isEmpty()) return 4;
            tls.setCaCertificates(ca);
        }
        auto engine = Engine();
        auto passed = false;
        auto loop = QEventLoop();
        QObject::connect(&engine, &Engine::changed, &loop, [&] {
            std::cerr << "Engine state " << int(engine.state()) << ": "
                << engine.message().toStdString() << '\n';
            if (engine.state() == Engine::State::Ready) {
                passed = engine.port() > 0 && engine.latency() >= 0
                    && !engine.proxyPassword().isEmpty();
                if (args[1] == u"--hold") {
                    std::cout << engine.processId() << std::endl;
                } else {
                    QTimer::singleShot(0, &loop, [&] { engine.stop(); });
                }
            } else if (engine.state() == Engine::State::Idle && passed) {
                loop.quit();
            } else if (engine.state() == Engine::State::Failed) {
                QTimer::singleShot(200, &loop, &QEventLoop::quit);
            }
        });
        QTimer::singleShot(18000, &loop, &QEventLoop::quit);
        engine.start(subscription->profiles.first(), subscription->expiresAt,
            args[3], QUrl(args[4]), tls);
        loop.exec();
        if (passed && engine.processId() == 0 && engine.proxyPassword().isEmpty()) {
            std::cout << "Real HTTPS through managed VLESS/REALITY, then child cleanup: PASS\n";
            return 0;
        }
        std::cout << "Connection rejected; no verified Ready result.\n";
        return 2;
    }
    auto count = 0;
    auto failures = 0;
    const auto check = [&](bool ok, const char *name) {
        ++count;
        if (!ok) { ++failures; std::cerr << "FAIL: " << name << '\n'; }
    };
    const auto key = QByteArray(32, 'P').toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    const auto uri = QStringLiteral("vless://9a449d0b-2532-42d2-b7c8-d8789ddc5f4d@vpn.example:443?type=tcp&security=reality&pbk=%1&sni=cover.example&sid=0123456789abcdef&fp=chrome&flow=xtls-rprx-vision&encryption=none#AriVPN").arg(QString::fromLatin1(key));
    const auto profile = ParseVless(uri);
    check(profile.has_value(), "valid VLESS");
    check(!ParseVless(QString(uri).replace("security=reality", "security=none")), "insecure transport");
    check(!ParseVless(QString(uri).replace("type=tcp", "type=ws")), "unsupported transport");
    check(!ParseVless(QString(uri).replace("#", "&sni=evil.example#")), "duplicate query");
    check(!ParseVless(QString(uri).replace("#", "&%73ni=evil.example#")), "encoded duplicate query");
    check(!ParseVless(QString(uri).replace("#", "&allowInsecure=1#")), "unknown option");
    check(!ParseVless(QString(uri).replace(":443?", ":0?")), "zero port");
    check(!ParseVless(QString(uri).replace("42d2", "12d2")), "UUID not v4");
    check(!ParseVless(QString(uri).replace("sid=0123456789abcdef", "sid=abc")), "odd short id");
    check(!ParseVless(QString(uri).replace("sni=cover.example", "sni=127.0.0.1")), "SNI not DNS");
    check(!ParseVless(QString(uri).replace("#AriVPN", "#%0aevil")), "control label");
    check(!ParseVless(QString(uri).replace("pbk=" + QString::fromLatin1(key), "pbk=" + QString(43, u'A'))), "zero public key");
    check(!ParseVless(QString(uri).replace("@vpn", ":secret@vpn")), "unexpected password");
    check(!ParseVless(uri + QString(4096, u'x')), "URI size bound");
    const auto now = QDateTime::currentSecsSinceEpoch();
    const auto server = QJsonObject{{"id", "de-one"}, {"name", "Our server"},
        {"country", "DE"}, {"tier", "FREE"}, {"transport", "vless_reality"}, {"uri", uri}};
    const auto document = QJsonObject{{"version", 1}, {"title", "AriVPN"},
        {"expires_at", now + 3600}, {"servers", QJsonArray{server}}};
    const auto bytes = QJsonDocument(document).toJson(QJsonDocument::Compact);
    check(ParseSubscription(bytes, now).has_value(), "valid managed manifest");
    check(!ParseSubscription(bytes, now + 3601), "expired manifest");
    check(ParseSubscription(uri.toUtf8(), now)->expiresAt == 0, "raw URI has unknown expiry");
    auto extra = document; extra.insert("outbounds", QJsonArray{});
    check(!ParseSubscription(QJsonDocument(extra).toJson(), now), "arbitrary config forbidden");
    auto duplicates = document; duplicates.insert("servers", QJsonArray{server, server});
    check(!ParseSubscription(QJsonDocument(duplicates).toJson(), now), "duplicate nodes");
    auto fractional = document; fractional.insert("expires_at", double(now) + .5);
    check(!ParseSubscription(QJsonDocument(fractional).toJson(), now), "fractional expiry");
    auto empty = document; empty.insert("servers", QJsonArray{});
    check(!ParseSubscription(QJsonDocument(empty).toJson(), now), "empty manifest");
    auto repeated = bytes; repeated.replace("\"version\":1", "\"version\":1,\"version\":1");
    check(!ParseSubscription(repeated, now), "duplicate JSON keys");
    repeated = bytes; repeated.replace("\"version\":1", "\"version\":1,\"ver\\u0073ion\":1");
    check(!ParseSubscription(repeated, now), "escaped duplicate JSON keys");
    check(!ParseSubscription(QByteArray(1024 * 1024 + 1, ' '), now), "document bound");
    const auto origin = QStringLiteral("https://vpn.example");
    const auto link = origin + QStringLiteral("/v1/vpn/sub/") + QString(43, u'A');
    check(!SubscriptionUrl(link, origin).isEmpty(), "own subscription URL");
    check(SubscriptionUrl(link, origin).query() == u"format=arigram", "typed format requested");
    check(SubscriptionUrl(link, QString()).isEmpty(), "unconfigured origin");
    check(SubscriptionUrl(QString(link).replace("vpn.example", "attacker.example"), origin).isEmpty(), "foreign origin");
    check(SubscriptionUrl(link + "?format=arigram&format=arigram", origin).isEmpty(), "duplicate format");
    check(SubscriptionUrl(link + "#secret", origin).isEmpty(), "URL fragment");
    check(SubscriptionUrl(QString(link).replace("https://", "http://"), origin).isEmpty(), "cleartext URL");
    check(SubscriptionUrl(QString(link).replace("https://", "https://user:pass@"), origin).isEmpty(), "URL credentials");
    const auto config = QJsonDocument::fromJson(XrayConfiguration(*profile, 12345,
        QStringLiteral("local-user"), QStringLiteral("local-password"))).object();
    check(config.value("inbounds").toArray()[0].toObject().value("listen").toString() == u"127.0.0.1", "loopback listener");
    check(config.value("inbounds").toArray()[0].toObject().value("settings").toObject().value("auth").toString() == u"password", "SOCKS auth");
    check(config.value("outbounds").toArray().size() == 1, "no direct fallback");
    check(!QJsonDocument(config).toJson().contains("allowInsecure"), "TLS cannot be disabled by profile");
    auto engine = Engine();
    engine.start(*profile, now + 60, QStringLiteral("/missing/core"), QUrl(QStringLiteral("https://example.com")));
    check(engine.state() == Engine::State::Failed && engine.processId() == 0, "missing core fails closed");
    check(engine.proxyPassword().isEmpty(), "failed engine clears credentials");
    std::cout << count - failures << '/' << count << " client checks passed\n";
    return failures ? 1 : 0;
}
