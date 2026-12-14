#include "backend.h"
#include "interfacepreferences.h"
#include <QGuiApplication>
#include <QClipboard>
#include <QImage>
#include <QDateTime>
#include <QDesktopServices>

bool StingerBackend::jokerMode()const{return InterfacePreferences::open().value("stinger/joker",false).toBool();}
bool StingerBackend::reducedMotion()const{return InterfacePreferences::open().value("stinger/reducedMotion",false).toBool();}
void StingerBackend::setJokerMode(bool on){InterfacePreferences::open().setValue("stinger/joker",on);emit changed();}
void StingerBackend::setReducedMotion(bool on){InterfacePreferences::open().setValue("stinger/reducedMotion",on);emit changed();}
bool StingerBackend::copyPicture(const QString &source){
    if(m_private||m_publicSuppressed||source.isEmpty())return false;
    bool loaded=false;
    for(const auto &row:m_messages){const auto m=row.toMap();if(m.value("imageState")=="loaded"&&m.value("imageSource")==source){loaded=true;break;}}
    if(!loaded||!source.startsWith("data:image/png;base64,"))return false;
    const auto image=QImage::fromData(QByteArray::fromBase64(source.mid(22).toLatin1()),"PNG");
    if(image.isNull())return false;
    QGuiApplication::clipboard()->setImage(image);
    m_status=tr("Picture copied");emit changed();return true;
}

void StingerBackend::addActivity(const QString &text){
    if(m_private||m_publicSuppressed||text.isEmpty())return;
    m_activity=(m_activity+"\n"+text.left(20000)).right(30000).trimmed();
    m_activityUpdated=QDateTime::currentMSecsSinceEpoch();
}

QVariantList StingerBackend::jokerLinks()const {
    QVariantList links;auto settings=InterfacePreferences::open(true);
    for(int i=0;i<3;++i)links.append(QVariantMap{{"label",settings.value(QString("stinger/links/%1/name").arg(i),"")},{"url",settings.value(QString("stinger/links/%1/url").arg(i),"")}});
    return links;
}
bool StingerBackend::saveJokerLink(int index,const QString &label,const QString &address){
    if(m_private||m_publicSuppressed||index<0||index>2)return false;
    const auto name=label.trimmed(),raw=address.trimmed();const QUrl url(raw,QUrl::StrictMode);
    if(!raw.isEmpty()&&(name.isEmpty()||name.size()>60||raw.size()>2048||!url.isValid()||url.host().isEmpty()||!url.userInfo().isEmpty()||(url.scheme()!="http"&&url.scheme()!="https")))return false;
    auto settings=InterfacePreferences::open(true);settings.setValue(QString("stinger/links/%1/name").arg(index),raw.isEmpty()?QString():name);settings.setValue(QString("stinger/links/%1/url").arg(index),raw);settings.sync();emit jokerLinksChanged();return settings.status()==QSettings::NoError;
}
void StingerBackend::openJokerLink(int index){
    if(m_private||m_publicSuppressed||index<0||index>2)return;
    const auto raw=jokerLinks()[index].toMap().value("url").toString();const QUrl url(raw,QUrl::StrictMode);
    if(url.isValid()&&!url.host().isEmpty()&&url.userInfo().isEmpty()&&(url.scheme()=="http"||url.scheme()=="https"))QDesktopServices::openUrl(url);
}

QString StingerBackend::savedChatModel()const{
    if(m_private||m_publicSuppressed)return {};
    for(const auto &entry:m_chats){const auto chat=entry.toMap();if(chat.value("id").toString()==m_currentChat)return chat.value("model").toString().left(200);}
    return {};
}

void StingerBackend::appendPrank(const QJsonObject &event,bool sound){
    if(m_private||m_publicSuppressed||event["private"].toBool())return;
    const auto row=event.toVariantMap();if(sound?!m_soundboard.rememberSound(row):!m_joker.rememberPage(row))return;
    const auto id=event["id"].toString(),kind=sound?QString("sound"):QString("gag");
    for(auto v:m_messages){auto old=v.toMap();if(old["kind"]==kind&&old["prankId"]==id)return;}
    m_messages.append({{"role",tr("Assistant")},{"kind",kind},{"prankId",id},{"body",event[sound?"label":"title"].toString().left(200)}});
    while(m_messages.size()>250)m_messages.removeFirst();
}
