#pragma once

#include "engine.h"
#include <QWidget>
#ifdef Q_OS_WIN
#include "subscription_vault.h"
#include "native_cloud.h"
#include <memory>
#endif

class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QComboBox;
class QCloseEvent;
class QSystemTrayIcon;
class QAction;

namespace AriVpnClient {

class Window final : public QWidget {
public:
    explicit Window(const QString &origin, bool preview = false);
    void showInitial(bool background);
protected:
    void closeEvent(QCloseEvent *event) override;
    void changeEvent(QEvent *event) override;
private:
    void setupDesktop(bool preview);
    void quitClient();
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
    void applyCloudAppearance();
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
    std::unique_ptr<NativeCloud> _cloud;
    QByteArray _subscriptionPayload;
    QCheckBox *_remember = nullptr;
    QLabel *_pairStatus = nullptr;
    QPushButton *_pairAction = nullptr;
    QPushButton *_pairBrowser = nullptr;
    bool _nativeMode = false;
    bool _unreadablePairing = false;
#endif
    QString _baseStyle, _cloudThemeKey;
    QNetworkAccessManager _network;
    Engine _engine;
    QLabel *_status = nullptr;
    QLabel *_detail = nullptr;
    QLabel *_subscriptionLabel = nullptr;
    QLabel *_notice = nullptr;
    QLabel *_metric = nullptr;
    QLabel *_emptyServers = nullptr;
    QLabel *_catalogCount = nullptr;
    QListWidget *_servers = nullptr;
    QLineEdit *_search = nullptr;
    QLineEdit *_url = nullptr;
    QComboBox *_country = nullptr;
    QComboBox *_accessNetwork = nullptr;
    QComboBox *_usage = nullptr;
#ifdef ARIVPN_EXPERIMENTAL_SYSTEM_TUN
    QComboBox *_mode = nullptr;
    QLineEdit *_prefixes = nullptr;
    QCheckBox *_recoverTunnel = nullptr;
#endif
    QPushButton *_connect = nullptr;
    QPushButton *_paste = nullptr;
    QPushButton *_file = nullptr;
    QPushButton *_fetch = nullptr;
    QPushButton *_refresh = nullptr;
    QPushButton *_forget = nullptr;
    QPushButton *_copy = nullptr;
    QPushButton *_core = nullptr;
    QSystemTrayIcon *_tray = nullptr;
    QAction *_trayConnection = nullptr;
    QCheckBox *_background = nullptr;
    QCheckBox *_autoStart = nullptr;
    bool _quitting = false;
    bool _loading = false;
    quint64 _fetchGeneration = 0;
};

}
