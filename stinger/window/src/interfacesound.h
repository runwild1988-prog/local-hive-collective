#pragma once
#include <QObject>
#include <QSoundEffect>
// Interface-only audio: no runtime/model endpoint or speech engine.
class InterfaceSound:public QObject {
    Q_OBJECT
    Q_PROPERTY(bool muted READ muted WRITE setMuted NOTIFY changed)
    Q_PROPERTY(bool playing READ playing NOTIFY changed)
    Q_PROPERTY(bool ready READ ready NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
public:
    explicit InterfaceSound(QObject *parent=nullptr,qreal volume=0.22);
    bool muted()const{return m_muted;}
    bool playing()const{return m_effect.isPlaying();}
    bool ready()const{return m_effect.status()==QSoundEffect::Ready;}
    QString status()const;
    void setMuted(bool muted);
    void setAvailable(bool available);
    Q_INVOKABLE void play();
    Q_INVOKABLE void stop();
signals:
    void changed();
private:
    QSoundEffect m_effect;
    bool m_muted=true,m_available=true;
};
