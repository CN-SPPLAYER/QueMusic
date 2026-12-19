#include "LxSourceRepo.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSaveFile>
#include <QUrl>
#include <QVariantMap>

namespace {

const int kListTimeoutMs = 10000;
const int kDownloadTimeoutMs = 15000;
const int kMaxScriptBytes = 2 * 1024 * 1024;

} // namespace

LxSourceRepo::LxSourceRepo(const QString &sourcesDir, QObject *parent)
    : QObject(parent), m_sourcesDir(sourcesDir)
{
}

QString LxSourceRepo::managedFileName()
{
    return QStringLiteral("lx-gitee-source.js");
}

QString LxSourceRepo::listUrl()
{
    return QStringLiteral("https://gitee.com/api/v5/repos/xiangjiao780/ame/contents/")
           + QString::fromLatin1(QUrl::toPercentEncoding(QStringLiteral("音源")))
           + QStringLiteral("?ref=master");
}

void LxSourceRepo::checkForUpdate(bool manual)
{
    if (m_busy) {
        if (manual)
            emit finished(false, false, QStringLiteral("落雪音源正在更新，请稍候"));
        return;
    }
    m_busy = true;
    m_manual = manual;
    fetchList();
}

int LxSourceRepo::versionOf(const QString &name)
{
    static const QRegularExpression re(QStringLiteral("(\\d+(?:\\.\\d+)*)"));
    const QRegularExpressionMatch match = re.match(name);
    if (!match.hasMatch())
        return 0;
    const QStringList parts = match.captured(1).split(QLatin1Char('.'));
    int value = 0;
    for (int i = 0; i < 3; ++i) {
        const int part = i < parts.size() ? parts.at(i).toInt() : 0;
        value = value * 1000 + qMin(part, 999);
    }
    return value;
}

QVariantMap LxSourceRepo::parseHeader(const QString &content)
{
    QVariantMap info;
    static const QRegularExpression commentRe(QStringLiteral("^\\s*/\\*([\\s\\S]*?)\\*/"));
    const QRegularExpressionMatch comment = commentRe.match(content);
    if (!comment.hasMatch())
        return info;
    static const QRegularExpression fieldRe(QStringLiteral("^\\s*\\*?\\s*@(\\w+)\\s+(.+?)\\s*$"));
    const QStringList lines = comment.captured(1).split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        const QRegularExpressionMatch field = fieldRe.match(line);
        if (!field.hasMatch())
            continue;
        const QString key = field.captured(1).toLower();
        if (key == QLatin1String("name") || key == QLatin1String("version"))
            info.insert(key, field.captured(2).trimmed());
    }
    return info;
}

bool LxSourceRepo::validScript(const QString &content)
{
    if (content.size() < 100 || content.size() > kMaxScriptBytes)
        return false;
    if (!content.contains(QLatin1String("@name")))
        return false;
    return (content.contains(QLatin1String("globalThis.lx")) || content.contains(QLatin1String("EVENT_NAMES")))
           && content.contains(QLatin1String("inited")) && content.contains(QLatin1String("request"));
}

void LxSourceRepo::fetchList()
{
    QNetworkRequest request{QUrl(listUrl())};
    request.setRawHeader("User-Agent", "QueMusic/1.0");
    request.setRawHeader("Accept", "application/json");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(kListTimeoutMs);
    QNetworkReply *reply = m_network.get(request);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status != 200) {
            fail(QStringLiteral("获取音源目录失败（HTTP %1）").arg(status));
            return;
        }
        const QByteArray body = reply->readAll();
        if (body.size() > 1024 * 1024) {
            fail(QStringLiteral("音源目录响应过大"));
            return;
        }
        const QJsonDocument doc = QJsonDocument::fromJson(body);
        if (!doc.isArray()) {
            fail(QStringLiteral("音源目录响应格式无效"));
            return;
        }
        bool found = false;
        RemoteFile best;
        const QJsonArray entries = doc.array();
        for (const QJsonValue &value : entries) {
            const QJsonObject entry = value.toObject();
            const QString type = entry.value(QStringLiteral("type")).toString();
            const QString name = entry.value(QStringLiteral("name")).toString();
            if (type != QLatin1String("file") || !name.endsWith(QLatin1String(".js"), Qt::CaseInsensitive))
                continue;
            RemoteFile candidate;
            candidate.name = name;
            candidate.version = versionOf(name);
            candidate.downloadUrl = entry.value(QStringLiteral("download_url")).toString();
            if (candidate.downloadUrl.isEmpty())
                candidate.downloadUrl = QStringLiteral("https://gitee.com/xiangjiao780/ame/raw/master/%E9%9F%B3%E6%BA%90/") + name;
            if (!found || candidate.version > best.version
                || (candidate.version == best.version && candidate.name > best.name)) {
                best = candidate;
                found = true;
            }
        }
        if (!found) {
            fail(QStringLiteral("仓库中没有可用的音源脚本"));
            return;
        }
        fetchScript(best);
    });
}

void LxSourceRepo::fetchScript(const RemoteFile &file)
{
    QNetworkRequest request{QUrl(file.downloadUrl)};
    request.setRawHeader("User-Agent", "QueMusic/1.0");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setTransferTimeout(kDownloadTimeoutMs);
    QNetworkReply *reply = m_network.get(request);
    connect(reply, &QNetworkReply::downloadProgress, this, [reply](qint64 received, qint64) {
        if (received > kMaxScriptBytes)
            reply->abort();
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, file]() {
        reply->deleteLater();
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status != 200) {
            fail(QStringLiteral("下载音源脚本失败（HTTP %1）").arg(status));
            return;
        }
        const QByteArray body = reply->readAll();
        if (body.isEmpty() || body.size() > kMaxScriptBytes) {
            fail(QStringLiteral("音源脚本大小异常"));
            return;
        }
        const QString content = QString::fromUtf8(body);
        if (!validScript(content)) {
            fail(QStringLiteral("下载的文件不是有效的落雪音乐音源"));
            return;
        }
        const QVariantMap header = parseHeader(content);
        QString displayName = header.value(QStringLiteral("name")).toString();
        if (displayName.isEmpty())
            displayName = file.name;
        QString displayVersion = header.value(QStringLiteral("version")).toString();
        if (displayVersion.isEmpty())
            displayVersion = file.name;

        const QString path = m_sourcesDir + QLatin1Char('/') + managedFileName();
        QFile existing(path);
        QString oldContent;
        if (existing.open(QIODevice::ReadOnly))
            oldContent = QString::fromUtf8(existing.readAll());
        const bool updated = oldContent.trimmed() != content.trimmed();
        if (updated) {
            QDir().mkpath(m_sourcesDir);
            QSaveFile output(path);
            if (!output.open(QIODevice::WriteOnly)) {
                fail(QStringLiteral("无法写入音源文件"));
                return;
            }
            output.write(content.toUtf8());
            if (!output.commit()) {
                fail(QStringLiteral("保存音源文件失败"));
                return;
            }
        }
        complete(updated, updated ? QStringLiteral("已更新落雪音源：%1 %2").arg(displayName, displayVersion).trimmed()
                                  : QStringLiteral("落雪音源已是最新版本：%1 %2").arg(displayName, displayVersion).trimmed());
    });
}

void LxSourceRepo::fail(const QString &message)
{
    qWarning() << "[lx-repo]" << message;
    m_busy = false;
    emit finished(false, false, m_manual ? QStringLiteral("落雪音源更新失败：%1").arg(message) : QString());
}

void LxSourceRepo::complete(bool updated, const QString &message)
{
    m_busy = false;
    emit finished(true, updated, m_manual ? message : QString());
}
