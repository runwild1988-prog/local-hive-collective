#pragma once
#include <QObject>
#include <QVariantList>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QJsonObject>
class JokerControls:public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool working READ working NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QVariantList pages READ pages NOTIFY changed)
public:
    explicit JokerControls(QObject *parent=nullptr,const QString &origin={});
    ~JokerControls() override;
    bool available()const{return m_available&&!m_origin.isEmpty();}
    bool working()const{return !m_reply.isNull();}
    QString status()const{return m_status;}
    QVariantList pages()const{return m_pages;}
    void setAvailable(bool on);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void openPage(const QString &id,bool download=false);
    Q_INVOKABLE void removePage(const QString &id);
    bool rememberPage(const QVariantMap &page);
    static bool validPage(const QVariantMap &page);
signals:
    void changed();
private:
    void request(const QByteArray &method,const QString &path);
    bool hasPage(const QString &id)const;
    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_reply;
    QString m_origin,m_status;
    QVariantList m_pages;
    bool m_available=false;
    int m_generation=0;
};
