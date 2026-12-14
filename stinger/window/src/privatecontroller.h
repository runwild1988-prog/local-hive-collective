#pragma once
#include <QObject>
#include <QNetworkAccessManager>
#include <QMediaPlayer>
#include <QAudioOutput>
#include <QBuffer>
#include <QTimer>
#include <QPointer>
#include "backend.h"
class PrivateController : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool enabled READ enabled CONSTANT)
    Q_PROPERTY(QObject* chat READ chat CONSTANT)
    Q_PROPERTY(bool privacyReady READ privacyReady NOTIFY changed)
    Q_PROPERTY(bool unlocked READ unlocked NOTIFY changed)
    Q_PROPERTY(bool working READ working NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QVariantList media READ media NOTIFY changed)
    Q_PROPERTY(QString image READ image NOTIFY changed)
    Q_PROPERTY(qint64 position READ position NOTIFY changed)
    Q_PROPERTY(qint64 duration READ duration NOTIFY changed)
public:
    explicit PrivateController(QObject *parent=nullptr,const QString &origin=QString());
    ~PrivateController() override;
    QObject* chat(){return &m_chat;}
    bool enabled() const{return m_enabled;}
    bool privacyReady() const{return m_privacyReady;}
    bool unlocked() const{return m_unlocked;}
    bool working() const{return m_working;}
    QString status() const{return m_status;}
    QVariantList media() const{return m_media;}
    QString image() const{return m_image;}
    qint64 position()const{return m_player.position();}
    qint64 duration()const{return m_player.duration();}
    Q_INVOKABLE void unlock(const QString &password);
    Q_INVOKABLE void lock();
    Q_INVOKABLE void refreshMedia();
    Q_INVOKABLE void play(const QString &path);
    Q_INVOKABLE void setVideoSink(QObject *sink);
    Q_INVOKABLE void pause(){m_player.pause();}
    Q_INVOKABLE void resume(){if(m_unlocked)m_player.play();}
    Q_INVOKABLE void seek(qint64 position){if(m_unlocked)m_player.setPosition(position);}
signals:
    void changed();
private:
    void clearMedia();
    void revoke();
    QNetworkRequest request(const QString &path) const;
    const bool m_enabled=!WindowTarget::release();
    QString m_origin;
    StingerBackend m_chat;
    QNetworkAccessManager m_network;
    QMediaPlayer m_player;
    QAudioOutput m_audio;
    QBuffer m_buffer;
    QTimer m_expiry;
    QPointer<QNetworkReply> m_fetch,m_unlockReply;
    QByteArray m_cookie;
    QVariantList m_media;
    QString m_status,m_image;
    bool m_privacyReady=false;
    bool m_unlocked=false,m_working=false,m_locking=false,m_revoking=false,m_unlockUncertain=false;
    int m_generation=0;
};
