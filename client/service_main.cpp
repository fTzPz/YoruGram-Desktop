// Experimental privileged boundary. Built only with ARIVPN_EXPERIMENTAL_SYSTEM_TUN.
#include "windows_tunnel.h"
#include "engine.h"
#include "service_recovery.h"
#include "service_probe_epoch.h"
#include <winsock2.h>
#include <windows.h>
#include <sddl.h>
#include <shlobj.h>
#include <wtsapi32.h>
#include <tlhelp32.h>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxy>
#include <QProcess>
#include <QSaveFile>
#include <QSslSocket>
#include <QTcpServer>
#include <QTimer>
#include <QUuid>
#include <atomic>
#include <thread>
#include <future>
#include <chrono>

using namespace AriVpnClient;
using namespace AriVpnClient::Service;

namespace {
SERVICE_STATUS_HANDLE StatusHandle = nullptr;
SERVICE_STATUS Status{};
HANDLE StopEvent = nullptr;
QString Executable;
struct MachineLock {
    HANDLE handle = nullptr;
    bool acquire() {
        PSECURITY_DESCRIPTOR descriptor = nullptr;
        if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;GA;;;SY)(A;;GA;;;BA)",
            SDDL_REVISION_1, &descriptor, nullptr)) return false;
        auto security = SECURITY_ATTRIBUTES{sizeof(SECURITY_ATTRIBUTES), descriptor, FALSE};
        handle = CreateMutexW(&security, FALSE, L"Global\\AriVPN.Service.Guard.v1");
        LocalFree(descriptor);
        if (!handle) return false;
        const auto wait = WaitForSingleObject(handle, 0);
        if (wait == WAIT_OBJECT_0 || wait == WAIT_ABANDONED) return true;
        CloseHandle(handle); handle = nullptr; return false;
    }
    ~MachineLock() { if (handle) { ReleaseMutex(handle); CloseHandle(handle); } }
};
void Report(DWORD state) {
    Status.dwServiceType = SERVICE_WIN32_OWN_PROCESS; Status.dwCurrentState = state;
    Status.dwControlsAccepted = state == SERVICE_RUNNING ? SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN : 0;
    Status.dwWaitHint = state == SERVICE_STOP_PENDING ? 5000 : 0;
    if (StatusHandle) SetServiceStatus(StatusHandle, &Status);
}
void WINAPI Control(DWORD control) {
    if (control == SERVICE_CONTROL_STOP || control == SERVICE_CONTROL_SHUTDOWN) {
        Report(SERVICE_STOP_PENDING); SetEvent(StopEvent);
        if (QCoreApplication::instance()) QMetaObject::invokeMethod(QCoreApplication::instance(), [] { QCoreApplication::quit(); });
    }
}
QString DataPath() {
    PWSTR path = nullptr;
    if (SHGetKnownFolderPath(FOLDERID_ProgramData, 0, nullptr, &path) != S_OK) return {};
    const auto result = QDir(QString::fromWCharArray(path)).filePath(QStringLiteral("AriVPN.Service"));
    CoTaskMemFree(path);
    return result;
}
QString DataDirectory() {
    const auto path = DataPath();
    return !path.isEmpty() && ProtectedServiceDirectory(path) ? path : QString();
}
bool AutomaticService() {
    const auto manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
    if (!manager) return false;
    const auto service = OpenServiceW(manager, kName, SERVICE_QUERY_CONFIG);
    DWORD size = 0;
    if (service) QueryServiceConfigW(service, nullptr, 0, &size);
    auto bytes = QByteArray(int(size), '\0');
    const auto ok = service && size && QueryServiceConfigW(service, reinterpret_cast<QUERY_SERVICE_CONFIGW *>(bytes.data()), size, &size)
        && reinterpret_cast<QUERY_SERVICE_CONFIGW *>(bytes.data())->dwStartType == SERVICE_AUTO_START;
    if (service) CloseServiceHandle(service); CloseServiceHandle(manager);
    return ok;
}
bool GlobalAddress(const QHostAddress &input) {
    bool converted = false; const auto ipv4 = input.toIPv4Address(&converted);
    const auto address = converted ? QHostAddress(ipv4) : input;
    if (address.isNull() || address.isLoopback() || address.isMulticast() || address.isLinkLocal()) return false;
    for (const auto &prefix : {QStringLiteral("0.0.0.0/8"), QStringLiteral("10.0.0.0/8"),
        QStringLiteral("100.64.0.0/10"), QStringLiteral("127.0.0.0/8"), QStringLiteral("169.254.0.0/16"),
        QStringLiteral("172.16.0.0/12"), QStringLiteral("192.168.0.0/16"), QStringLiteral("198.18.0.0/15"),
        QStringLiteral("224.0.0.0/3"), QStringLiteral("::/128"), QStringLiteral("fc00::/7"), QStringLiteral("fe80::/10")}) {
        if (address.isInSubnet(QHostAddress::parseSubnet(prefix))) return false;
    }
    return true;
}
struct Peer { QString sid; bool admin = false; DWORD session = 0; };
std::optional<Peer> Caller(HANDLE pipe) {
    if (!ImpersonateNamedPipeClient(pipe)) return {};
    HANDLE token = nullptr;
    if (!OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, TRUE, &token)) { RevertToSelf(); return {}; }
    auto peer = Peer(); auto bytes = DWORD(0);
    GetTokenInformation(token, TokenUser, nullptr, 0, &bytes);
    auto buffer = QByteArray(int(bytes), '\0');
    auto ok = bytes && GetTokenInformation(token, TokenUser, buffer.data(), bytes, &bytes);
    LPWSTR sid = nullptr;
    if (ok) ok = ConvertSidToStringSidW(reinterpret_cast<TOKEN_USER *>(buffer.data())->User.Sid, &sid);
    if (ok) { peer.sid = QString::fromWCharArray(sid); LocalFree(sid); }
    if (ok) ok = GetTokenInformation(token, TokenSessionId, &peer.session, sizeof(peer.session), &bytes);
    auto elevation = TOKEN_ELEVATION{};
    if (GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &bytes)) peer.admin = elevation.TokenIsElevated;
    CloseHandle(token); RevertToSelf();
    if (!ok || peer.session == 0) return {};
    LPWSTR state = nullptr; DWORD length = 0;
    ok = WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, peer.session, WTSConnectState, &state, &length)
        && length == sizeof(WTS_CONNECTSTATE_CLASS) && *reinterpret_cast<WTS_CONNECTSTATE_CLASS *>(state) == WTSActive;
    if (state) WTSFreeMemory(state);
    return ok ? std::optional<Peer>(peer) : std::nullopt;
}

