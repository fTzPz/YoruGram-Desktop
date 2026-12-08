#include "window.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QNetworkProxy>
#include <QPushButton>
#include <QSet>
#include <QVBoxLayout>

namespace AriVpnClient {
namespace {
QLabel *Label(const QString &text, const char *name = "") {
    const auto result = new QLabel(text);
    result->setObjectName(QString::fromLatin1(name));
    result->setTextFormat(Qt::PlainText);
    result->setWordWrap(true);
    return result;
}
}

Window::Window(const QString &origin) : _origin(origin) {
    setWindowTitle(QStringLiteral("AriVPN • AriGram"));
    resize(940, 720);
    setMinimumSize(720, 620);
    _network.setProxy(QNetworkProxy::NoProxy);
#ifdef Q_OS_WIN
    _corePath = QCoreApplication::applicationDirPath() + QStringLiteral("/core/xray.exe");
#else
    _corePath = QCoreApplication::applicationDirPath() + QStringLiteral("/core/xray");
#endif
    setStyleSheet(QStringLiteral(R"(
        QWidget { background: #10101b; color: #eeedf8; font-size: 14px; }
        QLabel#brand { font-size: 32px; font-weight: 700; }
        QLabel#eyebrow { color: #b7a3ff; font-size: 12px; font-weight: 600; }
        QLabel#muted { color: #a4a1b9; font-size: 13px; }
        QLabel#status { font-size: 24px; font-weight: 600; }
        QLabel#metric { color: #bca7ff; font-size: 18px; font-weight: 600; }
        QFrame#card { background: #1a182b; border: 1px solid #343044; border-radius: 20px; }
        QFrame#card QLabel { background: transparent; }
        QPushButton { background: #29243b; border: 1px solid #4a405e;
            border-radius: 10px; padding: 11px 15px; font-weight: 600; }
        QPushButton:hover { background: #38304e; }
        QPushButton:disabled { color: #6a6479; border-color: #302a3d; }
        QPushButton#primary { background: #9c79f7; color: #181022; border: none; padding: 17px 24px; }
        QPushButton#primary:hover { background: #b294ff; }
        QPushButton#primary:disabled { background: #40334f; color: #867698; }
        QLineEdit, QComboBox { background: #1b1929; border: 1px solid #41384e;
            border-radius: 9px; padding: 11px; selection-background-color: #7553b8; }
        QListWidget { background: #171523; border: 1px solid #332c43;
            border-radius: 12px; outline: none; }
        QListWidget::item { padding: 16px; border-bottom: 1px solid #292335; }
        QListWidget::item:selected { background: #382853; color: #f3edff; }
        QListWidget::item:hover { background: #29203d; }
        QScrollBar:vertical { width: 10px; background: #171523; }
        QScrollBar::handle:vertical { background: #534264; border-radius: 5px; min-height: 28px; }
    )"));

    const auto root = new QVBoxLayout(this);
    root->setContentsMargins(30, 26, 30, 24);
    root->setSpacing(18);
    const auto header = new QHBoxLayout;
    const auto identity = new QVBoxLayout;
    identity->addWidget(Label(QStringLiteral("ARIGRAM / CONNECTION"), "eyebrow"));
    identity->addWidget(Label(QStringLiteral("AriVPN"), "brand"));
    header->addLayout(identity);
    header->addStretch();
    const auto account = new QPushButton(QStringLiteral("Мой AriGram ↗"));
    account->setEnabled(!_origin.isEmpty());
    header->addWidget(account);
    connect(account, &QPushButton::clicked, this, [this] {
        const auto origin = QUrl(_origin, QUrl::StrictMode);
        if (origin.isValid() && origin.scheme() == u"https"
            && origin.userInfo().isEmpty() && origin.path().isEmpty()) {
            QDesktopServices::openUrl(origin);
        }
    });
    root->addLayout(header);

    const auto card = new QFrame;
    card->setObjectName(QStringLiteral("card"));
    const auto cardLayout = new QHBoxLayout(card);
    cardLayout->setContentsMargins(24, 24, 24, 24);
    const auto state = new QVBoxLayout;
    state->setSpacing(10);
    state->addWidget(Label(QStringLiteral("ЛОКАЛЬНЫЙ ПРОКСИ · VLESS / REALITY"), "eyebrow"));
    _status = Label(QStringLiteral("Готов к настройке"), "status");
    state->addWidget(_status);
    _detail = Label(QStringLiteral("Добавьте свою подписку и выберите сервер."), "muted");
    state->addWidget(_detail);
    _metric = Label(QStringLiteral("HTTPS — не измерено"), "metric");
    state->addWidget(_metric);
    cardLayout->addLayout(state, 1);
    _connect = new QPushButton(QStringLiteral("Подключить"));
    _connect->setObjectName(QStringLiteral("primary"));
    cardLayout->addWidget(_connect);
    root->addWidget(card);

    _notice = Label(QStringLiteral("Режим для приложений с SOCKS5. Общесистемный VPN и блокировка утечек пока не включены."), "muted");
    root->addWidget(_notice);
    const auto source = new QHBoxLayout;
    _url = new QLineEdit;
    _url->setEchoMode(QLineEdit::Password);
    _url->setMaxLength(4096);
    _url->setPlaceholderText(QStringLiteral("Секретная HTTPS-ссылка AriVPN"));
    _url->setInputMethodHints(Qt::ImhUrlCharactersOnly | Qt::ImhNoPredictiveText | Qt::ImhSensitiveData);
    _fetch = new QPushButton(QStringLiteral("Добавить"));
    _paste = new QPushButton(QStringLiteral("Из буфера"));
    _file = new QPushButton(QStringLiteral("Из файла"));
    source->addWidget(_url, 1);
    source->addWidget(_fetch);
    source->addWidget(_paste);
    source->addWidget(_file);
    root->addLayout(source);
    _subscriptionLabel = Label(QStringLiteral("Подписка не добавлена. Ключи сохраняются только до закрытия клиента."), "muted");
    root->addWidget(_subscriptionLabel);

    const auto filters = new QHBoxLayout;
    _search = new QLineEdit;
    _search->setPlaceholderText(QStringLiteral("Найти сервер"));
    _country = new QComboBox;
    _country->addItem(QStringLiteral("Все страны"), QString());
    _refresh = new QPushButton(QStringLiteral("Обновить"));
    _forget = new QPushButton(QStringLiteral("Удалить из клиента"));
    filters->addWidget(_search, 1);
    filters->addWidget(_country);
    filters->addWidget(_refresh);
    filters->addWidget(_forget);
    root->addLayout(filters);
    _servers = new QListWidget;
    _servers->setMinimumHeight(140);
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
    connect(_refresh, &QPushButton::clicked, this, [this] { loadUrl(_sourceUrl.toString(QUrl::FullyEncoded)); });
    connect(_forget, &QPushButton::clicked, this, [this] {
        ++_fetchGeneration;
        _subscription.reset(); _sourceUrl.clear(); _url->clear();
        _subscriptionLabel->setText(QStringLiteral("Подписка удалена из памяти клиента. Доступ на сервере не отозван."));
        rebuildServers(); renderState();
    });
    connect(_search, &QLineEdit::textChanged, this, [this] { rebuildServers(); });
    connect(_country, &QComboBox::currentIndexChanged, this, [this] { rebuildServers(); });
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
        if (_engine.state() != Engine::State::Idle && _engine.state() != Engine::State::Failed) {
            _engine.stop(); return;
        }
        const auto current = _servers->currentItem();
        if (!current || !_subscription) return;
        const auto index = current->data(Qt::UserRole).toInt();
        _engine.start(_subscription->profiles[index], _subscription->expiresAt, _corePath,
            QUrl(QStringLiteral("https://www.gstatic.com/generate_204")));
    });
    renderState();
}

void Window::importData(const QByteArray &data) {
    if (data.size() > 1024 * 1024) { showError(QStringLiteral("Подписка больше 1 МБ.")); return; }
    const auto trimmed = data.trimmed();
    if (trimmed.startsWith("https://")) { loadUrl(QString::fromUtf8(trimmed)); return; }
    auto subscription = ParseSubscription(trimmed, QDateTime::currentSecsSinceEpoch());
    if (!subscription) {
        showError(QStringLiteral("Нужна действующая подписка AriVPN JSON или VLESS + REALITY + Vision ссылка. Текущая подписка сохранена."));
        return;
    }
    applySubscription(std::move(*subscription), {});
}

void Window::loadUrl(const QString &input) {
    if (_loading || (_engine.state() != Engine::State::Idle
        && _engine.state() != Engine::State::Failed)) return;
    auto origin = _origin;
    if (origin.isEmpty()) {
        const auto candidate = QUrl(input.trimmed(), QUrl::StrictMode);
        origin = QStringLiteral("https://") + candidate.host();
        if (SubscriptionUrl(input, origin).isEmpty()) {
            showError(QStringLiteral("Нужна HTTPS-ссылка AriVPN вида /v1/vpn/sub/… без порта и посторонних параметров."));
            return;
        }
        if (QMessageBox::question(this, QStringLiteral("Источник подписки"),
            QStringLiteral("Загрузить подписку с %1?\n\nСекретная ссылка будет отправлена только этому серверу. Проверьте, что это ваш сервис AriVPN. Импорт не запускает подключение.")
                .arg(candidate.host()), QMessageBox::Yes | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Yes) return;
    }
    const auto url = SubscriptionUrl(input, origin);
    if (url.isEmpty()) {
        showError(_origin.isEmpty()
            ? QStringLiteral("Адрес собственного сервиса не настроен в этой сборке. Доступен импорт JSON или VLESS из файла/буфера.")
            : QStringLiteral("Нужна ссылка собственного сервиса AriGram без перенаправлений и дополнительных параметров."));
        return;
    }
    _loading = true;
    const auto generation = ++_fetchGeneration;
    renderState();
    _notice->setText(QStringLiteral("Загружается подписка с %1…").arg(url.host()));
    FetchSubscription(&_network, url, [this, url, generation](std::optional<Subscription> result, const QString &error) {
        if (generation != _fetchGeneration) return;
        _loading = false;
        if (result) applySubscription(std::move(*result), url);
        else showError(error + QStringLiteral(" Текущая подписка сохранена."));
        renderState();
    });
}

void Window::applySubscription(Subscription subscription, const QUrl &source) {
    _subscription = std::move(subscription);
    _sourceUrl = source;
    const auto expires = _subscription->expiresAt
        ? QStringLiteral("доступ до %1").arg(QDateTime::fromSecsSinceEpoch(_subscription->expiresAt).toLocalTime().toString(QStringLiteral("dd.MM.yyyy HH:mm")))
        : QStringLiteral("срок не указан в VLESS-ссылке");
    _subscriptionLabel->setText(QStringLiteral("%1 · %2 узлов · %3 · только в памяти")
        .arg(_subscription->title).arg(_subscription->profiles.size()).arg(expires));
    _country->blockSignals(true);
    _country->clear();
    _country->addItem(QStringLiteral("Все страны"), QString());
    auto countries = QSet<QString>();
    for (const auto &profile : _subscription->profiles) if (!profile.country.isEmpty()) countries.insert(profile.country);
    auto sorted = countries.values(); sorted.sort();
    for (const auto &country : sorted) _country->addItem(country, country);
    _country->blockSignals(false);
    _notice->setText(QStringLiteral("Подписка добавлена. Выберите сервер и подключите прокси для нужных приложений."));
    rebuildServers(); renderState();
}

void Window::rebuildServers() {
    _servers->clear();
    _emptyServers->setVisible(true);
    _emptyServers->setText(_subscription
        ? QStringLiteral("Нет серверов по выбранному фильтру")
        : QStringLiteral("Добавьте подписку, чтобы выбрать сервер"));
    if (!_subscription) return;
    for (auto i = 0; i < _subscription->profiles.size(); ++i) {
        const auto &profile = _subscription->profiles[i];
        if (!profile.name.contains(_search->text(), Qt::CaseInsensitive)
            || (!_country->currentData().toString().isEmpty()
                && _country->currentData().toString() != profile.country)) continue;
        const auto country = profile.country.isEmpty() ? QStringLiteral("Личный") : profile.country;
        const auto text = QStringLiteral("%1  ·  %2\nVLESS / REALITY%3")
            .arg(country, profile.name, profile.tier.isEmpty() ? QString() : QStringLiteral("  ·  ") + profile.tier);
        const auto item = new QListWidgetItem(text, _servers);
        item->setData(Qt::UserRole, i);
    }
    if (_servers->count()) _servers->setCurrentRow(0);
    _emptyServers->setVisible(_servers->count() == 0);
}

void Window::renderState() {
    const auto state = _engine.state();
    const auto active = state == Engine::State::Starting || state == Engine::State::Verifying
        || state == Engine::State::Ready || state == Engine::State::Stopping;
    const auto available = !active && !_loading;
    _paste->setEnabled(available); _file->setEnabled(available); _fetch->setEnabled(available);
    _url->setEnabled(available); _refresh->setEnabled(available && !_sourceUrl.isEmpty());
    _forget->setEnabled(available && _subscription.has_value());
    _core->setEnabled(available); _servers->setEnabled(available);
    _search->setEnabled(available); _country->setEnabled(available);
    _connect->setText(active ? QStringLiteral("Отключить") : QStringLiteral("Подключить"));
    _connect->setEnabled(!_loading && state != Engine::State::Stopping
        && (active || (_subscription && _servers->currentItem())));
    _copy->setEnabled(state == Engine::State::Ready);
    _status->setText(state == Engine::State::Ready ? QStringLiteral("Защищённый прокси работает")
        : state == Engine::State::Starting || state == Engine::State::Verifying ? QStringLiteral("Подключение")
        : state == Engine::State::Failed ? QStringLiteral("Нужно проверить подключение")
        : QStringLiteral("Отключено"));
    _detail->setText(_engine.message().isEmpty() ? QStringLiteral("Добавьте подписку и выберите сервер.") : _engine.message());
    _metric->setText(_engine.latency() >= 0
        ? QStringLiteral("HTTPS: %1 мс · 127.0.0.1:%2").arg(_engine.latency()).arg(_engine.port())
        : QStringLiteral("HTTPS — не измерено"));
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
