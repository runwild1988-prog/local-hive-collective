#include "windowtarget.h"
#include "runtimesetup.h"
#include "runtimeauth.h"
#include <QJsonDocument>
#include <QJsonArray>
#include <QNetworkProxy>
RuntimeSetup::RuntimeSetup(QObject *parent):QObject(parent){
    m_network.setProxy(QNetworkProxy::NoProxy);
    connect(&m_picker,&FilePicker::openSelected,this,[this](const QUrl &url){if(url.isLocalFile()){QJsonObject body{{"add",url.toLocalFile()}};call("tools",&body);}});
    connect(&m_picker,&FilePicker::failed,this,[this](const QString &text){m_status=text;emit changed();});
}
RuntimeSetup::~RuntimeSetup(){if(m_reply){m_reply->disconnect(this);m_reply->abort();}}
void RuntimeSetup::refresh(const QString &section){call(section);}
void RuntimeSetup::connectServer(const QString &kind,const QString &url){QJsonObject body{{"kind",kind},{"url",url}};call("connection",&body);}
void RuntimeSetup::saveInstructions(const QString &text){if(text.size()>50000){m_status=tr("Instructions are limited to 50,000 characters.");emit changed();return;}QJsonObject body{{"text",text}};call("instructions",&body);}
void RuntimeSetup::setTools(bool on){QJsonObject body{{"on",on}};call("tools",&body);}
void RuntimeSetup::chooseFolder(){if(m_available&&!working())m_picker.openFolder(tr("Share a folder with tools"),tr("Share folder"));}
void RuntimeSetup::removeFolder(const QString &path){QJsonObject body{{"remove",path}};call("tools",&body);}
void RuntimeSetup::call(const QString &section,const QJsonObject *body){
    if(!WindowTarget::release()||!m_available||working()||!QStringList{"connection","servers","instructions","tools"}.contains(section))return;
    const QString origin=WindowTarget::origin();if(origin.isEmpty())return;
    QNetworkRequest request(QUrl(origin+WindowTarget::api("")+section));request.setRawHeader("Origin",origin.toUtf8());RuntimeAuth::apply(request);
    request.setTransferTimeout(20000);request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);request.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");
    auto *reply=body?m_network.post(request,QJsonDocument(*body).toJson(QJsonDocument::Compact)):m_network.get(request);m_reply=reply;m_status=tr("Checking…");emit changed();
    const bool mutation=body!=nullptr;
    connect(reply,&QNetworkReply::readyRead,this,[reply]{if(reply->bytesAvailable()>1024*1024)reply->abort();});
    connect(reply,&QNetworkReply::finished,this,[this,reply,section,mutation]{
        const auto raw=reply->readAll();const auto doc=QJsonDocument::fromJson(raw);const auto obj=doc.object();
        const bool ok=reply->error()==QNetworkReply::NoError&&reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()==200&&raw.size()<=1024*1024&&doc.isObject()&&obj.value("ok").toBool();
        m_reply=nullptr;reply->deleteLater();
        if(!ok){m_status=obj.value("message").toString(tr("The runtime did not confirm this change. Refresh before retrying."));emit changed();return;}
        if(section=="connection")m_connection=obj.value("connection").toObject().toVariantMap();
        if(section=="servers")m_servers=obj.value("servers").toArray().toVariantList();
        if(section=="instructions")m_instructions=obj.value("text").toString();
        if(section=="tools"){m_tools=obj.value("on").toBool();m_folders.clear();for(const auto &v:obj.value("folders").toArray())m_folders<<v.toString();}
        m_status=mutation?tr("Saved"):tr("Updated");emit changed();emit loaded(section);if(mutation)emit committed(section);
    });
}
