#include "backend.h"
#include "replyformat.h"
#include <QJsonArray>
#include <QRegularExpression>
#include <QNetworkReply>
#include <QImageReader>
#include <QImage>
#include <QBuffer>
#include <QUuid>

namespace {
bool publicImagePath(const QString &path){
    static const QRegularExpression allowed("\\A/api/image/normal/[0-9a-f]{32}-[1-4]\\z");
    return allowed.match(path).hasMatch();
}
constexpr qint64 DownloadLimit=8*1024*1024;
constexpr qsizetype CacheLimit=24*1024*1024; // Data-URL characters; at most 48 MiB of UTF-16.
}

void StingerBackend::appendImages(const QJsonObject &event){
    if(m_private || event.value("private").toBool())return;
    const auto images=event.value("images").toArray();
    for(int i=0;i<qMin(4,images.size());++i){
        const QString path=images[i].toObject().value("url").toString();
        if(!publicImagePath(path)){append(tr("Notice"),tr("The assistant returned an unsupported picture link."));continue;}
        bool known=false;for(const auto &v:m_messages)if(v.toMap().value("imagePath")==path){known=true;break;}
        if(known)continue;
        m_messages.append(QVariantMap{{"role",tr("Assistant")},{"kind","image"},
            {"body",event.value("prompt").toString().left(4000)},
            {"imageKey",QUuid::createUuid().toString(QUuid::Id128)},{"imagePath",path},
            {"imageSource",QString()},{"imageState","new"},{"imageError",QString()},
            {"imageCaption",tr("Picture %1 · Seed %2 · %3").arg(i+1).arg(event.value("seed").toVariant().toString().left(32),event.value("size").toString().left(100))}});
        while(m_messages.size()>250)m_messages.removeFirst();
    }
    refreshReplyPictures();
}

void StingerBackend::cancelPictureLoads(){
    ++m_imageGeneration;
    for(auto reply:m_imageReplies){if(reply){reply->disconnect(this);reply->abort();reply->deleteLater();}}
    m_imageReplies.clear();m_imageQueue.clear();
    for(int i=0;i<m_messages.size();++i){auto m=m_messages.at(i).toMap();if(m.value("imageState")=="loading"){m["imageState"]="new";m_messages.replace(i,m);}}
}

// Defer automatic loads until QML finishes constructing its list delegates.
// Updating the message list from Component.onCompleted causes a binding loop.
void StingerBackend::requestPicture(const QString &key){
    QTimer::singleShot(0,this,[this,key]{loadPicture(key);});
}

void StingerBackend::loadPicture(const QString &key){
    if(m_private||m_publicSuppressed||m_imageOrigin.isEmpty()||m_imageQueue.size()>=16)return;
    for(int i=0;i<m_messages.size();++i){
        auto m=m_messages.at(i).toMap();if(m.value("imageKey").toString()!=key)continue;
        const auto state=m.value("imageState").toString();
        if(!publicImagePath(m.value("imagePath").toString())||state=="loading"||state=="loaded")return;
        m["imageState"]="loading";m["imageError"]=QString();m_messages.replace(i,m);
        m_imageQueue.enqueue(key);emit changed();startPictureLoads();return;
    }
}

