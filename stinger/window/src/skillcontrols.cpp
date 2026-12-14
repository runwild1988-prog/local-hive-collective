#include "windowtarget.h"
#include "appcontrols.h"
#include <QJsonArray>
#include <QRegularExpression>
#include <QSet>

namespace {
QString skillId(const QString &title){
    QString id=title.toLower();id.replace(QRegularExpression("[^a-z0-9]+"),"-");
    while(id.startsWith('-'))id.remove(0,1);
    while(id.endsWith('-'))id.chop(1);
    return id.left(40);
}
}
QVariantMap AppControls::skill(const QString &id)const{
    for(const auto &v:m_skills)if(v.toMap().value("id").toString()==id)return v.toMap();
    return {};
}
bool AppControls::skillsResponse(const QJsonObject &body){
    auto invalid=[this]{m_skillsReady=false;fail(tr("The skills response is invalid. Reload before making changes."));emit skillsChanged();return false;};
    if(body.value("ok")!=true||!body.value("can_make").isBool()||!body.value("skills").isArray())return invalid();
    const auto list=body.value("skills").toArray();if(list.size()>1000)return invalid();
    QSet<QString> ids;QVariantList rows;
    for(const auto &v:list){
        auto row=v.toObject();const auto id=row.value("id").toString();
        if(!QRegularExpression("^[a-z0-9][a-z0-9_-]{0,127}$").match(id).hasMatch()||ids.contains(id))return invalid();
        for(const auto &key:{"title","when","why"})if(!row.value(key).isString()||row.value(key).toString().size()>4000)return invalid();
        for(const auto &key:{"on","mine","ready"})if(!row.value(key).isBool())return invalid();
        if(!row.value("needs").isArray()||row.value("needs").toArray().size()>200)return invalid();
        for(const auto &need:row.value("needs").toArray())if(!need.isString()||need.toString().size()>128)return invalid();
        if(row.value("mine").toBool()&&(!row.value("text").isString()||row.value("text").toString().size()>12000))return invalid();
        ids.insert(id);rows.append(row.toVariantMap());
    }
    m_skills=rows;m_canMakeSkills=body.value("can_make").toBool();m_skillsReady=true;emit skillsChanged();return true;
}
void AppControls::loadSkills(){
    if(!available()||working())return;
    m_skillsReady=false;m_skills.clear();m_canMakeSkills=false;emit skillsChanged();
    request("GET",WindowTarget::api("skills"),{},[this](int code,const QJsonObject &body,bool uncertain){if(code==200&&!uncertain)skillsResponse(body);});
}
void AppControls::setSkillEnabled(const QString &id,bool on){
    const auto row=skill(id);
    if(!available()||working()||!m_skillsReady||row.isEmpty()||row.value("on").toBool()==on)return;
    request("POST",WindowTarget::api("skills/")+id,{{"on",on}},[this](int code,const QJsonObject &body,bool uncertain){
        if(code==200&&!uncertain&&skillsResponse(body)){m_status=tr("Skill switch saved.");emit skillsCommitted();}
        else {m_skillsReady=false;emit skillsChanged();}
    });
}
void AppControls::saveSkill(const QString &id,const QString &title,const QString &when,const QString &text,const QString &needs){
    if(!available()||working()||!m_skillsReady||!m_canMakeSkills)return;
    const auto cleanTitle=title.simplified(),cleanWhen=when.simplified(),cleanText=text.trimmed(),nextId=skillId(cleanTitle);
    if(cleanTitle.size()<3||cleanTitle.size()>60||nextId.isEmpty()||cleanTitle.contains(':')||cleanWhen.size()<5||cleanWhen.size()>200||cleanWhen.contains(':')||cleanText.size()<20||cleanText.size()>6000||cleanText.contains("\n---\n")||needs.size()>2000){fail(tr("Use a title of 3–60 characters, a purpose of 5–200, and instructions of 20–6,000. Avoid colons in the title or purpose and separator lines in instructions."));return;}
    if(id.isEmpty()){
        if(!skill(nextId).isEmpty()){fail(tr("A skill with that title already exists. Edit it or choose another title."));return;}
    }else if(!skill(id).value("mine").toBool()||nextId!=id||cleanTitle!=skill(id).value("title").toString()){
        fail(tr("Reload the skill before editing. Existing titles cannot be changed here."));return;
    }
    request("POST",WindowTarget::api("skills"),{{"title",cleanTitle},{"when",cleanWhen},{"text",cleanText},{"needs",needs.trimmed()}},[this](int code,const QJsonObject &body,bool uncertain){
        if(code==200&&!uncertain&&skillsResponse(body)){m_status=tr("Skill saved on this computer.");emit skillSaved();emit skillsCommitted();}
        else if(uncertain||(code>=200&&code<300)){m_skillsReady=false;emit skillsChanged();}
    });
}
void AppControls::removeSkill(const QString &id){
    if(!available()||working()||!m_skillsReady||!m_canMakeSkills||!skill(id).value("mine").toBool())return;
    request("DELETE",WindowTarget::api("skills/")+id,{},[this](int code,const QJsonObject &body,bool uncertain){
        if(code==200&&!uncertain&&skillsResponse(body)){m_status=tr("Skill removed. A backup is kept on this computer.");emit skillsCommitted();}
        else {m_skillsReady=false;emit skillsChanged();}
    });
}