class Controller final : public QObject {
public:
    Controller(const QString &directory) : _directory(directory), _journal(directory.isEmpty() ? QString() : directory + QStringLiteral("/owner.json")),
        _core(QCoreApplication::applicationDirPath() + QStringLiteral("/core/xray.exe")) {
        const auto initialized = _tunnel.initialize(QCoreApplication::applicationDirPath() + QStringLiteral("/core"));
        _initialized = initialized && !directory.isEmpty() && AutomaticService();
        auto f = QFile(_journal);
        if (!_journal.isEmpty() && f.open(QIODevice::ReadOnly) && f.size() <= 4096) {
            const auto o = QJsonDocument::fromJson(f.readAll()).object();
            auto sid = o.value("sid").toString(); PSID parsed = nullptr;
            if (ConvertStringSidToSidW(reinterpret_cast<LPCWSTR>(sid.utf16()), &parsed)) { _owner = sid; LocalFree(parsed); }
        }
        if (_tunnel.blocked()) _state = QStringLiteral("blocked");
        else _owner.clear();
        _clock.start();
        _timer.setInterval(1000);
        connect(&_timer, &QTimer::timeout, this, [this] {
            if (_state == u"recovering") {
                if (_tunnel.guard() != WindowsTunnel::Guard::Present) fail("guard_unknown");
                else if (!leaseValid()) fail("lease_expired");
                else if (_recovery.begin(_clock.elapsed(), true, true)) retry();
            } else if (_state == u"starting" || _state == u"verifying" || _state == u"ready") {
                if (_process.state() == QProcess::Running && _tunnel.guard() != WindowsTunnel::Guard::Present) fail("guard_unknown");
                else if (!leaseValid()) fail("lease_expired");
                else if (_clock.elapsed() >= _probeDue && _process.state() == QProcess::Running && !_probing) probe();
            }
        });
        _timer.start();
        connect(&_process, &QProcess::started, this, [this] {
            if (!leaseValid()) { fail("lease_expired"); return; }
            if (_tunnel.guard() != WindowsTunnel::Guard::Present) { fail("guard_unknown"); return; }
            auto job = CreateJobObjectW(nullptr, nullptr);
            auto limits = JOBOBJECT_EXTENDED_LIMIT_INFORMATION{};
            limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
            auto process = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE, FALSE, DWORD(_process.processId()));
            const auto ok = job && process && SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limits, sizeof(limits))
                && AssignProcessToJobObject(job, process);
            if (process) CloseHandle(process);
            if (!ok) { if (job) CloseHandle(job); fail("containment_failed"); return; }
            _job = job;
            const auto written = _process.write(_configuration);
            const auto expected = _configuration.size(); _configuration.fill('\0'); _configuration.clear();
            if (written != expected) { fail("configuration_failed"); return; }
            _process.closeWriteChannel(); _probeDue = _clock.elapsed() + 2000;
        });
        connect(&_process, &QProcess::errorOccurred, this, [this] { if (!_stopping) fail("core_failed"); });
        connect(&_process, &QProcess::finished, this, [this] { if (!_stopping) fail("core_exited"); });

    }
    ~Controller() override { shutdown(); }
    bool shutdown() {
        _shuttingDown = true; ++_generation; _timer.stop(); cancelRecovery();
        const auto stopped = stopCore();
        if (stopped) _tunnel.removeAdapter();
        return stopped;
    }
    QByteArray request(const Request &request, const Peer &peer) {
        if (_shuttingDown || WaitForSingleObject(StopEvent, 0) == WAIT_OBJECT_0) return response("stopping");
        const auto owns = (!_owner.isEmpty() && _owner == peer.sid)
            || (_owner.isEmpty() && _state == u"idle" && !_tunnel.blocked());
        if (!owns && !(request.operation == Operation::Recover && peer.admin)) return response("busy");
        if (request.operation == Operation::Status) { _heartbeat = _clock.elapsed(); return response(); }
        if (request.operation == Operation::Disconnect || request.operation == Operation::Recover) {
            ++_generation; cancelRecovery();
            if (!stopCore()) { _state = QStringLiteral("blocked"); return response("core_stop_failed"); }
            _tunnel.removeAdapter();
            if (!_tunnel.release()) { _state = QStringLiteral("blocked"); return response("recovery_failed"); }
            if (!_journal.isEmpty() && QFileInfo::exists(_journal) && !QFile::remove(_journal)) { _state = QStringLiteral("blocked"); return response("journal_failed"); }
            _owner.clear(); _state = QStringLiteral("idle"); _error.clear(); return response();
        }
        if (!_initialized || !request.profile || _state != u"idle" || _tunnel.blocked()) return response("not_available");
        if (!VerifiedFile(_core, Engine::ExpectedCoreHash(), 128 * 1024 * 1024)) return response("core_integrity");
        _owner = peer.sid; _heartbeat = _clock.elapsed(); _expires = request.expiresAt;
        _leaseDeadline = _clock.elapsed() + qMax<qint64>(0, request.expiresAt - QDateTime::currentSecsSinceEpoch()) * 1000;
        _active = request; _endpoint = {}; _recovery.reset(request.autoReconnect);
        _state = QStringLiteral("starting"); _error.clear();
        const auto generation = ++_generation;
        QHostInfo::lookupHost(request.profile->host, this, [this, request, generation](const QHostInfo &host) {
            if (generation != _generation) return;
            if (!leaseValid()) { fail("lease_expired"); return; }
            auto address = QHostAddress();
            auto physical = QString();
            for (const auto &candidate : host.addresses()) {
                if (!GlobalAddress(candidate)) continue;
                const auto iface = _tunnel.physicalInterface(candidate);
                if (!iface.isEmpty()) { address = candidate; physical = iface; break; }
            }
            if (address.isNull()) { fail("no_safe_uplink"); return; }
            auto journal = QSaveFile(_journal);
            const auto bytes = QJsonDocument(QJsonObject{{"version", 1}, {"sid", _owner}}).toJson(QJsonDocument::Compact);
            if (!journal.open(QIODevice::WriteOnly) || journal.write(bytes) != bytes.size() || !journal.commit()) { fail("journal_failed"); return; }
            _endpoint = address;
            startCore(request, address, physical, false);
        });
        return response();
    }
