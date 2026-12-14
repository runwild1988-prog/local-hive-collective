#include "backend.h"
#include "replyformat.h"
#include <QTextDocument>
#include <QTextBlock>
#include <QTextFragment>
#include <QDesktopServices>
#include <QRegularExpression>

bool StingerBackend::publicIdle() const {
    return !m_private&&!m_publicSuppressed&&m_connected&&!m_busy&&!m_uncertain&&!m_chatControlPending&&m_sessionAction.isEmpty()&&!m_writing.busy()&&!m_controls.working()&&!m_controls.recording()&&!m_app.working();
}
bool StingerBackend::knownChat(const QString &id) const {
    for(const auto &v:m_chats)if(v.toMap().value("id").toString()==id&&!id.isEmpty())return true;
    return false;
}
void StingerBackend::chatControl(const QJsonObject &value){
    m_chatControlPending=true;m_status=tr("Waiting for the assistant to confirm the chat update…");emit changed();emit command(value);
}
void StingerBackend::renameChat(const QString &id,const QString &title){
    if(publicIdle()&&knownChat(id)&&!title.trimmed().isEmpty()&&title.size()<=200)
        chatControl({{"type","rename"},{"id",id},{"title",title.trimmed()}});
}
void StingerBackend::deleteChat(const QString &id){
    if(publicIdle()&&knownChat(id))chatControl({{"type","delete"},{"id",id}});
}
bool StingerBackend::validProjectName(const QString &name) const {
    const QString normalized=name.simplified();
    static const QRegularExpression allowed(QStringLiteral("^[\\p{L}\\p{N}_ .'&()-]+$"));
    return !normalized.isEmpty()&&normalized.size()<=60&&allowed.match(normalized).hasMatch();
}
void StingerBackend::createProject(const QString &name){
    if(publicIdle()&&validProjectName(name))
        chatControl({{"type","project_new"},{"name",name.simplified()}});
}
void StingerBackend::selectProject(const QString &name){
    if(publicIdle()&&(name.isEmpty()||m_projects.contains(name)))chatControl({{"type","project"},{"name",name}});
}
void StingerBackend::runDespiteGpuWait(){
    if(m_private||m_publicSuppressed||!m_connected||!m_busy||m_gpuWait.isEmpty()||m_uncertain)return;
    m_gpuWait.clear();m_status=tr("Run requested; waiting for the assistant");emit changed();emit command({{"type","gpu_go"}});
}
void StingerBackend::appendArtifact(const QJsonObject &e){
    if(m_private||e.value("private")!=QJsonValue(false)||e.value("chat").toString()!=m_currentChat)return;
    const QString id=e.value("id").toString();const int version=e.value("v").toInt();
    if(!QRegularExpression("^[0-9a-f]{12}$").match(id).hasMatch()||version<1||e.value("v").toDouble()!=version||
        !QStringList{"html","markdown","svg","text"}.contains(e.value("kind").toString()))return;
    const QString path="/artifact/"+id+"/"+QString::number(version);
    for(const auto &row:m_messages)if(row.toMap().value("artifactPath")==path)return;
    m_messages.append({{"role",tr("Assistant")},{"kind","artifact"},{"artifactPath",path},
        {"body",tr("%1 · version %2").arg(e.value("title").toString().left(300)).arg(version)}});
    while(m_messages.size()>250)m_messages.removeFirst();
    refreshReplyPictures();
}
void StingerBackend::openArtifact(const QString &key){
    if(m_private||m_publicSuppressed||m_imageOrigin.isEmpty())return;
    const int index=m_messages.indexOfKey(key);if(index<0)return;
    const auto row=m_messages.at(index).toMap();const auto path=row.value("artifactPath").toString();
    if(row.value("kind")!="artifact"||!QRegularExpression("^/artifact/[0-9a-f]{12}/[1-9][0-9]*$").match(path).hasMatch())return;
    m_status=QDesktopServices::openUrl(QUrl(m_imageOrigin+path))?tr("Opened document in browser"):tr("Could not open the document");emit changed();
}

bool StingerBackend::replyHasLink(const QString &key,const QString &url) const {
    const int index=m_messages.indexOfKey(key);if(index<0)return false;
    const auto row=m_messages.at(index).toMap();if(!row.value("formatReply").toBool())return false;
    QTextDocument doc;doc.setHtml(row.value("richBody").toString());
    for(auto block=doc.begin();block.isValid();block=block.next())for(auto it=block.begin();!it.atEnd();++it)
        if(it.fragment().charFormat().anchorHref()==url)return true;
    return false;
}
void StingerBackend::previewLink(const QString &key,const QString &url){
    const auto safe=ReplyFormat::httpLink(url);
    if(!publicIdle()||safe.isEmpty()||!replyHasLink(key,safe))return;
    m_pendingLink=safe;m_linkRow=key;m_linkChat=m_currentChat;emit changed();
}
void StingerBackend::cancelLink(){
    if(m_pendingLink.isEmpty())return;
    m_pendingLink.clear();m_linkRow.clear();m_linkChat.clear();emit changed();
}
void StingerBackend::openPendingLink(){
    const auto url=m_pendingLink;
    const bool allowed=publicIdle()&&!url.isEmpty()&&m_linkChat==m_currentChat&&replyHasLink(m_linkRow,url)&&ReplyFormat::httpLink(url)==url;
    cancelLink();if(!allowed)return;
    m_status=QDesktopServices::openUrl(QUrl(url))?tr("Opened link in browser"):tr("Could not open link");emit changed();
}

void StingerBackend::clearSessionState(){
    m_sessionTimeout.stop();m_sessionAction.clear();m_compactResult.clear();m_sessionKnown=false;
    m_activity.clear();m_liveThought.clear();m_compactionNotice.clear();m_activityUpdated=0;
    m_thinking=false;m_autoContinue=false;m_contextPercent=-1;m_contextInfo.clear();m_contextChat.clear();
}
void StingerBackend::sessionCommand(const QJsonObject &value){
    m_sessionAction=value["type"].toString();m_sessionTimeout.start();
    m_status=tr("Waiting for the assistant to confirm…");emit changed();emit command(value);
}
void StingerBackend::setThinking(bool on){
    if(!featuresAvailable()||!publicIdle()||!m_sessionKnown||m_catalog.state()!="ready"||!m_catalog.modelInfo().value("thinks").toBool())return;
    if(on!=m_thinking)sessionCommand({{"type","think"},{"on",on}});
}
void StingerBackend::setAutoContinue(bool on){
    if(!featuresAvailable()||!publicIdle()||!m_sessionKnown)return;
    if(on!=m_autoContinue)sessionCommand({{"type","auto"},{"on",on}});
}
void StingerBackend::compactChat(){
    if(!featuresAvailable()||!publicIdle()||m_currentChat.isEmpty()||!m_sessionKnown)return;
    sessionCommand({{"type","compact"}});
}

void StingerBackend::freeGraphicsCard(){if(publicIdle()&&m_app.available())m_app.freeCard();}
void StingerBackend::openAssistantBrowser(){if(publicIdle()&&m_app.available())m_app.openBrowser(m_cid);}
bool StingerBackend::attachPreviewFile(){
    const QString path=m_app.preview().value("path").toString();
    if(!publicIdle()||!m_app.available()||path.isEmpty())return false;
    return m_controls.upload(QUrl::fromLocalFile(path));
}
