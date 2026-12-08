#pragma once

#include "native_pairing.h"
#include <QLockFile>

namespace AriVpnClient {

struct SavedSubscription {
    ImportedSubscription imported;
    QUrl source;
};

class SubscriptionVault final {
public:
    explicit SubscriptionVault(const QString &directory);

    bool available() const;
    bool exists() const;
    std::optional<SavedSubscription> load(const QString &origin, qint64 now) const;
    bool save(const QByteArray &payload, const QUrl &source) const;
    bool remove() const;
    bool hasNative() const;
    std::optional<NativeCredential> loadNative(const QUrl &origin) const;
    bool saveNative(const QUrl &origin, const NativeCredential &credential) const;
    bool removeNative() const;
    bool hasCloud() const;
    std::optional<QByteArray> loadCloud() const;
    bool saveCloud(const QByteArray &payload) const;
    bool removeCloud() const;

private:
    QString _path;
    QString _nativePath;
    QString _cloudPath;
    QLockFile _lock;
};

}
