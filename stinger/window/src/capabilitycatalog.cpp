#include "runtimeauth.h"
#include "capabilitycatalog.h"
#include "windowtarget.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QNetworkProxy>
#include <QLocale>

CapabilityCatalog::CapabilityCatalog(QObject *parent,const QString &origin):QObject(parent),m_origin(origin.isEmpty()?WindowTarget::origin():origin){
    const QUrl u(m_origin);
    if(u.scheme()!="http"||u.host()!="127.0.0.1"||u.port()<1||!u.path().isEmpty()||!u.userInfo().isEmpty()||u.hasQuery()||u.hasFragment())m_origin.clear();
    m_network.setProxy(QNetworkProxy::NoProxy);
}
CapabilityCatalog::~CapabilityCatalog(){
    for(auto *r:m_network.findChildren<QNetworkReply*>()){r->disconnect(this);r->abort();}
}
void CapabilityCatalog::invalidate(){
    ++m_generation;
    if(m_reply){auto reply=m_reply;m_reply=nullptr;reply->abort();}
    m_modelInfo.clear();m_capabilities.clear();m_entries.clear();m_scope.clear();m_copy.clear();m_status.clear();m_state="unavailable";emit changed();
}
bool CapabilityCatalog::setAvailable(bool available){
    if(m_available==available)return false;
    m_available=available;
    if(!available)invalidate();
    return true;
}
bool CapabilityCatalog::modelChanged(const QString &name,bool switching){
    if(m_model==name&&m_switching==switching)return false;
    m_model=name;m_switching=switching;invalidate();return true;
}
void CapabilityCatalog::fail(const QString &message){
    m_modelInfo.clear();m_capabilities.clear();m_entries.clear();m_scope.clear();m_copy.clear();m_state="error";m_status=message.left(1000);emit changed();
}
void CapabilityCatalog::refresh(){
    if(!m_available||m_switching||m_origin.isEmpty()||m_state=="loading")return;
    invalidate();m_state="loading";emit changed();
    QNetworkRequest request(QUrl(m_origin+WindowTarget::api("catalog")));
    RuntimeAuth::apply(request);request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(15000);
    auto *reply=m_network.get(request);m_reply=reply;
    const int generation=m_generation;
    constexpr qint64 limit=2*1024*1024;
    connect(reply,&QNetworkReply::readyRead,this,[reply]{if(reply->bytesAvailable()>limit)reply->abort();});
    connect(reply,&QNetworkReply::finished,this,[this,reply,generation]{
        reply->deleteLater();if(m_reply==reply)m_reply=nullptr;
        if(generation!=m_generation)return;
        auto raw=reply->isOpen()?reply->readAll():QByteArray();
        const int code=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if(code==404){m_state="unavailable";emit changed();return;}
        auto doc=QJsonDocument::fromJson(raw);auto obj=doc.object();
        if(reply->error()!=QNetworkReply::NoError||code!=200||raw.size()>limit){
            fail(obj.value("message").toString(tr("Could not check tools and skills. Refresh to try again.")));return;
        }
        const auto model=obj.value("model").toObject();
        const QString copy=obj.value("copy").toString();
        const auto invalid=[this]{fail(tr("The local service returned an invalid capability catalog."));};
        if(!doc.isObject()||!obj.value("tools").isArray()||!obj.value("skills").isArray()||(copy!="test"&&copy!="real"&&!(WindowTarget::release()&&copy=="stinger"))||!model.value("name").isString()||!model.value("label").isString()||!model.value("context").isDouble()||!model.value("sees_pictures").isBool()||!model.value("thinks").isBool()){invalid();return;}
        QVariantMap capabilities;
        if(WindowTarget::release()){
            if(copy!="stinger"||!obj.value("capabilities").isObject()){invalid();return;}
            const auto caps=obj.value("capabilities").toObject();
            for(auto it=caps.begin();it!=caps.end();++it){if(!it.value().isBool()){invalid();return;}capabilities[it.key()]=it.value().toBool();}
        }
        QVariantList entries, tools;
        QString lastGroup;
        for(const auto &v:obj.value("tools").toArray()){
            auto o=v.toObject();auto asks=o.value("asks").toString();
            if(!o.value("name").isString()||!o.value("title").isString()||!o.value("group").isString()||!o.value("private").isBool()||!o.value("asks").isString()||(asks!=""&&asks!="always"&&asks!="sometimes")){invalid();return;}
            QStringList notes;
            if(asks=="always")notes<<tr("Asks you before acting.");
            if(asks=="sometimes")notes<<tr("May ask you before acting.");
            if(o.value("private").toBool())notes<<tr("Also supported in private chat.");
            const auto group=o.value("group").toString();
            tools.append(QVariantMap{{"heading",group!=lastGroup?group:QString()},{"name",o.value("title").toString()},{"kind","tool"},{"toolId",o.value("name").toString()},{"description",o.value("group").toString()},{"availability","available"},{"reason",notes.join(" ")}});lastGroup=group;
        }
        for(const auto &v:obj.value("skills").toArray()){
            auto o=v.toObject();
            if(!o.value("id").isString()||!o.value("title").isString()||!o.value("when").isString()||!o.value("ready").isBool()||!o.value("why").isString()){invalid();return;}
            entries.append(QVariantMap{{"heading",entries.isEmpty()?tr("Skills"):QString()},{"name",o.value("title").toString()},{"kind","skill"},{"description",o.value("when").toString()},{"availability",o.value("ready").toBool()?"available":"unavailable"},{"reason",o.value("why").toString()}});
        }
        m_name=obj.value("name").toString(WindowTarget::assistantName()).trimmed().left(80);if(m_name.isEmpty())m_name=WindowTarget::assistantName();
        m_copy=copy;m_capabilities=capabilities;m_modelInfo=model.toVariantMap();
        m_scope=tr("%1 · %2 · Public chat").arg(copy=="test"?tr("Preview workspace"):m_name,model.value("label").toString());
        m_status=(model.value("sees_pictures").toBool()
            ?tr("%1 can see pictures and use up to %2 tokens of conversation at once.")
            :tr("%1 uses text input and up to %2 tokens of conversation at once."))
            .arg(model.value("label").toString(),QLocale().toString(model.value("context").toInteger()));
        entries.append(tools);
        m_entries=entries;m_state="ready";emit changed();
    });
}

QString CapabilityCatalog::toolTitle(const QString &name) const {
    for (const auto &entry : m_entries) {
        const auto item = entry.toMap();
        if (item.value("kind").toString()=="tool" && item.value("toolId").toString()==name)
            return item.value("name").toString();
    }
    // Useful while the catalog is unavailable, including the personal service.
    if(name=="job_start")return tr("Starting a background job");
    if(name=="read_file")return tr("Reading a file");
    if(name=="generate_image")return tr("Making a picture");
    if(name=="generate_video")return tr("Making a video");
    if(name=="run_command")return tr("Running a command");
    QString words=name.left(80);words.replace('_',' ');
    if(!words.isEmpty())words[0]=words[0].toUpper();
    return words.isEmpty()?tr("Using a tool"):words;
}
