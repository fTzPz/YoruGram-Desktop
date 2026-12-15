#include "engine.h"
#include "native_pairing.h"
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
#ifdef Q_OS_WIN
#include "subscription_vault.h"
#include <QTemporaryDir>
#endif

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
    check(!ParseSubscription(bytes, now)->profiles.first().matchesChecks("wifi", "", now), "v1 has no tested network");
    auto orbit = document;
    auto testedServer = server;
    testedServer.insert("checks", QJsonObject{{"wifi", QJsonArray{"youtube"}}, {"t2_mobile", QJsonArray{"access"}}});
    testedServer.insert("checks_until", now + 60);
    orbit.insert("version", 2);
    orbit.insert("servers", QJsonArray{testedServer});
    const auto orbitSubscription = ParseSubscription(QJsonDocument(orbit).toJson(), now);
    check(orbitSubscription && orbitSubscription->profiles.first().matchesChecks("wifi", "youtube", now), "fresh Wi-Fi qualification");
    check(orbitSubscription && !orbitSubscription->profiles.first().matchesChecks("t2_mobile", "youtube", now), "separate mobile qualification");
    check(orbitSubscription && !orbitSubscription->profiles.first().matchesChecks("wifi", "youtube", now + 60), "stale qualification");
    testedServer.insert("checks", QJsonObject{{"wifi", QJsonArray{"chatgpt", "discord", "telegram", "tiktok"}}});
    orbit.insert("version", 3);
    orbit.insert("servers", QJsonArray{testedServer});
    const auto services = ParseSubscription(QJsonDocument(orbit).toJson(), now);
    check(services && services->profiles.first().matchesChecks("wifi", "chatgpt", now), "service v3 qualification");
    check(services && !services->profiles.first().matchesChecks("t2_mobile", "chatgpt", now), "service network isolation");
    orbit.insert("version", 2);
    check(!ParseSubscription(QJsonDocument(orbit).toJson(), now), "v2 rejects extended services");
    testedServer.insert("checks", QJsonObject{{"unrecognized", QJsonArray{"access"}}});
    orbit.insert("servers", QJsonArray{testedServer});
    check(!ParseSubscription(QJsonDocument(orbit).toJson(), now), "unknown network rejected");
    check(!ParseSubscription(bytes, now + 3601), "expired manifest");
    const auto raw = ParseSubscription(uri.toUtf8(), now);
    check(raw && raw->expiresAt == 0 && !raw->profiles.first().id.isEmpty(), "raw URI has unknown expiry and stable id");
    const auto uri2 = QString(uri).replace("@vpn.example", "@second.example");
    const auto list = uri.toUtf8() + "\r\n" + uri2.toUtf8() + "\n";
    const auto plainList = ParseSubscription(list, now);
    check(plainList && plainList->profiles.size() == 2, "plain multiline local import");
    for (const auto encoded : {list.toBase64(), list.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)}) {
        const auto parsedList = ParseSubscription(encoded, now);
        check(parsedList && plainList && *parsedList == *plainList, "canonical Base64 local list");
    }
    check(!ParseSubscription((uri.toUtf8() + "\n" + uri.toUtf8()).toBase64(), now), "duplicate local endpoint rejected");
    check(!ParseSubscription((list + "https://example.test/").toBase64(), now), "mixed local list rejected");
    check(!ParseSubscription(bytes.toBase64(), now), "Base64 managed manifest rejected");
    check(!ParseSubscription(list.toBase64().toBase64(), now), "nested encoding rejected");
    check(!ParseSubscription(QByteArray("A==="), now), "bad padding rejected");
    check(!ParseSubscription((uri.toUtf8() + "\n" + QByteArray(1, char(0xff))).toBase64(), now), "invalid UTF-8 rejected");
    check(!ParseNativeSubscription(list.toBase64(), now), "native manifest cannot be local list");
    auto largeList = QByteArray();
    for (int i = 0; i < 1024; ++i) {
        largeList += QString(uri).replace("@vpn.example", QStringLiteral("@node%1.example").arg(i)).toUtf8() + "\n";
    }
    const auto large = ParseSubscription(largeList, now);
    check(large && large->profiles.size() == 1024, "large local catalogue");
    const auto largeEncoded = ParseSubscription(largeList.toBase64(), now);
    check(largeEncoded && largeEncoded->profiles.size() == 1024, "large Base64 catalogue");
    check(!ParseSubscription(largeList + uri.toUtf8(), now), "too many distinct local profiles");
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
    auto nativeServer = server;
    nativeServer.remove("uri");
    nativeServer.insert("host", QStringLiteral("2001:db8::1"));
    nativeServer.insert("port", 443);
    nativeServer.insert("uuid", profile->uuid);
    nativeServer.insert("server_name", profile->serverName);
    nativeServer.insert("public_key", profile->publicKey);
    nativeServer.insert("short_id", profile->shortId);
    nativeServer.insert("fingerprint", QStringLiteral("chrome"));
    nativeServer.insert("flow", QStringLiteral("xtls-rprx-vision"));
    auto nativeDocument = document;
    nativeDocument.insert("servers", QJsonArray{nativeServer});
    const auto nativeBytes = QJsonDocument(nativeDocument).toJson(QJsonDocument::Compact);
    const auto native = ParseNativeSubscription(nativeBytes, now);
    check(native && native->profiles.first().host == u"2001:db8::1", "native manifest direct IPv6 fields");
    check(!ParseNativeSubscription(nativeBytes, now + 3601), "native manifest expiry");
    check(!ParseNativeSubscription(bytes, now) && !ParseSubscription(nativeBytes, now), "native and legacy wire formats are distinct");
    nativeServer.insert("port", 443.5);
    nativeDocument.insert("servers", QJsonArray{nativeServer});
    check(!ParseNativeSubscription(QJsonDocument(nativeDocument).toJson(), now), "fractional native port rejected");
    const auto external = QStringLiteral("https://vpn.example/fixture-only?token=sample");
    check(!ExternalSubscriptionUrl(external).isEmpty(), "explicit external HTTPS source");
    check(ExternalSubscriptionUrl(QString(external).replace("https:", "http:")).isEmpty(), "external HTTP rejected");
    check(ExternalSubscriptionUrl(QString(external).replace("vpn.example", "127.0.0.1")).isEmpty(), "external IP rejected");
    check(ExternalSubscriptionUrl(QString(external).replace("vpn.example", "user@vpn.example")).isEmpty(), "external userinfo rejected");
    check(ExternalSubscriptionUrl(QString(external).replace("vpn.example", "vpn.example:443")).isEmpty(), "external explicit port rejected");
    check(ExternalSubscriptionUrl(external + "#fragment").isEmpty(), "external fragment rejected");
    check(ExternalSubscriptionUrl("https://vpn.example/v1/vpn/sub/" + QString(43, u'A')).isEmpty(), "managed route not treated as external");
    const auto origin = QStringLiteral("https://vpn.example");
    const auto link = origin + QStringLiteral("/v1/vpn/sub/") + QString(43, u'A');
    check(!SubscriptionUrl(link, origin).isEmpty(), "own subscription URL");
    check(SubscriptionUrl(link, origin).query() == u"format=arigram", "typed format requested");
    check(SubscriptionUrl(link + "?format=plain", origin).query() == u"format=arigram", "plain link normalizes to managed JSON");
    check(SubscriptionUrl(link, QString()).isEmpty(), "unconfigured origin");
    check(SubscriptionUrl(QString(link).replace("vpn.example", "attacker.example"), origin).isEmpty(), "foreign origin");
    check(SubscriptionUrl(link + "?format=arigram&format=arigram", origin).isEmpty(), "duplicate format");
    check(SubscriptionUrl(link + "#secret", origin).isEmpty(), "URL fragment");
    check(SubscriptionUrl(QString(link).replace("https://", "http://"), origin).isEmpty(), "cleartext URL");
    check(SubscriptionUrl(QString(link).replace("https://", "https://user:pass@"), origin).isEmpty(), "URL credentials");
    const auto originWithPort = QStringLiteral("https://vpn.example:8443");
    const auto linkWithPort = QString(link).replace(origin, originWithPort);
    check(!SubscriptionUrl(linkWithPort, originWithPort).isEmpty() && SubscriptionUrl(linkWithPort, origin).isEmpty(),
        "legacy subscription requires exact explicitly configured port");
    check(!NativeOrigin(originWithPort).isEmpty() && NativeOrigin(origin + '/').isEmpty()
        && NativeOrigin(origin + "?ignore=1").isEmpty() && NativeOrigin(originWithPort + '0').isEmpty()
        && NativeOrigin(QStringLiteral("https://user@vpn.example")).isEmpty(), "native origin exact HTTPS authority");
