#pragma once
#include <QObject>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QNetworkReply>
#include <QVariantList>
#include <QSyntaxHighlighter>
#include <QQuickTextDocument>

class WritingControls:public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(bool autoCorrect READ autoCorrect WRITE setAutoCorrect NOTIFY changed)
public:
    explicit WritingControls(QObject *parent=nullptr);
    ~WritingControls() override;
    bool busy()const{return m_fix;}
    QString status()const{return m_status;}
    bool autoCorrect()const;
    void setAutoCorrect(bool on);
    void setAvailable(bool on);
    Q_INVOKABLE void check(const QString &text);
    Q_INVOKABLE void fix(const QString &text);
    Q_INVOKABLE void setDocument(QQuickTextDocument *document);
    Q_INVOKABLE void clearMarks();
signals:
    void changed();
    void checked(const QString &original,const QVariantList &words);
    void fixed(const QString &original,const QString &replacement);
private:
    void request(const QString &text,bool fix);
    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_spell,m_fix;
    QPointer<QSyntaxHighlighter> m_highlighter;
    QString m_origin,m_status;
    bool m_available=false,m_dictionaryMissing=false;
    int m_generation=0;
};
