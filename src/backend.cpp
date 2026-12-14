#include "backend.h"
#include <QGuiApplication>
#include <QClipboard>
#include <QDesktopServices>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QTcpSocket>
#include <QHostAddress>
#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QFont>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <signal.h>
#include <unistd.h>
bool Backend::request(const QString &tag,const QVariantMap &data){
    if(jobs.contains(tag))return false;
    auto p=new QProcess(this);jobs.insert(tag,p);
    p->setChildProcessModifier([]{::setsid();});
    auto timer=new QTimer(p);timer->setSingleShot(true);
    connect(timer,&QTimer::timeout,this,[this,tag]{cancel(tag);});
    connect(p,&QProcess::errorOccurred,this,[this,p,tag](QProcess::ProcessError err){
        if(err==QProcess::FailedToStart){jobs.remove(tag);emit result(tag,"{\"error\":\"Could not start the local Hive adapter\"}");p->deleteLater();}
    });
    connect(p,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this,p,tag,timer](int,QProcess::ExitStatus){
        timer->stop();auto bytes=p->readAllStandardOutput();QJsonParseError err;QJsonDocument::fromJson(bytes,&err);
        if(p->property("cancelled").toBool())bytes="{\"error\":\"Local run stopped. Remote work may continue; inspect the result before retrying.\"}";
        else if(err.error!=QJsonParseError::NoError)bytes="{\"error\":\"The local adapter returned an invalid response. Check service health.\"}";
        jobs.remove(tag);emit result(tag,QString::fromUtf8(bytes));p->deleteLater();
    });
    QString bridge=qEnvironmentVariable("HIVE_BRIDGE");
    if(bridge.isEmpty()){bridge="/usr/share/hive/bridge.py";if(!QFileInfo::exists(bridge))bridge=QDir::cleanPath(QCoreApplication::applicationDirPath()+"/../bridge.py");}   // a build run from its own source folder
    p->start("/usr/bin/python",{bridge});
    p->write(QJsonDocument(QJsonObject::fromVariantMap(data)).toJson(QJsonDocument::Compact));p->closeWriteChannel();
    timer->start(data.value("op")=="worker-run"?600000:60000);return true;
}
void Backend::cancel(const QString &tag){auto p=jobs.value(tag);if(!p)return;p->setProperty("cancelled",true);if(p->processId()>0)::kill(-p->processId(),SIGTERM);QTimer::singleShot(1500,p,[p]{if(p->state()!=QProcess::NotRunning && p->processId()>0)::kill(-p->processId(),SIGKILL);});}
void Backend::copy(const QString &text){QGuiApplication::clipboard()->setText(text);}
// Chats write Markdown. Render it for reading, with raw HTML dropped and images replaced by their
// address as text, so displaying a message can never fetch anything.
QString Backend::formatted(const QString &markdown) const{
    QTextDocument doc;QFont font=QGuiApplication::font();font.setPixelSize(15);doc.setDefaultFont(font);
    // GitHub-style tables, task lists and bare links, but not ~strikethrough~: chats write paths such as ~/Work
    // and a second ~ later in the message would strike out everything between them. 0x0200 strikethrough, 0x4000 underline.
    doc.setMarkdown(markdown,QTextDocument::MarkdownFeatures((QTextDocument::MarkdownDialectGitHub & ~0x4200)|QTextDocument::MarkdownNoHTML));
    struct Image{int position;int length;QString name;};QList<Image> images;
    for(QTextBlock block=doc.begin();block!=doc.end();block=block.next())
        for(auto it=block.begin();!it.atEnd();++it){auto part=it.fragment();if(part.charFormat().isImageFormat())images.append({part.position(),part.length(),part.charFormat().toImageFormat().name()});}
    QTextCursor cursor(&doc);
    for(auto image=images.crbegin();image!=images.crend();++image){cursor.setPosition(image->position);cursor.setPosition(image->position+image->length,QTextCursor::KeepAnchor);cursor.insertText("[image: "+image->name+"]",QTextCharFormat());}
    return doc.toHtml();
}
bool Backend::open(const QString &path){QUrl url(path);if(QFileInfo(path).exists())url=QUrl::fromLocalFile(path);if(!QStringList{"file","http","https"}.contains(url.scheme()))return false;return QDesktopServices::openUrl(url);}
QVariantMap Backend::draft(const QString &key){
    QSettings s;
    if(s.contains("drafts/"+key))return s.value("drafts/"+key).toMap();
    // Preserve group drafts from the old floating panel without moving or deleting it.
    QSettings legacy(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation)+"/common-room-drafts.ini",QSettings::IniFormat);
    auto saved=legacy.value("drafts/"+key+"/_group").toString().toUtf8();
    return QJsonDocument::fromJson(saved).object().toVariantMap();
}
void Backend::saveDraft(const QString &key,const QString &text,const QVariantList &files,const QString &request,bool quiet){QSettings s;s.setValue("drafts/"+key,QVariantMap{{"text",text},{"files",files},{"request",request},{"quiet",quiet}});s.sync();}
QString Backend::preference(const QString &key){QSettings s;return s.value("preferences/"+key).toString();}
void Backend::setPreference(const QString &key,const QString &value){QSettings s;s.setValue("preferences/"+key,value);s.sync();}

