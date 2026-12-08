#include "window.h"
#include <QApplication>
#include <QFont>
#include <QIcon>
#include <QPainter>
#include <QPixmap>
#include <QTimer>

int main(int argc, char **argv) {
    auto app = QApplication(argc, argv);
    app.setApplicationName(QStringLiteral("AriVPN"));
    app.setOrganizationName(QStringLiteral("AriGram"));
    app.setApplicationVersion(QString::fromLatin1(ARIVPN_VERSION));
    app.setFont(QFont(QStringLiteral("Segoe UI"), 10));
    auto icon = QPixmap(64, 64);
    icon.fill(Qt::transparent);
    {
        auto painter = QPainter(&icon);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(QStringLiteral("#9c79f7")));
        painter.drawRoundedRect(2, 2, 60, 60, 18, 18);
        painter.setPen(QColor(QStringLiteral("#181022")));
        painter.setFont(QFont(QStringLiteral("Segoe UI"), 30, QFont::Bold));
        painter.drawText(icon.rect(), Qt::AlignCenter, QStringLiteral("A"));
    }
    app.setWindowIcon(QIcon(icon));
    const auto args = app.arguments();
    const auto preview = args.size() == 3 && args[1] == u"--render-preview";
    auto window = AriVpnClient::Window(QString::fromUtf8(ARIVPN_SERVICE_ORIGIN), preview);
    window.showInitial(!preview && args.size() == 2 && args[1] == u"--background");
    if (preview) {
        QTimer::singleShot(100, &window, [&] {
            app.exit(window.grab().save(args[2], "PNG") ? 0 : 1);
        });
    }
    return app.exec();
}
