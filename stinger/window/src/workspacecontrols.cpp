#include "windowtarget.h"
#include "appcontrols.h"
#include <QJsonArray>
#include <QUrl>
#include <QImageReader>
#include <QBuffer>
#include <QImage>
#include <QGuiApplication>
#include <QClipboard>

namespace {
bool localPath(const QString &s){return s.startsWith('/')&&!s.contains(QChar::Null)&&s.size()<=4000;}
QString query(const QString &route,const QString &path){return route+"?path="+QString::fromLatin1(QUrl::toPercentEncoding(path));}
bool hasPath(const QVariantList &rows,const QString &path){for(auto r:rows)if(r.toMap().value("path").toString()==path)return true;return false;}
}
void AppControls::clearWorkspace(){m_folder.clear();m_preview.clear();m_previewImage.clear();emit workspaceChanged();}
void AppControls::loadFolder(const QString &path){
    if(!available()||working())return;
    if(!path.isEmpty()&&(!localPath(path)||!(path==m_folder.value("path").toString()||path==m_folder.value("parent").toString()||hasPath(m_folder.value("folders").toList(),path))))return;
    m_preview.clear();m_previewImage.clear();emit workspaceChanged();
    request("GET",query(WindowTarget::api("files"),path),{},[this,path](int code,const QJsonObject &body,bool uncertain){
        if(uncertain||code!=200)return;
        if((path.isEmpty()?body.value("path").toString()!=path:!localPath(body.value("path").toString()))||!body.value("folders").isArray()||!body.value("files").isArray()||!body.value("more").isBool()){
            fail(tr("The folder response is invalid."));return;
        }
        auto parent=body.value("parent");if(!(parent.isNull()||parent.isString())||(!parent.toString().isEmpty()&&!localPath(parent.toString()))){fail(tr("The folder response is invalid."));return;}
        for(const auto &key:{"folders","files"})for(auto r:body.value(key).toArray()){
            auto row=r.toObject();if(!row.value("name").isString()||!localPath(row.value("path").toString())){fail(tr("The folder response is invalid."));return;}
        }
        m_folder=body.toVariantMap();emit workspaceChanged();
    });
}
void AppControls::previewFile(const QString &path){
    if(!available()||working()||!hasPath(m_folder.value("files").toList(),path)||!localPath(path))return;
    m_preview.clear();m_previewImage.clear();emit workspaceChanged();
    request("GET",query(WindowTarget::api("file"),path),{},[this,path](int code,const QJsonObject &body,bool uncertain){
        if(uncertain||code!=200)return;
        if(body.value("path").toString()!=path||!body.value("name").isString()||!body.value("text").isString()||!body.value("cut").isBool()||!QStringList{"text","document","picture","other"}.contains(body.value("kind").toString())){
            fail(tr("The file response is invalid."));return;
        }
        m_preview=body.toVariantMap();emit workspaceChanged();
        if(body.value("kind")=="picture")loadPreviewImage(path);
    });
}
void AppControls::loadPreviewImage(const QString &path){
    if(!available()||working())return;
    m_working=true;m_status=tr("Loading picture…");emit changed();
    QNetworkRequest req(QUrl(m_origin+(path.startsWith("/api/image/normal/")?path:query(WindowTarget::api("picture"),path))));req.setTransferTimeout(20000);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    auto *reply=m_network.get(req);m_reply=reply;const int generation=m_generation;
    connect(reply,&QNetworkReply::readyRead,this,[reply]{if(reply->bytesAvailable()>30000000)reply->abort();});
    connect(reply,&QNetworkReply::finished,this,[this,reply,generation,path]{
        reply->deleteLater();if(m_reply==reply)m_reply=nullptr;if(generation!=m_generation)return;
        m_working=false;auto raw=reply->isOpen()?reply->readAll():QByteArray();
        if(!available()||m_preview.value("path").toString()!=path){emit changed();return;}
        QBuffer bytes(&raw);bytes.open(QIODevice::ReadOnly);QImageReader reader(&bytes);const auto size=reader.size();
        if(reply->error()!=QNetworkReply::NoError||reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()!=200||raw.size()>30000000||!QStringList{"png","jpeg","gif","webp"}.contains(QString::fromLatin1(reader.format()))||!size.isValid()||qint64(size.width())*size.height()>32000000){fail(tr("This picture could not be previewed."));return;}
        reader.setAutoTransform(true);if(!path.startsWith("/api/image/normal/"))reader.setScaledSize(size.scaled(1600,1200,Qt::KeepAspectRatio));const auto pic=reader.read();
        QByteArray png;QBuffer out(&png);out.open(QIODevice::WriteOnly);
        if(pic.isNull()||!pic.save(&out,"PNG")){fail(tr("This picture could not be previewed."));return;}
        m_previewImage="data:image/png;base64,"+QString::fromLatin1(png.toBase64());m_status.clear();emit workspaceChanged();emit changed();
    });
}
void AppControls::freeCard(){
    request("POST",WindowTarget::api("card"),{},[this](int code,const QJsonObject &body,bool uncertain){
        if(code==200&&!uncertain){if(body.value("ok")!=true){fail(tr("The result was not confirmed. Reload and check before trying again."));return;}m_status=body.value("message").toString();}
    });
}
void AppControls::openBrowser(const QString &cid){
    if(cid.isEmpty())return;
    request("POST",WindowTarget::api("browser"),{{"cid",cid},{"url",""}},[this](int code,const QJsonObject &body,bool uncertain){
        if(code==200&&!uncertain){if(body.value("ok")!=true){fail(tr("The result was not confirmed. Reload and check before trying again."));return;}m_status=body.value("message").toString();}
    });
}

void AppControls::galleryPicture(const QString &url){
    if(!available()||working())return;
    for(const auto &v:m_gallery){const auto row=v.toMap();if(row.value("kind")=="picture"&&row.value("url")==url){
        clearWorkspace();m_preview={{"path",url},{"kind","picture"}};loadPreviewImage(url);return;
    }}
}
void AppControls::copyPreviewPicture(){
    if(!available()||m_previewImage.isEmpty())return;
    const auto image=QImage::fromData(QByteArray::fromBase64(m_previewImage.mid(22).toLatin1()),"PNG");
    if(image.isNull())return;
    QGuiApplication::clipboard()->setImage(image);m_status=tr("Picture copied");emit changed();
}