void Backend::rewatch(){
    // The write-ahead file comes and goes; watch whichever of the three exist right now.
    for(const auto &path:{board,board+"-wal",QFileInfo(board).absolutePath()})
        if(QFileInfo::exists(path) && !watcher->files().contains(path) && !watcher->directories().contains(path))watcher->addPath(path);
}
void Backend::watchBoard(const QString &database){
    if(database.isEmpty() || database==board)return;
    board=database;
    if(watcher)watcher->deleteLater();
    watcher=new QFileSystemWatcher(this);
    auto changed=[this]{rewatch();emit boardChanged();};
    connect(watcher,&QFileSystemWatcher::fileChanged,this,changed);
    connect(watcher,&QFileSystemWatcher::directoryChanged,this,changed);
    rewatch();
}
#include <QEvent>
#include <QDateTime>
// An animation that never stops makes the whole window redraw at the screen's full rate, all day.
// The window therefore asks to hear about use, and rests its motion a little after the last of it.
void Backend::watchInput(){if(watchingInput)return;watchingInput=true;qApp->installEventFilter(this);}
bool Backend::eventFilter(QObject *,QEvent *event){
    switch(event->type()){
    case QEvent::MouseMove:case QEvent::MouseButtonPress:case QEvent::Wheel:case QEvent::KeyPress:case QEvent::TouchBegin:case QEvent::TouchUpdate:case QEvent::TabletMove:{
        // One event passes here several times on its way down; twice a second is plenty.
        auto now=QDateTime::currentMSecsSinceEpoch();
        if(now-lastInput>=500){lastInput=now;emit input();}
        break;}
    default:break;
    }
    return false;
}
#include <QMimeData>
#include <QImage>
#include <QUrl>
// Ctrl+V with a screenshot or copied files on the clipboard: hand back paths the message can attach.
// Words are left to the text box. A picture copied together with words (a spreadsheet does this) counts as words.
QStringList Backend::clipboardFiles(){
    QStringList out;const QMimeData *held=QGuiApplication::clipboard()->mimeData();if(!held)return out;
    if(held->hasUrls()){
        for(const QUrl &url:held->urls())if(url.isLocalFile() && QFileInfo(url.toLocalFile()).isFile())out.append(url.toLocalFile());
        if(!out.isEmpty())return out;
    }
    if(!held->hasImage() || held->hasText())return out;
    QImage image=qvariant_cast<QImage>(held->imageData());if(image.isNull())return out;
    QDir folder(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)+"/pasted");if(!folder.mkpath("."))return out;
    // Hive's own copies of pasted pictures. A sent message has its own copy by then, so a month is long enough for a draft.
    const auto old=QDateTime::currentDateTime().addDays(-30);
    for(const QFileInfo &file:folder.entryInfoList({"pasted-*.png"},QDir::Files))if(file.lastModified()<old)QFile::remove(file.absoluteFilePath());
    QString stem="pasted-"+QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss"),path=folder.filePath(stem+".png");
    for(int n=2;QFileInfo::exists(path);++n)path=folder.filePath(stem+"-"+QString::number(n)+".png");
    if(image.save(path,"PNG"))out.append(path);
    return out;
}