#ifdef Q_OS_WIN
    const auto directory = QTemporaryDir();
    check(directory.isValid(), "temporary vault directory");
    if (directory.isValid()) {
        const auto path = directory.filePath(QStringLiteral("subscription.dpapi"));
        const auto url = SubscriptionUrl(link, origin);
        {
            const auto vault = SubscriptionVault(directory.path());
            check(vault.available() && !vault.exists(), "vault initially empty");
            check(vault.save(bytes, url), "DPAPI save");
            auto encrypted = QFile(path);
            const auto opened = encrypted.open(QIODevice::ReadOnly);
            const auto ciphertext = encrypted.readAll();
            encrypted.close();
            check(opened && !ciphertext.isEmpty() && !ciphertext.contains(link.toUtf8())
                && !ciphertext.contains(profile->uuid.toUtf8()), "credentials absent in file bytes");
            const auto other = SubscriptionVault(directory.path());
            check(!other.available() && !other.remove(), "second window cannot delete vault");
            check(!vault.save(QByteArray(1024 * 1024 + 1, 'x'), url), "oversized write rejected");
        }
        const auto vault = SubscriptionVault(directory.path());
        const auto restored = vault.load(origin, now);
        check(restored && restored->imported.payload == bytes && restored->source == url,
            "same account restores manifest and refresh URL");
        check(vault.load(QString(), now).has_value(), "manually approved source restores without configured origin");
        check(!vault.load(QStringLiteral("https://other.example"), now), "changed service origin rejected");
        check(!vault.load(origin, now + 3601), "expired saved manifest rejected");
        check(vault.save(uri.toUtf8(), {}), "offline profile replaces saved HTTPS subscription");
        const auto offline = vault.load(origin, now);
        check(offline && offline->source.isEmpty() && offline->imported.payload == uri.toUtf8(),
            "offline profile has no previous refresh URL");
        auto corrupted = QFile(path);
        const auto rewritten = corrupted.open(QIODevice::ReadWrite) && corrupted.seek(corrupted.size() / 2);
        const auto value = corrupted.read(1);
        const auto modified = rewritten && !value.isEmpty() && corrupted.seek(corrupted.pos() - 1)
            && corrupted.write(QByteArray(1, char(value.front() ^ 0x7f))) == 1;
        corrupted.close();
        check(modified && !vault.load(origin, now), "modified ciphertext rejected");
        check(vault.remove() && !vault.exists() && !vault.load(origin, now) && vault.remove(),
            "forget removes the file and is idempotent");
        const auto token = QByteArray(32, 't').toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
        const auto trustedOrigin = NativeOrigin(originWithPort);
        check(vault.saveNative(trustedOrigin, {token, false}) && vault.hasNative() && !vault.exists(),
            "native bearer uses separate DPAPI file");
        auto nativeFile = QFile(directory.filePath(QStringLiteral("pairing.dpapi")));
        const auto nativeOpened = nativeFile.open(QIODevice::ReadOnly);
        const auto encryptedBearer = nativeFile.readAll();
        nativeFile.close();
        const auto credential = vault.loadNative(trustedOrigin);
        check(nativeOpened && !encryptedBearer.isEmpty() && !encryptedBearer.contains(token)
            && credential && credential->token == token && !credential->revoking, "native token stored encrypted");
        check(!vault.loadNative(NativeOrigin(origin)), "native bearer cannot restore at another port");
        check(vault.saveNative(trustedOrigin, {token, true}), "store pending revocation before network request");
        const auto revoking = vault.loadNative(trustedOrigin);
        check(revoking && revoking->revoking && vault.removeNative() && !vault.hasNative(),
            "revocation intent survives restart and can then be removed");
        const auto proof = QByteArray(32, 'p').toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
        check(vault.saveNative(trustedOrigin, {token, false, proof}), "save cancellation intent separately from sign-out");
        const auto canceling = vault.loadNative(trustedOrigin);
        check(canceling && canceling->token == token && canceling->cancellationProof == proof && !canceling->revoking,
            "cancellation proof and bearer survive restart together");
        check(!vault.saveNative(trustedOrigin, {token, true, proof})
            && !vault.saveNative(trustedOrigin, {token, false, QByteArray("bad")}), "invalid cancellation state rejected");
        check(vault.removeNative() && !vault.hasNative(), "confirmed cancellation removes checkpoint");
        const auto cloudPayload = QByteArray("{\"fixture\":\"separate-cloud-capability\"}");
        check(vault.saveNative(trustedOrigin, {token, false}) && vault.saveCloud(cloudPayload) && vault.hasCloud(),
            "Cloud has an independent DPAPI file beside native VPN");
        auto cloudFile = QFile(directory.filePath(QStringLiteral("cloud.dpapi")));
        check(cloudFile.open(QIODevice::ReadOnly), "Cloud ciphertext can be inspected without decrypting");
        const auto cloudCiphertext = cloudFile.readAll(); cloudFile.close();
        check(!cloudCiphertext.contains("separate-cloud-capability") && vault.loadCloud() == cloudPayload,
            "Cloud capability round-trips encrypted under the Windows user");
        check(!vault.saveCloud(QByteArray(32769, 'x')) && !vault.saveCloud("{\"x\":1,\"x\":2}"),
            "Cloud vault rejects oversized or ambiguous JSON before encryption");
        check(vault.removeCloud() && !vault.hasCloud() && vault.removeCloud() && vault.loadNative(trustedOrigin).has_value(),
            "Cloud revoke removes only Cloud and leaves VPN login intact");
        check(vault.removeNative(), "native fixture cleanup");
    }
#endif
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
