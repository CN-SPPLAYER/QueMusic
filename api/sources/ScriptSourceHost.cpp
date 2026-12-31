// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 QueMusic Contributors

#include "ScriptSourceHost.h"

#include "ApiActions.h"
#include "LxSourceEngine.h"

#include <QCryptographicHash>
#include <QDebug>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJSEngine>
#include <QJSValue>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QSet>

#include <utility>

class ScriptHttp : public QObject
{
    Q_OBJECT
public:
    explicit ScriptHttp(QNetworkAccessManager *nam, QObject *parent = nullptr)
        : QObject(parent), m_nam(nam) {}

    Q_INVOKABLE QString get(const QString &url, const QVariantMap &headers = {})
    {
        return QString::fromUtf8(fetch(url, headers));
    }

    Q_INVOKABLE QVariant getJson(const QString &url, const QVariantMap &headers = {})
    {
        const QJsonDocument doc = QJsonDocument::fromJson(fetch(url, headers));
        return doc.isArray() ? doc.toVariant() : QVariant(doc.object().toVariantMap());
    }

    Q_INVOKABLE QString post(const QString &url, const QString &body,
                             const QVariantMap &headers = {})
    {
        return QString::fromUtf8(fetch(url, headers, body.toUtf8()));
    }

    Q_INVOKABLE QVariant postJson(const QString &url, const QString &body,
                                  const QVariantMap &headers = {})
    {
        const QJsonDocument doc = QJsonDocument::fromJson(fetch(url, headers, body.toUtf8()));
        return doc.isArray() ? doc.toVariant() : QVariant(doc.object().toVariantMap());
    }

private:
    QByteArray fetch(const QString &url, const QVariantMap &headers,
                     const QByteArray &payload = {})
    {
        QNetworkRequest request{QUrl(url)};
        request.setTransferTimeout(5000);
        request.setRawHeader("User-Agent", "QueMusic/1.0");
        if (!payload.isEmpty())
            request.setHeader(QNetworkRequest::ContentTypeHeader, "application/json");
        for (auto it = headers.cbegin(); it != headers.cend(); ++it)
            request.setRawHeader(it.key().toUtf8(), it.value().toString().toUtf8());

        QNetworkReply *reply = payload.isEmpty() ? m_nam->get(request)
                                                 : m_nam->post(request, payload);
        QEventLoop loop;
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        if (!reply->isFinished())
            loop.exec(QEventLoop::ExcludeUserInputEvents);
        const QByteArray response = reply->readAll();
        reply->deleteLater();
        return response;
    }

    QNetworkAccessManager *m_nam;
};

