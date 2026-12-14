#include "windowtarget.h"
#include "runtimepaths.h"
#include "backend.h"
#include <QDateTime>
#include "replyformat.h"
#include "privacyguard.h"
#include <QJsonDocument>
#include <QJsonArray>
#include <QSettings>
#include <QUuid>
#include <QDir>
#include <QFileInfo>
#include <QCryptographicHash>
#include <QNetworkProxy>
#include <QDesktopServices>
#include <QRegularExpression>
#include <cmath>

StingerBackend::StingerBackend(QObject *parent):QObject(parent),m_status(tr("Not connected")) {
    m_historyFormatTimer.setSingleShot(true);m_historyFormatTimer.setInterval(1);
    connect(&m_historyFormatTimer,&QTimer::timeout,this,&StingerBackend::formatHistoryRow);
#ifdef STINGER_RELEASE
    connect(&m_transport,&PublicTransport::envelope,this,&StingerBackend::acceptEvent);
#endif
    QUrl imageOrigin(m_websocket);
    if(imageOrigin.scheme()=="ws" && imageOrigin.host()=="127.0.0.1" && imageOrigin.port()>0 && imageOrigin.path()=="/ws" && imageOrigin.userInfo().isEmpty() && !imageOrigin.hasQuery() && !imageOrigin.hasFragment()){
        imageOrigin.setScheme("http");imageOrigin.setPath({});m_imageOrigin=imageOrigin.toString();
    }
    m_reconnectTimer.setSingleShot(true);
    connect(&m_reconnectTimer,&QTimer::timeout,this,[this]{
        if(!canAutoReconnect())return;
        m_reconnectDelay=std::min(m_reconnectDelay*2,30000);
        if(m_restoreChat.isEmpty())m_restoreChat=m_currentChat;
        startConnection();
    });
    connect(this,&StingerBackend::changed,this,&StingerBackend::scheduleReconnect);
    connect(&m_app,&AppControls::changed,this,&StingerBackend::scheduleReconnect);
    connect(&m_controls,&PublicControls::changed,this,&StingerBackend::scheduleReconnect);
    m_sessionTimeout.setSingleShot(true);m_sessionTimeout.setInterval(15000);
    connect(&m_sessionTimeout,&QTimer::timeout,this,[this]{
        if(!m_sessionAction.isEmpty()||m_chatControlPending||m_app.pendingMutation())m_uncertain=true;
        m_sessionAction.clear();m_sessionKnown=false;m_connected=false;
        if(m_process.state()!=QProcess::NotRunning)m_process.kill();
#ifdef STINGER_RELEASE
        m_transport.abort();
#endif
        m_status=tr("The assistant did not confirm the change. Reconnect to check; nothing was resent.");emit changed();
    });
    m_imageNetwork.setProxy(QNetworkProxy::NoProxy);
    connect(this,&StingerBackend::changed,this,[this]{m_controls.setAvailable(!m_private&&!m_publicSuppressed&&m_connected&&!m_busy&&!m_uncertain&&!m_chatControlPending&&m_sessionAction.isEmpty());m_video.setAvailable(!m_private&&!m_publicSuppressed);if(m_modelProbePending&&!m_private&&!m_publicSuppressed&&m_connected&&!m_busy&&!m_uncertain){m_modelProbePending=false;QTimer::singleShot(0,&m_controls,&PublicControls::refreshModels);}});
    connect(this,&StingerBackend::changed,this,[this]{m_setup.setAvailable(WindowTarget::release()&&m_connected&&!m_busy&&!m_uncertain&&!m_private&&!m_publicSuppressed);});
    connect(&m_setup,&RuntimeSetup::committed,this,[this](const QString &section){m_catalog.refresh();if(section=="connection")m_controls.refreshModels();});
    m_jobs.setAvailable(true);
    connect(this,&StingerBackend::changed,this,[this]{m_app.setJokerAllowed(jokerMode());m_pranks.setAvailable(jokerMode()&&!m_private&&!m_publicSuppressed);m_jokerSound.setAvailable(jokerMode()&&!m_private&&!m_publicSuppressed);m_joker.setAvailable(supports("gags")&&jokerMode()&&featuresAvailable()&&!m_private&&!m_publicSuppressed&&m_connected&&!m_uncertain);m_soundboard.setAvailable(supports("soundboard")&&jokerMode()&&featuresAvailable()&&!m_private&&!m_publicSuppressed&&m_connected&&!m_uncertain);});
    connect(this,&StingerBackend::changed,this,[this]{m_jokerSync.update(m_cid,m_connected&&!m_private&&!m_publicSuppressed,jokerMode());});
    connect(&m_jokerSync,&JokerSync::changed,this,&StingerBackend::changed);
    m_pranks.setAvailable(jokerMode());m_app.setJokerAllowed(jokerMode());m_jokerSound.setAvailable(jokerMode());
    connect(this,&StingerBackend::changed,this,[this]{m_writing.setAvailable(supports("writing")&&!m_private&&!m_publicSuppressed&&m_connected&&!m_busy&&!m_uncertain);});
    connect(this,&StingerBackend::changed,this,[this]{m_app.setAvailable(featuresAvailable()&&!m_private&&!m_publicSuppressed&&m_connected&&!m_uncertain);});
    connect(&m_controls,&PublicControls::changed,this,&StingerBackend::mediaSourcesChanged);
    connect(this,&StingerBackend::changed,this,&StingerBackend::mediaSourcesChanged);
    connect(&m_app,&AppControls::reset,this,[this]{if(!m_mediaRow.isEmpty()){m_mediaRow.clear();m_uncertain=true;}});
    connect(&m_app,&AppControls::mediaFinished,this,[this](bool ok,const QString &text,bool uncertain){
        int pos=m_messages.indexOfKey(m_mediaRow);
        if(pos>=0){auto row=m_messages.at(pos).toMap();row["role"]=ok?tr("You"):tr("Notice");row["body"]=text;m_messages.replace(pos,row);}
        m_mediaRow.clear();if(uncertain)m_uncertain=true;if(!ok&&!uncertain)m_busy=false;
        emit changed();
    });
    connect(this,&StingerBackend::changed,this,[this]{
        const bool on=!m_private&&!m_publicSuppressed&&m_connected&&!m_uncertain;
        if(m_catalog.setAvailable(on)&&on&&(m_personalService||WindowTarget::release()))QTimer::singleShot(0,&m_catalog,&CapabilityCatalog::refresh);
    });
    connect(&m_app,&AppControls::skillsCommitted,this,[this]{QTimer::singleShot(0,&m_catalog,&CapabilityCatalog::refresh);});
    connect(&m_catalog,&CapabilityCatalog::changed,this,&StingerBackend::changed);
    connect(&m_app,&AppControls::settingsLoaded,this,[this]{
        for(const auto &group:m_app.groups())for(const auto &field:group.toMap().value("fields").toList()){
            const auto f=field.toMap();if(f.value("key")=="name")m_catalog.setAssistantName(f.value("value").toString());
        }
    });
    connect(&m_controls,&PublicControls::changed,this,[this]{
        const bool changed=m_catalog.modelChanged(m_controls.currentModel(),m_controls.switching());
        if(changed&&(m_personalService||WindowTarget::release())&&m_connected&&!m_private&&!m_publicSuppressed&&!m_uncertain&&!m_controls.switching())QTimer::singleShot(0,&m_catalog,&CapabilityCatalog::refresh);
    });
    connect(this,&StingerBackend::changed,this,[this]{m_jobs.setAvailable(supports("tasks")&&!m_private&&!m_publicSuppressed);});
    connect(&m_jobs,&JobControls::replied,this,&StingerBackend::refreshTasks);
    m_taskTimeout.setSingleShot(true);m_taskTimeout.setInterval(10000);
    connect(&m_taskTimeout,&QTimer::timeout,this,[this]{m_taskProcess.kill();});
    m_refreshDebounce.setSingleShot(true);m_refreshDebounce.setInterval(250);
    connect(&m_refreshDebounce,&QTimer::timeout,this,&StingerBackend::refreshTasks);
    connect(&m_taskWatcher,&QFileSystemWatcher::directoryChanged,this,[this]{m_refreshDebounce.start();});
    connect(&m_taskWatcher,&QFileSystemWatcher::fileChanged,this,[this]{m_refreshDebounce.start();});
    connect(&m_taskProcess,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this](int code,QProcess::ExitStatus){
        m_taskTimeout.stop();
        auto data=m_taskProcess.readAllStandardOutput();m_taskProcess.readAllStandardError();
        QJsonParseError error;auto doc=QJsonDocument::fromJson(data,&error);
        if(code!=0 || error.error!=QJsonParseError::NoError || !doc.isObject())
            m_taskStatus=doc.isObject()&&!doc.object().value("error").toString().isEmpty()?doc.object().value("error").toString().left(500):tr("Task update failed. Refresh before trying again.");
        else {
            const auto obj=doc.object();
            if(obj.contains("report")) {
                m_report=obj.value("integrity").toString()+"\n\n"+obj.value("outputs").toString()+"\n\n"+obj.value("report").toString();
                m_hasOutputFolder=obj.value("has_output_folder").toBool();m_taskStatus=tr("Task report loaded");emit changed();return;
            }
            if(obj.contains("output_folder")) {
                const QString path=obj.value("output_folder").toString();
                // The adapter rechecks journal evidence and derives this directory;
                // never open a path copied from the assistant's answer or execute an artifact.
                const QFileInfo folder(path);
                m_taskStatus=folder.isAbsolute()&&folder.isDir()&&!folder.isSymLink()&&QDesktopServices::openUrl(QUrl::fromLocalFile(path))
                    ?tr("Output folder opened"):tr("Could not open the output folder");
                emit changed();return;
            }
            m_tasks=obj.value("tasks").toArray().toVariantList();
            static const QRegularExpression prefix("^Follow-up to task [0-9a-f]{32}:\\s*");
            for(auto &value:m_tasks){auto row=value.toMap();auto text=row.value("instruction").toString();text.remove(prefix);row["instruction"]=text;value=row;}
            m_taskModel.syncById(obj.value("jobs").toArray().toVariantList());
            m_taskStatus=obj.contains("accepted")?tr("Task saved. It will run when the worker is available."):tr("Task list updated");
            if(obj.contains("jobs_error"))m_taskStatus=obj.value("jobs_error").toString().left(500);
            if(obj.contains("accepted")){QSettings settings;settings.remove(submissionSetting());settings.sync();m_taskKey.clear();m_taskInstruction.clear();m_taskScope.clear();emit taskSaved();}
        }
        const QString db=RuntimePaths::taskDatabase();
        const QString dir=QFileInfo(db).absolutePath();
        for(const auto &path:QStringList{dir,db,db+"-wal"})
            if(QFileInfo::exists(path)&&!m_taskWatcher.files().contains(path)&&!m_taskWatcher.directories().contains(path))m_taskWatcher.addPath(path);
        emit changed();
    });
    connect(&m_taskProcess,&QProcess::errorOccurred,this,[this]{m_taskStatus=tr("Task connection unavailable");emit changed();});
    connect(this,&StingerBackend::command,this,&StingerBackend::transmit);
    connect(&m_process,&QProcess::readyReadStandardOutput,this,[this]{
        m_buffer+=m_process.readAllStandardOutput();
        if(m_buffer.size()>32*1024*1024) { m_process.kill(); return; }
        int end;
        while((end=m_buffer.indexOf('\n'))>=0) {
            const auto line=m_buffer.left(end); m_buffer.remove(0,end+1);
            QJsonParseError error;
            auto doc=QJsonDocument::fromJson(line,&error);
            if(error.error!=QJsonParseError::NoError || !doc.isObject()) {
                m_status=tr("Invalid connection response"); m_process.kill(); emit changed(); return;
            }
            acceptEvent(doc.object());
        }
    });
    connect(&m_process,&QProcess::readyReadStandardError,this,[this]{m_process.readAllStandardError();});
    connect(&m_process,&QProcess::errorOccurred,this,[this](QProcess::ProcessError){
        m_controls.stopSpeech();rememberInterruptedChat();
        if(!m_sessionAction.isEmpty()||m_chatControlPending||m_app.pendingMutation())m_uncertain=true;
        clearSessionState();setLiveReply({});m_gpuWait.clear();m_chatControlPending=false;m_connected=false; m_uncertain=m_uncertain||m_busy;
        m_status=tr("Connection unavailable. Your work was not resent."); emit changed();
    });
    connect(&m_process,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this]{
        m_controls.stopSpeech();rememberInterruptedChat();
        if(!m_sessionAction.isEmpty()||m_chatControlPending||m_app.pendingMutation())m_uncertain=true;
        clearSessionState();setLiveReply({});m_gpuWait.clear();m_chatControlPending=false;m_connected=false; m_uncertain=m_uncertain||m_busy; m_approval.clear();m_approvalId=-1;
        m_status=tr("Disconnected. Reconnect to check the assistant before sending again."); emit changed();
    });
}
StingerBackend::~StingerBackend(){
    cancelHistoryFormatting();
    // QProcess can emit finished during its destructor, after our strings have
    // been destroyed. Detach callbacks before member teardown.
#ifdef STINGER_RELEASE
    m_transport.disconnect(this);m_transport.abort();
#endif
    cancelPictureLoads();
    m_reconnectTimer.stop();m_sessionTimeout.stop();m_taskTimeout.stop();m_refreshDebounce.stop();
    m_taskProcess.disconnect(this);m_process.disconnect(this);
    m_taskWatcher.disconnect(this);
    m_taskProcess.kill();m_process.closeWriteChannel();m_process.kill();
    m_taskProcess.waitForFinished(1000);m_process.waitForFinished(1000);
}

