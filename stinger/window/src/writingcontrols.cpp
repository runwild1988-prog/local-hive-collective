#include "writingcontrols.h"
#include "windowtarget.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QNetworkProxy>
#include <QSettings>
#include <QTextBlock>
#include <QTextCharFormat>

namespace {
class Marks:public QSyntaxHighlighter {
public:
    using QSyntaxHighlighter::QSyntaxHighlighter;
    QVariantList words;
    void highlightBlock(const QString &)override{
        QTextCharFormat mark;mark.setUnderlineStyle(QTextCharFormat::SpellCheckUnderline);mark.setUnderlineColor(QColor("#e75b75"));
        for(const auto &v:words){const auto w=v.toMap();if(w.value("line").toInt()==currentBlock().blockNumber())setFormat(w.value("at").toInt(),w.value("word").toString().size(),mark);}
    }
};
}
WritingControls::WritingControls(QObject *parent):QObject(parent),m_origin(WindowTarget::origin()){
    QUrl u(m_origin);if(u.scheme()!="http"||u.host()!="127.0.0.1"||u.port()<1||!u.path().isEmpty()||!u.userInfo().isEmpty()||u.hasQuery()||u.hasFragment())m_origin.clear();
    m_network.setProxy(QNetworkProxy::NoProxy);
}
WritingControls::~WritingControls(){for(auto *r:m_network.findChildren<QNetworkReply*>()){r->disconnect(this);r->abort();}delete m_highlighter;}
bool WritingControls::autoCorrect()const{return QSettings().value("stinger/autoCorrect",true).toBool();}
void WritingControls::setAutoCorrect(bool on){QSettings().setValue("stinger/autoCorrect",on);emit changed();}
void WritingControls::setAvailable(bool on){
    if(m_available==on)return;
    m_available=on;
    if(!on){m_dictionaryMissing=false;++m_generation;if(m_spell)m_spell->abort();if(m_fix)m_fix->abort();m_spell=nullptr;m_fix=nullptr;m_status.clear();clearMarks();emit changed();}
}
void WritingControls::setDocument(QQuickTextDocument *document){delete m_highlighter;m_highlighter=document?new Marks(document->textDocument()):nullptr;}
void WritingControls::clearMarks(){if(auto *h=static_cast<Marks*>(m_highlighter.data())){if(h->words.isEmpty())return;h->words.clear();h->rehighlight();}}
void WritingControls::check(const QString &text){request(text,false);}
void WritingControls::fix(const QString &text){request(text,true);}
void WritingControls::request(const QString &text,bool fixing){
    if((!fixing&&m_dictionaryMissing)||!m_available||m_origin.isEmpty()||text.trimmed().isEmpty()||text.size()>8000||m_fix)return;
    if(!fixing&&m_spell){m_spell->disconnect(this);m_spell->abort();m_spell->deleteLater();}
    QNetworkRequest req(QUrl(m_origin+(fixing?WindowTarget::api("fix-text"):WindowTarget::api("spell"))));
    req.setRawHeader("Origin",m_origin.toUtf8());req.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);req.setTransferTimeout(fixing?150000:25000);
    auto *reply=m_network.post(req,QJsonDocument(QJsonObject{{"text",text}}).toJson(QJsonDocument::Compact));
    if(fixing){m_fix=reply;m_status=tr("Checking spelling and grammar…");}else m_spell=reply;
    emit changed();const int generation=m_generation;
    connect(reply,&QNetworkReply::readyRead,this,[reply]{if(reply->bytesAvailable()>256*1024)reply->abort();});
    connect(reply,&QNetworkReply::finished,this,[this,reply,generation,text,fixing]{
        reply->deleteLater();if(generation!=m_generation)return;
        if(fixing&&m_fix!=reply)return;
        if(!fixing&&m_spell!=reply)return;
        if(fixing)m_fix=nullptr;else m_spell=nullptr;
        const auto raw=reply->isOpen()?reply->readAll():QByteArray();const auto body=QJsonDocument::fromJson(raw).object();
        if(raw.size()>256*1024||reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt()!=200||!body.value("ok").toBool()){
            if(!fixing&&body.value("missing")=="dictionary")m_dictionaryMissing=true;
            m_status=body.value("message").toString(tr("Typing help is unavailable. Your draft is unchanged.")).left(1000);clearMarks();emit changed();return;
        }
        m_status.clear();
        if(fixing){if(body.value("text").isString()&&body.value("text").toString().size()<=16000)emit fixed(text,body.value("text").toString());}
        else {
            QVariantList words;const auto lines=text.split('\n');
            for(const auto &v:body.value("words").toArray()){
                auto w=v.toObject().toVariantMap();int line=w.value("line").toInt(),at=w.value("at").toInt();const auto word=w.value("word").toString();
                if(line<0||line>=lines.size()||at<0||word.isEmpty())continue;
                const auto unicode=lines[line].toUcs4();if(at>unicode.size())continue;
                const int offset=QString::fromUcs4(reinterpret_cast<const char32_t*>(unicode.constData()),at).size();if(lines[line].mid(offset,word.size())!=word)continue;
                w["at"]=offset;words.append(w);if(words.size()>=1000)break;
            }
            if(auto *h=static_cast<Marks*>(m_highlighter.data())){if(h->document()->toPlainText()==text){h->words=words;h->rehighlight();}}
            emit checked(text,words);
        }
        emit changed();
    });
}