namespace {

QVariantMap parseLxHeader(const QString &script)
{
    QVariantMap info;
    const QRegularExpression commentRe(QStringLiteral("^\\s*/\\*([\\s\\S]*?)\\*/"));
    const QRegularExpressionMatch comment = commentRe.match(script);
    if (!comment.hasMatch())
        return info;
    const QRegularExpression fieldRe(QStringLiteral("^\\s*\\*?\\s*@(\\w+)\\s+(.+?)\\s*$"));
    const QStringList lines = comment.captured(1).split(QLatin1Char('\n'));
    for (const QString &line : lines) {
        const QRegularExpressionMatch field = fieldRe.match(line);
        if (!field.hasMatch())
            continue;
        const QString key = field.captured(1).toLower();
        if (key != QLatin1String("name") && key != QLatin1String("description")
            && key != QLatin1String("version") && key != QLatin1String("author")
            && key != QLatin1String("homepage"))
            continue;
        if (!info.contains(key))
            info.insert(key, field.captured(2).trimmed());
    }
    return info;
}

bool looksLikeLxScript(const QString &script)
{
    if (script.contains(QLatin1String("EVENT_NAMES")) && script.contains(QLatin1String("inited"))) {
        if (script.contains(QLatin1String("globalThis.lx")) || script.contains(QLatin1String("globalThis['lx']"))
            || script.contains(QLatin1String("globalThis[\"lx\"]")) || script.contains(QLatin1String("window.lx"))
            || script.contains(QLatin1String("lx =")) || script.contains(QLatin1String("lx=")))
            return true;
    }
    if (script.contains(QLatin1String("globalThis")) && !script.contains(QLatin1String("var meta"))
        && !script.contains(QLatin1String("meta =")))
        return parseLxHeader(script).contains(QStringLiteral("name"));
    return false;
}

QString lxSourceForPlatform(int platform)
{
    if (platform == ApiSource::Kugou)
        return QStringLiteral("kg");
    if (platform == ApiSource::Netease)
        return QStringLiteral("wy");
    if (platform == ApiSource::QQMusic)
        return QStringLiteral("tx");
    return {};
}

// 稳定 source id：基于 meta.id（缺省为文件名）的 SHA-1，跨重启不变，
// 避免插件排序变化导致用户配置里的 songSource 指向别的插件。
int stablePluginId(const QString &key, QSet<int> &used)
{
    const QByteArray digest = QCryptographicHash::hash(key.toUtf8(), QCryptographicHash::Sha1);
    quint32 value = 0;
    for (int i = 0; i < 4; ++i)
        value = (value << 8) | quint32(uchar(digest.at(i)));

    constexpr int kRange = 60000;
    int id = ApiSource::PluginBase + int(value % kRange);
    while (used.contains(id))
        id = ApiSource::PluginBase + ((id - ApiSource::PluginBase + 1) % kRange);
    used.insert(id);
    return id;
}

QString jsText(const QJSValue &value)
{
    return value.isUndefined() || value.isNull() ? QString() : value.toString();
}

QStringList functionCandidates(const QString &action)
{
    if (action == ApiAction::SearchSongs)
        return {"searchSongs", "search"};
    if (action == ApiAction::SearchLyrics)
        return {"searchLyrics", "search"};
    if (action == ApiAction::MusicInfo)
        return {"getMusicInfo", "musicUrl"};
    if (action == ApiAction::LyricInfo)
        return {"getLyricInfo", "lyrics"};
    if (action == ApiAction::PlaylistMenu)
        return {"getPlaylistMenu", "playlistMenu"};
    if (action == ApiAction::MusicPlaylists || action == ApiAction::CategoryPlaylists)
        return {"getMusicPlaylists", "playlists"};
    if (action == ApiAction::PlaylistSongs)
        return {"getPlaylistSongs", "playlistSongs"};
    if (action == ApiAction::Comments)
        return {"getComments", "comments"};
    if (action == ApiAction::RecommendSongs || action == ApiAction::NewSongs)
        return {"getNewSongs", "newSongs"};
    if (action == ApiAction::AllToplist)
        return {"getAllToplist", "toplists"};
    if (action == ApiAction::MusicToplist)
        return {"getMusicToplist", "toplistSongs"};
    if (action == ApiAction::HotPlaylistMenu)
        return {"getHotPlaylistMenu", "hotPlaylistMenu"};
    if (action == ApiAction::HotPlaylists)
        return {"getHotPlaylists", "hotPlaylists"};
    if (action == ApiAction::SingerSongs)
        return {"getSingerSongs", "singerSongs"};
    return {action};
}

QVariantMap shapeMusicInfo(QVariantMap detail, const QVariantMap &args)
{
    QString url = detail.value("url").toString();
    if (url.isEmpty())
        url = detail.value("backup_url").toString();

    detail.insert("url", url);
    if (detail.value("backup_url").toString().isEmpty())
        detail.insert("backup_url", url);
    detail.insert("hash", args.value(ApiArg::Hash));
    detail.insert("type", args.value(ApiArg::Type));
    if (url.isEmpty())
        detail.insert("url_unavailable", true);
    return detail;
}

QVariant shapeResult(const QString &action, const QVariant &raw, int source,
                     const QVariantMap &args)
{
    if (action == ApiAction::MusicInfo) {
        QVariantMap detail;
        if (raw.typeId() == QMetaType::QString)
            detail.insert("url", raw.toString());
        else
            detail = raw.toMap();
        return shapeMusicInfo(detail, args);
    }

    if (action == ApiAction::LyricInfo) {
        QVariantMap payload;
        if (raw.typeId() == QMetaType::QVariantMap || raw.typeId() == QMetaType::QVariantHash) {
            payload = raw.toMap();
        } else if (raw.typeId() == QMetaType::QVariantList) {
            payload.insert("info", raw.toList());
        }
        if (!payload.contains("info"))
            payload.insert("info", QVariantList());
        if (!payload.contains("translate"))
            payload.insert("translate", QVariantList());
        payload.insert("hash", args.value(ApiArg::Hash));
        return payload;
    }

    if (ApiAction::isListAction(action)) {
        QVariantMap payload;
        if (raw.typeId() == QMetaType::QVariantList) {
            payload.insert("info", raw.toList());
        } else {
            const QVariantMap map = raw.toMap();
            if (map.contains("error")) {
                // 插件用返回值表示失败：保留 error，不要把它当成一条数据。
                payload = map;
                if (!payload.contains("info"))
                    payload.insert("info", QVariantList());
            } else if (map.contains("info")) {
                payload = map;
            } else if (map.isEmpty()) {
                payload.insert("info", QVariantList());
            } else {
                payload.insert("info", QVariantList{map});
            }
        }

        // 与旧行为一致：插件条目自带 source，便于收藏 / 混合列表判断来源。
        QVariantList items = payload.value("info").toList();
        for (QVariant &item : items) {
            QVariantMap map = item.toMap();
            map.insert("source", source);
            item = map;
        }
        payload.insert("info", items);

        if (action == ApiAction::Comments
            && !payload.contains("hasMore")) {
            payload.insert("hasMore", false);
        }
        return payload;
    }

    return raw;
}

} // namespace

