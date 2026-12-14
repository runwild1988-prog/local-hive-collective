#pragma once
#include <QSet>
#include <QObject>
#include <QProcess>
#include <QJsonObject>
#include <QVariantList>
#include <QFileSystemWatcher>
#include <QTimer>
#include <QHash>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QQueue>
#include "publiccontrols.h"
#include "publicvideo.h"
#include "messagemodel.h"
#include "windowtarget.h"
#include "jobcontrols.h"
#include "capabilitycatalog.h"
#include "appcontrols.h"
#include "writingcontrols.h"
#include "pranklibrary.h"
#include "soundboard.h"
#include "jokercontrols.h"
#include "jokersync.h"
#include "interfacesound.h"
#include "publictransport.h"
#include "runtimesetup.h"

class StingerBackend : public QObject {
    Q_OBJECT
    Q_PROPERTY(RuntimeSetup* setup READ setup CONSTANT)
    Q_PROPERTY(bool releaseBuild READ releaseBuild CONSTANT)
    Q_PROPERTY(QVariantMap capabilities READ capabilities NOTIFY changed)
    Q_PROPERTY(InterfaceSound* jokerSound READ jokerSound CONSTANT)
    Q_PROPERTY(JokerControls* joker READ joker CONSTANT)
    Q_PROPERTY(JokerSync* jokerSync READ jokerSync CONSTANT)
    Q_PROPERTY(Soundboard* soundboard READ soundboard CONSTANT)
    Q_PROPERTY(PrankLibrary* pranks READ pranks CONSTANT)
    Q_PROPERTY(WritingControls* writing READ writing CONSTANT)
    Q_PROPERTY(QVariantList jokerLinks READ jokerLinks NOTIFY jokerLinksChanged)
    Q_PROPERTY(bool jokerMode READ jokerMode WRITE setJokerMode NOTIFY changed)
    Q_PROPERTY(bool reducedMotion READ reducedMotion WRITE setReducedMotion NOTIFY changed)
    Q_PROPERTY(JobControls* jobs READ jobs CONSTANT)
    Q_PROPERTY(CapabilityCatalog* catalog READ catalog CONSTANT)
    Q_PROPERTY(AppControls* app READ app CONSTANT)
    Q_PROPERTY(QVariantList mediaPictures READ mediaPictures NOTIFY mediaSourcesChanged)
    Q_PROPERTY(QVariantList mediaVideos READ mediaVideos NOTIFY mediaSourcesChanged)
    Q_PROPERTY(bool personalService READ personalService CONSTANT)
    Q_PROPERTY(bool featuresAvailable READ featuresAvailable NOTIFY changed)
    Q_PROPERTY(QString browserUrl READ browserUrl CONSTANT)
    Q_PROPERTY(MessageModel* messageModel READ messageModel CONSTANT)
    Q_PROPERTY(QString liveReply READ liveReply NOTIFY liveReplyChanged)
    Q_PROPERTY(PublicVideo* video READ video CONSTANT)
    Q_PROPERTY(PublicControls* controls READ controls CONSTANT)
    Q_PROPERTY(QString report READ report NOTIFY changed)
    Q_PROPERTY(bool hasOutputFolder READ hasOutputFolder NOTIFY changed)
    Q_PROPERTY(QVariantList chats READ chats NOTIFY changed)
    Q_PROPERTY(MessageModel* chatModel READ chatModel CONSTANT)
    Q_PROPERTY(MessageModel* taskModel READ taskModel CONSTANT)
    Q_PROPERTY(QString savedChatModel READ savedChatModel NOTIFY changed)
    Q_PROPERTY(QString currentChat READ currentChat NOTIFY changed)
    Q_PROPERTY(QStringList projects READ projects NOTIFY changed)
    Q_PROPERTY(QString project READ project NOTIFY changed)
    Q_PROPERTY(QString pendingLink READ pendingLink NOTIFY changed)
    Q_PROPERTY(QString gpuWait READ gpuWait NOTIFY changed)
    Q_PROPERTY(bool thinking READ thinking NOTIFY changed)
    Q_PROPERTY(bool autoContinue READ autoContinue NOTIFY changed)
    Q_PROPERTY(bool sessionKnown READ sessionKnown NOTIFY changed)
    Q_PROPERTY(QString sessionAction READ sessionAction NOTIFY changed)
    Q_PROPERTY(QVariantMap contextInfo READ contextInfo NOTIFY changed)
    Q_PROPERTY(QString activity READ activity NOTIFY changed)
    Q_PROPERTY(qint64 activityUpdated READ activityUpdated NOTIFY changed)
    Q_PROPERTY(QString compactionNotice READ compactionNotice NOTIFY changed)
    Q_PROPERTY(double contextPercent READ contextPercent NOTIFY changed)
    Q_PROPERTY(bool chatControlPending READ chatControlPending NOTIFY changed)
    Q_PROPERTY(QVariantList tasks READ tasks NOTIFY changed)
    Q_PROPERTY(QString taskStatus READ taskStatus NOTIFY changed)
    Q_PROPERTY(bool taskBusy READ taskBusy NOTIFY changed)
    Q_PROPERTY(bool connected READ connected NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(bool uncertain READ uncertain NOTIFY changed)
    Q_PROPERTY(bool canKeepChat READ canKeepChat NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString approval READ approval NOTIFY changed)
    Q_PROPERTY(QVariantList messages READ messages NOTIFY changed)
public:
    InterfaceSound *jokerSound(){return &m_jokerSound;}
    JokerControls *joker(){return &m_joker;}
    JokerSync *jokerSync(){return &m_jokerSync;}
    Soundboard *soundboard(){return &m_soundboard;}
    PrankLibrary *pranks(){return &m_pranks;}
    JobControls *jobs(){return &m_jobs;}
    CapabilityCatalog *catalog(){return &m_catalog;}
    AppControls *app(){return &m_app;}
    QVariantList mediaPictures()const;
    QVariantList mediaVideos()const;
    Q_INVOKABLE bool makeMedia(const QString &what,const QVariantMap &values);
    explicit StingerBackend(QObject *parent=nullptr);
    ~StingerBackend() override;
    QVariantList jokerLinks()const;
    Q_INVOKABLE bool saveJokerLink(int index,const QString &label,const QString &url);
    Q_INVOKABLE void openJokerLink(int index);
    bool jokerMode()const;
    bool reducedMotion()const;
    void setJokerMode(bool on);
    void setReducedMotion(bool on);
    Q_INVOKABLE bool copyPicture(const QString &source);
    QString liveReply() const {return m_liveReply;}
    PublicVideo *video(){return &m_video;}
    WritingControls *writing(){return &m_writing;}
    RuntimeSetup *setup(){return &m_setup;}
    PublicControls *controls() { return &m_controls; }
    Q_INVOKABLE void setPublicSuppressed(bool suppressed);
    QString report() const { return m_report; }
    bool hasOutputFolder() const { return m_hasOutputFolder; }
    Q_INVOKABLE void openOutputFolder();
    Q_INVOKABLE void readReport(const QString &id);
    QVariantList chats() const { return m_chats; }
    MessageModel *chatModel(){return &m_chatModel;}
    MessageModel *taskModel(){return &m_taskModel;}
    QString savedChatModel() const;
    QString currentChat() const { return m_currentChat; }
    QStringList projects() const {return m_projects;}
    QString project() const {return m_project;}
    QString gpuWait() const {return m_gpuWait;}
    bool thinking()const{return m_thinking;}
    bool autoContinue()const{return m_autoContinue;}
    bool sessionKnown()const{return m_sessionKnown;}
    QString sessionAction()const{return m_sessionAction;}
    QVariantMap contextInfo()const{return m_contextInfo;}
    QString activity()const{return (m_activity+"\n"+m_liveThought).trimmed();}
    qint64 activityUpdated()const{return m_activityUpdated;}
    QString compactionNotice()const{return m_compactionNotice;}
    double contextPercent()const{return m_contextPercent;}
    Q_INVOKABLE void setThinking(bool on);
    Q_INVOKABLE void setAutoContinue(bool on);
    Q_INVOKABLE void compactChat();
    bool chatControlPending() const {return m_chatControlPending;}
    Q_INVOKABLE void renameChat(const QString &id,const QString &title);
    Q_INVOKABLE void deleteChat(const QString &id);
    Q_INVOKABLE void selectProject(const QString &name);
    Q_INVOKABLE bool validProjectName(const QString &name) const;
    Q_INVOKABLE void createProject(const QString &name);
    Q_INVOKABLE void runDespiteGpuWait();
    Q_INVOKABLE void openArtifact(const QString &rowKey);
    QString pendingLink() const {return m_pendingLink;}
    Q_INVOKABLE void previewLink(const QString &rowKey,const QString &url);
    Q_INVOKABLE void cancelLink();
    Q_INVOKABLE void openPendingLink();
    Q_INVOKABLE void newChat();
    Q_INVOKABLE void reviewedUncertain();
    Q_INVOKABLE void keepInterruptedChat();
    bool canKeepChat() const;
    Q_INVOKABLE void openChat(const QString &id);
    QVariantList tasks() const { return m_tasks; }
    QString taskStatus() const { return m_taskStatus; }
    bool taskBusy() const { return m_taskProcess.state()!=QProcess::NotRunning; }
    Q_INVOKABLE void refreshTasks();
    Q_INVOKABLE void addTask(const QString &instruction,const QString &scope);
    Q_INVOKABLE void stopTask(const QString &id);
    bool connected() const { return m_connected; }
    bool busy() const { return m_busy; }
    QVariantMap capabilities() const {return m_catalog.capabilities();}
    bool supports(const QString &name) const {return !WindowTarget::release()||m_catalog.capabilities().value(name).toBool();}
    bool releaseBuild() const {return WindowTarget::release();}
    bool personalService() const {return m_personalService;}
    bool featuresAvailable() const {return WindowTarget::release()?(m_catalog.state()=="ready"&&m_catalog.copy()=="stinger"):!m_personalService || (m_catalog.state()=="ready" && m_catalog.copy()=="real");}
    QString browserUrl() const {return m_browserUrl;}
    bool uncertain() const { return m_uncertain; }
    QString status() const { return m_status; }
    QString approval() const { return m_approval; }
    QVariantList messages() const { return m_messages.rows(); }
    bool historyFormatting() const { return !m_historyFormatQueue.isEmpty(); }
    Q_INVOKABLE void protectReplySelection(const QString &rowKey,bool selected);
    MessageModel *messageModel(){return &m_messages;}
    Q_INVOKABLE void reconnect();
    Q_INVOKABLE void freeGraphicsCard();
    Q_INVOKABLE void openAssistantBrowser();
    Q_INVOKABLE bool attachPreviewFile();
    Q_INVOKABLE void requestPicture(const QString &key);
    Q_INVOKABLE void loadPicture(const QString &key);
    Q_INVOKABLE bool send(const QString &text);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void approve(bool ok);
    void startPrivate(const QByteArray &cookie,const QString &url);
    void endPrivate();
    void clearTranscript();
    bool transportRunning() const {
#ifdef STINGER_RELEASE
        if(!m_private)return m_transport.running();
#endif
        return m_process.state()!=QProcess::NotRunning;
    }
    void acceptEvent(const QJsonObject &event);
signals:
    void jokerLinksChanged();
    void changed();
    void liveReplyChanged();
    void taskSaved();
    void mediaSourcesChanged();
    void command(const QJsonObject &value);
    void recoverDraft(const QString &text);
private:
    WritingControls m_writing;
    QString m_pendingLink,m_linkRow,m_linkChat;
    bool replyHasLink(const QString &rowKey,const QString &url) const;
    bool publicIdle() const;
    bool knownChat(const QString &id) const;
    void chatControl(const QJsonObject &command);
    void appendArtifact(const QJsonObject &event);
    QStringList m_projects;
    QString m_project,m_gpuWait;
    bool m_chatControlPending=false;
    bool m_thinking=false,m_autoContinue=false,m_sessionKnown=false;
    double m_contextPercent=-1;
    QString m_sessionAction,m_contextChat,m_compactResult;
    QVariantMap m_contextInfo;
    QString m_activity,m_liveThought,m_compactionNotice;
    qint64 m_activityUpdated=0;
    void addActivity(const QString &text);
    QTimer m_sessionTimeout;
    void sessionCommand(const QJsonObject &command);
    void clearSessionState();
    void setLiveReply(const QString &text);
    QString m_liveReply;
    void appendPrank(const QJsonObject &event,bool sound);
    void appendVideo(const QJsonObject &event);
    void appendImages(const QJsonObject &event);
    void cancelPictureLoads();
    void startPictureLoads();
    QSet<QString> m_formattedPicturePaths;
    QSet<QString> loadedPicturePaths() const;
    void refreshReplyPictures();
    void pictureResult(const QString &key,const QString &source,const QString &error);
    QNetworkAccessManager m_imageNetwork;
    QString m_imageOrigin;
    QQueue<QString> m_imageQueue;
    QHash<QString,QPointer<QNetworkReply>> m_imageReplies;
    int m_imageGeneration=0;
    void transmit(const QJsonObject &value);
    void append(const QString &role,const QString &text,bool summary=false);
    QString formatReply(const QString &body);
    bool m_deferHistoryFormatting=false;
    QTimer m_historyFormatTimer;
    QQueue<QString> m_historyFormatQueue;
    QSet<QString> m_selectedReplies;
    void cancelHistoryFormatting();
    void formatHistoryRow();
    QHash<QString,QString> m_historyReplies; // Only references to at most 250 displayed replies, during a snapshot.
    QString submissionSetting() const;
    void taskRequest(const QJsonObject &request);
    const bool m_personalService=WindowTarget::real();
    const QString m_websocket=WindowTarget::websocket(),m_browserUrl=WindowTarget::origin();
    AppControls m_app;
    PrankLibrary m_pranks;
    Soundboard m_soundboard;
    JokerControls m_joker;
    JokerSync m_jokerSync;
    InterfaceSound m_jokerSound;
    QString m_mediaRow;
    CapabilityCatalog m_catalog;
    JobControls m_jobs;
    PublicControls m_controls;
    RuntimeSetup m_setup;
    PublicVideo m_video;
    bool m_private=false,m_publicSuppressed=false,m_privateEnding=false,m_modelProbePending=false;
    QProcess m_taskProcess;
    QFileSystemWatcher m_taskWatcher;
    QTimer m_refreshDebounce,m_taskTimeout;
    QVariantList m_chats;
    MessageModel m_chatModel,m_taskModel;
    QString m_restoreChat;
    QString m_interruptedChat,m_lastSendChat,m_lastSendText;
    QStringList m_userTexts;
    int m_lastSendOccurrences=0;
    bool m_pendingSend=false,m_confirmedBusy=false,m_recoveryHistoryReady=false,m_recoveryOpening=false,m_recoveryMessagePresent=false;
    void rememberInterruptedChat();
    void restoreSelectedChat();
    void clearRecovery();
    QString m_currentChat,m_report;
    QString m_reportTask;
    bool m_hasOutputFolder=false;
    QVariantList m_tasks;
    QString m_taskStatus, m_taskKey, m_taskInstruction, m_taskScope;
    void startConnection();
    void scheduleReconnect();
    bool canAutoReconnect() const;
    QTimer m_reconnectTimer;
    bool m_reconnectEnabled=false;
    int m_reconnectDelay=1000;
    QProcess m_process;
#ifdef STINGER_RELEASE
    PublicTransport m_transport;
#endif
    QByteArray m_buffer;
    MessageModel m_messages;
    QString m_status, m_approval, m_cid, m_pendingCommand;
    bool m_connected=false, m_busy=false, m_uncertain=false;
    int m_approvalId=-1;
};
