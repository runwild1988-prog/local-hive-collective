#pragma once
#include <QObject>
#include <QVariantList>
#include <QVariantMap>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QPointer>
#include <QJsonObject>
#include <functional>
class AppControls : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList skills READ skills NOTIFY skillsChanged)
    Q_PROPERTY(bool canMakeSkills READ canMakeSkills NOTIFY skillsChanged)
    Q_PROPERTY(bool skillsReady READ skillsReady NOTIFY skillsChanged)
    Q_PROPERTY(QVariantList gallery READ gallery NOTIFY galleryChanged)
    Q_PROPERTY(bool galleryMore READ galleryMore NOTIFY galleryChanged)
    Q_PROPERTY(QVariantMap folder READ folder NOTIFY workspaceChanged)
    Q_PROPERTY(QVariantMap preview READ preview NOTIFY workspaceChanged)
    Q_PROPERTY(QString previewImage READ previewImage NOTIFY workspaceChanged)
    Q_PROPERTY(bool available READ available NOTIFY changed)
    Q_PROPERTY(bool working READ working NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(QVariantList groups READ groups NOTIFY settingsLoaded)
    Q_PROPERTY(QVariantList elsewhere READ elsewhere NOTIFY settingsLoaded)
    Q_PROPERTY(QVariantList files READ files NOTIFY filesLoaded)
    Q_PROPERTY(QVariantList makers READ makers NOTIFY makersLoaded)
    Q_PROPERTY(QVariantList pages READ pages NOTIFY pagesLoaded)
    Q_PROPERTY(QVariantMap page READ page NOTIFY pageLoaded)
    Q_PROPERTY(QString pageText READ pageText NOTIFY pageTextLoaded)
    Q_PROPERTY(int pageVersion READ pageVersion NOTIFY pageTextLoaded)
    Q_PROPERTY(QString pageComparison READ pageComparison NOTIFY comparisonLoaded)
    Q_PROPERTY(int comparedVersion READ comparedVersion NOTIFY comparisonLoaded)
    Q_PROPERTY(QString shelf READ shelf NOTIFY filesLoaded)
    Q_PROPERTY(QString noteSummary READ noteSummary NOTIFY filesLoaded)
public:
    QVariantList skills()const{return m_skills;}
    bool canMakeSkills()const{return m_canMakeSkills;}
    bool skillsReady()const{return m_skillsReady;}
    Q_INVOKABLE void loadSkills();
    Q_INVOKABLE void setSkillEnabled(const QString &id,bool on);
    Q_INVOKABLE void saveSkill(const QString &id,const QString &title,const QString &when,const QString &text,const QString &needs);
    Q_INVOKABLE void removeSkill(const QString &id);
    QVariantList gallery()const{return m_gallery;}
    bool galleryMore()const{return m_galleryMore;}
    Q_INVOKABLE void loadGallery(bool more=false);
    Q_INVOKABLE void galleryPicture(const QString &url);
    Q_INVOKABLE void copyPreviewPicture();
    explicit AppControls(QObject *parent=nullptr,const QString &origin={});
    ~AppControls() override;
    bool available()const{return m_available&&!m_origin.isEmpty();}
    bool working()const{return m_working;}
    bool pendingMutation()const{return m_working&&m_mutating;}
    QString status()const{return m_status;}
    QVariantList groups()const{return m_groups;}
    QVariantList elsewhere()const{return m_elsewhere;}
    QVariantList files()const{return m_files;}
    QVariantList makers()const;
    void setJokerAllowed(bool allowed);
    QString shelf()const{return m_shelf;}
    QString noteSummary()const{return m_noteSummary;}
    QVariantList pages()const{return m_pages;}
    QVariantMap page()const{return m_page;}
    QString pageText()const{return m_pageText;}
    int pageVersion()const{return m_pageVersion;}
    Q_INVOKABLE void loadPages();
    Q_INVOKABLE void loadPage(const QString &id);
    Q_INVOKABLE void loadPageVersion(int version);
    Q_INVOKABLE void openPageVersion();
    QString pageComparison()const{return m_pageComparison;}
    int comparedVersion()const{return m_comparedVersion;}
    Q_INVOKABLE void comparePageVersion(int version);
    Q_INVOKABLE void clearComparison();
    static QString compareText(const QString &before,const QString &after);
    QVariantMap folder()const{return m_folder;}
    QVariantMap preview()const{return m_preview;}
    QString previewImage()const{return m_previewImage;}
    Q_INVOKABLE void loadFolder(const QString &path=QString());
    Q_INVOKABLE void previewFile(const QString &path);
    Q_INVOKABLE void clearWorkspace();
    Q_INVOKABLE void clearStatus(){if(!working()){m_status.clear();emit changed();}}
    void freeCard();
    void openBrowser(const QString &cid);
    void setAvailable(bool on);
    Q_INVOKABLE void loadSettings();
    Q_INVOKABLE void saveSettings(const QVariantMap &values);
    Q_INVOKABLE void loadFiles(const QString &shelf);
    Q_INVOKABLE void saveFile(const QString &name,const QString &text,const QString &version,bool usual=false);
    Q_INVOKABLE void deleteFile(const QString &name,const QString &version);
    Q_INVOKABLE void loadMakers();
    bool make(const QString &cid,const QString &what,const QVariantMap &values);
    static bool normalize(const QVariantList &fields,const QVariantMap &values,QJsonObject &out,QString &error,bool conditional);
signals:
    void skillsChanged();
    void skillSaved();
    void skillsCommitted();
    void galleryChanged();
    void workspaceChanged();
    void comparisonLoaded();
    void pagesLoaded();void pageLoaded();void pageTextLoaded();
    void changed();void settingsLoaded();void filesLoaded();void makersLoaded();void reset();
    void fileSaved(const QVariantMap &file);void fileDeleted();
    void mediaFinished(bool success,const QString &text,bool uncertain);
private:
    QVariantList m_skills;
    bool m_canMakeSkills=false,m_skillsReady=false;
    QVariantMap skill(const QString &id)const;
    bool skillsResponse(const QJsonObject &body);
    void request(const QByteArray &method,const QString &path,const QJsonObject &body,std::function<void(int,const QJsonObject &,bool)> done);
    bool settingsResponse(const QJsonObject &body);
    void fail(const QString &message);
    QVariantList m_gallery;
    bool m_galleryMore=false;
    QString m_origin,m_status,m_shelf,m_noteSummary;
    bool m_available=false,m_working=false,m_mutating=false,m_jokerAllowed=false;
    int m_generation=0;
    QVariantList m_groups,m_elsewhere,m_files,m_makers;
    QVariantMap m_folder,m_preview;
    QString m_previewImage;
    void loadPreviewImage(const QString &path);
    QVariantList m_pages;
    QVariantMap m_page;
    QString m_pageText;
    int m_pageVersion=0,m_comparedVersion=0;
    QString m_pageComparison;
    QNetworkAccessManager m_network;
    QPointer<QNetworkReply> m_reply;
};