void StingerBackend::reconnect(){
    if(m_private||m_publicSuppressed||transportRunning())return;
#ifdef STINGER_RELEASE
    m_transport.allowHelperStart();
#endif
    m_restoreChat=m_interruptedChat.isEmpty()?m_currentChat:m_interruptedChat;
    m_reconnectEnabled=true;m_reconnectTimer.stop();m_reconnectDelay=1000;
    startConnection();
}
bool StingerBackend::canAutoReconnect() const {
    return m_reconnectEnabled&&!m_private&&!m_publicSuppressed&&!m_connected&&((!m_busy&&!m_uncertain)||!m_interruptedChat.isEmpty())&&!m_chatControlPending&&m_sessionAction.isEmpty()&&!m_app.working()&&!m_controls.working()&&!m_controls.recording()&&!transportRunning();
}
void StingerBackend::scheduleReconnect(){
    // Reconnect idle or interrupted public chats to read their state. Never replay work.
    if(!canAutoReconnect()){m_reconnectTimer.stop();return;}
    if(!m_reconnectTimer.isActive())m_reconnectTimer.start(m_reconnectDelay);
}
void StingerBackend::startConnection(){
    if(m_private||m_publicSuppressed||transportRunning())return;
    if(m_browserUrl.isEmpty() || (!WindowTarget::release()&&!QFileInfo(RuntimePaths::client()).isFile())){
        m_reconnectEnabled=false;
        m_status=tr("Stinger’s helper connection is not configured. Check the installation before connecting.");
        emit changed();return;
    }
    if(m_cid.isEmpty() && WindowTarget::release())m_cid=QUuid::createUuid().toString(QUuid::Id128);
    if(m_cid.isEmpty()) {
        QSettings settings;
        const QString key="publicConnectionId/"+QString::fromLatin1(QCryptographicHash::hash(m_websocket.toUtf8(),QCryptographicHash::Sha256).toHex());
        m_cid=settings.value(key).toString();
        if(m_cid.isEmpty()) {m_cid=QUuid::createUuid().toString(QUuid::Id128); settings.setValue(key,m_cid);}
    }
    m_buffer.clear();m_status=tr("Connecting to the assistant…");
#ifdef STINGER_RELEASE
    m_transport.open(m_websocket,m_cid);
#else
    m_process.start(RuntimePaths::python(),{
        "-u",RuntimePaths::client(),"--cid",m_cid,"--url",m_websocket});
#endif
    emit changed();
}
void StingerBackend::transmit(const QJsonObject &value){
#ifdef STINGER_RELEASE
    if(!m_private){
        auto command=value;
        if(command.value("type")!="open")command["cid_cmd"]=QUuid::createUuid().toString(QUuid::Id128);
        if(command.value("type")=="send"||command.value("type")=="stop")command["chat_id"]=m_currentChat;
        if(command.value("type")=="send")m_pendingCommand=command.value("cid_cmd").toString();
        m_transport.send(command);return;
    }
#endif
    if(m_process.state()==QProcess::Running)
        m_process.write(QJsonDocument(value).toJson(QJsonDocument::Compact)+'\n');
}
QString StingerBackend::formatReply(const QString &body){
    const auto paths=loadedPicturePaths();
    if(WindowTarget::release()&&paths.isEmpty()){
        const auto found=m_historyReplies.constFind(body);
        if(found!=m_historyReplies.cend())return *found;
    }
    return ReplyFormat::render(body,paths);
}
void StingerBackend::cancelHistoryFormatting(){
    m_historyFormatTimer.stop();m_historyFormatQueue.clear();m_selectedReplies.clear();
}
void StingerBackend::protectReplySelection(const QString &key,bool selected){
    if(selected){if(m_historyFormatQueue.contains(key))m_selectedReplies.insert(key);}
    else {m_selectedReplies.remove(key);if(!m_historyFormatQueue.isEmpty()&&!m_publicSuppressed)m_historyFormatTimer.start();}
}
void StingerBackend::formatHistoryRow(){
    if(m_private||m_publicSuppressed)return;
    // One bounded reply per event-loop turn. Keys prevent work for an old
    // snapshot from updating a replacement chat or a row evicted by new output.
    const int count=m_historyFormatQueue.size();
    for(int n=0;n<count;++n){
        const auto key=m_historyFormatQueue.dequeue();const int i=m_messages.indexOfKey(key);
        if(i<0){m_selectedReplies.remove(key);continue;}
        if(m_selectedReplies.contains(key)){m_historyFormatQueue.enqueue(key);continue;}
        auto row=m_messages.at(i).toMap();
        row["richBody"]=ReplyFormat::render(row.value("body").toString(),loadedPicturePaths());
        row.remove("formatPending");m_messages.replace(i,row);
        if(!m_historyFormatQueue.isEmpty())m_historyFormatTimer.start();
        return;
    }
    // All remaining rows are selected. Resume only when selection is released.
}
void StingerBackend::append(const QString &role,const QString &text,bool summary){
    if(text.isEmpty())return;
    const auto body=text.left(200000);
    const bool formatted=!summary&&!m_private&&role==tr("Assistant");
    m_messages.append(QVariantMap{{"role",role},{"kind",summary?"summary":"text"},{"body",body},{"formatReply",formatted},
        {"richBody",formatted&&!m_deferHistoryFormatting?formatReply(body):QString()}});
    while(m_messages.size()>250)m_messages.removeFirst();
    refreshReplyPictures();
}
void StingerBackend::setLiveReply(const QString &text){
    const auto bounded=text.left(200000);
    if(m_liveReply==bounded)return;
    m_liveReply=bounded;emit liveReplyChanged();
}
void StingerBackend::setPublicSuppressed(bool suppressed){
    m_publicSuppressed=suppressed;
    if(suppressed){m_restoreChat.clear();if(!m_sessionAction.isEmpty()||m_chatControlPending||m_app.pendingMutation())m_uncertain=true;clearSessionState();cancelLink();setLiveReply({});m_controls.suspend();cancelPictureLoads();}
    else {restoreSelectedChat();if(!m_historyFormatQueue.isEmpty())m_historyFormatTimer.start();}
    if(suppressed)m_historyFormatTimer.stop();
    emit changed();
}
bool StingerBackend::send(const QString &text){
    const auto files=m_private?QStringList():m_controls.fileIds();
    if(m_publicSuppressed||!m_jokerSync.ready()||!m_connected||m_busy||m_uncertain||m_chatControlPending||!m_sessionAction.isEmpty()||m_app.working()||m_writing.busy()||m_controls.working()||m_controls.recording()||(text.trimmed().isEmpty()&&files.isEmpty())||text.size()>20000)return false;
    m_controls.stopSpeech();
    QJsonObject value{{"type","send"},{"text",text}};
    QString display=text;
    if(!files.isEmpty()){
        value.insert("files",QJsonArray::fromStringList(files));
        QStringList names;for(const auto &file:m_controls.files())names.append(file.toMap().value("name").toString());
        display+= "\n"+tr("Attachments: %1").arg(names.join(", "));
    }
    m_lastSendChat=m_currentChat;m_lastSendText=text;m_lastSendOccurrences=m_userTexts.count(text.trimmed());if(!WindowTarget::release())m_userTexts.append(text.trimmed());m_pendingSend=true;
    m_busy=true;m_status=tr("Sending…");if(!WindowTarget::release())append(tr("You"),display);emit changed();
    emit command(value);m_controls.clearFiles();return true;
}
void StingerBackend::stop(){
    if(!m_connected||!m_busy)return;
    if(m_sessionAction=="compact"&&m_gpuWait.isEmpty())return;
    m_status=tr("Stop requested; waiting for the assistant");emit changed();emit command(QJsonObject{{"type","stop"}});
}
void StingerBackend::approve(bool ok){
    if(!m_connected||m_approvalId<0)return;
    const int id=m_approvalId;m_approvalId=-1;m_approval.clear();emit changed();
    emit command(QJsonObject{{"type","approve"},{"id",id},{"ok",ok}});
}
void StingerBackend::acceptEvent(const QJsonObject &envelope){
    const QString kind=envelope.value("type").toString();
    if(kind=="connected") {m_pendingCommand.clear();m_jokerSync.update(m_cid,false,jokerMode());m_reconnectTimer.stop();m_reconnectDelay=1000;m_modelProbePending=(m_personalService||WindowTarget::release())&&!m_private;m_busy=envelope.value("busy").toBool();m_connected=true;m_status=m_uncertain?tr("Previous outcome is uncertain. Review the interrupted chat."):m_busy?tr("The assistant is working"):tr("Ready");
        // The helper emits connected only after the complete initial snapshot.
        // A restarted server may have forgotten this connection's selected chat.
        // Restore only a listed, idle public chat, once; never replay its message.
        m_confirmedBusy=m_busy;restoreSelectedChat();
    }
    else if(kind=="private_ended") {
        if(!m_private||!m_privateEnding)return;
        const bool confirmed=envelope.value("stopped").toBool()&&envelope.value("wiped").toBool();
        setLiveReply({});m_uncertain=!confirmed;
        if(confirmed)m_busy=false;
        m_approval.clear();m_approvalId=-1;
    }
    else if(kind=="disconnected"||kind=="transport_error") {
        m_controls.stopSpeech();rememberInterruptedChat();m_pendingCommand.clear();
        if(envelope.value("retryable").isBool()&&!envelope.value("retryable").toBool()){m_reconnectEnabled=false;m_reconnectTimer.stop();}
        if(!m_sessionAction.isEmpty()||m_chatControlPending||m_app.pendingMutation())m_uncertain=true;
        clearSessionState();setLiveReply({});m_gpuWait.clear();m_chatControlPending=false;m_connected=false;m_uncertain=m_uncertain||m_busy||envelope.value("outcome_uncertain").toBool();
        m_approvalId=-1;m_approval.clear();m_status=WindowTarget::release()&&!envelope.value("reason").toString().isEmpty()?envelope.value("reason").toString():tr("Disconnected. Your work was not resent.");
    } else if(kind=="command_accepted") {
        if(WindowTarget::release()&&!m_pendingCommand.isEmpty()&&envelope.value("cid_cmd").toString()==m_pendingCommand){m_pendingSend=false;m_pendingCommand.clear();}
    } else if(kind=="command_rejected") {
        // Only undo our optimistic Send state, never a confirmed running turn.
        if(m_pendingSend&&(!WindowTarget::release()||envelope.value("cid_cmd").toString()==m_pendingCommand)){m_pendingSend=false;m_pendingCommand.clear();m_busy=m_confirmedBusy;if(!WindowTarget::release()&&!m_userTexts.isEmpty())m_userTexts.removeLast();emit recoverDraft(m_lastSendText);}
        m_sessionTimeout.stop();m_sessionAction.clear();m_chatControlPending=false;m_status=tr("The assistant rejected the action: %1").arg(envelope.value("reason").toString());
    }
    else if(kind==WindowTarget::eventType()) {
        const auto e=envelope.value("event").toObject();const auto type=e.value("type").toString();
        if(type=="reply_live"){
            const auto state=e.value("state").toString();
            if(state=="writing"){
                if(!m_publicSuppressed&&!m_private)setLiveReply(e.value("text").toString());
                return; // Do not invalidate messages or rebuild their QML delegates.
            }
            if(state=="dropped"){setLiveReply({});return;}
            if(state=="kept"){
                setLiveReply({});append(tr("Assistant"),e.value("text").toString());emit changed();
            }
            return;
        }
        if(type=="chats") {
            if(e["busy"].isBool())m_confirmedBusy=e["busy"].toBool();
            if(!m_private&&!m_publicSuppressed){
                m_sessionKnown=e["think"].isBool()&&e["auto"].isBool();
                m_thinking=e["think"].toBool();m_autoContinue=e["auto"].toBool();
                if(m_sessionKnown&&(m_sessionAction=="think"||m_sessionAction=="auto")){
                    m_sessionTimeout.stop();m_sessionAction.clear();m_status=tr("Chat options confirmed");
                }
                if(m_contextChat!=e["current"].toString()){m_contextPercent=-1;m_contextInfo.clear();}
                m_contextChat=e["current"].toString();
            }
            if(m_chatControlPending)m_status=tr("Chat list updated");
            m_chatControlPending=false;m_projects.clear();for(const auto &v:e.value("projects").toArray())if(v.isString())m_projects.append(v.toString());m_project=e.value("project").toString();m_gpuWait=e.value("gpu_wait").toString();m_chats=e.value("items").toArray().toVariantList();m_chatModel.syncById(m_chats);const auto next=e.value("current").toString();if(m_currentChat!=next)setLiveReply({});if(m_currentChat!=next){cancelHistoryFormatting();m_controls.stopSpeech();cancelPictureLoads();m_video.close();m_messages.clear();m_activity.clear();m_liveThought.clear();m_compactionNotice.clear();m_userTexts.clear();}m_currentChat=next;if(e.value("model").isString())m_controls.observeModel(e.value("model").toString());}
        else if(type=="context") {
            if(!m_private&&!m_publicSuppressed){const auto v=e["pct"];double pct=v.toDouble(-1);m_contextPercent=v.isDouble()&&std::isfinite(pct)&&pct>=0&&pct<=100?pct:-1;
                m_contextInfo.clear();for(const auto &key:{"tokens","limit","window"}){const auto n=e[key];if(n.isDouble()&&std::isfinite(n.toDouble())&&n.toDouble()>=0&&n.toDouble()<=100000000)m_contextInfo[key]=n.toInt();}}
        }
        else if(type=="compacted") {if(!m_private&&!m_publicSuppressed){m_compactionNotice=e.value("message").toString().left(2000);addActivity(m_compactionNotice);m_contextInfo.remove("tokens");for(const auto &key:{"tokens","limit"}){const auto n=e[key];if(n.isDouble()&&n.toDouble()>=0&&n.toDouble()<=100000000)m_contextInfo[key]=n.toInt();}const auto after=e.value("after");if(after.isDouble()&&after.toDouble()>=0&&after.toDouble()<=100)m_contextPercent=after.toDouble();}}
        else if(type=="compact") {
            if(!m_private&&!m_publicSuppressed){
                const auto state=e["state"].toString();
                if(state=="started"){m_sessionTimeout.stop();m_sessionAction="compact";}
                else if(state=="done"||state=="nothing"||state=="error"){
                    m_sessionTimeout.stop();m_sessionAction.clear();m_compactResult=e["message"].toString().left(2000);m_compactionNotice=m_compactResult;
                    const auto pct=e["pct"];if(pct.isDouble()&&pct.toDouble()>=0&&pct.toDouble()<=100)m_contextPercent=pct.toDouble();
                }
                if(e["message"].isString())m_status=e["message"].toString().left(2000);
            }
        }
        else if(type=="busy") {
            if(!WindowTarget::release())m_pendingSend=false;
            m_busy=e.value("on").toBool();
            m_confirmedBusy=m_busy;
            if(m_busy){m_compactResult.clear();m_activity.clear();m_liveThought.clear();m_activityUpdated=QDateTime::currentMSecsSinceEpoch();}
            m_status=m_busy?tr("The assistant is working"):m_uncertain?tr("Previous outcome is uncertain. Review the interrupted chat."):tr("Ready");
            if(!m_busy){if(!m_liveThought.isEmpty()){addActivity(m_liveThought);m_liveThought.clear();}if(!m_compactResult.isEmpty())m_status=m_compactResult;m_gpuWait.clear();setLiveReply({});m_approvalId=-1;m_approval.clear();}
            if(!m_busy)restoreSelectedChat();
        } else if(type=="answer") {
            m_pendingSend=false;setLiveReply({});append(tr("Assistant"),e.value("text").toString());
            if(!m_interruptedChat.isEmpty()&&m_recoveryHistoryReady&&m_recoveryMessagePresent&&m_currentChat==m_interruptedChat&&m_lastSendChat==m_interruptedChat){
                clearRecovery();m_status=m_busy?tr("The assistant is working"):tr("Ready");
            }
            if(m_interruptedChat.isEmpty())m_uncertain=false;
            if(!m_private&&!m_publicSuppressed)m_controls.readNewAnswer(e.value("text").toString());
        }
        else if(type=="gpu_wait") {m_gpuWait=e.value("on").toBool()?e.value("reason").toString().left(2000):QString();}
        else if(type=="artifact") {appendArtifact(e);}
        else if(type=="video") {appendVideo(e);}
        else if(type=="image") {appendImages(e);}
        else if(type=="sound"||type=="gag") {appendPrank(e,type=="sound");}
        else if(type=="notify") {m_status=e.value("text").toString().left(2000);}
        else if(type=="error") {append(tr("Notice"),e.value("text").toString());}
        else if(type=="approval") {m_approvalId=e.value("id").toInt(-1);m_approval=e.value("summary").toString();}
        else if(type=="approval_resolved") {
            if(e.value("id").isDouble()&&e.value("id").toDouble()==m_approvalId){m_approvalId=-1;m_approval.clear();}
        }
        else if(type=="thought_live") {if(!m_private&&!m_publicSuppressed){m_liveThought=e.value("text").toString().right(20000);m_activityUpdated=QDateTime::currentMSecsSinceEpoch();}}
        else if(type=="thought") {addActivity(e.value("text").toString());m_liveThought.clear();}
        else if(type=="tool") {m_status=tr("Working: %1").arg(m_catalog.toolTitle(e.value("name").toString()));addActivity(m_status);append(tr("Activity"),m_status);}
        else if(type=="status") {m_status=e.value("state").toString();}
        else if(type=="history") {
            cancelHistoryFormatting();
            // Reuse only current public rows, not a growing transcript cache. Qt
            // shares the QString storage until this snapshot finishes.
            m_historyReplies.clear();
            if(WindowTarget::release()&&!m_private&&loadedPicturePaths().isEmpty()){
                for(const auto &value:m_messages){const auto row=value.toMap();
                    if(row.value("formatReply").toBool()&&!row.value("formatPending").toBool())m_historyReplies.insert(row.value("body").toString(),row.value("richBody").toString());}
            }
            m_userTexts.clear();
            for(const auto &v:e.value("messages").toArray()){
                const auto msg=v.toObject();if(msg["role"]=="user"&&!msg["hidden"].toBool()&&!msg["summary"].toBool())m_userTexts.append((msg.value("display").isString()?msg["display"].toString():msg["content"].toString()).trimmed());
            }
            if(!m_interruptedChat.isEmpty()&&e["id"].toString()==m_interruptedChat){m_recoveryHistoryReady=true;m_recoveryOpening=false;m_recoveryMessagePresent=m_userTexts.count(m_lastSendText.trimmed())>m_lastSendOccurrences;}
            m_contextPercent=-1;m_contextInfo.clear();m_contextChat=e["id"].toString();
            // Build the same bounded transcript, including media deduplication,
            // before spending time formatting replies that may be evicted.
            m_deferHistoryFormatting=WindowTarget::release()&&!m_private;
            setLiveReply({});cancelPictureLoads();m_video.close();m_messages.clear();m_activity.clear();m_liveThought.clear();m_compactionNotice.clear();
            if(e.value("id").isString())m_currentChat=e.value("id").toString();
            for(const auto &v:e.value("messages").toArray()) {
                const auto message=v.toObject();const auto role=message.value("role").toString();
                if(message.value("hidden").toBool()||message.value("lookat").toBool())continue;
                if(message.value("summary").toBool()) {
                    auto text=(message.contains("display")?message.value("display"):message.value("content")).toString();
                    const QString prefix="[Summary of the earlier part of this chat, written by you so you can keep going]\n";
                    if(text.startsWith(prefix))text.remove(0,prefix.size());
                    append(tr("Notice"),text,true);
                }
                else if(role=="user"||role=="assistant")append(role=="user"?tr("You"):tr("Assistant"),(message.contains("display")?message.value("display"):message.value("content")).toString());
                else if(role=="tool" && message.value("tool_name").toString()=="write_artifact"){
                    const auto match=QRegularExpression("^ARTIFACT ([0-9a-f]{12}) v([0-9]+): (.*) \\((html|markdown|svg|text)\\)\\.").match(message.value("content").toString());
                    if(match.hasMatch())appendArtifact({{"id",match.captured(1)},{"v",match.captured(2).toInt()},{"title",match.captured(3)},{"kind",match.captured(4)},{"private",false},{"chat",m_currentChat}});
                }
                else if(role=="tool" && QStringList{"funny_voice","make_gag_page"}.contains(message.value("tool_name").toString())){
                    const auto content=message.value("content");const auto data=content.isObject()?content.toObject():QJsonDocument::fromJson(content.toString().toUtf8()).object();
                    const bool sound=message.value("tool_name").toString()=="funny_voice";appendPrank(data.value(sound?"sound":"gag").toObject(),sound);
                }
                else if(role=="tool" && QStringList{"generate_video","assemble_videos","add_voice"}.contains(message.value("tool_name").toString())){
                    const auto content=message.value("content");
                    appendVideo(content.isObject()?content.toObject():QJsonDocument::fromJson(content.toString().toUtf8()).object());
                }
                else if(role=="tool" && QStringList{"generate_image","edit_image","make_meme"}.contains(message.value("tool_name").toString())){
                    const auto content=message.value("content");
                    appendImages(content.isObject()?content.toObject():QJsonDocument::fromJson(content.toString().toUtf8()).object());
                }
            }
            if(m_deferHistoryFormatting){
                m_deferHistoryFormatting=false;
                m_formattedPicturePaths=loadedPicturePaths();
                for(int i=0;i<m_messages.size();++i){auto row=m_messages.at(i).toMap();
                    if(!row.value("formatReply").toBool())continue;
                    const auto cached=m_historyReplies.constFind(row.value("body").toString());
                    if(m_formattedPicturePaths.isEmpty()&&cached!=m_historyReplies.cend())row["richBody"]=*cached;
                    else {row["formatPending"]=true;m_historyFormatQueue.enqueue(row.value("rowKey").toString());}
                    m_messages.replace(i,row);
                }
                if(!m_historyFormatQueue.isEmpty()&&!m_publicSuppressed)m_historyFormatTimer.start();
            }
        }
    }
    m_historyReplies.clear();
    emit changed();
}

