#pragma once
#include "service_protocol.h"
#include <QLocalSocket>
#include <QTimer>

namespace AriVpnClient {
class ServiceClient final : public QObject {
    Q_OBJECT
public:
    enum class State { Idle, Starting, Verifying, Ready, Stopping, Blocked, Unavailable };
    explicit ServiceClient(QObject *parent = nullptr);
    ~ServiceClient() override;
    void observe();
    void start(const Profile &, qint64 expiresAt, const QStringList &prefixes, bool autoReconnect = false);
    void disconnectTunnel();
    State state() const { return _state; }
    bool requiresDisconnect() const { return _owns; }
    QString message() const { return _message; }
    qint64 latency() const { return _latency; }
    static bool TrustedServer(qintptr descriptor);
signals:
    void changed();
private:
    void send(const QByteArray &request);
    void failed();
    void finish();
    void disconnectBeforeExit();
    QLocalSocket _socket;
    QTimer _poll, _deadline;
    QByteArray _outgoing, _incoming;
    State _state = State::Idle;
    QString _message;
    qint64 _latency = -1;
    bool _busy = false, _owns = false, _disconnect = false;
};
}
