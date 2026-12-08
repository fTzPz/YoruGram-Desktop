#pragma once

#include "engine.h"
#include <QWidget>

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QComboBox;

namespace AriVpnClient {

class Window final : public QWidget {
public:
    explicit Window(const QString &origin);
private:
    void importData(const QByteArray &data);
    void loadUrl(const QString &input);
    void applySubscription(Subscription subscription, const QUrl &source);
    void rebuildServers();
    void renderState();
    void showError(const QString &message);
    void copyProxy();
    QString _origin;
    QString _corePath;
    QUrl _sourceUrl;
    std::optional<Subscription> _subscription;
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
