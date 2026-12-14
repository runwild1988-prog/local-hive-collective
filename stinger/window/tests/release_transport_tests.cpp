#include <QtTest>
#include <QTemporaryDir>
#include <QTcpServer>
#include <QTcpSocket>
#include <QWebSocketServer>
#include <QWebSocket>
#include <QJsonDocument>
#include <QJsonArray>
#include <QUrlQuery>
#include <QSettings>
#include <QClipboard>
#include <QMimeData>
#include <QImage>
#include <QScopeGuard>
#include <csignal>
#include <sys/resource.h>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QJSValue>
#include <QQuickWindow>
#include <QQuickItem>
#include "backend.h"
#include "replyformat.h"
#include "runtimepaths.h"
#include "runtimeauth.h"
#include "qmlnetworkpolicy.h"
#include "interfacepreferences.h"
#include "privatecontroller.h"
#include "theme.h"
#include "translator.h"

class RuntimeFixture : public QObject {
public:
    QTcpServer tcp;
    QWebSocketServer ws{"fixture",QWebSocketServer::NonSecureMode};
    QList<QWebSocket*> peers;
    QSet<QString> cids,commands;
    QList<QJsonObject> received;
    QSet<QByteArray> httpPaths;
    QJsonArray messages,modelFolders;
    QJsonObject capabilities;
    int uploads=0;
    QString ownInstructions,untrusted;
    QString llamaPath,autoLlamaPath,llamaProblem;
    bool llamaMalformed=false;
    QJsonValue llamaSuggestions=QJsonArray{};
    QList<QString> llamaChoices;
    bool busy=false, incomplete=false;
    int sends=0,stops=0,connections=0;
    bool dropSendAck=false,rejectStop=false;
    RuntimeFixture(){
        connect(&tcp,&QTcpServer::newConnection,this,[this]{
            while(tcp.hasPendingConnections()){
                auto *socket=tcp.nextPendingConnection();
                connect(socket,&QTcpSocket::disconnected,socket,&QObject::deleteLater);
                connect(socket,&QTcpSocket::readyRead,this,[this,socket]{
                    const auto raw=socket->peek(socket->bytesAvailable());
                    const auto split=raw.indexOf("\r\n\r\n");if(split<0)return;
                    if(raw.toLower().contains("upgrade: websocket")){
                        socket->disconnect(this);ws.handleConnection(socket);return;
                    }
                    int length=0;
                    for(const auto &line:raw.left(split).split('\n'))if(line.toLower().startsWith("content-length:"))length=line.mid(15).trimmed().toInt();
                    if(raw.size()<split+4+length)return;
                    socket->readAll();const auto body=QJsonDocument::fromJson(raw.mid(split+4,length)).object();
                    int responseCode=200;QJsonObject result;const auto path=raw.split(' ').value(1);httpPaths.insert(path);
                    if(path=="/stinger/joker")result={{"ok",true},{"on",body.value("on")},{"personality",false}};
                    else if(path=="/model")result={{"current",untrusted.isEmpty()?"":"fixture-model"},{"models",untrusted.isEmpty()?QJsonArray{}:QJsonArray{QJsonObject{{"name","fixture-model"},{"label",untrusted}}}},{"busy",busy},{"switching",false}};
                    else if(path=="/stinger/catalog")result={{"copy","stinger"},{"name",untrusted.isEmpty()?QString("Assistant"):untrusted},
                        {"model",QJsonObject{{"name",""},{"label","No model"},{"context",0},{"sees_pictures",false},{"thinks",false}}},
                        {"tools",QJsonArray{}},{"skills",QJsonArray{}},{"capabilities",capabilities}};
                    else if(path=="/upload"){++uploads;result={{"id","0123456789ab"},{"name","clipboard.png"}};}
                    else if(path=="/stinger/connection")result={{"ok",true},{"connection",QJsonObject{}}};
                    else if(path=="/stinger/instructions"){if(body.contains("text"))ownInstructions=body.value("text").toString();result={{"ok",true},{"text",ownInstructions}};}
                    else if(path=="/stinger/tools")result={{"ok",true},{"on",false},{"folders",QJsonArray{}}};
                    else if(path=="/stinger/servers")result={{"ok",true},{"servers",QJsonArray{}}};
                    else if(path=="/stinger/model-folders"){
                        if(raw.startsWith("POST "))modelFolders.append(QJsonObject{{"path",body["path"]},{"here",true},{"models",QJsonArray{}},{"problems",QJsonArray{}}});
                        if(raw.startsWith("DELETE "))modelFolders=QJsonArray{};
                        result={{"ok",true},{"folders",modelFolders},{"llama_server",!llamaPath.isEmpty()||!autoLlamaPath.isEmpty()},{"llama_server_path",llamaPath.isEmpty()?autoLlamaPath:llamaPath},{"llama_server_chosen",!llamaPath.isEmpty()},{"llama_server_problem",llamaProblem}};
                    }
                    else if(path=="/stinger/llama-server"){
                        const bool post=raw.startsWith("POST ");const auto chosen=post?body.value("path").toString():llamaPath;if(post)llamaChoices.append(chosen);
                        if(post&&chosen=="/bad"){responseCode=400;result={{"ok",false},{"message","That program is not llama-server."}};}
                        else if(llamaMalformed)result={{"ok",true},{"found",true},{"path","relative"},{"chosen",true}};
                        else {if(post){llamaPath=chosen;llamaProblem.clear();}result={{"ok",true},{"found",!llamaPath.isEmpty()||!autoLlamaPath.isEmpty()},{"path",llamaPath.isEmpty()?autoLlamaPath:llamaPath},{"chosen",!llamaPath.isEmpty()},{"problem",llamaProblem},{"suggestions",llamaSuggestions}};}
                    }
                    else result={{"message","Unavailable in fixture"}};
                    auto bytes=QJsonDocument(result).toJson(QJsonDocument::Compact);
                    socket->write(QByteArray(responseCode==400?"HTTP/1.1 400 Bad Request\r\n":result.contains("message")?"HTTP/1.1 404 Not Found\r\n":"HTTP/1.1 200 OK\r\n")+"Content-Type: application/json\r\nContent-Length: "+QByteArray::number(bytes.size())+"\r\nConnection: close\r\n\r\n"+bytes);socket->disconnectFromHost();
                });
            }
        });
        connect(&ws,&QWebSocketServer::newConnection,this,[this]{
            auto *peer=ws.nextPendingConnection();peers.append(peer);++connections;
            cids.insert(QUrlQuery(peer->requestUrl()).queryItemValue("cid"));
            connect(peer,&QWebSocket::disconnected,this,[this,peer]{peers.removeAll(peer);peer->deleteLater();});
            connect(peer,&QWebSocket::textMessageReceived,this,[this,peer](const QString &text){
                auto cmd=QJsonDocument::fromJson(text.toUtf8()).object();received.append(cmd);
                const auto kind=cmd.value("type").toString(),key=cmd.value("cid_cmd").toString();
                if(kind=="open"){snapshot(peer);return;}
                if(commands.contains(key))return;
                commands.insert(key);
                if(kind=="send"){
                    if(dropSendAck){dropSendAck=false;peer->close();return;}
                    if(busy){event(peer,{{"type","command_rejected"},{"cid_cmd",key},{"reason","Another window is answering this chat."}});return;}
                    ++sends;busy=true;messages.append(QJsonObject{{"role","user"},{"content",cmd.value("text")}});
                    event(peer,{{"type","command_accepted"},{"cid_cmd",key}});
                    broadcast({{"type","history"},{"id","shared"},{"messages",messages}});
                    broadcast({{"type","busy"},{"on",true}});
                    broadcast({{"type","reply_live"},{"state","writing"},{"text","Shared answer in progress"}});
                } else if(kind=="stop"){
                    if(rejectStop){event(peer,{{"type","command_rejected"},{"cid_cmd",key},{"reason","Stop rejected by fixture"}});return;}
                    ++stops;busy=false;
                    broadcast({{"type","reply_live"},{"state","dropped"}});
                    broadcast({{"type","busy"},{"on",false}});
                } else {event(peer,{{"type","command_rejected"},{"cid_cmd",key},{"reason","Action rejected by fixture"}});}
            });
            snapshot(peer);
        });
        tcp.listen(QHostAddress::LocalHost,0);
    }
    ~RuntimeFixture(){const auto copy=peers;for(auto *p:copy){p->disconnect(this);p->abort();delete p;}}
    QString url() const {return QString("ws://127.0.0.1:%1/ws").arg(tcp.serverPort());}
    static void event(QWebSocket *p,const QJsonObject &e){p->sendTextMessage(QString::fromUtf8(QJsonDocument(e).toJson(QJsonDocument::Compact)));}
    void broadcast(const QJsonObject &e){for(auto *p:peers)event(p,e);}
    void snapshot(QWebSocket *p){
        event(p,{{"type","chats"},{"items",QJsonArray{QJsonObject{{"id","shared"},{"title",untrusted.isEmpty()?QString("Shared fixture"):untrusted}}}},{"current","shared"},{"busy",busy}});
        if(!incomplete)event(p,{{"type","history"},{"id","shared"},{"messages",messages}});
        event(p,{{"type","busy"},{"on",busy}});event(p,{{"type","nightshift"}});
    }
};

