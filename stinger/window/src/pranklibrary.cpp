#include "pranklibrary.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QRegularExpression>
#include <QUuid>
#include <QDesktopServices>

PrankLibrary::PrankLibrary(QObject *parent,const QString &directory):QObject(parent),
    m_directory(directory.isEmpty()?QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)+"/stinger/gags":directory) {
    connect(&m_picker,&FilePicker::exportSelected,this,[this](const QUrl &url,int){
        auto recipe=m_export;m_export.clear();if(m_available&&!recipe.isEmpty())writeExport(recipe,url);
    });
    connect(&m_picker,&FilePicker::failed,this,[this](const QString &message){m_export.clear();if(m_available)report(message);});
}
void PrankLibrary::report(const QString &text){m_status=text;emit changed();}
void PrankLibrary::setAvailable(bool on){if(on==m_available)return;m_available=on;if(!on){m_pages.clear();m_export.clear();m_status.clear();}emit changed();}
QString PrankLibrary::path(const QString &id)const{
    if(!QRegularExpression("\\A[0-9a-f]{32}\\z").match(id).hasMatch())return {};
    return m_directory+"/"+id+".json";
}
bool PrankLibrary::validRecipe(const QVariantMap &r){
    if(!QStringList{"loading","quiz","reveal"}.contains(r.value("kind").toString()))return false;
    for(const auto &key:QStringList{"title","setup","reveal"}){
        if(r.value(key).metaType().id()!=QMetaType::QString)return false;
        auto value=r.value(key).toString();if(value.trimmed().isEmpty()||value.size()>(key=="title"?80:1000)||value.contains(QChar::Null))return false;
    }
    bool ok=false;int level=r.value("absurd",0).toInt(&ok);
    return ok&&level>=0&&level<=2;
}
QVariantMap PrankLibrary::load(const QString &id){
    if(!m_available)return {};
    auto filePath=path(id);if(filePath.isEmpty()||QFileInfo(filePath).isSymLink())return {};
    QFile f(filePath);if(!f.open(QIODevice::ReadOnly)||f.size()>16384)return {};
    auto r=QJsonDocument::fromJson(f.readAll()).object().toVariantMap();
    return validRecipe(r)?r:QVariantMap();
}
void PrankLibrary::refresh(){
    if(!m_available)return;
    m_pages.clear();const auto files=QDir(m_directory).entryInfoList({"*.json"},QDir::Files,QDir::Time);
    for(const auto &file:files){auto id=file.completeBaseName();auto r=load(id);if(r.isEmpty())continue;r["id"]=id;m_pages.append(r);if(m_pages.size()>=100)break;}
    emit changed();
}
QString PrankLibrary::save(const QVariantMap &recipe,const QString &existing){
    if(!m_available)return {};
    if(!validRecipe(recipe)){report(tr("Enter a title, setup and reveal. Keep each message under 1,000 characters."));return {};}
    QString id=existing.isEmpty()?QUuid::createUuid().toString(QUuid::Id128):existing;
    if(path(id).isEmpty()||QFileInfo(path(id)).isSymLink()||(!existing.isEmpty()&&load(existing).isEmpty())){report(tr("This saved gag is no longer available. Save a new copy."));return {};}
    if(existing.isEmpty()&&QDir(m_directory).entryList({"*.json"},QDir::Files).size()>=100){report(tr("Your library holds 100 gags. Remove one before saving another."));return {};}
    if(!QDir().mkpath(m_directory)){report(tr("Could not create your gag library."));return {};}
    QVariantMap clean;for(const auto &key:QStringList{"kind","title","setup","reveal","absurd"})clean[key]=recipe.value(key,key=="absurd"?QVariant(0):QVariant());
    QSaveFile f(path(id));auto data=QJsonDocument::fromVariant(clean).toJson();
    if(!f.open(QIODevice::WriteOnly)||f.write(data)!=data.size()||!f.commit()){report(tr("Could not save this gag."));return {};}
    refresh();report(tr("Saved in My gags on this PC."));return id;
}
bool PrankLibrary::remove(const QString &id){
    if(!m_available||load(id).isEmpty())return false;
    if(!QFile::remove(path(id))){report(tr("Could not remove this gag."));return false;}
    refresh();report(tr("Removed from My gags."));return true;
}
QByteArray PrankLibrary::html(const QVariantMap &recipe){
    if(!validRecipe(recipe))return {};
    auto data=QJsonDocument::fromVariant(recipe).toJson(QJsonDocument::Compact);
    data.replace("<","\\u003c");data.replace(">","\\u003e");data.replace("&","\\u0026");
    data.replace(QByteArray::fromHex("e280a8"),"\\u2028");data.replace(QByteArray::fromHex("e280a9"),"\\u2029");
    QByteArray result=R"HTML(<!doctype html>
<html lang="en"><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; script-src 'unsafe-inline'; style-src 'unsafe-inline'; base-uri 'none'; form-action 'none'">
<title>Joker creation</title>
<style>body{margin:0;background:#100d20;color:#f6f0ff;font:18px system-ui;min-height:100vh;display:grid;place-items:center}main{width:min(640px,86vw);padding:32px 0}h1{font-size:clamp(30px,7vw,58px);line-height:1.05;overflow-wrap:anywhere}p{white-space:pre-wrap;overflow-wrap:anywhere;line-height:1.6}small{color:#bcb2d6}button{background:#8df0c1;color:#101726;border:0;border-radius:12px;padding:14px 20px;margin:8px 8px 8px 0;font:inherit;cursor:pointer}button:focus-visible{outline:3px solid #f9b2ff;outline-offset:4px}progress{width:100%;accent-color:#8df0c1;height:24px}#answer{border-left:4px solid #f9b2ff;padding-left:20px}footer{margin-top:40px;font-size:14px}#exit{background:#3c304b;color:white}</style>
<main><small>JOKER · A playful creation</small><h1 id="title"></h1><p id="setup"></p><section id="stage"></section><p id="answer" role="status" hidden></p><button id="show">Reveal joke</button><button id="again">Start over</button><footer><button id="exit">Exit gag</button> Escape reveals the joke. No data is collected.</footer></main>
<script>
'use strict';const recipe=)HTML";
    result+=data;
    result+=R"HTML(;
const title=document.getElementById('title'),setup=document.getElementById('setup'),stage=document.getElementById('stage'),answer=document.getElementById('answer');
let timer;document.title=recipe.title;title.textContent=recipe.title;setup.textContent=recipe.setup;
function reveal(){clearInterval(timer);answer.textContent=recipe.reveal;answer.hidden=false;stage.replaceChildren();document.getElementById('show').disabled=true;}
function start(){clearInterval(timer);setup.textContent=recipe.setup;answer.hidden=true;stage.replaceChildren();document.getElementById('show').disabled=false;
 if(recipe.kind==='loading'){const bar=document.createElement('progress');bar.max=100;bar.value=0;bar.setAttribute('aria-label','Comically slow progress');const label=document.createElement('p');stage.append(bar,label);let value=0;const lines=['Consulting the loading committee…','Teaching a potato to calculate…','Negotiating with a tiny moon accountant…'];label.textContent=lines[recipe.absurd||0];timer=setInterval(()=>{value=Math.min(99,value+11);bar.value=value;if(value===99){clearInterval(timer);label.textContent='99%. The final percent has gone on holiday.';}},400);}
 else if(recipe.kind==='quiz'){const p=document.createElement('p');p.textContent='Choose your secret superpower:';stage.append(p);for(const choice of ['Finding snacks','Talking to houseplants','Expert napping']){const b=document.createElement('button');b.textContent=choice;b.onclick=reveal;stage.append(b);}}
 else {const b=document.createElement('button');b.textContent=['Open the dramatic reveal','Consult the confetti council','Release the cosmic party goose'][recipe.absurd||0];b.onclick=reveal;stage.append(b);}}
document.getElementById('show').onclick=reveal;document.getElementById('again').onclick=start;document.getElementById('exit').onclick=()=>{reveal();setup.textContent='Gag ended. You can close this page.';};document.addEventListener('keydown',e=>{if(e.key==='Escape')reveal();});start();
</script></html>)HTML";
    return result;
}
bool PrankLibrary::writeExport(const QVariantMap &recipe,const QUrl &destination){
    if(!m_available)return false;
    auto data=html(recipe);auto name=destination.toLocalFile();
    if(data.isEmpty()||!destination.isLocalFile()||!QDir::isAbsolutePath(name)||QFileInfo(name).isSymLink()||!name.endsWith(".html",Qt::CaseInsensitive)){report(tr("Choose a local file ending in .html."));return false;}
    QSaveFile f(name);if(!f.open(QIODevice::WriteOnly)||f.write(data)!=data.size()||!f.commit()){report(tr("Could not export this page."));return false;}
    report(tr("Exported a standalone HTML page. Open it in a browser; it works offline."));return true;
}
void PrankLibrary::exportPage(const QVariantMap &recipe){
    if(!m_available||!validRecipe(recipe)){if(m_available)report(tr("Complete your title, setup and reveal first."));return;}
    m_export=recipe;
    m_picker.exportDocument(QUrl::fromLocalFile(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)+"/joker-gag.html"));
}
void PrankLibrary::previewPage(const QVariantMap &recipe){
    if(!m_available)return;
    if(!m_preview)m_preview=std::make_unique<QTemporaryDir>();
    if(!m_preview->isValid())return;
    auto url=QUrl::fromLocalFile(m_preview->filePath(QUuid::createUuid().toString(QUuid::Id128)+".html"));
    if(writeExport(recipe,url))report(QDesktopServices::openUrl(url)?tr("Opened a browser preview. Close that browser tab when you are finished."):tr("Could not open your browser."));
}