#include <QSyntaxHighlighter>
#include <QQuickTextDocument>
#include <QRegularExpression>
#include <QLocale>
#include <QSet>
#include <hunspell.hxx>
#include <memory>
// Spelling uses the word lists installed on the computer for hunspell, the same ones other programs use.
// HIVE_DICTIONARIES names the only folder to look in; it is for the tests.
struct Backend::Speller {
    std::unique_ptr<Hunspell> list;QString language;QStringEncoder to;QStringDecoder from;
    std::string bytes(QString word){word.replace(QChar(0x2019),'\'');QByteArray b=to.encode(word);return std::string(b.constData(),size_t(b.size()));}
    bool known(const QString &word){return list->spell(bytes(word));}
    QStringList suggest(const QString &word){QStringList out;for(const auto &s:list->suggest(bytes(word))){out.append(from.decode(QByteArrayView(s.data(),qsizetype(s.size()))));if(out.size()==5)break;}return out;}
};
static QStringList wordListFolders(){
    const QString only=qEnvironmentVariable("HIVE_DICTIONARIES");if(!only.isEmpty())return {only};
    QStringList out;for(const auto &base:QStandardPaths::standardLocations(QStandardPaths::GenericDataLocation))out<<base+"/hunspell"<<base+"/myspell/dicts"<<base+"/myspell";
    return out;
}
Backend::Speller *Backend::words(){
    if(spellerTried)return speller;
    spellerTried=true;
    QStringList wanted;const QString chosen=preference("spellLanguage");if(!chosen.isEmpty())wanted<<chosen;
    wanted<<QLocale::system().name();for(QString tag:QLocale::system().uiLanguages())wanted<<tag.replace('-','_');
    wanted<<"en_US"<<"en_GB";
    QString found,language;const auto folders=wordListFolders();
    for(const auto &name:wanted){for(const auto &folder:folders){if(QFileInfo::exists(folder+"/"+name+".dic") && QFileInfo::exists(folder+"/"+name+".aff")){found=folder+"/"+name;language=name;break;}}if(!found.isEmpty())break;}
    if(found.isEmpty())return nullptr;
    auto s=new Speller;s->list.reset(new Hunspell((found+".aff").toUtf8().constData(),(found+".dic").toUtf8().constData()));s->language=language;
    s->to=QStringEncoder(s->list->get_dict_encoding().c_str());s->from=QStringDecoder(s->list->get_dict_encoding().c_str());
    if(!s->to.isValid() || !s->from.isValid()){s->to=QStringEncoder(QStringEncoder::Utf8);s->from=QStringDecoder(QStringDecoder::Utf8);}
    QSettings saved;for(const auto &word:saved.value("spelling/words").toStringList())s->list->add(s->bytes(word));
    speller=s;return speller;
}
// The words worth checking in one line: ordinary words only. Names of files, addresses, @names, code,
// anything with a digit, and words written in capitals or camelCase are left alone.
struct Span{int start;int length;};
static QList<Span> ordinaryWords(const QString &line){
    static const QRegularExpression piece("\\S+"),word("[\\p{L}\\p{M}]+(?:['\\x{2019}][\\p{L}\\p{M}]+)*"),skip("[0-9@/\\\\_#`=<>{}\\[\\]|~$%^*+]|\\S[.:]\\S");
    QList<Span> out;
    for(auto pieces=piece.globalMatch(line);pieces.hasNext();){
        auto p=pieces.next();const QString token=p.captured();
        if(skip.match(token).hasMatch())continue;
        for(auto found=word.globalMatch(token);found.hasNext();){
            auto w=found.next();const QString text=w.captured();if(text.size()<2)continue;
            bool capitalInside=false;for(int i=1;i<text.size();++i)if(text[i].isUpper()){capitalInside=true;break;}
            if(!capitalInside)out.append({int(p.capturedStart()+w.capturedStart()),int(text.size())});
        }
    }
    return out;
}
class SpellMarks:public QSyntaxHighlighter {
public:
    SpellMarks(QTextDocument *document,Backend *owner):QSyntaxHighlighter(document),backend(owner){}
    QPointer<Backend> backend;int caret=-1;
    std::function<bool(const QString&)> known;
protected:
    void highlightBlock(const QString &text) override {
        if(!backend || !known)return;
        QTextCharFormat wrong;wrong.setFontUnderline(true);wrong.setUnderlineColor(QColor("#ff5c7a"));wrong.setUnderlineStyle(QTextCharFormat::SingleUnderline);
        const int at=caret-currentBlock().position();
        // The word being typed is not judged until the caret leaves it.
        for(const auto &span:ordinaryWords(text))if(!(at>=span.start && at<=span.start+span.length) && !known(text.mid(span.start,span.length)))setFormat(span.start,span.length,wrong);
    }
};
static SpellMarks *marksOf(QObject *textDocument){auto quick=qobject_cast<QQuickTextDocument*>(textDocument);return quick && quick->textDocument()?dynamic_cast<SpellMarks*>(quick->textDocument()->findChild<QSyntaxHighlighter*>(QString(),Qt::FindDirectChildrenOnly)):nullptr;}
bool Backend::spelling() const {QSettings s;return s.value("preferences/spellCheck").toString()!="off";}
bool Backend::spellReady(){return words()!=nullptr;}
QString Backend::spellLanguage(){return words()?speller->language:QString();}
void Backend::spellCheck(QObject *textDocument){
    auto quick=qobject_cast<QQuickTextDocument*>(textDocument);if(!quick || !quick->textDocument() || marksOf(textDocument))return;
    auto marks=new SpellMarks(quick->textDocument(),this);marked.append(marks);
    marks->known=[this](const QString &word){return !spelling() || !words() || speller->known(word);};
    marks->rehighlight();
}
void Backend::caretMoved(QObject *textDocument,int position){
    auto marks=marksOf(textDocument);if(!marks || marks->caret==position)return;
    auto document=marks->document();auto before=document->findBlock(marks->caret),after=document->findBlock(position);marks->caret=position;
    if(before.isValid())marks->rehighlightBlock(before);
    if(after.isValid() && after!=before)marks->rehighlightBlock(after);
}
QVariantMap Backend::wordAt(QObject *textDocument,int position){
    auto quick=qobject_cast<QQuickTextDocument*>(textDocument);if(!quick || !quick->textDocument())return {};
    auto block=quick->textDocument()->findBlock(position);if(!block.isValid())return {};
    const QString line=block.text();const int at=position-block.position();
    for(const auto &span:ordinaryWords(line)){
        if(at<span.start || at>span.start+span.length)continue;
        const QString word=line.mid(span.start,span.length);const bool wrong=spelling() && words() && !speller->known(word);
        return {{"word",word},{"start",block.position()+span.start},{"end",block.position()+span.start+span.length},{"wrong",wrong},{"suggestions",wrong?speller->suggest(word):QStringList()}};
    }
    return {};
}
Backend::~Backend(){delete speller;stopVoice();for(auto p:jobs.values()){if(p->processId()>0)::kill(-p->processId(),SIGTERM);p->waitForFinished(1000);}}
static void markAgain(const QList<QPointer<QObject>> &marked){for(const auto &one:marked)if(one)static_cast<SpellMarks*>(one.data())->rehighlight();}
void Backend::learnWord(const QString &word){
    if(word.isEmpty() || !words())return;
    QSettings s;auto saved=s.value("spelling/words").toStringList();if(!saved.contains(word)){saved.append(word);s.setValue("spelling/words",saved);s.sync();}
    speller->list->add(speller->bytes(word));markAgain(marked);
}
void Backend::setSpelling(bool on){if(on==spelling())return;setPreference("spellCheck",on?"":"off");markAgain(marked);emit spellChanged();}

