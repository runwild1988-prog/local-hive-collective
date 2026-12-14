#include "runtimeauth.h"
#include "appcontrols.h"
#include "windowtarget.h"
#include <QJsonDocument>
#include <QJsonArray>
#include <QNetworkProxy>
#include <QRegularExpression>
#include <cmath>
#include <QDesktopServices>

namespace {
bool fieldsValid(const QVariantList &fields){
    QSet<QString> keys;
    if(fields.size()>100)return false;
    for(const auto &v:fields){auto f=v.toMap();auto key=f.value("key").toString();
        if(!QRegularExpression("^[a-z][a-z0-9_]{0,63}$").match(key).hasMatch()||keys.contains(key)||!f.value("label").canConvert<QString>()||!QStringList{"text","long","number","switch","choice","list","image","clip","clips"}.contains(f.value("type").toString()))return false;
        keys.insert(key);
    }return true;
}
bool filename(const QString &name){return QRegularExpression("^[\\w-][\\w -]{0,58}\\.md$",QRegularExpression::UseUnicodePropertiesOption).match(name).hasMatch()&&!QStringList{"readme.md","index.md"}.contains(name.toLower());}
}
AppControls::AppControls(QObject *parent,const QString &origin):QObject(parent),m_origin(origin.isEmpty()?WindowTarget::origin():origin){
    QUrl u(m_origin);if(u.scheme()!="http"||u.host()!="127.0.0.1"||u.port()<1||!u.path().isEmpty()||!u.userInfo().isEmpty()||u.hasQuery()||u.hasFragment())m_origin.clear();
    m_network.setProxy(QNetworkProxy::NoProxy);
}
AppControls::~AppControls(){for(auto *r:m_network.findChildren<QNetworkReply*>()){r->disconnect(this);r->abort();}}
void AppControls::setAvailable(bool on){
    if(m_available==on)return;
    m_available=on;
    if(!on){m_skills.clear();m_canMakeSkills=false;m_skillsReady=false;emit skillsChanged();++m_generation;if(m_reply)m_reply->abort();m_working=false;m_mutating=false;m_gallery.clear();m_galleryMore=false;emit galleryChanged();m_groups.clear();m_elsewhere.clear();m_files.clear();m_makers.clear();m_shelf.clear();m_status.clear();m_noteSummary.clear();m_pages.clear();m_page.clear();m_pageText.clear();m_pageVersion=0;clearComparison();clearWorkspace();emit pagesLoaded();emit pageLoaded();emit pageTextLoaded();emit reset();emit settingsLoaded();emit filesLoaded();emit makersLoaded();}
    emit changed();
}
void AppControls::fail(const QString &s){m_status=s.left(1500);emit changed();}
void AppControls::request(const QByteArray &method,const QString &path,const QJsonObject &body,std::function<void(int,const QJsonObject &,bool)> done){
    if(!available()||working())return;
    const auto data=QJsonDocument(body).toJson(QJsonDocument::Compact);
    if(data.size()>390000){fail(tr("That request is too long. Shorten the text before saving."));return;}
    m_working=true;m_mutating=method!="GET";m_status=tr("Working…");emit changed();
    QNetworkRequest req(QUrl(m_origin+path));req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);req.setTransferTimeout(20000);
    RuntimeAuth::apply(req);req.setRawHeader("Origin",m_origin.toUtf8());req.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");
    auto *reply=method=="GET"?m_network.get(req):m_network.sendCustomRequest(req,method,data);m_reply=reply;const int generation=m_generation;
    connect(reply,&QNetworkReply::readyRead,this,[reply]{if(reply->bytesAvailable()>4*1024*1024)reply->abort();});
    connect(reply,&QNetworkReply::finished,this,[this,reply,generation,done,method]{
        reply->deleteLater();if(m_reply==reply)m_reply=nullptr;if(generation!=m_generation)return;
        auto raw=reply->isOpen()?reply->readAll():QByteArray();auto doc=QJsonDocument::fromJson(raw);const auto body=doc.object();
        int code=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const bool uncertain=code==0||raw.size()>4*1024*1024||(code>=200&&code<300&&!doc.isObject());
        m_working=false;m_mutating=false;
        if(body.contains("ok")&&!body["ok"].toBool()&&code==200)code=409;
        if(uncertain||code>=300||code<200){
            m_status=body.value("message").toString(method=="GET"?tr("Could not load this page. Refresh to try again."):tr("The result was not confirmed. Reload and check before trying again."));
            if(code==404)m_status=tr("This connection does not provide this feature.");
            done(code,body,uncertain);emit changed();return;
        }
        m_status.clear();done(code,body,false);emit changed();
    });
}
bool AppControls::normalize(const QVariantList &fields,const QVariantMap &values,QJsonObject &out,QString &error,bool conditional){
    if(!fieldsValid(fields)){error=tr("This form is not supported.");return false;}
    QSet<QString> known;for(auto f:fields)known.insert(f.toMap()["key"].toString());
    for(auto i=values.cbegin();i!=values.cend();++i)if(!known.contains(i.key())){error=tr("Refresh this form before saving.");return false;}
    for(auto fvalue:fields){auto f=fvalue.toMap();auto key=f["key"].toString();auto type=f["type"].toString();
        bool applies=true;auto only=f.value("only").toMap();
        for(auto it=only.cbegin();it!=only.cend();++it)if(!it.value().toList().contains(values.value(it.key())))applies=false;
        if(conditional&&!applies)continue;
        if(!values.contains(key))continue;
        QVariant v=values[key];
        const bool empty=(!v.isValid()||v.isNull()||(v.metaType().id()==QMetaType::QString&&v.toString().trimmed().isEmpty())||(v.metaType().id()==QMetaType::QVariantList&&v.toList().isEmpty()));
        auto bad=[&]{error=tr("Check “%1” and its allowed value.").arg(f["label"].toString());return false;};
        if(empty&&conditional){if(f.value("required").toBool())return bad();continue;}
        if(type=="number") {if(v.metaType().id()==QMetaType::Bool)return bad();bool ok=false;double n=v.toDouble(&ok);if(!ok||!std::isfinite(n)||(f.contains("min")&&n<f["min"].toDouble())||(f.contains("max")&&n>f["max"].toDouble())||(f.value("step").toDouble()==1&&n!=std::floor(n)))return bad();out[key]=n;}
        else if(type=="switch") {if(v.metaType().id()!=QMetaType::Bool)return bad();out[key]=v.toBool();}
        else if(type=="choice") {bool found=false;for(auto c:f.value("choices").toList())if(c.toMap().value("value")==v)found=true;if(!found)return bad();out[key]=QJsonValue::fromVariant(v);}
        else if(type=="list"||type=="clips") {QVariantList rows=v.metaType().id()==QMetaType::QString?QVariantList():v.toList();if(v.metaType().id()==QMetaType::QString){for(auto line:v.toString().split('\n'))if(!line.trimmed().isEmpty())rows.append(line.trimmed());}if(type=="clips"&&((f.contains("min")&&rows.size()<f["min"].toInt())||(f.contains("max")&&rows.size()>f["max"].toInt())))return bad();out[key]=QJsonArray::fromVariantList(rows);}
        else {auto t=v.toString();if(f.contains("max")&&t.size()>f["max"].toInt())return bad();out[key]=t;}
    }
    if(conditional){for(auto fv:fields){auto f=fv.toMap();bool applies=true;auto only=f.value("only").toMap();for(auto it=only.cbegin();it!=only.cend();++it)if(!it.value().toList().contains(values.value(it.key())))applies=false;if(applies&&f.value("required").toBool()&&!out.contains(f["key"].toString())){error=tr("Fill in “%1”.").arg(f["label"].toString());return false;}}}
    return true;
}
bool AppControls::settingsResponse(const QJsonObject &body){
    if(!body.value("groups").isArray()||!body.value("elsewhere").isArray()){fail(tr("The settings response is invalid."));return false;}
    for(auto gv:body["groups"].toArray()){auto g=gv.toObject();if(!g["fields"].isArray()||!fieldsValid(g["fields"].toArray().toVariantList())){fail(tr("The settings response is invalid."));return false;}}
    m_groups=body["groups"].toArray().toVariantList();m_elsewhere=body["elsewhere"].toArray().toVariantList();emit settingsLoaded();return true;
}
void AppControls::loadSettings(){if(!available()||working())return;m_groups.clear();m_elsewhere.clear();emit settingsLoaded();request("GET",WindowTarget::api("settings"),{},[this](int code,const QJsonObject &b,bool u){if(code==200&&!u)settingsResponse(b);});}
void AppControls::saveSettings(const QVariantMap &values){
    if(!available()||working()||m_groups.isEmpty())return;
    QVariantList fields;for(auto g:m_groups)fields.append(g.toMap().value("fields").toList());QJsonObject changes;QString error;
    if(!normalize(fields,values,changes,error,false)){fail(error);return;}
    request("POST",WindowTarget::api("settings"),{{"changes",changes}},[this](int code,const QJsonObject &b,bool u){if(code==200&&!u&&b["ok"].toBool()&&settingsResponse(b))m_status=b["message"].toString(tr("Saved."));});
}
void AppControls::loadFiles(const QString &shelf){
    if(!available()||working()||!QStringList{"instructions","notes"}.contains(shelf))return;
    m_shelf=shelf;m_files.clear();m_noteSummary.clear();emit filesLoaded();
    request("GET",WindowTarget::api("")+shelf,{},[this](int code,const QJsonObject &b,bool u){if(code!=200||u)return;if(!b["files"].isArray()){fail(tr("The file list is invalid."));return;}
        for(auto fv:b["files"].toArray()){auto f=fv.toObject();if(!filename(f["name"].toString())||!f["text"].isString()||!f["version"].isString()){fail(tr("The file list is invalid."));return;}}
        m_files=b["files"].toArray().toVariantList();m_noteSummary=tr("%1 characters in these files.").arg(b["chars"].toInteger());if(b["warn_over"].toInt()>0&&b["chars"].toInt()>b["warn_over"].toInt())m_noteSummary+=tr(" Long instructions leave less room for conversation.");emit filesLoaded();});
}
void AppControls::saveFile(const QString &name,const QString &text,const QString &version,bool usual){
    if(!available()||working()||m_shelf.isEmpty())return;
    if(!filename(name)){fail(tr("Use a short name ending in .md, with letters, numbers, spaces, - or _."));return;}
    QJsonObject body=usual?QJsonObject{{"usual",true}}:QJsonObject{{"text",text}};if(!version.isEmpty())body["version"]=version;
    request("PUT",WindowTarget::api("")+m_shelf+"/"+QString::fromLatin1(QUrl::toPercentEncoding(name)),body,[this](int code,const QJsonObject &b,bool u){if(code!=200||u||!b["ok"].toBool())return;auto f=b["file"].toObject();if(!filename(f["name"].toString())||!f["text"].isString()||!f["version"].isString()){fail(tr("The saved file was not confirmed. Reload to check."));return;}bool found=false;for(auto &v:m_files)if(v.toMap()["name"]==f["name"].toVariant()){v=f.toVariantMap();found=true;break;}if(!found)m_files.append(f.toVariantMap());m_status=tr("Saved. The assistant will use it from the next message.");emit fileSaved(f.toVariantMap());emit filesLoaded();});
}
void AppControls::deleteFile(const QString &name,const QString &version){
    if(!available()||working()||m_shelf.isEmpty()||!filename(name)||version.isEmpty())return;
    request("DELETE",WindowTarget::api("")+m_shelf+"/"+QString::fromLatin1(QUrl::toPercentEncoding(name))+"?version="+QString::fromLatin1(QUrl::toPercentEncoding(version)),{},[this,name](int code,const QJsonObject &b,bool u){if(code!=200||u||!b["ok"].toBool())return;for(int i=0;i<m_files.size();++i)if(m_files[i].toMap()["name"].toString()==name){m_files.removeAt(i);break;}m_status=tr("File removed from this copy.");emit fileDeleted();emit filesLoaded();});
}
QVariantList AppControls::makers()const{
    QVariantList out;for(auto value:m_makers){auto m=value.toMap();auto what=m["what"].toString();if(m_jokerAllowed||(m["group"].toString()!="joker"&&what!="meme"&&what!="sound"))out.append(value);}return out;
}
void AppControls::setJokerAllowed(bool allowed){if(m_jokerAllowed==allowed)return;m_jokerAllowed=allowed;emit makersLoaded();}
void AppControls::loadMakers(){if(!available()||working())return;m_makers.clear();emit makersLoaded();request("GET",WindowTarget::api("catalog"),{},[this](int code,const QJsonObject &b,bool u){if(code!=200||u)return;if(!b["make"].isArray()){fail(tr("Media creation is unavailable on this connection."));return;}for(auto v:b["make"].toArray()){auto m=v.toObject();if(!m["what"].isString()||!m["title"].isString()||!m["fields"].isArray()||!fieldsValid(m["fields"].toArray().toVariantList())){fail(tr("The media form is invalid."));return;}}m_makers=b["make"].toArray().toVariantList();emit makersLoaded();});}
bool AppControls::make(const QString &cid,const QString &what,const QVariantMap &values){
    if(!available()||working()||cid.isEmpty())return false;
    QVariantList fields;bool found=false;for(auto m:makers())if(m.toMap()["what"].toString()==what){fields=m.toMap()["fields"].toList();found=true;}
    if(!found)return false;
    QJsonObject body;QString error;if(!normalize(fields,values,body,error,true)){fail(error);return false;}
    body["cid"]=cid;body["what"]=what;
    if(QJsonDocument(body).toJson().size()>390000){fail(tr("That request is too long. Shorten the text before saving."));return false;}
    request("POST",WindowTarget::api("make"),body,[this](int code,const QJsonObject &b,bool u){bool ok=code==200&&!u&&b["ok"].toBool()&&b["text"].isString();if(ok)m_status=tr("Started. Follow the result in the chat; Stop cancels it.");emit mediaFinished(ok,ok?b["text"].toString():m_status,u||(code==200&&!ok));});return true;
}

