#ifndef LXSOURCEREPO_H
#define LXSOURCEREPO_H

#include <QNetworkAccessManager>
#include <QObject>
#include <QString>
#include <QVariantMap>

class LxSourceRepo : public QObject
{
    Q_OBJECT
public:
    explicit LxSourceRepo(const QString &sourcesDir, QObject *parent = nullptr);

    static QString managedFileName();
    static QString listUrl();

    void checkForUpdate(bool manual);
    bool isBusy() const { return m_busy; }

signals:
    void finished(bool ok, bool updated, const QString &message);

private:
    struct RemoteFile
    {
        QString name;
        QString downloadUrl;
        int version = 0;
        QString displayName;
        QString displayVersion;
    };

    void fetchList();
    void fetchScript(const RemoteFile &file);
    void fail(const QString &message);
    void complete(bool updated, const QString &message);
    static int versionOf(const QString &name);
    static bool validScript(const QString &content);
    static QVariantMap parseHeader(const QString &content);

    QNetworkAccessManager m_network;
    QString m_sourcesDir;
    bool m_busy = false;
    bool m_manual = false;
};

#endif
