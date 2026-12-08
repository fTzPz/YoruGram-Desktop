#include "service_protocol.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <iostream>

using namespace AriVpnClient;
using namespace AriVpnClient::Service;
int main(int argc, char **argv) {
    auto app = QCoreApplication(argc, argv);
    auto count = 0;
    const auto check = [&](bool ok, const char *name) { if (!ok) { std::cerr << name << '\n'; std::exit(1); } ++count; };
    const auto profile = ParseVless(QStringLiteral("vless://9a449d0b-2532-42d2-b7c8-d8789ddc5f4d@vpn.example:443?type=tcp&security=reality&pbk=UFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFBQUFA&sni=cover.example&sid=0123456789abcdef&fp=chrome&flow=xtls-rprx-vision&encryption=none"));
    check(profile.has_value(), "fixture");
    if (app.arguments().contains(QStringLiteral("--emit-tun-config"))) {
        std::cout << TunnelConfiguration(*profile, "Ethernet", NormalizePrefixes({"0.0.0.0/0", "::/0"}),
            12345, "test", "fixture").toStdString();
        return 0;
    }
    const auto request = ConnectRequest(*profile, 1500, {"0.0.0.0/0", "::/0"});
    const auto parsed = ParseRequest(request, 1000);
    check(parsed && parsed->operation == Operation::Connect && parsed->profile->host == profile->host && parsed->expiresAt == 1500, "round trip");
    check(parsed && !parsed->autoReconnect, "legacy/default reconnect OFF");
    const auto automatic = ParseRequest(ConnectRequest(*profile, 1500, {"0.0.0.0/0", "::/0"}, true), 1000);
    check(automatic && automatic->autoReconnect, "explicit opt-in reconnect");
    check(ParseRequest(Command("status"), 1000)->operation == Operation::Status, "status");
    check(ParseRequest(Command("disconnect"), 1000)->operation == Operation::Disconnect, "disconnect");
    check(ParseRequest(Command("recover"), 1000)->operation == Operation::Recover, "recover");
    check(!ParseRequest(Command("execute"), 1000), "no arbitrary command");
    check(!ParseRequest("{\"version\":1,\"operation\":\"status\",\"operation\":\"recover\"}", 1000), "duplicate command");
    check(!ParseRequest("{\"version\":1,\"operation\":\"status\",\"path\":\"evil\"}", 1000), "no path");
    check(!ParseRequest(QByteArray(kMaximumMessage + 1, ' '), 1000), "bounded message");
    auto object = QJsonDocument::fromJson(request).object();
    const auto rejects = [&](const char *key, QJsonValue value) {
        auto o = object; o[QString::fromLatin1(key)] = value;
        return !ParseRequest(QJsonDocument(o).toJson(), 1000);
    };
    check(rejects("version", 2), "future version rejected");
    check(rejects("expires_at", 1000), "expired");
    check(rejects("expires_at", -1), "negative expiry");
    check(rejects("expires_at", 1001.1), "fractional expiry");
    check(rejects("expires_at", "1500"), "typed expiry");
    check(rejects("uri", "vless://not-valid"), "strict profile");
    check(rejects("auto_reconnect", "true"), "typed reconnect flag");
    check(rejects("auto_reconnect", 1), "numeric reconnect rejected");
    check(rejects("auto_reconnect", QJsonValue()), "null reconnect rejected");
    check(rejects("reconnect_forever", true), "unknown reconnect knobs rejected");
    check(rejects("prefixes", QJsonArray()), "empty split");
    check(rejects("prefixes", QJsonArray{"0.0.0.0/33"}), "ipv4 mask");
    check(rejects("prefixes", QJsonArray{"::/129"}), "ipv6 mask");
    check(rejects("prefixes", QJsonArray{"fe80::1%12/128"}), "zone rejected");
    check(rejects("prefixes", QJsonArray{" 10.0.0.0/8"}), "whitespace rejected");
    check(rejects("prefixes", QJsonArray{17}), "typed prefix");
    auto many = QJsonArray(); for (int i = 0; i < 65; ++i) many.append("0.0.0.0/0");
    check(rejects("prefixes", many), "bounded prefixes");
    const auto unlimited = ParseRequest(ConnectRequest(*profile, 0, {"0.0.0.0/0", "::/0"}), 1000);
    check(unlimited && unlimited->expiresAt == 87400, "session bounded to one day");
    const auto config = QJsonDocument::fromJson(TunnelConfiguration(*profile, "Ethernet", parsed->prefixes, 12345, "test", "fixture")).object();
    const auto inbounds = config["inbounds"].toArray();
    check(inbounds.size() == 2, "private health plus tun");
    const auto tun = inbounds[1].toObject(); const auto settings = tun["settings"].toObject();
    check(tun["protocol"] == "tun", "actual tun inbound");
    check(settings["autoOutboundsInterface"] == "Ethernet", "physical uplink bound");
    check(settings["autoSystemRoutingTable"].toArray().contains("::/0"), "ipv6 routed");
    check(settings["dns"].toArray().size() == 2, "dual stack DNS");
    const auto outbounds = config["outbounds"].toArray();
    check(outbounds.size() == 1 && outbounds[0].toObject()["protocol"] == "vless", "no direct outbound");
    check(!config.contains("api") && !config.contains("metrics"), "no privileged core API");
    std::cout << count << " service protocol checks passed\n";
    return 0;
}
