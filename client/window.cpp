#include "window.h"
#include "native_pairing.h"
#include "native_cloud_dialog.h"
#include <QEvent>

#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QMenu>
#include <QSettings>
#include <QSystemTrayIcon>
#include <QFileInfo>
#include <QRegularExpression>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QNetworkProxy>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSet>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QStyle>
#include <QVBoxLayout>
#include <QtMath>

namespace AriVpnClient {
namespace {
class OrbitArt final : public QWidget {
public:
    OrbitArt() {
        setObjectName(QStringLiteral("orbitArt"));
        setFixedSize(174, 134);
    }

    void setVerified(bool verified) {
        if (_verified == verified) return;
        _verified = verified;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.scale(width() / 200.0, height() / 154.0);
        const auto accent = QColor(_verified ? "#54f1d7" : "#b196ff");
        QRadialGradient halo(100, 72, 78);
        halo.setColorAt(0, QColor(88, 59, 200, 190));
        halo.setColorAt(0.58, QColor(38, 89, 169, 80));
        halo.setColorAt(1, Qt::transparent);
        painter.setPen(Qt::NoPen);
        painter.setBrush(halo);
        painter.drawEllipse(QPointF(100, 72), 78, 78);
        for (auto y = -5; y <= 5; ++y) {
            const auto radius = qSqrt(1.0 - (y * y) / 42.0) * 65.0;
            for (auto x = -7; x <= 7; ++x) {
                painter.setBrush(QColor(121, 221, 255, (x + y) % 3 == 0 ? 138 : 65));
                painter.drawEllipse(QPointF(100 + (x / 8.0) * radius, 68 + y * 10), 0.9, 0.9);
            }
        }
        QPainterPath shield;
        shield.moveTo(100, 23);
        shield.quadTo(125, 38, 145, 39);
        shield.quadTo(147, 98, 100, 130);
        shield.quadTo(53, 98, 55, 39);
        shield.quadTo(75, 38, 100, 23);
        shield.closeSubpath();
        QLinearGradient glass(55, 23, 145, 130);
        glass.setColorAt(0, QColor("#5e3a9d"));
        glass.setColorAt(1, QColor("#12152e"));
        painter.setBrush(glass);
        painter.setPen(QPen(QColor(136, 87, 250, 96), 7));
        painter.drawPath(shield);
        painter.setPen(QPen(QColor("#cbb5ff"), 1.8));
        painter.drawPath(shield);
        painter.save();
        painter.translate(100, 92);
        painter.rotate(-15);
        painter.setPen(QPen(QColor(108, 207, 255, 72), 5));
        painter.drawArc(QRectF(-88, -24, 176, 48), 25 * 16, -220 * 16);
        painter.setPen(QPen(accent, 1.7));
        painter.drawArc(QRectF(-88, -24, 176, 48), 25 * 16, -220 * 16);
        painter.restore();
        QPainterPath mark;
        mark.moveTo(78, 93);
        mark.lineTo(98, 57);
        mark.quadTo(100, 53, 103, 58);
        mark.lineTo(125, 93);
        mark.quadTo(102, 80, 78, 93);
        mark.closeSubpath();
        mark.moveTo(92, 82);
        mark.lineTo(101, 69);
        mark.lineTo(110, 82);
        mark.quadTo(101, 78, 92, 82);
        mark.closeSubpath();
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor("#e6d9ff"));
        painter.drawPath(mark);
    }

private:
    bool _verified = false;
};

QLabel *Label(const QString &text, const char *name = "") {
    const auto result = new QLabel(text);
    result->setObjectName(QString::fromLatin1(name));
    result->setTextFormat(Qt::PlainText);
    result->setWordWrap(true);
    return result;
}
}

Window::Window(const QString &origin, [[maybe_unused]] bool preview) : _origin(origin) {
    setWindowTitle(QStringLiteral("AriVPN Orbit • AriGram"));
    resize(940, 780);
    setMinimumSize(720, 620);
    _network.setProxy(QNetworkProxy::NoProxy);
#ifdef Q_OS_WIN
    _corePath = QCoreApplication::applicationDirPath() + QStringLiteral("/core/xray.exe");
    if (!preview) {
        _vault = std::make_unique<SubscriptionVault>(
            QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation));
        const auto trustedOrigin = NativeOrigin(origin);
        _pairing = std::make_unique<NativePairing>(trustedOrigin,
            [this, trustedOrigin](const NativeCredential &credential) {
                return _vault->saveNative(trustedOrigin, credential);
            }, [this] { return _vault->removeNative(); });
        _cloud = std::make_unique<NativeCloud>(trustedOrigin,
            [this](const QByteArray &payload) { return _vault->saveCloud(payload); },
            [this] { return _vault->removeCloud(); });
    }
#else
    _corePath = QCoreApplication::applicationDirPath() + QStringLiteral("/core/xray");
