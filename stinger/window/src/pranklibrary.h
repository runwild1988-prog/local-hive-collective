#pragma once
#include <QObject>
#include <QVariantList>
#include <QTemporaryDir>
#include <memory>
#include "portalfilepicker.h"

// Offline, public-only creations. Recipes and exported pages never execute user text.
class PrankLibrary : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList pages READ pages NOTIFY changed)
    Q_PROPERTY(QString status READ status NOTIFY changed)
    Q_PROPERTY(bool available READ available NOTIFY changed)
public:
    explicit PrankLibrary(QObject *parent=nullptr, const QString &directory={});
    bool available() const { return m_available; }
    void setAvailable(bool on);
    QVariantList pages() const { return m_pages; }
    QString status() const { return m_status; }
    Q_INVOKABLE void refresh();
    Q_INVOKABLE QVariantMap load(const QString &id);
    Q_INVOKABLE QString save(const QVariantMap &recipe, const QString &id={});
    Q_INVOKABLE bool remove(const QString &id);
    Q_INVOKABLE void exportPage(const QVariantMap &recipe);
    Q_INVOKABLE void previewPage(const QVariantMap &recipe);
    static bool validRecipe(const QVariantMap &recipe);
    static QByteArray html(const QVariantMap &recipe);
    // Shared by portal completion and native tests.
    bool writeExport(const QVariantMap &recipe, const QUrl &destination);
signals:
    void changed();
private:
    QString path(const QString &id) const;
    void report(const QString &text);
    QString m_directory,m_status;
    QVariantList m_pages;
    QVariantMap m_export;
    bool m_available=false;
    PortalFilePicker m_picker;
    std::unique_ptr<QTemporaryDir> m_preview;
};
