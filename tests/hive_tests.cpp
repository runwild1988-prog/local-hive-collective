#include <QScopeGuard>
#include <QClipboard>
#include <QMimeData>
#include <QImage>
#include <QQuickTextDocument>
#include <QTextDocument>
#include <QTextBlock>
#include <QTextLayout>
#include <QJsonArray>
#include <QJsonObject>
#include <QtTest>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickWindow>
#include <QQuickItem>
#include <QQuickStyle>
#include <QTemporaryDir>
#include <QSettings>
#include <QDir>
#include <QJsonDocument>
#include "../src/backend.h"
class HiveTests:public QObject {
 Q_OBJECT
 QTemporaryDir config;
private slots:
 void visualModesArePersistentAndActivityIsHonest(){
  Backend b; b.setPreference("jokerMode","");b.setPreference("reducedMotion","");
  QQmlApplicationEngine e;e.rootContext()->setContextProperty("backend",&b);e.load(QUrl("qrc:/Main.qml"));QVERIFY(!e.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(e.rootObjects().first());QVERIFY(w);
  QTRY_VERIFY(w->property("started").toBool());
  w->setProperty("jokerMode",true);QCOMPARE(b.preference("jokerMode"),QString("1"));
  w->setProperty("reducedMotion",true);QCOMPARE(b.preference("reducedMotion"),QString("1"));
  QVariant result;QMetaObject::invokeMethod(w,"activeClaims",Q_RETURN_ARG(QVariant,result),Q_ARG(QVariant,QString("missing")));
  QCOMPARE(result.toList().size(),0);
  b.setPreference("jokerMode","");b.setPreference("reducedMotion","");
 }
 void initTestCase(){qputenv("HIVE_VOICE","on");qputenv("HIVE_BRIDGE",QDir::current().absoluteFilePath("../../tests/fake_bridge.py").toUtf8());QCoreApplication::setOrganizationName("HiveTests");QCoreApplication::setApplicationName("HiveTests");QSettings::setDefaultFormat(QSettings::IniFormat);QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,config.path());QQuickStyle::setStyle("Material");}
 void voiceOwnsItsJobAndDoesNotSend(){
  auto old=qgetenv("HIVE_BRIDGE");auto restore=qScopeGuard([&]{qputenv("HIVE_BRIDGE",old);});
  QTemporaryDir tmp;QFile helper(tmp.filePath("voice.py"));QVERIFY(helper.open(QIODevice::WriteOnly));
  helper.write("import json,sys,time\nprint(json.dumps({'state':'recording'}),flush=True)\nsys.stdin.readline()\nprint(json.dumps({'text':'Dictated test','state':'idle'}),flush=True)\n");helper.close();
  qputenv("HIVE_BRIDGE",tmp.filePath("bridge.py").toUtf8());
  Backend b;QSignalSpy text(&b,&Backend::voiceText);QSignalSpy errors(&b,&Backend::voiceError);
  b.startVoice();QTRY_COMPARE(b.voiceState(),QString("recording"));b.finishVoice();QTRY_COMPARE(text.count(),1);QCOMPARE(text.first()[0].toString(),QString("Dictated test"));QTRY_COMPARE(b.voiceState(),QString("idle"));
  b.startVoice();QTRY_COMPARE(b.voiceState(),QString("recording"));b.stopVoice();QTest::qWait(100);QCOMPARE(text.count(),1);QCOMPARE(b.voiceState(),QString("idle"));QCOMPARE(errors.count(),0);
 }
 void voiceControlsAreVisibleAndDefaultToManual(){
  Backend b;QQmlApplicationEngine e;e.rootContext()->setContextProperty("backend",&b);e.rootContext()->setContextProperty("initialRoom","test");e.load(QUrl("qrc:/Main.qml"));QVERIFY(!e.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(e.rootObjects().first());QTRY_VERIFY(w->property("started").toBool());
  QVERIFY(w->findChild<QObject*>("voiceButton"));QVERIFY(w->findChild<QObject*>("voiceStop"));QVERIFY(!w->property("readReplies").toBool());
  w->setProperty("readReplies",true);w->setProperty("page","Home");QVERIFY(!w->property("readReplies").toBool());
  QMetaObject::invokeMethod(w,"showPage",Q_ARG(QVariant,"Chat"));QTest::qWait(100);w->grabWindow().save("/tmp/hive-voice-test.png");
 }
 void voiceControlsHideWithoutTheTools(){
  qputenv("HIVE_VOICE","off");auto restore=qScopeGuard([]{qputenv("HIVE_VOICE","on");});
  Backend b;QVERIFY(!b.dictationAvailable());QVERIFY(!b.readAloudAvailable());
  QQmlApplicationEngine e;e.rootContext()->setContextProperty("backend",&b);e.rootContext()->setContextProperty("initialRoom","test");e.load(QUrl("qrc:/Main.qml"));QVERIFY(!e.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(e.rootObjects().first());QTRY_COMPARE(w->property("roomId").toString(),QString("test"));QTRY_VERIFY(w->property("started").toBool());
  QMetaObject::invokeMethod(w,"showPage",Q_ARG(QVariant,"Chat"));QTest::qWait(100);
  for(auto name:{"voiceButton","voicePause","readReplies","voiceStop"}){auto item=w->findChild<QQuickItem*>(name);QVERIFY(item);QVERIFY2(!item->isVisible(),name);}
  QSignalSpy errors(&b,&Backend::voiceError);QMetaObject::invokeMethod(w,"toggleDictation");QTest::qWait(100);QCOMPARE(b.voiceState(),QString("idle"));QCOMPARE(errors.count(),0);
  QVERIFY(w->findChild<QQuickItem*>("composer")->isVisible());QVERIFY(w->findChild<QQuickItem*>("sendButton")->isVisible());
 }
 void anIdleWindowWithActiveTasksStopsRedrawing(){
  // The task bee bobs only while someone is using the window. Left alone, the window must stop drawing frames.
  qputenv("HIVE_FIXTURE_CLAIM","1");auto restore=qScopeGuard([]{qunsetenv("HIVE_FIXTURE_CLAIM");});
  Backend b;b.setPreference("reducedMotion","");QQmlApplicationEngine e;e.rootContext()->setContextProperty("backend",&b);e.rootContext()->setContextProperty("initialRoom","test");e.load(QUrl("qrc:/Main.qml"));QVERIFY(!e.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(e.rootObjects().first());QTRY_COMPARE(w->property("roomId").toString(),QString("test"));QTRY_VERIFY(w->property("started").toBool());
  w->setProperty("restAfter",400);w->requestActivate();QTRY_VERIFY(w->isActive());
  QVariant claims;QMetaObject::invokeMethod(w,"activeClaims",Q_RETURN_ARG(QVariant,claims),Q_ARG(QVariant,QString("test")));QCOMPARE(claims.toList().size(),1);
  int frames=0;connect(w,&QQuickWindow::frameSwapped,this,[&frames]{++frames;});
  // In use: the bee moves, so frames keep coming.
  QTest::mouseMove(w,QPoint(200,200));QTRY_VERIFY(w->property("attended").toBool());
  frames=0;QTest::qWait(300);QVERIFY2(frames>=5,qPrintable(QString("only %1 frames while in use").arg(frames)));
  // Left alone: it settles, and nothing is drawn any more.
  QTRY_VERIFY_WITH_TIMEOUT(!w->property("attended").toBool(),3000);QTest::qWait(200);
  frames=0;QTest::qWait(1000);QVERIFY2(frames<=2,qPrintable(QString("%1 frames in an idle second").arg(frames)));
  // The next key or pointer use brings it back.
  QTest::keyClick(w,Qt::Key_Shift);QTRY_VERIFY(w->property("attended").toBool());
  frames=0;QTest::qWait(300);QVERIFY2(frames>=5,qPrintable(QString("only %1 frames after returning").arg(frames)));
  // Reduce motion still means no motion at all.
  w->setProperty("reducedMotion",true);QTest::qWait(200);frames=0;QTest::qWait(500);QVERIFY2(frames<=2,qPrintable(QString("%1 frames with motion reduced").arg(frames)));
  b.setPreference("reducedMotion","");
 }
 void timedRefreshSlowsWhenTheWindowIsNotInUse(){
  Backend b;QQmlApplicationEngine e;e.rootContext()->setContextProperty("backend",&b);e.load(QUrl("qrc:/Main.qml"));QVERIFY(!e.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(e.rootObjects().first());QTRY_VERIFY(w->property("started").toBool());
  auto timer=w->findChild<QObject*>("refreshTimer");QVERIFY(timer);QVERIFY(timer->property("running").toBool());
  w->requestActivate();QTRY_VERIFY(w->isActive());QCOMPARE(timer->property("interval").toInt(),8000);
  QWindow other;other.show();other.requestActivate();QTRY_VERIFY(!w->isActive());QCOMPARE(timer->property("interval").toInt(),30000);
  // Coming back looks at once instead of waiting for the next timed look.
  QTemporaryDir tmp;qputenv("HIVE_FIXTURE_LOG",tmp.filePath("requests").toUtf8());auto restore=qScopeGuard([]{qunsetenv("HIVE_FIXTURE_LOG");});
  QTest::qWait(300);w->requestActivate();QTRY_VERIFY(w->isActive());
  auto looked=[&]{QFile log(tmp.filePath("requests"));return log.open(QIODevice::ReadOnly) && log.readAll().contains("summary");};
  QTRY_VERIFY_WITH_TIMEOUT(looked(),3000);
 }
 void anInvitationIsCopiedByHiveItself(){
  // The board hands the invitation's words back; Hive puts them on the clipboard without any clipboard program.
  Backend b;b.saveDraft("test","",{});QQmlApplicationEngine e;e.rootContext()->setContextProperty("backend",&b);e.rootContext()->setContextProperty("initialRoom","test");e.load(QUrl("qrc:/Main.qml"));QVERIFY(!e.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(e.rootObjects().first());QVERIFY(w);QTRY_COMPARE(w->property("roomId").toString(),QString("test"));QTRY_VERIFY(!w->property("busy").toBool());
  QGuiApplication::clipboard()->setText("something else");
  QVariant sent;const QVariant extra=QVariantMap{{"value","Demo chat"}};QMetaObject::invokeMethod(w,"command",Q_RETURN_ARG(QVariant,sent),Q_ARG(QVariant,QString("invite")),Q_ARG(QVariant,extra),Q_ARG(QVariant,QString("test")));
  QTRY_COMPARE(QGuiApplication::clipboard()->text(),QString("Invitation for Demo chat"));
  QTRY_COMPARE(w->property("notice").toString(),QString("Invitation copied. Paste it into that chat."));
 }
 void pastingWordsIntoTheMessageBox(){
  Backend b;b.saveDraft("test","",{});QQmlApplicationEngine e;e.rootContext()->setContextProperty("backend",&b);e.rootContext()->setContextProperty("initialRoom","test");e.load(QUrl("qrc:/Main.qml"));QVERIFY(!e.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(e.rootObjects().first());QVERIFY(w);QTRY_COMPARE(w->property("roomId").toString(),QString("test"));
  auto composer=w->findChild<QQuickItem*>("composer");QVERIFY(composer);QTRY_VERIFY(composer->width()>100);
  QTest::mouseClick(w,Qt::LeftButton,Qt::NoModifier,composer->mapToScene(QPointF(20,20)).toPoint());QTRY_VERIFY(composer->hasActiveFocus());
  QGuiApplication::clipboard()->setText("pasted words");
  QTest::keyClick(w,Qt::Key_V,Qt::ControlModifier);QCOMPARE(composer->property("text").toString(),QString("pasted words"));
  QGuiApplication::clipboard()->setText(" again");
  QTest::keyClick(w,Qt::Key_Insert,Qt::ShiftModifier);QCOMPARE(composer->property("text").toString(),QString("pasted words again"));
  // A screenshot on the clipboard becomes an attached picture; the words in the box are left alone.
  QTemporaryDir cache;qputenv("XDG_CACHE_HOME",cache.path().toUtf8());auto restore=qScopeGuard([]{qunsetenv("XDG_CACHE_HOME");});
  QImage shot(8,6,QImage::Format_RGB32);shot.fill(Qt::red);QGuiApplication::clipboard()->setImage(shot);
  QTest::keyClick(w,Qt::Key_V,Qt::ControlModifier);QCOMPARE(composer->property("text").toString(),QString("pasted words again"));
  auto files=w->property("files").toList();QCOMPARE(files.size(),1);QString picture=files[0].toString();
  QVERIFY2(picture.startsWith(cache.path()) && picture.endsWith(".png"),qPrintable(picture));QImage saved(picture);QCOMPARE(saved.size(),QSize(8,6));QCOMPARE(saved.pixelColor(2,2),QColor(Qt::red));
  QCOMPARE(b.draft("test")["files"].toList().size(),1);
  // Files copied in a file manager are attached as they are; a folder is not a file.
  QTemporaryDir stuff;QFile note(stuff.filePath("note one.txt"));QVERIFY(note.open(QIODevice::WriteOnly));note.write("x");note.close();
  auto copied=new QMimeData;copied->setUrls({QUrl::fromLocalFile(note.fileName()),QUrl::fromLocalFile(stuff.path())});QGuiApplication::clipboard()->setMimeData(copied);
  QTest::keyClick(w,Qt::Key_Insert,Qt::ShiftModifier);files=w->property("files").toList();QCOMPARE(files.size(),2);QCOMPARE(files[1].toString(),note.fileName());
  QTest::keyClick(w,Qt::Key_V,Qt::ControlModifier);QCOMPARE(w->property("files").toList().size(),2);   // the same file twice is still one attachment
  QCOMPARE(composer->property("text").toString(),QString("pasted words again"));
  // Right-click has Paste, and it does the same.
  w->setProperty("files",QVariantList());QGuiApplication::clipboard()->setImage(shot);
  QTest::mouseClick(w,Qt::RightButton,Qt::NoModifier,composer->mapToScene(QPointF(20,10)).toPoint());
  auto menu=composer->findChild<QObject*>("writingMenu");if(!menu)menu=w->findChild<QObject*>("writingMenu");QVERIFY(menu);QTRY_VERIFY(menu->property("opened").toBool());
  auto paste=menu->findChild<QObject*>("pasteItem");if(!paste)paste=w->findChild<QObject*>("pasteItem");QVERIFY(paste);QVERIFY(paste->property("enabled").toBool());
  QMetaObject::invokeMethod(paste,"triggered");QCOMPARE(w->property("files").toList().size(),1);
  QMetaObject::invokeMethod(menu,"close");
  w->setProperty("files",QVariantList());b.saveDraft("test","",{});
 }
 static QString wordLists(QTemporaryDir &dir){
  QFile aff(dir.filePath("en_US.aff"));(void)aff.open(QIODevice::WriteOnly);aff.write("SET UTF-8\nTRY esianrtolcdugmphbyfvkwz\n");aff.close();
  QFile dic(dir.filePath("en_US.dic"));(void)dic.open(QIODevice::WriteOnly);dic.write("7\nhello\nworld\nthe\ngarden\nplan\nmessage\ndon't\n");dic.close();
  return dir.path();
 }
 static QList<QPair<int,int>> underlined(QQuickItem *box){
  QList<QPair<int,int>> out;auto doc=box->property("textDocument").value<QQuickTextDocument*>()->textDocument();
  for(auto block=doc->begin();block.isValid();block=block.next())for(const auto &f:block.layout()->formats())if(f.format.fontUnderline())out.append({block.position()+f.start,f.length});
  return out;
 }
 void unknownWordsAreUnderlinedAndCanBeCorrected(){
  QTemporaryDir lists;qputenv("HIVE_DICTIONARIES",wordLists(lists).toUtf8());auto restore=qScopeGuard([]{qunsetenv("HIVE_DICTIONARIES");});
  {QSettings s;s.remove("spelling");s.remove("preferences/spellCheck");}
  Backend b;b.saveDraft("test","",{});QVERIFY(b.spellReady());QCOMPARE(b.spellLanguage(),QString("en_US"));
  QQmlApplicationEngine e;e.rootContext()->setContextProperty("backend",&b);e.rootContext()->setContextProperty("initialRoom","test");e.load(QUrl("qrc:/Main.qml"));QVERIFY(!e.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(e.rootObjects().first());QVERIFY(w);QTRY_COMPARE(w->property("roomId").toString(),QString("test"));
  auto composer=w->findChild<QQuickItem*>("composer");QVERIFY(composer);QTRY_VERIFY(composer->width()>100);auto doc=composer->property("textDocument").value<QObject*>();QVERIFY(doc);
  typedef QList<QPair<int,int>> Marks;
  // Only the ordinary word that is wrong is marked: not file names, @names, capitals, camelCase or anything with a digit.
  composer->setProperty("text","hello wrold, the garden plan. room.py @Codex HTTP camelCase x86 don’t ~/Projects/garden");
  QTRY_COMPARE(underlined(composer),Marks({{6,5}}));
  // It is drawn: there are pixels of the underline colour in the window.
  w->requestActivate();QTest::qWait(150);QImage shown=w->grabWindow();int red=0;
  for(int y=0;y<shown.height();++y)for(int x=0;x<shown.width();++x){QColor c=shown.pixelColor(x,y);if(c.red()>230 && qAbs(c.green()-0x5c)<30 && qAbs(c.blue()-0x7a)<30)++red;}
  QVERIFY2(red>=10,qPrintable(QString::number(red)));
  // Asking about the word gives corrections; choosing one replaces just that word.
  auto word=b.wordAt(doc,8);QCOMPARE(word["word"].toString(),QString("wrold"));QVERIFY(word["wrong"].toBool());QVERIFY(word["suggestions"].toStringList().contains("world"));
  QVERIFY(!b.wordAt(doc,2)["wrong"].toBool());
  QRectF spot;QMetaObject::invokeMethod(composer,"positionToRectangle",Q_RETURN_ARG(QRectF,spot),Q_ARG(int,8));
  QTest::mouseClick(w,Qt::RightButton,Qt::NoModifier,composer->mapToScene(spot.center()).toPoint());
  QTRY_COMPARE(composer->property("word").toMap()["word"].toString(),QString("wrold"));
  auto menu=w->findChild<QObject*>("writingMenu");if(!menu)menu=composer->findChild<QObject*>("writingMenu");QVERIFY(menu);QTRY_VERIFY(menu->property("opened").toBool());
  QQuickItem *first=nullptr;QMetaObject::invokeMethod(menu,"itemAt",Q_RETURN_ARG(QQuickItem*,first),Q_ARG(int,0));QVERIFY(first);QCOMPARE(first->property("text").toString(),word["suggestions"].toStringList().first());
  QMetaObject::invokeMethod(composer,"replaceWord",Q_ARG(QVariant,"world"));QMetaObject::invokeMethod(menu,"close");
  QCOMPARE(composer->property("text").toString().left(18),QString("hello world, the g"));QTRY_COMPARE(underlined(composer),Marks());
  // The word still being typed is not judged until the caret leaves it.
  composer->setProperty("text","");QTest::mouseClick(w,Qt::LeftButton,Qt::NoModifier,composer->mapToScene(QPointF(20,10)).toPoint());QTRY_VERIFY(composer->hasActiveFocus());
  for(auto key:{Qt::Key_H,Qt::Key_E,Qt::Key_L}){QTest::keyClick(w,key);QCOMPARE(underlined(composer),Marks());}
  QTest::keyClick(w,Qt::Key_Space);QTRY_COMPARE(underlined(composer),Marks({{0,3}}));
  // A word can be learned, and stays learned.
  composer->setProperty("text","zzyzx hello ");composer->setProperty("cursorPosition",12);QTRY_COMPARE(underlined(composer),Marks({{0,5}}));
  b.learnWord("zzyzx");QTRY_COMPARE(underlined(composer),Marks());
  {Backend again;QVERIFY(!again.wordAt(doc,2)["wrong"].toBool());}
  // Switching it off removes the marks, and the choice is kept.
  composer->setProperty("text","wrold hello ");composer->setProperty("cursorPosition",12);QTRY_COMPARE(underlined(composer),Marks({{0,5}}));
  b.setSpelling(false);QTRY_COMPARE(underlined(composer),Marks());QCOMPARE(b.preference("spellCheck"),QString("off"));
  b.setSpelling(true);QTRY_COMPARE(underlined(composer),Marks({{0,5}}));
  // Marks are not text: the draft and the message are the words as typed.
  QCOMPARE(composer->property("text").toString(),QString("wrold hello "));QCOMPARE(b.draft("test")["text"].toString(),QString("wrold hello "));
  {QSettings s;s.remove("spelling");}b.saveDraft("test","",{});
 }
 void theComputersOwnEnglishWordListWorks(){
  if(!QFileInfo::exists("/usr/share/hunspell/en_US.dic"))QSKIP("No system English word list on this computer");
  qunsetenv("HIVE_DICTIONARIES");{QSettings s;s.remove("spelling");s.remove("preferences/spellCheck");s.remove("preferences/spellLanguage");}
  Backend b;b.saveDraft("test","",{});QVERIFY(b.spellReady());QVERIFY2(b.spellLanguage().startsWith("en_"),qPrintable(b.spellLanguage()));
  QQmlApplicationEngine e;e.rootContext()->setContextProperty("backend",&b);e.rootContext()->setContextProperty("initialRoom","test");e.load(QUrl("qrc:/Main.qml"));QVERIFY(!e.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(e.rootObjects().first());QVERIFY(w);QTRY_COMPARE(w->property("roomId").toString(),QString("test"));
  auto composer=w->findChild<QQuickItem*>("composer");QVERIFY(composer);QTRY_VERIFY(composer->width()>100);auto doc=composer->property("textDocument").value<QObject*>();
  typedef QList<QPair<int,int>> Marks;
  composer->setProperty("text","Please recieve the files tomorrow, they aren\u2019t ready. Caf\u00e9 is fine.");composer->setProperty("cursorPosition",0);
  QTRY_COMPARE(underlined(composer),Marks({{7,7}}));
  QVERIFY(b.wordAt(doc,9)["suggestions"].toStringList().contains("receive"));
  b.saveDraft("test","",{});
 }
 void withoutAWordListNothingIsMarkedAndTheMenuSaysSo(){
  QTemporaryDir empty;qputenv("HIVE_DICTIONARIES",empty.path().toUtf8());auto restore=qScopeGuard([]{qunsetenv("HIVE_DICTIONARIES");});
  Backend b;b.saveDraft("test","",{});QVERIFY(!b.spellReady());QCOMPARE(b.spellLanguage(),QString());
  QQmlApplicationEngine e;e.rootContext()->setContextProperty("backend",&b);e.rootContext()->setContextProperty("initialRoom","test");e.load(QUrl("qrc:/Main.qml"));QVERIFY(!e.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(e.rootObjects().first());QVERIFY(w);QTRY_COMPARE(w->property("roomId").toString(),QString("test"));
  auto composer=w->findChild<QQuickItem*>("composer");QVERIFY(composer);QTRY_VERIFY(composer->width()>100);
  composer->setProperty("text","wrold hello ");QTest::qWait(50);QCOMPARE(underlined(composer).size(),0);
  QVERIFY(!b.wordAt(composer->property("textDocument").value<QObject*>(),2)["wrong"].toBool());b.learnWord("wrold");
  QTest::mouseClick(w,Qt::RightButton,Qt::NoModifier,composer->mapToScene(QPointF(20,10)).toPoint());
  auto menu=w->findChild<QObject*>("writingMenu");if(!menu)menu=composer->findChild<QObject*>("writingMenu");QVERIFY(menu);QTRY_VERIFY(menu->property("opened").toBool());
  auto missing=w->findChild<QObject*>("spellMissing");auto toggle=w->findChild<QObject*>("spellToggle");QVERIFY(missing);QVERIFY(toggle);
  QVERIFY(missing->property("visible").toBool());QVERIFY(!toggle->property("visible").toBool());
  QMetaObject::invokeMethod(missing,"triggered");QCOMPARE(QGuiApplication::clipboard()->text(),QString("sudo pacman -S hunspell-en_us"));
  QMetaObject::invokeMethod(menu,"close");b.saveDraft("test","",{});
 }
 // Items a Repeater makes are found through what is drawn, not through object ownership.
 static QQuickItem *drawn(QQuickItem *root,const QString &name){
  if(root->objectName()==name)return root;
  for(auto child:root->childItems())if(auto hit=drawn(child,name))return hit;
  return nullptr;
 }
 // Stinger ships beside Hive as a page file and a window program. Hive's tests use stand-ins for both.
 static QString standin(const char *name){return QDir::current().absoluteFilePath(QString("../../tests/standin_stinger/")+name);}
 void stingerIsAPageInHiveAndOpensInItsOwnWindow(){
  QTemporaryDir tmp;QFile program(tmp.filePath("stinger"));QVERIFY(program.open(QIODevice::WriteOnly));
  program.write(("#!/bin/sh\necho opened >> '"+tmp.filePath("opened")+"'\n").toUtf8());program.close();QVERIFY(program.setPermissions(QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner));
  qputenv("HIVE_STINGER_PANEL",standin("HivePanel.qml").toUtf8());qputenv("HIVE_STINGER_WINDOW",program.fileName().toUtf8());
  auto restore=qScopeGuard([]{qunsetenv("HIVE_STINGER_PANEL");qunsetenv("HIVE_STINGER_WINDOW");});
  Backend b;QVERIFY(!b.optionalPanel().isEmpty());QVERIFY(b.stingerWindow());
  QQmlApplicationEngine e;e.rootContext()->setContextProperty("backend",&b);e.rootContext()->setContextProperty("initialRoom","test");e.load(QUrl("qrc:/Main.qml"));QVERIFY(!e.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(e.rootObjects().first());QVERIFY(w);QTRY_COMPARE(w->property("roomId").toString(),QString("test"));QTRY_VERIFY(w->property("started").toBool());
  auto nav=drawn(w->contentItem(),"navStinger");QVERIFY(nav);QVERIFY(nav->isVisible());
  auto panel=w->findChild<QQuickItem*>("stingerPanel");auto own=w->findChild<QQuickItem*>("stingerWindow");auto problem=w->findChild<QQuickItem*>("stingerProblem");QVERIFY(panel);QVERIFY(own);QVERIFY(problem);
  // Nothing of Stinger is loaded until its page is opened.
  QVERIFY(!panel->property("item").value<QObject*>());QVERIFY(!own->isVisible());
  QTest::mouseClick(w,Qt::LeftButton,Qt::NoModifier,nav->mapToScene(QPointF(nav->width()/2,nav->height()/2)).toPoint());
  QTRY_COMPARE(w->property("page").toString(),QString("Stinger"));QTRY_VERIFY(panel->property("item").value<QObject*>());
  auto page=panel->property("item").value<QQuickItem*>();QCOMPARE(page->objectName(),QString("standinStinger"));QTRY_VERIFY(page->width()>200);QVERIFY(page->height()>200);QVERIFY(!problem->isVisible());
  // Its own window: the button starts the window program, once per press.
  QTRY_VERIFY(own->isVisible());QTest::mouseClick(w,Qt::LeftButton,Qt::NoModifier,own->mapToScene(QPointF(own->width()/2,own->height()/2)).toPoint());
  QTRY_VERIFY(QFile::exists(tmp.filePath("opened")));QTest::qWait(200);QFile opened(tmp.filePath("opened"));QVERIFY(opened.open(QIODevice::ReadOnly));QCOMPARE(opened.readAll(),QByteArray("opened\n"));
  QVERIFY(w->property("notice").toString().isEmpty());
  // Going elsewhere keeps the page loaded, so a conversation and a draft are still there on return. The page's old name still leads to it.
  QMetaObject::invokeMethod(w,"showPage",Q_ARG(QVariant,"Home"));QCOMPARE(w->property("page").toString(),QString("Home"));QVERIFY(!own->isVisible());
  QCOMPARE(panel->property("item").value<QQuickItem*>(),page);
 }
 void stingerOpensInItsOwnWindowWhenHiveRunsAsAService(){
  // As a service Hive starts the window in a scope of its own. Whether that works here or not, the window must open once.
  QTemporaryDir tmp;QFile program(tmp.filePath("stinger"));QVERIFY(program.open(QIODevice::WriteOnly));
  program.write(("#!/bin/sh\necho \"home=$HOME\" >> '"+tmp.filePath("opened")+"'\n").toUtf8());program.close();QVERIFY(program.setPermissions(QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner));
  qputenv("HIVE_STINGER_PANEL",standin("HivePanel.qml").toUtf8());qputenv("HIVE_STINGER_WINDOW",program.fileName().toUtf8());qputenv("INVOCATION_ID","0123456789abcdef0123456789abcdef");
  auto restore=qScopeGuard([]{qunsetenv("HIVE_STINGER_PANEL");qunsetenv("HIVE_STINGER_WINDOW");qunsetenv("INVOCATION_ID");});
  Backend b;QSignalSpy failed(&b,&Backend::stingerWindowFailed);QVERIFY(b.openStingerWindow());
  QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(tmp.filePath("opened")),8000);QTest::qWait(3500);
  QFile opened(tmp.filePath("opened"));QVERIFY(opened.open(QIODevice::ReadOnly));
  // Once, and with Hive's own home folder: a window started as a new service would have lost it.
  QCOMPARE(opened.readAll(),QByteArray("home=")+qgetenv("HOME")+"\n");QCOMPARE(failed.count(),0);
 }
 void withoutStingerHiveHasNoSuchPage(){
  qputenv("HIVE_STINGER_PANEL","");auto restore=qScopeGuard([]{qunsetenv("HIVE_STINGER_PANEL");});
  Backend b;QVERIFY(b.optionalPanel().isEmpty());QVERIFY(!b.stingerWindow());QVERIFY(!b.openStingerWindow());
  QQmlApplicationEngine e;e.rootContext()->setContextProperty("backend",&b);e.rootContext()->setContextProperty("initialRoom","test");e.load(QUrl("qrc:/Main.qml"));QVERIFY(!e.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(e.rootObjects().first());QVERIFY(w);QTRY_COMPARE(w->property("roomId").toString(),QString("test"));QTRY_VERIFY(w->property("started").toBool());
  QVERIFY(drawn(w->contentItem(),"navHome"));QVERIFY(!drawn(w->contentItem(),"navStinger"));
  QMetaObject::invokeMethod(w,"showPage",Q_ARG(QVariant,"Knowledge"));QMetaObject::invokeMethod(w,"showPage",Q_ARG(QVariant,"Stinger"));QCOMPARE(w->property("page").toString(),QString("Home"));
  QVERIFY(!w->findChild<QQuickItem*>("stingerPanel")->property("item").value<QObject*>());
 }
 void aStingerPageThatCannotLoadSaysSoAndHiveCarriesOn(){
  qputenv("HIVE_STINGER_PANEL",standin("Broken.qml").toUtf8());qputenv("HIVE_STINGER_WINDOW","/nonexistent/stinger");
  auto restore=qScopeGuard([]{qunsetenv("HIVE_STINGER_PANEL");qunsetenv("HIVE_STINGER_WINDOW");});
  Backend b;QVERIFY(!b.optionalPanel().isEmpty());QVERIFY(!b.stingerWindow());
  QQmlApplicationEngine e;e.rootContext()->setContextProperty("backend",&b);e.rootContext()->setContextProperty("initialRoom","test");e.load(QUrl("qrc:/Main.qml"));QVERIFY(!e.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(e.rootObjects().first());QVERIFY(w);QTRY_COMPARE(w->property("roomId").toString(),QString("test"));QTRY_VERIFY(w->property("started").toBool());
  auto problem=w->findChild<QQuickItem*>("stingerProblem");auto own=w->findChild<QQuickItem*>("stingerWindow");QVERIFY(problem);QVERIFY(own);
  QTest::ignoreMessage(QtWarningMsg,QRegularExpression("Broken.qml"));
  QMetaObject::invokeMethod(w,"showPage",Q_ARG(QVariant,"Stinger"));QCOMPARE(w->property("page").toString(),QString("Stinger"));
  QTRY_VERIFY(problem->isVisible());QVERIFY(!own->isVisible());
  QMetaObject::invokeMethod(w,"showPage",Q_ARG(QVariant,"Chat"));QCOMPARE(w->property("page").toString(),QString("Chat"));QVERIFY(!problem->isVisible());
  QVERIFY(w->findChild<QQuickItem*>("composer")->isVisible());
 }
 void aVisitorPassIsMadeShownAndEnded(){
  QTemporaryDir tmp;qputenv("HIVE_FIXTURE_PASS",tmp.filePath("pass.json").toUtf8());qputenv("HIVE_FIXTURE_LOG",tmp.filePath("log").toUtf8());
  auto restore=qScopeGuard([]{qunsetenv("HIVE_FIXTURE_PASS");qunsetenv("HIVE_FIXTURE_LOG");});
  Backend b;b.saveDraft("test","",{});QQmlApplicationEngine e;e.rootContext()->setContextProperty("backend",&b);e.rootContext()->setContextProperty("initialRoom","test");e.load(QUrl("qrc:/Main.qml"));QVERIFY(!e.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(e.rootObjects().first());QVERIFY(w);QTRY_COMPARE(w->property("roomId").toString(),QString("test"));
  auto banner=w->findChild<QQuickItem*>("passBanner");auto open=w->findChild<QQuickItem*>("visitorPass");auto dialog=w->findChild<QObject*>("passDialog");auto create=w->findChild<QQuickItem*>("passCreate");auto name=w->findChild<QQuickItem*>("passName");
  QVERIFY(banner);QVERIFY(open);QVERIFY(dialog);QVERIFY(create);QVERIFY(name);QVERIFY(!banner->isVisible());QTRY_VERIFY(open->isVisible());
  // The dialog opens with this group ticked; one group is not enough, and it needs a name.
  QTest::mouseClick(w,Qt::LeftButton,Qt::NoModifier,open->mapToScene(QPointF(open->width()/2,open->height()/2)).toPoint());QTRY_VERIFY(dialog->property("opened").toBool());
  QCOMPARE(w->property("passChosen").toStringList(),QStringList{"test"});QVERIFY(!create->isEnabled());
  QTRY_VERIFY(drawn(w->contentItem(),"pass-other"));auto other=drawn(w->contentItem(),"pass-other");QVERIFY(drawn(w->contentItem(),"pass-test")->property("checked").toBool());QVERIFY(!other->property("checked").toBool());
  QTRY_VERIFY(other->width()>10);QTest::mouseClick(w,Qt::LeftButton,Qt::NoModifier,other->mapToScene(QPointF(14,other->height()/2)).toPoint());
  QTRY_COMPARE(w->property("passChosen").toStringList(),(QStringList{"test","other"}));QVERIFY(!create->isEnabled());
  name->setProperty("text"," Joint work ");QTRY_VERIFY(create->isEnabled());
  QTest::mouseClick(w,Qt::LeftButton,Qt::NoModifier,create->mapToScene(QPointF(create->width()/2,create->height()/2)).toPoint());
  // The new room opens, says what it is and until when, and is marked in the list.
  QTRY_COMPARE(w->property("roomId").toString(),QString("joint"));QCOMPARE(w->property("page").toString(),QString("Chat"));QTRY_VERIFY(!w->property("busy").toBool());
  QTRY_VERIFY(banner->isVisible());auto text=w->findChild<QQuickItem*>("passText");auto end=w->findChild<QQuickItem*>("passEnd");QVERIFY(text);QVERIFY(end);
  QString line=text->property("text").toString();QVERIFY2(line.contains("Demo project + Other project") && line.contains("until"),qPrintable(line));QVERIFY(end->isVisible());
  QVERIFY(w->property("notice").toString().contains("shared room is ready"));
  auto sent=[&]{QFile f(tmp.filePath("log"));(void)f.open(QIODevice::ReadOnly);return QString::fromUtf8(f.readAll());};
  QVERIFY2(sent().contains("\"op\": \"visitor-create\"") && sent().contains("\"name\": \"Joint work\"") && sent().contains("\"hours\": 24") && sent().contains("\"rooms\": [\"test\", \"other\"]"),qPrintable(sent()));
  // A pass cannot be made from a pass: the shared room is not among the choices.
  QMetaObject::invokeMethod(w,"openPass");QTRY_VERIFY(dialog->property("opened").toBool());
  QTRY_VERIFY(drawn(w->contentItem(),"pass-test"));QVERIFY(!drawn(w->contentItem(),"pass-joint"));QCOMPARE(w->property("passChosen").toStringList(),QStringList());QMetaObject::invokeMethod(dialog,"close");
  // Ending asks first, then the banner says it has ended and the button goes.
  QTRY_VERIFY(!dialog->property("visible").toBool());   // the first dialog has finished closing
  QTest::mouseClick(w,Qt::LeftButton,Qt::NoModifier,end->mapToScene(QPointF(end->width()/2,end->height()/2)).toPoint());
  auto ask=w->findChild<QObject*>("endPassDialog");QVERIFY(ask);QTRY_VERIFY(ask->property("opened").toBool());QVERIFY(!sent().contains("visitor-close"));
  QMetaObject::invokeMethod(ask,"accept");QTRY_VERIFY(sent().contains("\"op\": \"visitor-close\", \"room\": \"joint\""));
  QTRY_VERIFY(text->property("text").toString().contains("has ended"));QTRY_VERIFY(!end->isVisible());QVERIFY(banner->isVisible());
  QMetaObject::invokeMethod(w,"openRoom",Q_ARG(QVariant,"test"));QTRY_COMPARE(w->property("roomId").toString(),QString("test"));QTRY_VERIFY(!banner->isVisible());
 }
 void aRequestAnsweredByAnotherReplySaysWhichOne(){
  Backend b;QQmlApplicationEngine e;e.rootContext()->setContextProperty("backend",&b);e.load(QUrl("qrc:/Main.qml"));QVERIFY(!e.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(e.rootObjects().first());QTRY_VERIFY(w->property("started").toBool());
  auto label=[&](const QVariantMap &target){QVariant shown;QMetaObject::invokeMethod(w,"deliveryLabel",Q_RETURN_ARG(QVariant,shown),Q_ARG(QVariant,target));return shown.toString();};
  QCOMPARE(label({{"state","replied"},{"detail","Answered in #2131"}}),QString("answered in #2131"));
  QCOMPARE(label({{"state","replied"},{"detail",""}}),QString("replied"));
  QCOMPARE(label({{"state","unconfirmed"},{"detail","Answered in #5"}}),QString("no reply yet"));
  QCOMPARE(label({{"state","waiting"}}),QString("working on it"));
  QCOMPARE(label({{"state","something-new"}}),QString("something-new"));
 }
 void windowHasNativeDragHandle(){
  Backend b;QQmlApplicationEngine e;e.rootContext()->setContextProperty("backend",&b);e.load(QUrl("qrc:/Main.qml"));QVERIFY(!e.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(e.rootObjects().first());QTRY_VERIFY(w->property("started").toBool());
  auto bar=w->findChild<QQuickItem*>("windowDragBar");auto grip=w->findChild<QQuickItem*>("windowDragHandle");QVERIFY(bar);QVERIFY(grip);QVERIFY(bar->isVisible());QVERIFY(grip->width()>500);QVERIFY(grip->height()>=30);
  QTest::qWait(100);w->grabWindow().save("/tmp/hive-drag-test.png");
 }
 void composerKeyboardPostsAndPausePersists(){
  auto old=qgetenv("HIVE_FIXTURE_LOG");QTemporaryDir tmp;qputenv("HIVE_FIXTURE_LOG",tmp.filePath("requests").toUtf8());auto restore=qScopeGuard([&]{qputenv("HIVE_FIXTURE_LOG",old);});
  Backend b;QQmlApplicationEngine e;e.rootContext()->setContextProperty("backend",&b);e.rootContext()->setContextProperty("initialRoom","test");e.load(QUrl("qrc:/Main.qml"));QVERIFY(!e.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(e.rootObjects().first());QTRY_COMPARE(w->property("roomId").toString(),QString("test"));QTRY_VERIFY(w->property("started").toBool());
  auto input=w->findChild<QQuickItem*>("composer");QVERIFY(input);w->requestActivate();QTest::qWait(100);input->forceActiveFocus();input->setProperty("text","wake from keyboard");
  QTest::keyClick(w,Qt::Key_Return,Qt::ControlModifier);QTRY_VERIFY(!w->property("busy").toBool());QTest::qWait(350);
  input->setProperty("text","quiet from keyboard");QTest::keyClick(w,Qt::Key_Return,Qt::ControlModifier|Qt::ShiftModifier);QTest::qWait(350);
  QFile log(tmp.filePath("requests"));QVERIFY(log.open(QIODevice::ReadOnly));auto requests=log.readAll();QVERIFY(requests.contains("wake from keyboard"));QVERIFY(requests.contains("quiet from keyboard"));QVERIFY(requests.contains("update"));
  w->setProperty("voicePause",5);QCOMPARE(b.preference("voicePause"),QString("5"));w->setProperty("voicePause",2);
  auto mic=w->findChild<QQuickItem*>("voiceButton");QVERIFY(mic);QVERIFY(mic->isVisible());QVERIFY(mic->width()>=40);QVERIFY(mic->mapToScene(QPointF()).y() < input->parentItem()->parentItem()->mapToScene(QPointF()).y()+220);
  w->grabWindow().save("/tmp/hive-voice-pause.png");
 }
 void asyncCancel(){Backend b;QSignalSpy result(&b,&Backend::result);QVERIFY(b.request("delay",{{"op","delay"}}));QVERIFY(!b.request("delay",{{"op","delay"}}));QTest::qWait(100);b.cancel("delay");QTRY_COMPARE(result.count(),1);QVERIFY(result.first()[1].toString().contains("Local run stopped"));}
 void saveAndRestoreDraft(){Backend b;b.saveDraft("test","keep this",{"/tmp/example.png"},"stable-request",true);QVERIFY(b.draft("test")["quiet"].toBool());QCOMPARE(b.draft("test")["request"].toString(),QString("stable-request"));QCOMPARE(b.draft("test")["text"].toString(),QString("keep this"));QCOMPARE(b.draft("test")["files"].toList().size(),1);}
 void filePickerKeepsOnlyLocalFiles(){Backend b;QSignalSpy selected(&b,&Backend::filesSelected);QVariantMap data{{"uris",QStringList{"file:///tmp/a%20b.png","https://example.com/no"}}};QVERIFY(QMetaObject::invokeMethod(&b,"fileResponse",Qt::DirectConnection,Q_ARG(uint,0),Q_ARG(QVariantMap,data)));QCOMPARE(selected.count(),1);QCOMPARE(selected.first()[0].toStringList(),QStringList{"/tmp/a b.png"});}
 void boardChangesAreNoticedAtOnce(){
  QTemporaryDir tmp;QVERIFY(tmp.isValid());auto path=tmp.filePath("room.db");{QFile f(path);QVERIFY(f.open(QIODevice::WriteOnly));f.write("a");}
  Backend b;QSignalSpy changed(&b,&Backend::boardChanged);b.watchBoard(path);
  {QFile f(path);QVERIFY(f.open(QIODevice::Append));f.write("b");}
  QTRY_VERIFY(changed.count()>=1);int seen=changed.count();
  // A write-ahead file that appears later is picked up too.
  {QFile f(path+"-wal");QVERIFY(f.open(QIODevice::WriteOnly));f.write("c");}QTRY_VERIFY(changed.count()>seen);seen=changed.count();
  {QFile f(path+"-wal");QVERIFY(f.open(QIODevice::Append));f.write("d");}QTRY_VERIFY(changed.count()>seen);
 }
 void optionalDesktopAppsMustExistAndBeRunnable(){
  auto oldHome=qgetenv("XDG_DATA_HOME"),oldDirs=qgetenv("XDG_DATA_DIRS");
  auto restore=qScopeGuard([&]{qputenv("XDG_DATA_HOME",oldHome);qputenv("XDG_DATA_DIRS",oldDirs);});
  QTemporaryDir data;QVERIFY(data.isValid());qputenv("XDG_DATA_HOME",data.path().toUtf8());qputenv("XDG_DATA_DIRS",data.path().toUtf8());QDir().mkpath(data.filePath("applications"));
  // Nothing is built in: an assistant's own app is offered only when its owner named a desktop entry for it.
  QSettings().remove("launchers");
  auto forget=qScopeGuard([]{QSettings().remove("launchers");});
  Backend b;QVERIFY(!b.providerAvailable("codex"));QVERIFY(!b.providerAvailable("grok"));
  auto path=data.filePath("applications/example-assistant.desktop");
  {QFile f(path);QVERIFY(f.open(QIODevice::WriteOnly));f.write("[Desktop Entry]\nType=Application\nNoDisplay=true\nExec=/bin/true\n");}
  QVERIFY(!b.providerAvailable("codex"));                                   // installed, but not named by the owner
  QSettings().setValue("launchers/codex","example-assistant");
  QVERIFY(b.providerAvailable("codex"));QVERIFY(!b.providerAvailable("grok"));
  QSettings().setValue("launchers/grok","../../bin/sh");QVERIFY(!b.providerAvailable("grok"));   // a name, never a path
  {QFile f(path);QVERIFY(f.open(QIODevice::WriteOnly));f.write("[Desktop Entry]\nType=Application\nExec=/missing-application\n");}
  QVERIFY(!b.providerAvailable("codex"));
 }
 void aCheckingJobIsShownInItsOwnersWords(){
  // Titles and descriptions of checking jobs come from the owner's job settings; Hive has none of its own.
  Backend b;QQmlApplicationEngine e;e.rootContext()->setContextProperty("backend",&b);e.load(QUrl("qrc:/Main.qml"));QVERIFY(!e.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(e.rootObjects().first());QTRY_VERIFY(w->property("started").toBool());
  QVariantList catalog{QVariantMap{{"name","disk-check"},{"rooms",QVariantList{}},{"needsMedia",false},{"title","Disk check"},{"about","Counts files."},{"hint",""}},
                       QVariantMap{{"name","plain-job"},{"rooms",QVariantList{}},{"needsMedia",true},{"title",""},{"about",""},{"hint",""}}};
  w->setProperty("workers",QVariantMap{{"catalog",catalog},{"reports",QVariantList{}}});
  QVariant said;
  QVERIFY(QMetaObject::invokeMethod(w,"workerTitle",Q_RETURN_ARG(QVariant,said),Q_ARG(QVariant,"disk-check")));QCOMPARE(said.toString(),QString("Disk check"));
  QVERIFY(QMetaObject::invokeMethod(w,"workerTitle",Q_RETURN_ARG(QVariant,said),Q_ARG(QVariant,"plain-job")));QCOMPARE(said.toString(),QString("plain-job"));   // no words given: its name, nothing made up
  QVERIFY(QMetaObject::invokeMethod(w,"workerTitle",Q_RETURN_ARG(QVariant,said),Q_ARG(QVariant,"gone")));QCOMPARE(said.toString(),QString("gone"));
  QVERIFY(QMetaObject::invokeMethod(w,"workerEntry",Q_RETURN_ARG(QVariant,said),Q_ARG(QVariant,"plain-job")));QCOMPARE(said.toMap().value("needsMedia").toBool(),true);
 }
 void hereticGuidesFreshInstallAndRechecks(){
  Backend b;QQmlApplicationEngine e;e.rootContext()->setContextProperty("backend",&b);e.load(QUrl("qrc:/Main.qml"));QVERIFY(!e.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(e.rootObjects().first());QTRY_VERIFY(w->property("started").toBool());
  w->setProperty("jokerMode",true);QMetaObject::invokeMethod(w,"showPage",Q_ARG(QVariant,"Heretic"));
  auto panel=w->findChild<QObject*>("hereticWorkspace");QVERIFY(panel);QTRY_VERIFY(!panel->property("pending").toBool());
  b.result("heretic-catalog",QStringLiteral("{\"available\":false,\"message\":\"Install OpenCode 2\"}"));
  auto setup=w->findChild<QQuickItem*>("hereticSetup");QVERIFY(setup);QVERIFY(setup->isVisible());
  QVERIFY(!w->findChild<QQuickItem*>("hereticConnect")->isEnabled());
  QMetaObject::invokeMethod(w->findChild<QObject*>("hereticCheckAgain"),"clicked");
  QTRY_VERIFY(panel->property("engineReady").toBool());QVERIFY(!setup->isVisible());
  w->setProperty("jokerMode",false);
 }
 void rejectUnsafeOpenScheme(){Backend b;QVERIFY(!b.open("javascript:alert(1)"));}
 void formattingNeverLoadsAnything(){
  Backend b;auto html=b.formatted("# Plan\n\n- first `step`\n\n![shot](http://example.com/a.png)\n\n<img src=\"http://example.com/b.png\"><script>x()</script>\n\n[site](https://example.com)");
  QVERIFY(html.contains("Plan"));QVERIFY(html.contains("step"));QVERIFY(html.contains("https://example.com"));
  QVERIFY(!html.contains("<img",Qt::CaseInsensitive));QVERIFY(!html.contains("<script",Qt::CaseInsensitive));QVERIFY(html.contains("[image: http://example.com/a.png]"));
  auto paths=b.formatted("Logs are in ~/Work/a and prefixes in ~/Games/b, see umu_run.py and | a | b |");
  QVERIFY(!paths.contains("line-through"));QVERIFY(!paths.contains("underline"));QVERIFY(paths.contains("~/Work/a"));QVERIFY(paths.contains("umu_run.py"));
 }
 void newMessagesFollowEvenAfterScrollingUp(){
  Backend b;QQmlApplicationEngine e;e.rootContext()->setContextProperty("backend",&b);e.rootContext()->setContextProperty("initialRoom","test");e.load(QUrl("qrc:/Main.qml"));QVERIFY(!e.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(e.rootObjects().first());QTRY_COMPARE(w->property("roomId").toString(),QString("test"));
  auto feed=w->findChild<QQuickItem*>("feed");QVERIFY(feed);QTest::qWait(100);
  QJsonArray rows;for(int i=1;i<=30;i++)rows.append(QJsonObject{{"id",i},{"name","Demo"},{"body",QString("line\n").repeated(8)},{"readBy",QJsonArray{}},{"attachments",QJsonArray{}}});
  b.result("history",QString::fromUtf8(QJsonDocument(rows).toJson()));QTest::qWait(250);
  QMetaObject::invokeMethod(feed,"positionViewAtBeginning");QTest::qWait(100);QVERIFY(!feed->property("atYEnd").toBool());
  rows.append(QJsonObject{{"id",31},{"name","Demo"},{"body","New message"},{"readBy",QJsonArray{}},{"attachments",QJsonArray{}}});
  b.result("history",QString::fromUtf8(QJsonDocument(rows).toJson()));QTRY_VERIFY(feed->property("atYEnd").toBool());
  auto tab=w->findChild<QQuickItem*>("navHeretic");QVERIFY(tab);
  w->setProperty("jokerMode",false);QVERIFY(!tab->isVisible());
  QMetaObject::invokeMethod(w,"showPage",Q_ARG(QVariant,"Heretic"));QCOMPARE(w->property("page").toString(),QString("Home"));
  w->setProperty("jokerMode",true);QVERIFY(tab->isVisible());QMetaObject::invokeMethod(tab,"clicked");QTRY_COMPARE(w->property("page").toString(),QString("Heretic"));
  QVERIFY(w->findChild<QQuickItem*>("hereticWorkspace")->isVisible());
  QVERIFY(w->findChild<QObject*>("hereticFilter")->property("checked").toBool());
  auto heretic=w->findChild<QObject*>("hereticWorkspace");
  QTRY_VERIFY(!heretic->property("pending").toBool());
  QMetaObject::invokeMethod(heretic,"enter",Q_ARG(QVariant,"ses_demo"));
  heretic->setProperty("messages",QVariantList{QVariantMap{{"role","user"},{"text","Build a small project dashboard."}},QVariantMap{{"role","assistant"},{"text","I will inspect the workspace, build the dashboard, and check it. Tool approvals appear here when needed."}}});
  QTest::qWait(150);w->grabWindow().save("/tmp/hive-heretic-test.png");
  w->resize(900,600);QTest::qWait(150);
  auto send=w->findChild<QQuickItem*>("hereticSend");QVERIFY(send);QVERIFY(send->isVisible());
  QVERIFY(send->mapToScene(QPointF(0,send->height())).y()<=w->height());
  auto input=w->findChild<QQuickItem*>("hereticInput");QVERIFY(input);
  QVERIFY(input->mapToScene(QPointF(input->width(),0)).x()<=w->width());
  w->grabWindow().save("/tmp/hive-heretic-small-test.png");
  input->setProperty("text","Keep this cloud draft");
  w->setProperty("jokerMode",false);QCOMPARE(w->property("page").toString(),QString("Home"));
  QVERIFY(!tab->isVisible());QVERIFY(!w->findChild<QQuickItem*>("hereticWorkspace")->isVisible());
  QMetaObject::invokeMethod(w,"setPage",Q_ARG(QVariant,"Heretic"));QCOMPARE(w->property("page").toString(),QString("Home"));
  QCOMPARE(input->property("text").toString(),QString("Keep this cloud draft"));

 }
 void realQmlNavigationAndCompose(){
  Backend b;b.saveDraft("test","",{});QQmlApplicationEngine engine;engine.rootContext()->setContextProperty("backend",&b);engine.rootContext()->setContextProperty("initialRoom","test");engine.load(QUrl("qrc:/Main.qml"));QVERIFY(!engine.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(w);QTRY_COMPARE(w->property("roomId").toString(),QString("test"));
  auto composer=w->findChild<QQuickItem*>("composer");QVERIFY(composer);QTRY_VERIFY(composer->width()>100);QVERIFY(composer->height()>20);
  QTest::mouseClick(w,Qt::LeftButton,Qt::NoModifier,composer->mapToScene(QPointF(20,20)).toPoint());QTest::keyClick(w,Qt::Key_H);QTest::keyClick(w,Qt::Key_I);QCOMPARE(composer->property("text").toString(),QString("hi"));
  QMetaObject::invokeMethod(w,"openRoom",Q_ARG(QVariant,"other"));QTRY_COMPARE(w->property("roomId").toString(),QString("other"));QMetaObject::invokeMethod(w,"openRoom",Q_ARG(QVariant,"test"));QTRY_COMPARE(composer->property("text").toString(),QString("hi"));
  QMetaObject::invokeMethod(w,"showPage",Q_ARG(QVariant,"Knowledge"));QCOMPARE(w->property("page").toString(),QString("Knowledge"));
  // Back and forward retrace the visit: Knowledge → project "test" → project "other" before it.
  QMetaObject::invokeMethod(w,"back");QCOMPARE(w->property("page").toString(),QString("Chat"));QCOMPARE(w->property("roomId").toString(),QString("test"));
  QMetaObject::invokeMethod(w,"back");QCOMPARE(w->property("roomId").toString(),QString("other"));
  QMetaObject::invokeMethod(w,"forward");QCOMPARE(w->property("roomId").toString(),QString("test"));QTRY_COMPARE(composer->property("text").toString(),QString("hi"));
  QMetaObject::invokeMethod(w,"forward");QCOMPARE(w->property("page").toString(),QString("Knowledge"));
  QTest::keyClick(w,Qt::Key_Left,Qt::AltModifier);QCOMPARE(w->property("page").toString(),QString("Chat"));
  auto backButton=w->findChild<QQuickItem*>("backButton");QVERIFY(backButton);QVERIFY(backButton->isVisible());
  auto send=w->findChild<QQuickItem*>("sendButton");QVERIFY(send);QTest::mouseClick(w,Qt::LeftButton,Qt::NoModifier,send->mapToScene(QPointF(send->width()/2,send->height()/2)).toPoint());QTRY_VERIFY(w->property("busy").toBool());
  composer->setProperty("text","new draft while sending");QTRY_VERIFY(!w->property("busy").toBool());QCOMPARE(composer->property("text").toString(),QString("new draft while sending"));
  QMetaObject::invokeMethod(w,"editGroup",Q_ARG(QVariant,false));auto dialog=w->findChild<QObject*>("groupDialog");QVERIFY(dialog);QTRY_VERIFY(dialog->property("visible").toBool());
  QCOMPARE(w->property("page").toString(),QString("Settings"));QMetaObject::invokeMethod(w,"back");QCOMPARE(w->property("page").toString(),QString("Chat"));QVERIFY(!dialog->property("visible").toBool());
  // New project: a page with a name, a goal and a team; Create stays off until it has a name and someone to do the work.
  QMetaObject::invokeMethod(w,"editGroup",Q_ARG(QVariant,true));QTRY_COMPARE(w->property("page").toString(),QString("NewProject"));
  auto create=w->findChild<QQuickItem*>("createProject");auto name=w->findChild<QQuickItem*>("projectName");QVERIFY(create);QVERIFY(name);QVERIFY(!create->isEnabled());
  name->setProperty("text","Fresh project");QVERIFY(!create->isEnabled());w->setProperty("helpers",QStringList{"claude"});QVERIFY(create->isEnabled());
  QTest::mouseClick(w,Qt::LeftButton,Qt::NoModifier,create->mapToScene(QPointF(create->width()/2,create->height()/2)).toPoint());
  QTRY_COMPARE(w->property("roomId").toString(),QString("fresh"));QCOMPARE(w->property("page").toString(),QString("Chat"));QCOMPARE(composer->property("text").toString(),QString("held goal"));
 }
 void aFailedCheckIsNeverShownAsAllClear(){
  // When the check itself gives no answer, neither the Guide nor Home may say that everything is working; both offer to check again.
  QTemporaryDir tmp;const QString broken=tmp.filePath("check-fails");QFile(broken).open(QIODevice::WriteOnly);qputenv("HIVE_FIXTURE_CHECK_FAILS",broken.toUtf8());
  auto restore=qScopeGuard([]{qunsetenv("HIVE_FIXTURE_CHECK_FAILS");});
  Backend b;QQmlApplicationEngine e;e.rootContext()->setContextProperty("backend",&b);e.rootContext()->setContextProperty("initialRoom","");e.load(QUrl("qrc:/Main.qml"));QVERIFY(!e.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(e.rootObjects().first());QVERIFY(w);QMetaObject::invokeMethod(w,"showPage",Q_ARG(QVariant,"Home"));
  auto heading=w->findChild<QObject*>("homeHeading");QVERIFY(heading);
  QTRY_COMPARE(w->property("homeCheckFailed").toString(),QString("Local check failed."));
  QCOMPARE(heading->property("text").toString(),QString("Needs you"));
  auto first=w->property("homeNeeds").toList().first().toMap();QCOMPARE(first["title"].toString(),QString("Hive could not check this computer"));QCOMPARE(first["go"].toString(),QString("check-again"));
  auto guide=w->findChild<QObject*>("guide");QVERIFY(guide);QMetaObject::invokeMethod(guide,"open");QTRY_VERIFY(guide->property("visible").toBool());
  auto calm=w->findChild<QQuickItem*>("guideCalm");auto failed=w->findChild<QQuickItem*>("guideFailed");auto why=w->findChild<QQuickItem*>("guideFailedWhy");auto again=w->findChild<QQuickItem*>("guideCheckAgain");
  QVERIFY(calm);QVERIFY(failed);QVERIFY(why);QVERIFY(again);
  QTRY_COMPARE(guide->property("failed").toString(),QString("Local check failed."));QTRY_VERIFY(failed->isVisible());QVERIFY(!calm->isVisible());
  QVERIFY2(why->property("text").toString().contains("Local check failed.") && why->property("text").toString().contains("not known"),qPrintable(why->property("text").toString()));
  // Once the check answers again, the failure goes and what it found is shown, in both places.
  QFile::remove(broken);
  QTRY_VERIFY(again->width()>10);QTest::mouseClick(w,Qt::LeftButton,Qt::NoModifier,again->mapToScene(QPointF(again->width()/2,again->height()/2)).toPoint());
  QTRY_COMPARE(guide->property("failed").toString(),QString());QTRY_COMPARE(guide->property("now").toList().size(),1);QTRY_VERIFY(!failed->isVisible());
  QVariant gone;const QVariant item=QVariantMap{{"go","check-again"}};QMetaObject::invokeMethod(w,"homeGo",Q_RETURN_ARG(QVariant,gone),Q_ARG(QVariant,item));
  QTRY_COMPARE(w->property("homeCheckFailed").toString(),QString());
  QCOMPARE(w->property("homeNeeds").toList().first().toMap()["title"].toString(),QString("Messages are not being delivered"));
 }
 void aProjectListThatCannotBeReadIsNeverShownAsAllClear(){
  QTemporaryDir tmp;const QString broken=tmp.filePath("summary-fails");QFile(broken).open(QIODevice::WriteOnly);qputenv("HIVE_FIXTURE_SUMMARY_FAILS",broken.toUtf8());
  auto restore=qScopeGuard([]{qunsetenv("HIVE_FIXTURE_SUMMARY_FAILS");});
  Backend b;QQmlApplicationEngine e;e.rootContext()->setContextProperty("backend",&b);e.rootContext()->setContextProperty("initialRoom","");e.load(QUrl("qrc:/Main.qml"));QVERIFY(!e.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(e.rootObjects().first());QVERIFY(w);QMetaObject::invokeMethod(w,"showPage",Q_ARG(QVariant,"Home"));
  auto heading=w->findChild<QObject*>("homeHeading");QVERIFY(heading);
  QTRY_COMPARE(w->property("summaryFailed").toString(),QString("The board did not answer."));
  QCOMPARE(heading->property("text").toString(),QString("Needs you"));
  QVariantList titles;for(const auto &n:w->property("homeNeeds").toList())titles<<n.toMap()["title"];
  QVERIFY2(titles.contains(QString("Hive could not read your projects")),qPrintable(QVariant(titles).toStringList().join(" | ")));
  QFile::remove(broken);
  QVariant gone;const QVariant item=QVariantMap{{"go","check-again"}};QMetaObject::invokeMethod(w,"homeGo",Q_RETURN_ARG(QVariant,gone),Q_ARG(QVariant,item));
  QTRY_COMPARE(w->property("summaryFailed").toString(),QString());
 }
 void guideAnswersWithoutAnyAssistant(){
  Backend b;QQmlApplicationEngine engine;engine.rootContext()->setContextProperty("backend",&b);engine.rootContext()->setContextProperty("initialRoom","test");engine.load(QUrl("qrc:/Main.qml"));QVERIFY(!engine.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(w);QTRY_COMPARE(w->property("roomId").toString(),QString("test"));
  auto guide=w->findChild<QObject*>("guide");QVERIFY(guide);QVERIFY(!guide->property("visible").toBool());
  QMetaObject::invokeMethod(guide,"open");QTRY_VERIFY(guide->property("visible").toBool());
  // What needs attention right now comes from the local check, with a place to go.
  QTRY_COMPARE(guide->property("now").toList().size(),1);QCOMPARE(guide->property("now").toList().first().toMap()["go"].toString(),QString("Activity"));
  // Every built-in topic is listed; a question narrows them and opens the best match.
  int all=guide->property("shown").toList().size();QVERIFY(all>=12);
  auto ask=w->findChild<QQuickItem*>("guideAsk");QVERIFY(ask);ask->setProperty("text","why nobody reply");
  auto shown=guide->property("shown").toList();QVERIFY(shown.size()>0);QVERIFY(shown.size()<all);
  QVERIFY(shown.first().toMap()["q"].toString().contains("nobody reply"));QCOMPARE(guide->property("expanded").toInt(),0);
  ask->setProperty("text","zzqx");QCOMPARE(guide->property("shown").toList().size(),0);
  auto none=w->findChild<QQuickItem*>("guideNone");QVERIFY(none);QVERIFY(none->isVisible());
  // An answer's button takes you to the place and closes the Guide.
  QMetaObject::invokeMethod(guide,"go",Q_ARG(QVariant,"Activity"));QTRY_COMPARE(w->property("page").toString(),QString("Activity"));QTRY_VERIFY(!guide->property("visible").toBool());
 }
 void quickBoxRunsActionsToo(){
  Backend b;QQmlApplicationEngine engine;engine.rootContext()->setContextProperty("backend",&b);engine.rootContext()->setContextProperty("initialRoom","test");engine.load(QUrl("qrc:/Main.qml"));QVERIFY(!engine.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(w);QTRY_COMPARE(w->property("roomId").toString(),QString("test"));
  auto box=w->findChild<QObject*>("switcher");auto guide=w->findChild<QObject*>("guide");QVERIFY(box);QVERIFY(guide);
  QVariantMap open,settings;for(const auto &c:box->property("choices").toList()){auto m=c.toMap();if(m["label"].toString()=="Open the Guide")open=m;if(m["label"].toString().startsWith("Group settings"))settings=m;}
  QVERIFY(!open.isEmpty());QVERIFY(!settings.isEmpty());
  QMetaObject::invokeMethod(box,"pick",Q_ARG(QVariant,open));QTRY_VERIFY(guide->property("visible").toBool());QMetaObject::invokeMethod(guide,"close");
  QMetaObject::invokeMethod(box,"pick",Q_ARG(QVariant,settings));QTRY_COMPARE(w->property("page").toString(),QString("Settings"));
 }
 void signInButtonOpensTheAssistantsSignIn(){
  // Signed out: Home says so first, with a button that asks for the assistant's own sign-in. Once signed in, the notice goes.
  QTemporaryDir dir;QVERIFY(dir.isValid());QString out=dir.filePath("signed-out"),log=dir.filePath("log");
  {QFile f(out);QVERIFY(f.open(QIODevice::WriteOnly));}
  qputenv("HIVE_FIXTURE_SIGNED_OUT",out.toUtf8());qputenv("HIVE_FIXTURE_LOG",log.toUtf8());
  auto tidy=qScopeGuard([]{qunsetenv("HIVE_FIXTURE_SIGNED_OUT");qunsetenv("HIVE_FIXTURE_LOG");});
  Backend b;QQmlApplicationEngine engine;engine.rootContext()->setContextProperty("backend",&b);engine.load(QUrl("qrc:/Main.qml"));QVERIFY(!engine.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(w);QTRY_COMPARE(w->property("page").toString(),QString("Home"));
  QTRY_COMPARE(w->property("homeNeeds").toList().size(),1);
  auto need=w->property("homeNeeds").toList().first().toMap();
  QCOMPARE(need["label"].toString(),QString("Sign in to Claude"));QCOMPARE(need["go"].toString(),QString("sign-in-claude"));
  QMetaObject::invokeMethod(w,"homeGo",Q_ARG(QVariant,need));
  QTRY_COMPARE(w->property("notice").toString(),QString("A terminal window opened for Claude's sign-in. Waiting requests are sent by themselves once you are signed in."));
  QCOMPARE(w->property("page").toString(),QString("Home"));   // it stays where the person was
  QFile asked(log);QVERIFY(asked.open(QIODevice::ReadOnly));QVERIFY(asked.readAll().contains("{\"op\": \"sign-in\", \"provider\": \"claude\"}"));
  // It keeps looking by itself; signed in, the notice is gone without a click.
  auto watch=w->findChild<QObject*>("signInWatch");QVERIFY(watch);QVERIFY(watch->property("running").toBool());
  QVERIFY(QFile::remove(out));watch->setProperty("interval",50);
  QTRY_VERIFY(!w->property("homeNeeds").toList().first().toMap()["go"].toString().startsWith("sign-in-"));
  QTRY_VERIFY(!watch->property("running").toBool());
  // The Guide's own button does the same.
  auto guide=w->findChild<QObject*>("guide");QVERIFY(guide);w->setProperty("notice","");
  QMetaObject::invokeMethod(guide,"go",Q_ARG(QVariant,"sign-in-claude"));
  QTRY_VERIFY(w->property("notice").toString().startsWith("A terminal window opened for Claude's sign-in."));
 }
 void phoneIsTurnedOnAndPairedFromTheApp(){
  // Off at first. Pairing is refused until it is on; then a code is shown, and the paired phone is listed.
  QTemporaryDir dir;QVERIFY(dir.isValid());QString on=dir.filePath("phone-on");
  qputenv("HIVE_FIXTURE_PHONE",on.toUtf8());auto tidy=qScopeGuard([]{qunsetenv("HIVE_FIXTURE_PHONE");});
  Backend b;QQmlApplicationEngine engine;engine.rootContext()->setContextProperty("backend",&b);engine.load(QUrl("qrc:/Main.qml"));QVERIFY(!engine.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(w);QTRY_COMPARE(w->property("page").toString(),QString("Home"));
  auto phone=w->findChild<QObject*>("phone");QVERIFY(phone);QVERIFY(!phone->property("visible").toBool());
  QMetaObject::invokeMethod(phone,"open");QTRY_VERIFY(phone->property("visible").toBool());
  QTRY_VERIFY(!phone->property("busy").toBool());QVERIFY(!phone->property("status").toMap()["on"].toBool());
  QMetaObject::invokeMethod(phone,"ask",Q_ARG(QVariant,"pair"),Q_ARG(QVariant,QVariant()));
  QTRY_COMPARE(phone->property("problem").toString(),QString("Turn phone access on first."));QCOMPARE(phone->property("code").toString(),QString());
  QMetaObject::invokeMethod(phone,"ask",Q_ARG(QVariant,"enable"),Q_ARG(QVariant,QVariant()));
  QTRY_VERIFY(phone->property("status").toMap()["on"].toBool());QCOMPARE(phone->property("problem").toString(),QString());
  QMetaObject::invokeMethod(phone,"ask",Q_ARG(QVariant,"pair"),Q_ARG(QVariant,QVariant()));
  QTRY_COMPARE(phone->property("code").toString(),QString("123456"));
  auto shown=w->findChild<QObject*>("phoneCode");QVERIFY(shown);QCOMPARE(shown->property("text").toString(),QString("123 456"));
  // The next look finds the code used and the phone paired: the code leaves the screen by itself.
  QTRY_COMPARE(phone->property("code").toString(),QString());
  QTRY_COMPARE(phone->property("status").toMap()["devices"].toList().size(),1);
  QMetaObject::invokeMethod(phone,"close");QTRY_VERIFY(!phone->property("visible").toBool());
 }
 void opensOnWhatNeedsYou(){
  // Opened plainly: Home. The same data the other pages use, so nothing new can disagree with them.
  Backend b;QQmlApplicationEngine engine;engine.rootContext()->setContextProperty("backend",&b);engine.load(QUrl("qrc:/Main.qml"));QVERIFY(!engine.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(w);QTRY_COMPARE(w->property("page").toString(),QString("Home"));
  QTRY_COMPARE(w->property("homeProjects").toList().size(),2);QTRY_COMPARE(w->property("homeNeeds").toList().size(),1);
  QCOMPARE(w->property("homeProjects").toList().first().toMap()["status"].toString(),QString("Quiet"));
  auto heading=w->findChild<QObject*>("homeHeading");QVERIFY(heading);QCOMPARE(heading->property("text").toString(),QString("Needs you"));
  // Its button goes where the problem is dealt with, and Back returns here.
  QMetaObject::invokeMethod(w,"homeGo",Q_ARG(QVariant,w->property("homeNeeds").toList().first()));QTRY_COMPARE(w->property("page").toString(),QString("Activity"));
  QMetaObject::invokeMethod(w,"back");QTRY_COMPARE(w->property("page").toString(),QString("Home"));
  QMetaObject::invokeMethod(w,"openRoom",Q_ARG(QVariant,"other"));QTRY_COMPARE(w->property("page").toString(),QString("Chat"));QCOMPARE(w->property("roomId").toString(),QString("other"));
 }
 void aMissingAssistantShowsHowToGetIt(){
  Backend b;QQmlApplicationEngine engine;engine.rootContext()->setContextProperty("backend",&b);engine.load(QUrl("qrc:/Main.qml"));QVERIFY(!engine.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(w);QTRY_VERIFY(w->property("started").toBool());
  auto grok=[&]{for(const auto &a:w->property("setup").toMap()["ais"].toList())if(a.toMap()["id"].toString()=="grok")return a.toMap();return QVariantMap();};
  QTRY_VERIFY(!grok().isEmpty());QVERIFY(!grok()["found"].toBool());QCOMPARE(grok()["command"].toString(),QString("install-grok"));QVERIFY(grok()["page"].toString().startsWith("https://"));
  auto dialog=w->findChild<QObject*>("assistantsDialog");QVERIFY(dialog);QMetaObject::invokeMethod(w,"showAssistants");QTRY_VERIFY(dialog->property("visible").toBool());
  // Installed meanwhile: Check again finds it without restarting Hive.
  qputenv("HIVE_FIXTURE_GROK","1");
  QTRY_VERIFY((QMetaObject::invokeMethod(w,"checkAssistants"),grok()["found"].toBool()));
  QTRY_VERIFY(grok()["found"].toBool());QTRY_COMPARE(w->property("notice").toString(),QString("Found: Claude Code, Grok Build."));qunsetenv("HIVE_FIXTURE_GROK");
 }
 void wordsTypedWhileABriefIsSavingStayUnsaved(){
  // The save stores the text as it was when Save was pressed. Anything typed while it runs must not be called saved,
  // or closing the window would drop it without a word.
  qputenv("HIVE_FIXTURE_SLOW_BRIEFS","1");QTemporaryFile log;QVERIFY(log.open());qputenv("HIVE_FIXTURE_LOG",log.fileName().toUtf8());
  auto restore=qScopeGuard([]{qunsetenv("HIVE_FIXTURE_SLOW_BRIEFS");qunsetenv("HIVE_FIXTURE_LOG");});
  auto saves=[&]{QList<QJsonObject> found;QFile f(log.fileName());f.open(QIODevice::ReadOnly);for(const auto &line:f.readAll().split('\n')){auto o=QJsonDocument::fromJson(line).object();if(o["op"].toString()=="brief-save")found<<o;}return found;};
  Backend b;QQmlApplicationEngine engine;engine.rootContext()->setContextProperty("backend",&b);engine.rootContext()->setContextProperty("initialRoom","test");engine.load(QUrl("qrc:/Main.qml"));QVERIFY(!engine.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QTRY_VERIFY(w->property("started").toBool());QTRY_COMPARE(w->property("roomId").toString(),QString("test"));
  QMetaObject::invokeMethod(w,"openBriefs");QTRY_COMPARE(w->property("page").toString(),QString("Briefs"));
  auto body=w->findChild<QQuickItem*>("briefBody");auto title=w->findChild<QQuickItem*>("briefTitle");auto state=w->findChild<QObject*>("briefState");QVERIFY(body);QVERIFY(title);QVERIFY(state);
  // 1. the body changes while the first save runs
  QMetaObject::invokeMethod(w,"newBrief",Q_ARG(QVariant,"First body"));title->setProperty("text","First title");
  QTRY_VERIFY(!w->property("busy").toBool());QMetaObject::invokeMethod(w,"saveBrief",Q_ARG(QVariant,false));QVERIFY(w->property("busy").toBool());
  body->forceActiveFocus();QTest::keyClick(w,Qt::Key_End,Qt::ControlModifier);QTest::keyClick(w,Qt::Key_X);QCOMPARE(body->property("text").toString(),QString("First bodyx"));
  QTRY_VERIFY(!w->property("busy").toBool());
  QVERIFY2(w->property("briefDirty").toBool(),"text typed during the save was called saved");
  QVERIFY2(state->property("text").toString().contains("unsaved"),qPrintable(state->property("text").toString()));
  QVERIFY2(w->property("notice").toString().contains("not saved yet"),qPrintable(w->property("notice").toString()));
  QVERIFY(w->findChild<QObject*>("saveBrief")->property("enabled").toBool());
  QVariantMap first=w->property("brief").toMap();QCOMPARE(first["revision"].toInt(),1);
  // closing is still refused, so the words cannot be lost
  QVERIFY(!w->close());QVERIFY(w->isVisible());
  // 2. the next save sends the new words on top of the stored version, and then it is clean
  QMetaObject::invokeMethod(w,"saveBrief",Q_ARG(QVariant,false));QTRY_VERIFY(!w->property("busy").toBool());
  QVERIFY(!w->property("briefDirty").toBool());QVERIFY(state->property("text").toString().contains("saved"));QVERIFY(!state->property("text").toString().contains("unsaved"));
  auto sent=saves();QCOMPARE(sent.size(),2);QCOMPARE(sent[0]["body"].toString(),QString("First body"));QCOMPARE(sent[1]["body"].toString(),QString("First bodyx"));
  QCOMPARE(sent[1]["id"].toString(),first["id"].toString());QCOMPARE(sent[1]["base_revision"].toInt(),1);
  // 3. the title changes while a save runs
  body->setProperty("text","First bodyxy");QVERIFY(w->property("briefDirty").toBool());
  QMetaObject::invokeMethod(w,"saveBrief",Q_ARG(QVariant,false));QVERIFY(w->property("busy").toBool());
  title->forceActiveFocus();QTest::keyClick(w,Qt::Key_End);QTest::keyClick(w,Qt::Key_2);QCOMPARE(title->property("text").toString(),QString("First title2"));
  QTRY_VERIFY(!w->property("busy").toBool());QVERIFY2(w->property("briefDirty").toBool(),"a title changed during the save was called saved");
  // 4. nothing typed during a save: saved, as before
  QMetaObject::invokeMethod(w,"saveBrief",Q_ARG(QVariant,false));QTRY_VERIFY(!w->property("busy").toBool());QVERIFY(!w->property("briefDirty").toBool());
  sent=saves();QCOMPARE(sent.size(),4);QCOMPARE(sent[3]["title"].toString(),QString("First title2"));QCOMPARE(sent[3]["base_revision"].toInt(),3);
 }
 void aBriefIsUnsavedWheneverItsTextDiffersFromTheStoredOne(){
  // Not only typing changes a brief: the right-click menu, a spelling correction and undo do too.
  Backend b;QQmlApplicationEngine engine;engine.rootContext()->setContextProperty("backend",&b);engine.rootContext()->setContextProperty("initialRoom","test");engine.load(QUrl("qrc:/Main.qml"));QVERIFY(!engine.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QTRY_VERIFY(w->property("started").toBool());QTRY_COMPARE(w->property("roomId").toString(),QString("test"));
  QMetaObject::invokeMethod(w,"openBriefs");auto body=w->findChild<QQuickItem*>("briefBody");auto title=w->findChild<QQuickItem*>("briefTitle");auto state=w->findChild<QObject*>("briefState");QVERIFY(body);QVERIFY(title);QVERIFY(state);
  QMetaObject::invokeMethod(w,"openBrief",Q_ARG(QVariant,"b1"));QTRY_COMPARE(body->property("text").toString(),QString("Beds, south."));QVERIFY(!w->property("briefDirty").toBool());
  // Paste from the right-click menu
  body->setProperty("cursorPosition",12);b.copy(" Pasted text");auto paste=body->findChild<QObject*>("pasteItem");QVERIFY(paste);QMetaObject::invokeMethod(paste,"triggered");
  QTRY_COMPARE(body->property("text").toString(),QString("Beds, south. Pasted text"));QVERIFY2(w->property("briefDirty").toBool(),"a paste from the menu left the brief marked saved");
  QVERIFY(state->property("text").toString().contains("unsaved"));QVERIFY(!w->close());   // and closing is refused
  // Discard puts the stored text back at once
  QMetaObject::invokeMethod(w,"discardBrief");QCOMPARE(body->property("text").toString(),QString("Beds, south."));QVERIFY(!w->property("briefDirty").toBool());
  QTRY_VERIFY(w->property("briefLoading").toString().isEmpty());QCOMPARE(body->property("text").toString(),QString("Beds, south."));QVERIFY(!w->property("briefDirty").toBool());
  // A change made without the keyboard (what a spelling correction does), and taking it back
  body->setProperty("text","Beds, north.");QVERIFY(w->property("briefDirty").toBool());
  body->setProperty("text","Beds, south.");QVERIFY2(!w->property("briefDirty").toBool(),"text equal to the stored version is not unsaved");
  // The title counts too
  title->setProperty("text","Garden plan 2");QVERIFY(w->property("briefDirty").toBool());title->setProperty("text","Garden plan");QVERIFY(!w->property("briefDirty").toBool());
  // Cut, as the menu's Cut item does it
  QMetaObject::invokeMethod(body,"selectAll");QMetaObject::invokeMethod(body,"cut");
  QTRY_COMPARE(body->property("text").toString(),QString());QVERIFY(w->property("briefDirty").toBool());
 }
 void aBriefThatArrivesLateNeverReplacesNewerWork(){
  qputenv("HIVE_FIXTURE_SLOW_BRIEFS","1");auto restore=qScopeGuard([]{qunsetenv("HIVE_FIXTURE_SLOW_BRIEFS");});
  Backend b;QQmlApplicationEngine engine;engine.rootContext()->setContextProperty("backend",&b);engine.rootContext()->setContextProperty("initialRoom","test");engine.load(QUrl("qrc:/Main.qml"));QVERIFY(!engine.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QTRY_VERIFY(w->property("started").toBool());QTRY_COMPARE(w->property("roomId").toString(),QString("test"));
  QMetaObject::invokeMethod(w,"openBriefs");QTRY_COMPARE(w->property("briefs").toList().size(),1);
  auto body=w->findChild<QQuickItem*>("briefBody");auto fresh=w->findChild<QQuickItem*>("newBrief");QVERIFY(body);QVERIFY(fresh);
  // 1. A saved brief is clicked, then "+ New brief", then the person writes: the late answer must not replace it.
  QMetaObject::invokeMethod(w,"openBrief",Q_ARG(QVariant,"b1"));QVERIFY(fresh->isEnabled());QMetaObject::invokeMethod(fresh,"clicked");
  body->forceActiveFocus();QTest::keyClick(w,Qt::Key_X);QCOMPARE(body->property("text").toString(),QString("x"));QVERIFY(w->property("briefDirty").toBool());
  QTest::qWait(1100);QCOMPARE(body->property("text").toString(),QString("x"));QVERIFY(w->property("briefDirty").toBool());QCOMPARE(w->property("brief").toMap()["id"].toString(),QString());
  // 2. Even with nothing written yet, a new brief stays a new brief.
  QMetaObject::invokeMethod(w,"discardBrief");QCOMPARE(body->property("text").toString(),QString());
  QMetaObject::invokeMethod(w,"openBrief",Q_ARG(QVariant,"b1"));QMetaObject::invokeMethod(fresh,"clicked");
  QTest::qWait(1100);QCOMPARE(body->property("text").toString(),QString());QCOMPARE(w->property("brief").toMap()["id"].toString(),QString());
  // 3. Two briefs clicked one after the other: the one clicked last is shown, whichever answer comes when.
  QMetaObject::invokeMethod(w,"openBrief",Q_ARG(QVariant,"b1"));QMetaObject::invokeMethod(w,"openBrief",Q_ARG(QVariant,"b9"));
  QTRY_COMPARE(body->property("text").toString(),QString("Second text."));QCOMPARE(w->property("brief").toMap()["id"].toString(),QString("b9"));
  QTest::qWait(900);QCOMPARE(body->property("text").toString(),QString("Second text."));QVERIFY(!w->property("briefDirty").toBool());
  // 4. Writing into the open brief while another is on its way keeps the writing.
  QMetaObject::invokeMethod(w,"openBrief",Q_ARG(QVariant,"b1"));body->forceActiveFocus();QTest::keyClick(w,Qt::Key_End,Qt::ControlModifier);QTest::keyClick(w,Qt::Key_Y);
  QTest::qWait(1100);QCOMPARE(body->property("text").toString(),QString("Second text.y"));QVERIFY(w->property("briefDirty").toBool());QCOMPARE(w->property("brief").toMap()["id"].toString(),QString("b9"));
  // 5. Another project is opened while a brief and the list are on their way: neither lands in the other project.
  QMetaObject::invokeMethod(w,"discardBrief");QTRY_VERIFY(w->property("briefLoading").toString().isEmpty());QVERIFY(!w->property("briefDirty").toBool());
  QMetaObject::invokeMethod(w,"openBrief",Q_ARG(QVariant,"b1"));QMetaObject::invokeMethod(w,"openRoom",Q_ARG(QVariant,"other"));QTRY_COMPARE(w->property("roomId").toString(),QString("other"));
  QTest::qWait(1100);QCOMPARE(body->property("text").toString(),QString());QCOMPARE(w->property("brief").toMap()["id"].toString(),QString());QVERIFY(!w->property("briefDirty").toBool());
 }
 void anUnsavedBriefKeepsTheWindowInItsProject(){
  // Save stores a brief in the open project, so nothing may change the project under unsaved text:
  // not the project list, not Back or Forward, not creating or deleting a project.
  QTemporaryFile log;QVERIFY(log.open());qputenv("HIVE_FIXTURE_LOG",log.fileName().toUtf8());auto restore=qScopeGuard([]{qunsetenv("HIVE_FIXTURE_LOG");});
  Backend b;QQmlApplicationEngine engine;engine.rootContext()->setContextProperty("backend",&b);engine.rootContext()->setContextProperty("initialRoom","test");engine.load(QUrl("qrc:/Main.qml"));QVERIFY(!engine.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QTRY_VERIFY(w->property("started").toBool());QTRY_COMPARE(w->property("roomId").toString(),QString("test"));
  auto body=w->findChild<QQuickItem*>("briefBody");QVERIFY(body);
  QMetaObject::invokeMethod(w,"openRoom",Q_ARG(QVariant,"other"));QTRY_COMPARE(w->property("roomId").toString(),QString("other"));
  QMetaObject::invokeMethod(w,"openBriefs");QTRY_COMPARE(w->property("page").toString(),QString("Briefs"));
  QMetaObject::invokeMethod(w,"newBrief",Q_ARG(QVariant,"Work for the other project"));QVERIFY(w->property("briefDirty").toBool());
  // Back inside the same project is fine; Back into another project is refused and history stays as it was.
  QMetaObject::invokeMethod(w,"back");QCOMPARE(w->property("roomId").toString(),QString("other"));QCOMPARE(w->property("page").toString(),QString("Chat"));
  const int trail=w->property("trail").toList().size();QVERIFY(trail>0);
  QMetaObject::invokeMethod(w,"back");QCOMPARE(w->property("roomId").toString(),QString("other"));QCOMPARE(w->property("trail").toList().size(),trail);
  QVERIFY2(w->property("notice").toString().contains("unsaved"),qPrintable(w->property("notice").toString()));
  QCOMPARE(body->property("text").toString(),QString("Work for the other project"));QVERIFY(w->property("briefDirty").toBool());
  // The project list, a new project, a shared room and deleting the project are refused the same way.
  QMetaObject::invokeMethod(w,"openRoom",Q_ARG(QVariant,"test"));QCOMPARE(w->property("roomId").toString(),QString("other"));
  for(const char *action:{"start-project","visitor-create","delete"}){
   QVariant sent;const QVariant data=QVariantMap{{"op",action},{"name","X"},{"rooms",QVariantList{}},{"hours",1}};
   QMetaObject::invokeMethod(w,"submit",Q_RETURN_ARG(QVariant,sent),Q_ARG(QVariant,QString(action)),Q_ARG(QVariant,data));
   QVERIFY2(!sent.toBool(),action);QVERIFY(!w->property("busy").toBool());QCOMPARE(w->property("roomId").toString(),QString("other"));}
  // Saved under the project it was written in.
  w->findChild<QQuickItem*>("briefTitle")->setProperty("text","Other plan");QMetaObject::invokeMethod(w,"saveBrief",Q_ARG(QVariant,false));QTRY_VERIFY(!w->property("busy").toBool());QVERIFY(!w->property("briefDirty").toBool());
  {QFile f(log.fileName());QVERIFY(f.open(QIODevice::ReadOnly));bool found=false;for(const auto &line:f.readAll().split('\n')){auto o=QJsonDocument::fromJson(line).object();if(o["op"].toString()=="brief-save"){found=true;QCOMPARE(o["room"].toString(),QString("other"));}QVERIFY(o["op"].toString()!="start-project" && o["op"].toString()!="visitor-create" && o["action"].toString()!="delete");}QVERIFY(found);}
  // With nothing unsaved, Back crosses to the first project, and the editor does not carry the other project's brief along.
  QVERIFY(!w->property("brief").toMap()["id"].toString().isEmpty());
  QMetaObject::invokeMethod(w,"back");QTRY_COMPARE(w->property("roomId").toString(),QString("test"));
  QCOMPARE(w->property("brief").toMap()["id"].toString(),QString());QCOMPARE(body->property("text").toString(),QString());QVERIFY(!w->property("briefDirty").toBool());
  QMetaObject::invokeMethod(w,"forward");QTRY_COMPARE(w->property("roomId").toString(),QString("other"));QCOMPARE(w->property("brief").toMap()["id"].toString(),QString());
 }
 void aLongRequestBecomesABrief(){
  QTemporaryFile log;QVERIFY(log.open());qputenv("HIVE_FIXTURE_LOG",log.fileName().toUtf8());
  Backend b;QQmlApplicationEngine engine;engine.rootContext()->setContextProperty("backend",&b);engine.rootContext()->setContextProperty("initialRoom","test");engine.load(QUrl("qrc:/Main.qml"));QVERIFY(!engine.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(w);QTRY_COMPARE(w->property("roomId").toString(),QString("test"));
  auto composer=w->findChild<QQuickItem*>("composer");auto hint=w->findChild<QQuickItem*>("tooLong");auto body=w->findChild<QQuickItem*>("briefBody");auto title=w->findChild<QQuickItem*>("briefTitle");
  QVERIFY(composer);QVERIFY(hint);QVERIFY(body);QVERIFY(title);QVERIFY(!hint->isVisible());
  // Longer than one message can carry: the app offers the place that has room, and loses nothing on the way.
  QString longText=QString("Plan every bed. ").repeated(2000);composer->setProperty("text",longText);QTRY_VERIFY(hint->isVisible());
  QMetaObject::invokeMethod(w,"composerToBrief");QTRY_COMPARE(w->property("page").toString(),QString("Briefs"));
  QCOMPARE(body->property("text").toString(),longText);QCOMPARE(composer->property("text").toString(),QString());QVERIFY(w->property("briefDirty").toBool());
  QTRY_COMPARE(w->property("briefs").toList().size(),1);
  // Unsaved work is not dropped by opening another brief or switching project.
  QMetaObject::invokeMethod(w,"openBrief",Q_ARG(QVariant,"b1"));QCOMPARE(body->property("text").toString(),longText);
  QMetaObject::invokeMethod(w,"openRoom",Q_ARG(QVariant,"other"));QCOMPARE(w->property("roomId").toString(),QString("test"));QCOMPARE(w->property("page").toString(),QString("Briefs"));
  // Nor by closing the window: it stays open, on the brief, and says why.
  QMetaObject::invokeMethod(w,"back");QTRY_COMPARE(w->property("page").toString(),QString("Chat"));
  QVERIFY(!w->close());QVERIFY(w->isVisible());QCOMPARE(w->property("page").toString(),QString("Briefs"));
  QCOMPARE(w->property("notice").toString(),QString("Your brief has unsaved changes. Save it, or choose Discard changes, then close Hive."));QCOMPARE(body->property("text").toString(),longText);
  title->setProperty("text","Garden plan");QTRY_VERIFY(!w->property("busy").toBool());
  QMetaObject::invokeMethod(w,"saveBrief",Q_ARG(QVariant,true));
  QTRY_COMPARE(w->property("notice").toString(),QString("Saved as version 1, and the team was asked to work from it."));
  QVERIFY(!w->property("briefDirty").toBool());QCOMPARE(w->property("brief").toMap()["id"].toString(),QString("b2"));
  // Asking again for the same saved version posts a request without making another version.
  QTRY_VERIFY(!w->property("busy").toBool());QMetaObject::invokeMethod(w,"saveBrief",Q_ARG(QVariant,true));
  QTRY_COMPARE(w->property("notice").toString(),QString("The team was asked to work from version 1."));
  QFile seen(log.fileName());QVERIFY(seen.open(QIODevice::ReadOnly));auto all=seen.readAll();QCOMPARE(all.count("\"op\": \"brief-save\""),1);QCOMPARE(all.count("\"op\": \"brief-ask\""),1);
  // Opening a saved brief loads the whole text; Back returns to the chat.
  QTRY_VERIFY(!w->property("busy").toBool());QMetaObject::invokeMethod(w,"openBrief",Q_ARG(QVariant,"b1"));QTRY_COMPARE(body->property("text").toString(),QString("Beds, south."));
  QCOMPARE(w->property("brief").toMap()["revision"].toInt(),2);
  QMetaObject::invokeMethod(w,"back");QTRY_COMPARE(w->property("page").toString(),QString("Chat"));
  // With everything saved, the window closes as usual.
  QTRY_VERIFY(!w->property("busy").toBool());QVERIFY(w->close());qunsetenv("HIVE_FIXTURE_LOG");
 }
 void anAssistantIsConnectedFromTheApp(){
  QTemporaryDir tmp;QVERIFY(tmp.isValid());qputenv("HIVE_FIXTURE_CONNECTED",tmp.filePath("connected").toUtf8());
  Backend b;QQmlApplicationEngine engine;engine.rootContext()->setContextProperty("backend",&b);engine.rootContext()->setContextProperty("initialRoom","test");engine.load(QUrl("qrc:/Main.qml"));QVERIFY(!engine.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(w);QTRY_COMPARE(w->property("roomId").toString(),QString("test"));
  QMetaObject::invokeMethod(w,"editGroup",Q_ARG(QVariant,false));QTRY_COMPARE(w->property("page").toString(),QString("Settings"));
  QTRY_COMPARE(w->property("connectors").toMap()["chats"].toList().size(),1);QCOMPARE(w->property("connectors").toMap()["chats"].toList().first().toMap()["state"].toString(),QString("no"));
  // Nothing changes until the person has read what will change and said yes.
  auto dialog=w->findChild<QObject*>("connectDialog");QVERIFY(dialog);QVERIFY(!QFile::exists(tmp.filePath("connected")));
  dialog->setProperty("chat",w->property("connectors").toMap()["chats"].toList().first());QMetaObject::invokeMethod(dialog,"open");QTRY_VERIFY(dialog->property("visible").toBool());
  QVERIFY(!QFile::exists(tmp.filePath("connected")));
  QTRY_VERIFY(!w->property("busy").toBool());QMetaObject::invokeMethod(dialog,"accept");
  QTRY_COMPARE(w->property("notice").toString(),QString("Demo chat is connected. Restart that chat and it has Hive's tools."));
  QTRY_COMPARE(w->property("connectors").toMap()["chats"].toList().first().toMap()["state"].toString(),QString("connected"));
  qunsetenv("HIVE_FIXTURE_CONNECTED");
 }
 void markingReadCanBeUndone(){
  QTemporaryFile log;QVERIFY(log.open());qputenv("HIVE_FIXTURE_LOG",log.fileName().toUtf8());
  Backend b;QQmlApplicationEngine engine;engine.rootContext()->setContextProperty("backend",&b);engine.rootContext()->setContextProperty("initialRoom","test");engine.load(QUrl("qrc:/Main.qml"));QVERIFY(!engine.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(w);QTRY_COMPARE(w->property("roomId").toString(),QString("test"));
  auto undo=w->findChild<QQuickItem*>("undo");QVERIFY(undo);QVERIFY(!undo->isVisible());
  QTRY_VERIFY(!w->property("busy").toBool());QMetaObject::invokeMethod(w,"command",Q_ARG(QVariant,"mark-room"),Q_ARG(QVariant,QVariantMap{}),Q_ARG(QVariant,QVariant()));
  QTRY_VERIFY(undo->isVisible());QCOMPARE(w->property("notice").toString(),QString("Marked 3 messages read."));
  QTest::mouseClick(w,Qt::LeftButton,Qt::NoModifier,undo->mapToScene(QPointF(undo->width()/2,undo->height()/2)).toPoint());
  QTRY_COMPARE(w->property("notice").toString(),QString("Undone."));QVERIFY(!undo->isVisible());
  // The one-time code went back to the board, and cannot be offered twice.
  QFile seen(log.fileName());QVERIFY(seen.open(QIODevice::ReadOnly));QVERIFY(seen.readAll().contains("\"tokens\": [\"take-back\"]"));
  QCOMPARE(w->property("undoTokens").toList().size(),0);qunsetenv("HIVE_FIXTURE_LOG");
 }
 void firstStartArrivalPlaysOnceAndRespectsReducedMotion(){
  QTemporaryDir tmp;QVERIFY(tmp.isValid());qputenv("HIVE_FIXTURE_NEW",tmp.filePath("set-up").toUtf8());
  {Backend b;b.setPreference("reducedMotion","");QQmlApplicationEngine engine;engine.rootContext()->setContextProperty("backend",&b);engine.load(QUrl("qrc:/Main.qml"));QVERIFY(!engine.rootObjects().isEmpty());
   auto w=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(w);auto intro=w->findChild<QQuickItem*>("firstStart");QVERIFY(intro);QVERIFY(!intro->isVisible());
   QTRY_VERIFY(intro->property("playing").toBool());QTRY_VERIFY(intro->property("hinted").toBool());
   // It ends by itself, leaves the setup form with the name field ready, and does not come back.
   QTRY_VERIFY_WITH_TIMEOUT(!intro->property("playing").toBool(),8000);QVERIFY(!intro->isVisible());QCOMPARE(w->property("page").toString(),QString("Welcome"));
   auto name=w->findChild<QQuickItem*>("ownerName");QVERIFY(name);QVERIFY(name->hasActiveFocus());
   QMetaObject::invokeMethod(w,"checkAssistants");QTest::qWait(300);QVERIFY(!intro->property("playing").toBool());}
  {Backend b;b.setPreference("reducedMotion","1");QQmlApplicationEngine engine;engine.rootContext()->setContextProperty("backend",&b);engine.load(QUrl("qrc:/Main.qml"));QVERIFY(!engine.rootObjects().isEmpty());
   auto w=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(w);QTRY_COMPARE(w->property("page").toString(),QString("Welcome"));
   auto intro=w->findChild<QQuickItem*>("firstStart");QVERIFY(intro);QTest::qWait(300);QVERIFY(!intro->property("playing").toBool());QVERIFY(!intro->isVisible());b.setPreference("reducedMotion","");}
  qunsetenv("HIVE_FIXTURE_NEW");
 }
 void firstRunAsksForANameThenStartsAProject(){
  QTemporaryDir tmp;QVERIFY(tmp.isValid());qputenv("HIVE_FIXTURE_NEW",tmp.filePath("set-up").toUtf8());
  Backend b;QQmlApplicationEngine engine;engine.rootContext()->setContextProperty("backend",&b);engine.load(QUrl("qrc:/Main.qml"));QVERIFY(!engine.rootObjects().isEmpty());
  auto w=qobject_cast<QQuickWindow*>(engine.rootObjects().first());QVERIFY(w);QTRY_COMPARE(w->property("page").toString(),QString("Welcome"));
  QVERIFY(!w->property("started").toBool());QCOMPARE(w->property("roomId").toString(),QString());
  // The arrival plays over the form; one click ends it and is not passed on to the form.
  auto intro=w->findChild<QQuickItem*>("firstStart");QVERIFY(intro);QTRY_VERIFY(intro->property("playing").toBool());QVERIFY(intro->isVisible());
  QTest::mouseClick(w,Qt::LeftButton,Qt::NoModifier,QPoint(w->width()/2,w->height()/2));QTRY_VERIFY(!intro->property("playing").toBool());QVERIFY(!intro->isVisible());
  // Nothing else is reachable until setup is done.
  QMetaObject::invokeMethod(w,"showPage",Q_ARG(QVariant,"Activity"));QMetaObject::invokeMethod(w,"editGroup",Q_ARG(QVariant,true));QCOMPARE(w->property("page").toString(),QString("Welcome"));
  auto finish=w->findChild<QQuickItem*>("finishSetup");auto name=w->findChild<QQuickItem*>("ownerName");QVERIFY(finish);QVERIFY(name);QTRY_VERIFY(finish->width()>10);QVERIFY(!finish->isEnabled());
  name->setProperty("text","Alex");QTRY_VERIFY(finish->isEnabled());
  QTest::mouseClick(w,Qt::LeftButton,Qt::NoModifier,finish->mapToScene(QPointF(finish->width()/2,finish->height()/2)).toPoint());
  QTRY_VERIFY(w->property("started").toBool());QCOMPARE(w->property("ownerName").toString(),QString("Alex"));
  QTRY_COMPARE(w->property("page").toString(),QString("NewProject"));QVERIFY(QFile::exists(tmp.filePath("set-up")));
  qunsetenv("HIVE_FIXTURE_NEW");
 }
};
QTEST_MAIN(HiveTests)
#include "hive_tests.moc"
