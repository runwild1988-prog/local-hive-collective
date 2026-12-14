#include "interfacesound.h"
#include "interfacepreferences.h"
InterfaceSound::InterfaceSound(QObject *parent,qreal volume):QObject(parent){
    m_muted=InterfacePreferences::open(true).value("sounds/jokerMuted",true).toBool();
    m_effect.setVolume(qBound(0.0,volume,1.0));m_effect.setLoopCount(1);
    connect(&m_effect,&QSoundEffect::playingChanged,this,&InterfaceSound::changed);
    connect(&m_effect,&QSoundEffect::statusChanged,this,&InterfaceSound::changed);
    if(!m_muted)m_effect.setSource(QUrl("qrc:/stinger/joker-laugh.wav"));
}
QString InterfaceSound::status()const{return m_effect.status()==QSoundEffect::Error?tr("The interface laugh could not be loaded."):QString();}
void InterfaceSound::setMuted(bool muted){
    m_muted=muted;if(muted)m_effect.stop();
    else if(m_effect.source().isEmpty())m_effect.setSource(QUrl("qrc:/stinger/joker-laugh.wav"));
    auto settings=InterfacePreferences::open(true);settings.setValue("sounds/jokerMuted",muted);emit changed();
}
void InterfaceSound::setAvailable(bool available){m_available=available;if(!available)m_effect.stop();}
void InterfaceSound::play(){if(m_available&&!m_muted&&ready())m_effect.play();}
void InterfaceSound::stop(){m_effect.stop();}