void StingerBackend::taskRequest(const QJsonObject &request){
    if(taskBusy())return;
    if(WindowTarget::release()||!supports("tasks")){m_taskStatus=tr("Tasks are unavailable on this runtime.");emit changed();return;}
    if(!QFileInfo(RuntimePaths::tasks()).isFile()){m_taskStatus=tr("The task service is not installed.");emit changed();return;}
    m_taskProcess.start(RuntimePaths::python(),{"-u",RuntimePaths::tasks()});
    m_taskProcess.write(QJsonDocument(request).toJson(QJsonDocument::Compact));
    m_taskProcess.closeWriteChannel();m_taskTimeout.start();emit changed();
}
void StingerBackend::refreshTasks(){if(taskBusy()){m_refreshDebounce.start();return;} taskRequest({{"action","list"}});}
void StingerBackend::addTask(const QString &instruction,const QString &scope){
    if(WindowTarget::release())return;
    if(taskBusy()||instruction.trimmed().isEmpty()||instruction.size()>20000)return;
    if(!QStringList{"read-only","workspace","research","pictures"}.contains(scope))return;
    if(m_taskKey.isEmpty()||instruction!=m_taskInstruction||scope!=m_taskScope){
        QSettings settings;
        const QString digest=QString::fromLatin1(QCryptographicHash::hash((scope+"\n"+instruction).toUtf8(),QCryptographicHash::Sha256).toHex());
        const auto pending=settings.value(submissionSetting()).toMap();
        m_taskKey=pending.value("digest")==digest?pending.value("key").toString():QString();
        if(m_taskKey.isEmpty())m_taskKey="ui:"+QUuid::createUuid().toString(QUuid::Id128);
        m_taskInstruction=instruction;m_taskScope=scope;
        settings.setValue(submissionSetting(),QVariantMap{{"key",m_taskKey},{"digest",digest}});settings.sync();
        if(settings.status()!=QSettings::NoError){m_taskKey.clear();m_taskStatus=tr("Could not save the retry token. Task was not sent.");emit changed();return;}
    }
    taskRequest({{"action","add"},{"key",m_taskKey},{"instruction",instruction},{"scope",scope}});
}
void StingerBackend::stopTask(const QString &id){taskRequest({{"action","stop"},{"id",id}});}

