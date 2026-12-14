#pragma once
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QJsonObject>
#include <QVariantList>

// Public worker controls; never starts a worker or invokes the chat runtime.
class JobControls : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QVariantList repeats READ repeats NOTIFY changed)
    Q_PROPERTY(QString preview READ preview NOTIFY changed)
    Q_PROPERTY(QVariantMap checklist READ checklist NOTIFY changed)
public:
    explicit JobControls(QObject *parent=nullptr);
    ~JobControls() override;
    bool available() const {return m_available;}
    bool busy() const {return m_process.state()!=QProcess::NotRunning;}
    QString status() const {return m_status;}
    QString preview() const {return m_preview;}
    QVariantList repeats() const {return m_repeats;}
    QVariantMap checklist() const {return m_checklist;}
    void setAvailable(bool value);
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void readChecklist(const QString &id);
    Q_INVOKABLE void clearChecklist();
    Q_INVOKABLE void clearStatus();
    Q_INVOKABLE void prepare(const QString &instruction,const QString &scope,const QString &when);
    Q_INVOKABLE void confirm();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void remove(const QString &id);
    Q_INVOKABLE void resume(const QString &id);
    Q_INVOKABLE void reply(const QString &id,const QString &text);
signals:
    void changed();
    void prepared();
    void saved();
    void replied();
private:
    void request(QJsonObject data,bool keyed=false);
    bool known(const QString &id,bool paused=false) const;
    QString setting(const QJsonObject &request) const;
    QProcess m_process;
    QTimer m_timeout;
    QByteArray m_output;
    QJsonObject m_candidate;
    QVariantList m_repeats;
    QVariantMap m_checklist;
    QString m_checklistTarget;
    QString m_status,m_preview,m_action,m_pendingSetting;
    bool m_available=false,m_timedOut=false,m_oversized=false;
};
