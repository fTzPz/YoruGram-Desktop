#pragma once

#include "profile.h"
#include <QDeadlineTimer>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QTimer>

namespace AriVpnClient {

struct NativeCredential {
    QByteArray token;
    bool revoking = false;
    QByteArray cancellationProof;
};

QUrl NativeOrigin(const QString &input);
bool ValidNativeToken(const QByteArray &token);

class NativePairing final : public QObject {
    Q_OBJECT
public:
    enum class State { SignedOut, Starting, Waiting, Canceling, SignedIn, Revoking };
    using Save = std::function<bool(const NativeCredential &)>;
    using Remove = std::function<bool()>;

    NativePairing(const QUrl &origin, Save save, Remove remove);
    ~NativePairing() override;
    bool configured() const { return !_origin.isEmpty(); }
    State state() const { return _state; }
    QString message() const { return _message; }
    QString code() const { return _code; }
    QUrl verificationUrl() const { return _verification; }
    const std::optional<Subscription> &subscription() const { return _subscription; }
    bool busy() const { return !_reply.isNull(); }
    bool canStart() const;
    bool canCancel() const;
    QByteArray cloudRequestToken() const {
        return _state == State::SignedIn && !_credential.revoking && _credential.cancellationProof.isEmpty()
            ? _credential.token : QByteArray();
    }

    void start(const QString &name);
    void cancel();
    void restore(NativeCredential credential);
    void refresh();
    void signOut();

signals:
    void changed();
    void subscriptionChanged();

private:
    enum class Operation { Start, Exchange, Cancel, Subscribe, Revoke };
    struct Response {
        int status = 0;
        int retryAfter = 0;
        QByteArray payload;
    };

    void request(Operation operation, const QByteArray &body, std::function<void(Response)> done);
    void exchange();
    void cancelRequest();
    void retryCancellation(int retryAfter);
    void abandonRequest();
    void subscribe(bool recoverExchange);
    void revoke();
    void activate(bool confirmed);
    void finish(const QString &message, int cooldown = 0);
    void announce(const QString &message);
    void clearSubscription();
    void retry(int seconds);

    const QUrl _origin;
    Save _save;
    Remove _remove;
    QNetworkAccessManager _network;
    QPointer<QNetworkReply> _reply;
    QTimer _retry;
    QDeadlineTimer _deadline;
    State _state = State::SignedOut;
    NativeCredential _credential;
    QByteArray _proof;
    QString _code;
    QUrl _verification;
    QString _message;
    std::optional<Subscription> _subscription;
    int _interval = 3;
    bool _recovering = false;
    bool _registered = false;
    bool _exchangeAttempted = false;
    quint64 _requestGeneration = 0;
};

}
