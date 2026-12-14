#pragma once
#ifdef STINGER_RELEASE
#include <QObject>
#include <QJsonObject>
#include <QTimer>
#include <QWebSocket>

// Public runtime transport only. Private vault still uses its separate adapter.
class PublicTransport : public QObject {
    Q_OBJECT
public:
    explicit PublicTransport(QObject *parent=nullptr);
    ~PublicTransport() override;
    bool running() const { return m_socket.state()!=QAbstractSocket::UnconnectedState; }
    void open(const QString &url,const QString &cid);
    void send(const QJsonObject &command);
    void allowHelperStart(){m_startAttempted=false;m_hasConnected=false;}
    void abort();
signals:
    void envelope(const QJsonObject &value);
private:
    void fail(const QString &reason,bool retryable=true);
    bool startHelper();
    QWebSocket m_socket;
    QTimer m_timeout;
    quint64 m_generation=0;
    bool m_startAttempted=false;
    bool m_hasConnected=false;
    bool m_ready=false,m_chats=false,m_history=false,m_busy=false,m_reported=false;
};
#endif
