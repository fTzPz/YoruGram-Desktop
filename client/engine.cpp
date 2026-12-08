#include "engine.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSysInfo>
#include <QTcpServer>
#include <QUuid>
#ifdef Q_OS_WIN
#include <windows.h>
#elif defined(__linux__)
#include <signal.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <unistd.h>
#endif

namespace AriVpnClient {

Engine::Engine(QObject *parent) : QObject(parent) {
#ifdef ARIVPN_EXPERIMENTAL_SYSTEM_TUN
    _service = std::make_unique<ServiceClient>();
    connect(_service.get(), &ServiceClient::changed, this, [this] {
        if (!_systemMode && !_service->requiresDisconnect()) return;
        if (_process.state() != QProcess::NotRunning) {
            _systemMode = false; stop(); _process.waitForFinished(1500);
        }
        _systemMode = _service->requiresDisconnect();
        _latency = _service->latency();
        using S = ServiceClient::State;
        const auto state = _service->state();
        setState(state == S::Idle ? State::Idle : state == S::Ready ? State::Ready
            : state == S::Starting ? State::Starting : state == S::Verifying ? State::Verifying : state == S::Stopping ? State::Stopping : State::Failed,
            _service->message());
    });
#endif
    _deadline.setSingleShot(true);
    _portTimer.setInterval(100);
    _health.setInterval(30000);
    _expiry.setInterval(1000);
    connect(&_deadline, &QTimer::timeout, this, [this] {
        fail(QStringLiteral("Проверка соединения не завершилась вовремя."));
    });
    connect(&_portTimer, &QTimer::timeout, this, &Engine::checkPort);
    connect(&_health, &QTimer::timeout, this, &Engine::probe);
    connect(&_expiry, &QTimer::timeout, this, [this] {
        if (_expiresAt && QDateTime::currentSecsSinceEpoch() >= _expiresAt) {
            fail(QStringLiteral("Срок доступа истёк. Обновите подписку."));
        }
    });
    connect(&_socket, &QTcpSocket::connected, this, [this] {
        _socket.abort();
        _portTimer.stop();
        if (_state == State::Starting) probe();
    });
    connect(&_process, &QProcess::started, this, [this] {
        if (!containProcess()) {
            fail(QStringLiteral("Не удалось обеспечить завершение компонента вместе с клиентом."));
            return;
        }
        const auto expected = _configuration.size();
        const auto written = _process.write(_configuration);
        _configuration.fill('\0');
        _configuration.clear();
        if (written != expected) {
            fail(QStringLiteral("Компонент подключения не принял настройки."));
            return;
        }
        _process.closeWriteChannel();
        _portTimer.start();
    });
    connect(&_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError) {
        if (_state != State::Stopping && _state != State::Idle && _state != State::Failed) {
            fail(QStringLiteral("Не удалось запустить компонент подключения."));
        }
    });
    connect(&_process, &QProcess::finished, this, [this](int, QProcess::ExitStatus) {
        closeContainment();
        if (_state == State::Stopping) {
            setState(State::Idle, QStringLiteral("Отключено"));
        } else if (_state != State::Idle && _state != State::Failed) {
            fail(QStringLiteral("Компонент подключения завершился. Трафик через прокси остановлен."));
        }
    });
}

Engine::~Engine() {
    stop();
    if (_process.state() != QProcess::NotRunning) {
        _process.kill();
        _process.waitForFinished(1500);
    }
    closeContainment();
}

QByteArray Engine::ExpectedCoreHash() {
    if (QSysInfo::currentCpuArchitecture() != u"x86_64") return {};
#ifdef Q_OS_WIN
    return QByteArray("1ca7a2cf61ba2c5d20b21a80d405b57933939751081cb289f07bd8ddf7cc3185");
#elif defined(__linux__)
    return QByteArray("e87bce586acdb9136aa5b1f1d9c8db9f1ea1d145b6d86368c7f6f662f9f6a66d");
#else
    return {};
#endif
}