private:
    bool leaseValid() const {
        return !_shuttingDown && !_owner.isEmpty() && _clock.elapsed() - _heartbeat <= kHeartbeatSeconds * 1000
            && _clock.elapsed() < _leaseDeadline && QDateTime::currentSecsSinceEpoch() < _expires;
    }
    void cancelRecovery() { _recovery.cancel(); _active.reset(); _endpoint = {}; }
    void retry() {
        if (!_active || !_active->profile || !leaseValid() || !GlobalAddress(_endpoint)) { fail("lease_expired"); return; }
        if (!VerifiedFile(_core, Engine::ExpectedCoreHash(), 128 * 1024 * 1024)) { fail("core_integrity"); return; }
        // The old adapter was removed while the persistent guard stayed in force.
        // Only the already authorized endpoint is retried; no new DNS exception is opened.
        const auto physical = _tunnel.physicalInterface(_endpoint);
        if (physical.isEmpty()) { fail("no_safe_uplink"); return; }
        _state = QStringLiteral("starting"); _error.clear();
        startCore(*_active, _endpoint, physical, true);
    }
    void startCore(const Request &request, const QHostAddress &address, const QString &physical, bool replacement) {
        if (!leaseValid()) { fail("lease_expired"); return; }
        if (!_tunnel.createAdapter() || !_tunnel.arm(_core, address, quint16(request.profile->port), request.prefixes, replacement)) {
            fail("guard_failed"); return;
        }
        if (!leaseValid()) { fail("lease_expired"); return; }
        auto reservation = QTcpServer();
        if (!reservation.listen(QHostAddress::LocalHost, 0)) { fail("listener_failed"); return; }
        auto profile = *request.profile; profile.host = address.toString();
        _configuration = TunnelConfiguration(profile, physical, request.prefixes, reservation.serverPort(),
            QUuid::createUuid().toString(QUuid::Id128), QUuid::createUuid().toString(QUuid::Id128));
        _process.setProgram(_core);
        _process.setArguments({"run", "-config", "stdin:", "-format", "json"});
        _process.setWorkingDirectory(QFileInfo(_core).absolutePath());
        _process.setStandardOutputFile(QProcess::nullDevice()); _process.setStandardErrorFile(QProcess::nullDevice());
        auto environment = QProcessEnvironment(); environment.insert("SystemRoot", qEnvironmentVariable("SystemRoot"));
        _process.setProcessEnvironment(environment);
        _process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *a) { a->flags |= CREATE_NO_WINDOW; });
        reservation.close(); _process.start();
    }
    QByteArray response(const QString &error = {}) const {
        const auto guard = _tunnel.guard();
        const auto detail = guard == WindowsTunnel::Guard::Unknown ? QStringLiteral("guard_unknown") : error.isEmpty() ? _error : error;
        return QJsonDocument(QJsonObject{{"version", 1}, {"state", _state}, {"guard", guard == WindowsTunnel::Guard::Present},
            {"latency_ms", _latency}, {"error", detail}, {"recovery_attempt", _recovery.attempts()},
            {"retry_after_ms", _recovery.pending() ? qMax<qint64>(0, _recovery.due() - _clock.elapsed()) : 0}}).toJson(QJsonDocument::Compact);
    }
    bool stopCore() {
        _stopping = true; stopProbe();
        _process.kill(); _process.waitForFinished(3000);
        if (_job) CloseHandle(_job); _job = nullptr;
        if (_process.state() != QProcess::NotRunning) _process.waitForFinished(1500);
        _configuration.fill('\0'); _configuration.clear(); _latency = -1; _stopping = false;
        return _process.state() == QProcess::NotRunning;
    }
    void fail(const char *error) {
        ++_generation;
        const auto stopped = stopCore();
        if (stopped) _tunnel.removeAdapter();
        _error = stopped ? QString::fromLatin1(error) : QStringLiteral("core_stop_failed");
        const auto retryable = _error == u"probe_failed" || _error == u"probe_timeout"
            || _error == u"tun_address_unavailable" || _error == u"core_exited"
            || _error == u"core_failed" || _error == u"no_safe_uplink";
        if (retryable && _active && GlobalAddress(_endpoint)
                && _recovery.schedule(_clock.elapsed(), leaseValid(), _tunnel.guard() == WindowsTunnel::Guard::Present, stopped)) {
            _state = QStringLiteral("recovering"); return;
        }
        cancelRecovery();
        _state = _tunnel.blocked() ? QStringLiteral("blocked") : QStringLiteral("idle");
        if (_state == u"idle") { _owner.clear(); if (!_journal.isEmpty()) QFile::remove(_journal); }
    }
    bool probeCurrent(ProbeEpoch::Token token) const {
        return _probe && leaseValid() && _probeEpoch.current(token, _state == u"verifying",
            _process.state() == QProcess::Running, _stopping, _shuttingDown);
    }
    void stopProbe() {
        _probeEpoch.cancel(); _probing = false; _response.clear();
        if (_probe) {
            auto socket = _probe.release();
            socket->disconnect(this); socket->abort(); socket->deleteLater();
        }
    }
    void probe() {
        stopProbe();
        _state = QStringLiteral("verifying"); _latency = -1; _probing = true; _probeStarted = _clock.elapsed();
        const auto token = _probeEpoch.begin();
        _probe = std::make_unique<QSslSocket>();
        const auto socket = _probe.get();
        connect(socket, &QSslSocket::encrypted, this, [this, socket, token] {
            if (!probeCurrent(token)) return;
            socket->write("GET /cdn-cgi/trace HTTP/1.1\r\nHost: 1.1.1.1\r\nConnection: close\r\nCache-Control: no-store\r\n\r\n");
        });
        connect(socket, &QSslSocket::readyRead, this, [this, socket, token] {
            if (!probeCurrent(token)) return;
            _response += socket->readAll();
            if (_response.size() > 65536) { fail("probe_too_large"); return; }
            if (_response.contains("\r\n\r\n")) {
                if (!_response.startsWith("HTTP/1.1 200 ") && !_response.startsWith("HTTP/1.0 200 ")) { fail("probe_failed"); return; }
                if (_tunnel.guard() != WindowsTunnel::Guard::Present) { fail("guard_unknown"); return; }
                _latency = _clock.elapsed() - _probeStarted; _state = QStringLiteral("ready"); _error.clear();
                stopProbe(); _probeDue = _clock.elapsed() + 30000;
            }
        });
        connect(socket, &QSslSocket::errorOccurred, this, [this, token] {
            if (probeCurrent(token)) fail("probe_failed");
        });
        QTimer::singleShot(10000, this, [this, token] { if (probeCurrent(token)) fail("probe_timeout"); });
        socket->setProxy(QNetworkProxy::NoProxy); socket->setPeerVerifyMode(QSslSocket::VerifyPeer);
        socket->setProtocol(QSsl::TlsV1_2OrLater);
        if (!socket->bind(QHostAddress(QStringLiteral("198.18.25.1")))) { fail("tun_address_unavailable"); return; }
        socket->connectToHostEncrypted(QStringLiteral("1.1.1.1"), 443);
    }
    QString _directory, _journal, _core, _owner, _error, _state = QStringLiteral("idle");
    WindowsTunnel _tunnel;
    RecoveryBudget _recovery;
    std::optional<Request> _active;
    QHostAddress _endpoint;
    QProcess _process;
    std::unique_ptr<QSslSocket> _probe;
    ProbeEpoch _probeEpoch;
    QTimer _timer;
    QElapsedTimer _clock;
    QByteArray _configuration, _response;
    quint64 _generation = 0;
    qint64 _heartbeat = 0, _expires = 0, _leaseDeadline = 0, _probeDue = 0, _probeStarted = 0, _latency = -1;
    HANDLE _job = nullptr;
    bool _initialized = false, _stopping = false, _probing = false, _shuttingDown = false;
};

