#include "subscription_vault.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <iterator>
#include <windows.h>
#include <dpapi.h>

namespace AriVpnClient {
namespace {

constexpr auto kMaxPayload = 1024 * 1024;
constexpr auto kMaxUrl = 4096;
constexpr auto kMaxVault = kMaxPayload + kMaxUrl + 64 * 1024;
constexpr char kVersion[] = "AriVPN subscription 1\n";
constexpr auto kVersionSize = std::size(kVersion) - 1;
constexpr char kNativeVersion[] = "AriVPN pairing 1\n";
constexpr auto kNativeVersionSize = std::size(kNativeVersion) - 1;
constexpr auto kMaxNativeVault = 8192;

DATA_BLOB Blob(QByteArray &bytes) {
    return {static_cast<DWORD>(bytes.size()), reinterpret_cast<BYTE *>(bytes.data())};
}

struct DpapiOutput {
    ~DpapiOutput() {
        if (value.pbData) {
            SecureZeroMemory(value.pbData, value.cbData);
            LocalFree(value.pbData);
        }
    }

    DATA_BLOB value{};
};

bool ReadEncrypted(const QString &path, int maximum, DpapiOutput &decrypted) {
    auto file = QFile(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() > maximum) return false;
    auto encrypted = file.read(maximum + 1);
    if (encrypted.isEmpty() || encrypted.size() > maximum || !file.atEnd()) return false;
    auto input = Blob(encrypted);
    return CryptUnprotectData(&input, nullptr, nullptr, nullptr, nullptr,
        CRYPTPROTECT_UI_FORBIDDEN, &decrypted.value) && decrypted.value.cbData <= DWORD(maximum);
}

bool WriteEncrypted(const QString &path, QByteArray plain, int maximum) {
    auto input = Blob(plain);
    auto encrypted = DpapiOutput{};
    const auto protectedData = CryptProtectData(&input, nullptr, nullptr, nullptr, nullptr,
        CRYPTPROTECT_UI_FORBIDDEN, &encrypted.value);
    SecureZeroMemory(input.pbData, input.cbData);
    if (!protectedData || encrypted.value.cbData > DWORD(maximum)) return false;
    auto file = QSaveFile(path);
    return file.open(QIODevice::WriteOnly)
        && file.write(reinterpret_cast<const char *>(encrypted.value.pbData), encrypted.value.cbData)
            == encrypted.value.cbData
        && file.commit();
}

}

SubscriptionVault::SubscriptionVault(const QString &directory)
: _path(directory.isEmpty() ? QString() : QDir(directory).filePath(QStringLiteral("subscription.dpapi")))
, _nativePath(directory.isEmpty() ? QString() : QDir(directory).filePath(QStringLiteral("pairing.dpapi")))
, _cloudPath(directory.isEmpty() ? QString() : QDir(directory).filePath(QStringLiteral("cloud.dpapi")))
, _lock(_path + QStringLiteral(".lock")) {
    _lock.setStaleLockTime(0);
    if (!_path.isEmpty() && QDir().mkpath(directory)) {
        _lock.tryLock(0);
    }
}

bool SubscriptionVault::available() const {
    return _lock.isLocked();
}

bool SubscriptionVault::exists() const {
    return available() && QFileInfo::exists(_path);
}

std::optional<SavedSubscription> SubscriptionVault::load(const QString &origin, qint64 now) const {
    if (!exists()) return {};
    auto decrypted = DpapiOutput{};
    if (!ReadEncrypted(_path, kMaxVault, decrypted)) return {};
    const auto plain = QByteArrayView(reinterpret_cast<const char *>(decrypted.value.pbData), decrypted.value.cbData);
    if (!plain.startsWith(QByteArrayView(kVersion, kVersionSize))) return {};
    const auto separator = plain.indexOf('\n', kVersionSize);
    if (separator < qsizetype(kVersionSize) || separator > qsizetype(kVersionSize) + kMaxUrl) return {};
    const auto sourceBytes = plain.sliced(kVersionSize, separator - kVersionSize);
    auto source = QUrl();
    if (!sourceBytes.isEmpty()) {
        const auto text = QString::fromUtf8(sourceBytes);
        const auto approvedOrigin = origin.isEmpty()
            ? QStringLiteral("https://") + QUrl(text, QUrl::StrictMode).host()
            : origin;
        source = SubscriptionUrl(text, approvedOrigin);
        if (source.isEmpty()) return {};
    }
    auto payload = plain.sliced(separator + 1).toByteArray();
    auto parsed = ParseSubscription(payload, now);
    if (!parsed || (!source.isEmpty() && parsed->expiresAt == 0)) return {};
    return SavedSubscription{{std::move(*parsed), std::move(payload)}, source};
}

bool SubscriptionVault::save(const QByteArray &payload, const QUrl &source) const {
    const auto url = source.toEncoded();
    if (!available() || payload.isEmpty() || payload.size() > kMaxPayload
        || url.size() > kMaxUrl || url.contains('\n')) return false;
    auto plain = QByteArray();
    plain.reserve(kVersionSize + url.size() + 1 + payload.size());
    plain.append(kVersion, kVersionSize);
    plain.append(url);
    plain.append('\n');
    plain.append(payload);
    return WriteEncrypted(_path, std::move(plain), kMaxVault);
}

bool SubscriptionVault::remove() const {
    return available() && (!exists() || QFile::remove(_path));
}

bool SubscriptionVault::hasNative() const {
    return available() && QFileInfo::exists(_nativePath);
}

bool SubscriptionVault::hasCloud() const { return available() && QFileInfo::exists(_cloudPath); }
std::optional<QByteArray> SubscriptionVault::loadCloud() const {
    if (!hasCloud()) return {};
    auto decrypted = DpapiOutput{};
    if (!ReadEncrypted(_cloudPath, 65536, decrypted)) return {};
    const auto plain = QByteArrayView(reinterpret_cast<const char *>(decrypted.value.pbData), decrypted.value.cbData);
    const auto prefix = QByteArray("AriVPN Cloud 1\n");
    if (!plain.startsWith(prefix)) return {};
    return plain.sliced(prefix.size()).toByteArray();
}
bool SubscriptionVault::saveCloud(const QByteArray &payload) const {
    return available() && !payload.isEmpty() && payload.size() <= 32768 && StrictJson(payload)
        && WriteEncrypted(_cloudPath, QByteArray("AriVPN Cloud 1\n") + payload, 65536);
}
bool SubscriptionVault::removeCloud() const {
    return available() && (!hasCloud() || QFile::remove(_cloudPath));
}

std::optional<NativeCredential> SubscriptionVault::loadNative(const QUrl &origin) const {
    if (!hasNative() || origin.isEmpty()) return {};
    auto decrypted = DpapiOutput{};
    if (!ReadEncrypted(_nativePath, kMaxNativeVault, decrypted)) return {};
    const auto plain = QByteArrayView(reinterpret_cast<const char *>(decrypted.value.pbData), decrypted.value.cbData);
    const auto prefix = QByteArray(kNativeVersion, kNativeVersionSize) + origin.toEncoded() + '\n';
    if (!plain.startsWith(prefix) || plain.size() < prefix.size() + 44) return {};
    const auto mode = plain.at(prefix.size());
    if (mode != '0' && mode != '1' && mode != '2') return {};
    if (plain.size() != prefix.size() + (mode == '2' ? 87 : 44)) return {};
    auto token = plain.sliced(prefix.size() + 1, 43).toByteArray();
    auto proof = mode == '2' ? plain.sliced(prefix.size() + 44, 43).toByteArray() : QByteArray();
    if (!ValidNativeToken(token) || (mode == '2' && !ValidNativeToken(proof))) return {};
    return NativeCredential{std::move(token), mode == '1', std::move(proof)};
}

bool SubscriptionVault::saveNative(const QUrl &origin, const NativeCredential &credential) const {
    if (!available() || origin.isEmpty() || NativeOrigin(origin.toString()) != origin
        || !ValidNativeToken(credential.token)
        || (!credential.cancellationProof.isEmpty()
            && (!ValidNativeToken(credential.cancellationProof) || credential.revoking))) return false;
    auto plain = QByteArray(kNativeVersion, kNativeVersionSize) + origin.toEncoded() + '\n';
    plain.append(!credential.cancellationProof.isEmpty() ? '2' : credential.revoking ? '1' : '0');
    plain.append(credential.token);
    plain.append(credential.cancellationProof);
    return WriteEncrypted(_nativePath, std::move(plain), kMaxNativeVault);
}

bool SubscriptionVault::removeNative() const {
    return available() && (!hasNative() || QFile::remove(_nativePath));
}

}
