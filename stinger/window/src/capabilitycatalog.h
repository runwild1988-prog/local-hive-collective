#pragma once
#include <QObject>
#include <QVariantList>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>

class CapabilityCatalog : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString assistantName READ assistantName NOTIFY changed)
    Q_PROPERTY(QVariantMap modelInfo READ modelInfo NOTIFY changed)
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QString scope READ scope NOTIFY changed)
    Q_PROPERTY(QString copy READ copy NOTIFY changed)
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed)
public:
    explicit CapabilityCatalog(QObject *parent=nullptr, const QString &origin={});
    ~CapabilityCatalog() override;
    void setAssistantName(const QString &name){const auto next=name.trimmed().left(80);if(!next.isEmpty()&&next!=m_name){m_name=next;emit changed();}}
    QString assistantName()const{return m_name;}
    QVariantMap capabilities()const{return m_capabilities;}
    QVariantMap modelInfo()const{return m_modelInfo;}
    QString state() const { return m_state; }
    QString status() const { return m_status; }
    QString scope() const { return m_scope; }
    QString copy() const { return m_copy; }
    QVariantList entries() const { return m_entries; }
    bool setAvailable(bool available);
    bool modelChanged(const QString &name, bool switching);
    Q_INVOKABLE void refresh();
    QString toolTitle(const QString &name) const;
signals:
    void changed();
private:
    void invalidate();
    void fail(const QString &message);
    QString m_name="Assistant";
    QString m_origin, m_state="unavailable", m_status, m_scope, m_model, m_copy;
    QVariantList m_entries;
    QVariantMap m_modelInfo,m_capabilities;
    bool m_available=false, m_switching=false;
    int m_generation=0;
    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_reply;
};