bool Transfer(HANDLE pipe, char *data, DWORD size, bool write, ULONGLONG deadline) {
    DWORD done = 0;
    while (done < size) {
        const auto now = GetTickCount64();
        if (now >= deadline) return false;
        auto operation = OVERLAPPED{}; operation.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        if (!operation.hEvent) return false;
        DWORD count = 0;
        auto ok = write ? WriteFile(pipe, data + done, size - done, &count, &operation)
                        : ReadFile(pipe, data + done, size - done, &count, &operation);
        if (!ok && GetLastError() == ERROR_IO_PENDING) {
            HANDLE events[]{StopEvent, operation.hEvent};
            ok = WaitForMultipleObjects(2, events, FALSE, DWORD(deadline - now)) == WAIT_OBJECT_0 + 1
                && GetOverlappedResult(pipe, &operation, &count, FALSE);
            if (!ok) { CancelIoEx(pipe, &operation); GetOverlappedResult(pipe, &operation, &count, TRUE); }
        }
        CloseHandle(operation.hEvent);
        if (!ok || !count) return false;
        done += count;
    }
    return true;
}
void Serve(Controller *controller) {
    PSECURITY_DESCRIPTOR descriptor = nullptr;
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;GRGW;;;IU)",
        SDDL_REVISION_1, &descriptor, nullptr)) { SetEvent(StopEvent); return; }
    auto security = SECURITY_ATTRIBUTES{sizeof(SECURITY_ATTRIBUTES), descriptor, FALSE};
    const auto pipe = CreateNamedPipeW(L"\\\\.\\pipe\\AriVPN.Service.v1",
            PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | FILE_FLAG_FIRST_PIPE_INSTANCE,
            PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
            1, kMaximumMessage + 4, kMaximumMessage + 4, 3000, &security);
    if (pipe == INVALID_HANDLE_VALUE) { LocalFree(descriptor); SetEvent(StopEvent); return; }
    while (WaitForSingleObject(StopEvent, 0) != WAIT_OBJECT_0) {
        auto operation = OVERLAPPED{}; operation.hEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        auto connected = ConnectNamedPipe(pipe, &operation); const auto error = GetLastError();
        if (!connected && error == ERROR_PIPE_CONNECTED) connected = TRUE;
        else if (!connected && error == ERROR_IO_PENDING) {
            HANDLE events[]{StopEvent, operation.hEvent}; DWORD count = 0;
            connected = WaitForMultipleObjects(2, events, FALSE, INFINITE) == WAIT_OBJECT_0 + 1
                && GetOverlappedResult(pipe, &operation, &count, FALSE);
            if (!connected) { CancelIoEx(pipe, &operation); GetOverlappedResult(pipe, &operation, &count, TRUE); }
        }
        CloseHandle(operation.hEvent);
        if (connected) {
            const auto deadline = GetTickCount64() + 5000;
            auto header = quint32(0);
            if (Transfer(pipe, reinterpret_cast<char *>(&header), 4, false, deadline)) {
                const auto length = ntohl(header);
                if (length && length <= kMaximumMessage) {
                    auto data = QByteArray(int(length), '\0');
                    if (Transfer(pipe, data.data(), length, false, deadline)) {
                        const auto peer = Caller(pipe);
                        const auto parsed = ParseRequest(data, QDateTime::currentSecsSinceEpoch());
                        data.fill('\0');
                        if (peer && parsed) {
                            const auto promise = std::make_shared<std::promise<QByteArray>>();
                            const auto canceled = std::make_shared<std::atomic_bool>(false);
                            auto future = promise->get_future();
                            QMetaObject::invokeMethod(controller, [controller, promise, canceled, parsed = *parsed, peer = *peer] {
                                if (!canceled->load()) promise->set_value(controller->request(parsed, peer));
                            }, Qt::QueuedConnection);
                            for (int attempts = 0; attempts < 30 && WaitForSingleObject(StopEvent, 0) != WAIT_OBJECT_0; ++attempts) {
                                if (future.wait_for(std::chrono::milliseconds(100)) == std::future_status::ready) break;
                            }
                            if (future.wait_for(std::chrono::milliseconds(0)) == std::future_status::ready) {
                                auto result = future.get();
                                header = htonl(quint32(result.size()));
                                if (Transfer(pipe, reinterpret_cast<char *>(&header), 4, true, deadline)) Transfer(pipe, result.data(), DWORD(result.size()), true, deadline);
                            } else canceled->store(true);
                        }
                    }
                }
            }
        }
        DisconnectNamedPipe(pipe);
    }
    CloseHandle(pipe);
    LocalFree(descriptor);
}