namespace {
bool pageId(const QString &id){return QRegularExpression("^[0-9a-f]{12}$").match(id).hasMatch();}
bool pageKind(const QString &kind){return QStringList{"html","markdown","svg","text"}.contains(kind);}
}
void AppControls::loadPages(){
    if(!available()||working())return;
    m_pages.clear();m_page.clear();m_pageText.clear();m_pageVersion=0;clearComparison();
    emit pagesLoaded();emit pageLoaded();emit pageTextLoaded();
    request("GET","/api/artifacts",{},[this](int code,const QJsonObject &b,bool u){
        if(code!=200||u)return;
        if(!b["items"].isArray()){fail(tr("The saved pages response is invalid."));return;}
        QVariantList rows;
        for(auto v:b["items"].toArray()){
            auto o=v.toObject();
            if(!pageId(o["id"].toString())||!pageKind(o["kind"].toString())||!o["title"].isString()||o["latest"].toInt()<1){fail(tr("The saved pages response is invalid."));return;}
            rows.append(o.toVariantMap());
        }
        m_pages=rows;emit pagesLoaded();
    });
}
void AppControls::loadPage(const QString &id){
    if(!available()||working()||!pageId(id))return;
    bool found=false;for(auto v:m_pages)if(v.toMap()["id"].toString()==id)found=true;if(!found)return;
    m_page.clear();m_pageText.clear();m_pageVersion=0;clearComparison();emit pageLoaded();emit pageTextLoaded();
    request("GET","/api/artifacts/"+id,{},[this,id](int code,const QJsonObject &b,bool u){
        if(code!=200||u)return;
        if(b["id"].toString()!=id||!pageKind(b["kind"].toString())||!b["title"].isString()||!b["versions"].isArray()){fail(tr("The saved pages response is invalid."));return;}
        QSet<int> seen;
        for(auto v:b["versions"].toArray()){auto o=v.toObject();int n=o["v"].toInt();if(n<1||o["v"].toDouble()!=n||seen.contains(n)){fail(tr("The saved pages response is invalid."));return;}seen.insert(n);}
        m_page=b.toVariantMap();emit pageLoaded();
    });
}
void AppControls::loadPageVersion(int version){
    if(!available()||working()||m_page.isEmpty())return;
    bool found=false;for(auto v:m_page["versions"].toList())if(v.toMap()["v"].toInt()==version)found=true;if(!found)return;
    const QString id=m_page["id"].toString();m_pageText.clear();m_pageVersion=0;clearComparison();emit pageTextLoaded();
    request("GET","/api/artifacts/"+id+"/"+QString::number(version)+"/source",{},[this,id,version](int code,const QJsonObject &b,bool u){
        if(code!=200||u)return;
        if(b["id"].toString()!=id||b["v"].toInt()!=version||b["kind"].toString()!=m_page["kind"].toString()||!b["text"].isString()){fail(tr("The page version was not confirmed."));return;}
        m_pageText=b["text"].toString();m_pageVersion=version;emit pageTextLoaded();
    });
}
void AppControls::openPageVersion(){
    if(!available()||working()||m_pageVersion<1||!pageId(m_page["id"].toString()))return;
    m_status=QDesktopServices::openUrl(QUrl(m_origin+"/artifact/"+m_page["id"].toString()+"/"+QString::number(m_pageVersion)))?tr("Opened document in browser"):tr("Could not open the document");emit changed();
}

