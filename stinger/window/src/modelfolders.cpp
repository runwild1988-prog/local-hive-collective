#include "windowtarget.h"
#include "publiccontrols.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QDir>
#include <QSet>

void PublicControls::refreshModelFolders(){if(permitted()&&!working()&&!m_recording)modelFolderRequest("GET");}
void PublicControls::chooseModelFolder(){if(permitted()&&!working()&&!m_recording)m_folderPicker.openFolder();}
void PublicControls::cancelModelFolderPicker(){m_folderPicker.cancel();m_programPicker.cancel();}
void PublicControls::chooseLlamaServer(){
    if(WindowTarget::release()&&permitted()&&!working()&&!m_recording)
        m_programPicker.openFile(tr("Find llama-server"),tr("Use this program"));
}
bool PublicControls::readLlamaServer(const QJsonObject &body,bool fromFolders){
    const auto found=body[fromFolders?"llama_server":"found"];
    const auto chosen=body[fromFolders?"llama_server_chosen":"chosen"];
    const auto path=body[fromFolders?"llama_server_path":"path"];
    const auto value=path.toString();
    const auto problem=body.value(fromFolders?"llama_server_problem":"problem");
    if(!found.isBool()||!chosen.isBool()||!path.isString()||value.size()>4096||value.contains(QChar::Null)||
       (!value.isEmpty()&&!QDir::isAbsolutePath(value))||(found.toBool()&&value.isEmpty())||
       (!problem.isUndefined()&&(!problem.isString()||problem.toString().size()>8192)))return false;
    QStringList suggestions;
    const auto offered=body.value("suggestions");
    if(!fromFolders&&!offered.isUndefined()){
        if(!offered.isArray()||offered.toArray().size()>5)return false;
        for(const auto entry:offered.toArray()){
            if(!entry.isString())return false;
            const auto candidate=entry.toString();
            if(candidate.isEmpty()||candidate.size()>4096||candidate.contains(QChar::Null)||!QDir::isAbsolutePath(candidate)||suggestions.contains(candidate))return false;
            suggestions.append(candidate);
        }
    }
    if(!fromFolders)m_llamaServerSuggestions=found.toBool()?QStringList{}:suggestions;
    else if(found.toBool())m_llamaServerSuggestions.clear();
    m_llamaServerKnown=true;m_llamaServerFound=found.toBool();m_llamaServerChosen=chosen.toBool();m_llamaServerPath=value;
    m_llamaServerProblem=problem.toString();
    return true;
}
void PublicControls::refreshLlamaServer(){
    if(!WindowTarget::release()||!permitted()||working())return;
    begin("llama-server",tr("Checking llama-server…"));
    jsonRequest("/stinger/llama-server",nullptr,15000,[this](int code,const QJsonObject &result){
        if(code!=200||!result["ok"].toBool()){
            fail(result["message"].toString(tr("The llama-server choice was not confirmed. Refresh before retrying.")));return;
        }
        if(!readLlamaServer(result,false)){fail(tr("The llama-server response is invalid."));return;}
        m_operation.clear();m_status=tr("Model folders updated");emit changed();
    });
}
bool PublicControls::setLlamaServerPath(const QString &path){
    if(!WindowTarget::release()||!permitted()||working()||m_recording)return false;
    if((!path.isEmpty()&&!QDir::isAbsolutePath(path))||path.size()>4096||path.contains(QChar::Null)){
        fail(tr("Choose a local llama-server program."));return false;
    }
    begin("llama-server",path.isEmpty()?tr("Forgetting the chosen program…"):tr("Checking llama-server…"));
    const QJsonObject body{{"path",path}};
    jsonRequest("/stinger/llama-server",&body,60000,[this](int code,const QJsonObject &result){
        if(code!=200||!result["ok"].toBool()){
            fail(result["message"].toString(tr("The llama-server choice was not confirmed. Refresh before retrying.")));return;
        }
        if(!readLlamaServer(result,false)){fail(tr("The llama-server response is invalid."));return;}
        m_operation.clear();m_status=tr("llama-server choice updated.");emit changed();
    });return true;
}
bool PublicControls::linkModelFolder(const QString &path){
    if(!permitted()||working()||m_recording)return false;
    if(!QDir::isAbsolutePath(path)||path.size()>4096||path.contains(QChar::Null)){
        fail(tr("Enter the full path to a local model folder."));return false;
    }
    modelFolderRequest("POST",path);return true;
}
void PublicControls::unlinkModelFolder(const QString &path){
    if(!permitted()||working()||m_recording)return;
    for(auto folder:m_modelFolders)if(folder.toMap()["path"].toString()==path){modelFolderRequest("DELETE",path);return;}
}
void PublicControls::modelFolderRequest(const QByteArray &method,const QString &path){
    begin("model-folders",method=="GET"?tr("Checking model folders…"):method=="POST"?tr("Reading models in the folder…"):tr("Unlinking model folder…"));
    auto req=request(WindowTarget::api("model-folders"),130000);req.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");
    auto *reply=method=="GET"?m_network.get(req):m_network.sendCustomRequest(req,method,QJsonDocument(QJsonObject{{"path",path}}).toJson(QJsonDocument::Compact));
    watch(reply,1024*1024,[this,method](int code,const QByteArray &raw){
        const auto doc=QJsonDocument::fromJson(raw);const auto body=doc.object();
        if(code!=200||!body["ok"].toBool()){
            fail(body["message"].toString(code==404?tr("This connection does not support model folders yet."):tr("Model folder update was not confirmed. Refresh before retrying.")));return;
        }
        const auto folders=body["folders"].toArray();bool valid=body["folders"].isArray()&&folders.size()<=20;QSet<QString> paths;
        for(auto entry:folders){
            const auto f=entry.toObject();const auto path=f["path"].toString();
            if(!QDir::isAbsolutePath(path)||path.size()>4096||path.contains(QChar::Null)||paths.contains(path)||!f["here"].isBool()||!f["models"].isArray()||!f["problems"].isArray())valid=false;
            paths.insert(path);
            for(auto problem:f["problems"].toArray())if(!problem.isString()||problem.toString().size()>8192)valid=false;
            for(auto model:f["models"].toArray()){
                auto m=model.toObject();if(!m["name"].isString()||m["name"].toString().isEmpty()||!m["title"].isString()||m["title"].toString().size()>1000)valid=false;
            }
        }
        if(!valid){fail(tr("The model folder response is invalid."));return;}
        if(WindowTarget::release()&&!readLlamaServer(body,true)){
            m_llamaServerKnown=false;m_llamaServerFound=false;m_llamaServerChosen=false;m_llamaServerPath.clear();m_llamaServerProblem.clear();m_llamaServerSuggestions.clear();
        }
        m_modelFolders=folders.toVariantList();m_operation.clear();
        m_status=method=="DELETE"?tr("Folder unlinked. Its files were not changed."):tr("Model folders updated");emit changed();
        // Refresh choices after the manager confirms the link, without selecting or loading a model.
        if(method!="GET")refreshModelsThen(WindowTarget::release());else refreshLlamaServer();
    });
}
