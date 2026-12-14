#include "windowtarget.h"
#include "privatecontroller.h"
#include "privacyguard.h"
#include <QNetworkReply>
#include <QNetworkProxy>
#include <QNetworkCookie>
#include <QNetworkCookieJar>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QVideoSink>
#include <QVideoFrame>
#include <QImage>

PrivateController::PrivateController(QObject *parent,const QString &origin):QObject(parent),m_origin(origin.isEmpty()?WindowTarget::origin():origin),m_status(tr("Private chat is locked")){
    m_privacyReady=WindowTarget::release()||disableCoreDumps();
    if(!m_privacyReady)m_status=tr("Private chat unavailable: crash protection could not be enabled.");
    m_network.setProxy(QNetworkProxy::NoProxy);
    const QUrl endpoint(m_origin);
    if(endpoint.scheme()!="http" || endpoint.host()!="127.0.0.1" || endpoint.port()<1 || !endpoint.userInfo().isEmpty() || !endpoint.path().isEmpty() || endpoint.hasQuery() || endpoint.hasFragment())m_origin.clear();
    m_player.setAudioOutput(&m_audio);m_audio.setVolume(.7);
    m_expiry.setSingleShot(true);m_expiry.setInterval(14*60*1000);
    connect(&m_expiry,&QTimer::timeout,this,&PrivateController::lock);
    connect(&m_player,&QMediaPlayer::positionChanged,this,&PrivateController::changed);
    connect(&m_player,&QMediaPlayer::durationChanged,this,&PrivateController::changed);
    connect(&m_player,&QMediaPlayer::errorOccurred,this,[this]{m_status=tr("This media could not play");emit changed();});
    connect(&m_chat,&StingerBackend::changed,this,[this]{
        if(m_locking){if(!m_chat.transportRunning())revoke();return;}
        if(m_working && m_chat.connected()){
            m_unlocked=true;m_working=false;m_status=tr("Private chat — not saved");m_expiry.start();refreshMedia();emit changed();
        }else if(m_unlocked && !m_chat.connected()){lock();}
        else if(m_working && !m_chat.transportRunning() && !m_cookie.isEmpty()){m_status=tr("Private connection failed; locked");revoke();}
    });
}
PrivateController::~PrivateController(){
    m_expiry.stop();m_expiry.disconnect(this);m_chat.disconnect(this);m_player.disconnect(this);
    for(auto *reply:m_network.findChildren<QNetworkReply*>()){reply->disconnect(this);reply->abort();}
    clearMedia();
    // Best effort stop/wipe in the transport; server-side unlock expires independently.
    m_chat.endPrivate();
}
QNetworkRequest PrivateController::request(const QString &path)const{
    QNetworkRequest r(QUrl(m_origin+path));r.setRawHeader("Origin",m_origin.toUtf8());
    r.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");r.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);r.setTransferTimeout(10000);
    if(!m_cookie.isEmpty())r.setRawHeader("Cookie",WindowTarget::cookieName()+"="+m_cookie);
    return r;
}
void PrivateController::unlock(const QString &password){
    if(!m_enabled||m_origin.isEmpty()||m_unlocked||m_working||m_locking||password.size()<12)return;
    m_privacyReady=WindowTarget::release()||disableCoreDumps();
    if(!m_privacyReady){m_status=tr("Private chat unavailable: crash protection could not be enabled.");emit changed();return;}
    m_working=true;m_status=tr("Unlocking private chat…");const int generation=++m_generation;emit changed();
    auto *reply=m_network.post(request("/video-vault"),QJsonDocument(QJsonObject{{"password",password}}).toJson());
    m_unlockReply=reply;m_unlockUncertain=false;
    connect(reply,&QNetworkReply::finished,this,[this,reply,generation]{
        m_unlockReply=nullptr;reply->deleteLater();
        if(generation!=m_generation){
            if(m_locking){
                for(const auto &c:QNetworkCookie::parseCookies(reply->rawHeader("Set-Cookie")))if(c.name()==WindowTarget::cookieName())m_cookie=c.value();
                m_unlockUncertain=reply->error()!=QNetworkReply::NoError && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()==0;
                revoke();
            }
            return;
        }
        if(reply->error()!=QNetworkReply::NoError || reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()!=200){m_working=false;m_status=tr("Unlock failed. Check the password or try again later.");emit changed();return;}
        for(const auto &c:QNetworkCookie::parseCookies(reply->rawHeader("Set-Cookie")))if(c.name()==WindowTarget::cookieName())m_cookie=c.value();
        if(m_cookie.isEmpty()){m_working=false;m_status=tr("Unlock was not confirmed");emit changed();return;}
        m_chat.startPrivate(m_cookie,"ws"+m_origin.mid(4)+"/ws");
    });
}
void PrivateController::clearMedia(){
    m_player.stop();m_player.setSourceDevice(nullptr);if(m_player.videoSink())m_player.videoSink()->setVideoFrame(QVideoFrame());
    m_buffer.close();m_buffer.setData(QByteArray());m_media.clear();m_image.clear();
}
void PrivateController::lock(){
    if(!m_enabled||m_locking)return;
    ++m_generation;m_unlocked=false;m_working=true;m_locking=true;m_expiry.stop();
    if(m_fetch)m_fetch->abort();
    clearMedia();m_chat.clearTranscript();
    m_status=tr("Locked locally; waiting for the assistant to stop and clear the private session");emit changed();
    if(m_unlockReply)return; // Revoke the eventual token before reporting the lock complete.
    if(m_chat.transportRunning())m_chat.endPrivate();else revoke();
}
void PrivateController::revoke(){
    if(m_revoking)return;
    m_revoking=true;
    const bool uncertain=m_chat.uncertain();
    auto *reply=m_network.post(request("/video-vault"),"{\"lock\":true}");
    m_cookie.clear();m_network.setCookieJar(new QNetworkCookieJar(&m_network));
    m_unlocked=false;
    connect(reply,&QNetworkReply::finished,this,[this,reply,uncertain]{
        m_revoking=false;m_locking=false;m_working=false;
        const bool confirmed=!m_unlockUncertain && reply->error()==QNetworkReply::NoError && reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()==200;
        m_status=!confirmed?tr("Locked locally. Server unlock revocation was not confirmed; it expires automatically."):uncertain?tr("Locked. The assistant did not confirm that the private session stopped and cleared."):tr("Private chat is locked");
        reply->deleteLater();emit changed();
    });
    emit changed();
}
void PrivateController::refreshMedia(){
    if(!m_unlocked)return;
    const int generation=m_generation;
    auto *reply=m_network.get(request("/video-vault"));
    connect(reply,&QNetworkReply::finished,this,[this,reply,generation]{
        reply->deleteLater();if(generation!=m_generation||!m_unlocked)return;
        if(reply->error()!=QNetworkReply::NoError){m_status=tr("Could not read private media");emit changed();return;}
        const QString html=QString::fromUtf8(reply->readAll());m_media.clear();
        QRegularExpression rx("/api/(video/private/[0-9a-f]{32}|image/private/[0-9a-f]{32}-[1-4])");QStringList found;
        for(auto it=rx.globalMatch(html);it.hasNext();){const auto path=it.next().captured();if(found.contains(path))continue;found<<path;m_media.append(QVariantMap{{"path",path},{"label",path.contains("video")?tr("Private video %1").arg(found.size()):tr("Private image %1").arg(found.size())}});}
        emit changed();
    });
}
void PrivateController::play(const QString &path){
    if(!m_unlocked||m_fetch)return;
    bool found=false;for(const auto &v:m_media)if(v.toMap().value("path")==path)found=true;if(!found)return;
    const int generation=m_generation;auto *reply=m_network.get(request(path));m_fetch=reply;m_status=tr("Loading private media into memory…");emit changed();
    connect(reply,&QNetworkReply::downloadProgress,this,[reply](qint64 read,qint64 total){if(read>200*1024*1024||total>200*1024*1024)reply->abort();});
    connect(reply,&QNetworkReply::finished,this,[this,reply,generation,path]{
        reply->deleteLater();m_fetch=nullptr;if(generation!=m_generation||!m_unlocked)return;
        if(reply->error()!=QNetworkReply::NoError){m_status=tr("Private media unavailable or too large for this preview");emit changed();return;}
        auto bytes=reply->readAll();m_player.stop();m_player.setSourceDevice(nullptr);m_buffer.close();m_buffer.setData(QByteArray());m_image.clear();
        if(path.contains("/video/")){m_buffer.setData(bytes);m_buffer.open(QIODevice::ReadOnly);m_player.setSourceDevice(&m_buffer,QUrl("private.mp4"));m_player.play();}
        else {QImage image=QImage::fromData(bytes);if(!image.isNull()){QByteArray png;QBuffer buffer(&png);buffer.open(QIODevice::WriteOnly);image.save(&buffer,"PNG");m_image="data:image/png;base64,"+QString::fromLatin1(png.toBase64());}}
        m_status=tr("Private media — memory only");emit changed();
    });
}
void PrivateController::setVideoSink(QObject *sink){m_player.setVideoSink(qobject_cast<QVideoSink*>(sink));}
