#pragma once
#include <QUrl>
#include <QString>
namespace WindowTarget {
#ifdef STINGER_RELEASE
inline bool release(){return true;}
inline bool real(){return false;}
inline QString websocket(){return qEnvironmentVariable("STINGER_RUNTIME_URL","ws://127.0.0.1:47950/ws");}
inline QString api(const QString &suffix){return "/stinger/"+suffix;}
inline QString eventType(){return "stinger_event";}
inline QByteArray cookieName(){return {};}
inline QString applicationName(){return "stinger";}
inline QString desktopName(){return "stinger";}
inline QString socketName(){return "/stinger.sock";}
inline QString assistantName(){return "Assistant";}
#else
inline bool release(){return false;}
bool real();
QString websocket();
QString api(const QString &suffix);
QString eventType();
QByteArray cookieName();
QString applicationName();
QString desktopName();
QString socketName();
QString assistantName();
#endif
inline QString origin(){
    QUrl u(websocket());
    if(u.scheme()!="ws"||u.host()!="127.0.0.1"||u.port()<1||u.path()!="/ws"||!u.userInfo().isEmpty()||u.hasQuery()||u.hasFragment())return {};
    u.setScheme("http");u.setPath({});return u.toString();
}
}
