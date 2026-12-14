#include "runtimeauth.h"
#include "jokersync.h"
#include "windowtarget.h"
#include <QNetworkProxy>
#include <QJsonDocument>
#include <QJsonObject>

JokerSync::JokerSync(QObject *parent,const QString &origin):QObject(parent),m_origin(origin.isEmpty()?WindowTarget::origin():origin){
    QUrl u(m_origin);
    if(u.scheme()!="http"||u.host()!="127.0.0.1"||u.port()<1||!u.path().isEmpty()||!u.userInfo().isEmpty()||u.hasQuery()||u.hasFragment())m_origin.clear();
    m_network.setProxy(QNetworkProxy::NoProxy);
}
JokerSync::~JokerSync(){cancel();}
void JokerSync::cancel(){
    ++m_generation;
    if(m_reply){m_reply->disconnect(this);m_reply->abort();m_reply->deleteLater();m_reply=nullptr;}
}
void JokerSync::update(const QString &cid,bool connected,bool on){
    const bool active=connected&&!cid.isEmpty();
    if(active==m_active&&cid==m_cid&&on==m_on)return;
    const bool newConnection=active!=m_active||cid!=m_cid;
    if(newConnection)cancel();
    m_cid=cid;m_active=active;m_on=on;m_confirmed=false;m_status.clear();
    if(active&&!busy())request();
    else emit changed();
}
void JokerSync::retry(){if(m_active&&!busy()&&!m_confirmed)request();}
void JokerSync::request(){
    m_confirmed=false;
    if(m_origin.isEmpty()){m_status=tr("Joker tool setting was not confirmed. Retry before sending.");emit changed();return;}
    QNetworkRequest req(QUrl(m_origin+WindowTarget::api("joker")));req.setTransferTimeout(10000);
    RuntimeAuth::apply(req);req.setRawHeader("Origin",m_origin.toUtf8());req.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    const bool on=m_on;const int gen=m_generation;
    auto *reply=m_network.post(req,QJsonDocument(QJsonObject{{"on",on},{"cid",m_cid}}).toJson(QJsonDocument::Compact));m_reply=reply;
    m_status=tr("Updating Joker tool availability…");
    connect(reply,&QNetworkReply::readyRead,this,[reply]{if(reply->bytesAvailable()>65536)reply->abort();});
    connect(reply,&QNetworkReply::finished,this,[this,reply,gen,on]{
        reply->deleteLater();if(gen!=m_generation)return;m_reply=nullptr;
        // Serialize flips: an older response must never confirm the latest choice.
        if(on!=m_on){request();return;}
        const auto raw=reply->isOpen()?reply->readAll():QByteArray();const auto doc=QJsonDocument::fromJson(raw);const auto body=doc.object();
        m_confirmed=reply->error()==QNetworkReply::NoError&&reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()==200&&raw.size()<=65536&&doc.isObject()&&body["ok"].toBool()&&body["on"].isBool()&&body["on"].toBool()==on&&body["personality"].isBool()&&!body["personality"].toBool();
        m_status=m_confirmed?QString():tr("Joker tool setting was not confirmed. Retry before sending.");
        emit changed();
    });
    emit changed();
}
