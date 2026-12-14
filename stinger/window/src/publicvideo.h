#pragma once
#include <QObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QMediaPlayer>
#include <QAudioOutput>
#include <QBuffer>

class PublicVideo : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(bool working READ working NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(bool playing READ playing NOTIFY changed)
    Q_PROPERTY(bool hasAudio READ hasAudio NOTIFY changed)
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY changed)
    Q_PROPERTY(qint64 position READ position NOTIFY changed)
    Q_PROPERTY(qint64 duration READ duration NOTIFY changed)
public:
    explicit PublicVideo(QObject *parent=nullptr);
    ~PublicVideo() override;
    QString status()const{return m_status;}
    bool working()const{return !m_fetch.isNull();}
    bool ready()const{return m_ready;}
    bool playing()const{return m_player.playbackState()==QMediaPlayer::PlayingState;}
    bool hasAudio()const{return m_player.hasAudio();}
    bool muted()const{return m_audio.isMuted();}
    qint64 position()const{return m_player.position();}
    qint64 duration()const{return m_player.duration();}
    void setAvailable(bool value){m_available=value;if(!value)close();}
    void setMuted(bool value);
    Q_INVOKABLE void open(const QString &path);
    Q_INVOKABLE void close();
    Q_INVOKABLE void play();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void seek(qint64 position){if(m_available && m_ready)m_player.setPosition(qBound<qint64>(0,position,duration()));}
    Q_INVOKABLE void setVideoSink(QObject *sink);
    static bool validPath(const QString &path);
signals:
    void changed();
private:
    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_fetch;
    QMediaPlayer m_player;
    QAudioOutput m_audio;
    QBuffer m_buffer;
    QString m_origin,m_status;
    int m_generation=0;
    bool m_available=false,m_ready=false;
};
