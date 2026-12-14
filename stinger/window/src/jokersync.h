#pragma once
#include <QObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>

// Connection-scoped tool permission only. Never sends chat text or a persona.
class JokerSync:public QObject {
    Q_OBJECT
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
public:
    explicit JokerSync(QObject *parent=nullptr,const QString &origin={});
    ~JokerSync() override;
    bool ready()const{return !m_active||m_confirmed;}
    bool busy()const{return !m_reply.isNull();}
    QString status()const{return m_status;}
    void update(const QString &cid,bool connected,bool on);
    Q_INVOKABLE void retry();
signals:
    void changed();
private:
    void request();
    void cancel();
    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_reply;
    QString m_origin,m_cid,m_status;
    bool m_active=false,m_on=false,m_confirmed=false;
    int m_generation=0;
};