void StingerBackend::startPictureLoads(){
    if(m_private||m_publicSuppressed)return;
    while(!m_imageQueue.isEmpty() && m_imageReplies.size()<2){
        const auto key=m_imageQueue.dequeue();QString path;
        for(const auto &v:m_messages){const auto m=v.toMap();if(m.value("imageKey")==key){path=m.value("imagePath").toString();break;}}
        if(!publicImagePath(path))continue;
        QNetworkRequest request(QUrl(m_imageOrigin+path));
        request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
        request.setTransferTimeout(15000);request.setRawHeader("Accept","image/png");
        auto *reply=m_imageNetwork.get(request);m_imageReplies.insert(key,reply);
        const int generation=m_imageGeneration;
        connect(reply,&QNetworkReply::metaDataChanged,this,[reply]{if(reply->header(QNetworkRequest::ContentLengthHeader).toLongLong()>DownloadLimit)reply->abort();});
        connect(reply,&QNetworkReply::readyRead,this,[reply]{if(reply->bytesAvailable()>DownloadLimit)reply->abort();});
        connect(reply,&QNetworkReply::finished,this,[this,reply,key,generation]{
            reply->deleteLater();if(generation!=m_imageGeneration)return;
            m_imageReplies.remove(key);
            const auto bytes=reply->isOpen()?reply->readAll():QByteArray();QString source,error;
            if(reply->error()!=QNetworkReply::NoError || reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()!=200 || bytes.size()>DownloadLimit)
                error=tr("Picture unavailable. You can retry loading it.");
            else if(!bytes.startsWith(QByteArray::fromHex("89504e470d0a1a0a")))error=tr("The picture is not a valid PNG.");
            else {
                QBuffer input;input.setData(bytes);input.open(QIODevice::ReadOnly);
                QImageReader reader(&input,"PNG");const auto size=reader.size();
                if(size.width()<1||size.height()<1||size.width()>4096||size.height()>4096||qint64(size.width())*size.height()>8*1024*1024)
                    error=tr("This picture is too large for the preview.");
                else {
                    if(size.width()>1600||size.height()>1600)reader.setScaledSize(size.scaled(1600,1600,Qt::KeepAspectRatio));
                    const auto image=reader.read();
                    if(image.isNull())error=tr("The picture is not a valid PNG.");
                    else {QByteArray png;QBuffer output(&png);output.open(QIODevice::WriteOnly);image.save(&output,"PNG");source="data:image/png;base64,"+QString::fromLatin1(png.toBase64());}
                }
            }
            pictureResult(key,source,error);startPictureLoads();
        });
    }
}

void StingerBackend::pictureResult(const QString &key,const QString &source,const QString &error){
    qsizetype used=source.size();for(const auto &v:m_messages)used+=v.toMap().value("imageSource").toString().size();
    for(int i=0;i<m_messages.size();++i){
        auto m=m_messages.at(i).toMap();const auto old=m.value("imageSource").toString();
        if(used>CacheLimit&&!old.isEmpty()&&m.value("imageKey")!=key){
            used-=old.size();m["imageSource"]=QString();m["imageState"]="evicted";m_messages.replace(i,m);
        }
    }
    for(int i=0;i<m_messages.size();++i){
        auto m=m_messages.at(i).toMap();if(m.value("imageKey")!=key)continue;
        m["imageSource"]=source;m["imageState"]=source.isEmpty()?"failed":"loaded";m["imageError"]=error;m_messages.replace(i,m);break;
    }
    refreshReplyPictures();emit changed();
}

void StingerBackend::appendVideo(const QJsonObject &event){
    if(m_private||event.value("private").toBool())return;
    const auto path=event.value("url").toString();
    if(!PublicVideo::validPath(path)){if(!path.isEmpty())append(tr("Notice"),tr("The assistant returned an unsupported video link."));return;}
    for(const auto &v:m_messages)if(v.toMap().value("videoPath")==path)return;
    m_messages.append(QVariantMap{{"role",tr("Assistant")},{"kind","video"},{"body",tr("Generated video")},{"videoPath",path}});
    while(m_messages.size()>250)m_messages.removeFirst();
    refreshReplyPictures();
}

QSet<QString> StingerBackend::loadedPicturePaths() const {
    QSet<QString> paths;
    if(m_private)return paths;
    for(const auto &v:m_messages){const auto row=v.toMap();
        const auto path=row.value("imagePath").toString();
        if(row.value("kind")=="image"&&row.value("imageState")=="loaded"&&
           !row.value("imageSource").toString().isEmpty()&&publicImagePath(path))paths.insert(path);
    }
    return paths;
}
void StingerBackend::refreshReplyPictures(){
    if(m_private||m_deferHistoryFormatting)return;
    const auto paths=loadedPicturePaths();
    if(paths==m_formattedPicturePaths)return;
    m_formattedPicturePaths=paths;
    for(int i=0;i<m_messages.size();++i){auto row=m_messages.at(i).toMap();
        if(!row.value("formatReply").toBool()||row.value("formatPending").toBool()||!row.value("body").toString().contains('!'))continue;
        row["richBody"]=ReplyFormat::render(row.value("body").toString(),paths);m_messages.replace(i,row);
    }
}