void StingerBackend::newChat(){
    if(!publicIdle())return;
    m_controls.stopSpeech();m_contextPercent=-1;m_contextInfo.clear();setLiveReply({});emit changed();emit command(QJsonObject{{"type","new"},{"private",false}});
}
void StingerBackend::openChat(const QString &id){
    if(!publicIdle())return;
    bool found=false;for(const auto &v:m_chats)if(v.toMap().value("id").toString()==id)found=true;
    if(found){m_controls.stopSpeech();m_contextPercent=-1;m_contextInfo.clear();setLiveReply({});emit changed();emit command(QJsonObject{{"type","open"},{"id",id}});}
}

void StingerBackend::readReport(const QString &id){if(taskBusy())return;m_report.clear();m_hasOutputFolder=false;m_reportTask=id;m_taskStatus=tr("Loading task report…");emit changed();taskRequest({{"action","report"},{"id",id}});}
void StingerBackend::openOutputFolder(){if(taskBusy()||!m_hasOutputFolder||m_reportTask.isEmpty())return;taskRequest({{"action","folder"},{"id",m_reportTask}});}

void StingerBackend::startPrivate(const QByteArray &cookie,const QString &url){
    if(WindowTarget::release())return;
    if(!disableCoreDumps()){m_status=tr("Private chat unavailable: crash protection could not be enabled.");emit changed();return;}
    m_private=true;m_jobs.setAvailable(false);m_privateEnding=false;setLiveReply({});cancelPictureLoads();m_video.setAvailable(false);m_controls.setPrivate();
    if(transportRunning())return;
    m_busy=false;m_uncertain=false;m_messages.clear();m_activity.clear();m_liveThought.clear();m_compactionNotice.clear();m_buffer.clear();
    m_process.start(RuntimePaths::python(),{"-u",RuntimePaths::client(),"--url",url,"--cid",QUuid::createUuid().toString(QUuid::Id128),"--private"});
    m_process.write(QJsonDocument(QJsonObject{{"cookie",QString::fromLatin1(cookie)}}).toJson(QJsonDocument::Compact)+'\n');
}
void StingerBackend::endPrivate(){if(!m_private||!transportRunning())return;m_privateEnding=true;transmit({{"type","lock"}});}
void StingerBackend::clearTranscript(){cancelHistoryFormatting();m_historyReplies.clear();clearRecovery();m_pendingSend=false;m_userTexts.clear();clearSessionState();cancelLink();setLiveReply({});cancelPictureLoads();m_video.close();m_messages.clear();m_activity.clear();m_liveThought.clear();m_compactionNotice.clear();m_approval.clear();m_approvalId=-1;emit changed();}

