#include "service_client.h"
#include <winsock2.h>
#include <windows.h>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtEndian>

namespace AriVpnClient {
bool ServiceClient::TrustedServer(qintptr descriptor) {
    ULONG pid = 0;
    if (!GetNamedPipeServerProcessId(reinterpret_cast<HANDLE>(descriptor), &pid)) return false;
    const auto manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!manager) return false;
    const auto service = OpenServiceW(manager, Service::kName, SERVICE_QUERY_STATUS);
    auto status = SERVICE_STATUS_PROCESS{}; DWORD bytes = 0;
    const auto ok = service && QueryServiceStatusEx(service, SC_STATUS_PROCESS_INFO,
        reinterpret_cast<LPBYTE>(&status), sizeof(status), &bytes) && status.dwCurrentState == SERVICE_RUNNING
        && status.dwProcessId && status.dwProcessId == pid;
    if (service) CloseServiceHandle(service); CloseServiceHandle(manager);
    return ok;
}
ServiceClient::ServiceClient(QObject *parent) : QObject(parent) {
    _poll.setInterval(2000); _deadline.setSingleShot(true);
    connect(&_poll, &QTimer::timeout, this, [this] { if (!_busy) send(Service::Command(_disconnect ? "disconnect" : "status")); });
    connect(&_deadline, &QTimer::timeout, this, &ServiceClient::failed);
    connect(&_socket, &QLocalSocket::errorOccurred, this, [this] { if (_busy) failed(); });
    connect(&_socket, &QLocalSocket::connected, this, [this] {
        if (!TrustedServer(_socket.socketDescriptor())) { failed(); return; }
        auto header = qToBigEndian(quint32(_outgoing.size()));
        _socket.write(reinterpret_cast<const char *>(&header), 4); _socket.write(_outgoing);
        _outgoing.fill('\0'); _outgoing.clear();
    });
    connect(&_socket, &QLocalSocket::readyRead, this, [this] {
        _incoming += _socket.readAll();
        if (_incoming.size() > Service::kMaximumMessage + 4) { failed(); return; }
        if (_incoming.size() < 4) return;
        const auto size = qFromBigEndian<quint32>(reinterpret_cast<const uchar *>(_incoming.constData()));
        if (!size || size > Service::kMaximumMessage || _incoming.size() > size + 4) { failed(); return; }
        if (_incoming.size() == size + 4) finish();
    });

}
ServiceClient::~ServiceClient() { disconnectBeforeExit(); }
void ServiceClient::send(const QByteArray &request) {
    if (_busy) return;
    _busy = true; _incoming.clear(); _outgoing = request;
    _socket.abort(); _socket.connectToServer(QString::fromLatin1(Service::kPipe)); _deadline.start(5000);
}
void ServiceClient::observe() {
    _poll.start();
    if (!_busy) send(Service::Command("status"));
}
void ServiceClient::start(const Profile &profile, qint64 expiresAt, const QStringList &prefixes, bool autoReconnect) {
    if (_owns || _busy) return;
    _poll.start();
    _owns = true; _disconnect = false; _state = State::Starting;
    _message = QStringLiteral("Служба подготавливает системный VPN…"); emit changed();
    send(Service::ConnectRequest(profile, expiresAt, prefixes, autoReconnect));
}
void ServiceClient::disconnectTunnel() {
    _disconnect = true; _state = State::Stopping; _latency = -1;
    _message = QStringLiteral("Служба отключает туннель и восстанавливает сеть…"); emit changed();
    if (!_busy) send(Service::Command("disconnect"));
}
void ServiceClient::failed() {
    _busy = false; _deadline.stop(); _socket.abort(); _outgoing.fill('\0'); _outgoing.clear(); _incoming.clear();
    _state = _owns ? State::Blocked : State::Unavailable; _latency = -1;
    _message = _owns ? QStringLiteral("Нет ответа службы. Защита могла остаться включённой. Повторите отключение; при необходимости используйте восстановление сети.")
        : QStringLiteral("Испытательная служба AriVPN недоступна. Установите служебный пакет на тестовом Windows-компьютере.");
    emit changed();
}
void ServiceClient::finish() {
    const auto payload = _incoming.mid(4);
    if (!StrictJson(payload)) { failed(); return; }
    const auto o = QJsonDocument::fromJson(payload).object();
    if (o.value("version").toInt() != 1 || !o.value("guard").isBool()
        || !o.value("state").isString() || !o.value("error").isString()) { failed(); return; }
    _busy = false; _deadline.stop(); _socket.abort(); _incoming.clear();
    const auto state = o["state"].toString(); const auto error = o["error"].toString();
    if (error == u"guard_unknown") {
        _owns = true; _state = State::Blocked; _latency = -1;
        _message = QStringLiteral("Состояние сетевой защиты неизвестно. Повторите отключение или восстановление сети.");
    } else if (error == u"busy") {
        _owns = false; _disconnect = false; _state = State::Unavailable;
        _message = QStringLiteral("Системным VPN управляет другая сессия Windows.");
    } else if (state == u"idle" && !o["guard"].toBool()) {
        _owns = false; _disconnect = false; _state = State::Idle; _latency = -1;
        _message = error.isEmpty() ? QStringLiteral("Системный VPN отключён. Обычная сеть восстановлена.")
            : QStringLiteral("Системный VPN не запущен (%1).").arg(error);
    } else {
        _owns = true;
        if (_disconnect) {
            _state = State::Stopping; _latency = -1;
            _message = QStringLiteral("Отключение запрошено. Ожидается подтверждение службы; восстановление отменяется.");
        } else if (state == u"recovering" && o["guard"].toBool()) {
            _state = State::Starting; _latency = -1;
            const auto attempt = o["recovery_attempt"].toInt();
            const auto delay = qMax<qint64>(0, o["retry_after_ms"].toInteger()) / 1000;
            _message = QStringLiteral("Защита сохранена. Восстановление %1 из 6 через %2 с (%3).").arg(attempt).arg(delay).arg(error);
        } else if (state == u"ready" && o["guard"].toBool()) {
            _state = State::Ready; _latency = o["latency_ms"].toInteger(-1);
            _message = QStringLiteral("HTTPS через TUN проверен. Испытательный системный режим.");
        } else if (state == u"starting" || state == u"verifying") {
            _state = state == u"starting" ? State::Starting : State::Verifying; _latency = -1;
            _message = QStringLiteral("Проверяется системный туннель…");
        } else {
            _state = State::Blocked; _latency = -1;
            _message = o["guard"].toBool()
                ? QStringLiteral("Защита блокирует трафик (%1). Нажмите «Отключить», чтобы восстановить сеть.").arg(error)
                : QStringLiteral("Состояние сетевой защиты неизвестно (%1). Повторите отключение или восстановление сети.").arg(error);
        }
    }
    emit changed();
    // A failed disconnect remains requested; the bounded 2-second poll retries.

}
void ServiceClient::disconnectBeforeExit() {
    if (!_owns) return;
    _poll.stop(); _deadline.stop(); _busy = false; _socket.abort();
    auto socket = QLocalSocket(); socket.connectToServer(QString::fromLatin1(Service::kPipe));
    if (!socket.waitForConnected(1500) || !TrustedServer(socket.socketDescriptor())) return;
    const auto body = Service::Command("disconnect"); auto header = qToBigEndian(quint32(body.size()));
    socket.write(reinterpret_cast<const char *>(&header), 4); socket.write(body);
    socket.waitForBytesWritten(1000); socket.waitForReadyRead(1500);
    // Lack of acknowledgement deliberately leaves recovery to the next start.
}
}