bool CoreStillRunning(const QString &corePath) {
    const auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return true;
    auto entry = PROCESSENTRY32W{}; entry.dwSize = sizeof(entry);
    auto running = false;
    for (auto next = Process32FirstW(snapshot, &entry); next; next = Process32NextW(snapshot, &entry)) {
        if (QString::fromWCharArray(entry.szExeFile).compare(QStringLiteral("xray.exe"), Qt::CaseInsensitive) != 0) continue;
        const auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, entry.th32ProcessID);
        if (!process) { running = true; break; }
        wchar_t path[32768]{}; DWORD size = 32768;
        const auto queried = QueryFullProcessImageNameW(process, 0, path, &size);
        CloseHandle(process);
        if (!queried || QDir::fromNativeSeparators(QString::fromWCharArray(path, int(size))).compare(corePath, Qt::CaseInsensitive) == 0) {
            running = true; break;
        }
    }
    CloseHandle(snapshot);
    return running;
}

void WINAPI ServiceMain(DWORD, LPWSTR *) {
    StatusHandle = RegisterServiceCtrlHandlerW(kName, Control);
    if (!StatusHandle) return;
    Report(SERVICE_START_PENDING);
    auto lock = MachineLock();
    if (!lock.acquire()) { Status.dwWin32ExitCode = ERROR_BUSY; Report(SERVICE_STOPPED); return; }
    int argc = 1; auto bytes = Executable.toLocal8Bit(); char *argv[]{bytes.data(), nullptr};
    auto app = QCoreApplication(argc, argv);
    if (!TrustedServiceInstallation(Executable)) { Status.dwWin32ExitCode = ERROR_ACCESS_DENIED; Report(SERVICE_STOPPED); return; }
    auto controller = Controller(DataDirectory());
    auto server = std::thread([&] { Serve(&controller); });
    Report(SERVICE_RUNNING);
    auto watch = QTimer(); watch.setInterval(250);
    QObject::connect(&watch, &QTimer::timeout, &app, [&] { if (WaitForSingleObject(StopEvent, 0) == WAIT_OBJECT_0) app.quit(); });
    watch.start(); app.exec(); SetEvent(StopEvent);
    if (!controller.shutdown()) Status.dwWin32ExitCode = ERROR_PROCESS_ABORTED;
    // Drain queued RPC work while the worker is winding down; its deadline is bounded.
    for (int i = 0; i < 15; ++i) { QCoreApplication::processEvents(); Sleep(10); }
    server.join(); Report(SERVICE_STOPPED);
}
}