#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusObjectPath>
#include <QDBusMetaType>
#include <QUuid>
void Backend::chooseFiles(){
    auto bus=QDBusConnection::sessionBus();QString token="hive"+QUuid::createUuid().toString(QUuid::Id128);
    QString sender=bus.baseService().mid(1).replace('.','_');
    QString path="/org/freedesktop/portal/desktop/request/"+sender+"/"+token;
    bus.connect("org.freedesktop.portal.Desktop",path,"org.freedesktop.portal.Request","Response",this,SLOT(fileResponse(uint,QVariantMap)));
    QDBusInterface chooser("org.freedesktop.portal.Desktop","/org/freedesktop/portal/desktop","org.freedesktop.portal.FileChooser",bus);
    auto call=chooser.asyncCall("OpenFile",QString(),tr("Attach files"),QVariantMap{{"handle_token",token},{"multiple",true},{"modal",true}});
    auto watcher=new QDBusPendingCallWatcher(call,this);
    connect(watcher,&QDBusPendingCallWatcher::finished,this,[this,watcher]{QDBusPendingReply<QDBusObjectPath> reply=*watcher;if(reply.isError())emit result("picker","{\"error\":\"The system file picker is unavailable. You can still drag files into the message box.\"}");watcher->deleteLater();});
}
void Backend::fileResponse(uint response,const QVariantMap &results){if(response!=0)return;QStringList paths;for(const auto &uri:qdbus_cast<QStringList>(results.value("uris"))){auto url=QUrl(uri);if(url.isLocalFile())paths.append(url.toLocalFile());}emit filesSelected(paths);}