ScriptSourceWorker::~ScriptSourceWorker()
{
    for (Entry *entry : std::as_const(m_entries)) {
        delete entry->js;
        delete entry->lx;
    }
    qDeleteAll(m_entries);
}

QNetworkAccessManager *ScriptSourceWorker::network()
{
    if (!m_nam)
        m_nam = new QNetworkAccessManager(this);
    return m_nam;
}

ScriptSourceWorker::Entry *ScriptSourceWorker::find(int id) const
{
    for (Entry *entry : m_entries) {
        if (entry->id == id)
            return entry;
    }
    return nullptr;
}

void ScriptSourceWorker::reload(const QString &dir)
{
    if (m_inCall || m_reloading) {
        // fetch() 的嵌套事件循环会重入这里：此刻删 QJSEngine 等于释放正在执行的栈
        m_reloadPending = true;
        m_reloadDir = dir;
        return;
    }
    reloadNow(dir);
    if (m_reloadPending || !m_pending.isEmpty()) {
        m_inCall = true;
        drain();
    }
}

void ScriptSourceWorker::reloadNow(const QString &dir)
{
    m_reloading = true;
    for (Entry *entry : std::as_const(m_entries)) {
        delete entry->js;
        delete entry->lx;
    }
    qDeleteAll(m_entries);
    m_entries.clear();

    QVariantList list;
    QSet<int> usedIds;
    const QDir root(dir);
    const QStringList files = root.entryList({"*.js"}, QDir::Files, QDir::Name);
    for (const QString &file : files) {
        QFile script(root.filePath(file));
        if (!script.open(QIODevice::ReadOnly))
            continue;
        const QString scriptText = QString::fromUtf8(script.readAll());

        if (looksLikeLxScript(scriptText)) {
            const QVariantMap header = parseLxHeader(scriptText);
            QString name = header.value(QStringLiteral("name")).toString();
            if (name.isEmpty())
                name = QFileInfo(file).completeBaseName();
            auto *engine = new LxSourceEngine(network(), root.filePath(file));
            const QVariantMap scriptInfo{
                {QStringLiteral("name"), name},
                {QStringLiteral("description"), header.value(QStringLiteral("description"))},
                {QStringLiteral("version"), header.value(QStringLiteral("version"))},
                {QStringLiteral("author"), header.value(QStringLiteral("author"))},
                {QStringLiteral("homepage"), header.value(QStringLiteral("homepage"))},
                {QStringLiteral("rawScript"), scriptText},
            };
            QString error;
            if (!engine->load(scriptText.toUtf8(), scriptInfo, &error)) {
                qWarning() << "[sources] 落雪音源加载失败:" << file << error;
                delete engine;
                continue;
            }
            auto *entry = new Entry;
            entry->lx = engine;
            entry->file = file;
            entry->id = stablePluginId(QStringLiteral("lx:") + name, usedIds);
            entry->name = name;
            m_entries << entry;
            list << QVariantMap{
                {QStringLiteral("id"), entry->id},
                {QStringLiteral("name"), name},
                {QStringLiteral("file"), file},
                {QStringLiteral("plugin"), true},
                {QStringLiteral("lx"), true},
                {QStringLiteral("version"), header.value(QStringLiteral("version"))},
                {QStringLiteral("author"), header.value(QStringLiteral("author"))},
                {QStringLiteral("description"), header.value(QStringLiteral("description"))},
                {QStringLiteral("capabilities"), QStringList{QStringLiteral("url")}},
                {QStringLiteral("sources"), engine->supportedSources()},
            };
            continue;
        }

        auto *js = new QJSEngine;
        js->installExtensions(QJSEngine::ConsoleExtension);
        auto *http = new ScriptHttp(network(), js);
        js->globalObject().setProperty("http", js->newQObject(http));

        const QJSValue evaluated = js->evaluate(scriptText, root.filePath(file));
        if (evaluated.isError()) {
            qWarning() << "[sources] 插件加载失败:" << file << evaluated.toString();
            delete js;
            continue;
        }

        const QJSValue meta = js->globalObject().property("meta");
        QString name = jsText(meta.property("name"));
        if (name.isEmpty())
            name = QFileInfo(file).completeBaseName();

        QString identity = jsText(meta.property("id"));
        if (identity.isEmpty())
            identity = QFileInfo(file).completeBaseName();

        auto *entry = new Entry;
        entry->js = js;
        entry->file = file;
        entry->id = stablePluginId(identity, usedIds);
        entry->name = name;

        QStringList capabilities;
        const QJSValue caps = meta.property("capabilities");
        const int capCount = caps.property("length").toInt();
        for (int i = 0; i < capCount; ++i) {
            const QString capability = jsText(caps.property(i));
            if (!capability.isEmpty())
                capabilities << capability;
        }

        const QJSValue versionValue = meta.property("version");
        const QVariant version = versionValue.isUndefined() || versionValue.isNull()
                                     ? QVariant()
                                     : versionValue.toVariant();

        m_entries << entry;
        list << QVariantMap{
            {"id", entry->id},
            {"name", entry->name},
            {"file", file},
            {"plugin", true},
            {"version", version},
            {"author", jsText(meta.property("author"))},
            {"description",
             jsText(meta.property("description"))},
            {"capabilities", capabilities},
        };
    }
    m_reloading = false;
    emit plugins(list);
}

