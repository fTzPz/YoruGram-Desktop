#include "native_cloud.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSet>
#include <array>
#include <cmath>

namespace AriVpnClient {
namespace {
constexpr qint64 kMaxRevision = 9007199254740990LL;
constexpr int kMaxPayload = 131072;
QByteArray Json(const QJsonObject &value) { return QJsonDocument(value).toJson(QJsonDocument::Compact); }
bool Exact(const QJsonObject &value, const QStringList &keys) {
    const auto actual = value.keys();
    return QSet<QString>(actual.cbegin(), actual.cend()) == QSet<QString>(keys.cbegin(), keys.cend());
}
bool Integer(const QJsonValue &value, qint64 minimum, qint64 maximum) {
    return value.isDouble() && std::isfinite(value.toDouble()) && value.toDouble() >= double(minimum)
        && value.toDouble() <= double(maximum) && value.toDouble() == std::floor(value.toDouble());
}
std::optional<QStringList> Ids(const QJsonValue &value, int maximum = 100) {
    if (!value.isArray() || value.toArray().size() > maximum) return {};
    static const auto pattern = QRegularExpression(QStringLiteral("\\A[a-z0-9][a-z0-9-]{0,31}\\z"));
    auto result = QStringList();
    for (const auto &id : value.toArray()) {
        if (!id.isString() || !pattern.match(id.toString()).hasMatch() || result.contains(id.toString())) return {};
        result.push_back(id.toString());
    }
    result.sort(); return result;
}
QString Digest(const QByteArray &value) { return QString::fromLatin1(QCryptographicHash::hash(value, QCryptographicHash::Sha256).toHex()); }
QByteArray NewSecret() {
    auto random = std::array<quint32, 8>{}; QRandomGenerator::system()->fillRange(random.data(), random.size());
    return QByteArray(reinterpret_cast<const char *>(random.data()), sizeof(random))
        .toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
}
bool Access(const QByteArray &payload, bool active) {
    if (!StrictJson(payload)) return false;
    const auto value = QJsonDocument::fromJson(payload).object();
    return Exact(value, {"state", "account_id", "device_name", "platform", "expires_at", "scopes"})
        && value["state"].toString() == (active ? u"active" : u"awaiting_approval")
        && Integer(value["account_id"], 1, kMaxRevision) && Integer(value["expires_at"], 1, 253402300799)
        && value["device_name"].isString() && value["device_name"].toString().size() <= 160
        && (value["platform"].toString() == u"android" || value["platform"].toString() == u"windows")
        && value["scopes"].toArray() == QJsonArray{"settings:read", "settings:write"};
}
}

QJsonObject CloudPreferences::json() const {
    return {{"theme", theme}, {"accent", accent}, {"text_size", textSize}, {"compact", compact},
        {"reduce_motion", reduceMotion}, {"favorite_node_ids", QJsonArray::fromStringList(favorites)}};
}
std::optional<CloudPreferences> CloudPreferences::parse(const QJsonValue &input) {
    if (!input.isObject()) return {};
    const auto value = input.toObject();
    if (!Exact(value, {"theme", "accent", "text_size", "compact", "reduce_motion", "favorite_node_ids"})
        || !QStringList{"system", "light", "dark", "amoled"}.contains(value["theme"].toString())
        || !QStringList{"violet", "blue", "teal", "rose"}.contains(value["accent"].toString())
        || !QStringList{"normal", "large", "larger"}.contains(value["text_size"].toString())
        || !value["compact"].isBool() || !value["reduce_motion"].isBool()) return {};
    const auto ids = Ids(value["favorite_node_ids"]); if (!ids) return {};
    return CloudPreferences{value["theme"].toString(), value["accent"].toString(), value["text_size"].toString(),
        value["compact"].toBool(), value["reduce_motion"].toBool(), *ids};
}
std::optional<CloudDocument> CloudDocument::parse(const QByteArray &payload, const QStringList &fallback) {
    if (payload.size() > kMaxPayload || !StrictJson(payload)) return {};
    const auto value = QJsonDocument::fromJson(payload).object();
    auto keys = QStringList{"schema_version", "revision", "enabled", "preferences", "updated_at"};
    if (value.contains("available_node_ids")) keys.push_back("available_node_ids");
    if (!Exact(value, keys) || !Integer(value["schema_version"], 1, 1)
        || !Integer(value["revision"], 0, kMaxRevision) || !value["enabled"].isBool()
        || !(value["updated_at"].isNull() || Integer(value["updated_at"], 0, 253402300799))) return {};
    auto prefs = value["preferences"].isNull() ? std::optional<CloudPreferences>() : CloudPreferences::parse(value["preferences"]);
    if ((!value["preferences"].isNull() && !prefs) || (value["enabled"].toBool() && !prefs)) return {};
    auto ids = value.contains("available_node_ids") ? Ids(value["available_node_ids"], 2000) : std::optional<QStringList>(fallback);
    if (!ids) return {};
    return CloudDocument{value["revision"].toInteger(), value["enabled"].toBool(), prefs, *ids};
}
void CloudEditor::receive(CloudDocument value) {
    remote = std::move(value);
    if (dirty) { conflict = revision != remote->revision; if (!remote->enabled) consent = false; }
    else acceptRemote();
}
void CloudEditor::acceptRemote() {
    if (!remote) return;
    draft = remote->preferences.value_or(CloudPreferences()); revision = remote->revision;
    dirty = false; conflict = false; consent = remote->enabled;
}
void CloudEditor::rebaseDraft() { if (remote) { revision = remote->revision; conflict = false; } }
std::optional<QJsonObject> CloudEditor::saveBody() const {
    if (!remote || !consent || conflict) return {};
    return QJsonObject{{"revision", revision}, {"consent", true}, {"preferences", draft.json()}};
}

NativeCloud::NativeCloud(const QUrl &origin, Save save, Remove remove)
: _origin(NativeOrigin(origin.toString(QUrl::FullyEncoded))), _save(std::move(save)), _remove(std::move(remove)) {
    _network.setProxy(QNetworkProxy::NoProxy);
}
NativeCloud::~NativeCloud() { abortRequest(); }
bool NativeCloud::canStart() const { return !_origin.isEmpty() && !_unreadable && !_record && !busy() && ValidNativeToken(_vpn); }
bool NativeCloud::linked() const { return _record && _record->phase == u"active" && _record->binding == _binding; }
bool NativeCloud::pending() const { return _record && _record->phase == u"pending"; }
bool NativeCloud::revoking() const { return _record && _record->phase == u"revoking"; }
void NativeCloud::bindVpnToken(const QByteArray &token) {
    const auto identity = ValidNativeToken(token) ? Digest(_origin.toEncoded() + '\n' + token) : QString();
    if (identity != _binding) { _verified = false; _checked = false; _applied = {}; }
    _vpn = ValidNativeToken(token) ? token : QByteArray(); _binding = identity; _known = true; reconcile();
}
void NativeCloud::reconcile() {
    if (!_known || !_record || _unreadable) return;
    if (_record->binding != _binding) {
        _verified = false; _applied = {}; _editor = {};
        if (!revoking()) revoke();
    } else if (!busy() && !_verified && !_checked && linked()) refresh();
}
void NativeCloud::restore(const QByteArray &payload) {
    if (_record || busy()) return;
    const auto value = QJsonDocument::fromJson(payload).object();
    static const auto binding = QRegularExpression(QStringLiteral("\\A[a-f0-9]{64}\\z"));
    const auto token = value["token"].toString().toLatin1();
    const auto draft = value["draft"].isNull() ? std::optional<CloudPreferences>() : CloudPreferences::parse(value["draft"]);
    if (payload.size() > 32768 || !StrictJson(payload)
        || !Exact(value, {"version", "origin", "token", "binding", "phase", "draft", "revision"})
        || !Integer(value["version"], 1, 1) || value["origin"].toString() != _origin.toString(QUrl::FullyEncoded)
        || !ValidNativeToken(token) || !binding.match(value["binding"].toString()).hasMatch()
        || !QStringList{"pending", "active", "revoking"}.contains(value["phase"].toString())
        || !Integer(value["revision"], 0, kMaxRevision) || (!value["draft"].isNull() && !draft)) {
        _unreadable = true; announce(QStringLiteral("Не удалось открыть журнал Cloud. Перед очисткой отзовите разрешение в кабинете.")); return;
    }
    _record = Record{token, value["binding"].toString(), value["phase"].toString(), draft, value["revision"].toInteger()};
    if (draft) { _editor.draft = *draft; _editor.revision = _record->revision; _editor.dirty = true; _editor.consent = false; }
    if (!linked() && _record->phase != u"active") revoke(); else reconcile();
}
bool NativeCloud::persist() {
    if (!_record) return false;
    return _save(Json({{"version", 1}, {"origin", _origin.toString(QUrl::FullyEncoded)},
        {"token", QString::fromLatin1(_record->token)}, {"binding", _record->binding}, {"phase", _record->phase},
        {"draft", _record->draft ? QJsonValue(_record->draft->json()) : QJsonValue(QJsonValue::Null)}, {"revision", _record->revision}}));
}
void NativeCloud::start() {
    if (!canStart()) return;
    _record = Record{NewSecret(), _binding, QStringLiteral("pending"), {}, 0}; retryStart();
}
void NativeCloud::retryStart() {
    if (!pending() || busy() || _record->binding != _binding || !ValidNativeToken(_vpn)) return;
    if (!persist()) { announce(QStringLiteral("Не удалось сохранить отдельный ключ Cloud. Запрос не отправлен; повторите или отмените.")); return; }
    request("POST", QStringLiteral("requests"), Json({{"token_digest", Digest(_record->token)}}), true, [this](Response result) {
        if (result.status == 200 && Access(result.payload, true)) {
            _record->phase = QStringLiteral("active");
            if (!persist()) { revoke(); return; } refresh(); return;
        }
        const auto value = QJsonDocument::fromJson(result.payload).object();
        auto url = _origin; url.setPath(QStringLiteral("/")); url.setFragment(QStringLiteral("cloud-native"));
        static const auto code = QRegularExpression(QStringLiteral("\\A[0-9ABCDEFGHJKMNPQRSTVWXYZ]{4}(?:-[0-9ABCDEFGHJKMNPQRSTVWXYZ]{4}){2}\\z"));
        if (result.status != 201 || !StrictJson(result.payload)
            || !Exact(value, {"state", "code", "verification_url", "expires_in", "interval"})
            || value["state"].toString() != u"awaiting_approval" || !code.match(value["code"].toString()).hasMatch()
            || value["verification_url"].toString() != url.toString(QUrl::FullyEncoded)
            || !Integer(value["expires_in"], 1, 300) || !Integer(value["interval"], 1, 300)) {
            failure(result.status, QStringLiteral("Запрос не подтверждён. Повторите его или отмените; ключ остаётся в защищённом журнале.")); return;
        }
        _code = value["code"].toString(); _verification = url;
        announce(QStringLiteral("Введите код Cloud в кабинете того же аккаунта, затем проверьте разрешение."));
    });
    announce(QStringLiteral("Запрашивается отдельное разрешение Cloud…"));
}
void NativeCloud::refresh() {
    if (busy() || !_record || revoking() || _record->binding != _binding) return;
    _checked = true;
    request("GET", QStringLiteral("access"), {}, false, [this](Response result) {
        if (result.status == 202 && Access(result.payload, false)) { announce(QStringLiteral("Разрешение ожидает подтверждения в кабинете.")); return; }
        if (result.status != 200 || !Access(result.payload, true)) { failure(result.status, QStringLiteral("Не удалось проверить разрешение Cloud. Черновик сохранён.")); return; }
        _record->phase = QStringLiteral("active");
        if (!persist()) { revoke(); return; }
        request("GET", QStringLiteral("settings"), {}, false, [this](Response value) { receiveSettings(false, std::move(value)); });
        emit changed();
    });
    announce(QStringLiteral("Проверяем разрешение и получаем Cloud…"));
}
void NativeCloud::receiveSettings(bool saved, Response result) {
    const auto value = result.status == 200 ? CloudDocument::parse(result.payload, _editor.remote ? _editor.remote->available : QStringList()) : std::nullopt;
    if (!value) {
        if (saved && result.status == 409) { _editor.conflict = true; refresh(); return; }
        failure(result.status, QStringLiteral("Ответ Cloud не подтверждён. Черновик сохранён; можно повторить.")); return;
    }
    if (saved) {
        _record->draft.reset(); _record->revision = value->revision;
        if (!persist()) { announce(QStringLiteral("Ответ получен, но журнал не обновлён. Черновик сохранён; повторите сохранение.")); return; }
        _editor.dirty = false;
    }
    _verified = true; _code.clear(); _verification = QUrl(); _editor.receive(*value);
    if (value->enabled && value->preferences) _applied = *value->preferences;
    announce(_editor.conflict ? QStringLiteral("Есть другая версия Cloud. Черновик сохранён; выберите способ разрешения конфликта.")
        : value->enabled ? QStringLiteral("Cloud включён. Версия %1. Тема и избранное применены.").arg(value->revision)
        : QStringLiteral("Синхронизация выключена или приостановлена. Для сохранения нужно отдельное согласие."));
}
void NativeCloud::saveSettings() {
    if (busy() || !linked() || !_verified) return;
    const auto body = _editor.saveBody();
    if (!body) { announce(QStringLiteral("Нужны согласие и актуальная версия. Сначала разрешите конфликт.")); return; }
    _record->draft = _editor.draft; _record->revision = _editor.revision;
    if (!persist()) { announce(QStringLiteral("Не удалось сохранить черновик. Изменения не отправлены.")); return; }
    request("PUT", QStringLiteral("settings"), Json(*body), false, [this](Response result) { receiveSettings(true, std::move(result)); });
    announce(QStringLiteral("Сохраняем настройки Cloud…"));
}
void NativeCloud::acceptRemote() {
    if (busy() || !_record || !_editor.remote) return;
    _record->draft.reset(); _record->revision = _editor.remote->revision;
    if (!persist()) { announce(QStringLiteral("Не удалось закрыть сохранённый черновик. Повторите принятие версии Cloud.")); return; }
    _editor.acceptRemote(); announce(QStringLiteral("Принята версия Cloud. Черновик закрыт."));
}
void NativeCloud::revoke() {
    if (!_record) return;
    abortRequest(); _record->phase = QStringLiteral("revoking"); _verified = false; _applied = {}; _editor = {};
    _code.clear(); _verification = QUrl();
    if (!persist()) { announce(QStringLiteral("Не удалось сохранить отзыв Cloud. Повторите; новый запрос пока заблокирован.")); return; }
    request("DELETE", QStringLiteral("access"), {}, false, [this](Response result) {
        const auto value = QJsonDocument::fromJson(result.payload).object();
        if (result.status != 202 || !StrictJson(result.payload) || !Exact(value, {"state"}) || value["state"].toString() != u"revoked") {
            announce(QStringLiteral("Отзыв Cloud не подтверждён. Журнал сохранён; повторите отзыв.")); return;
        }
        if (!_remove()) { announce(QStringLiteral("Отзыв подтверждён, но журнал не удалён. Повторите отзыв.")); return; }
        _record.reset(); announce(QStringLiteral("Разрешение Cloud отозвано. Для нового подключения нужен новый запрос."));
    });
    announce(QStringLiteral("Отзываем только разрешение Cloud…"));
}
void NativeCloud::clearUnreadable() {
    if (!_unreadable || busy()) return;
    if (!_remove()) { announce(QStringLiteral("Не удалось удалить локальную запись Cloud.")); return; }
    _unreadable = false; announce(QStringLiteral("Локальная запись удалена. Проверьте отзыв Cloud в кабинете."));
}
void NativeCloud::failure(int status, const QString &text) {
    if (status == 401 && _record && !revoking()) {
        _record->phase = QStringLiteral("revoking"); _verified = false; _applied = {}; _editor = {};
        persist(); announce(QStringLiteral("Разрешение истекло или отозвано. Отмените старую запись перед новым запросом."));
    } else announce(text);
}
void NativeCloud::announce(const QString &text) { _message = text; emit changed(); }
void NativeCloud::abortRequest() {
    ++_generation;
    if (_reply) { auto reply = _reply.data(); _reply.clear(); disconnect(reply, nullptr, this, nullptr); reply->abort(); reply->deleteLater(); }
}
void NativeCloud::request(const QByteArray &method, const QString &route, const QByteArray &body,
        bool nativeAuthorization, std::function<void(Response)> done) {
    if (!_record || busy()) return;
    auto url = _origin; url.setPath(QStringLiteral("/v1/cloud/native/") + route);
    auto request = QNetworkRequest(url);
    request.setRawHeader("Accept", "application/json"); request.setRawHeader("Accept-Encoding", "identity");
    request.setRawHeader("Cache-Control", "no-store");
    request.setRawHeader("Authorization", "Bearer " + (nativeAuthorization ? _vpn : _record->token));
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute, QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    request.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    if (!body.isEmpty()) request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    _reply = _network.sendCustomRequest(request, method, body);
    const auto reply = _reply.data(); const auto generation = ++_generation;
    reply->setReadBufferSize(kMaxPayload + 1);
    connect(reply, &QNetworkReply::readyRead, reply, [reply] { if (reply->bytesAvailable() > kMaxPayload) reply->abort(); });
    connect(reply, &QNetworkReply::finished, this, [this, reply, url, generation, done = std::move(done)] {
        if (generation != _generation) { reply->deleteLater(); return; }
        auto result = Response(); const auto status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (reply->url() == url && reply->error() != QNetworkReply::OperationCanceledError && reply->bytesAvailable() <= kMaxPayload
            && (status >= 400 || (status >= 200 && status < 300 && reply->error() == QNetworkReply::NoError))) {
            result.status = status; result.payload = reply->readAll();
        }
        _reply.clear(); reply->deleteLater(); done(std::move(result));
    });
    QTimer::singleShot(8000, reply, [reply] { if (!reply->isFinished()) reply->abort(); });
}
}