// An assistant's own desktop app, when its owner named one: launchers/<assistant> in Hive's settings file holds the name of
// a desktop entry (without .desktop). Nothing is built in, because which app that is differs from one computer to the next.
static QString providerLauncher(const QString &provider){
    static const QRegularExpression plain(QStringLiteral("\\A[A-Za-z0-9._-]{1,100}\\z"));
    if(!plain.match(provider).hasMatch())return {};
    const QString name=QSettings().value("launchers/"+provider).toString();
    return plain.match(name).hasMatch()?name:QString();
}
bool Backend::providerAvailable(const QString &provider) const{
    if(provider=="claude")return !QStandardPaths::findExecutable("claude").isEmpty();
    const QString desktop=providerLauncher(provider);
    if(desktop.isEmpty() || QStandardPaths::findExecutable("gtk-launch").isEmpty())return false;
    const auto path=QStandardPaths::locate(QStandardPaths::GenericDataLocation,"applications/"+desktop+".desktop");
    if(path.isEmpty())return false;
    QSettings entry(path,QSettings::IniFormat);entry.beginGroup("Desktop Entry");
    if(entry.value("Hidden",false).toBool())return false;
    auto command=entry.value("TryExec").toString();
    if(command.isEmpty()){
        auto parts=QProcess::splitCommand(entry.value("Exec").toString());
        if(parts.isEmpty())return false;
        command=parts.first();
    }
    return command.startsWith('/')?QFileInfo(command).isExecutable():!QStandardPaths::findExecutable(command).isEmpty();
}