class ReleaseTransportTests : public QObject {
    Q_OBJECT
    QTemporaryDir home;
    QQuickItem *item(QQuickItem *root,const QString &name){
        for(auto *child:root->childItems()){if(child->objectName()==name)return child;if(auto *found=item(child,name))return found;}
        return nullptr;
    }
    int fixtureLock=-1;
    struct rlimit initialCoreLimit{};
private slots:
    void initTestCase(){
        QCOMPARE(getrlimit(RLIMIT_CORE,&initialCoreLimit),0);
        QVERIFY(home.isValid());
        if(!qEnvironmentVariableIsSet("STINGER_TEST_RUNTIME_URL"))qputenv("XDG_STATE_HOME",home.path().toUtf8());
        qputenv("XDG_CONFIG_HOME",home.path().toUtf8());
        qputenv("XDG_DATA_HOME",home.path().toUtf8());
        QSettings::setPath(QSettings::NativeFormat,QSettings::UserScope,home.path());
        if(!qEnvironmentVariableIsSet("STINGER_TEST_RUNTIME_URL")){
            const auto state=home.path()+"/stinger";QDir().mkpath(state);QFile::setPermissions(state,QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ExeOwner);
            fixtureLock=::open(QFile::encodeName(state+"/runtime.lock").constData(),O_CREAT|O_RDWR|O_CLOEXEC,0600);QVERIFY(fixtureLock>=0);QCOMPARE(::flock(fixtureLock,LOCK_EX|LOCK_NB),0);
            QFile token(state+"/runtime.token");QVERIFY(token.open(QIODevice::WriteOnly));QCOMPARE(token.write(QByteArray(43,'a')),qint64(43));token.close();QFile::setPermissions(token.fileName(),QFileDevice::ReadOwner|QFileDevice::WriteOwner);
        }
    }
    void cleanupTestCase(){if(fixtureLock>=0){::close(fixtureLock);fixtureLock=-1;}}
    void cleanup(){qunsetenv("STINGER_RUNTIME_URL");}
    void ignoresPersonalEndpoint(){
        QCOMPARE(WindowTarget::websocket(),QString("ws://127.0.0.1:47950/ws"));QVERIFY(!WindowTarget::real());
    }
    void publicConfigurationRoutes(){
        RuntimeFixture fixture;qputenv("STINGER_RUNTIME_URL",fixture.url().toUtf8());
        StingerBackend backend;backend.reconnect();QTRY_VERIFY(backend.connected());
        QTRY_COMPARE(backend.catalog()->state(),QString("ready"));
        QTRY_VERIFY(backend.jokerSync()->ready());
        RuntimeSetup *setup=backend.setup();QSignalSpy loaded(setup,&RuntimeSetup::loaded);
        for(const auto &section:{"connection","servers","instructions","tools"}){
            const int before=loaded.size();setup->refresh(section);QTRY_COMPARE(loaded.size(),before+1);
        }
        QTRY_VERIFY(!backend.controls()->working());backend.controls()->refreshModelFolders();
        QTRY_VERIFY(fixture.httpPaths.contains("/stinger/model-folders"));
        QTRY_VERIFY(!backend.controls()->working());
        for(const auto &path:{"/stinger/catalog","/stinger/joker","/stinger/connection","/stinger/servers","/stinger/instructions","/stinger/tools","/stinger/model-folders"})QVERIFY(fixture.httpPaths.contains(path));
        for(const auto &path:fixture.httpPaths)QVERIFY(path.startsWith("/stinger/")||path=="/model");
    }
    void llamaServerChoicePreservesConfirmedState(){
        RuntimeFixture fixture;qputenv("STINGER_RUNTIME_URL",fixture.url().toUtf8());
        PublicControls controls;controls.setAvailable(true);controls.refreshModelFolders();
        QTRY_VERIFY(!controls.working());QVERIFY(controls.llamaServerKnown());QVERIFY(!controls.llamaServerFound());QVERIFY(!controls.llamaServerChosen());
        QVERIFY(!controls.setLlamaServerPath("relative"));QVERIFY(fixture.llamaChoices.isEmpty());
        const QString selected="/tmp/Programs with spaces/llama-server";
        QVERIFY(controls.setLlamaServerPath(selected));QTRY_VERIFY(!controls.working());
        QCOMPARE(fixture.llamaChoices,QList<QString>{selected});QVERIFY(controls.llamaServerFound());QVERIFY(controls.llamaServerChosen());QCOMPARE(controls.llamaServerPath(),selected);
        QVERIFY(controls.setLlamaServerPath("/bad"));QTRY_VERIFY(!controls.working());
        QCOMPARE(controls.status(),QString("That program is not llama-server."));QCOMPARE(controls.llamaServerPath(),selected);QVERIFY(controls.llamaServerChosen());
        fixture.llamaMalformed=true;QVERIFY(controls.setLlamaServerPath("/another"));QTRY_VERIFY(!controls.working());
        QVERIFY(controls.status().contains("response is invalid"));QCOMPARE(controls.llamaServerPath(),selected);fixture.llamaMalformed=false;
        fixture.autoLlamaPath="/usr/bin/llama-server";
        QVERIFY(controls.setLlamaServerPath(""));QTRY_VERIFY(!controls.working());QCOMPARE(fixture.llamaChoices.last(),QString());
        QVERIFY(controls.llamaServerFound());QVERIFY(!controls.llamaServerChosen());QCOMPARE(controls.llamaServerPath(),fixture.autoLlamaPath);
        fixture.autoLlamaPath.clear();controls.refreshModelFolders();QTRY_VERIFY(!controls.working());QVERIFY(!controls.llamaServerFound());QVERIFY(controls.llamaServerPath().isEmpty());
        fixture.llamaProblem="The llama-server picked before is no longer at /tmp/gone.";controls.refreshModelFolders();QTRY_VERIFY(!controls.working());QCOMPARE(controls.llamaServerProblem(),fixture.llamaProblem);
        QVERIFY(controls.setLlamaServerPath(""));QTRY_VERIFY(!controls.working());QVERIFY(controls.llamaServerProblem().isEmpty());
        const int before=fixture.llamaChoices.size();controls.suspend();QVERIFY(!controls.llamaServerKnown());QVERIFY(!controls.setLlamaServerPath(selected));QCOMPARE(fixture.llamaChoices.size(),before);
    }
    void folderMutationKeepsMissingLlamaWarning_data(){
        QTest::addColumn<bool>("unlink");
        QTest::newRow("link")<<false;
        QTest::newRow("unlink")<<true;
    }
    void folderMutationKeepsMissingLlamaWarning(){
        QFETCH(bool,unlink);
        RuntimeFixture fixture;qputenv("STINGER_RUNTIME_URL",fixture.url().toUtf8());
        const QString folder="/tmp/models";
        if(unlink)fixture.modelFolders.append(QJsonObject{{"path",folder},{"here",true},{"models",QJsonArray{}},{"problems",QJsonArray{}}});
        fixture.llamaProblem="The llama-server picked before is no longer at /tmp/gone.";
        PublicControls controls;controls.setAvailable(true);controls.refreshModelFolders();
        QTRY_VERIFY(!controls.working());QCOMPARE(controls.llamaServerProblem(),fixture.llamaProblem);
        fixture.httpPaths.clear();bool sawMutation=false;QString mutationProblem;
        connect(&controls,&PublicControls::changed,this,[&]{if(!sawMutation&&!controls.working()&&controls.modelFolders().size()==(unlink?0:1)){sawMutation=true;mutationProblem=controls.llamaServerProblem();}});
        if(unlink)controls.unlinkModelFolder(folder);else QVERIFY(controls.linkModelFolder(folder));
        QTRY_VERIFY(!controls.working());
        QVERIFY(fixture.httpPaths.contains("/stinger/model-folders"));
        QVERIFY(fixture.httpPaths.contains("/stinger/llama-server"));QVERIFY(sawMutation);QCOMPARE(mutationProblem,fixture.llamaProblem);
        QCOMPARE(controls.modelFolders().size(),unlink?0:1);
        QCOMPARE(controls.llamaServerProblem(),fixture.llamaProblem);
        QVERIFY(!controls.llamaServerChosen());
        QVERIFY(controls.setLlamaServerPath(""));QTRY_VERIFY(!controls.working());QVERIFY(controls.llamaServerProblem().isEmpty());
    }
    void llamaSuggestionsRequireExplicitChoice(){
        RuntimeFixture fixture;qputenv("STINGER_RUNTIME_URL",fixture.url().toUtf8());
        fixture.llamaSuggestions=QJsonArray{"/bad","/tmp/Programs with spaces/llama-server"};
        PublicControls controls;controls.setAvailable(true);controls.refreshModelFolders();QTRY_VERIFY(!controls.working());
        QCOMPARE(controls.llamaServerSuggestions(),(QStringList{"/bad","/tmp/Programs with spaces/llama-server"}));
        QVERIFY(fixture.llamaChoices.isEmpty());QVERIFY(!controls.llamaServerChosen());
        QVERIFY(controls.setLlamaServerPath("/bad"));QTRY_VERIFY(!controls.working());QCOMPARE(controls.llamaServerSuggestions().size(),2);
        QVERIFY(controls.setLlamaServerPath(controls.llamaServerSuggestions().last()));QTRY_VERIFY(!controls.working());QVERIFY(controls.llamaServerChosen());QVERIFY(controls.llamaServerSuggestions().isEmpty());
        QVERIFY(controls.setLlamaServerPath(""));QTRY_VERIFY(!controls.working());
        fixture.llamaSuggestions=QJsonArray{"/new/llama-server"};QVERIFY(controls.linkModelFolder("/tmp/models"));QTRY_VERIFY(!controls.working());QCOMPARE(controls.llamaServerSuggestions(),QStringList{"/new/llama-server"});
        fixture.llamaSuggestions=QJsonValue(QJsonValue::Undefined);controls.refreshModelFolders();QTRY_VERIFY(!controls.working());QVERIFY(controls.llamaServerSuggestions().isEmpty());
        fixture.llamaSuggestions=QJsonArray{"/new/llama-server"};controls.refreshModelFolders();QTRY_VERIFY(!controls.working());controls.suspend();QVERIFY(controls.llamaServerSuggestions().isEmpty());
    }
    void invalidLlamaSuggestionsKeepConfirmedState_data(){
        QTest::addColumn<QJsonValue>("offered");
        QTest::newRow("wrong type")<<QJsonValue("/tmp/llama-server");
        QTest::newRow("non-string")<<QJsonValue(QJsonArray{7});
        QTest::newRow("relative")<<QJsonValue(QJsonArray{"llama-server"});
        QTest::newRow("empty")<<QJsonValue(QJsonArray{""});
        QTest::newRow("nul")<<QJsonValue(QJsonArray{QString("/tmp/a")+QChar::Null+"b"});
        QTest::newRow("long")<<QJsonValue(QJsonArray{"/"+QString(4096,'x')});
        QTest::newRow("duplicate")<<QJsonValue(QJsonArray{"/a","/a"});
        QTest::newRow("too many")<<QJsonValue(QJsonArray{"/a","/b","/c","/d","/e","/f"});
    }
    void invalidLlamaSuggestionsKeepConfirmedState(){
        QFETCH(QJsonValue,offered);
        RuntimeFixture fixture;qputenv("STINGER_RUNTIME_URL",fixture.url().toUtf8());fixture.llamaSuggestions=QJsonArray{"/known/llama-server"};
        PublicControls controls;controls.setAvailable(true);controls.refreshModelFolders();QTRY_VERIFY(!controls.working());
        fixture.llamaSuggestions=offered;controls.refreshModelFolders();QTRY_VERIFY(!controls.working());
        QVERIFY(controls.status().contains("response is invalid"));QCOMPARE(controls.llamaServerSuggestions(),QStringList{"/known/llama-server"});QVERIFY(fixture.llamaChoices.isEmpty());
    }
    void releasePreferencesStaySeparate(){
        QSettings legacy("Stinger","Interface");legacy.setValue("sounds/jokerMuted",false);
        auto publicSettings=InterfacePreferences::open(true);
        QCOMPARE(publicSettings.fileName(),home.path()+"/stinger/interface.ini");
        QVERIFY(!publicSettings.contains("sounds/jokerMuted"));
        StingerBackend first,second;QVERIFY(first.jokerSound()->muted());QVERIFY(second.jokerSound()->muted());
        first.setReducedMotion(true);QVERIFY(second.reducedMotion());
        publicSettings.clear();legacy.clear();
    }
    void twoWindowsRejectCompetingSendAndStop(){
        RuntimeFixture fixture;qputenv("STINGER_RUNTIME_URL",fixture.url().toUtf8());
        StingerBackend first,second;QSignalSpy recovered(&second,&StingerBackend::recoverDraft);
        first.reconnect();second.reconnect();
        QTRY_VERIFY(first.connected()&&second.connected());
        QTRY_VERIFY(first.jokerSync()->ready()&&second.jokerSync()->ready());
        QTRY_VERIFY(!first.controls()->working()&&!second.controls()->working());
        QCOMPARE(fixture.cids.size(),2);
        QVERIFY(first.send("First message"));QVERIFY(second.send("Competing draft"));
        QTRY_COMPARE(fixture.sends,1);QTRY_COMPARE(recovered.size(),1);
        QCOMPARE(recovered.first().first().toString(),QString("Competing draft"));
        QTRY_COMPARE(first.liveReply(),QString("Shared answer in progress"));
        QTRY_COMPARE(second.liveReply(),first.liveReply());QVERIFY(second.busy());
        for(const auto &command:fixture.received){
            QCOMPARE(command.value("chat_id").toString(),QString("shared"));
            QCOMPARE(command.value("cid_cmd").toString().size(),32);
        }
        second.stop();QTRY_COMPARE(fixture.stops,1);QTRY_VERIFY(!first.busy()&&!second.busy());
        QCOMPARE(first.liveReply(),QString());QCOMPARE(second.liveReply(),QString());
        QCOMPARE(first.messages(),second.messages());
    }
    void reconnectDoesNotReplay(){
        RuntimeFixture fixture;qputenv("STINGER_RUNTIME_URL",fixture.url().toUtf8());
        StingerBackend backend;backend.reconnect();QTRY_VERIFY(backend.connected());QTRY_VERIFY(backend.jokerSync()->ready());
        QTRY_VERIFY(!backend.controls()->working());QVERIFY(backend.send("Exactly once"));QTRY_COMPARE(fixture.sends,1);
        const auto cid=fixture.cids;fixture.busy=false;
        for(auto *peer:fixture.peers)peer->close();
        QTRY_VERIFY(!backend.connected());
        QTRY_VERIFY_WITH_TIMEOUT(backend.connected(),6000);
        QCOMPARE(fixture.cids,cid);QCOMPARE(fixture.sends,1);
        QTRY_VERIFY(backend.canKeepChat());backend.keepInterruptedChat();QVERIFY(!backend.uncertain());
    }
    void composerPasteHonorsAttachmentCapability(){
        RuntimeFixture fixture;
        qputenv("STINGER_RUNTIME_URL",fixture.url().toUtf8());
        StingerBackend backend;PrivateController priv;Theme theme(home.path());
        Translator translator(home.path()+"/language");QQmlApplicationEngine engine;
        auto *context=engine.rootContext();context->setContextProperty("translator",&translator);
        context->setContextProperty("paletteBridge",&theme);context->setContextProperty("theme",&theme);
        context->setContextProperty("backendBridge",&backend);context->setContextProperty("privateBridge",&priv);
        engine.load(QUrl("qrc:/stinger/Main.qml"));QVERIFY(!engine.rootObjects().isEmpty());
        auto *window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));backend.reconnect();
        auto *view=item(window->contentItem(),"stingerView");QVERIFY(view);
        QTRY_COMPARE(backend.catalog()->state(),QString("ready"));
        QTRY_VERIFY(view->property("publicReady").toBool());
        auto *composer=item(window->contentItem(),"composer");QVERIFY(composer);
        auto *paste=view->findChild<QObject*>("pasteComposer");QVERIFY(paste);
        for(int capability:{-1,0,1}){
        fixture.capabilities=capability<0?QJsonObject{}:QJsonObject{{"attachments",capability==1}};
        backend.catalog()->refresh();QTRY_COMPARE(backend.catalog()->state(),QString("ready"));
        for(bool menu:{false,true}){
        fixture.uploads=0;backend.controls()->clearFiles();composer->setProperty("text",QString());
        QImage picture(2,2,QImage::Format_ARGB32);picture.fill(Qt::red);
        auto *mixed=new QMimeData;mixed->setText("Text accompanying the clipboard picture");mixed->setImageData(picture);
        QGuiApplication::clipboard()->setMimeData(mixed);
        composer->forceActiveFocus();
        if(menu)QVERIFY(QMetaObject::invokeMethod(paste,"triggered"));
        else QTest::keyClick(window,Qt::Key_V,Qt::ControlModifier);
        if(capability==1){
            QTRY_COMPARE(fixture.uploads,1);QTRY_COMPARE(backend.controls()->files().size(),1);
            QCOMPARE(composer->property("text").toString(),QString());
        }else{
            QTest::qWait(150);
            QCOMPARE(fixture.uploads,0);QVERIFY(backend.controls()->files().isEmpty());
            QCOMPARE(composer->property("text").toString(),QString("Text accompanying the clipboard picture"));
        }
        QGuiApplication::clipboard()->clear();
        qInfo()<<"Paste route"<<(menu?"menu":"keyboard")<<"attachments"<<capability<<"passed";
        }}
    }
    void viewsKeepIndependentDraftsAndGateUnavailableFeatures(){
        RuntimeFixture fixture;qputenv("STINGER_RUNTIME_URL",fixture.url().toUtf8());
        StingerBackend first,second;PrivateController privateOne,privateTwo;
        Theme theme(home.path());Translator translator(home.path()+"/language");
        QQmlApplicationEngine firstView,secondView;QStringList warnings;
        const auto setup=[&](QQmlApplicationEngine &engine,StingerBackend &backend,PrivateController &priv){
            connect(&engine,&QQmlEngine::warnings,this,[&](const QList<QQmlError> &errors){for(const auto &e:errors)warnings<<e.toString();});
            auto *context=engine.rootContext();context->setContextProperty("translator",&translator);
            context->setContextProperty("paletteBridge",&theme);context->setContextProperty("theme",&theme);
            context->setContextProperty("backendBridge",&backend);context->setContextProperty("privateBridge",&priv);
            engine.load(QUrl("qrc:/stinger/Main.qml"));
        };
        setup(firstView,first,privateOne);setup(secondView,second,privateTwo);
        QVERIFY2(!firstView.rootObjects().isEmpty()&&!secondView.rootObjects().isEmpty(),qPrintable(warnings.join('\n')));
        auto *a=qobject_cast<QQuickWindow*>(firstView.rootObjects().first());
        auto *b=qobject_cast<QQuickWindow*>(secondView.rootObjects().first());QVERIFY(a&&b);
        QVERIFY(QTest::qWaitForWindowExposed(a));QVERIFY(QTest::qWaitForWindowExposed(b));
        auto *draftA=item(a->contentItem(),"composer"),*draftB=item(b->contentItem(),"composer");QVERIFY(draftA&&draftB);
        draftA->setProperty("text","Draft in first window");draftB->setProperty("text","Draft in second window");
        first.reconnect();second.reconnect();QTRY_VERIFY(first.connected()&&second.connected());
        QTRY_COMPARE(first.catalog()->state(),QString("ready"));QTRY_COMPARE(second.catalog()->state(),QString("ready"));
        QTRY_VERIFY(first.jokerSync()->ready()&&second.jokerSync()->ready());
        QTRY_VERIFY(!first.controls()->working()&&!second.controls()->working());
        QVERIFY(first.send("Fixture answer"));QVERIFY(second.send("Earlier rejected message"));QTRY_VERIFY(second.busy());
        auto *recoveryButton=item(b->contentItem(),"recoveredDraftsButton");QVERIFY(recoveryButton);QTRY_VERIFY(recoveryButton->isVisible());
        QVERIFY(QMetaObject::invokeMethod(recoveryButton,"clicked"));
        auto *recovery=b->findChild<QObject*>("recoveredDraftText");QVERIFY(recovery);QTRY_COMPARE(recovery->property("text").toString(),QString("Earlier rejected message"));
        QCOMPARE(draftA->property("text").toString(),QString("Draft in first window"));
        QCOMPARE(draftB->property("text").toString(),QString("Draft in second window"));
        for(const auto &name:{"tasksButton","privateButton","attachButton","dictateButton","composerMedia"}){
            auto *control=item(b->contentItem(),name);QVERIFY(control);QVERIFY2(!control->isVisible(),name);
        }
        second.stop();QTRY_VERIFY(!first.busy()&&!second.busy());
        if(const auto qa=qEnvironmentVariable("STINGER_QA_DIR");!qa.isEmpty()){
            QDir().mkpath(qa);QTest::qWait(100);QVERIFY(b->grabWindow().save(qa+"/recovered-draft.png"));
        }
        // Exercise the actual setup dialog, including protection of an unsaved instruction draft.
        auto *dialog=a->findChild<QObject*>("runtimeSetupDialog");QVERIFY(dialog);
        QVERIFY(QMetaObject::invokeMethod(dialog,"showSection",Q_ARG(QVariant,QVariant("instructions"))));
        auto *instructions=a->findChild<QObject*>("ownInstructions");QVERIFY(instructions);
        QTRY_VERIFY(instructions->property("enabled").toBool());instructions->setProperty("text","User-owned instructions");
        QVERIFY(dialog->property("instructionDirty").toBool());
        auto *save=a->findChild<QObject*>("saveInstructions");QVERIFY(save);QVERIFY(QMetaObject::invokeMethod(save,"clicked"));
        QTRY_COMPARE(fixture.ownInstructions,QString("User-owned instructions"));QTRY_VERIFY(!dialog->property("instructionDirty").toBool());
        if(const auto qa=qEnvironmentVariable("STINGER_QA_DIR");!qa.isEmpty()){QTest::qWait(100);QVERIFY(a->grabWindow().save(qa+"/own-instructions.png"));}
        QVERIFY(QMetaObject::invokeMethod(dialog,"close"));
        QVERIFY(QMetaObject::invokeMethod(dialog,"showSection",Q_ARG(QVariant,QVariant("connection"))));
        QTRY_VERIFY(dialog->property("loaded").toBool());
        if(const auto qa=qEnvironmentVariable("STINGER_QA_DIR");!qa.isEmpty()){QTest::qWait(100);QVERIFY(a->grabWindow().save(qa+"/model-server.png"));}
        fixture.peers.first()->close();QTRY_VERIFY(!first.connected());
        first.acceptEvent({{"type","connected"},{"busy",false}});
        QTRY_VERIFY(first.jokerSync()->ready()&&!first.controls()->working());
        auto *view=item(a->contentItem(),"stingerView");QVERIFY(view);
        draftA->setProperty("text","Keep this local draft");QVERIFY(QMetaObject::invokeMethod(view,"sendMessage"));
        QCOMPARE(draftA->property("text").toString(),QString("Keep this local draft"));
        QVERIFY(view->property("recoveredDrafts").value<QJSValue>().toVariant().toList().isEmpty());
        QVERIFY(first.status().contains("rejected"));
        QVERIFY2(warnings.isEmpty(),qPrintable(warnings.join('\n')));
    }
    void closingWindowPreservesUnsavedInstructions_data(){
        QTest::addColumn<bool>("embedded");
        QTest::newRow("standalone")<<false;
        QTest::newRow("embedded")<<true;
    }
    void closingWindowPreservesUnsavedInstructions(){
        QFETCH(bool,embedded);
        RuntimeFixture fixture;qputenv("STINGER_RUNTIME_URL",fixture.url().toUtf8());
        StingerBackend backend;PrivateController priv;Theme theme(home.path());
        Translator translator(home.path()+"/language");QQmlApplicationEngine engine;
        auto *context=engine.rootContext();context->setContextProperty("translator",&translator);
        context->setContextProperty("paletteBridge",&theme);context->setContextProperty("theme",&theme);
        context->setContextProperty("backendBridge",&backend);context->setContextProperty("privateBridge",&priv);
        if(embedded)engine.loadData("import QtQuick\nWindow {width:1000;height:760;visible:true;Loader {anchors.fill:parent;source: \"HivePanel.qml\"}}",
                                   QUrl::fromLocalFile(QString(STINGER_TEST_PANEL)+"/host.qml"));
        else engine.load(QUrl("qrc:/stinger/Main.qml"));
        QVERIFY(!engine.rootObjects().isEmpty());
        auto *window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);
        QVERIFY(QTest::qWaitForWindowExposed(window));
        auto *view=item(window->contentItem(),"stingerView");QVERIFY(view);
        auto *active=view->property("backend").value<QObject*>();QVERIFY(active);
        if(!embedded)backend.reconnect();
        QTRY_VERIFY(active->property("connected").toBool()&&active->property("jokerSync").value<QObject*>()->property("ready").toBool()&&!active->property("controls").value<QObject*>()->property("working").toBool());
        auto *dialog=view->findChild<QObject*>("runtimeSetupDialog");QVERIFY(dialog);
        QVERIFY(QMetaObject::invokeMethod(dialog,"showSection",Q_ARG(QVariant,QVariant("instructions"))));
        auto *instructions=dialog->findChild<QObject*>("ownInstructions");QVERIFY(instructions);
        QTRY_VERIFY(instructions->property("enabled").toBool());
        instructions->setProperty("text","Keep these unsaved instructions");
        window->close();QTest::qWait(60);
        QVERIFY2(window->isVisible(),"Closing discarded unsaved instructions without asking");
        QObject *discard=embedded?view->parent()->findChild<QObject*>("discardDraftsDialog"):window->findChild<QObject*>("discardDraftsDialog");
        QVERIFY(discard);QVERIFY(discard->property("visible").toBool());
        if(const auto qa=qEnvironmentVariable("STINGER_QA_DIR");!qa.isEmpty()){
            window->resize(embedded?520:620,560);QTest::qWait(120);
            QVERIFY(window->grabWindow().save(qa+"/discard-instructions-"+(embedded?"embedded":"standalone")+".png"));
        }
        QVERIFY(QMetaObject::invokeMethod(discard,"reject"));
        QCOMPARE(instructions->property("text").toString(),QString("Keep these unsaved instructions"));
        QCOMPARE(fixture.ownInstructions,QString());
        QVERIFY(view->property("hasDraft").toBool());
        window->close();QTest::qWait(60);QVERIFY(window->isVisible());
        QVERIFY(QMetaObject::invokeMethod(discard,"discarded"));
        QTRY_VERIFY(!window->isVisible());
        QVERIFY(!view->property("hasDraft").toBool());
        QCOMPARE(instructions->property("text").toString(),QString());
        QCOMPARE(fixture.ownInstructions,QString());
    }
    void embeddedPluginSharesTheRuntimeWithoutHostContext(){
        QTcpServer resource;QVERIFY(resource.listen(QHostAddress::LocalHost));
        RuntimeFixture fixture;fixture.untrusted=QString("<img src=\"http://127.0.0.1:%1/pixel\">title").arg(resource.serverPort());qputenv("STINGER_RUNTIME_URL",fixture.url().toUtf8());
        QQmlApplicationEngine engine;QStringList warnings;
        connect(&engine,&QQmlEngine::warnings,this,[&](const QList<QQmlError> &errors){for(const auto &e:errors)warnings<<e.toString();});
        // Mirrors Hive's Loader. Deliberately no Hive backend/theme/context objects.
        engine.loadData("import QtQuick\nWindow {width:1000;height:760;visible:true;Loader {objectName: \"stingerLoader\";anchors.fill:parent;source: \"HivePanel.qml\"}}",
                        QUrl::fromLocalFile(QString(STINGER_TEST_PANEL)+"/host.qml"));
        QVERIFY2(!engine.rootObjects().isEmpty(),qPrintable(warnings.join('\n')));
        auto *host=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(host);
        QObject *panel=nullptr;
        const auto findPanel=[&](auto &&self,QQuickItem *parent)->QObject*{
            if(auto *found=parent->findChild<QObject*>("stingerConnection",Qt::FindDirectChildrenOnly))return found;
            for(auto *child:parent->childItems())if(auto *found=self(self,child))return found;
            return nullptr;
        };
        QTRY_VERIFY((panel=findPanel(findPanel,host->contentItem())));
        StingerBackend standalone;standalone.reconnect();
        QTRY_VERIFY(panel->property("connected").toBool()&&standalone.connected());
        QTRY_VERIFY(panel->property("jokerSync").value<QObject*>()->property("ready").toBool()&&standalone.jokerSync()->ready());
        QTRY_VERIFY(!standalone.controls()->working());
        QCOMPARE(fixture.cids.size(),2);QVERIFY(standalone.send("Shared from standalone"));
        QTRY_COMPARE(panel->property("liveReply").toString(),QString("Shared answer in progress"));
        QVERIFY(QMetaObject::invokeMethod(panel,"stop"));QTRY_VERIFY(!panel->property("busy").toBool()&&!standalone.busy());
        QCOMPARE(fixture.sends,1);QCOMPARE(fixture.stops,1);
        auto *models=host->findChild<QObject*>("modelDialog");QVERIFY(models);QVERIFY(QMetaObject::invokeMethod(models,"open"));
        auto *choice=host->findChild<QObject*>("modelChoice");QVERIFY(choice);
        auto *popup=choice->property("popup").value<QObject*>();QVERIFY(popup);QVERIFY(QMetaObject::invokeMethod(popup,"open"));
        QTest::qWait(100);
        int renderedUntrusted=0;
        const auto inspectText=[&](auto &&self,QQuickItem *parent)->void{
            if(parent->property("textFormat").isValid()&&parent->property("text").toString().contains("/pixel")){
                ++renderedUntrusted;if(parent->property("textFormat").toInt()!=0){qWarning()<<"Unsafe text:"<<parent<<parent->objectName()<<parent->parent()<<parent->property("text");}
                QCOMPARE(parent->property("textFormat").toInt(),0);
            }
            for(auto *child:parent->childItems())self(self,child);
        };
        host->resize(520,640);QTest::qWait(100);inspectText(inspectText,host->contentItem());QVERIFY(renderedUntrusted>=2);
        QVERIFY(!resource.hasPendingConnections());
        QVERIFY(QMetaObject::invokeMethod(popup,"close"));QVERIFY(QMetaObject::invokeMethod(models,"close"));
        // The runtime sends complete file/diff previews up to 100,000 characters.
        QString preview;while(preview.size()<99980)preview+="+ Complete proposed file line to review before allowing.\n";
        preview=preview.left(99980)+"\nEND OF FULL PREVIEW";
        fixture.broadcast({{"type","approval"},{"id",27},{"summary",preview}});
        QTRY_COMPARE(panel->property("approval").toString(),preview);
        for(const auto size:QList<QSize>{{1000,760},{520,640}}){
            host->resize(size);QTest::qWait(100);
            auto *text=item(host->contentItem(),"approvalText");QVERIFY(text);QCOMPARE(text->property("text").toString(),preview);
            auto *scroll=item(host->contentItem(),"approvalScroll");QVERIFY(scroll);QVERIFY(scroll->property("overflowing").toBool());
            auto *bar=item(host->contentItem(),"approvalBar");QVERIFY(bar);QVERIFY(bar->isVisible());
            auto *flick=scroll->property("contentItem").value<QObject*>();QVERIFY(flick);
            const double bottom=flick->property("contentHeight").toDouble()-flick->property("height").toDouble();QVERIFY(bottom>1000);
            QVERIFY(flick->setProperty("contentY",bottom));QTest::qWait(80);QVERIFY(flick->property("contentY").toDouble()>=bottom-1);
            for(const auto name:{"approve","deny"}){
                auto *button=item(host->contentItem(),name);QVERIFY(button);QVERIFY(button->isVisible());const auto pos=button->mapToScene({});
                QVERIFY(pos.y()>=0&&pos.y()+button->height()<=host->height());
            }
            if(const auto qa=qEnvironmentVariable("STINGER_QA_DIR");!qa.isEmpty()){QDir().mkpath(qa);QVERIFY(host->grabWindow().save(qa+"/full-approval-"+QString::number(size.width())+".png"));}
        }
        QVERIFY2(warnings.isEmpty(),qPrintable(warnings.join('\n')));
    }
    void incompleteSnapshotFailsClosed(){
        RuntimeFixture fixture;fixture.incomplete=true;qputenv("STINGER_RUNTIME_URL",fixture.url().toUtf8());
        PublicTransport transport;QSignalSpy events(&transport,&PublicTransport::envelope);
        transport.open(fixture.url(),QString(32,'a'));
        QTRY_VERIFY(!events.isEmpty()&&events.last().first().toJsonObject().value("type")=="transport_error");
        for(const auto &row:events)QVERIFY(row.first().toJsonObject().value("type")!="connected");
    }
    void releaseConstructionPreservesProcessState(){
        struct rlimit before{},after{};QCOMPARE(getrlimit(RLIMIT_CORE,&before),0);
        QCOMPARE(before.rlim_cur,initialCoreLimit.rlim_cur);QCOMPARE(before.rlim_max,initialCoreLimit.rlim_max);
        const auto tempBefore=QDir(QDir::tempPath()).entryList(QDir::Dirs|QDir::NoDotAndDotDot);
        {PrivateController priv;StingerBackend backend;
         QCOMPARE(getrlimit(RLIMIT_CORE,&after),0);QCOMPARE(after.rlim_cur,before.rlim_cur);QCOMPARE(after.rlim_max,before.rlim_max);
         QCOMPARE(QDir(QDir::tempPath()).entryList(QDir::Dirs|QDir::NoDotAndDotDot),tempBefore);}
    }
    void repeatedHistoryPreservesFormatting_data(){
        QTest::addColumn<int>("count");
        QTest::newRow("200-replies")<<200;
        QTest::newRow("400-replies")<<400;
    }
    void repeatedHistoryPreservesFormatting(){
        QFETCH(int,count);
        StingerBackend backend;QJsonArray messages;
        for(int i=0;i<count;++i)messages.append(QJsonObject{{"role","assistant"},{"content",QString("## Reply %1\n").arg(i)+QString("Some **bold** and *italic* text with [a link](https://example.invalid/).\n").repeated(70)}});
        const QJsonObject envelope{{"type","stinger_event"},{"event",QJsonObject{{"type","history"},{"id","large"},{"messages",messages}}}};
        QElapsedTimer timer;timer.start();backend.acceptEvent(envelope);const auto cold=timer.elapsed();
        QVERIFY(backend.historyFormatting());
        int ticks=0; qint64 maxGap=0,lastTick=timer.elapsed();QTimer heartbeat;heartbeat.setInterval(1);
        connect(&heartbeat,&QTimer::timeout,this,[&]{const auto now=timer.elapsed();maxGap=qMax(maxGap,now-lastTick);lastTick=now;++ticks;});heartbeat.start();
        QTRY_VERIFY_WITH_TIMEOUT(!backend.historyFormatting(),10000);heartbeat.stop();const auto total=timer.elapsed();
        QVERIFY(ticks>=qMin(count,250)/2);QVERIFY2(cold<300,"Initial history dispatch blocked the interface");
        QVERIFY2(maxGap<300,"Formatting blocked unrelated event-loop work");
        const auto rows=[&]{auto out=backend.messages();for(auto &value:out){auto row=value.toMap();row.remove("rowKey");value=row;}return out;};
        const auto expected=rows();QCOMPARE(expected.size(),qMin(count,250));QVERIFY(!expected.first().toMap().value("richBody").toString().isEmpty());
        timer.restart();backend.acceptEvent(envelope);const auto warm=timer.elapsed();QCOMPARE(rows(),expected);
        qInfo()<<count<<"-reply history, initial dispatch ms:"<<cold<<"total formatting ms:"<<total<<"heartbeat ticks:"<<ticks<<"maximum gap ms:"<<maxGap<<"unchanged reload ms:"<<warm;
        backend.clearTranscript();QVERIFY(backend.messages().isEmpty());backend.acceptEvent(envelope);QTRY_VERIFY_WITH_TIMEOUT(!backend.historyFormatting(),10000);QCOMPARE(rows(),expected);
    }
    void historyFormattingPreservesMixedRetainedRows(){
        StingerBackend backend;QJsonArray messages;
        for(int i=0;i<20;++i)messages.append(QJsonObject{{"role","assistant"},{"content","Discarded **prefix**"}});
        for(int i=0;i<248;++i){
            messages.append(QJsonObject{{"role",i==7?"user":"assistant"},{"content",QString("Tail %1 **bold**").arg(i)}});
            messages.append(QJsonObject{{"role","assistant"},{"content","hidden"},{"hidden",true}});
        }
        messages.append(QJsonObject{{"role","assistant"},{"content",""}});
        messages.append(QJsonObject{{"role","assistant"},{"content","ignored look"},{"lookat",true}});
        messages.append(QJsonObject{{"role","assistant"},{"content","[Summary of the earlier part of this chat, written by you so you can keep going]\nSummary **plain**"},{"summary",true}});
        messages.append(QJsonObject{{"role","tool"},{"tool_name","write_artifact"},{"content","ARTIFACT abcdef123456 v1: Note (markdown)."}});
        QJsonArray images;for(int i=1;i<=4;++i)images.append(QJsonObject{{"url",QString("/api/image/normal/%1-%2").arg(QString(32,'a')).arg(i)}});
        const QJsonObject pictures{{"role","tool"},{"tool_name","generate_image"},{"content",QJsonObject{{"images",images}}}};
        messages.append(pictures);messages.append(pictures); // Duplicate cards must not evict more text.
        backend.acceptEvent({{"type","stinger_event"},{"event",QJsonObject{{"type","history"},{"id","mixed"},{"messages",messages}}}});
        QTRY_VERIFY_WITH_TIMEOUT(!backend.historyFormatting(),10000);
        const auto rows=backend.messages();QCOMPARE(rows.size(),250);
        QCOMPARE(rows.first().toMap().value("body").toString(),QString("Tail 4 **bold**"));
        for(int i=0;i<244;++i){const auto row=rows[i].toMap();const auto body=QString("Tail %1 **bold**").arg(i+4);
            QCOMPARE(row.value("body").toString(),body);QCOMPARE(row.value("kind").toString(),QString("text"));
            QCOMPARE(row.value("formatReply").toBool(),i+4!=7);
            QCOMPARE(row.value("richBody").toString(),i+4==7?QString():ReplyFormat::render(body));
        }
        const auto summary=rows[244].toMap();QCOMPARE(summary.value("kind").toString(),QString("summary"));
        QCOMPARE(summary.value("body").toString(),QString("Summary **plain**"));QVERIFY(summary.value("richBody").toString().isEmpty());
        QCOMPARE(rows[245].toMap().value("artifactPath").toString(),QString("/artifact/abcdef123456/1"));
        for(int i=246;i<250;++i)QCOMPARE(rows[i].toMap().value("kind").toString(),QString("image"));
    }
    void historyFormattingKeepsWindowInteractive(){
        RuntimeFixture fixture;qputenv("STINGER_RUNTIME_URL",fixture.url().toUtf8());
        StingerBackend backend;PrivateController priv;Theme theme(home.path());Translator translator(home.path()+"/language");
        QStringList warnings;QQmlApplicationEngine engine;
        connect(&engine,&QQmlEngine::warnings,this,[&](const QList<QQmlError> &errors){for(const auto &e:errors)warnings<<e.toString();});
        auto *context=engine.rootContext();context->setContextProperty("translator",&translator);context->setContextProperty("paletteBridge",&theme);context->setContextProperty("theme",&theme);context->setContextProperty("backendBridge",&backend);context->setContextProperty("privateBridge",&priv);
        engine.load(QUrl("qrc:/stinger/Main.qml"));QVERIFY(!engine.rootObjects().isEmpty());
        auto *window=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(window);window->resize(620,760);
        QVERIFY(QTest::qWaitForWindowExposed(window));backend.reconnect();QTRY_VERIFY(backend.connected()&&backend.jokerSync()->ready()&&!backend.controls()->working());
        auto *help=window->findChild<QObject*>("shortcutHelpText");QVERIFY(help);
        const auto helpText=help->property("text").toString();QVERIFY(helpText.contains("Stop"));
        for(const auto &unavailable:{"Attach","Dictate","Private"})QVERIFY(!helpText.contains(unavailable));
        QJsonArray messages;for(int i=0;i<400;++i)messages.append(QJsonObject{{"role","assistant"},{"content",QString("## Reply %1\n").arg(i)+QString("Some **bold** and *italic* text.\n").repeated(70)}});
        backend.acceptEvent({{"type","stinger_event"},{"event",QJsonObject{{"type","history"},{"id","shared"},{"messages",messages}}}});
        auto findLast=[&](auto &&self,QQuickItem *root)->QQuickItem*{for(auto *child:root->childItems()){if(child->objectName()=="replyBody"&&child->property("text").toString().startsWith("## Reply 399"))return child;if(auto *found=self(self,child))return found;}return nullptr;};
        QQuickItem *reply=nullptr;QTRY_VERIFY((reply=findLast(findLast,window->contentItem()))!=nullptr);
        QVERIFY(backend.historyFormatting());QPointer<QQuickItem> selectedReply(reply);
        QVERIFY(QMetaObject::invokeMethod(reply,"select",Q_ARG(int,0),Q_ARG(int,12)));
        const auto selected=reply->property("selectedText").toString();QVERIFY(!selected.isEmpty());
        QVERIFY(QMetaObject::invokeMethod(reply,"copy"));QCOMPARE(QGuiApplication::clipboard()->text(),selected);
        auto *composer=item(window->contentItem(),"composer");QVERIFY(composer);composer->forceActiveFocus();
        for(const auto c:QString("Draft while history loads")){QTest::keyClick(window,c.toLatin1());}
        QCOMPARE(composer->property("text").toString(),QString("Draft while history loads"));
        fixture.busy=true;fixture.broadcast({{"type","busy"},{"on",true}});QTRY_VERIFY(backend.busy());
        auto *stop=item(window->contentItem(),"stop");QVERIFY(stop);QVERIFY(stop->isEnabled());QVERIFY(QMetaObject::invokeMethod(stop,"clicked"));
        QTRY_COMPARE(fixture.stops,1);QVERIFY(backend.historyFormatting());
        QTRY_VERIFY_WITH_TIMEOUT(!backend.messages().at(248).toMap().value("richBody").toString().isEmpty(),10000);
        QVERIFY(selectedReply);QCOMPARE(reply->property("selectedText").toString(),selected);
        QVERIFY(QMetaObject::invokeMethod(reply,"copy"));QCOMPARE(QGuiApplication::clipboard()->text(),selected);
        QVERIFY(QMetaObject::invokeMethod(reply,"deselect"));QTRY_VERIFY(!backend.historyFormatting());
        QTRY_VERIFY(reply->property("text").toString().contains("font-weight:"));
        // Keep a reader's row and offset while earlier rows change height.
        backend.clearTranscript();backend.acceptEvent({{"type","stinger_event"},{"event",QJsonObject{{"type","history"},{"id","shared"},{"messages",messages}}}});
        auto *conversation=item(window->contentItem(),"conversation");QVERIFY(conversation);QTest::qWait(30);
        QVERIFY(QMetaObject::invokeMethod(conversation,"positionViewAtIndex",Q_ARG(int,125),Q_ARG(int,0)));
        QVERIFY(QMetaObject::invokeMethod(conversation,"rememberPosition"));const auto key=conversation->property("readingKey").toString();const auto offset=conversation->property("readingOffset").toDouble();QVERIFY(!key.isEmpty());
        QTRY_VERIFY_WITH_TIMEOUT(!backend.historyFormatting(),10000);QTest::qWait(50);
        QVERIFY(QMetaObject::invokeMethod(conversation,"rememberPosition"));QCOMPARE(conversation->property("readingKey").toString(),key);
        QVERIFY(qAbs(conversation->property("readingOffset").toDouble()-offset)<2);
        if(const auto qa=qEnvironmentVariable("STINGER_QA_DIR");!qa.isEmpty()){QDir().mkpath(qa);QVERIFY(window->grabWindow().save(qa+"/incremental-history.png"));}
        backend.clearTranscript();QTest::qWait(30);QVERIFY2(warnings.isEmpty(),qPrintable(warnings.join('\n')));
    }
    void pendingHistoryCancelsAndPreservesSelectedText(){
        StingerBackend backend;
        const auto history=[&](QString id,int count){QJsonArray messages;for(int i=0;i<count;++i)messages.append(QJsonObject{{"role","assistant"},{"content",id+QString(" %1 **bold**").arg(i)}});
            backend.acceptEvent({{"type","stinger_event"},{"event",QJsonObject{{"type","history"},{"id",id},{"messages",messages}}}});};
        history("old",250);const auto selected=backend.messages().last().toMap().value("rowKey").toString();
        backend.protectReplySelection(selected,true);
        QTRY_VERIFY_WITH_TIMEOUT(!backend.messages().at(248).toMap().value("richBody").toString().isEmpty(),10000);
        QVERIFY(backend.historyFormatting());QVERIFY(backend.messages().last().toMap().value("richBody").toString().isEmpty());
        backend.protectReplySelection(selected,false);QTRY_VERIFY(!backend.historyFormatting());
        history("partly loaded",250);
        QTRY_VERIFY(!backend.messages().first().toMap().value("richBody").toString().isEmpty());
        QVERIFY(backend.historyFormatting());history("partly loaded",250); // Pending rows must not be cached as empty HTML.
        QTRY_VERIFY_WITH_TIMEOUT(!backend.historyFormatting(),10000);
        for(const auto &value:backend.messages()){const auto row=value.toMap();QCOMPARE(row.value("richBody").toString(),ReplyFormat::render(row.value("body").toString()));}
        history("discarded",250);history("replacement",1);QTRY_VERIFY(!backend.historyFormatting());
        QCOMPARE(backend.messages().size(),1);QCOMPARE(backend.messages().first().toMap().value("richBody").toString(),ReplyFormat::render("replacement 0 **bold**"));
        history("discarded",250);backend.clearTranscript();QTest::qWait(50);QVERIFY(!backend.historyFormatting());QVERIFY(backend.messages().isEmpty());
        history("discarded",250);history("empty",0);QTest::qWait(50);QVERIFY(!backend.historyFormatting());QVERIFY(backend.messages().isEmpty());
        history("discarded",250);backend.acceptEvent({{"type","stinger_event"},{"event",QJsonObject{{"type","chats"},{"current","other"},{"items",QJsonArray{}}}}});
        QTest::qWait(50);QVERIFY(!backend.historyFormatting());QVERIFY(backend.messages().isEmpty());
        history("suspended",5);backend.setPublicSuppressed(true);QTest::qWait(50);
        for(const auto &value:backend.messages())QVERIFY(value.toMap().value("richBody").toString().isEmpty());
        backend.setPublicSuppressed(false);QTRY_VERIFY(!backend.historyFormatting());
    }
    void oversizedMessageStopsAutomaticReconnect(){
        RuntimeFixture fixture;qputenv("STINGER_RUNTIME_URL",fixture.url().toUtf8());StingerBackend backend;backend.reconnect();
        QTRY_VERIFY(backend.connected());QCOMPARE(fixture.connections,1);
        fixture.peers.first()->sendTextMessage(QString(9*1024*1024,'x'));
        QTRY_VERIFY_WITH_TIMEOUT(backend.status().contains("too large"),5000);QVERIFY(!backend.connected());
        QTest::qWait(1800);QCOMPARE(fixture.connections,1);QVERIFY(backend.status().contains("too large"));
    }
    void lostSendAckDoesNotHideLaterRejection(){
        RuntimeFixture fixture;fixture.dropSendAck=true;qputenv("STINGER_RUNTIME_URL",fixture.url().toUtf8());StingerBackend backend;backend.reconnect();
        QTRY_VERIFY(backend.connected()&&backend.jokerSync()->ready());QTRY_VERIFY(!backend.controls()->working());
        QVERIFY(backend.send("Lost before acceptance"));QTRY_VERIFY(!backend.connected());QTRY_VERIFY_WITH_TIMEOUT(backend.connected(),6000);
        QTRY_VERIFY(backend.canKeepChat());backend.keepInterruptedChat();QVERIFY(!backend.uncertain());
        backend.deleteChat("shared");QTRY_VERIFY(backend.status().contains("Action rejected"));QVERIFY(!backend.chatControlPending());
        fixture.rejectStop=true;QVERIFY(backend.send("An accepted turn"));QTRY_COMPARE(fixture.sends,1);backend.stop();
        QTRY_VERIFY(backend.status().contains("Stop rejected"));QVERIFY(backend.busy());
        fixture.broadcast({{"type","approval"},{"id",42},{"summary","Proposed action"}});QTRY_VERIFY(!backend.approval().isEmpty());backend.approve(false);
        QTRY_VERIFY(backend.status().contains("Action rejected"));
    }
    void tokenFilesAreCheckedWithoutBlocking(){
        const auto original=qgetenv("XDG_STATE_HOME");QTemporaryDir isolated;QVERIFY(isolated.isValid());qputenv("XDG_STATE_HOME",isolated.path().toUtf8());
        const auto dir=isolated.path()+"/stinger";QDir().mkpath(dir);::chmod(QFile::encodeName(dir).constData(),0700);
        const auto lockName=QFile::encodeName(dir+"/runtime.lock"),tokenName=QFile::encodeName(dir+"/runtime.token");
        RuntimeAuth::Descriptor lock{::open(lockName.constData(),O_CREAT|O_RDWR|O_CLOEXEC,0600)};QVERIFY(lock.fd>=0);
        auto writeToken=[&]{QFile f(QString::fromUtf8(tokenName));if(!f.open(QIODevice::WriteOnly))return false;f.write(QByteArray(43,'a'));f.close();return ::chmod(tokenName.constData(),0600)==0;};
        QVERIFY(writeToken());QVERIFY(RuntimeAuth::token().isEmpty());QCOMPARE(::flock(lock.fd,LOCK_EX|LOCK_NB),0);QCOMPARE(RuntimeAuth::token(),QByteArray(43,'a'));
        ::chmod(tokenName.constData(),0644);QVERIFY(RuntimeAuth::token().isEmpty());::unlink(tokenName.constData());
        const auto outside=QFile::encodeName(isolated.path()+"/outside");QFile f(QString::fromUtf8(outside));QVERIFY(f.open(QIODevice::WriteOnly));f.write(QByteArray(43,'a'));f.close();
        QCOMPARE(::symlink(outside.constData(),tokenName.constData()),0);QVERIFY(RuntimeAuth::token().isEmpty());::unlink(tokenName.constData());
        QCOMPARE(::mkfifo(tokenName.constData(),0600),0);QElapsedTimer timer;timer.start();QVERIFY(RuntimeAuth::token().isEmpty());QVERIFY(timer.elapsed()<1000);::unlink(tokenName.constData());
        QVERIFY(writeToken());::chmod(QFile::encodeName(dir).constData(),0755);QVERIFY(RuntimeAuth::token().isEmpty());
        qputenv("XDG_STATE_HOME",original);
    }
    void qmlResourcePolicyRejectsNetworkAndFiles(){
        QTcpServer listener;QVERIFY(listener.listen(QHostAddress::LocalHost,0));LocalQmlNetwork manager;
        for(const auto &url:{QUrl(QString("http://127.0.0.1:%1/pixel").arg(listener.serverPort())),QUrl("file:///etc/hosts")}){
            auto *reply=manager.get(QNetworkRequest(url));QTRY_VERIFY(reply->isFinished());QCOMPARE(reply->error(),QNetworkReply::ContentAccessDenied);reply->deleteLater();
        }
        QVERIFY(!listener.hasPendingConnections());
        auto *resource=manager.get(QNetworkRequest(QUrl("qrc:/stinger/stinger.png")));QTRY_VERIFY(resource->isFinished());QCOMPARE(resource->error(),QNetworkReply::NoError);QVERIFY(resource->bytesAvailable()>0);resource->deleteLater();
    }
    void releaseBlocksLegacyAdaptersAndPrivate(){
        QCOMPARE(RuntimePaths::python(),QString("/usr/bin/python3"));
        QVERIFY(RuntimePaths::taskDatabase().isEmpty());QVERIFY(RuntimePaths::workerState().isEmpty());
        auto requests=RuntimePaths::workerRequests();QCOMPARE(requests.organizationName(),QString("Stinger"));QCOMPARE(requests.applicationName(),QString("disabled-jobs"));
        QVERIFY(RuntimePaths::client().isEmpty());QVERIFY(RuntimePaths::tasks().isEmpty());QVERIFY(RuntimePaths::jobs().isEmpty());
        QSettings settings;const auto before=settings.allKeys();
        StingerBackend backend;backend.addTask("Should never reach personal worker","workspace");backend.refreshTasks();
        backend.jobs()->setAvailable(true);QVERIFY(!backend.jobs()->available());backend.jobs()->refresh();
        QVERIFY(!backend.taskBusy());QVERIFY(!backend.jobs()->busy());
        backend.startPrivate("token","ws://127.0.0.1:47900/ws");QVERIFY(!backend.transportRunning());
        PrivateController priv;QVERIFY(!priv.enabled());priv.unlock("long-enough-password");priv.lock();QVERIFY(!priv.working());QVERIFY(!priv.unlocked());
        settings.sync();QCOMPARE(settings.allKeys(),before);
    }
    void refusedConnectionKeepsUsefulError(){
        QTcpServer unused;QVERIFY(unused.listen(QHostAddress::LocalHost,0));const auto port=unused.serverPort();unused.close();
        qputenv("STINGER_RUNTIME_URL",QString("ws://127.0.0.1:%1/ws").arg(port).toUtf8());
        StingerBackend backend;backend.reconnect();
        QTRY_VERIFY(backend.status().contains("Check that it is installed"));
        QTest::qWait(150);QVERIFY(backend.status().contains("Check that it is installed"));
        QVERIFY(!backend.connected());
    }
    void embeddedFailureWrapsWithoutSqueezingHeader(){
        QTcpServer wrongServer;QVERIFY(wrongServer.listen(QHostAddress::LocalHost,0));
        connect(&wrongServer,&QTcpServer::newConnection,this,[&]{while(wrongServer.hasPendingConnections()){
            auto *peer=wrongServer.nextPendingConnection();connect(peer,&QTcpSocket::readyRead,peer,[peer]{peer->readAll();peer->write("HTTP/1.1 200 OK\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");peer->disconnectFromHost();});connect(peer,&QTcpSocket::disconnected,peer,&QObject::deleteLater);
        }});
        qputenv("STINGER_RUNTIME_URL",QString("ws://127.0.0.1:%1/ws").arg(wrongServer.serverPort()).toUtf8());
        QQmlApplicationEngine engine;QStringList warnings;
        connect(&engine,&QQmlEngine::warnings,this,[&](const QList<QQmlError> &errors){for(const auto &e:errors)warnings<<e.toString();});
        engine.loadData("import QtQuick\nWindow {width:520;height:760;visible:true;Loader {anchors.fill:parent;source: \"HivePanel.qml\"}}",QUrl::fromLocalFile(QString(STINGER_TEST_PANEL)+"/failure-host.qml"));
        QVERIFY2(!engine.rootObjects().isEmpty(),qPrintable(warnings.join('\n')));
        auto *host=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(host);QVERIFY(QTest::qWaitForWindowExposed(host));
        QQuickItem *status=nullptr;QTRY_VERIFY((status=item(host->contentItem(),"connectionStatus")));
        QTRY_VERIFY(status->property("text").toString().contains("Check that it is installed"));
        QTRY_VERIFY(status->property("lineCount").toInt()>1);QVERIFY(!status->property("truncated").toBool());
        auto *title=item(host->contentItem(),"assistantTitle");QVERIFY(title);QVERIFY(title->width()>100);
        QVERIFY(status->y()>=title->height());
        if(const auto qa=qEnvironmentVariable("STINGER_QA_DIR");!qa.isEmpty()){QDir().mkpath(qa);QTest::qWait(50);QVERIFY(host->grabWindow().save(qa+"/helper-failure-520.png"));}
        QVERIFY2(warnings.isEmpty(),qPrintable(warnings.join('\n')));
    }
    void transportFailureRemainsActionable(){
        StingerBackend backend;backend.acceptEvent({{"type","transport_error"},{"reason","Runtime installation is missing"}});
        QCOMPARE(backend.status(),QString("Runtime installation is missing"));
    }
    void helperLockStateExplainsFailureWithoutContactingListener_data(){
        QTest::addColumn<QString>("state");QTest::addColumn<bool>("stopped");
        QTest::newRow("failed-start-left-unlocked-lock")<<QString("unlocked")<<false;
        QTest::newRow("connected-then-stopped")<<QString("connected")<<true;
        QTest::newRow("explicit-retry-after-stop")<<QString("retry")<<false;
        QTest::newRow("held-without-token")<<QString("held")<<false;
        QTest::newRow("missing-lock")<<QString("missing")<<false;
        QTest::newRow("unsafe-lock-permissions")<<QString("unsafe")<<false;
        QTest::newRow("symlink-lock")<<QString("symlink")<<false;
    }
    void helperLockStateExplainsFailureWithoutContactingListener(){
        QFETCH(QString,state);QFETCH(bool,stopped);
        RuntimeFixture fixture;PublicTransport transport;QSignalSpy events(&transport,&PublicTransport::envelope);
        if(state=="connected"||state=="retry"){
            qputenv("STINGER_RUNTIME_URL",fixture.url().toUtf8());
            transport.open(fixture.url(),QString(32,'a'));
            QTRY_VERIFY(!events.isEmpty()&&qvariant_cast<QJsonObject>(events.last()[0]).value("type")=="connected");
            transport.abort();events.clear();
            if(state=="retry")transport.allowHelperStart();
        }
        QTemporaryDir isolated;QVERIFY(isolated.isValid());
        const auto previousState=qgetenv("XDG_STATE_HOME");
        const auto restoreState=qScopeGuard([previousState]{qputenv("XDG_STATE_HOME",previousState);});
        qputenv("XDG_STATE_HOME",isolated.path().toUtf8());
        const auto dir=isolated.path()+"/stinger";QVERIFY(QDir().mkpath(dir));
        QCOMPARE(::chmod(QFile::encodeName(dir).constData(),0700),0);
        const auto lockName=QFile::encodeName(dir+"/runtime.lock");
        RuntimeAuth::Descriptor lock;
        if(state!="missing"){
            lock.fd=::open(lockName.constData(),O_CREAT|O_RDWR|O_CLOEXEC,0600);QVERIFY(lock.fd>=0);
            if(state=="held")QCOMPARE(::flock(lock.fd,LOCK_EX|LOCK_NB),0);
            if(state=="unsafe")QCOMPARE(::fchmod(lock.fd,0644),0);
            if(state=="symlink"){
                const auto moved=QFile::encodeName(dir+"/moved.lock");
                QCOMPARE(::rename(lockName.constData(),moved.constData()),0);
                QCOMPARE(::symlink(moved.constData(),lockName.constData()),0);
            }
        }
        QTcpServer listener;QVERIFY(listener.listen(QHostAddress::LocalHost,0));
        QSignalSpy connections(&listener,&QTcpServer::newConnection);
        const auto url=QString("ws://127.0.0.1:%1/ws").arg(listener.serverPort());
        qputenv("STINGER_RUNTIME_URL",url.toUtf8());
        transport.open(url,QString(32,'a'));QCOMPARE(events.size(),1);
        const auto reason=qvariant_cast<QJsonObject>(events[0][0]).value("reason").toString();
        QCOMPARE(reason.contains("helper program stopped"),stopped);
        QCOMPARE(reason.contains("Only one computer account"),!stopped);
        QVERIFY(reason.contains("Reconnect"));QVERIFY(!transport.running());
        QTest::qWait(100);QCOMPARE(connections.size(),0);
    }
    void missingOwnTokenExplainsAccountLimitWithoutContactingListener(){
        QTemporaryDir otherState;QVERIFY(otherState.isValid());
        const auto previousState=qgetenv("XDG_STATE_HOME");
        const auto restoreState=qScopeGuard([previousState]{qputenv("XDG_STATE_HOME",previousState);});
        qputenv("XDG_STATE_HOME",otherState.path().toUtf8());
        QTcpServer listener;QVERIFY(listener.listen(QHostAddress::LocalHost,0));
        QSignalSpy connections(&listener,&QTcpServer::newConnection);
        qputenv("STINGER_RUNTIME_URL",QString("ws://127.0.0.1:%1/ws").arg(listener.serverPort()).toUtf8());
        StingerBackend backend;backend.reconnect();
        QVERIFY(backend.status().contains("Only one computer account"));QVERIFY(!backend.connected());
        QVERIFY(!backend.send("Must not reach another account"));
        QQmlApplicationEngine engine;QStringList warnings;
        connect(&engine,&QQmlEngine::warnings,this,[&](const QList<QQmlError> &errors){for(const auto &e:errors)warnings<<e.toString();});
        engine.loadData("import QtQuick\nWindow {width:520;height:760;visible:true;Loader {anchors.fill:parent;source: \"HivePanel.qml\"}}",QUrl::fromLocalFile(QString(STINGER_TEST_PANEL)+"/account-failure-host.qml"));
        QVERIFY2(!engine.rootObjects().isEmpty(),qPrintable(warnings.join('\n')));
        auto *host=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(host);QVERIFY(QTest::qWaitForWindowExposed(host));
        QQuickItem *status=nullptr;QTRY_VERIFY((status=item(host->contentItem(),"connectionStatus")));
        QTRY_VERIFY(status->property("text").toString().contains("Only one computer account"));
        QVERIFY(status->property("lineCount").toInt()>1);QVERIFY(!status->property("truncated").toBool());
        QTest::qWait(150);QCOMPARE(connections.size(),0);
        if(const auto qa=qEnvironmentVariable("STINGER_QA_DIR");!qa.isEmpty()){QDir().mkpath(qa);QVERIFY(host->grabWindow().save(qa+"/account-limit-520.png"));}
        QVERIFY2(warnings.isEmpty(),qPrintable(warnings.join('\n')));
    }
    void nonLoopbackRejected(){
        PublicTransport transport;QSignalSpy events(&transport,&PublicTransport::envelope);
        transport.open("ws://example.com:47950/ws",QString(32,'a'));
        QCOMPARE(events.size(),1);QVERIFY(!transport.running());
    }
    void stagedHelperRestart(){
        const auto pidFile=qEnvironmentVariable("STINGER_TEST_HELPER_PID_FILE");
        if(pidFile.isEmpty())QSKIP("Explicit packaged helper restart fixture required");
        qputenv("STINGER_RUNTIME_URL","ws://127.0.0.1:47950/ws");
        auto readPid=[&]{QFile f(pidFile);return f.open(QIODevice::ReadOnly)?f.readAll().trimmed().toLongLong():0;};
        StingerBackend backend;backend.reconnect();QTRY_VERIFY_WITH_TIMEOUT(backend.connected(),10000);
        const auto first=readPid();QVERIFY(first>1);QCOMPARE(::kill(pid_t(first),SIGTERM),0);
        QTRY_VERIFY(!backend.connected());
        QTest::qWait(4000);QVERIFY(!backend.connected());QCOMPARE(readPid(),first);
        backend.reconnect();QTRY_VERIFY_WITH_TIMEOUT(backend.connected(),10000);
        QVERIFY(readPid()>1);QVERIFY(readPid()!=first);QVERIFY(backend.messages().isEmpty());
    }
    void stagedRuntimeSetup(){
        const auto address=qEnvironmentVariable("STINGER_TEST_RUNTIME_URL");
        if(address.isEmpty())QSKIP("Explicit isolated runtime required");
        qputenv("STINGER_RUNTIME_URL",address.toUtf8());
        StingerBackend backend;backend.reconnect();QTRY_VERIFY(backend.connected());
        RuntimeSetup *setup=backend.setup();QSignalSpy loaded(setup,&RuntimeSetup::loaded),saved(setup,&RuntimeSetup::committed);
        setup->refresh("connection");QTRY_COMPARE(loaded.size(),1);QCOMPARE(setup->connection().value("kind").toString(),QString("openai"));
        auto initial=setup->connection();setup->connectServer("openai","not a server");QTRY_VERIFY(!setup->working());QCOMPARE(saved.size(),0);QCOMPARE(setup->connection(),initial);
        setup->refresh("instructions");QTRY_COMPARE(loaded.size(),2);QVERIFY(setup->instructions().isEmpty());
        const QString own="  Exact instructions — α\nKeep this spacing.\n";
        setup->saveInstructions(own);QTRY_COMPARE(saved.size(),1);QCOMPARE(setup->instructions(),own);
        setup->refresh("instructions");QTRY_COMPARE(loaded.size(),4);QCOMPARE(setup->instructions(),own);
        setup->saveInstructions("");QTRY_COMPARE(saved.size(),2);QVERIFY(setup->instructions().isEmpty());
        setup->refresh("tools");QTRY_COMPARE(loaded.size(),6);QVERIFY(!setup->toolsOn());QVERIFY(setup->folders().isEmpty());
        setup->setTools(true);QTRY_COMPARE(saved.size(),3);QVERIFY(setup->toolsOn());
        setup->setTools(false);QTRY_COMPARE(saved.size(),4);QVERIFY(!setup->toolsOn());
    }
    void stagedRuntimeRoundtrip(){
        const auto address=qEnvironmentVariable("STINGER_TEST_RUNTIME_URL");
        if(address.isEmpty())QSKIP("Explicit isolated runtime required");
        qputenv("STINGER_RUNTIME_URL",address.toUtf8());
        StingerBackend first,second;first.reconnect();second.reconnect();
        QTRY_VERIFY(first.connected()&&second.connected());
        QTRY_VERIFY(first.jokerSync()->ready()&&second.jokerSync()->ready());
        QTRY_COMPARE(first.catalog()->state(),QString("ready"));
        QTRY_VERIFY(!first.controls()->working()&&!second.controls()->working());
        QVERIFY(first.chats().isEmpty());QVERIFY(first.messages().isEmpty());
        QVERIFY(first.send("hello"));QTRY_VERIFY_WITH_TIMEOUT(!first.busy(),10000);
        QTRY_COMPARE(first.messages().size(),2);
        QCOMPARE(first.messages().last().toMap().value("body").toString(),QString("Stand-in answer 1: hello"));
        QTRY_COMPARE(second.chats().size(),1);second.openChat(first.currentChat());
        QTRY_COMPARE(second.messages().size(),2);QCOMPARE(second.messages(),first.messages());
        QVERIFY(first.send("answer slowly"));QTRY_VERIFY(second.busy());
        QTRY_VERIFY(!second.liveReply().isEmpty());second.stop();QTRY_VERIFY_WITH_TIMEOUT(!first.busy()&&!second.busy(),10000);
        QTRY_COMPARE(second.messages().size(),first.messages().size());
        QCOMPARE(second.messages(),first.messages());
    }
};
QTEST_MAIN(ReleaseTransportTests)
#include "release_transport_tests.moc"
