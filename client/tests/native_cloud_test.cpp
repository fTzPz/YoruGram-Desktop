#include "native_cloud.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <iostream>
#include <memory>
#include <stdexcept>

using namespace AriVpnClient;
namespace {
int checks = 0;
void Check(bool valid, const char *reason) { if (!valid) throw std::runtime_error(reason); ++checks; }
QByteArray Document(qint64 revision, bool enabled) {
    auto prefs = CloudPreferences(); prefs.theme = "dark"; prefs.accent = "teal"; prefs.textSize = "larger";
    prefs.compact = true; prefs.reduceMotion = true; prefs.favorites = {"test-node"};
    return QJsonDocument(QJsonObject{{"schema_version", 1}, {"revision", revision}, {"enabled", enabled},
        {"preferences", prefs.json()}, {"updated_at", 1800000000}, {"available_node_ids", QJsonArray{"test-node"}}}).toJson(QJsonDocument::Compact);
}
void ModelTests() {
    auto original = CloudDocument::parse(Document(1, true)); Check(original.has_value(), "valid settings");
    auto editor = CloudEditor(); editor.receive(*original);
    editor.draft.theme = "amoled"; editor.draft.favorites.clear(); editor.dirty = true;
    editor.receive(*CloudDocument::parse(Document(2, false)));
    Check(editor.draft.theme == u"amoled" && editor.conflict && editor.revision == 1, "conflict preserves draft/revision");
    Check(!editor.consent && !editor.saveBody(), "pause requires fresh consent");
    Check(editor.draft.accent == u"teal" && editor.draft.textSize == u"larger" && editor.draft.compact && editor.draft.reduceMotion, "unsupported fields preserved");
    editor.consent = true; editor.rebaseDraft(); Check(editor.saveBody().has_value() && editor.revision == 2, "explicit resolution");
    editor.acceptRemote(); Check(!editor.dirty && editor.draft.theme == u"dark", "explicit remote choice");
    auto invalid = Document(1, true); invalid.replace("\"theme\":\"dark\"", "\"theme\":\"dark\",\"uuid\":\"secret\"");
    Check(!CloudDocument::parse(invalid), "unknown secret field rejected");
    invalid = Document(1, true); invalid.replace("\"revision\":1", "\"revision\":1,\"revision\":2");
    Check(!CloudDocument::parse(invalid), "duplicate field rejected");
    invalid = Document(1, true); invalid.replace("\"revision\":1", "\"revision\":1.5");
    Check(!CloudDocument::parse(invalid), "fractional revision rejected");
    invalid = Document(1, true); invalid.replace("\"test-node\"]", "\"test-node\",\"test-node\"]");
    Check(!CloudDocument::parse(invalid), "duplicate IDs rejected");
    invalid = Document(1, true); invalid.replace("\"compact\":true", "\"compact\":\"true\"");
    Check(!CloudDocument::parse(invalid), "boolean remains strict");
    auto largeCatalog = QJsonDocument::fromJson(Document(1, true)).object(); auto available = QJsonArray();
    for (auto i = 0; i < 1000; ++i) available.append(QStringLiteral("node-%1").arg(i));
    largeCatalog["available_node_ids"] = available;
    Check(CloudDocument::parse(QJsonDocument(largeCatalog).toJson()).has_value(), "valid catalog may exceed favorite count limit");
    auto writes = 0;
    NativeCloud broken(QUrl("https://account.example"), [&](const QByteArray &) { ++writes; return true; }, [] { return true; });
    broken.restore("{}"); broken.bindVpnToken(QByteArray(43, 'A'));
    Check(broken.unreadable() && !broken.canStart() && writes == 0, "corrupt journal fails closed");
    std::cout << "Native Cloud model: " << checks << " checks passed.\n";
}
}