void Engine::start(const Profile &profile, qint64 expiresAt, const QString &corePath,
        const QUrl &probeUrl, const QSslConfiguration &tls, bool systemTunnel, const QStringList &prefixes, bool autoReconnect) {
    if (_process.state() != QProcess::NotRunning || requiresDisconnect()) return;
#ifdef ARIVPN_EXPERIMENTAL_SYSTEM_TUN
    if (systemTunnel) {
        _systemMode = true;
        _service->start(profile, expiresAt, prefixes, autoReconnect);
        return;
    }
#else
    Q_UNUSED(prefixes); Q_UNUSED(autoReconnect);
    if (systemTunnel) { fail(QStringLiteral("Системный VPN недоступен в этой сборке.")); return; }
#endif
    stop();
    const auto info = QFileInfo(corePath);
    auto file = QFile(info.absoluteFilePath());
    if (ExpectedCoreHash().isEmpty() || !info.isFile() || info.isSymLink()
        || !info.isExecutable() || info.size() > 128 * 1024 * 1024
        || !file.open(QIODevice::ReadOnly)
        || QCryptographicHash::hash(file.readAll(), QCryptographicHash::Sha256).toHex() != ExpectedCoreHash()) {
        fail(QStringLiteral("Компонент подключения отсутствует или не прошёл проверку версии. Установите официальный комплект AriVPN."));
        return;
    }
    if (!probeUrl.isValid() || probeUrl.scheme() != u"https"
        || probeUrl.host().isEmpty() || !probeUrl.userInfo().isEmpty()
        || probeUrl.hasFragment() || probeUrl.hasQuery()
        || (expiresAt && expiresAt <= QDateTime::currentSecsSinceEpoch())) {
        fail(QStringLiteral("Профиль истёк или адрес проверки недействителен."));
        return;
    }
    auto reservation = QTcpServer();
    if (!reservation.listen(QHostAddress::LocalHost, 0)) {
        fail(QStringLiteral("Не удалось открыть локальный порт."));
        return;
    }
    _port = reservation.serverPort();
    _user = QUuid::createUuid().toString(QUuid::Id128);
    _password = QUuid::createUuid().toString(QUuid::Id128);
    _configuration = XrayConfiguration(profile, _port, _user, _password);
    _probeUrl = probeUrl;
    _tls = tls;
    _tls.setPeerVerifyMode(QSslSocket::VerifyPeer);
    _tls.setProtocol(QSsl::TlsV1_2OrLater);
    _expiresAt = expiresAt;
    _latency = -1;
    _network.setProxy(QNetworkProxy(QNetworkProxy::Socks5Proxy,
        QStringLiteral("127.0.0.1"), _port, _user, _password));
    _process.setProgram(info.absoluteFilePath());
    _process.setArguments({QStringLiteral("run"), QStringLiteral("-config"), QStringLiteral("stdin:"),
        QStringLiteral("-format"), QStringLiteral("json")});
    _process.setStandardOutputFile(QProcess::nullDevice());
    _process.setStandardErrorFile(QProcess::nullDevice());
    auto environment = QProcessEnvironment();
#ifdef Q_OS_WIN
    environment.insert(QStringLiteral("SystemRoot"), qEnvironmentVariable("SystemRoot"));
    _process.setCreateProcessArgumentsModifier([](QProcess::CreateProcessArguments *args) {
        args->flags |= CREATE_NO_WINDOW;
    });
#elif defined(__linux__)
    const auto parentPid = getpid();
    _process.setChildProcessModifier([parentPid] {
        struct rlimit limits = {0, 0};
        if (setrlimit(RLIMIT_CORE, &limits) != 0
            || prctl(PR_SET_PDEATHSIG, SIGKILL) != 0
            || getppid() != parentPid) _exit(125);
    });
#endif
    _process.setProcessEnvironment(environment);
    reservation.close();
    setState(State::Starting, QStringLiteral("Запускается защищённый прокси…"));
    _deadline.start(15000);
    _expiry.start();
    _process.start();
}

