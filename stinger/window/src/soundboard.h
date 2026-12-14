#pragma once
#include <QObject>
#include <QVariantList>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QMediaPlayer>
#include <QAudioOutput>
#include <QBuffer>
#include "portalfilepicker.h"
class Soundboard : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList sounds READ sounds NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString current READ current NOTIFY changed)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool working READ working NOTIFY changed)
    Q_PROPERTY(bool playing READ playing NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
public:
    explicit Soundboard(QObject *parent=nullptr,const QString &origin={});
    ~Soundboard() override;
    QVariantList sounds()const{return m_sounds;}
    QString status()const{return m_status;}
    QString current()const{return m_current;}
    bool available()const{return m_available&&!m_origin.isEmpty();}
    bool working()const{return !m_reply.isNull();}
    bool playing()const{return m_player.playbackState()==QMediaPlayer::PlayingState;}
    bool ready()const{return !m_buffer.data().isEmpty();}
    void setAvailable(bool on);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void playSound(const QString &id);
    Q_INVOKABLE void stop();
    Q_INVOKABLE void remove(const QString &id);
    Q_INVOKABLE void exportSound();
    bool rememberSound(const QVariantMap &sound);
    static bool validId(const QString &id);
    static bool validList(const QVariantList &items);
signals:
    void changed();
private:
    void request(const QByteArray &method,const QString &path,bool audio=false);
    void clearPlayer();
    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_reply;
    QString m_origin,m_status,m_current;
    QVariantList m_sounds;
    QMediaPlayer m_player;
    QAudioOutput m_audio;
    QBuffer m_buffer;
    PortalFilePicker m_picker;
    bool m_available=false,m_playRequested=false,m_exportPending=false;
    int m_generation=0;
};
