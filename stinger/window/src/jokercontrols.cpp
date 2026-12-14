#include "jokercontrols.h"
#include "soundboard.h"
#include "windowtarget.h"
#include <QNetworkProxy>
#include <QJsonDocument>
#include <QJsonArray>
#include <QDesktopServices>
#include <QSet>
JokerControls::JokerControls(QObject *parent,const QString &origin):QObject(parent),m_origin(origin.isEmpty()?WindowTarget::origin():origin){
    QUrl u(m_origin);if(u.scheme()!="http"||u.host()!="127.0.0.1"||u.port()<1||!u.path().isEmpty()||!u.userInfo().isEmpty()||u.hasQuery()||u.hasFragment())m_origin.clear();
    m_network.setProxy(QNetworkProxy::NoProxy);
}
JokerControls::~JokerControls(){setAvailable(false);}
void JokerControls::setAvailable(bool on){
    if(on==m_available)return;
    m_available=on;
    if(!on){++m_generation;if(m_reply){m_reply->disconnect(this);m_reply->abort();m_reply->deleteLater();m_reply=nullptr;}m_status.clear();m_pages.clear();}
    emit changed();
}
bool JokerControls::validPage(const QVariantMap &p){return Soundboard::validId(p["id"].toString())&&p["url"].toString()==WindowTarget::api("gags/")+p["id"].toString()&&p["title"].metaType().id()==QMetaType::QString&&p["title"].toString().size()<=200;}
bool JokerControls::hasPage(const QString &id)const{for(auto p:m_pages)if(p.toMap()["id"].toString()==id)return true;return false;}
bool JokerControls::rememberPage(const QVariantMap &p){if(!validPage(p))return false;if(!hasPage(p["id"].toString())){m_pages.prepend(p);while(m_pages.size()>1000)m_pages.removeLast();emit changed();}return true;}
void JokerControls::refresh(){if(available()&&!working())request("GET",WindowTarget::api("gags"));}
void JokerControls::openPage(const QString &id,bool download){
    if(!available()||!Soundboard::validId(id)||!hasPage(id))return;
    m_status=QDesktopServices::openUrl(QUrl(m_origin+WindowTarget::api("gags/")+id+(download?"?download=1":"")))?(download?tr("Download opened in your browser."):tr("Opened gag in your browser.")):tr("Could not open your browser.");emit changed();
}
void JokerControls::removePage(const QString &id){if(available()&&!working()&&hasPage(id)&&Soundboard::validId(id))request("DELETE",WindowTarget::api("gags/")+id);}
void JokerControls::request(const QByteArray &method,const QString &path){
    QNetworkRequest req(QUrl(m_origin+path));req.setTransferTimeout(15000);req.setRawHeader("Origin",m_origin.toUtf8());req.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    auto *reply=method=="GET"?m_network.get(req):m_network.sendCustomRequest(req,method);m_reply=reply;const int gen=m_generation;
    connect(reply,&QNetworkReply::readyRead,this,[reply]{if(reply->bytesAvailable()>1024*1024)reply->abort();});
    connect(reply,&QNetworkReply::finished,this,[this,reply,gen,method]{
        reply->deleteLater();if(gen!=m_generation)return;m_reply=nullptr;
        auto raw=reply->isOpen()?reply->readAll():QByteArray();auto doc=QJsonDocument::fromJson(raw);auto b=doc.object();const int code=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if(reply->error()!=QNetworkReply::NoError||code!=200||raw.size()>1024*1024||!doc.isObject()||!b["ok"].toBool()){
            m_status=code==404?tr("This connection does not offer Joker tools yet."):tr("Gag library change or refresh was not confirmed. Refresh to check.");emit changed();return;
        }
        if(method=="DELETE"){request("GET",WindowTarget::api("gags"));return;}
        else {
            auto items=b["items"].toArray().toVariantList();QSet<QString> ids;bool valid=b["items"].isArray()&&items.size()<=1000;
            for(auto item:items){auto p=item.toMap();auto id=p["id"].toString();if(!validPage(p)||ids.contains(id))valid=false;ids.insert(id);}
            if(!valid){m_status=tr("The gag library response is invalid.");emit changed();return;}m_pages=items;
        }
        emit changed();
    });
    emit changed();
}
