#ifndef LXSOURCEENGINE_H
#define LXSOURCEENGINE_H

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVariantMap>

#include <quickjs.h>

class QNetworkAccessManager;

class LxSourceEngine
{
public:
    LxSourceEngine(QNetworkAccessManager *network, QString filePath);
    ~LxSourceEngine();

    LxSourceEngine(const LxSourceEngine &) = delete;
    LxSourceEngine &operator=(const LxSourceEngine &) = delete;

    bool load(const QByteArray &script, const QVariantMap &scriptInfo, QString *error);
    bool hasSource(const QString &source) const;
    QStringList supportedSources() const;
    bool fetchMusicUrl(const QString &source, const QString &quality, const QVariantMap &musicInfo,
                       QString *url, QString *message);

private:
    static JSValue nativeHttp(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);
    static JSValue nativeMd5(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);
    static JSValue nativeLog(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);
    static JSValue nativeHash(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);
    static JSValue nativeRandomBytes(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);
    static JSValue nativeAes(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);
    static JSValue nativeRsaEncrypt(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);
    static JSValue nativeBufFrom(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);
    static JSValue nativeBufToString(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv);

    QString performHttp(const QString &url, const QJsonObject &options);
    QJsonObject callJson(const char *function, const QString &argument, bool *ok = nullptr);
    bool callBool(const char *function);
    void drainJobs();
    QString takeException();
    void dispose();

    QNetworkAccessManager *m_network = nullptr;
    QString m_filePath;
    JSRuntime *m_runtime = nullptr;
    JSContext *m_context = nullptr;
    QVariantMap m_inited;
    bool m_loaded = false;
};

#endif
