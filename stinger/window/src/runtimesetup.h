#pragma once
#include <QObject>
#include <QJsonObject>
#include <QVariantMap>
#include <QVariantList>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QNetworkReply>
#include "portalfilepicker.h"
class RuntimeSetup:public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantMap connection READ connection NOTIFY changed)
    Q_PROPERTY(QVariantList servers READ servers NOTIFY changed)
    Q_PROPERTY(QString instructions READ instructions NOTIFY changed)
    Q_PROPERTY(QStringList folders READ folders NOTIFY changed)
    Q_PROPERTY(bool toolsOn READ toolsOn NOTIFY changed)
    Q_PROPERTY(bool working READ working NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
public:
    explicit RuntimeSetup(QObject *parent=nullptr);
    ~RuntimeSetup() override;
    QVariantMap connection()const{return m_connection;}
    QVariantList servers()const{return m_servers;}
    QString instructions()const{return m_instructions;}
    QStringList folders()const{return m_folders;}
    bool toolsOn()const{return m_tools;}
    bool working()const{return !m_reply.isNull();}
    QString status()const{return m_status;}
    void setAvailable(bool value){m_available=value;}
    Q_INVOKABLE void refresh(const QString &section);
    Q_INVOKABLE void connectServer(const QString &kind,const QString &url);
    Q_INVOKABLE void saveInstructions(const QString &text);
    Q_INVOKABLE void setTools(bool on);
    Q_INVOKABLE void chooseFolder();
    Q_INVOKABLE void removeFolder(const QString &path);
signals:
    void changed();
    void loaded(const QString &section);
    void committed(const QString &section);
private:
    void call(const QString &section,const QJsonObject *body=nullptr);
    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_reply;
    PortalFilePicker m_picker;
    QVariantMap m_connection;
    QVariantList m_servers;
    QString m_instructions,m_status;
    QStringList m_folders;
    bool m_tools=false,m_available=false;
};
