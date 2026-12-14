#include "soundboard.h"
#include "windowtarget.h"
#include <QRegularExpression>
#include <QNetworkProxy>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QSaveFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QSet>
bool Soundboard::validId(const QString &id){return QRegularExpression("\\A[0-9a-f]{16}\\z").match(id).hasMatch();}
bool Soundboard::validList(const QVariantList &items){
    if(items.size()>1000)return false;
    QSet<QString> ids;
    for(const auto &v:items){auto s=v.toMap();auto id=s["id"].toString();
        if(!validId(id)||ids.contains(id)||s["url"].toString()!=WindowTarget::api("sounds/")+id||s["label"].toString().size()>200||s["text"].toString().size()>2000)return false;
        ids.insert(id);
    }return true;
}
Soundboard::Soundboard(QObject *parent,const QString &origin):QObject(parent),m_origin(origin.isEmpty()?WindowTarget::origin():origin){
    QUrl u(m_origin);if(u.scheme()!="http"||u.host()!="127.0.0.1"||u.port()<1||!u.path().isEmpty()||!u.userInfo().isEmpty()||u.hasQuery()||u.hasFragment())m_origin.clear();
    m_network.setProxy(QNetworkProxy::NoProxy);m_player.setAudioOutput(&m_audio);m_audio.setVolume(.65);
    connect(&m_player,&QMediaPlayer::playbackStateChanged,this,&Soundboard::changed);
    connect(&m_player,&QMediaPlayer::errorOccurred,this,[this]{m_playRequested=false;m_status=tr("This sound could not be played.");emit changed();});
    connect(&m_player,&QMediaPlayer::mediaStatusChanged,this,[this](QMediaPlayer::MediaStatus state){
        if(state==QMediaPlayer::LoadedMedia&&m_playRequested&&available()){m_playRequested=false;m_status=tr("Playing");m_player.play();emit changed();}
        if(state==QMediaPlayer::EndOfMedia){m_status=tr("Finished");emit changed();}
    });
    connect(&m_picker,&FilePicker::exportSelected,this,[this](const QUrl &url,int){
        if(!m_exportPending)return;
        m_exportPending=false;
        if(!available()||!ready())return;
        auto name=url.toLocalFile();
        if(!url.isLocalFile()||!name.endsWith(".wav",Qt::CaseInsensitive)||QFileInfo(name).isSymLink()){m_status=tr("Choose a local .wav file.");emit changed();return;}
        QSaveFile f(name);const auto data=m_buffer.data();
        m_status=f.open(QIODevice::WriteOnly)&&f.write(data)==data.size()&&f.commit()?tr("Sound exported."):tr("Could not export this sound.");emit changed();
    });
    connect(&m_picker,&FilePicker::failed,this,[this](const QString &s){m_exportPending=false;if(available()){m_status=s;emit changed();}});
}
Soundboard::~Soundboard(){m_player.disconnect(this);setAvailable(false);}
void Soundboard::clearPlayer(){m_playRequested=false;m_exportPending=false;m_player.stop();m_player.setSourceDevice(nullptr);m_buffer.close();m_buffer.setData(QByteArray());m_current.clear();}
void Soundboard::setAvailable(bool on){if(on==m_available)return;m_available=on;if(!on){stop();clearPlayer();m_sounds.clear();m_status.clear();}emit changed();}
void Soundboard::stop(){
    ++m_generation;m_playRequested=false;
    if(m_reply){m_reply->disconnect(this);m_reply->abort();m_reply->deleteLater();m_reply=nullptr;}
    m_player.stop();m_status=tr("Stopped");emit changed();
}
bool Soundboard::rememberSound(const QVariantMap &sound){
    if(!validList({sound}))return false;
    for(auto item:m_sounds)if(item.toMap()["id"]==sound["id"])return true;
    m_sounds.prepend(sound);while(m_sounds.size()>1000)m_sounds.removeLast();emit changed();return true;
}
void Soundboard::refresh(){if(!available()||working())return;request("GET",WindowTarget::api("sounds"));}
void Soundboard::playSound(const QString &id){
    if(!available()||!validId(id))return;
    bool known=false;for(auto item:m_sounds)if(item.toMap()["id"].toString()==id)known=true;if(!known)return;
    stop();clearPlayer();m_current=id;request("GET",WindowTarget::api("sounds/")+id,true);
}
void Soundboard::remove(const QString &id){if(!available()||working()||!validId(id))return;stop();clearPlayer();request("DELETE",WindowTarget::api("sounds/")+id);}
void Soundboard::exportSound(){
    if(!available()||!ready()||working())return;
    m_exportPending=true;
    m_picker.exportDocument(QUrl::fromLocalFile(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)+"/joker-sound.wav"));
}
void Soundboard::request(const QByteArray &method,const QString &path,bool audio){
    QNetworkRequest req(QUrl(m_origin+path));req.setTransferTimeout(20000);req.setRawHeader("Origin",m_origin.toUtf8());
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    auto *reply=method=="GET"?m_network.get(req):m_network.sendCustomRequest(req,method);m_reply=reply;const int gen=++m_generation;
    const qint64 limit=audio?16*1024*1024:1024*1024;
    connect(reply,&QNetworkReply::metaDataChanged,this,[reply,limit]{if(reply->header(QNetworkRequest::ContentLengthHeader).toLongLong()>limit)reply->abort();});
    connect(reply,&QNetworkReply::readyRead,this,[reply,limit]{if(reply->bytesAvailable()>limit)reply->abort();});
    connect(reply,&QNetworkReply::finished,this,[this,reply,gen,limit,audio,method]{
        reply->deleteLater();if(gen!=m_generation)return;m_reply=nullptr;
        const auto data=reply->isOpen()?reply->readAll():QByteArray();const int code=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if(reply->error()!=QNetworkReply::NoError||code!=200||data.size()>limit){
            m_status=code==404?tr("The soundboard is not available on this connection yet."):(method=="GET"?tr("Could not load sounds. Try Refresh."):tr("Removal was not confirmed. Refresh before trying again."));emit changed();return;
        }
        if(audio){
            if(data.size()<44||data.left(4)!="RIFF"||data.mid(8,4)!="WAVE"){m_status=tr("This is not a valid WAV sound.");emit changed();return;}
            m_buffer.setData(data);m_buffer.open(QIODevice::ReadOnly);m_playRequested=true;m_status=tr("Opening sound…");
            m_player.setSourceDevice(&m_buffer,QUrl("joker-preview.wav"));emit changed();return;
        }
        auto doc=QJsonDocument::fromJson(data);auto obj=doc.object();
        if(!doc.isObject()||!obj["ok"].toBool()){m_status=tr("The soundboard response was not confirmed.");emit changed();return;}
        if(method=="DELETE"){refresh();return;}
        auto items=obj["items"].toArray().toVariantList();
        if(!obj["items"].isArray()||!validList(items)){m_status=tr("The sound library response is invalid.");emit changed();return;}
        m_sounds=items;m_status=items.isEmpty()?tr("No sounds yet. Create a short funny voice to start your collection."):tr("Choose a sound to play.");emit changed();
    });
    m_status=audio?tr("Loading sound…"):tr("Loading soundboard…");emit changed();
}