int main(int argc, char **argv) {
    wchar_t file[32768]{};
    if (!GetModuleFileNameW(nullptr, file, 32768)) return 1;
    Executable = QString::fromWCharArray(file);
    StopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!StopEvent) return 1;
    if (argc == 2 && QByteArray(argv[1]) == "--recover-network") {
        auto app = QCoreApplication(argc, argv);
        auto lock = MachineLock(); if (!lock.acquire()) return 1;
        const auto manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
        if (!manager) return 1;
        const auto service = OpenServiceW(manager, kName, SERVICE_QUERY_STATUS);
        auto state = SERVICE_STATUS_PROCESS{}; DWORD size = 0;
        const auto openError = service ? ERROR_SUCCESS : GetLastError();
        const auto stopped = (!service && openError == ERROR_SERVICE_DOES_NOT_EXIST) || (service && QueryServiceStatusEx(service, SC_STATUS_PROCESS_INFO,
            reinterpret_cast<LPBYTE>(&state), sizeof(state), &size) && state.dwCurrentState == SERVICE_STOPPED);
        if (service) CloseServiceHandle(service); CloseServiceHandle(manager);
        if (!stopped || !TrustedServiceInstallation(Executable)) return 1;
        HANDLE token = nullptr; TOKEN_ELEVATION elevation{}; DWORD tokenSize = 0;
        const auto elevated = OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)
            && GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &tokenSize) && elevation.TokenIsElevated;
        if (token) CloseHandle(token);
        if (!elevated) return 1;
        const auto directory = DataPath();
        if (directory.isEmpty()) return 1;
        if (CoreStillRunning(QCoreApplication::applicationDirPath() + QStringLiteral("/core/xray.exe"))) return 1;
        auto tunnel = WindowsTunnel(); tunnel.initialize(QCoreApplication::applicationDirPath() + QStringLiteral("/core"));
        const auto ok = tunnel.release();
        // Recovery must remain possible if metadata is damaged. Never follow a
        // user-created junction or alter a directory with an untrusted owner.
        if (ok && QFileInfo::exists(directory) && ProtectedServiceDirectory(directory))
            QFile::remove(directory + QStringLiteral("/owner.json"));
        return ok ? 0 : 1;
    }
    SERVICE_TABLE_ENTRYW services[]{{const_cast<LPWSTR>(kName), ServiceMain}, {nullptr, nullptr}};
    const auto ok = StartServiceCtrlDispatcherW(services);
    CloseHandle(StopEvent);
    return ok ? 0 : 1;
}
