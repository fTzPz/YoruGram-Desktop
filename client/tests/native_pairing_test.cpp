#include "native_pairing.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <iostream>
#include <memory>

using namespace AriVpnClient;

int main(int argc, char **argv) {
    auto app = QCoreApplication(argc, argv);
    const auto args = app.arguments();
    if (args.size() != 4) return 2;
    const auto scenario = args[1];
    const auto origin = NativeOrigin(args[2]);
    const auto certificates = QSslCertificate::fromPath(args[3]);
    if (origin.isEmpty() || certificates.isEmpty()) return 2;
    auto tls = QSslConfiguration::defaultConfiguration();
    tls.setCaCertificates(certificates);
    QSslConfiguration::setDefaultConfiguration(tls);

    auto writes = QList<bool>();
    auto erased = 0;
    auto stored = QByteArray();
    auto checkpoint = NativeCredential();
    auto cancellationWrites = 0;
    auto save = [&](const NativeCredential &credential) {
        if (!ValidNativeToken(credential.token) || (!stored.isEmpty() && stored != credential.token)) {
            app.exit(3);
            return false;
        }
        writes.push_back(credential.revoking);
        if (!credential.cancellationProof.isEmpty()) {
            if (!ValidNativeToken(credential.cancellationProof) || credential.revoking) { app.exit(3); return false; }
            ++cancellationWrites;
        }
        if (scenario == u"vault-failure"
            || (scenario == u"activate-vault-failure" && credential.cancellationProof.isEmpty())) return false;
        stored = credential.token;
        checkpoint = credential;
        return true;
    };
    auto remove = [&] {
        ++erased;
        if (scenario == u"remove-failure" && erased == 1) return false;
        stored.clear();
        checkpoint = {};
        return true;
    };
    auto client = std::make_unique<NativePairing>(origin, save, remove);
    using State = NativePairing::State;
    auto phase = 0;
    auto seenCode = false;
    auto elapsed = QElapsedTimer();
    auto exchangeTime = QElapsedTimer();
    elapsed.start();
    auto tick = QTimer();
    QObject::connect(&tick, &QTimer::timeout, &app, [&] {
        auto verification = origin;
        verification.setPath(QStringLiteral("/"));
        verification.setFragment(QStringLiteral("vpn-pairing"));
        if (!client->code().isEmpty()) {
            if (client->code() != u"C0DE-Q7MZ-2Z6V" || client->verificationUrl() != verification
                || client->subscription()) {
                app.exit(3);
                return;
            }
            seenCode = true;
        }
        const auto state = client->state();
        if (scenario.startsWith(u"crash-") && phase == 0) {
            auto ready = scenario == u"crash-start"
                ? state == State::Starting && elapsed.elapsed() >= 250
                : state == State::Waiting && !client->busy();
            if (scenario == u"crash-exchange") {
                ready = false;
                if (state == State::Waiting && client->busy()) {
                    if (!exchangeTime.isValid()) exchangeTime.start();
                    ready = exchangeTime.elapsed() >= 200;
                }
            }
            if (ready) {
                if (checkpoint.cancellationProof.isEmpty() || cancellationWrites != 1) { app.exit(6); return; }
                client.reset();
                client = std::make_unique<NativePairing>(origin, save, remove);
                ++phase;
                client->restore(checkpoint);
            }
            return;
        }
        if (scenario.startsWith(u"cancel-") || scenario.startsWith(u"crash-")
            || scenario == u"restore-cancellation" || scenario == u"activate-vault-failure"
            || scenario == u"remove-failure") {
            if (state == State::SignedIn || client->subscription()) { app.exit(6); return; }
            if (phase == 0 && scenario != u"restore-cancellation" && scenario != u"cancel-expired-exchange"
                && scenario != u"activate-vault-failure") {
                auto ready = scenario == u"cancel-start"
                    ? state == State::Starting && elapsed.elapsed() >= 250
                    : state == State::Waiting && !client->busy();
                if (scenario == u"cancel-exchange") {
                    ready = false;
                    if (state == State::Waiting && client->busy()) {
                        if (!exchangeTime.isValid()) exchangeTime.start();
                        ready = exchangeTime.elapsed() >= 200;
                    }
                }
                if (ready) {
                    if (!client->canCancel()) { app.exit(6); return; }
                    ++phase;
                    client->cancel();
                }
            } else if (state == State::Canceling && !client->busy() && client->canCancel()) {
                if (scenario != u"cancel-retry" && scenario != u"cancel-revoke-retry"
                    && scenario != u"remove-failure") { app.exit(6); return; }
                ++phase;
                client->cancel();
            } else if (state == State::SignedOut && !client->message().isEmpty()) {
                const auto expectedWrites = scenario == u"restore-cancellation" ? 0
                    : scenario.startsWith(u"crash-") ? 1
                    : scenario == u"cancel-retry" || scenario == u"cancel-revoke-retry"
                        || scenario == u"remove-failure" ? 3 : 2;
                const auto expectedErase = scenario == u"remove-failure" ? 2 : 1;
                app.exit(cancellationWrites == expectedWrites && erased == expectedErase && stored.isEmpty()
                    && !client->subscription() && client->code().isEmpty() && client->verificationUrl().isEmpty() ? 0 : 6);
            }
            return;
        }
        if (client->busy()) return;
        if (scenario == u"redirect" || scenario == u"spoof" || scenario == u"untrusted" || scenario == u"expired") {
            if (state == State::SignedOut && !client->message().isEmpty()) {
                const auto expectedCode = scenario == u"expired";
                app.exit(seenCode == expectedCode && writes == QList<bool>{false} && erased == 1 ? 0 : 4);
            }
            return;
        }
        if (scenario == u"throttled") {
            if (state != State::SignedOut || client->message().isEmpty()) return;
            if (phase == 0 && !client->canStart()) {
                client->start(QStringLiteral("Windows test profile"));
                ++phase;
            } else if (phase == 1 && client->canStart()) {
                app.exit(writes == QList<bool>{false} && erased == 1 ? 0 : 4);
            }
            return;
        }
        if (scenario == u"restore-revocation" || scenario == u"vault-failure") {
            if (state == State::SignedOut && !client->message().isEmpty()) {
                const auto expectedWrites = scenario == u"vault-failure" ? QList<bool>{false} : QList<bool>();
                const auto expectedErase = scenario == u"vault-failure" ? 0 : 1;
                app.exit(writes == expectedWrites && erased == expectedErase && !client->subscription() ? 0 : 4);
            }
            return;
        }
        if (scenario == u"credential-redirect" || scenario == u"recover-pending") {
            if (state == State::SignedIn && !client->subscription() && phase == 0) {
                ++phase;
                client->refresh();
            } else if (state == State::SignedOut && phase == 1) {
                const auto expectedWrites = scenario == u"recover-pending" ? QList<bool>{false, false} : QList<bool>();
                app.exit(writes == expectedWrites && erased == 1 && !client->subscription() ? 0 : 4);
            }
            return;
        }
        if (state == State::SignedIn) {
            if (!client->subscription() && scenario == u"success" && phase == 0) {
                if (!stored.isEmpty()) {
                    ++phase;
                    client->refresh();
                }
                return;
            }
            if (!client->subscription() || client->subscription()->profiles.size() != 1 || !seenCode
                || !client->code().isEmpty() || !client->verificationUrl().isEmpty() || writes != QList<bool>{false, false}) {
                app.exit(4);
                return;
            }
            const auto &profile = client->subscription()->profiles.first();
            if (profile.id != u"de-one" || profile.port != 443 || profile.host != u"vpn.example") {
                app.exit(4);
                return;
            }
            client->signOut();
        } else if (state == State::Revoking && phase == 1 && scenario == u"success") {
            ++phase;
            client->signOut();
        } else if (state == State::SignedOut && !client->message().isEmpty()) {
            const auto expectedPhase = scenario == u"success" ? 2 : 0;
            app.exit(phase == expectedPhase && writes == QList<bool>{false, false, true} && erased == 1
                && stored.isEmpty() && !client->subscription() ? 0 : 4);
        }
    });
    tick.start(20);
    QTimer::singleShot(15000, &app, [&] { app.exit(5); });
    if (scenario == u"restore-cancellation") {
        stored = QByteArray(43, 'A');
        client->restore({stored, false, QByteArray(32, 'p').toBase64(
            QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals)});
    } else if (scenario == u"restore-revocation" || scenario == u"credential-redirect") {
        stored = QByteArray(43, 'A');
        client->restore({stored, scenario == u"restore-revocation"});
    } else {
        client->start(QStringLiteral("Windows test profile"));
    }
    const auto result = app.exec();
    std::cout << scenario.toStdString() << (result == 0 ? ": PASS\n" : ": FAIL\n");
    return result;
}