QString StingerBackend::submissionSetting() const{
    return "pendingSubmission/"+QString::fromLatin1(QCryptographicHash::hash(RuntimePaths::taskDatabase().toUtf8(),QCryptographicHash::Sha256).toHex());
}
void StingerBackend::reviewedUncertain(){
    if(!m_connected||m_busy||!m_uncertain)return;
    const auto draft=!(m_recoveryHistoryReady&&m_recoveryMessagePresent)&&!m_interruptedChat.isEmpty()&&m_lastSendChat==m_interruptedChat?m_lastSendText:QString();
    clearRecovery();m_uncertain=false;m_status=tr("Ready");newChat();
    if(!draft.isEmpty())emit recoverDraft(draft);
}

void StingerBackend::rememberInterruptedChat(){
    if(m_private)return;
    // Only a cut-off chat turn gets automatic read-only recovery. Other
    // uncertain mutations still require the existing manual review path.
    if(m_interruptedChat.isEmpty()&&!m_uncertain&&m_busy&&!m_chatControlPending&&m_sessionAction.isEmpty()&&m_mediaRow.isEmpty()&&!m_app.pendingMutation())m_interruptedChat=m_currentChat;
    if(!m_interruptedChat.isEmpty()){m_recoveryHistoryReady=false;m_recoveryOpening=false;}
    m_pendingSend=false;
}
void StingerBackend::restoreSelectedChat(){
    if(!m_connected||m_busy||m_private||m_publicSuppressed||m_chatControlPending||!m_sessionAction.isEmpty())return;
    if(!m_interruptedChat.isEmpty()){
        m_restoreChat.clear();
        if(!m_recoveryHistoryReady&&!m_recoveryOpening&&knownChat(m_interruptedChat)){
            m_recoveryOpening=true;emit command({{"type","open"},{"id",m_interruptedChat}});
        }
        return;
    }
    const auto restore=m_restoreChat;m_restoreChat.clear();
    if(!restore.isEmpty()&&restore!=m_currentChat&&knownChat(restore)&&publicIdle())openChat(restore);
}
bool StingerBackend::canKeepChat()const{
    return m_uncertain&&m_connected&&!m_busy&&!m_private&&!m_publicSuppressed&&m_recoveryHistoryReady&&m_currentChat==m_interruptedChat&&knownChat(m_interruptedChat)&&!m_chatControlPending&&m_sessionAction.isEmpty();
}
void StingerBackend::clearRecovery(){m_interruptedChat.clear();m_restoreChat.clear();m_recoveryHistoryReady=false;m_recoveryOpening=false;m_recoveryMessagePresent=false;m_lastSendChat.clear();m_lastSendText.clear();}
void StingerBackend::keepInterruptedChat(){
    if(!canKeepChat())return;
    const auto draft=!m_recoveryMessagePresent&&m_lastSendChat==m_interruptedChat?m_lastSendText:QString();
    clearRecovery();m_uncertain=false;m_status=tr("Ready");emit changed();
    if(!draft.isEmpty())emit recoverDraft(draft);
}

