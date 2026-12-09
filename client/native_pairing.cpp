#include "native_pairing.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <algorithm>
#include <array>

namespace AriVpnClient {
namespace {

constexpr int kMaxPairingSeconds = 300;
constexpr int kMaxResponse = 1024 * 1024;

QByteArray NewSecret() {
    auto random = std::array<quint32, 8>{};
    QRandomGenerator::system()->fillRange(random.data(), random.size());
    return QByteArray(reinterpret_cast<const char *>(random.data()), sizeof(random))
        .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}

QByteArray Json(const QJsonObject &object) {
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

QString Digest(const QByteArray &secret) {
    return QString::fromLatin1(QCryptographicHash::hash(secret, QCryptographicHash::Sha256).toHex());
}

bool ValidCode(const QString &code) {
    static const auto pattern = QRegularExpression(
        QStringLiteral("\\A[0-9ABCDEFGHJKMNPQRSTVWXYZ]{4}(?:-[0-9ABCDEFGHJKMNPQRSTVWXYZ]{4}){2}\\z"));
    return pattern.match(code).hasMatch();
}

bool ValidExchange(const QByteArray &payload) {
    const auto object = QJsonDocument::fromJson(payload).object();
    static const auto device = QRegularExpression(QStringLiteral("\\A[a-f0-9]{32}\\z"));
    const auto expires = object.value("expires_at").toInteger();
    return object.value("state").toString() == u"pending"
        && device.match(object.value("device_id").toString()).hasMatch()
        && expires > QDateTime::currentSecsSinceEpoch() && expires <= 253402300799;
}

}

QUrl NativeOrigin(const QString &input) {
    static const auto pattern = QRegularExpression(
        QStringLiteral("\\Ahttps://[a-zA-Z0-9][a-zA-Z0-9.-]{0,252}(?::[1-9][0-9]{0,4})?\\z"));
    if (!pattern.match(input).hasMatch()) return {};
    const auto url = QUrl(input, QUrl::StrictMode);
    return url.isValid() && !url.host().isEmpty() ? url : QUrl();
}

bool ValidNativeToken(const QByteArray &token) {
    if (token.size() != 43) return false;
    static const auto flags = QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals;
    const auto plain = QByteArray::fromBase64(token, QByteArray::Base64UrlEncoding);
    return plain.size() == 32 && plain.toBase64(flags) == token;
}

NativePairing::NativePairing(const QUrl &origin, Save save, Remove remove)
: _origin(NativeOrigin(origin.toString(QUrl::FullyEncoded)))
, _save(std::move(save))
, _remove(std::move(remove)) {
    _network.setProxy(QNetworkProxy::NoProxy);
    _retry.setSingleShot(true);
    _retry.setTimerType(Qt::PreciseTimer);
    connect(&_retry, &QTimer::timeout, this, [this] {
        if (_state == State::Waiting) {
            if (_recovering) subscribe(true);
            else exchange();
        } else if (_state == State::Canceling) {
            cancelRequest();
        } else if (_state == State::SignedIn) {
            refresh();
        } else {
            emit changed();
        }
    });
}

NativePairing::~NativePairing() {
    if (_reply) {
        disconnect(_reply, nullptr, this, nullptr);
        _reply->abort();
    }
}

bool NativePairing::canStart() const {
    return configured() && _state == State::SignedOut && !_retry.isActive();
}

bool NativePairing::canCancel() const {
    return ((_state == State::Starting || _state == State::Waiting)
            && !_proof.isEmpty() && !_credential.token.isEmpty())
        || (_state == State::Canceling && !busy() && !_retry.isActive());
}

void NativePairing::start(const QString &name) {
    if (!canStart() || name.trimmed().isEmpty() || name.size() > 64) return;
    _exchangeAttempted = false;
    _proof = NewSecret();
    _credential = {NewSecret(), false, _proof};
    // The restart policy is cancellation, not silent continuation. Persist the
    // independent proof and bearer before the first request can reach the server.
    if (!_save(_credential)) {
        _proof.clear();
        _credential = {};
        announce(QStringLiteral("Не удалось сохранить попытку входа в Windows. Вход не начат; повторите попытку."));
        return;
    }
    _registered = true;
    _state = State::Starting;
    request(Operation::Start, Json({{"name", name}, {"platform", "windows"},
        {"proof_digest", Digest(_proof)}, {"token_digest", Digest(_credential.token)}}),
        [this](Response result) {
            if (result.status == 429) {
                const auto seconds = result.retryAfter ? result.retryAfter : kMaxPairingSeconds;
                finish(QStringLiteral("Слишком много попыток входа. Повторите через %1 с.").arg(seconds), seconds);
                return;
            }
            const auto body = QJsonDocument::fromJson(result.payload).object();
            const auto code = body.value("code").toString();
            const auto received = QUrl(body.value("verification_url").toString(), QUrl::StrictMode);
            auto verification = _origin;
            verification.setPath(QStringLiteral("/"));
            verification.setFragment(QStringLiteral("vpn-pairing"));
            const auto expiration = body.value("expires_in").toInt();
            const auto interval = body.value("interval").toInt();
            if (result.status != 201 || received != verification || !ValidCode(code)
                || expiration < 1 || expiration > kMaxPairingSeconds || interval < 1 || interval > expiration) {
                finish(QStringLiteral("Не удалось начать вход. Проверьте адрес сервиса и повторите попытку."));
                return;
            }
            _state = State::Waiting;
            _code = code;
            _verification = verification;
            _interval = interval;
            _deadline.setRemainingTime(expiration * 1000);
            retry(interval);
            announce(QStringLiteral("Введите код в кабинете и подтвердите вход."));
        });
    announce(QStringLiteral("Запрашивается код входа…"));
}

void NativePairing::abandonRequest() {
    ++_requestGeneration;
    if (const auto reply = _reply.data()) {
        _reply.clear();
        reply->abort();
    }
}

void NativePairing::cancel() {
    if (!canCancel()) return;
    abandonRequest();
    _retry.stop();
    _recovering = false;
    _code.clear();
    _verification.clear();
    _state = State::Canceling;
    _credential.revoking = false;
    _credential.cancellationProof = _proof;
    if (_save(_credential)) _registered = true;
    clearSubscription();
    cancelRequest();
}

void NativePairing::cancelRequest() {
    request(Operation::Cancel, Json({{"proof", QString::fromLatin1(_proof)}}),
        [this](Response result) {
            if (result.status != 202) {
                retryCancellation(result.retryAfter);
                return;
            }
            // Pairing receipts expire. The bearer revoke also covers a registration
            // committed before a long offline interval or an interrupted exchange.
            request(Operation::Revoke, {}, [this](Response result) {
                if (result.status == 202 || result.status == 401) {
                    finish(QStringLiteral("Вход отменён. Если профиль был создан, его отзыв запрошен."));
                } else {
                    retryCancellation(result.retryAfter);
                }
            });
        });
    announce(QStringLiteral("Подтверждается отмена входа…"));
}

void NativePairing::retryCancellation(int retryAfter) {
    if (retryAfter > 0) retry(retryAfter);
    announce(_registered
        ? QStringLiteral("Отмена пока не подтверждена. Повторите её; запрос сохранён для следующего запуска.")
        : QStringLiteral("Отмена пока не подтверждена. Повторите её перед закрытием приложения или отзовите профиль в кабинете."));
}

void NativePairing::restore(NativeCredential credential) {
    if (!canStart() || !ValidNativeToken(credential.token)
        || (!credential.cancellationProof.isEmpty() && !ValidNativeToken(credential.cancellationProof))) return;
    _credential = std::move(credential);
    _registered = true;
    if (!_credential.cancellationProof.isEmpty()) {
        _proof = _credential.cancellationProof;
        _state = State::Canceling;
        cancelRequest();
    } else if (_credential.revoking) {
        _state = State::Revoking;
        revoke();
    } else {
        _state = State::SignedIn;
        refresh();
    }
}

void NativePairing::refresh() {
    if (_state == State::SignedIn && !busy()) {
        _retry.stop();
        subscribe(false);
    }
}

void NativePairing::signOut() {
    if (busy() || (_state != State::SignedIn && _state != State::Revoking)) return;
    _retry.stop();
    clearSubscription();
    const auto requested = NativeCredential{_credential.token, true};
    if (_registered && !_credential.revoking && !_save(requested)) {
        announce(QStringLiteral("Не удалось записать запрос выхода в хранилище Windows. Повторите попытку."));
        return;
    }
    _credential.revoking = true;
    _state = State::Revoking;
    revoke();
}

void NativePairing::exchange() {
    if (_deadline.hasExpired()) {
        if (_exchangeAttempted) cancel();
        else finish(QStringLiteral("Срок действия кода истёк. Запросите новый код."));
        return;
    }
    _exchangeAttempted = true;
    request(Operation::Exchange, Json({{"proof", QString::fromLatin1(_proof)}}),
        [this](Response result) {
            if (result.status == 200 && ValidExchange(result.payload)) {
                activate(true);
            } else if (result.status == 404 || result.status == 200) {
                _recovering = true;
                _code.clear();
                _verification.clear();
                subscribe(true);
            } else if (result.status == 409) {
                retry(std::max(_interval, result.retryAfter));
                announce(QStringLiteral("Достигнут лимит профилей. Отзовите ненужный профиль в кабинете."));
            } else {
                retry(std::max(_interval, result.retryAfter));
                announce(result.status == 202 ? QStringLiteral("Ожидается подтверждение в кабинете.")
                    : QStringLiteral("Ответ сервиса недоступен. Повторяем проверку входа."));
            }
        });
    emit changed();
}

void NativePairing::subscribe(bool recoverExchange) {
    request(Operation::Subscribe, {}, [this, recoverExchange](Response result) {
        if (result.status == 401) {
            finish(QStringLiteral("Вход не подтверждён или доступ истёк. Войдите заново."));
            return;
        }
        auto profile = result.status == 200
            ? ParseNativeSubscription(result.payload, QDateTime::currentSecsSinceEpoch()) : std::nullopt;
        if (recoverExchange && (profile || result.status == 503)) {
            activate(profile.has_value());
            return;
        }
        if (recoverExchange) {
            if (_deadline.hasExpired()) {
                cancel();
            } else {
                retry(std::max(_interval, result.retryAfter));
                announce(QStringLiteral("Проверяем состояние подтверждения входа."));
            }
            return;
        }
        if (profile) {
            if (_subscription != profile) {
                _subscription = std::move(profile);
                emit subscriptionChanged();
            }
            announce(QStringLiteral("Получена подписка AriVPN. Выберите сервер."));
        } else {
            clearSubscription();
            announce(result.status == 503 ? QStringLiteral("Ожидается подтверждение доступных узлов.")
                : QStringLiteral("Не удалось проверить доступ. Следующая проверка выполняется автоматически."));
        }
        retry(std::max(result.status == 503 ? 5 : 30, result.retryAfter));
    });
    emit changed();
}

void NativePairing::activate(bool confirmed) {
    const auto active = NativeCredential{_credential.token, false, {}};
    if (!_save(active)) {
        // Keep the durable cancellation checkpoint until cleanup is confirmed.
        // A crash here must never turn an incomplete exchange into a signed-in
        // account or lose the proof of a server-side registration.
        cancel();
        announce(QStringLiteral("Хранилище Windows недоступно. Отменяется вход и отзывается новый профиль."));
        return;
    }
    _credential = active;
    _proof.clear();
    _code.clear();
    _verification.clear();
    _recovering = false;
    _registered = true;
    _state = State::SignedIn;
    subscribe(false);
    announce(confirmed ? QStringLiteral("Вход подтверждён. Получаем подписку.")
        : QStringLiteral("Проверяем состояние входа и доступность узлов."));
}

void NativePairing::revoke() {
    request(Operation::Revoke, {}, [this](Response result) {
        if (result.status != 202 && result.status != 401) {
            announce(QStringLiteral("Сервер не подтвердил отзыв. Повторите выход или проверьте профиль в кабинете."));
            return;
        }
        finish(result.status == 202 ? QStringLiteral("Отзыв запрошен. Узлы применят его при обновлении доступа.")
            : QStringLiteral("Доступ приложения уже недействителен."));
    });
    announce(QStringLiteral("Запрашивается отзыв профиля AriVPN…"));
}

void NativePairing::finish(const QString &message, int cooldown) {
    if (_registered && !_remove()) {
        const auto canceling = !_credential.cancellationProof.isEmpty();
        _credential.revoking = !canceling;
        _state = canceling ? State::Canceling : State::Revoking;
        clearSubscription();
        announce(canceling
            ? QStringLiteral("Отмена подтверждена, но сохранённую запись удалить не удалось. Повторите отмену.")
            : QStringLiteral("Не удалось удалить токен приложения из хранилища Windows. Повторите выход."));
        return;
    }
    _retry.stop();
    _state = State::SignedOut;
    _proof.clear();
    _credential = {};
    _code.clear();
    _verification.clear();
    _recovering = false;
    _registered = false;
    _exchangeAttempted = false;
    if (cooldown > 0) retry(cooldown);
    clearSubscription();
    announce(message);
}

void NativePairing::announce(const QString &message) {
    _message = message;
    emit changed();
}

void NativePairing::clearSubscription() {
    if (_subscription) {
        _subscription.reset();
        emit subscriptionChanged();
    }
}

void NativePairing::retry(int seconds) {
    auto delay = seconds * 1000;
    if (_state == State::Waiting && !_recovering) {
        delay = int(std::min(qint64(delay), _deadline.remainingTime()));
    }
    _retry.start(std::max(0, delay));
}

void NativePairing::request(Operation operation, const QByteArray &body,
        std::function<void(Response)> done) {
    auto url = _origin;
    switch (operation) {
    case Operation::Start: url.setPath(QStringLiteral("/v1/vpn/pairings")); break;
    case Operation::Exchange: url.setPath(QStringLiteral("/v1/vpn/pairings/exchange")); break;
    case Operation::Cancel: url.setPath(QStringLiteral("/v1/vpn/pairings/cancel")); break;
    case Operation::Subscribe:
    case Operation::Revoke: url.setPath(QStringLiteral("/v1/vpn/native/subscription")); break;
    }
    auto request = QNetworkRequest(url);
    request.setRawHeader("Accept", operation == Operation::Subscribe ? OrbitAccept : "application/json");
    request.setRawHeader("Cache-Control", "no-store");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    if (operation == Operation::Subscribe || operation == Operation::Revoke) {
        request.setRawHeader("Authorization", "Bearer " + _credential.token);
        _reply = operation == Operation::Subscribe ? _network.get(request) : _network.deleteResource(request);
    } else {
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        _reply = _network.post(request, body);
    }
    const auto reply = _reply.data();
    const auto generation = ++_requestGeneration;
    reply->setReadBufferSize(kMaxResponse + 1);
    connect(reply, &QNetworkReply::readyRead, reply, [reply] {
        if (reply->bytesAvailable() > kMaxResponse) reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, url, generation, done = std::move(done)] {
        if (generation != _requestGeneration) {
            reply->deleteLater();
            return;
        }
        auto result = Response();
        const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto safeStatus = status >= 400 || (status >= 200 && status < 300 && reply->error() == QNetworkReply::NoError);
        if (reply->url() == url && safeStatus && reply->error() != QNetworkReply::OperationCanceledError
            && reply->bytesAvailable() <= kMaxResponse) {
            result.status = status;
            result.retryAfter = std::clamp(reply->rawHeader("Retry-After").toInt(), 0, kMaxPairingSeconds);
            result.payload = reply->readAll();
        }
        _reply.clear();
        reply->deleteLater();
        done(std::move(result));
    });
    QTimer::singleShot(8000, reply, [reply] { if (!reply->isFinished()) reply->abort(); });
}

}
