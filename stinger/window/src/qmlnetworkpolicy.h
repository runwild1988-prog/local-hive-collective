#pragma once
#include <QQmlNetworkAccessManagerFactory>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QTimer>
// Standalone QML may load embedded resources and explicit data URLs only.
// Do not install this globally in Hive's shared engine: it owns other pages.
class BlockedQmlReply final: public QNetworkReply {
public:
    BlockedQmlReply(const QNetworkRequest &request,QObject *parent):QNetworkReply(parent){
        setRequest(request);setUrl(request.url());setOperation(QNetworkAccessManager::GetOperation);
        open(QIODevice::ReadOnly);setError(QNetworkReply::ContentAccessDenied,"QML resource is not embedded");
        QTimer::singleShot(0,this,[this]{setFinished(true);emit errorOccurred(error());emit finished();});
    }
    void abort() override {}
    qint64 readData(char*,qint64) override {return -1;}
};
class LocalQmlNetwork final: public QNetworkAccessManager {
public: using QNetworkAccessManager::QNetworkAccessManager;
protected:
    QNetworkReply *createRequest(Operation op,const QNetworkRequest &request,QIODevice *data=nullptr) override {
        if(request.url().scheme()!="qrc"&&request.url().scheme()!="data")return new BlockedQmlReply(request,this);
        return QNetworkAccessManager::createRequest(op,request,data);
    }
};
class LocalQmlNetworkFactory final: public QQmlNetworkAccessManagerFactory {
public: QNetworkAccessManager *create(QObject *parent) override {return new LocalQmlNetwork(parent);}
};
