#include "windowtarget.h"
#include "publicvideo.h"
#include <QNetworkProxy>
#include <QRegularExpression>
#include <QVideoSink>
#include <QVideoFrame>

bool PublicVideo::validPath(const QString &path){
    static const QRegularExpression allowed("\\A/api/video/normal/[0-9a-f]{32}\\z");
    return allowed.match(path).hasMatch();
}
PublicVideo::PublicVideo(QObject *parent):QObject(parent){
    QUrl u(WindowTarget::websocket());
    if(u.scheme()=="ws"&&u.host()=="127.0.0.1"&&u.port()>0&&u.path()=="/ws"&&u.userInfo().isEmpty()&&!u.hasQuery()&&!u.hasFragment()){
        u.setScheme("http");u.setPath({});m_origin=u.toString();
    }
    m_network.setProxy(QNetworkProxy::NoProxy);m_player.setAudioOutput(&m_audio);m_audio.setMuted(false);
    connect(&m_player,&QMediaPlayer::hasAudioChanged,this,&PublicVideo::changed);
    connect(&m_player,&QMediaPlayer::positionChanged,this,&PublicVideo::changed);
    connect(&m_player,&QMediaPlayer::durationChanged,this,&PublicVideo::changed);
    connect(&m_player,&QMediaPlayer::playbackStateChanged,this,&PublicVideo::changed);
    connect(&m_player,&QMediaPlayer::errorOccurred,this,[this]{m_ready=false;m_status=tr("This video could not be played.");emit changed();});
    connect(&m_player,&QMediaPlayer::mediaStatusChanged,this,[this](QMediaPlayer::MediaStatus state){
        if(state==QMediaPlayer::LoadedMedia && m_available && m_buffer.isOpen()){m_ready=true;m_status=muted()?tr("Ready to play · sound is off"):tr("Ready to play");emit changed();}
        else if(state==QMediaPlayer::EndOfMedia){m_status=tr("Video finished");emit changed();}
    });
}
PublicVideo::~PublicVideo(){m_player.disconnect(this);close();}
void PublicVideo::close(){
    ++m_generation;
    if(m_fetch){m_fetch->disconnect(this);m_fetch->abort();m_fetch->deleteLater();m_fetch=nullptr;}
    m_player.stop();m_player.setSourceDevice(nullptr);
    m_ready=false; // stop() may synchronously emit LoadedMedia; clear after teardown.
    if(m_player.videoSink())m_player.videoSink()->setVideoFrame(QVideoFrame());
    m_buffer.close();m_buffer.setData(QByteArray());m_audio.setMuted(false);m_status.clear();emit changed();
}
void PublicVideo::open(const QString &path){
    if(!m_available||m_origin.isEmpty())return;
    close();
    if(!validPath(path)){m_status=tr("Unsupported video link.");emit changed();return;}
    QNetworkRequest request(QUrl(m_origin+path));request.setTransferTimeout(30000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    request.setRawHeader("Accept","video/mp4");
    auto *reply=m_network.get(request);m_fetch=reply;const int generation=m_generation;
    constexpr qint64 limit=512*1024*1024;
    connect(reply,&QNetworkReply::metaDataChanged,this,[reply]{if(reply->header(QNetworkRequest::ContentLengthHeader).toLongLong()>limit)reply->abort();});
    connect(reply,&QNetworkReply::readyRead,this,[reply]{if(reply->bytesAvailable()>limit)reply->abort();});
    connect(reply,&QNetworkReply::finished,this,[this,reply,generation]{
        reply->deleteLater();if(generation!=m_generation)return;m_fetch=nullptr;
        const auto bytes=reply->isOpen()?reply->readAll():QByteArray();
        if(reply->error()!=QNetworkReply::NoError||reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()!=200||bytes.size()>limit){m_status=tr("Video unavailable or larger than the 512 MiB preview limit.");emit changed();return;}
        if(bytes.size()<12||bytes.mid(4,4)!="ftyp"){m_status=tr("The video is not a valid MP4.");emit changed();return;}
        m_buffer.setData(bytes);m_buffer.open(QIODevice::ReadOnly);m_status=tr("Opening video…");
        m_player.setSourceDevice(&m_buffer,QUrl("public-preview.mp4"));emit changed();
        // Loading never calls play. The user explicitly chooses playback.
    });
    m_status=tr("Loading video…");emit changed();
}
void PublicVideo::play(){
    if(!m_available||!m_ready)return;
    if(position()>=duration())m_player.setPosition(0);
    m_status=muted()?tr("Playing · sound is off"):tr("Playing");m_player.play();emit changed();
}
void PublicVideo::setVideoSink(QObject *sink){m_player.setVideoSink(qobject_cast<QVideoSink*>(sink));}

void PublicVideo::pause(){
    m_player.pause();if(m_ready){m_status=tr("Paused");emit changed();}
}
void PublicVideo::setMuted(bool value){
    m_audio.setMuted(value);
    if(m_ready)m_status=playing()?(muted()?tr("Playing · sound is off"):tr("Playing")):(muted()?tr("Ready to play · sound is off"):tr("Ready to play"));
    emit changed();
}