bool Backend::openProvider(const QString &provider){
    if(!providerAvailable(provider))return false;
    if(provider=="claude")return QProcess::startDetached("claude",{"--desktop"});
    const QString desktop=providerLauncher(provider);
    return !desktop.isEmpty() && QProcess::startDetached("gtk-launch",{desktop});
}

static QString voiceScript(){
    QString bridge=qEnvironmentVariable("HIVE_BRIDGE");
    if(bridge.isEmpty()){bridge="/usr/share/hive/bridge.py";if(!QFileInfo::exists(bridge))bridge=QDir::cleanPath(QCoreApplication::applicationDirPath()+"/../bridge.py");}   // a build run from its own source folder
    return QFileInfo(bridge).absolutePath()+"/voice.py";
}
// Voice is optional. The window asks these before it shows any voice control, so a computer
// without the tools sees none. HIVE_VOICE=on/off is for the tests, which have no microphone.
static int voiceForced(){auto v=qEnvironmentVariable("HIVE_VOICE");return v=="on"?1:v=="off"?0:-1;}
bool Backend::dictationAvailable() const {
    if(voiceForced()>=0)return voiceForced();
    return QFileInfo::exists(voiceScript()) && !QStandardPaths::findExecutable("ffmpeg").isEmpty() && !QStandardPaths::findExecutable("superwhisper").isEmpty();
}
bool Backend::readAloudAvailable() const {
    if(voiceForced()>=0)return voiceForced();
    if(!QFileInfo::exists(voiceScript()) || QStandardPaths::findExecutable("ffplay").isEmpty())return false;
    // Hive brings no voice of its own and looks for none: only a voice service on this computer that its owner has
    // named (HIVE_VOICE_SERVICE=http://127.0.0.1:PORT) is used, so a reply is never read out to some other program.
    const QUrl service(qEnvironmentVariable("HIVE_VOICE_SERVICE"));
    if(service.scheme()!="http" || !QStringList{"127.0.0.1","localhost"}.contains(service.host()) || service.port()<=0)return false;
    QTcpSocket probe;probe.connectToHost(QHostAddress::LocalHost,quint16(service.port()));
    return probe.waitForConnected(150);
}
// Voice is separate from the short-lived board request adapter. Stop affects only this job's process group.
void Backend::runVoice(const QString &action,const QString &text,int pauseSeconds){
    stopVoice();
    auto script=voiceScript();
    if(!QFileInfo::exists(script)){emit voiceError(tr("The voice adapter is not installed."));return;}
    auto p=new QProcess(this);speech=p;speechState="starting";emit voiceChanged();
    p->setChildProcessModifier([]{::setsid();});
    connect(p,&QProcess::readyReadStandardOutput,this,[this,p]{
        while(p->canReadLine()){
            auto data=QJsonDocument::fromJson(p->readLine()).object();
            if(speech!=p)continue;
            if(data.contains("state")){speechState=data["state"].toString();emit voiceChanged();}
            if(data.contains("seconds"))emit voiceTiming(data["seconds"].toDouble(),data["remaining"].toDouble(-1));
            if(data.contains("text"))emit voiceText(data["text"].toString());
            if(data.contains("error"))emit voiceError(data["error"].toString());
        }
    });
    connect(p,&QProcess::errorOccurred,this,[this,p](QProcess::ProcessError error){if(speech==p && error==QProcess::FailedToStart){speech=nullptr;speechState="idle";emit voiceChanged();emit voiceError(tr("Could not start voice."));p->deleteLater();}});
    connect(p,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this,p](int code,QProcess::ExitStatus){if(speech==p){speech=nullptr;speechState="idle";emit voiceChanged();if(code)emit voiceError(tr("Voice stopped unexpectedly."));}p->deleteLater();});
    QStringList args{script,action};if(action=="listen")args.append(QString::number(pauseSeconds));
    p->start("/usr/bin/python",args);
    if(action=="speak"){p->write(text.toUtf8());p->closeWriteChannel();}
}
void Backend::startVoice(int pauseSeconds){runVoice("listen",QString(),pauseSeconds);}
void Backend::finishVoice(){if(speech && speechState=="recording"){speechState="transcribing";emit voiceChanged();speech->write("stop\n");}}
void Backend::speak(const QString &text){QTextDocument doc;doc.setMarkdown(text,QTextDocument::MarkdownNoHTML);runVoice("speak",doc.toPlainText());}
void Backend::stopVoice(){if(!speech)return;auto p=speech;speech=nullptr;if(p->processId()>0)::kill(-p->processId(),SIGTERM);if(!p->waitForFinished(1000) && p->processId()>0){::kill(-p->processId(),SIGKILL);p->waitForFinished(1000);}speechState="idle";emit voiceChanged();}