void ScriptSourceWorker::call(int source, const QString &action, const QVariantMap &args)
{
    if (m_inCall || m_reloading) {
        m_pending.append(PendingCall{source, action, args});
        return;
    }
    m_inCall = true;
    callNow(source, action, args);
    drain();
}

void ScriptSourceWorker::drain()
{
    if (m_reloadPending) {
        m_reloadPending = false;
        reloadNow(m_reloadDir);
    }
    while (!m_pending.isEmpty()) {
        const PendingCall next = m_pending.takeFirst();
        callNow(next.source, next.action, next.args);
    }
    m_inCall = false;
}

void ScriptSourceWorker::callNow(int source, const QString &action, const QVariantMap &args)
{
    Entry *entry = find(source);
    if (!entry) {
        emit result(action, QVariantMap{
            {"error", -1},
            {"message", "plugin not found"}
        }, source);
        return;
    }

    if (entry->lx) {
        if (action != ApiAction::MusicInfo) {
            emit result(action, QVariantMap{
                {QStringLiteral("error"), -3},
                {QStringLiteral("message"), QStringLiteral("落雪音源仅支持获取播放地址")}
            }, source);
            return;
        }
        const QString hash = args.value(ApiArg::Hash).toString();
        const QVariant platform = args.value(QStringLiteral("platform"));
        const int platformId = platform.isValid() ? platform.toInt() : -1;
        const QString lxSource = lxSourceForPlatform(platformId);
        if (lxSource.isEmpty() || !entry->lx->hasSource(lxSource)) {
            QString reason = QStringLiteral("插件未声明该来源平台");
            if (lxSource.isEmpty()) {
                reason = platformId < 0
                    ? QStringLiteral("缺少来源平台信息")
                    : QStringLiteral("该来源平台不支持通过音源插件换源");
            }
            emit result(action, QVariantMap{
                {QStringLiteral("error"), -2},
                {QStringLiteral("message"), reason},
                {ApiArg::Hash, hash},
                {ApiArg::Type, args.value(ApiArg::Type)}
            }, source);
            return;
        }
        const QVariant qualityValue = args.value(QStringLiteral("quality"));
        const int quality = qualityValue.isValid() ? qualityValue.toInt() : 2;
        const QString lxQuality = quality <= 0 ? QStringLiteral("128k")
                                 : quality == 1 ? QStringLiteral("320k")
                                 : quality == 2 ? QStringLiteral("flac")
                                                : QStringLiteral("flac24bit");
        QVariantMap musicInfo;
        musicInfo.insert(QStringLiteral("songmid"), hash);
        musicInfo.insert(QStringLiteral("id"), hash);
        musicInfo.insert(QStringLiteral("hash"), hash);
        musicInfo.insert(QStringLiteral("name"), args.value(QStringLiteral("songName")).toString());
        musicInfo.insert(QStringLiteral("singer"), args.value(QStringLiteral("author_name")).toString());
        musicInfo.insert(QStringLiteral("albumName"), args.value(QStringLiteral("albumName")).toString());
        const int duration = args.value(QStringLiteral("timeLength")).toInt();
        musicInfo.insert(QStringLiteral("interval"),
                         duration > 0 ? QStringLiteral("%1:%2")
                                            .arg(duration / 60, 2, 10, QLatin1Char('0'))
                                            .arg(duration % 60, 2, 10, QLatin1Char('0'))
                                      : QString());
        if (lxSource == QLatin1String("kg")) {
            musicInfo.insert(QStringLiteral("_types"),
                             QVariantMap{{lxQuality, QVariantMap{{QStringLiteral("hash"), hash}}}});
            musicInfo.insert(QStringLiteral("albumId"), QString());
        }
        QString url;
        QString message;
        if (entry->lx->fetchMusicUrl(lxSource, lxQuality, musicInfo, &url, &message)) {
            const QVariantMap raw{{QStringLiteral("url"), url}, {QStringLiteral("backup_url"), url}};
            emit result(action, shapeResult(action, raw, source, args), source);
        } else {
            emit result(action, QVariantMap{
                {QStringLiteral("error"), -2},
                {QStringLiteral("message"), message.isEmpty()
                                                ? QStringLiteral("落雪音源获取播放地址失败")
                                                : message},
                {ApiArg::Hash, hash},
                {ApiArg::Type, args.value(ApiArg::Type)}
            }, source);
        }
        return;
    }

    QJSValue callable;
    QString usedFunction;
    const QStringList candidates = functionCandidates(action);
    for (const QString &name : candidates) {
        const QJSValue candidate = entry->js->globalObject().property(name);
        if (candidate.isCallable()) {
            callable = candidate;
            usedFunction = name;
            break;
        }
    }

    if (!callable.isCallable()) {
        qWarning() << "[sources] 插件缺少函数:" << entry->file << action
                   << candidates.join(QLatin1Char('/'));
        emit result(action, QVariantMap{
            {"error", -3},
            {"message", QStringLiteral("缺少函数: ") + action}
        }, source);
        return;
    }

    const QJSValue returned = callable.call({entry->js->toScriptValue(args)});
    if (returned.isError()) {
        qWarning() << "[sources] 插件执行出错:" << entry->file << usedFunction
                   << returned.toString();
        emit result(action, QVariantMap{
            {"error", -2},
            {"message", returned.toString()}
        }, source);
        return;
    }

    emit result(action, shapeResult(action, returned.toVariant(), source, args), source);
}