int main(int argc, char **argv) {
    auto app = QCoreApplication(argc, argv);
    try { ModelTests(); } catch (const std::exception &error) { std::cerr << error.what() << '\n'; return 3; }
    if (argc == 1) return 0;
    if (argc != 4) return 2;
    const auto args = app.arguments(); const auto scenario = args[1]; const auto origin = NativeOrigin(args[2]);
    const auto certificates = QSslCertificate::fromPath(args[3]); if (origin.isEmpty() || certificates.isEmpty()) return 2;
    auto tls = QSslConfiguration::defaultConfiguration(); tls.setCaCertificates(certificates); QSslConfiguration::setDefaultConfiguration(tls);
    auto stored = QByteArray(); auto writes = 0; auto removals = 0;
    auto save = [&](const QByteArray &value) { ++writes; if (scenario == u"vault-failure") return false; stored = value; return true; };
    auto remove = [&] { ++removals; if (scenario == u"remove-failure" && removals == 1) return false; stored.clear(); return true; };
    auto client = std::make_unique<NativeCloud>(origin, save, remove);
    const auto vpn = QByteArray(43, 'A'); client->bindVpnToken(vpn); client->start();
    auto phase = 0; auto elapsed = QElapsedTimer(); elapsed.start();
    QTimer tick;
    QObject::connect(&tick, &QTimer::timeout, &app, [&] {
        try {
            if (scenario == u"cancel-start" && phase == 0 && elapsed.elapsed() > 80) { ++phase; client->revoke(); return; }
            if (client->busy()) return;
            if (scenario == u"vault-failure") { Check(writes == 1 && client->pending() && stored.isEmpty(), "vault before network"); app.exit(0); return; }
            if (scenario == u"untrusted") { Check(writes == 1 && client->pending() && !stored.isEmpty() && client->code().isEmpty(), "untrusted TLS cannot approve capability"); app.exit(0); return; }
            if (!client->hasRecord()) {
                Check(stored.isEmpty() && removals >= 1, "revoke removed durable record");
                Check(client->theme() == u"system" && client->code().isEmpty(), "revoke cleared account preferences and code");
                std::cout << "Native Cloud TLS scenario passed: " << scenario.toStdString() << '\n'; app.exit(0); return;
            }
            if (client->revoking()) { client->revoke(); return; }
            if (client->pending()) {
                if (scenario == u"lost-start" && phase == 0 && client->code().isEmpty()) { ++phase; client->retryStart(); return; }
                if (scenario == u"redirect" || scenario == u"untrusted") { Check(client->code().isEmpty(), "untrusted response rejected"); client->revoke(); return; }
                if (scenario == u"scope" && phase > 0) { Check(!client->editor().remote, "scope escalation never reads preferences"); client->revoke(); return; }
                if (scenario == u"pending-crash") {
                    auto checkpoint = stored; client.reset(); client = std::make_unique<NativeCloud>(origin, save, remove);
                    client->restore(checkpoint); client->bindVpnToken(vpn); return;
                }
                Check(client->code() == u"C0DE-Q7MZ-2Z6V", "validated approval code");
                ++phase; client->refresh(); return;
            }
            if (scenario == u"bad-json" && !client->editor().remote) { Check(client->theme() == u"system", "malformed prefs not applied"); client->revoke(); return; }
            if (scenario == u"account-switch") {
                Check(client->theme() == u"amoled", "confirmed preference applied");
                client->bindVpnToken(QByteArray(32, 'b').toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
                Check(client->theme() == u"system" && !client->linked(), "identity switch resets local scope"); return;
            }
            auto &editor = client->editor(); Check(editor.remote.has_value(), "settings present after approval");
            if (scenario == u"conflict" && editor.conflict) {
                Check(editor.draft.theme == u"amoled" && !editor.consent && editor.revision == 1, "409 preserves draft and clears paused consent");
                if (phase < 10) {
                    phase = 10; auto checkpoint = stored; client.reset(); client = std::make_unique<NativeCloud>(origin, save, remove);
                    client->restore(checkpoint); client->bindVpnToken(vpn); return;
                }
                editor.consent = true; editor.rebaseDraft(); client->saveSettings(); phase = 11; return;
            }
            if (scenario == u"lost-save" && phase == 3 && editor.dirty) {
                Check(editor.draft.theme == u"amoled" && !stored.isEmpty(), "lost response preserves durable draft"); client->saveSettings(); phase = 4; return;
            }
            if (editor.remote->enabled && editor.remote->preferences->theme == u"amoled" && !editor.dirty) {
                Check(client->favorite("test-node") && client->theme() == u"amoled", "confirmed favorite and theme applied");
                Check(editor.draft.accent == u"teal" && editor.draft.textSize == u"larger" && editor.draft.compact && editor.draft.reduceMotion, "native edit preserves unsupported fields");
                Check(editor.revision == (scenario == u"conflict" ? 3 : 1), "idempotent revision"); client->revoke(); return;
            }
            Check(scenario == u"conflict" || !editor.consent, "grant is distinct from synchronization consent");
            editor.draft.theme = "amoled"; editor.draft.favorites = {"test-node"}; editor.dirty = true; editor.consent = true;
            phase = 3; client->saveSettings();
        } catch (const std::exception &error) { std::cerr << error.what() << '\n'; app.exit(5); }
    });
    tick.start(15); QTimer::singleShot(15000, &app, [&] { std::cerr << "Scenario timeout: " << scenario.toStdString() << '\n'; app.exit(6); });
    return app.exec();
}
