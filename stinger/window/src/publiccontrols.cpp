#include "runtimeauth.h"
#include "windowtarget.h"
#include "publiccontrols.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QNetworkProxy>
#include <QFileInfo>
#include <QGuiApplication>
#include <QClipboard>
#include <QMimeData>
#include <QImage>
#include <QFile>
#include <QMediaDevices>
#include <QAudioDevice>
#include <QDataStream>
#include <QRegularExpression>

PublicControls::PublicControls(QObject *parent,const QString &origin):QObject(parent),m_origin(origin){
    if(m_origin.isEmpty())m_origin=WindowTarget::origin();
    QUrl u(m_origin);
    if(u.scheme()!="http"||u.host()!="127.0.0.1"||u.port()<1||!u.path().isEmpty()||!u.userInfo().isEmpty()||u.hasQuery()||u.hasFragment())m_origin.clear();
    m_network.setProxy(QNetworkProxy::NoProxy);
    connect(this,&PublicControls::changed,this,&PublicControls::startAutoRead,Qt::QueuedConnection);
    m_player.setAudioOutput(&m_output);m_output.setVolume(.8);
    connect(&m_player,&QMediaPlayer::playbackStateChanged,this,&PublicControls::changed);
    connect(&m_player,&QMediaPlayer::mediaStatusChanged,this,[this](QMediaPlayer::MediaStatus status){
        if(status==QMediaPlayer::EndOfMedia && m_speechActive && m_playingPart){
            m_playingPart=false;
            const int generation=m_speechGeneration;
            QTimer::singleShot(0,this,[this,generation]{if(generation==m_speechGeneration)advanceSpeech();});
        }
    });
    connect(&m_player,&QMediaPlayer::errorOccurred,this,[this]{if(m_speechActive)speechFailed(tr("Audio playback failed. Check the output device."));});
    connect(&m_picker,&FilePicker::openSelected,this,[this](const QUrl &url){upload(url);});
    connect(&m_picker,&FilePicker::failed,this,[this](const QString &text){if(permitted())fail(text);});
    connect(&m_folderPicker,&FilePicker::openSelected,this,[this](const QUrl &url){if(url.isLocalFile())linkModelFolder(url.toLocalFile());else if(permitted())fail(tr("Choose a local model folder."));});
    connect(&m_folderPicker,&FilePicker::failed,this,[this](const QString &text){if(permitted())fail(text);});
    connect(&m_programPicker,&FilePicker::openSelected,this,[this](const QUrl &url){if(url.isLocalFile())setLlamaServerPath(url.toLocalFile());else if(permitted())fail(tr("Choose a local llama-server program."));});
    connect(&m_programPicker,&FilePicker::failed,this,[this](const QString &text){if(permitted())fail(text);});
    m_recordLimit.setSingleShot(true);m_recordLimit.setInterval(60000);
    connect(&m_recordLimit,&QTimer::timeout,this,&PublicControls::finishRecording);
    connect(&m_recorded,&QIODevice::bytesWritten,this,[this]{if(m_recording && m_recorded.size()>20*1024*1024)QTimer::singleShot(0,this,&PublicControls::finishRecording);});
}
PublicControls::~PublicControls(){
    m_recordLimit.stop();m_recordLimit.disconnect(this);m_recorded.disconnect(this);m_picker.disconnect(this);m_folderPicker.disconnect(this);m_programPicker.disconnect(this);m_player.disconnect(this);
    for(auto *r:m_network.findChildren<QNetworkReply*>()){r->disconnect(this);r->abort();}
    if(m_source){m_source->disconnect(this);m_source->stop();delete m_source;m_source=nullptr;}
    m_player.stop();m_player.setSourceDevice(nullptr);
}
QString PublicControls::currentLabel()const{for(const auto &v:m_models)if(v.toMap().value("name").toString()==m_current)return v.toMap().value("label").toString();return m_current;}
void PublicControls::setPrivate(){m_private=true;m_autoRead=false;suspend();m_files.clear();m_models.clear();}
void PublicControls::suspend(){
    m_available=false;
    cancelModelFolderPicker();m_modelFolders.clear();
    m_llamaServerKnown=false;m_llamaServerFound=false;m_llamaServerChosen=false;m_llamaServerPath.clear();m_llamaServerProblem.clear();m_llamaServerSuggestions.clear();
    ++m_generation;
    if(m_reply)m_reply->abort();
    if(working())m_status=tr("Request interrupted. Refresh before retrying.");
    m_operation.clear();cancelRecording();stopSpeech();
}
QNetworkRequest PublicControls::request(const QString &path,int timeout)const{
    QNetworkRequest r(QUrl(m_origin+path));RuntimeAuth::apply(r);r.setRawHeader("Origin",m_origin.toUtf8());
    r.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);r.setTransferTimeout(timeout);return r;
}
void PublicControls::begin(const QString &op,const QString &status){m_operation=op;m_status=status;emit changed();}
void PublicControls::fail(const QString &text){m_operation.clear();m_status=text.left(1000);emit changed();}
void PublicControls::watch(QNetworkReply *reply,qint64 limit,std::function<void(int,const QByteArray &)> done){
    m_reply=reply;const int generation=m_generation;
    connect(reply,&QNetworkReply::readyRead,this,[reply,limit]{if(reply->bytesAvailable()>limit)reply->abort();});
    connect(reply,&QNetworkReply::finished,this,[this,reply,limit,generation,done]{
        reply->deleteLater();if(m_reply==reply)m_reply=nullptr;
        if(generation!=m_generation)return;
        const int code=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto raw=reply->readAll();
        if(raw.size()>limit || code==0 || (code>=300 && code<400)){fail(tr("The local service did not confirm the request. Refresh before retrying."));return;}
        done(code,raw);
    });
}
void PublicControls::jsonRequest(const QString &path,const QJsonObject *body,int timeout,std::function<void(int,const QJsonObject &)> done){
    auto r=request(path,timeout);r.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");
    auto *reply=body?m_network.post(r,QJsonDocument(*body).toJson(QJsonDocument::Compact)):m_network.get(r);
    watch(reply,1024*1024,[this,done](int code,const QByteArray &raw){
        QJsonParseError e;const auto d=QJsonDocument::fromJson(raw,&e);
        if(e.error!=QJsonParseError::NoError||!d.isObject()){fail(tr("The local service returned an invalid response."));return;}
        done(code,d.object());
    });
}
void PublicControls::observeModel(const QString &name){
    if(m_private||name.isEmpty()||name.size()>200||switching()||m_current==name)return;
    if(m_operation=="catalog"){++m_generation;if(m_reply)m_reply->abort();m_operation.clear();}
    m_current=name;emit changed();
}
void PublicControls::refreshModels(){refreshModelsThen(false);}
void PublicControls::refreshModelsThen(bool refreshLlama){
    if(!permitted()||working()||m_recording)return;
    begin("catalog",tr("Checking models…"));
    // A missing route may return plain text or HTML, so inspect status before JSON.
    watch(m_network.get(request("/model",15000)),1024*1024,[this,refreshLlama](int code,const QByteArray &raw){
        if(code==404){m_modelsAvailable=false;m_models.clear();m_current.clear();m_operation.clear();m_status.clear();emit changed();return;}
        const auto v=QJsonDocument::fromJson(raw).object();
        if(code!=200||!v.value("models").isArray()){fail(v.value("message").toString(tr("Models are unavailable.")));return;}
        m_modelsAvailable=true;m_current=v.value("current").toString();m_serverBusy=v.value("busy").toBool()||v.value("switching").toBool();
        m_models.clear();for(const auto &entry:v.value("models").toArray()){
            const auto o=entry.toObject();if(!o.value("name").isString()||!o.value("label").isString())continue;
            m_models.append(o.toVariantMap());
        }
        m_operation.clear();m_status=tr("Model list updated");emit changed();
        if(refreshLlama)refreshLlamaServer();
    });
}
void PublicControls::switchModel(const QString &name){
    if(!permitted()||working()||m_recording||m_serverBusy||name==m_current)return;
    QVariantMap selected;for(const auto &v:m_models)if(v.toMap().value("name").toString()==name)selected=v.toMap();
    if(selected.isEmpty()){fail(tr("Refresh the model list before switching."));return;}
    if(!selected.value("problem").toString().isEmpty()){fail(selected.value("problem").toString());return;}
    stopSpeech();begin("model",tr("Switching…"));const QJsonObject body{{"model",name}};
    jsonRequest("/model",&body,320000,[this](int code,const QJsonObject &v){
        if(v.value("current").isString())m_current=v.value("current").toString();
        m_operation.clear();m_status=v.value("message").toString(code==200?tr("Model changed"):tr("Model switch was not confirmed. Refresh the model list."));emit changed();
    });
}
void PublicControls::chooseFile(){if(permitted()&&!working()&&!m_recording&&m_files.size()<10)m_picker.openVideo();}
bool PublicControls::pastePicture(){
    if(!permitted()||working()||m_recording||m_files.size()>=10)return false;
    const auto *mime=QGuiApplication::clipboard()->mimeData();
    if(!mime||!mime->hasImage())return false; // Let ordinary text paste continue.
    const QImage image=qvariant_cast<QImage>(mime->imageData());
    if(image.isNull()||image.width()>8192||image.height()>8192||qint64(image.width())*image.height()>32000000){
        fail(tr("Clipboard picture is too large or unreadable (maximum 32 megapixels)."));return true;
    }
    QByteArray png;QBuffer buffer(&png);buffer.open(QIODevice::WriteOnly);
    if(!image.save(&buffer,"PNG")||png.size()>25*1024*1024){fail(tr("Clipboard picture exceeds the 25 MiB attachment limit."));return true;}
    uploadBytes(png,"clipboard.png");return true;
}
bool PublicControls::uploadBytes(const QByteArray &bytes,const QString &name){
    begin("upload",tr("Uploading %1…").arg(name));auto r=request("/upload",120000);
    r.setRawHeader("X-Filename",QUrl::toPercentEncoding(name));r.setHeader(QNetworkRequest::ContentTypeHeader,"application/octet-stream");
    watch(m_network.post(r,bytes),1024*1024,[this](int code,const QByteArray &raw){
        const auto v=QJsonDocument::fromJson(raw).object();
        if(code!=200||!QRegularExpression("^[0-9a-f]{12}$").match(v.value("id").toString()).hasMatch()){fail(v.value("error").toString(tr("Attachment upload failed.")));return;}
        m_files.append(v.toVariantMap());m_operation.clear();m_status=tr("Attachment ready");emit changed();
    });return true;
}
bool PublicControls::upload(const QUrl &url){
    if(!permitted()||working()||m_recording||m_files.size()>=10)return false;
    QFileInfo f(url.toLocalFile());
    const QStringList media={"mp3","wav","m4a","aac","ogg","opus","flac","wma","webm","mp4","mov","mkv","avi","m4v","3gp"};
    const qint64 limit=(media.contains(f.suffix().toLower())?300:25)*1024*1024;
    if(!url.isLocalFile()||!f.isFile()||f.size()<=0||f.size()>limit){fail(tr("Choose a readable file: up to 25 MiB, or 300 MiB for audio/video."));return false;}
    auto *file=new QFile(f.absoluteFilePath());if(!file->open(QIODevice::ReadOnly)){delete file;fail(tr("The selected file could not be opened."));return false;}
    begin("upload",tr("Uploading %1…").arg(f.fileName()));auto r=request("/upload",120000);r.setRawHeader("X-Filename",QUrl::toPercentEncoding(f.fileName()));r.setHeader(QNetworkRequest::ContentTypeHeader,"application/octet-stream");
    auto *reply=m_network.post(r,file);file->setParent(reply);
    watch(reply,1024*1024,[this](int code,const QByteArray &raw){
        const auto v=QJsonDocument::fromJson(raw).object();
        if(code!=200||!QRegularExpression("^[0-9a-f]{12}$").match(v.value("id").toString()).hasMatch()){fail(v.value("error").toString(tr("Attachment upload failed.")));return;}
        m_files.append(v.toVariantMap());m_operation.clear();m_status=tr("Attachment ready. Send it with your message.");emit changed();
    });return true;
}
QStringList PublicControls::fileIds()const{QStringList out;for(const auto &v:m_files)out.append(v.toMap().value("id").toString());return out;}
void PublicControls::removeFile(int i){if(i>=0&&i<m_files.size()){m_files.removeAt(i);emit changed();}}
void PublicControls::clearFiles(){m_files.clear();emit changed();}
void PublicControls::setAvailable(bool value){m_available=value;if(value)startAutoRead();}
void PublicControls::setAutoRead(bool on){
    m_autoRead=on&&!m_private;
    if(!m_autoRead)stopSpeech();
    emit changed();
}
void PublicControls::readNewAnswer(const QString &text){
    if(!m_autoRead||m_private||m_recording||text.trimmed().isEmpty())return;
    m_autoPending.append(text);startAutoRead();
}
void PublicControls::startAutoRead(){
    if(!m_autoRead||m_autoPending.isEmpty()||!permitted()||working()||m_recording||speaking())return;
    const auto text=m_autoPending.takeFirst();
    const auto rest=m_autoPending;m_autoPending.clear();speak(text);m_autoPending=rest;
}
void PublicControls::speechFailed(const QString &message){stopSpeech();m_status=message;emit changed();}
void PublicControls::speechRequest(const QString &path,const QJsonObject &body,qint64 limit,std::function<void(int,const QByteArray &)> done){
    auto r=request(path,90000);r.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");
    auto *reply=m_network.post(r,QJsonDocument(body).toJson(QJsonDocument::Compact));
    m_speechReply=reply;const int generation=m_speechGeneration;
    connect(reply,&QNetworkReply::readyRead,this,[reply,limit]{if(reply->bytesAvailable()>limit)reply->abort();});
    connect(reply,&QNetworkReply::finished,this,[this,reply,limit,generation,done]{
        reply->deleteLater();if(m_speechReply==reply)m_speechReply=nullptr;
        if(generation!=m_speechGeneration||!m_speechActive)return;
        const int code=reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const auto bytes=reply->isOpen()?reply->readAll():QByteArray();
        if(bytes.size()>limit||code==0||(code>=300&&code<400)||
           (code<300&&reply->error()!=QNetworkReply::NoError)){
            speechFailed(tr("Speech was interrupted. Try reading the answer again."));return;
        }
        done(code,bytes);
    });
}
void PublicControls::speak(const QString &text){
    if(!permitted()||working()||m_recording||text.trimmed().isEmpty())return;
    stopSpeech();
    // Refuse with an explanation rather than silently clipping an answer.
    if(text.toUcs4().size()>200000){m_status=tr("This answer is too long to read aloud (limit: 200,000 characters).");emit changed();return;}
    m_speechActive=true;m_status=tr("Preparing speech…");emit changed();
    speechRequest(WindowTarget::api("aloud"),{{"text",text}},2*1024*1024,[this](int code,const QByteArray &raw){
        const auto body=QJsonDocument::fromJson(raw).object();
        if(code==413){speechFailed(tr("This answer is too large for the assistant’s read-aloud service."));return;}
        if(code==404){speechFailed(tr("This assistant service needs the read-aloud update. Reconnect after it is updated."));return;}
        if(code!=200||!body["parts"].isArray()) {speechFailed(tr("Speech could not be prepared."));return;}
        const auto parts=body["parts"].toArray();
        if(parts.size()>10000){speechFailed(tr("Speech could not be prepared."));return;}
        for(const auto &v:parts){
            if(!v.isString()||v.toString().toUcs4().size()>900){speechFailed(tr("Speech could not be prepared."));return;}
            if(!v.toString().trimmed().isEmpty())m_speechParts.append(v.toString());
        }
        if(m_speechParts.isEmpty()){finishSpeech(tr("Nothing to read aloud."));return;}
        fetchSpeechPart();
    });
}
void PublicControls::fetchSpeechPart(){
    if(!m_speechActive||m_speechReply||!m_nextAudio.isEmpty())return;
    if(m_nextPart>=m_speechParts.size()){if(!m_playingPart)advanceSpeech();return;}
    const auto part=m_speechParts[m_nextPart++];
    speechRequest("/tts",{{"text",part}},32*1024*1024,[this](int code,const QByteArray &data){
        if(code==204){fetchSpeechPart();return;}
        if(code!=200||data.size()<44||!data.startsWith("RIFF")||data.mid(8,4)!="WAVE"){
            speechFailed(tr("Speech could not be prepared."));return;
        }
        m_nextAudio=data;advanceSpeech();
    });
}
void PublicControls::advanceSpeech(){
    if(!m_speechActive||m_playingPart)return;
    if(!m_nextAudio.isEmpty()){
        m_player.stop();m_player.setSourceDevice(nullptr);m_speech.close();
        m_speech.setData(m_nextAudio);m_nextAudio.clear();m_speech.open(QIODevice::ReadOnly);
        m_playingPart=true;m_player.setSourceDevice(&m_speech,QUrl("speech.wav"));
        m_status=tr("Reading aloud");m_player.play();emit changed();
        fetchSpeechPart(); // At most one complete part buffered while the current part plays.
    }else if(!m_speechReply&&m_nextPart>=m_speechParts.size()){
        finishSpeech(tr("Finished reading aloud"));
    }else {m_status=tr("Preparing speech…");emit changed();}
}
void PublicControls::finishSpeech(const QString &status){
    const auto pending=m_autoPending;stopSpeech();m_autoPending=pending;m_status=status;emit changed();
}
void PublicControls::stopSpeech(){
    if(m_speechActive)m_status=tr("Reading stopped");
    ++m_speechGeneration;m_speechActive=false;m_playingPart=false;m_autoPending.clear();
    if(m_speechReply){auto reply=m_speechReply;m_speechReply=nullptr;reply->abort();}
    m_speechParts.clear();m_nextPart=0;m_nextAudio.clear();
    m_player.stop();m_player.setSourceDevice(nullptr);m_speech.close();m_speech.setData(QByteArray());emit changed();
}
QByteArray PublicControls::wave(const QByteArray &pcm,const QAudioFormat &f){
    QByteArray out;QDataStream d(&out,QIODevice::WriteOnly);d.setByteOrder(QDataStream::LittleEndian);
    d.writeRawData("RIFF",4);d<<quint32(36+pcm.size());d.writeRawData("WAVEfmt ",8);d<<quint32(16)<<quint16(f.sampleFormat()==QAudioFormat::Float?3:1)<<quint16(f.channelCount())<<quint32(f.sampleRate())<<quint32(f.sampleRate()*f.bytesPerFrame())<<quint16(f.bytesPerFrame())<<quint16(f.bytesPerSample()*8);d.writeRawData("data",4);d<<quint32(pcm.size());d.writeRawData(pcm.data(),pcm.size());return out;
}
void PublicControls::startRecording(){
    if(!permitted()||working()||m_recording)return;
    stopSpeech();
    const auto device=QMediaDevices::defaultAudioInput();if(device.isNull()){fail(tr("No microphone is available."));return;}
    m_format.setSampleRate(16000);m_format.setChannelCount(1);m_format.setSampleFormat(QAudioFormat::Int16);
    if(!device.isFormatSupported(m_format))m_format=device.preferredFormat();
    m_recorded.close();m_recorded.setData(QByteArray());m_recorded.open(QIODevice::WriteOnly);
    m_source=new QAudioSource(device,m_format,this);m_recording=true;m_status=tr("Recording… stop to review the transcript.");
    connect(m_source,&QAudioSource::stateChanged,this,[this](QAudio::State state){if(m_source&&m_recording&&state==QAudio::StoppedState&&m_source->error()!=QAudio::NoError){cancelRecording();fail(tr("Microphone capture failed."));}});
    m_source->start(&m_recorded);if(m_recording)m_recordLimit.start();emit changed();
}
void PublicControls::cancelRecording(){
    m_recordLimit.stop();if(m_recording)m_status=tr("Recording discarded");m_recording=false;
    if(m_source){auto *old=m_source;m_source=nullptr;old->disconnect(this);old->stop();old->deleteLater();}
    m_recorded.close();m_recorded.setData(QByteArray());emit changed();
}
void PublicControls::finishRecording(){
    if(!m_recording)return;
    m_recordLimit.stop();m_recording=false;
    if(m_source){auto *old=m_source;m_source=nullptr;old->disconnect(this);old->stop();old->deleteLater();}
    const auto bytes=wave(m_recorded.data(),m_format);m_recorded.close();m_recorded.setData(QByteArray());transcribe(bytes);
}
void PublicControls::transcribe(const QByteArray &wav){
    if(!permitted()||working()||m_recording)return;
    if(wav.size()<=44||wav.size()>25*1024*1024){fail(tr("The recording is empty or too long."));return;}
    begin("stt",tr("Transcribing…"));auto r=request("/stt",120000);r.setRawHeader("X-Filename","recording.wav");r.setHeader(QNetworkRequest::ContentTypeHeader,"audio/wav");
    watch(m_network.post(r,wav),1024*1024,[this](int code,const QByteArray &raw){
        const auto v=QJsonDocument::fromJson(raw).object();if(code!=200||!v.value("text").isString()){fail(v.value("error").toString(tr("Transcription failed.")));return;}
        m_operation.clear();m_status=tr("Review the transcript before sending.");emit transcribed(v.value("text").toString());emit changed();
    });
}
