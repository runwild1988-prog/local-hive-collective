#pragma once
#include "windowtarget.h"
#include <QFile>
#include <QDir>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include <cerrno>
namespace RuntimeAuth {
struct Descriptor {int fd=-1;~Descriptor(){if(fd>=0)::close(fd);}};
inline bool ownedFile(int fd){struct stat info{};return fd>=0&&::fstat(fd,&info)==0&&S_ISREG(info.st_mode)&&info.st_uid==::geteuid()&&(info.st_mode&0777)==0600&&info.st_nlink==1&&info.st_size<=256;}
inline QByteArray token(bool *helperStopped=nullptr){
    if(helperStopped)*helperStopped=false;
    QString state=qEnvironmentVariable("XDG_STATE_HOME");
    if(!QDir::isAbsolutePath(state))state=QDir::homePath()+"/.local/state";
    Descriptor directory{::open(QFile::encodeName(state+"/stinger").constData(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC)};
    struct stat info{};
    if(directory.fd<0||::fstat(directory.fd,&info)!=0||info.st_uid!=::geteuid()||(info.st_mode&0777)!=0700)return {};
    Descriptor lock{::openat(directory.fd,"runtime.lock",O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC)};
    if(!ownedFile(lock.fd))return {};
    if(::flock(lock.fd,LOCK_SH|LOCK_NB)==0){::flock(lock.fd,LOCK_UN);if(helperStopped)*helperStopped=true;return {};}
    if(errno!=EWOULDBLOCK&&errno!=EAGAIN)return {};
    Descriptor file{::openat(directory.fd,"runtime.token",O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC)};
    if(!ownedFile(file.fd))return {};
    char buffer[257];const auto size=::read(file.fd,buffer,sizeof(buffer));
    if(size<=0||size>256)return {};
    const auto value=QByteArray(buffer,size).trimmed();
    static const QRegularExpression valid("^[A-Za-z0-9_-]{32,128}$");
    return valid.match(QString::fromLatin1(value)).hasMatch()?value:QByteArray();
}
inline bool apply(QNetworkRequest &request,bool *helperStopped=nullptr){
    if(helperStopped)*helperStopped=false;
    if(!WindowTarget::release())return true;
    const QUrl target=request.url(), allowed(WindowTarget::origin());
    const auto secret=token(helperStopped);
    if(target.host()!=allowed.host()||target.port()!=allowed.port()||!QStringList{"http","ws"}.contains(target.scheme())||secret.isEmpty()){
        // Unsupported scheme fails locally, before any body or token is sent.
        request.setUrl(QUrl("stinger-auth-unavailable:/"));return false;
    }
    request.setRawHeader("X-Stinger-Token",secret);return true;
}
}
