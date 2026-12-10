#pragma once

#include "native_pairing.h"
#include <QJsonObject>
#include <QStringList>

namespace AriVpnClient {

struct CloudPreferences {
    QString theme = QStringLiteral("system");
    QString accent = QStringLiteral("violet");
    QString textSize = QStringLiteral("normal");
    bool compact = false;
    bool reduceMotion = false;
    QStringList favorites;
    QJsonObject json() const;
    static std::optional<CloudPreferences> parse(const QJsonValue &value);
};

struct CloudDocument {
    qint64 revision = 0;
    bool enabled = false;
    std::optional<CloudPreferences> preferences;
    QStringList available;
    static std::optional<CloudDocument> parse(const QByteArray &payload, const QStringList &fallback = {});
};

struct CloudEditor {
    std::optional<CloudDocument> remote;
    CloudPreferences draft;
    qint64 revision = 0;
    bool dirty = false;
    bool conflict = false;
    bool consent = false;
    void receive(CloudDocument value);
    void acceptRemote();
    void rebaseDraft();
    std::optional<QJsonObject> saveBody() const;
};

class NativeCloud final : public QObject {
    Q_OBJECT
public:
    using Save = std::function<bool(const QByteArray &)>;
    using Remove = std::function<bool()>;
    NativeCloud(const QUrl &origin, Save save, Remove remove);
    ~NativeCloud() override;
    void restore(const QByteArray &payload);
    void bindVpnToken(const QByteArray &token);
    bool canStart() const;
    bool linked() const;
    bool pending() const;
    bool revoking() const;
    bool hasRecord() const { return _record.has_value(); }
    bool busy() const { return !_reply.isNull(); }
    bool unreadable() const { return _unreadable; }
    QString message() const { return _message; }
    QString code() const { return _code; }
    QUrl verificationUrl() const { return _verification; }
    QUrl origin() const { return _origin; }
    QString theme() const { return _applied.theme; }
    bool favorite(const QString &id) const { return _applied.favorites.contains(id); }
    CloudEditor &editor() { return _editor; }
    void start();
    void retryStart();
    void refresh();
    void saveSettings();
    void acceptRemote();
    void revoke();
    void clearUnreadable();
signals:
    void changed();
private:
    struct Record {
        QByteArray token;
        QString binding;
        QString phase;
        std::optional<CloudPreferences> draft;
        qint64 revision = 0;
    };
    struct Response { int status = 0; QByteArray payload; };
    bool persist();
    void reconcile();
    void receiveSettings(bool saved, Response result);
    void announce(const QString &text);
    void failure(int status, const QString &text);
    void abortRequest();
    void request(const QByteArray &method, const QString &route, const QByteArray &body,
        bool nativeAuthorization, std::function<void(Response)> done);
    const QUrl _origin;
    Save _save;
    Remove _remove;
    QNetworkAccessManager _network;
    QPointer<QNetworkReply> _reply;
    std::optional<Record> _record;
    QByteArray _vpn;
    QString _binding;
    bool _known = false;
    bool _verified = false;
    bool _checked = false;
    bool _unreadable = false;
    QString _message = QStringLiteral("Cloud выключен для этого клиента.");
    QString _code;
    QUrl _verification;
    CloudEditor _editor;
    CloudPreferences _applied;
    quint64 _generation = 0;
};

}
