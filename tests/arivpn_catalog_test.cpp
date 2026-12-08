#include "settings/sections/arivpn_catalog.h"

#include <QtCore/QCoreApplication>
#include <QtNetwork/QNetworkAccessManager>

#include <cstdlib>
#include <iostream>

namespace {

void Check(bool passed, const char *message) {
	if (!passed) {
		std::cerr << message << "\n";
		std::exit(EXIT_FAILURE);
	}
}

} // namespace

int main(int argc, char *argv[]) {
	QCoreApplication app(argc, argv);
	const auto url = AriVpn::CatalogUrl(QStringLiteral("https://vpn.example"));
	Check(url.toString() == u"https://vpn.example/v1/vpn/catalog", "wrong URL");
	for (const auto &text : {
		"",
		"http://vpn.example",
		"https://user@vpn.example",
		"https://vpn.example:8443",
		"https://vpn.example/",
		"https://vpn.example?q=1",
		"https://vpn.example#fragment",
	}) {
		Check(AriVpn::CatalogUrl(QString::fromLatin1(text)).isEmpty(),
			"invalid origin accepted");
	}

	const auto empty = AriVpn::ParseCatalog(R"({"servers":[]})");
	Check(empty && empty->empty(), "empty catalog rejected");
	const auto valid = AriVpn::ParseCatalog(R"({"servers":[
		{"id":"eu-1","pool":"EUROPE","country":"NL","state":"READY",
		 "tier":"FREE","load_percent":37}
	]})");
	Check(valid && valid->size() == 1, "valid node rejected");
	const auto &node = valid->front();
	Check(node.id == u"eu-1" && node.country == u"NL"
		&& node.pool == u"EUROPE" && node.load == 37, "wrong node data");

	for (const auto &payload : {
		"{}",
		R"({"servers":"unknown"})",
		R"({"servers":[null]})",
		R"({"servers":[{"id":"x","pool":"MOBILE","country":"CH","state":"DOWN","tier":"FREE","load_percent":0}]})",
		R"({"servers":[{"id":"x","pool":"MOBILE","country":"CH","state":"READY","tier":"PREMIUM","load_percent":0}]})",
		R"({"servers":[{"id":"x","pool":"MOBILE","country":"CH","state":"READY","tier":"FREE","load_percent":101}]})",
		R"({"servers":[{"id":"x","pool":"MOBILE","country":"CH","state":"READY","tier":"FREE","load_percent":2.5}]})",
		R"({"servers":[{"id":"x","pool":"MOBILE","country":"CH","state":"READY","tier":"FREE","load_percent":null}]})",
		R"({"servers":[{"id":"<x>","pool":"MOBILE","country":"CH","state":"READY","tier":"FREE","load_percent":0}]})",
		R"({"servers":[{"id":"x","pool":"MOBILE","country":"?","state":"READY","tier":"FREE","load_percent":0}]})",
		R"({"servers":[{"id":"x","pool":"OTHER","country":"CH","state":"READY","tier":"FREE","load_percent":0}]})",
	}) {
		Check(!AriVpn::ParseCatalog(payload), "invalid catalog accepted");
	}
	Check(!AriVpn::ParseCatalog(QByteArray(512 * 1024 + 1, ' ')),
		"oversized catalog accepted");

	auto responseReceived = false;
	auto manager = QNetworkAccessManager();
	AriVpn::FetchCatalog(&manager, QUrl(QStringLiteral("http://vpn.example")),
		[&](AriVpn::Catalog response) {
			Check(!response, "insecure network request accepted");
			responseReceived = true;
		});
	Check(responseReceived, "insecure request was not rejected locally");
}
