// ixel — one line on what it does.

#include <QGuiApplication>
#include <QFileInfo>
#include <QIcon>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <QUrl>

#include "backend.h"
#include "cli.h"
#include "cliprecorder.h"
#include "theme.h"
#include "translator.h"

int main(int argc, char *argv[]) {
    // Display-free commands must choose a platform before QGuiApplication is
    // constructed: without a compositor, Qt otherwise aborts before main can
    // even inspect its arguments.
    for (int i = 1; i < argc; ++i) {
        const QString argument = QString::fromLocal8Bit(argv[i]);
        if (argument == "check" || argument == "convert" || argument == "export" || argument == "merge" || argument == "--help"
            || argument == "-h" || argument == "--version" || argument == "-v") {
            qputenv("QT_QPA_PLATFORM", "offscreen");
            break;
        }
    }

    if (qEnvironmentVariableIsSet("IXEL_RECORD_MP4"))
        qputenv("QT_QPA_PLATFORM", "offscreen");

    QGuiApplication app(argc, argv);
    app.setApplicationName("ixel");
    app.setApplicationVersion("0.2.3");

    bool cliHandled = false;
    const int cliResult = runIxelCli(app.arguments(), &cliHandled);
    if (cliHandled)
        return cliResult;

    // Matches the window to ixel.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon. The compiled-in copy covers
    // a run from build/, and needs qt6-svg's icon engine.
    app.setDesktopFileName("ixel");
    app.setWindowIcon(QIcon::fromTheme("ixel", QIcon(":/ixel.svg")));

    QQuickStyle::setStyle("Material");

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    Backend backend;

    QQmlApplicationEngine engine;
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

    for (const QString &argument : app.arguments().mid(1)) {
        if (!argument.startsWith('-') && QFileInfo::exists(argument)) {
            backend.openDocument(argument);
            break;
        }
    }

    // `omarchy agent look app` runs the app offscreen with these set, to see
    // the window without a display: size it to OMARCHY_LOOK_SIZE when given,
    // press the keys in OMARCHY_LOOK_KEYS through the window's Shortcuts,
    // capture it once it has settled, and quit.
    const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT");
    const QString recording = qEnvironmentVariable("IXEL_RECORD_MP4");
    if (!shot.isEmpty() || !recording.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst());
        if (window && size.size() == 2)
            window->resize(size[0].toInt(), size[1].toInt());
        const QStringList keys = qEnvironmentVariable("OMARCHY_LOOK_KEYS").split(' ', Qt::SkipEmptyParts);
        for (int i = 0; i < keys.size(); ++i) {
            QTimer::singleShot(800 + i * 300, &app, [&engine, key = QKeySequence(keys[i])] {
                for (QObject *shortcut : engine.rootObjects().constFirst()->findChildren<QObject *>()) {
                    if (qstrcmp(shortcut->metaObject()->className(), "QQuickShortcut") == 0
                        && shortcut->property("enabled").toBool()
                        && QKeySequence(shortcut->property("sequence").toString()) == key) {
                        QMetaObject::invokeMethod(shortcut, "activated");
                        break;
                    }
                }
            });
        }
        QString scriptedText = qEnvironmentVariable("IXEL_RECORD_TYPE");
        if (!scriptedText.isEmpty()) {
            scriptedText.replace("\\n", "\n");
            const int interval = qEnvironmentVariableIsSet("IXEL_RECORD_TYPE_MS") ? qEnvironmentVariableIntValue("IXEL_RECORD_TYPE_MS") : 45;
            auto *typeTimer = new QTimer(&app);
            int typed = 0;
            QObject::connect(typeTimer, &QTimer::timeout, &app, [&backend, scriptedText, typeTimer, typed]() mutable {
                if (typed >= scriptedText.size()) {
                    typeTimer->stop();
                    return;
                }
                backend.insertText(scriptedText.mid(typed, 1));
                ++typed;
            });
            const int startDelay = qEnvironmentVariableIsSet("IXEL_RECORD_TYPE_DELAY_MS") ? qEnvironmentVariableIntValue("IXEL_RECORD_TYPE_DELAY_MS") : 0;
            QTimer::singleShot(startDelay, typeTimer, [typeTimer, interval] { typeTimer->start(interval); });
        }
        if (!recording.isEmpty() && window) {
            const int fps = qEnvironmentVariableIsSet("IXEL_RECORD_FPS") ? qEnvironmentVariableIntValue("IXEL_RECORD_FPS") : 30;
            const int milliseconds = qEnvironmentVariableIsSet("IXEL_RECORD_MS") ? qEnvironmentVariableIntValue("IXEL_RECORD_MS") : 5000;
            auto *recorder = new ClipRecorder(window, recording, fps, milliseconds, &app);
            QObject::connect(recorder, &ClipRecorder::finished, &app, [](bool ok, const QString &message) {
                if (!ok)
                    qWarning().noquote() << message;
                QCoreApplication::exit(ok ? 0 : 1);
            });
            recorder->start();
        } else if (!shot.isEmpty()) {
            const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS") ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS") : 1500;
            QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
                if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                    window->grabWindow().save(shot);
                QCoreApplication::quit();
            });
        }
    }

    return app.exec();
}