void AppControls::clearComparison(){m_pageComparison.clear();m_comparedVersion=0;emit comparisonLoaded();}
void AppControls::comparePageVersion(int version){
    if(!available()||working()||m_pageVersion<1||version==m_pageVersion)return;
    bool found=false;for(const auto &v:m_page["versions"].toList())if(v.toMap()["v"].toInt()==version)found=true;
    if(!found)return;
    clearComparison();const QString id=m_page["id"].toString();const int before=m_pageVersion;
    request("GET","/api/artifacts/"+id+"/"+QString::number(version)+"/source",{},[this,id,before,version](int code,const QJsonObject &b,bool u){
        if(code!=200||u)return;
        if(b["id"].toString()!=id||b["v"].toDouble()!=version||b["kind"].toString()!=m_page["kind"].toString()||!b["text"].isString()||m_pageVersion!=before){fail(tr("The page version was not confirmed."));return;}
        const bool selectedIsOlder=before<version;
        m_pageComparison=tr("Version %1 → Version %2").arg(qMin(before,version)).arg(qMax(before,version))+"\n"+
            (selectedIsOlder?compareText(m_pageText,b["text"].toString()):compareText(b["text"].toString(),m_pageText));
        m_comparedVersion=version;emit comparisonLoaded();
    });
}
QString AppControls::compareText(const QString &before,const QString &after){
    if(before==after)return tr("These versions have identical text.");
    const auto a=before.split('\n'),b=after.split('\n');
    int first=0,ae=a.size(),be=b.size();
    while(first<ae&&first<be&&a[first]==b[first])++first;
    while(ae>first&&be>first&&a[ae-1]==b[be-1]){--ae;--be;}
    // Bounded LCS: large rewrites remain readable as an explicit block replacement.
    const int n=ae-first,m=be-first;const bool detailed=qint64(n+1)*(m+1)<=1000000;
    QVector<int> lengths;if(detailed){
        lengths.resize((n+1)*(m+1));
        for(int i=n-1;i>=0;--i)for(int j=m-1;j>=0;--j)
            lengths[i*(m+1)+j]=a[first+i]==b[first+j]?1+lengths[(i+1)*(m+1)+j+1]:qMax(lengths[(i+1)*(m+1)+j],lengths[i*(m+1)+j+1]);
    }
    QString out;
    if(!detailed)out+=tr("Large change: showing the changed block as removed and added text.")+"\n";
    bool cut=false;
    auto line=[&](const QString &prefix,const QString &text){
        if(cut)return;
        const QString entry=prefix+text+"\n";
        if(out.size()+entry.size()>200000){out+=entry.left(qMax(0,200000-int(out.size())));cut=true;return;}
        out+=entry;
    };
    if(first>3)line("",tr("… %1 unchanged lines …").arg(first-3));
    for(int i=qMax(0,first-3);i<first;++i)line("  ",a[i]);
    int i=0,j=0;
    while((i<n||j<m)&&!cut){
        if(detailed&&i<n&&j<m&&a[first+i]==b[first+j]){line("  ",a[first+i]);++i;++j;}
        else if(i<n&&(!detailed||j==m||lengths[(i+1)*(m+1)+j]>=lengths[i*(m+1)+j+1])){line("− ",a[first+i]);++i;}
        else {line("+ ",b[first+j]);++j;}
    }
    for(int k=ae;k<qMin(ae+3,int(a.size()));++k)line("  ",a[k]);
    if(a.size()-ae>3)line("",tr("… %1 unchanged lines …").arg(a.size()-ae-3));
    if(cut)out+="\n"+tr("Comparison preview shortened at 200,000 characters. Read each version separately for the complete text.");
    return out;
}

