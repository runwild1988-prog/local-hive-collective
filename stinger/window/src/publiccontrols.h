#pragma once
#include <QObject>
#include <QStringList>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QVariantList>
#include <QMediaPlayer>
#include <QAudioOutput>
#include <QAudioSource>
#include <QBuffer>
#include <QTimer>
#include <functional>
#include "portalfilepicker.h"

// Public-chat conveniences. No private cookies, transcripts or microphone access.
class PublicControls : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool modelsAvailable READ modelsAvailable NOTIFY changed)
    Q_PROPERTY(QVariantList models READ models NOTIFY changed)
    Q_PROPERTY(QVariantList modelFolders READ modelFolders NOTIFY changed)
    Q_PROPERTY(bool llamaServerKnown READ llamaServerKnown NOTIFY changed)
    Q_PROPERTY(bool llamaServerFound READ llamaServerFound NOTIFY changed)
    Q_PROPERTY(bool llamaServerChosen READ llamaServerChosen NOTIFY changed)
    Q_PROPERTY(QString llamaServerPath READ llamaServerPath NOTIFY changed)
    Q_PROPERTY(QString llamaServerProblem READ llamaServerProblem NOTIFY changed)
    Q_PROPERTY(QStringList llamaServerSuggestions READ llamaServerSuggestions NOTIFY changed)
    Q_PROPERTY(QString currentLabel READ currentLabel NOTIFY changed)
    Q_PROPERTY(QString currentModel READ currentModel NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(bool working READ working NOTIFY changed)
    Q_PROPERTY(bool switching READ switching NOTIFY changed)
    Q_PROPERTY(bool serverBusy READ serverBusy NOTIFY changed)
    Q_PROPERTY(bool recording READ recording NOTIFY changed)
    Q_PROPERTY(bool speaking READ speaking NOTIFY changed)
    Q_PROPERTY(bool autoRead READ autoRead WRITE setAutoRead NOTIFY changed)
    Q_PROPERTY(QVariantList files READ files NOTIFY changed)
public:
    explicit PublicControls(QObject *parent=nullptr,const QString &origin={});
    ~PublicControls() override;
    bool modelsAvailable()const{return m_modelsAvailable;}
    QVariantList models()const{return m_models;}
    QVariantList modelFolders()const{return m_modelFolders;}
    bool llamaServerKnown()const{return m_llamaServerKnown;}
    bool llamaServerFound()const{return m_llamaServerFound;}
    bool llamaServerChosen()const{return m_llamaServerChosen;}
    QString llamaServerPath()const{return m_llamaServerPath;}
    QString llamaServerProblem()const{return m_llamaServerProblem;}
    QStringList llamaServerSuggestions()const{return m_llamaServerSuggestions;}
    QString currentLabel()const;
    QString currentModel()const{return m_current;}
    QString status()const{return m_status;}
    bool working()const{return !m_operation.isEmpty();}
    bool switching()const{return m_operation=="model";}
    bool serverBusy()const{return m_serverBusy;}
    bool recording()const{return m_recording;}
    bool speaking()const{return m_speechActive;}
    bool autoRead()const{return m_autoRead;}
    void setAutoRead(bool on);
    void readNewAnswer(const QString &text);
    QVariantList files()const{return m_files;}
    void setAvailable(bool value);
    void setPrivate();
    Q_INVOKABLE void suspend();
    void observeModel(const QString &name);
    Q_INVOKABLE void refreshModels();
    Q_INVOKABLE void refreshModelFolders();
    Q_INVOKABLE void chooseModelFolder();
    Q_INVOKABLE void cancelModelFolderPicker();
    Q_INVOKABLE void chooseLlamaServer();
    Q_INVOKABLE bool setLlamaServerPath(const QString &path);
    Q_INVOKABLE bool linkModelFolder(const QString &path);
    Q_INVOKABLE void unlinkModelFolder(const QString &path);
    Q_INVOKABLE void switchModel(const QString &name);
    Q_INVOKABLE void chooseFile();
    Q_INVOKABLE bool pastePicture();
    bool upload(const QUrl &url);
    Q_INVOKABLE void removeFile(int index);
    Q_INVOKABLE void clearFiles();
    QStringList fileIds()const;
    Q_INVOKABLE void speak(const QString &text);
    Q_INVOKABLE void stopSpeech();
    Q_INVOKABLE void startRecording();
    Q_INVOKABLE void finishRecording();
    Q_INVOKABLE void cancelRecording();
    void transcribe(const QByteArray &wav);
    static QByteArray wave(const QByteArray &pcm,const QAudioFormat &format);
    // Evidence for the live probe; playback still uses the same in-memory bytes.
    QByteArray speechBytes()const{return m_speech.data();}
    QMediaPlayer::PlaybackState playbackState()const{return m_player.playbackState();}
signals:
    void changed();
    void transcribed(const QString &text);
private:
    bool uploadBytes(const QByteArray &bytes,const QString &name);
    bool permitted()const{return !m_private && m_available && !m_origin.isEmpty();}
    QNetworkRequest request(const QString &path,int timeout=60000)const;
    void watch(QNetworkReply *reply,qint64 limit,std::function<void(int,const QByteArray &)> done);
    void jsonRequest(const QString &path,const QJsonObject *body,int timeout,std::function<void(int,const QJsonObject &)> done);
    void fail(const QString &text);
    void modelFolderRequest(const QByteArray &method,const QString &path={});
    bool readLlamaServer(const QJsonObject &body,bool fromFolders);
    void refreshLlamaServer();
    void refreshModelsThen(bool refreshLlama);
    void begin(const QString &operation,const QString &status);
    QString m_origin,m_current,m_status,m_operation;
    void startAutoRead();
    void speechRequest(const QString &path,const QJsonObject &body,qint64 limit,std::function<void(int,const QByteArray &)> done);
    void fetchSpeechPart();
    void advanceSpeech();
    void finishSpeech(const QString &status);
    void speechFailed(const QString &message);
    bool m_autoRead=false,m_speechActive=false,m_playingPart=false;
    int m_speechGeneration=0,m_nextPart=0;
    QStringList m_autoPending;
    QStringList m_speechParts;
    QByteArray m_nextAudio;
    QPointer<QNetworkReply> m_speechReply;
    bool m_modelsAvailable=true;
    bool m_available=false,m_private=false,m_serverBusy=false,m_recording=false;
    int m_generation=0;
    QVariantList m_models,m_files,m_modelFolders;
    bool m_llamaServerKnown=false,m_llamaServerFound=false,m_llamaServerChosen=false;
    QString m_llamaServerPath,m_llamaServerProblem;
    QStringList m_llamaServerSuggestions;
    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_reply;
    PortalFilePicker m_picker;
    PortalFilePicker m_folderPicker;
    PortalFilePicker m_programPicker;
    QMediaPlayer m_player;
    QAudioOutput m_output;
    QBuffer m_speech,m_recorded;
    QAudioSource *m_source=nullptr;
    QAudioFormat m_format;
    QTimer m_recordLimit;
};