// Stinger, the chat with a model on this computer, ships beside Hive as its own page file and its own window.
// Hive loads the page from the folder placed with the app and offers nothing when it is not there.
static QStringList stingerFolders(){
    const QString app=QCoreApplication::applicationDirPath();
    return {app+"/stinger",QDir::cleanPath(app+"/../lib/hive/stinger")};
}
static QString firstFile(const QStringList &paths,bool program){
    for(const QString &path:paths){const QFileInfo file(path);if(file.isAbsolute() && file.isFile() && (program?file.isExecutable():file.isReadable()))return file.absoluteFilePath();}
    return {};
}
QString Backend::optionalPanel() const {
    // A named file is the only one looked at, so a test or a developer copy never falls back to the installed one.
    QStringList paths;
    if(qEnvironmentVariableIsSet("HIVE_STINGER_PANEL"))paths={qEnvironmentVariable("HIVE_STINGER_PANEL")};
    if(paths.isEmpty())for(const QString &folder:stingerFolders())paths.append(folder+"/HivePanel.qml");
    const QString file=firstFile(paths,false);
    return file.isEmpty()?QString():QUrl::fromLocalFile(file).toString();
}
static QString stingerProgram(){
    if(qEnvironmentVariableIsSet("HIVE_STINGER_WINDOW"))return firstFile({qEnvironmentVariable("HIVE_STINGER_WINDOW")},true);
    QStringList paths{QCoreApplication::applicationDirPath()+"/stinger"};
    for(const QString &folder:stingerFolders())paths.append(folder+"/stinger");
    return firstFile(paths,true);
}
bool Backend::stingerWindow() const {return !optionalPanel().isEmpty() && !stingerProgram().isEmpty();}
bool Backend::openStingerWindow(){
    const QString program=stingerProgram();if(program.isEmpty())return false;
    // Started as a service, Hive would take the window down with it when it closes. A scope of its own keeps the window,
    // and unlike a new service it keeps Hive's own surroundings (home folder, session, screen). systemd-run turns into the
    // window itself, so its ending at once with an error means the scope could not be made: then the window is started plainly.
    const QString runner=QStringLiteral("/usr/bin/systemd-run");
    if(qEnvironmentVariableIsSet("INVOCATION_ID") && QFileInfo(runner).isExecutable()){
        auto *window=new QProcess;   // on purpose owned by nobody: destroying it would end the window, which must outlive Hive
        window->setProgram(runner);window->setArguments({"--user","--scope","--quiet","--collect","--",program});
        window->setStandardInputFile(QProcess::nullDevice());window->setStandardOutputFile(QProcess::nullDevice());window->setStandardErrorFile(QProcess::nullDevice());
        auto since=std::make_shared<QElapsedTimer>();since->start();
        connect(window,qOverload<int,QProcess::ExitStatus>(&QProcess::finished),this,[this,window,program,since](int code,QProcess::ExitStatus){
            if(code!=0 && since->elapsed()<3000 && !QProcess::startDetached(program,{}))emit stingerWindowFailed();
            window->deleteLater();});
        window->start();
        if(window->waitForStarted(2000))return true;
        delete window;
    }
    return QProcess::startDetached(program,{});
}