void AppControls::loadGallery(bool more){
    if(!available()||working())return;
    QString path=WindowTarget::api("gallery?limit=60");
    if(more&&!m_gallery.isEmpty())path+="&before="+QString::number(m_gallery.last().toMap().value("made").toDouble(),'f',3);
    else {m_gallery.clear();m_galleryMore=false;emit galleryChanged();}
    request("GET",path,{},[this,more](int code,const QJsonObject &body,bool uncertain){
        if(code!=200||uncertain)return;
        if(!body.value("items").isArray()){fail(tr("The gallery response is invalid."));return;}
        QVariantList rows;
        for(const auto &v:body.value("items").toArray()){
            const auto row=v.toObject();const auto url=row.value("url").toString();const auto kind=row.value("kind").toString();
            const auto pattern=kind=="picture"?"^/api/image/normal/[0-9a-f]{32}-[1-4]$":kind=="video"?"^/api/video/normal/[0-9a-f]{32}$":"(?!)";
            if(!QRegularExpression(pattern).match(url).hasMatch()||!row.value("made").isDouble()){fail(tr("The gallery response is invalid."));return;}
            rows.append(row.toVariantMap());if(rows.size()>200){fail(tr("The gallery response is too large."));return;}
        }
        if(!more)m_gallery.clear();
        m_gallery+=rows;m_galleryMore=body.value("more").toBool();emit galleryChanged();
    });
}
