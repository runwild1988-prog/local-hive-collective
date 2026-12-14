#pragma once
#include "windowtarget.h"
#include <QSettings>
#include <QStandardPaths>
namespace InterfacePreferences {
inline QSettings open(bool legacyNamed=false){
    if(WindowTarget::release())return QSettings(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)+"/stinger/interface.ini",QSettings::IniFormat);
    if(legacyNamed)return QSettings("Stinger","Interface");
    return QSettings();
}
}
