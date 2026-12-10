#include "native_cloud_dialog.h"
#include "native_cloud.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDialog>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>
#include <algorithm>

namespace AriVpnClient {
void ShowNativeCloudDialog(QWidget *parent, NativeCloud *cloud) {
    if (!cloud) return;
    auto dialog = new QDialog(parent); dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle(QStringLiteral("AriGram Cloud · AriVPN")); dialog->resize(580, 640);
    auto layout = new QVBoxLayout(dialog); auto scroll = new QScrollArea;
    scroll->setWidgetResizable(true); layout->addWidget(scroll);
    const auto render = [=] {
        auto content = new QWidget; auto column = new QVBoxLayout(content); column->setSpacing(12);
        auto label = [=](const QString &text) { auto value = new QLabel(text); value->setWordWrap(true); value->setTextFormat(Qt::PlainText); column->addWidget(value); };
        auto button = [=](const QString &text, bool enabled, auto action) {
            auto value = new QPushButton(text); value->setEnabled(enabled); column->addWidget(value);
            QObject::connect(value, &QPushButton::clicked, dialog, action);
        };
        auto open = [=](const QString &fragment) { auto url = cloud->origin(); url.setPath(QStringLiteral("/")); url.setFragment(fragment); QDesktopServices::openUrl(url); };
        label(QStringLiteral("Отдельный клиент AriVPN применяет тему и отмечает избранные узлы. Настройки текста и акцента кабинета сохраняются без изменения. Ключи VPN, ссылки подписки и платёжные права сюда не передаются."));
        label(cloud->message());
        if (cloud->unreadable()) {
            button(QStringLiteral("Открыть разрешения в кабинете"), !cloud->origin().isEmpty(), [=] { open(QStringLiteral("cloud-native")); });
            button(QStringLiteral("Удалить нечитаемую запись"), !cloud->busy(), [=] {
                if (QMessageBox::question(dialog, QStringLiteral("Запись Cloud"), QStringLiteral("Сначала отзовите разрешение Cloud в кабинете. Удаление локальной записи не подтверждает серверный отзыв. Продолжить?")) == QMessageBox::Yes) cloud->clearUnreadable();
            });
        } else if (!cloud->hasRecord()) {
            label(QStringLiteral("Войдите в AriGram через VPN-вход и запросите отдельное разрешение Cloud. Одобрение устройства не включает синхронизацию: это отдельное согласие ниже."));
            button(QStringLiteral("Запросить отдельное разрешение Cloud"), cloud->canStart(), [=] { cloud->start(); });
        } else if (cloud->pending()) {
            if (!cloud->code().isEmpty()) {
                label(cloud->code());
                button(QStringLiteral("Подтвердить Cloud в браузере"), true, [=] { QDesktopServices::openUrl(cloud->verificationUrl()); });
            }
            button(QStringLiteral("Повторить запрос кода"), !cloud->busy(), [=] { cloud->retryStart(); });
            button(QStringLiteral("Проверить разрешение"), !cloud->busy(), [=] { cloud->refresh(); });
            button(QStringLiteral("Отменить запрос Cloud"), true, [=] { cloud->revoke(); });
        } else if (cloud->revoking()) {
            button(QStringLiteral("Повторить отзыв Cloud"), !cloud->busy(), [=] { cloud->revoke(); });
        } else if (cloud->linked()) {
            if (cloud->editor().remote) {
                auto &editor = cloud->editor();
                auto theme = new QComboBox;
                theme->addItem(QStringLiteral("Как в системе"), QStringLiteral("system"));
                theme->addItem(QStringLiteral("Светлая"), QStringLiteral("light"));
                theme->addItem(QStringLiteral("Тёмная"), QStringLiteral("dark"));
                theme->addItem(QStringLiteral("AMOLED"), QStringLiteral("amoled"));
                theme->setCurrentIndex(theme->findData(editor.draft.theme)); theme->setEnabled(!cloud->busy()); column->addWidget(theme);
                label(QStringLiteral("Избранное отмечается ★ в серверах аккаунта. Оно не меняет подключение и доступ к узлам."));
                auto ids = editor.remote->available; ids.append(editor.draft.favorites); ids.removeDuplicates(); ids.sort();
                auto favorites = QList<QCheckBox *>();
                for (const auto &id : ids) {
                    auto item = new QCheckBox(id + (editor.remote->available.contains(id) ? QString() : QStringLiteral(" (удалён из каталога)")));
                    item->setProperty("nodeId", id); item->setChecked(editor.draft.favorites.contains(id)); item->setEnabled(!cloud->busy());
                    favorites.push_back(item); column->addWidget(item);
                }
                if (ids.isEmpty()) label(QStringLiteral("В собственном каталоге пока нет узлов."));
                label(QStringLiteral("Для включения или возобновления Cloud требуется отдельное согласие. Разрешение приложения само по себе этого не делает."));
                auto consent = new QCheckBox(QStringLiteral("Разрешаю синхронизировать эти настройки через сервер AriGram"));
                consent->setChecked(editor.consent); consent->setEnabled(!cloud->busy()); column->addWidget(consent);
                auto capture = [=] {
                    auto &editor = cloud->editor(); editor.draft.theme = theme->currentData().toString();
                    editor.draft.favorites.clear();
                    for (auto item : favorites) if (item->isChecked()) editor.draft.favorites.push_back(item->property("nodeId").toString());
                    editor.draft.favorites.sort(); editor.dirty = true; editor.consent = consent->isChecked();
                };
                QObject::connect(theme, &QComboBox::currentIndexChanged, dialog, [=] { capture(); });
                for (auto item : favorites) QObject::connect(item, &QCheckBox::toggled, dialog, [=] { capture(); });
                QObject::connect(consent, &QCheckBox::toggled, dialog, [=] { capture(); });
                if (editor.conflict) {
                    label(QStringLiteral("Другая версия Cloud получена. Ваш черновик сохранён."));
                    button(QStringLiteral("Принять версию Cloud"), !cloud->busy(), [=] {
                        if (QMessageBox::question(dialog, QStringLiteral("Конфликт Cloud"), QStringLiteral("Заменить ваш черновик версией Cloud?")) == QMessageBox::Yes) cloud->acceptRemote();
                    });
                    button(QStringLiteral("Сохранить мой вариант"), !cloud->busy(), [=] {
                        capture();
                        if (!cloud->editor().consent) { QMessageBox::information(dialog, QStringLiteral("Согласие Cloud"), QStringLiteral("Дайте отдельное согласие на синхронизацию.")); return; }
                        if (QMessageBox::question(dialog, QStringLiteral("Конфликт Cloud"), QStringLiteral("Заменить текущую версию Cloud вашим черновиком?")) == QMessageBox::Yes) {
                            cloud->editor().rebaseDraft(); cloud->saveSettings();
                        }
                    });
                } else button(QStringLiteral("Сохранить в Cloud"), !cloud->busy(), [=] { capture(); cloud->saveSettings(); });
            }
            button(QStringLiteral("Получить изменения Cloud"), !cloud->busy(), [=] { cloud->refresh(); });
            button(QStringLiteral("Отозвать Cloud для клиента"), !cloud->busy(), [=] {
                if (QMessageBox::question(dialog, QStringLiteral("Разрешение Cloud"), QStringLiteral("Отозвать отдельное разрешение Cloud и закрыть его локальный черновик?")) == QMessageBox::Yes) cloud->revoke();
            });
            button(QStringLiteral("Пауза и удаление в кабинете"), true, [=] { open(QStringLiteral("cloud-panel")); });
        }
        button(QStringLiteral("Закрыть"), true, [=] { dialog->close(); }); column->addStretch();
        auto old = scroll->takeWidget(); if (old) old->deleteLater(); scroll->setWidget(content);
    };
    dialog->setWindowModality(Qt::WindowModal);
    QObject::connect(cloud, &NativeCloud::changed, dialog, render); render(); dialog->show();
    if (cloud->linked() && !cloud->busy()) cloud->refresh();
}
}