ScriptSourceHost::ScriptSourceHost(QObject *parent)
    : MusicSource(ApiSource::PluginBase, parent)
{
    m_worker = new ScriptSourceWorker;
    m_worker->moveToThread(&m_thread);
    connect(m_worker, &ScriptSourceWorker::plugins, this, [this](const QVariantList &list) {
        m_plugins = list;
        emit pluginsChanged();
    });
    connect(m_worker, &ScriptSourceWorker::result, this,
            [this](const QString &action, const QVariant &data, int source) {
                deliver(action, data, source);
            });
    // QuickJS 的栈上限必须小于线程栈：默认线程栈只有 1MB，脚本死递归时会先触发
    // 原生栈溢出（C00000FD）而不是 QuickJS 的 RangeError，整个 daemon 直接崩溃。
    m_thread.setStackSize(4 * 1024 * 1024);
    m_thread.start();
}

ScriptSourceHost::~ScriptSourceHost()
{
    m_thread.quit();
    // 覆盖插件的 5s 传输超时：正常退出时 wait 会立刻返回，只有真卡死才走 terminate
    if (!m_thread.wait(6000)) {
        qWarning() << "[sources] 插件线程未退出，强制终止";
        m_thread.terminate();
        m_thread.wait(1000);
    }
    // worker 无 parent，线程停下后必须显式回收
    delete m_worker;
    m_worker = nullptr;
}

void ScriptSourceHost::setPluginDir(const QString &dir)
{
    m_dir = dir;
}

void ScriptSourceHost::reload()
{
    QMetaObject::invokeMethod(m_worker, "reload", Qt::QueuedConnection, Q_ARG(QString, m_dir));
}

void ScriptSourceHost::request(int sourceId, const QString &action, const QVariantMap &args)
{
    QMetaObject::invokeMethod(m_worker, "call", Qt::QueuedConnection,
                              Q_ARG(int, sourceId), Q_ARG(QString, action),
                              Q_ARG(QVariantMap, args));
}

#include "ScriptSourceHost.moc"
