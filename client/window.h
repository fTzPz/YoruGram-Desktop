#pragma once

#include "engine.h"
#include <QWidget>
#ifdef Q_OS_WIN
#include "subscription_vault.h"
#include <memory>
#endif

class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QComboBox;

namespace AriVpnClient {

class Window final : public QWidget {
public:
    explicit Window(const QString &origin, bool preview = false);
private:
    void importData(const QByteArray &data);
    void loadUrl(const QString &input);
    void acceptSubscription(ImportedSubscription imported, const QUrl &source);
    void applySubscription(ImportedSubscription imported, const QUrl &source);
    const Subscription *activeSubscription() const;
    void renderSubscription();
    void rebuildCountries();
    void rebuildServers();
    void renderState();
    void showError(const QString &message);
    void copyProxy();
#ifdef Q_OS_WIN
    void renderPairing();
    void pairingAction();
#endif
    QString _origin;
    QString _corePath;
    QUrl _sourceUrl;
    std::optional<Subscription> _subscription;
#ifdef Q_OS_WIN
    std::unique_ptr<SubscriptionVault> _vault;
    std::unique_ptr<NativePairing> _pairing;
    QByteArray _subscriptionPayload;
    QCheckBox *_remember = nullptr;
    QLabel *_pairStatus = nullptr;
    QPushButton *_pairAction = nullptr;
    QPushButton *_pairBrowser = nullptr;
    bool _nativeMode = false;
    bool _unreadablePairing = false;
#endif
    QNetworkAccessManager _network;
    Engine _engine;
    QLabel *_status = nullptr;
    QLabel *_detail = nullptr;
    QLabel *_subscriptionLabel = nullptr;
    QLabel *_notice = nullptr;
    QLabel *_metric = nullptr;
    QLabel *_emptyServers = nullptr;
    QListWidget *_servers = nullptr;
    QLineEdit *_search = nullptr;
    QLineEdit *_url = nullptr;
    QComboBox *_country = nullptr;
    QPushButton *_connect = nullptr;
    QPushButton *_paste = nullptr;
    QPushButton *_file = nullptr;
    QPushButton *_fetch = nullptr;
    QPushButton *_refresh = nullptr;
    QPushButton *_forget = nullptr;
    QPushButton *_copy = nullptr;
    QPushButton *_core = nullptr;
    bool _loading = false;
    quint64 _fetchGeneration = 0;
};

}