QVariantList StingerBackend::mediaPictures()const {
    QVariantList out;if(m_private||m_publicSuppressed)return out;
    for(auto v:m_messages){auto row=v.toMap();if(row["kind"]=="image")out.append(QVariantMap{{"id",row["imagePath"].toString().section('/',-1)},{"title",row["imageCaption"].toString()}});}
    for(auto v:m_controls.files()){auto f=v.toMap();if(f["kind"]=="image")out.append(QVariantMap{{"id",f["id"]},{"title",f["name"]}});}
    return out;
}
QVariantList StingerBackend::mediaVideos()const {
    QVariantList out;if(m_private||m_publicSuppressed)return out;
    for(auto v:m_messages){auto row=v.toMap();if(row["kind"]=="video")out.append(QVariantMap{{"id",row["videoPath"].toString().section('/',-1)},{"title",tr("Video %1").arg(out.size()+1)}});}
    return out;
}
bool StingerBackend::makeMedia(const QString &what,const QVariantMap &values){
    if(m_private||m_publicSuppressed||!m_jokerSync.ready()||!m_connected||m_busy||m_uncertain||m_chatControlPending||!m_sessionAction.isEmpty()||m_controls.working()||m_controls.recording()||m_app.working())return false;
    if(!m_app.make(m_cid,what,values))return false;
    append(tr("You"),tr("Requesting media…"));m_mediaRow=m_messages.at(m_messages.size()-1).toMap()["rowKey"].toString();
    m_busy=true;emit changed();return true;
}
