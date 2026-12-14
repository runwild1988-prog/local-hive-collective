#include "windowtarget.h"
// stinger — one line on what it does.

#include <QGuiApplication>
#include <QCommandLineParser>
#include <QIcon>
#include <QKeySequence>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QTimer>
#include <QUrl>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QStandardPaths>
#include <sys/stat.h>

#include "backend.h"
#include "qmlnetworkpolicy.h"
#include "privatecontroller.h"
#include "theme.h"
#include "translator.h"

int main(int argc, char *argv[]) {
    for(int i=1;i<argc;++i)if(QByteArray(argv[i])=="--help" || QByteArray(argv[i])=="--version")qputenv("QT_QPA_PLATFORM","offscreen");
    umask(0077);
    QGuiApplication app(argc, argv);
    app.setApplicationName(WindowTarget::applicationName());
    app.setOrganizationName("HiveLocal");
    app.setApplicationVersion(WindowTarget::release()?"0.3.0":"0.1.0");
    QCommandLineParser parser;parser.setApplicationDescription(WindowTarget::release()?"Stinger local AI conversations":"Stinger local AI conversations, tasks and media");parser.addHelpOption();parser.addVersionOption();parser.addOption({"preview","Open without automatically connecting"});parser.process(app);

    // Matches the window to its desktop entry, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon. The compiled-in copy covers
    // a run from build/, and needs qt6-svg's icon engine.
    app.setDesktopFileName(WindowTarget::desktopName());
    app.setWindowIcon(QIcon(":/stinger/stinger.png"));

    QQuickStyle::setStyle("Material");

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    const bool preview=app.arguments().contains("--preview");
    const QString socket=QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation)+WindowTarget::socketName();
    QLockFile lock(socket+".lock");QLocalServer server;
    if(!preview){
        if(!lock.tryLock(0)){
            QLocalSocket peer;peer.connectToServer(socket);
            if(peer.waitForConnected(1000)){peer.write("show");peer.waitForBytesWritten(1000);return 0;}
            return 1;
        }
        QLocalServer::removeServer(socket);
        server.setSocketOptions(QLocalServer::UserAccessOption);
        if(!server.listen(socket))return 1;
    }
    Theme theme;
    StingerBackend backend;
    PrivateController privateController;

    LocalQmlNetworkFactory resourcePolicy;
    QQmlApplicationEngine engine;
    if(WindowTarget::release())engine.setNetworkAccessManagerFactory(&resourcePolicy);
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("paletteBridge", &theme);
    engine.rootContext()->setContextProperty("backendBridge", &backend);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("privateBridge", &privateController);
    engine.load(QUrl("qrc:/stinger/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;

    QObject::connect(&server,&QLocalServer::newConnection,&app,[&]{
        while(server.hasPendingConnections()){
            auto *peer=server.nextPendingConnection();peer->close();peer->deleteLater();
            if(auto *window=qobject_cast<QQuickWindow*>(engine.rootObjects().first())){window->show();window->raise();window->requestActivate();}
        }
    });
    if (!preview)
        QTimer::singleShot(0, &backend, &StingerBackend::reconnect);

    // `omarchy agent look app` runs the app offscreen with these set, to see
    // the window without a display: size it to OMARCHY_LOOK_SIZE when given,
    // press the keys in OMARCHY_LOOK_KEYS through the window's Shortcuts,
    // save it once it has settled, and quit.
    if (const QString shot = qEnvironmentVariable("OMARCHY_LOOK_SCREENSHOT"); !shot.isEmpty()) {
        const QStringList size = qEnvironmentVariable("OMARCHY_LOOK_SIZE").split('x');
        if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()); window && size.size() == 2)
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
        const int delay = qEnvironmentVariableIsSet("OMARCHY_LOOK_DELAY_MS") ? qEnvironmentVariableIntValue("OMARCHY_LOOK_DELAY_MS") : 1500;
        QTimer::singleShot(800 + keys.size() * 300 + delay, &app, [&engine, shot] {
            if (auto *window = qobject_cast<QQuickWindow *>(engine.rootObjects().constFirst()))
                window->grabWindow().save(shot);
            QCoreApplication::quit();
        });
    }

    return app.exec();
}
