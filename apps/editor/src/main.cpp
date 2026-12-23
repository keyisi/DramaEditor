#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QUrl>

#include <cstdio>

#include "StudioModel.h"
#include <QFont>
#include <QTranslator>
#include <QLibraryInfo>
#include <QDir>
#include <QIcon>
#include <QWindow>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <dwmapi.h>

static void styleNativeFrame(QWindow* window) {
    if (!window || QGuiApplication::platformName() != "windows") return;
    HIGHCONTRASTW contrast{};
    contrast.cbSize = sizeof(contrast);
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(contrast), &contrast, 0) &&
        (contrast.dwFlags & HCF_HIGHCONTRASTON)) return;
    // Older SDK headers omit these DWMWINDOWATTRIBUTE values. Unsupported
    // attributes leave the normal system frame and its window controls intact.
    constexpr DWORD immersiveDarkMode = 20, captionColor = 35, textColor = 36;
    const auto handle = reinterpret_cast<HWND>(window->winId());
    const BOOL dark = TRUE;
    const COLORREF title = RGB(26, 28, 32), label = RGB(232, 233, 235);
    DwmSetWindowAttribute(handle, immersiveDarkMode, &dark, sizeof(dark));
    DwmSetWindowAttribute(handle, captionColor, &title, sizeof(title));
    DwmSetWindowAttribute(handle, textColor, &label, sizeof(label));
}
#endif

int main(int argc, char* argv[]) {
    QGuiApplication app(argc, argv);
    app.setApplicationName(QStringLiteral("DramaEditor"));
    app.setOrganizationName(QStringLiteral("DramaEditor"));
    app.setApplicationVersion(QStringLiteral(DRAMAEDITOR_VERSION));
    app.setWindowIcon(QIcon(QStringLiteral(":/assets/DramaEditor.ico")));
    QFont font(QStringLiteral("Microsoft YaHei UI"));
    font.setPixelSize(13);
    app.setFont(font);
    QTranslator translation;
    if (translation.load("qtbase_zh_CN", QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
        app.installTranslator(&translation);

    QQuickStyle::setStyle(QStringLiteral("Basic"));

    qmlRegisterType<StudioCanvas>("Drama.Studio", 1, 0, "StudioCanvas");
    StudioModel studio;
    const QString folder = app.arguments().value(1);
    studio.start(!folder.isEmpty() && QDir(folder).exists() ? folder : QString{});

    QQmlApplicationEngine engine;
    studio.bind(engine);

    QObject::connect(
        &engine, &QQmlApplicationEngine::objectCreationFailed, &app,
        []() {
            std::fprintf(stderr, "QML root object failed to load\n");
            QCoreApplication::exit(1);
        },
        Qt::QueuedConnection);

    engine.load(QUrl(QStringLiteral("qrc:/qt/qml/DramaEditor/qml/Main.qml")));
    if (engine.rootObjects().isEmpty()) return 1;
#ifdef Q_OS_WIN
    styleNativeFrame(qobject_cast<QWindow*>(engine.rootObjects().first()));
#endif

    return app.exec();
}
