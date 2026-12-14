#include "publictransport.h"
#ifdef STINGER_RELEASE
#include "windowtarget.h"
#include "runtimeauth.h"
#include <QJsonDocument>
#include <QJsonParseError>
#include <QNetworkProxy>
#include <QRegularExpression>
#include <QUrlQuery>
#include <QProcess>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

PublicTransport::PublicTransport(QObject *parent)
    :QObject(parent),m_socket(WindowTarget::origin(),QWebSocketProtocol::VersionLatest,this) {
    m_socket.setProxy(QNetworkProxy::NoProxy);
    m_socket.setMaxAllowedIncomingMessageSize(8*1024*1024);
    m_socket.setMaxAllowedIncomingFrameSize(8*1024*1024);
    m_timeout.setSingleShot(true);m_timeout.setInterval(10000);
    connect(&m_timeout,&QTimer::timeout,this,[this]{fail(tr("Stinger’s helper program did not finish loading the conversation. Press Reconnect to try again."));});
    connect(&m_socket,&QWebSocket::errorOccurred,this,[this]{
        if(m_socket.closeCode()==QWebSocketProtocol::CloseCodeTooMuchData){fail(tr("This conversation is too large to load. Automatic reconnection has stopped."),false);return;}
        if(m_socket.error()==QAbstractSocket::ConnectionRefusedError&&startHelper()){fail(tr("Starting Stinger’s helper program…"));return;}
        fail(tr("Stinger could not connect to its helper program. Check that it is installed, then press Reconnect."));
    });
    connect(&m_socket,&QWebSocket::disconnected,this,[this]{
        const auto generation=m_generation;const bool wasReady=m_ready;
        // Qt can emit disconnected before errorOccurred. Let the specific error
        // win, and never let an old connection's callback overwrite a new one.
        QTimer::singleShot(0,this,[this,generation,wasReady]{
            if(generation!=m_generation)return;
            if(m_socket.closeCode()==QWebSocketProtocol::CloseCodeTooMuchData){fail(tr("This conversation is too large to load. Automatic reconnection has stopped."),false);return;}
            if(m_reported||running())return;
            fail(wasReady?tr("Stinger’s helper program stopped. Press Reconnect to start it again."):
                          tr("Stinger could not connect to its helper program. Check that it is installed, then press Reconnect."));
        });
    });
    connect(&m_socket,&QWebSocket::binaryMessageReceived,this,[this]{fail(tr("Stinger’s helper program sent an unreadable response."));});
    connect(&m_socket,&QWebSocket::textMessageReceived,this,[this](const QString &text){
        QJsonParseError error;const auto doc=QJsonDocument::fromJson(text.toUtf8(),&error);
        if(error.error!=QJsonParseError::NoError||!doc.isObject()||!doc.object().value("type").isString()){
            fail(tr("Stinger’s helper program sent an unreadable response."));return;
        }
        const auto event=doc.object();const QString type=event.value("type").toString();
        if(type=="command_rejected"||type=="command_accepted") { emit envelope(event);return; }
        if(type=="chats"){
            if(!event.value("items").isArray()||!event.value("busy").isBool()){
                fail(tr("Stinger’s helper program sent an incomplete chat list."));return;
            }
            m_chats=true;m_busy=event.value("busy").toBool();
        }
        if(type=="history"){
            if(!event.value("messages").isArray()){fail(tr("Stinger’s helper program sent an incomplete conversation."));return;}
            m_history=true;
        }
        if(type=="busy"){
            if(!event.value("on").isBool()){fail(tr("Stinger’s helper program did not confirm whether it is answering."));return;}
            m_busy=event.value("on").toBool();
        }
        emit envelope({{"type",WindowTarget::eventType()},{"event",event}});
        if(!m_ready&&type=="nightshift"){
            if(!m_chats||!m_history){fail(tr("Stinger’s helper program did not finish loading the conversation. Press Reconnect to try again."));return;}
            m_ready=true;m_hasConnected=true;m_timeout.stop();emit envelope({{"type","connected"},{"busy",m_busy}});
        }
    });
}
bool PublicTransport::startHelper(){
    if(m_startAttempted||WindowTarget::websocket()!="ws://127.0.0.1:47950/ws")return false;
    m_startAttempted=true;
    const QString entry=QDir(QCoreApplication::applicationDirPath()).absoluteFilePath("../share/hive/stinger/runtime/run.py");
    if(QFileInfo(entry).isFile()){
        QProcess process;
        QProcessEnvironment environment;environment.insert("PATH","/usr/bin:/bin");
        for(const char *key:{"HOME","XDG_CONFIG_HOME","XDG_DATA_HOME","XDG_STATE_HOME","XDG_CACHE_HOME","XDG_RUNTIME_DIR","LANG","LC_ALL","LC_CTYPE","TZ","DBUS_SESSION_BUS_ADDRESS","CUDA_VISIBLE_DEVICES","STINGER_IDLE_EXIT"})
            if(qEnvironmentVariableIsSet(key))environment.insert(key,qEnvironmentVariable(key));
        const QString runner=qEnvironmentVariableIsSet("INVOCATION_ID")?QStringLiteral("/usr/bin/systemd-run"):QString();
        if(!runner.isEmpty()){
            QStringList args{"--user","--collect","--quiet","--service-type=exec","/usr/bin/env","-i"};
            args<<environment.toStringList()<<"/usr/bin/python3"<<"-I"<<entry;process.setProgram(runner);process.setArguments(args);
        }
        else {process.setProgram("/usr/bin/python3");process.setArguments({"-I",entry});}
        process.setProcessEnvironment(environment);
        process.setWorkingDirectory(QFileInfo(entry).absolutePath());
        QString state=qEnvironmentVariable("XDG_STATE_HOME");if(!QDir::isAbsolutePath(state))state=QDir::homePath()+"/.local/state";
        const QString log=state+"/stinger/window-start.log";QDir().mkpath(QFileInfo(log).absolutePath());QFile::setPermissions(QFileInfo(log).absolutePath(),QFileDevice::ReadOwner|QFileDevice::WriteOwner|QFileDevice::ExeOwner);
        QFile file(log);if(file.open(QIODevice::WriteOnly)){file.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner);file.close();}
        process.setStandardOutputFile(QProcess::nullDevice());process.setStandardErrorFile(log);
        if(process.startDetached())return true;
    }
    return false;
}
PublicTransport::~PublicTransport(){m_socket.disconnect(this);m_timeout.stop();m_socket.abort();}
void PublicTransport::open(const QString &value,const QString &cid){
    if(running())return;
    ++m_generation;
    const QUrl url(value);
    m_ready=false;m_chats=false;m_history=false;m_busy=false;m_reported=false;
    if(url.scheme()!="ws"||url.host()!="127.0.0.1"||url.port()<1||url.path()!="/ws"||
       !url.userInfo().isEmpty()||url.hasQuery()||url.hasFragment()||
       !QRegularExpression("^[a-f0-9]{32}$").match(cid).hasMatch()){
        fail(tr("Stinger must connect to its helper program on this computer."));return;
    }
    QUrl target(url);QUrlQuery query;query.addQueryItem("cid",cid);target.setQuery(query);
    QNetworkRequest request(target);
    bool helperStopped=false;
    if(!RuntimeAuth::apply(request,&helperStopped)){
        fail(startHelper()?tr("Starting Stinger’s helper program…"):
             helperStopped&&m_hasConnected?tr("Stinger’s helper program stopped. Press Reconnect to start it again."):
             tr("Stinger could not verify its helper program. Only one computer account can use Stinger at a time. If another account is using it, its helper must stop before this account can connect. Otherwise, check the installation, then press Reconnect."));return;
    }
    m_timeout.start();m_socket.open(request);
}
void PublicTransport::send(const QJsonObject &command){
    if(!m_ready||m_socket.state()!=QAbstractSocket::ConnectedState){
        emit envelope({{"type","command_rejected"},{"reason",tr("Stinger is still reconnecting. Your message was not sent.")},{"cid_cmd",command.value("cid_cmd")}});return;
    }
    // Never queue for a later connection and never retry a mutation.
    if(m_socket.sendTextMessage(QString::fromUtf8(QJsonDocument(command).toJson(QJsonDocument::Compact)))<0)
        fail(tr("Stinger’s helper program did not confirm delivery. Check the conversation before sending again."));
}
void PublicTransport::fail(const QString &reason,bool retryable){
    if(m_reported&&retryable)return;
    m_reported=true;m_ready=false;m_timeout.stop();m_socket.abort();
    emit envelope({{"type","transport_error"},{"reason",reason},{"retryable",retryable}});
}
void PublicTransport::abort(){++m_generation;m_reported=true;m_ready=false;m_timeout.stop();m_socket.abort();}
#endif
