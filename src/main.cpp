#include <QApplication>
#include <QIcon>

#include "MainWindow.h"
#include "Theme.h"

int main(int argc, char* argv[]) {
    QApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("1P Image Macro"));
    app.setApplicationDisplayName(QStringLiteral("1P Image Macro"));
    Theme::apply(app);

    const QIcon appIcon(QStringLiteral(":/app_icon.png"));
    app.setWindowIcon(appIcon);

    MainWindow window;
    window.setWindowIcon(appIcon);
    window.show();
    return app.exec();
}