#endif
    _baseStyle = QStringLiteral(R"(
        QWidget { background: #100d17; color: #eeedf8; font-size: 14px; }
        QLabel#brand { font-size: 32px; font-weight: 700; }
        QLabel#eyebrow { color: #b7a3ff; font-size: 12px; font-weight: 600; }
        QLabel#muted { color: #a4a1b9; font-size: 13px; }
        QLabel#status { font-size: 24px; font-weight: 600; }
        QLabel#metric { color: #bca7ff; font-size: 18px; font-weight: 600; }
        QFrame#card { background: qlineargradient(x1:0, y1:0, x2:1, y2:1,
            stop:0 #261942, stop:0.65 #1a182b, stop:1 #183046);
            border: 1px solid #72569d; border-radius: 24px; }
        QFrame#card QLabel { background: transparent; }
        QWidget#orbitArt { background: transparent; }
        QLabel#orbitVerified { background: transparent; color: #60f4d2; font-size: 24px; font-weight: 600; }
        QPushButton { background: #29243b; border: 1px solid #4a405e;
            border-radius: 10px; padding: 11px 15px; font-weight: 600; }
        QPushButton:hover { background: #38304e; }
        QPushButton:disabled { color: #6a6479; border-color: #302a3d; }
        QPushButton#primary { background: qlineargradient(x1:0, y1:0, x2:1, y2:0,
            stop:0 #4b43c4, stop:1 #7431ce); color: #ffffff;
            border: 1px solid #bd9aff; border-radius: 18px; padding: 12px 24px; }
        QPushButton#primary:hover { background: #7431ce; }
        QPushButton#primary:disabled { background: #40334f; color: #b7a3ff; }
        QLineEdit, QComboBox { background: #1b1929; border: 1px solid #41384e;
            border-radius: 9px; padding: 11px; selection-background-color: #7553b8; }
        QListWidget { background: #171523; border: 1px solid #332c43;
            border-radius: 12px; outline: none; }
        QListWidget::item { padding: 16px; border-bottom: 1px solid #292335; }
        QListWidget::item:selected { background: #382853; color: #f3edff; }
        QListWidget::item:hover { background: #29203d; }
        QScrollBar:vertical { width: 10px; background: #171523; }
        QScrollBar::handle:vertical { background: #534264; border-radius: 5px; min-height: 28px; }
    )");
    applyCloudAppearance();

    const auto root = new QVBoxLayout(this);
    root->setContentsMargins(30, 22, 30, 20);
    root->setSpacing(11);
    const auto header = new QHBoxLayout;
    const auto identity = new QVBoxLayout;
    identity->addWidget(Label(QStringLiteral("AriVPN Orbit"), "brand"));
    identity->addWidget(Label(QStringLiteral("Каталог · Подключение · Профиль"), "eyebrow"));
    header->addLayout(identity);
    header->addStretch();
    const auto account = new QPushButton(QStringLiteral("Мой AriGram ↗"));
    account->setEnabled(!NativeOrigin(_origin).isEmpty());
    header->addWidget(account);
    connect(account, &QPushButton::clicked, this, [this] {
        const auto origin = NativeOrigin(_origin);
        if (!origin.isEmpty()) QDesktopServices::openUrl(origin);
    });
#ifdef Q_OS_WIN
    const auto cloudButton = new QPushButton(QStringLiteral("Cloud"));
    cloudButton->setEnabled(_cloud && !_cloud->origin().isEmpty()); header->addWidget(cloudButton);
    connect(cloudButton, &QPushButton::clicked, this, [this] { ShowNativeCloudDialog(this, _cloud.get()); });
#endif
    root->addLayout(header);

    const auto card = new QFrame;
    card->setObjectName(QStringLiteral("card"));
    card->setMinimumHeight(154);
    const auto cardLayout = new QHBoxLayout(card);
    cardLayout->setContentsMargins(20, 10, 20, 10);
    const auto orbit = new OrbitArt;
    cardLayout->addWidget(orbit);
    const auto state = new QVBoxLayout;
    state->setSpacing(10);
    _status = Label(QStringLiteral("Готов к настройке"), "status");
    state->addWidget(_status);
    _detail = Label(QStringLiteral("Добавьте свою подписку и выберите сервер."), "muted");
    state->addWidget(_detail);
    _metric = Label(QStringLiteral("HTTPS — не измерено"), "metric");
    state->addWidget(_metric);
    cardLayout->addLayout(state, 1);
    _connect = new QPushButton(QStringLiteral("Подключить"));
    _connect->setObjectName(QStringLiteral("primary"));
    _connect->setMinimumHeight(42);
    state->addWidget(_connect, 0, Qt::AlignLeft);
    connect(&_engine, &Engine::changed, orbit, [this, orbit] {
        orbit->setVerified(_engine.state() == Engine::State::Ready);
    });
    root->addWidget(card);

    _notice = Label(QStringLiteral("Режим для приложений с SOCKS5. Общесистемный VPN и блокировка утечек пока не включены."), "muted");
    root->addWidget(_notice);
#ifdef ARIVPN_EXPERIMENTAL_SYSTEM_TUN
    _mode = new QComboBox;
    _mode->addItem(QStringLiteral("Прокси для приложений"), false);
    _mode->addItem(QStringLiteral("Системный VPN — испытательный режим"), true);
    _prefixes = new QLineEdit(QStringLiteral("0.0.0.0/0, ::/0"));
    _prefixes->setMaxLength(4096);
    _prefixes->setPlaceholderText(QStringLiteral("Сети через VPN: IPv4/IPv6 CIDR через запятую"));
    _prefixes->setToolTip(QStringLiteral("По умолчанию весь трафик. В режиме выбранных сетей остальной трафик идёт напрямую; системный DNS направляется через VPN. Собственный DoH приложения следует его маршрутам."));
    const auto modeRow = new QHBoxLayout;
    modeRow->addWidget(_mode); modeRow->addWidget(_prefixes, 1);
    root->addLayout(modeRow);
    _recoverTunnel = new QCheckBox(QStringLiteral("Восстанавливать системный туннель после сбоя · до 6 попыток"));
    _recoverTunnel->setChecked(false);
    _recoverTunnel->setToolTip(QStringLiteral("Только текущий узел и разрешённые сети. Паузы 5–160 с; защита WFP остаётся между попытками. Отключение, выход, истечение доступа и потеря связи с клиентом отменяют восстановление. HTTPS не подтверждает exit IP, DNS или скорость."));
    root->addWidget(_recoverTunnel);
    connect(_mode, &QComboBox::currentIndexChanged, this, [this] {
        _notice->setText(_mode->currentData().toBool()
            ? QStringLiteral("Экспериментальный режим: приёмка Windows, DNS и IPv6 ещё не завершена. После сбоя защита остаётся включённой до явного отключения.")
            : QStringLiteral("Режим SOCKS5 для приложений. Системные маршруты не изменяются."));
        renderState();
    });
#endif
    const auto source = new QHBoxLayout;
    _url = new QLineEdit;
    _url->setEchoMode(QLineEdit::Password);
    _url->setMaxLength(4096);
    _url->setPlaceholderText(QStringLiteral("Вставьте HTTPS-ссылку подписки"));
    _url->setInputMethodHints(Qt::ImhUrlCharactersOnly | Qt::ImhNoPredictiveText | Qt::ImhSensitiveData);
    _fetch = new QPushButton(QStringLiteral("Добавить"));
    _paste = new QPushButton(QStringLiteral("Из буфера"));
    _file = new QPushButton(QStringLiteral("Из файла"));
    source->addWidget(_url, 1);
    source->addWidget(_fetch);
    source->addWidget(_paste);
    source->addWidget(_file);
    root->addLayout(source);
    _subscriptionLabel = Label(QStringLiteral("Подписка не добавлена."), "muted");
    root->addWidget(_subscriptionLabel);
#ifdef Q_OS_WIN
    _remember = new QCheckBox(QStringLiteral("Сохранить подписку для моей учётной записи Windows"));
    root->addWidget(_remember);
    if (_vault && !_vault->available()) {
        _remember->setToolTip(QStringLiteral("Хранилище недоступно. Закройте другие окна AriVPN и откройте клиент заново."));
    }
    const auto pairingRow = new QHBoxLayout;
    _pairStatus = Label(QString(), "muted");
    _pairAction = new QPushButton(QStringLiteral("Войти через AriGram"));
    _pairBrowser = new QPushButton(QStringLiteral("Открыть подтверждение"));
    pairingRow->addWidget(_pairStatus, 1);
    pairingRow->addWidget(_pairAction);
    pairingRow->addWidget(_pairBrowser);
    root->addLayout(pairingRow);
#endif

    const auto filters = new QHBoxLayout;
    _search = new QLineEdit;
    _search->setPlaceholderText(QStringLiteral("Название или код страны"));
    _search->setMaxLength(80);
    _country = new QComboBox;
    _country->addItem(QStringLiteral("Все страны"), QString());
    _refresh = new QPushButton(QStringLiteral("Обновить"));
    _forget = new QPushButton(QStringLiteral("Удалить из клиента"));
    filters->addWidget(_search, 1);
    filters->addWidget(_country);
    filters->addWidget(_refresh);
    filters->addWidget(_forget);
    root->addLayout(filters);
    const auto usageFilters = new QHBoxLayout;
    _accessNetwork = new QComboBox;
    _accessNetwork->setAccessibleName(QStringLiteral("Сеть для проверки"));
    const QList<QPair<QString, QString>> networks = {
        {"Все сети", ""}, {"Wi-Fi", "wifi"}, {"t2", "t2_mobile"}, {"МТС", "mts_mobile"},
        {"Билайн", "beeline_mobile"}, {"МегаФон", "megafon_mobile"}, {"Yota", "yota_mobile"},
        {"Другая мобильная", "other_mobile"}};
    for (const auto &entry : networks) _accessNetwork->addItem(entry.first, entry.second);
    _usage = new QComboBox;
    _usage->setAccessibleName(QStringLiteral("Сценарий"));
    const QList<QPair<QString, QString>> scenarios = {
        {"Все сценарии", ""}, {"YouTube", "youtube"}, {"Мессенджеры", "messengers"},
        {"Быстрые", "fast"}, {"Игры", "gaming"}, {"ChatGPT", "chatgpt"},
        {"TikTok", "tiktok"}, {"Discord", "discord"}, {"Telegram", "telegram"}};
    for (const auto &entry : scenarios) _usage->addItem(entry.first, entry.second);
    usageFilters->addWidget(_accessNetwork, 1);
    usageFilters->addWidget(_usage, 1);
    root->addLayout(usageFilters);
    const auto serviceRow = new QHBoxLayout;
    const QList<QPair<QString, QString>> serviceBanners = {{"Игры", "gaming"}, {"YouTube", "youtube"},
        {"ChatGPT", "chatgpt"}, {"TikTok", "tiktok"}, {"Discord", "discord"}, {"Telegram", "telegram"}};
    for (const auto &entry : serviceBanners) {
        const auto banner = new QPushButton(entry.first);
        banner->setToolTip(QStringLiteral("Фильтр по свежим проверкам, не гарантия доступности"));
        banner->setStyleSheet(QStringLiteral("QPushButton { background:#322348; border-radius:12px; padding:10px 6px; }"));
        serviceRow->addWidget(banner, 1);
        connect(banner, &QPushButton::clicked, this, [this, key = entry.second] {
            if (_usage->isEnabled()) _usage->setCurrentIndex(_usage->findData(key));
        });
    }
    root->addLayout(serviceRow);
    _catalogCount = Label(QStringLiteral("Серверов: 0"), "muted");
    root->addWidget(_catalogCount);
    _servers = new QListWidget;
    _servers->setUniformItemSizes(true);
    _servers->setMinimumHeight(116);
    _emptyServers = Label(QStringLiteral("Добавьте подписку, чтобы выбрать сервер"), "muted");
    _emptyServers->setAlignment(Qt::AlignCenter);
    _emptyServers->setStyleSheet(QStringLiteral("background: transparent;"));
    _emptyServers->setAttribute(Qt::WA_TransparentForMouseEvents);
    const auto emptyLayout = new QVBoxLayout(_servers->viewport());
    emptyLayout->setContentsMargins(24, 16, 24, 16);
    emptyLayout->addWidget(_emptyServers, 1, Qt::AlignCenter);
    root->addWidget(_servers, 1);

    const auto footer = new QHBoxLayout;
    _core = new QPushButton(QStringLiteral("Компонент подключения…"));
    _copy = new QPushButton(QStringLiteral("Скопировать настройки SOCKS5"));
    footer->addWidget(_core);
    footer->addStretch();
    footer->addWidget(_copy);
    root->addLayout(footer);
    setupDesktop(preview);
    root->addWidget(Label(QStringLiteral("Проверка соединения: HTTPS к www.gstatic.com. Ключи и ссылка этому адресу не передаются."), "muted"));

    connect(_fetch, &QPushButton::clicked, this, [this] { loadUrl(_url->text()); _url->clear(); });
    connect(_url, &QLineEdit::returnPressed, this, [this] { if (_fetch->isEnabled()) _fetch->click(); });
    connect(_paste, &QPushButton::clicked, this, [this] { importData(QApplication::clipboard()->text().toUtf8()); });
    connect(_file, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getOpenFileName(this, QStringLiteral("Импорт подписки AriVPN"),
            QString(), QStringLiteral("Подписка (*.json *.txt);;Все файлы (*)"));
        if (path.isEmpty()) return;
        auto file = QFile(path);
        if (!file.open(QIODevice::ReadOnly) || file.size() > 1024 * 1024) {
            showError(QStringLiteral("Файл недоступен или больше 1 МБ."));
            return;
        }
        importData(file.read(1024 * 1024 + 1));
    });
    connect(_refresh, &QPushButton::clicked, this, [this] {
#ifdef Q_OS_WIN
        if (_nativeMode) {
            _pairing->refresh();
            return;
        }
#endif
        loadUrl(_sourceUrl.toString(QUrl::FullyEncoded));
    });
    connect(_forget, &QPushButton::clicked, this, [this] {
#ifdef Q_OS_WIN
        if (_vault && _vault->exists() && !_vault->remove()) {
            showError(QStringLiteral("Не удалось удалить подписку из хранилища Windows."));
            return;
        }
        _subscriptionPayload.clear();
        const auto blocker = QSignalBlocker(_remember);
        _remember->setChecked(false);
#endif
        ++_fetchGeneration;
        _subscription.reset(); _sourceUrl.clear(); _url->clear();
        renderSubscription();
        auto message = QStringLiteral("Подписка удалена из клиента.");
#ifdef Q_OS_WIN
        if (_vault && !_vault->available()) {
            message = QStringLiteral("Подписка удалена из этого сеанса.");
        }
#endif
        _notice->setText(message + QStringLiteral(" Отозвать доступ можно в кабинете AriGram."));
        rebuildServers(); renderState();
    });
    connect(_search, &QLineEdit::textChanged, this, [this] { rebuildServers(); });
    connect(_country, &QComboBox::currentIndexChanged, this, [this] { rebuildServers(); });
    connect(_accessNetwork, &QComboBox::currentIndexChanged, this, &Window::rebuildServers);
    connect(_usage, &QComboBox::currentIndexChanged, this, &Window::rebuildServers);
    connect(_servers, &QListWidget::currentRowChanged, this, [this] { renderState(); });
    connect(&_engine, &Engine::changed, this, &Window::renderState);
    connect(_core, &QPushButton::clicked, this, [this] {
        const auto path = QFileDialog::getOpenFileName(this, QStringLiteral("Официальный Xray 26.11.9 x64"));
        if (!path.isEmpty()) {
            _corePath = path;
            _notice->setText(QStringLiteral("Файл выбран. Перед запуском клиент проверит его SHA-256 по закреплённой версии."));
        }
    });
    connect(_copy, &QPushButton::clicked, this, &Window::copyProxy);
    connect(_connect, &QPushButton::clicked, this, [this] {
        if (_engine.requiresDisconnect() || (_engine.state() != Engine::State::Idle && _engine.state() != Engine::State::Failed)) {
            _engine.stop(); return;
        }
        const auto current = _servers->currentItem();
        const auto subscription = activeSubscription();
        if (!current || !subscription) return;
        const auto index = current->data(Qt::UserRole).toInt();
        auto systemTunnel = false;
        auto autoReconnect = false;
        auto prefixes = QStringList{QStringLiteral("0.0.0.0/0"), QStringLiteral("::/0")};
#ifdef ARIVPN_EXPERIMENTAL_SYSTEM_TUN
        systemTunnel = _mode->currentData().toBool();
        autoReconnect = systemTunnel && _recoverTunnel->isChecked();
        prefixes = _prefixes->text().split(QRegularExpression(QStringLiteral("[,;\\s]+")), Qt::SkipEmptyParts);
        if (systemTunnel && Service::NormalizePrefixes(prefixes).isEmpty()) {
            showError(QStringLiteral("Укажите до 64 корректных сетей CIDR, например 0.0.0.0/0, ::/0.")); return;
        }
#endif
        _engine.start(subscription->profiles[index], subscription->expiresAt, _corePath,
            QUrl(QStringLiteral("https://www.gstatic.com/generate_204")), QSslConfiguration::defaultConfiguration(), systemTunnel, prefixes, autoReconnect);
    });
#ifdef Q_OS_WIN
    if (_vault && _vault->exists()) {
        _remember->setChecked(true);
        auto saved = _vault->load(_origin, QDateTime::currentSecsSinceEpoch());
        if (saved) {
            applySubscription(std::move(saved->imported), saved->source);
            _notice->setText(QStringLiteral("Подписка восстановлена из хранилища Windows."));
        } else {
            showError(QStringLiteral("Сохранённая подписка недоступна или срок истёк. Добавьте действующую подписку или удалите сохранённую."));
        }
    }
    connect(_remember, &QCheckBox::toggled, this, [this](bool remember) {
        if (!_vault || !_vault->available()) return;
        const auto saved = remember
            ? (!_subscription || _vault->save(_subscriptionPayload, _sourceUrl))
            : _vault->remove();
        if (!saved) {
            const auto blocker = QSignalBlocker(_remember);
            _remember->setChecked(!remember);
            showError(remember ? QStringLiteral("Не удалось сохранить подписку в хранилище Windows.")
                : QStringLiteral("Не удалось удалить подписку из хранилища Windows."));
        } else if (remember) {
            _notice->setText(_subscription ? QStringLiteral("Подписка сохранена в хранилище Windows.")
                : QStringLiteral("Следующая добавленная подписка сохранится в хранилище Windows."));
        } else {
            _notice->setText(QStringLiteral("Сохранение на этом устройстве отключено."));
        }
        renderSubscription();
        renderState();
    });
    if (_pairing) {
        connect(_pairAction, &QPushButton::clicked, this, &Window::pairingAction);
        connect(_pairBrowser, &QPushButton::clicked, this, [this] {
            const auto verification = _pairing->verificationUrl();
            if (!verification.isEmpty() && !QDesktopServices::openUrl(verification)) {
                showError(QStringLiteral("Не удалось открыть кабинет в системном браузере."));
            }
        });
        connect(_pairing.get(), &NativePairing::changed, this, [this] {
            if (_cloud) _cloud->bindVpnToken(_pairing->cloudRequestToken());
            const auto useNative = _pairing->state() != NativePairing::State::SignedOut;
            if (useNative != _nativeMode) {
                _nativeMode = useNative;
                renderSubscription();
                rebuildCountries();
                rebuildServers();
            }
            renderState();
        });
        connect(_pairing.get(), &NativePairing::subscriptionChanged, this, [this] {
            _engine.stop();
            renderSubscription();
            rebuildCountries();
            rebuildServers();
            renderState();
        });
        if (_cloud) {
            connect(_cloud.get(), &NativeCloud::changed, this, [this] { applyCloudAppearance(); rebuildServers(); });
            if (_vault->hasCloud()) _cloud->restore(_vault->loadCloud().value_or(QByteArray("{}")));
        }
        if (_vault->hasNative()) {
            auto saved = _vault->loadNative(NativeOrigin(_origin));
            if (saved && _pairing->configured()) _pairing->restore(std::move(*saved));
            else _unreadablePairing = true;
        }
        if (_cloud) _cloud->bindVpnToken(_pairing->cloudRequestToken());
    }
#endif
    renderState();
    if (!preview) _engine.observeSystem();
}

void Window::applyCloudAppearance() {
    auto theme = QStringLiteral("dark");
#ifdef Q_OS_WIN
    if (_cloud) theme = _cloud->theme();
#endif
    const auto light = theme == u"light" || (theme == u"system" && qApp->palette().color(QPalette::Window).lightness() >= 128);
    const auto key = theme + (light ? QStringLiteral("/light") : QStringLiteral("/dark"));
    if (_cloudThemeKey == key || _baseStyle.isEmpty()) return;
    _cloudThemeKey = key;
    auto style = _baseStyle;
    if (light) {
        const auto colors = QList<QPair<QString, QString>>{
            {"#100d17", "#f4f2fa"}, {"#eeedf8", "#251d38"}, {"#b7a3ff", "#7150c8"},
            {"#a4a1b9", "#716a80"}, {"#bca7ff", "#7150c8"}, {"#1a182b", "#ffffff"},
            {"#261942", "#ede0ff"}, {"#183046", "#e7f2ff"}, {"#60f4d2", "#126856"},
            {"#343044", "#ddd5ea"}, {"#29243b", "#eee8f8"}, {"#4a405e", "#d6cae8"},
            {"#38304e", "#e0d4f4"}, {"#6a6479", "#9a93a6"}, {"#302a3d", "#ddd5ea"},
            {"#40334f", "#e0d7ed"}, {"#867698", "#b1a2c6"}, {"#1b1929", "#ffffff"},
            {"#41384e", "#d6cae8"}, {"#171523", "#ffffff"}, {"#332c43", "#ddd5ea"},
            {"#292335", "#eee8f8"}, {"#382853", "#e4d7fa"}, {"#f3edff", "#251d38"},
            {"#29203d", "#f1eafa"}, {"#534264", "#c5b7d9"}};
        for (const auto &color : colors) style.replace(color.first, color.second);
    } else if (theme == u"amoled") {
        style.replace("#100d17", "#000000").replace("#1a182b", "#101014")
            .replace("#171523", "#09090c").replace("#1b1929", "#101014");
    }
    setStyleSheet(style);
}

void Window::changeEvent(QEvent *event) {
    QWidget::changeEvent(event);
    if (event->type() == QEvent::ApplicationPaletteChange) applyCloudAppearance();
}

void Window::importData(const QByteArray &data) {
    if (data.size() > 1024 * 1024) { showError(QStringLiteral("Подписка больше 1 МБ.")); return; }
    const auto trimmed = data.trimmed();
    if (trimmed.startsWith("https://")) { loadUrl(QString::fromUtf8(trimmed)); return; }
    auto subscription = ParseSubscription(trimmed, QDateTime::currentSecsSinceEpoch());
    if (!subscription) {
        showError(QStringLiteral("Нужен AriVPN JSON или локальный список VLESS + REALITY + Vision (обычный текст или Base64). Текущая подписка сохранена."));
        return;
    }
    acceptSubscription({std::move(*subscription), trimmed}, {});
}

void Window::loadUrl(const QString &input) {
    if (_loading || (_engine.state() != Engine::State::Idle
        && _engine.state() != Engine::State::Failed)) return;
    auto origin = _origin;
    if (origin.isEmpty()) {
        const auto candidate = QUrl(input.trimmed(), QUrl::StrictMode);
        origin = QStringLiteral("https://") + candidate.host();
    }
    auto url = SubscriptionUrl(input, origin);
    const auto external = url.isEmpty();
    if (external) {
        url = ExternalSubscriptionUrl(input);
        if (url.isEmpty()) {
            showError(QStringLiteral("Нужна HTTPS-ссылка AriVPN или внешний HTTPS-список без перенаправлений."));
            return;
        }
        if (QMessageBox::question(this, QStringLiteral("Внешняя подписка"),
            QStringLiteral("Разово загрузить список с %1?\n\nСохраняются только проверенные VLESS-профили. Ссылка не сохраняется. Срок и принадлежность узлов AriVPN не подтверждены.")
                .arg(url.host()), QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
    } else if (_origin.isEmpty()) {
        if (QMessageBox::question(this, QStringLiteral("Источник подписки"),
            QStringLiteral("Загрузить подписку с %1?\n\nСекретная ссылка будет отправлена только этому серверу. Проверьте, что это ваш сервис AriVPN. Импорт не запускает подключение.")
                .arg(url.host()), QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
    }
    _loading = true;
    const auto generation = ++_fetchGeneration;
    renderState();
    _notice->setText(QStringLiteral("Загружается подписка с %1…").arg(url.host()));
    FetchSubscription(&_network, url, [this, url, external, generation](std::optional<ImportedSubscription> result, const QString &error) {
        if (generation != _fetchGeneration) return;
        _loading = false;
        if (result) acceptSubscription(std::move(*result), external ? QUrl() : url);
        else showError(error + QStringLiteral(" Текущая подписка сохранена."));
        renderState();
    }, external);
}

void Window::acceptSubscription(ImportedSubscription imported, const QUrl &source) {
#ifdef Q_OS_WIN
    if (_remember->isChecked() && (!_vault || !_vault->save(imported.payload, source))) {
        showError(QStringLiteral("Не удалось сохранить новую подписку в хранилище Windows."));
        return;
    }
#endif
    applySubscription(std::move(imported), source);
}

void Window::applySubscription(ImportedSubscription imported, const QUrl &source) {
    _subscription = std::move(imported.subscription);
    _sourceUrl = source;
#ifdef Q_OS_WIN
    _subscriptionPayload = std::move(imported.payload);
#endif
    renderSubscription();
    rebuildCountries();
    _notice->setText(QStringLiteral("Подписка добавлена. Выберите сервер и подключите прокси для нужных приложений."));
    rebuildServers(); renderState();
}

const Subscription *Window::activeSubscription() const {
#ifdef Q_OS_WIN
    if (_nativeMode) {
        const auto &native = _pairing->subscription();
        return native ? &*native : nullptr;
    }
#endif
    return _subscription ? &*_subscription : nullptr;
}

void Window::rebuildCountries() {
    _country->blockSignals(true);
    _country->clear();
    _country->addItem(QStringLiteral("Все страны"), QString());
    auto countries = QSet<QString>();
    if (const auto subscription = activeSubscription()) {
        for (const auto &profile : subscription->profiles) {
            if (!profile.country.isEmpty()) countries.insert(profile.country);
        }
    }
    auto sorted = countries.values(); sorted.sort();
    for (const auto &country : sorted) _country->addItem(country, country);
    _country->blockSignals(false);
}

void Window::renderSubscription() {
    const auto subscription = activeSubscription();
    if (!subscription) {
        _subscriptionLabel->setText(QStringLiteral("Подписка не добавлена."));
        return;
    }
    const auto expires = subscription->expiresAt
        ? QStringLiteral("доступ до %1").arg(QDateTime::fromSecsSinceEpoch(subscription->expiresAt).toLocalTime().toString(QStringLiteral("dd.MM.yyyy HH:mm")))
        : QStringLiteral("срок не указан в VLESS-ссылке");
    auto storage = QStringLiteral("только в памяти");
#ifdef Q_OS_WIN
    if (_nativeMode) storage = QStringLiteral("из кабинета AriGram");
    else if (_remember->isChecked()) storage = QStringLiteral("сохранена в Windows");
#endif
    _subscriptionLabel->setText(QStringLiteral("%1 · %2 узлов · %3 · %4")
        .arg(subscription->title).arg(subscription->profiles.size()).arg(expires, storage));
}

void Window::rebuildServers() {
    const auto selectedId = _servers->currentItem() ? _servers->currentItem()->data(Qt::UserRole + 1).toString() : QString();
    _servers->clear();
    _emptyServers->setVisible(true);
    _catalogCount->setText(QStringLiteral("Серверов: 0"));
    const auto subscription = activeSubscription();
    _emptyServers->setText(subscription
        ? QStringLiteral("Нет серверов по выбранному фильтру и свежим проверкам")
        : QStringLiteral("Добавьте подписку, чтобы выбрать сервер"));
    if (!subscription) return;
    const auto now = QDateTime::currentSecsSinceEpoch();
    const auto network = _accessNetwork->currentData().toString();
    const auto scenario = _usage->currentData().toString();
    for (auto i = 0; i < subscription->profiles.size(); ++i) {
        const auto &profile = subscription->profiles[i];
        if (!profile.matchesChecks(network, scenario, now)
            || (!profile.name.contains(_search->text(), Qt::CaseInsensitive)
                && !profile.country.contains(_search->text(), Qt::CaseInsensitive))
            || (!_country->currentData().toString().isEmpty()
                && _country->currentData().toString() != profile.country)) continue;
        const auto country = profile.country.isEmpty() ? QStringLiteral("Личный") : profile.country;
        auto text = QStringLiteral("%1  ·  %2\nVLESS / REALITY%3")
            .arg(country, profile.name, profile.tier.isEmpty() ? QString() : QStringLiteral("  ·  ") + profile.tier);
#ifdef Q_OS_WIN
        if (_nativeMode && _cloud && _cloud->favorite(profile.id)) text.prepend(QStringLiteral("★  "));
#endif
        const auto item = new QListWidgetItem(text, _servers);
        item->setData(Qt::UserRole, i);
        item->setData(Qt::UserRole + 1, profile.id);
    }
    if (_servers->count()) {
        auto row = 0;
        for (auto i = 0; i < _servers->count(); ++i) if (_servers->item(i)->data(Qt::UserRole + 1).toString() == selectedId) row = i;
        _servers->setCurrentRow(row);
    }
    _catalogCount->setText(QStringLiteral("Показано %1 из %2 профилей").arg(_servers->count()).arg(subscription->profiles.size()));
    _emptyServers->setVisible(_servers->count() == 0);
}

void Window::renderState() {
    const auto state = _engine.state();
    const auto active = state == Engine::State::Starting || state == Engine::State::Verifying
        || state == Engine::State::Ready || state == Engine::State::Stopping || _engine.requiresDisconnect();
    const auto available = !active && !_loading;
    auto canImport = available;
    auto canRefresh = available && !_sourceUrl.isEmpty();
    auto canForget = _subscription.has_value();
#ifdef Q_OS_WIN
    canImport = canImport && !_nativeMode;
    if (_nativeMode) canRefresh = available && _pairing->state() == NativePairing::State::SignedIn && !_pairing->busy();
    _remember->setEnabled(canImport && _vault && _vault->available());
    canForget = !_nativeMode && (canForget || (_vault && _vault->exists()));
    renderPairing();
#endif
    _paste->setEnabled(canImport); _file->setEnabled(canImport); _fetch->setEnabled(canImport);
    _url->setEnabled(canImport); _refresh->setEnabled(canRefresh);
    _forget->setEnabled(available && canForget);
    _core->setEnabled(available); _servers->setEnabled(available);
#ifdef ARIVPN_EXPERIMENTAL_SYSTEM_TUN
    _mode->setEnabled(available);
    _prefixes->setEnabled(available && _mode->currentData().toBool());
    _recoverTunnel->setEnabled(available && _mode->currentData().toBool());
    _core->setEnabled(available && !_mode->currentData().toBool());
    if (_engine.systemMode() && !_mode->currentData().toBool()) {
        const auto blocker = QSignalBlocker(_mode); _mode->setCurrentIndex(1);
    }
#endif
    _search->setEnabled(available); _country->setEnabled(available);
    _accessNetwork->setEnabled(available); _usage->setEnabled(available);
    _connect->setText(active ? QStringLiteral("Отключить") : QStringLiteral("Подключить"));
    const auto subscription = activeSubscription();
    const auto validAccess = subscription && (!subscription->expiresAt || subscription->expiresAt > QDateTime::currentSecsSinceEpoch());
    _connect->setEnabled(!_loading && state != Engine::State::Stopping
        && (active || (validAccess && _servers->currentItem())));
    _copy->setEnabled(state == Engine::State::Ready && !_engine.systemMode());
    _status->setText(state == Engine::State::Ready ? (_engine.systemMode() ? QStringLiteral("HTTPS через системный туннель работает") : QStringLiteral("Защищённый прокси работает"))
        : state == Engine::State::Starting || state == Engine::State::Verifying ? QStringLiteral("Подключение")
        : state == Engine::State::Stopping ? QStringLiteral("Отключение…")
        : state == Engine::State::Failed ? QStringLiteral("Нужно проверить подключение")
        : QStringLiteral("Отключено"));
    const auto statusStyle = state == Engine::State::Ready ? QStringLiteral("orbitVerified") : QStringLiteral("status");
    if (_status->objectName() != statusStyle) {
        _status->setObjectName(statusStyle);
        _status->style()->unpolish(_status);
        _status->style()->polish(_status);
    }
    if (_tray) {
        _tray->setToolTip(QStringLiteral("AriVPN · ") + _status->text());
        _trayConnection->setText(_connect->text());
        _trayConnection->setEnabled(_connect->isEnabled());
    }
    _detail->setText(_engine.message().isEmpty() ? QStringLiteral("Добавьте подписку и выберите сервер.") : _engine.message());
    _metric->setText(_engine.latency() >= 0
        ? (_engine.systemMode() ? QStringLiteral("HTTPS через TUN: %1 мс").arg(_engine.latency())
            : QStringLiteral("HTTPS: %1 мс · 127.0.0.1:%2").arg(_engine.latency()).arg(_engine.port()))
        : QStringLiteral("HTTPS — не измерено"));
}

#ifdef Q_OS_WIN
void Window::renderPairing() {
    using State = NativePairing::State;
    if (!_pairing) {
        _pairAction->setEnabled(false);
        _pairBrowser->hide();
        return;
    }
    const auto state = _pairing->state();
    const auto idle = _engine.state() == Engine::State::Idle || _engine.state() == Engine::State::Failed;
    auto description = _pairing->message();
    auto action = QStringLiteral("Войти через AriGram");
    auto enabled = false;
    if (state == State::SignedOut) {
        enabled = idle && !_loading && _vault && _vault->available() && (_unreadablePairing || _pairing->canStart());
        if (_unreadablePairing) {
            description = QStringLiteral("Сохранённый вход недоступен. Отзыв профиля доступен в кабинете.");
            action = QStringLiteral("Удалить вход с ПК");
        } else if (description.isEmpty()) {
            if (!_vault->available()) {
                description = QStringLiteral("Хранилище входа недоступно. Проверьте, открыто ли другое окно AriVPN.");
            } else {
                description = _pairing->configured() ? QStringLiteral("Вход активирует профиль AriGram. Токен сохраняется для вашей учётной записи Windows.")
                    : QStringLiteral("Вход станет доступен после подключения кабинета AriGram.");
            }
        }
    } else if (state == State::Starting || state == State::Waiting) {
        action = QStringLiteral("Отменить вход");
        enabled = _pairing->canCancel();
        if (!_pairing->code().isEmpty()) description.prepend(_pairing->code() + QStringLiteral(" · "));
    } else if (state == State::Canceling) {
        action = QStringLiteral("Повторить отмену");
        enabled = _pairing->canCancel();
    } else if (state == State::SignedIn || state == State::Revoking) {
        action = state == State::SignedIn ? QStringLiteral("Выйти и отозвать профиль") : QStringLiteral("Повторить отзыв");
        enabled = !_pairing->busy();
    }
    _pairStatus->setText(description);
    _pairAction->setText(action);
    _pairAction->setEnabled(enabled);
    _pairBrowser->setVisible(!_pairing->verificationUrl().isEmpty());
}

void Window::pairingAction() {
    using State = NativePairing::State;
    const auto state = _pairing->state();
    if (state == State::Starting || state == State::Waiting || state == State::Canceling) {
        _pairing->cancel();
    } else if (state == State::SignedIn || state == State::Revoking) {
        _engine.stop();
        _pairing->signOut();
    } else if (_unreadablePairing) {
        if (_vault->removeNative()) {
            _unreadablePairing = false;
            showError(QStringLiteral("Запись удалена с ПК. Отозвать профиль можно в кабинете AriGram."));
            renderState();
        } else {
            showError(QStringLiteral("Не удалось удалить запись из хранилища Windows."));
        }
    } else if (_pairing->canStart()) {
        bool accepted = false;
        const auto name = QInputDialog::getText(this, QStringLiteral("Вход через AriGram"),
            QStringLiteral("Имя профиля в кабинете (до 64 символов)"), QLineEdit::Normal,
            QStringLiteral("AriVPN Windows"), &accepted).trimmed();
        if (!accepted) return;
        if (name.isEmpty() || name.size() > 64) {
            showError(QStringLiteral("Укажите имя профиля из 1–64 символов."));
            return;
        }
        _pairing->start(name);
    }
}
#endif

void Window::setupDesktop(bool preview) {
    if (preview || !QSystemTrayIcon::isSystemTrayAvailable()) return;
    auto preferences = QSettings();
    _background = new QCheckBox(QStringLiteral("Продолжать работу в трее при закрытии окна"));
    _background->setChecked(preferences.value(QStringLiteral("desktop/background"), false).toBool());
    const auto row = new QHBoxLayout;
    row->addWidget(_background);
#ifdef Q_OS_WIN
    _autoStart = new QCheckBox(QStringLiteral("Запускать при входе в Windows"));
    auto startup = QSettings(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"), QSettings::NativeFormat);
    const auto command = QStringLiteral("\"%1\" --background").arg(QDir::toNativeSeparators(QCoreApplication::applicationFilePath()));
    _autoStart->setChecked(startup.value(QStringLiteral("AriVPN")).toString() == command);
    _autoStart->setToolTip(QStringLiteral("Открывает клиент в трее. Подключение включается вручную."));
    row->addWidget(_autoStart);
    connect(_autoStart, &QCheckBox::toggled, this, [this, command](bool enabled) {
        auto startup = QSettings(QStringLiteral("HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Run"), QSettings::NativeFormat);
        if (enabled) startup.setValue(QStringLiteral("AriVPN"), command);
        else startup.remove(QStringLiteral("AriVPN"));
        startup.sync();
        if (startup.status() != QSettings::NoError) {
            const auto blocker = QSignalBlocker(_autoStart);
            _autoStart->setChecked(!enabled);
            showError(QStringLiteral("Не удалось изменить автозапуск Windows."));
        }
    });
#endif
    static_cast<QVBoxLayout *>(layout())->addLayout(row);
    connect(_background, &QCheckBox::toggled, this, [](bool enabled) {
        auto preferences = QSettings();
        preferences.setValue(QStringLiteral("desktop/background"), enabled);
    });
    _tray = new QSystemTrayIcon(QApplication::windowIcon(), this);
    const auto menu = new QMenu(this);
    const auto show = menu->addAction(QStringLiteral("Открыть AriVPN"));
    _trayConnection = menu->addAction(QStringLiteral("Подключить"));
    menu->addSeparator();
    const auto quit = menu->addAction(QStringLiteral("Отключить и выйти"));
    connect(show, &QAction::triggered, this, [this] { showNormal(); raise(); activateWindow(); });
    connect(_trayConnection, &QAction::triggered, _connect, &QPushButton::click);
    connect(quit, &QAction::triggered, this, &Window::quitClient);
    connect(_tray, &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason reason) {
        if (reason == QSystemTrayIcon::Trigger || reason == QSystemTrayIcon::DoubleClick) {
            showNormal(); raise(); activateWindow();
        }
    });
    _tray->setContextMenu(menu);
    _tray->show();
}

void Window::showInitial(bool background) {
    if (background && _tray && _tray->isVisible()) hide();
    else show();
}

void Window::closeEvent(QCloseEvent *event) {
    if (!_quitting && _tray && _tray->isVisible() && QSystemTrayIcon::isSystemTrayAvailable()
        && _background && _background->isChecked()) {
        hide();
        event->ignore();
        return;
    }
    _engine.stop();
    event->accept();
}

void Window::quitClient() {
    _quitting = true;
    _engine.stop();
    if (_tray) _tray->hide();
    close();
    QApplication::quit();
}

void Window::showError(const QString &message) {
    _notice->setText(message);
}

void Window::copyProxy() {
    if (_engine.state() != Engine::State::Ready) return;
    QApplication::clipboard()->setText(QStringLiteral("SOCKS5\n127.0.0.1:%1\nUsername: %2\nPassword: %3")
        .arg(_engine.port()).arg(_engine.proxyUser(), _engine.proxyPassword()));
    _notice->setText(QStringLiteral("Настройки скопированы. Укажите SOCKS5 и удалённый DNS в нужном приложении. После отключения эти данные недействительны."));
}

}
