#include "windowtarget.h"
#include "runtimepaths.h"
#include <QFileInfo>
#include "jobcontrols.h"
#include <QJsonDocument>
#include <QJsonArray>
#include <QSettings>
#include <QCryptographicHash>
#include <QUuid>
#include <QDir>
#include <QRegularExpression>

JobControls::JobControls(QObject *parent):QObject(parent) {
    m_timeout.setSingleShot(true);m_timeout.setInterval(10000);
    connect(&m_timeout,&QTimer::timeout,this,[this]{m_timedOut=true;m_process.kill();});
    connect(&m_process,&QProcess::readyReadStandardError,this,[this]{m_process.readAllStandardError();});
    connect(&m_process,&QProcess::readyReadStandardOutput,this,[this]{
        m_output+=m_process.readAllStandardOutput();
        if(m_output.size()>1024*1024){m_oversized=true;m_output.clear();m_process.kill();}
    });
    connect(&m_process,&QProcess::errorOccurred,this,[this](QProcess::ProcessError error){
        if(error==QProcess::FailedToStart){m_timeout.stop();m_status=tr("Job controls unavailable. Nothing was sent.");emit changed();}
    });
    connect(&m_process,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this](int code,QProcess::ExitStatus exit){
        m_timeout.stop();m_output+=m_process.readAllStandardOutput();
        QJsonParseError error;const auto doc=QJsonDocument::fromJson(m_output,&error);m_output.clear();
        const auto obj=doc.object();
        // A closed/private view must never be repopulated by an in-flight read.
        if(m_action=="checklist" && (!m_available || m_checklistTarget.isEmpty())){emit changed();return;}
        if(m_timedOut||m_oversized||exit!=QProcess::NormalExit||error.error!=QJsonParseError::NoError||!doc.isObject()){
            if(m_action=="checklist")m_checklist.clear();
            m_status=tr("No confirmed result. Refresh before retrying; nothing is resent automatically.");emit changed();return;
        }
        if(code!=0||obj.contains("error")){
            if(m_action=="checklist")m_checklist.clear();
            m_status=obj.value("error").toString().left(500);
            if(m_status.isEmpty())m_status=tr("Job update failed. Refresh before trying again.");
            emit changed();return;
        }
        bool valid=false;
        if(m_action=="checklist"){
            const QRegularExpression idPattern("^[0-9a-f]{32}$");
            const auto items=obj.value("items").toArray(),steps=obj.value("steps").toArray();
            int checked=0;
            valid=obj.value("items").isArray() && obj.value("steps").isArray() && !steps.isEmpty()
                && idPattern.match(obj.value("job").toString()).hasMatch()
                && obj.value("total").toInt(-1)==items.size() && obj.value("stuck").toInt(-1)>=0;
            bool containsTarget=false;
            for(const auto &step:steps){valid=valid && step.isString() && idPattern.match(step.toString()).hasMatch();containsTarget|=step.toString()==m_checklistTarget;}
            valid=valid && containsTarget;
            for(int n=0;n<items.size();++n){const auto row=items[n].toObject();
                valid=valid && row.value("n").toInt()==n+1 && row.value("text").isString()
                    && row.value("done").isBool() && row.value("how").isString();
                checked+=row.value("done").toBool()?1:0;
            }
            valid=valid && obj.value("done").toInt(-1)==checked;
            m_checklist=valid?obj.toVariantMap():QVariantMap{};
            if(valid)m_status=tr("Checklist updated");
        } else if(m_action=="check_when"){
            const auto when=obj.value("when").toString();
            if(!when.isEmpty() && !m_candidate.isEmpty() && m_available){
                m_preview=m_candidate.value("instruction").toString()+"\n\n"+when+"\n"+(m_candidate.value("scope")=="read-only"?tr("Read local files only"):m_candidate.value("scope")=="workspace"?tr("Work in a separate task folder"):m_candidate.value("scope")=="pictures"?tr("Make pictures and short videos"):tr("Research the web only"));
                m_status=tr("Review the repeating job before adding it.");valid=true;emit changed();emit prepared();return;
            }
        } else if(m_action=="reply"){
            valid=QRegularExpression("^[0-9a-f]{32}$").match(obj.value("accepted").toString()).hasMatch();
            if(valid)m_status=tr("Answer saved as a new task. The earlier result is kept.");
        } else if(obj.value("repeats").isArray()){
            m_repeats=obj.value("repeats").toArray().toVariantList();valid=true;
            m_status=tr("Repeating jobs updated");
        }
        if(!valid){m_status=tr("Job update failed. Refresh before trying again.");emit changed();return;}
        if(!m_pendingSetting.isEmpty()){auto settings=RuntimePaths::workerRequests();settings.remove(m_pendingSetting);settings.sync();m_pendingSetting.clear();}
        if(m_action=="repeat_add"){m_candidate={};m_preview.clear();emit saved();}
        if(m_action=="reply")emit replied();
        emit changed();
    });
}
JobControls::~JobControls(){m_timeout.stop();m_process.disconnect(this);m_process.kill();m_process.waitForFinished(1000);}
void JobControls::setAvailable(bool value){if(WindowTarget::release())value=false;if(value==m_available)return;m_available=value;if(!value){m_candidate={};m_preview.clear();m_checklist.clear();m_checklistTarget.clear();}emit changed();}
QString JobControls::setting(const QJsonObject &request) const {
    // Store only a payload digest and random token, never instructions or answers.
    const QByteArray db=RuntimePaths::taskDatabase().toUtf8();
    const QByteArray state=RuntimePaths::workerState().toUtf8();
    return "workerRequests/"+QString::fromLatin1(QCryptographicHash::hash(db+'\n'+state+'\n'+QJsonDocument(request).toJson(QJsonDocument::Compact),QCryptographicHash::Sha256).toHex());
}
void JobControls::request(QJsonObject data,bool keyed){
    if(!m_available||busy())return;
    if(!QFileInfo(RuntimePaths::jobs()).isFile()){m_status=tr("The job service is not installed.");emit changed();return;}
    m_pendingSetting.clear();
    if(keyed){
        auto settings=RuntimePaths::workerRequests();m_pendingSetting=setting(data);
        auto key=settings.value(m_pendingSetting).toString();
        if(key.isEmpty())key=QUuid::createUuid().toString(QUuid::Id128);
        settings.setValue(m_pendingSetting,key);settings.sync();
        if(settings.status()!=QSettings::NoError){m_status=tr("Could not save the retry token. Job was not sent.");emit changed();return;}
        data["key"]=key;
    }
    m_action=data.value("action").toString();m_timedOut=false;m_oversized=false;m_output.clear();
    m_status=tr("Updating jobs…");
    m_process.start(RuntimePaths::python(),{"-u",RuntimePaths::jobs()});
    m_process.write(QJsonDocument(data).toJson(QJsonDocument::Compact));m_process.closeWriteChannel();m_timeout.start();emit changed();
}
void JobControls::clearStatus(){if(busy())return;m_status.clear();emit changed();}
void JobControls::refresh(){request({{"action","repeats"}});}
void JobControls::prepare(const QString &instruction,const QString &scope,const QString &when){
    if(!m_available||busy())return;
    m_candidate={};m_preview.clear();
    if(instruction.trimmed().isEmpty()||instruction.size()>8000||when.trimmed().isEmpty()||when.size()>100||!QStringList{"read-only","workspace","research","pictures"}.contains(scope)){
        m_status=tr("Enter a job, an access scope, and a schedule (up to 8,000 and 100 characters).");emit changed();return;
    }
    m_candidate={{"action","repeat_add"},{"instruction",instruction},{"scope",scope},{"when",when}};
    request({{"action","check_when"},{"when",when}});
}
void JobControls::confirm(){if(!m_preview.isEmpty()&&!m_candidate.isEmpty())request(m_candidate,true);}
void JobControls::cancel(){if(m_candidate.isEmpty()&&m_preview.isEmpty())return;m_candidate={};m_preview.clear();emit changed();}
bool JobControls::known(const QString &id,bool paused) const {
    for(const auto &row:m_repeats){const auto r=row.toMap();if(r.value("id").toString()==id&&(!paused||!r.value("paused").toString().isEmpty()))return true;}
    return false;
}
void JobControls::remove(const QString &id){if(known(id))request({{"action","repeat_remove"},{"id",id}});}
void JobControls::resume(const QString &id){if(known(id,true))request({{"action","repeat_resume"},{"id",id}});}
void JobControls::reply(const QString &id,const QString &text){
    if(!m_available||busy())return;
    if(!QRegularExpression("^[0-9a-f]{32}$").match(id).hasMatch()||text.trimmed().isEmpty()||text.size()>8000){m_status=tr("Choose a task and enter an answer of up to 8,000 characters.");emit changed();return;}
    request({{"action","reply"},{"id",id},{"text",text}},true);
}

void JobControls::readChecklist(const QString &id){
    if(!m_available||busy())return;
    if(!QRegularExpression("^[0-9a-f]{32}$").match(id).hasMatch()){clearChecklist();m_status=tr("Choose a task first.");emit changed();return;}
    if(m_checklistTarget!=id)m_checklist.clear();
    m_checklistTarget=id;
    request({{"action","checklist"},{"id",id}});
}
void JobControls::clearChecklist(){m_checklist.clear();m_checklistTarget.clear();emit changed();}
