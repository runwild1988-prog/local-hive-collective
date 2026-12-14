#include <QQmlExtensionPlugin>
#include <qqml.h>
#include "backend.h"
#include "privatecontroller.h"
#include "theme.h"
class StingerPlugin : public QQmlExtensionPlugin {
    Q_OBJECT
    Q_PLUGIN_METADATA(IID QQmlExtensionInterface_iid)
public:
    void registerTypes(const char *uri) override {
        qmlRegisterType<PrivateController>(uri,1,0,"PrivateConnection");
        qmlRegisterType<StingerBackend>(uri,1,0,"StingerConnection");
        qmlRegisterType<Theme>(uri,1,0,"StingerPalette");
        qmlRegisterType(QUrl("qrc:/stinger/StingerView.qml"),uri,1,0,"StingerView");
    }
};
#include "plugin.moc"