bool Engine::containProcess() {
#ifdef Q_OS_WIN
    auto job = CreateJobObjectW(nullptr, nullptr);
    if (!job) return false;
    auto limits = JOBOBJECT_EXTENDED_LIMIT_INFORMATION{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    const auto process = OpenProcess(PROCESS_SET_QUOTA | PROCESS_TERMINATE,
        FALSE, DWORD(_process.processId()));
    const auto ok = process && SetInformationJobObject(job, JobObjectExtendedLimitInformation,
        &limits, sizeof(limits)) && AssignProcessToJobObject(job, process);
    if (process) CloseHandle(process);
    if (!ok) { CloseHandle(job); return false; }
    _job = job;
#endif
    return true;
}

void Engine::closeContainment() {
#ifdef Q_OS_WIN
    if (_job) CloseHandle(HANDLE(_job));
#endif
    _job = nullptr;
}

void Engine::checkPort() {
    if (_state != State::Starting || _process.state() != QProcess::Running) return;
    if (_socket.state() == QAbstractSocket::UnconnectedState) {
        _socket.connectToHost(QHostAddress::LocalHost, _port);
    }
}

void Engine::probe() {
    if (_reply || _process.state() != QProcess::Running
        || (_state != State::Starting && _state != State::Ready)) return;
    const auto generation = _generation;
    setState(State::Verifying, QStringLiteral("Проверяется HTTPS через выбранный сервер…"));
    auto request = QNetworkRequest(_probeUrl);
    request.setSslConfiguration(_tls);
    request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual);
    request.setRawHeader("Cache-Control", "no-store");
    _elapsed.start();
    const auto reply = _network.get(request);
    _reply = reply;
    reply->setReadBufferSize(65537);
    connect(reply, &QNetworkReply::readyRead, reply, [reply] {
        if (reply->bytesAvailable() > 65536) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, generation] {
        const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto ok = reply->error() == QNetworkReply::NoError && (status == 200 || status == 204)
            && reply->bytesAvailable() <= 65536;
        reply->deleteLater();
        if (generation != _generation) return;
        _reply = nullptr;
        _deadline.stop();
        if (!ok || _process.state() != QProcess::Running) {
            fail(QStringLiteral("Сервер не прошёл проверку HTTPS. Выберите другой или обновите подписку."));
            return;
        }
        _latency = _elapsed.elapsed();
        setState(State::Ready, QStringLiteral("Прокси проверен • HTTPS доступен"));
        _health.start();
    });
    _deadline.start(8000);
}

void Engine::observeSystem() {
#ifdef ARIVPN_EXPERIMENTAL_SYSTEM_TUN
    _service->observe();
#endif
}

bool Engine::requiresDisconnect() const {
#ifdef ARIVPN_EXPERIMENTAL_SYSTEM_TUN
    return _systemMode && _service->requiresDisconnect();
#else
    return false;
#endif
}

void Engine::stop() {
#ifdef ARIVPN_EXPERIMENTAL_SYSTEM_TUN
    if (_systemMode) {
        _service->disconnectTunnel();
        return;
    }
#endif
    ++_generation;
    _deadline.stop();
    _portTimer.stop();
    _health.stop();
    _expiry.stop();
    _socket.abort();
    if (_reply) { _reply->abort(); _reply->deleteLater(); _reply = nullptr; }
    _network.clearConnectionCache();
    _configuration.fill('\0');
    _configuration.clear();
    _password.fill(QChar());
    _password.clear();
    _user.clear();
    _latency = -1;
    _port = 0;
    if (_process.state() != QProcess::NotRunning) {
        setState(State::Stopping, QStringLiteral("Отключение…"));
        _process.kill();
    } else {
        closeContainment();
        setState(State::Idle, QStringLiteral("Отключено"));
    }
}

void Engine::fail(const QString &message) {
    stop();
    setState(State::Failed, message);
}

void Engine::setState(State state, const QString &message) {
    _state = state;
    _message = message;
    emit changed();
}

}
