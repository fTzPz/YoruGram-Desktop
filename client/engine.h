#pragma once

#include "profile.h"
#include <QElapsedTimer>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QProcess>
#include <QSslConfiguration>
#include <QTcpSocket>
#include <QTimer>
#ifdef ARIVPN_EXPERIMENTAL_SYSTEM_TUN
#include "service_client.h"
#include <memory>
#endif

namespace AriVpnClient {

class Engine final : public QObject {
    Q_OBJECT
public:
    enum class State { Idle, Starting, Verifying, Ready, Stopping, Failed };
    explicit Engine(QObject *parent = nullptr);
    ~Engine() override;
    void start(const Profile &profile, qint64 expiresAt, const QString &corePath,
        const QUrl &probeUrl, const QSslConfiguration &tls = QSslConfiguration::defaultConfiguration(),
        bool systemTunnel = false, const QStringList &prefixes = {QStringLiteral("0.0.0.0/0"), QStringLiteral("::/0")}, bool autoReconnect = false);
    void stop();
    void observeSystem();
    bool systemMode() const { return _systemMode; }
    bool requiresDisconnect() const;

    State state() const { return _state; }
    QString message() const { return _message; }
    quint16 port() const { return _port; }
    QString proxyUser() const { return _user; }
    QString proxyPassword() const { return _password; }
    qint64 latency() const { return _latency; }
    qint64 processId() const { return _process.processId(); }
    static QByteArray ExpectedCoreHash();
signals:
    void changed();
private:
    void setState(State state, const QString &message);
    void fail(const QString &message);
    void checkPort();
    void probe();
    bool containProcess();
    void closeContainment();
    QProcess _process;
    QNetworkAccessManager _network;
    QPointer<QNetworkReply> _reply;
    QTcpSocket _socket;
    QTimer _portTimer;
    QTimer _deadline;
    QTimer _health;
    QTimer _expiry;
    QElapsedTimer _elapsed;
    QUrl _probeUrl;
    QSslConfiguration _tls;
    QByteArray _configuration;
    QString _user;
    QString _password;
    QString _message;
    qint64 _expiresAt = 0;
    qint64 _latency = -1;
    quint16 _port = 0;
    quint64 _generation = 0;
    State _state = State::Idle;
    void *_job = nullptr;
    bool _systemMode = false;
#ifdef ARIVPN_EXPERIMENTAL_SYSTEM_TUN
    std::unique_ptr<ServiceClient> _service;
#endif
};

}
