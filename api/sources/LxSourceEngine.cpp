#include "LxSourceEngine.h"

#include <QCryptographicHash>
#include <QDebug>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QThread>
#include <QTimer>
#include <QUrlQuery>

#include <utility>

namespace {

QString jsString(JSContext *ctx, JSValueConst value)
{
    const char *text = JS_ToCString(ctx, value);
    if (!text)
        return {};
    const QString result = QString::fromUtf8(text);
    JS_FreeCString(ctx, text);
    return result;
}

const char *const kLxPrelude = R"LX(
(function () {
  if (typeof globalThis.window === 'undefined') globalThis.window = globalThis;
  var lx = {
    EVENT_NAMES: { request: 'request', inited: 'inited', updateAlert: 'updateAlert' },
    version: '2.0.0',
    env: 'desktop',
    currentScriptInfo: JSON.parse(__lx_scriptInfo || '{}')
  };
  var requestHandler = null;
  var initedData = null;
  var done = false;
  var result = null;
  var timerSeq = 1;
  var timers = [];
  function errText(e) { return e && e.message ? String(e.message) : String(e); }
  function request(url, options, callback) {
    options = options || {};
    var payload = {};
    for (var k in options) {
      if (Object.prototype.hasOwnProperty.call(options, k) && k !== 'body' && k !== 'form' && k !== 'formData' && k !== 'headers') payload[k] = options[k];
    }
    payload.headers = {};
    if (options.headers) {
      for (var h in options.headers) {
        if (Object.prototype.hasOwnProperty.call(options.headers, h)) payload.headers[h] = options.headers[h];
      }
    }
    if (options.body !== undefined && options.body !== null) {
      payload.body = typeof options.body === 'string' ? options.body : JSON.stringify(options.body);
    }
    if (options.form) {
      payload.form = {};
      for (var f in options.form) {
        if (Object.prototype.hasOwnProperty.call(options.form, f)) payload.form[f] = String(options.form[f]);
      }
    }
    var res;
    try {
      res = JSON.parse(__lx_http(String(url), JSON.stringify(payload)));
    } catch (e) {
      res = { ok: false, error: errText(e) };
    }
    if (!callback) return function () {};
    var err = null, resp = null, body = null;
    if (!res.ok) {
      err = new Error(res.error || 'request failed');
      err.code = res.code || 'NETWORK_ERROR';
    } else {
      var raw = typeof res.raw === 'string' ? res.raw : '';
      var parsed = raw;
      if (raw) { try { parsed = JSON.parse(raw); } catch (e2) {} }
      body = parsed;
      resp = {
        statusCode: res.statusCode,
        statusMessage: res.statusMessage || '',
        headers: res.headers || {},
        bytes: raw.length,
        raw: raw,
        body: body
      };
    }
    try { callback.call(null, err, resp, body); } catch (e3) { __lx_log('callback error: ' + errText(e3)); }
    return function () {};
  }
  lx.request = request;
  lx.on = function (name, handler) {
    if (name === lx.EVENT_NAMES.request) requestHandler = handler;
    return Promise.resolve();
  };
  lx.send = function (name, data) {
    if (name === lx.EVENT_NAMES.inited) initedData = data;
    return Promise.resolve();
  };
  lx.utils = {
    crypto: {
      md5: function (str) { return __lx_md5(String(str)); }
    }
  };
  globalThis.lx = lx;
  globalThis.setTimeout = function (fn, ms) {
    var id = timerSeq++;
    timers.push({ id: id, fn: fn, at: Date.now() + (Number(ms) || 0) });
    return id;
  };
  globalThis.clearTimeout = function (id) {
    for (var i = 0; i < timers.length; i++) {
      if (timers[i].id === id) { timers.splice(i, 1); break; }
    }
  };
  globalThis.console = { log: function () {}, info: function () {}, warn: function () {}, error: function () {}, debug: function () {} };
  globalThis.__lx_state_json = function () {
    return JSON.stringify({ inited: initedData, hasRequestHandler: typeof requestHandler === 'function' });
  };
  globalThis.__lx_dispatch_json = function (text) {
    done = false; result = null;
    if (typeof requestHandler !== 'function') {
      done = true; result = { ok: false, error: 'source script did not register request handler' };
      return Promise.resolve(result);
    }
    var event;
    try { event = JSON.parse(text); } catch (e) { done = true; result = { ok: false, error: 'bad event' }; return Promise.resolve(result); }
    var task;
    try { task = requestHandler(event); } catch (e2) { done = true; result = { ok: false, error: errText(e2) }; return Promise.resolve(result); }
    return Promise.resolve(task).then(function (value) {
      if (!done) { done = true; result = { ok: true, value: (value === undefined ? null : value) }; }
      return result;
    }, function (e3) {
      if (!done) { done = true; result = { ok: false, error: errText(e3) }; }
      return result;
    });
  };
  globalThis.__lx_done = function () { return done; };
  globalThis.__lx_result_json = function () { return JSON.stringify(result); };
  globalThis.__lx_fire_timers = function () {
    var now = Date.now(), due = [], rest = [];
    for (var i = 0; i < timers.length; i++) {
      if (timers[i].at <= now) due.push(timers[i]); else rest.push(timers[i]);
    }
    timers = rest;
    for (var j = 0; j < due.length; j++) {
      try { if (typeof due[j].fn === 'function') due[j].fn(); } catch (e) { __lx_log('timer error: ' + errText(e)); }
    }
    return due.length > 0;
  };
  globalThis.__lx_has_timers = function () { return timers.length > 0; };
})();
)LX";

} // namespace

LxSourceEngine::LxSourceEngine(QNetworkAccessManager *network, QString filePath)
    : m_network(network), m_filePath(std::move(filePath))
{
}

LxSourceEngine::~LxSourceEngine()
{
    dispose();
}

void LxSourceEngine::dispose()
{
    if (m_context) {
        JS_FreeContext(m_context);
        m_context = nullptr;
    }
    if (m_runtime) {
        JS_FreeRuntime(m_runtime);
        m_runtime = nullptr;
    }
    m_loaded = false;
    m_inited.clear();
}

bool LxSourceEngine::load(const QByteArray &script, const QVariantMap &scriptInfo, QString *error)
{
    dispose();
    m_runtime = JS_NewRuntime();
    if (!m_runtime) {
        if (error)
            *error = QStringLiteral("QuickJS runtime creation failed");
        return false;
    }
    JS_SetMemoryLimit(m_runtime, 256 * 1024 * 1024);
    JS_SetMaxStackSize(m_runtime, 2 * 1024 * 1024);
    m_context = JS_NewContext(m_runtime);
    if (!m_context) {
        dispose();
        if (error)
            *error = QStringLiteral("QuickJS context creation failed");
        return false;
    }
    JS_SetContextOpaque(m_context, this);

    JSValue global = JS_GetGlobalObject(m_context);
    auto install = [this, global](const char *name, JSCFunction *fn, int length) {
        JS_SetPropertyStr(m_context, global, name, JS_NewCFunction(m_context, fn, name, length));
    };
    install("__lx_http", nativeHttp, 2);
    install("__lx_md5", nativeMd5, 1);
    install("__lx_log", nativeLog, 1);
    const QByteArray infoJson = QJsonDocument(QJsonObject::fromVariantMap(scriptInfo)).toJson(QJsonDocument::Compact);
    JS_SetPropertyStr(m_context, global, "__lx_scriptInfo",
                      JS_NewStringLen(m_context, infoJson.constData(), size_t(infoJson.size())));
    JS_FreeValue(m_context, global);

    const QByteArray prelude(kLxPrelude);
    JSValue preludeValue = JS_Eval(m_context, prelude.constData(), size_t(prelude.size()),
                                   "<lx-prelude>", JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(preludeValue)) {
        if (error)
            *error = takeException();
        JS_FreeValue(m_context, preludeValue);
        dispose();
        return false;
    }
    JS_FreeValue(m_context, preludeValue);

    const QByteArray fileName = QFileInfo(m_filePath).fileName().toUtf8();
    JSValue evaluated = JS_Eval(m_context, script.constData(), size_t(script.size()),
                                fileName.constData(), JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(evaluated)) {
        const QString message = takeException();
        if (error)
            *error = message;
        JS_FreeValue(m_context, evaluated);
        dispose();
        return false;
    }
    JS_FreeValue(m_context, evaluated);

    drainJobs();

    bool stateOk = false;
    const QJsonObject state = callJson("__lx_state_json", QString(), &stateOk);
    const QJsonValue inited = state.value(QStringLiteral("inited"));
    if (!stateOk || !inited.isObject() || !state.value(QStringLiteral("hasRequestHandler")).toBool(false)) {
        if (error)
            *error = QStringLiteral("脚本未按落雪音乐 API 完成初始化");
        dispose();
        return false;
    }
    const QJsonObject initedObject = inited.toObject();
    const QJsonObject sources = initedObject.value(QStringLiteral("sources")).toObject();
    if (sources.isEmpty()) {
        if (error)
            *error = QStringLiteral("脚本未声明任何音源");
        dispose();
        return false;
    }
    m_inited = initedObject.toVariantMap();
    m_loaded = true;
    return true;
}

QStringList LxSourceEngine::supportedSources() const
{
    return m_inited.value(QStringLiteral("sources")).toMap().keys();
}

bool LxSourceEngine::hasSource(const QString &source) const
{
    return m_inited.value(QStringLiteral("sources")).toMap().contains(source);
}

bool LxSourceEngine::fetchMusicUrl(const QString &source, const QString &quality,
                                   const QVariantMap &musicInfo, QString *url, QString *message)
{
    if (!m_loaded || !m_context) {
        if (message)
            *message = QStringLiteral("落雪音源尚未加载");
        return false;
    }

    QJsonObject info;
    info.insert(QStringLiteral("type"), quality);
    info.insert(QStringLiteral("musicInfo"), QJsonObject::fromVariantMap(musicInfo));
    QJsonObject event;
    event.insert(QStringLiteral("source"), source);
    event.insert(QStringLiteral("action"), QStringLiteral("musicUrl"));
    event.insert(QStringLiteral("info"), info);
    const QString eventJson = QString::fromUtf8(QJsonDocument(event).toJson(QJsonDocument::Compact));

    callJson("__lx_dispatch_json", eventJson);

    QElapsedTimer timer;
    timer.start();
    bool settled = false;
    while (timer.elapsed() < 30000) {
        drainJobs();
        if (callBool("__lx_done")) {
            settled = true;
            break;
        }
        if (callBool("__lx_fire_timers"))
            continue;
        if (!callBool("__lx_has_timers")) {
            if (timer.elapsed() > 500)
                break;
            QThread::msleep(5);
        } else {
            QThread::msleep(10);
        }
    }

    if (!settled) {
        if (message)
            *message = QStringLiteral("落雪音源响应超时");
        return false;
    }

    bool resultOk = false;
    const QJsonObject result = callJson("__lx_result_json", QString(), &resultOk);
    if (!resultOk) {
        if (message)
            *message = QStringLiteral("落雪音源返回格式无效");
        return false;
    }
    if (!result.value(QStringLiteral("ok")).toBool(false)) {
        if (message)
            *message = result.value(QStringLiteral("error")).toString(QStringLiteral("落雪音源获取播放地址失败"));
        return false;
    }

    const QJsonValue value = result.value(QStringLiteral("value"));
    QString resolved;
    if (value.isString())
        resolved = value.toString();
    else if (value.isObject())
        resolved = value.toObject().value(QStringLiteral("url")).toString();
    resolved = resolved.trimmed();
    if (resolved.isEmpty()) {
        if (message)
            *message = QStringLiteral("落雪音源未返回播放地址");
        return false;
    }
    if (url)
        *url = resolved;
    return true;
}

QJsonObject LxSourceEngine::callJson(const char *function, const QString &argument, bool *ok)
{
    if (ok)
        *ok = false;
    if (!m_context)
        return {};
    JSValue global = JS_GetGlobalObject(m_context);
    JSValue fn = JS_GetPropertyStr(m_context, global, function);
    JS_FreeValue(m_context, global);
    if (!JS_IsFunction(m_context, fn)) {
        JS_FreeValue(m_context, fn);
        return {};
    }

    JSValue result;
    if (argument.isNull()) {
        result = JS_Call(m_context, fn, JS_UNDEFINED, 0, nullptr);
    } else {
        const QByteArray utf8 = argument.toUtf8();
        JSValue arg = JS_NewStringLen(m_context, utf8.constData(), size_t(utf8.size()));
        JSValueConst args[1] = {arg};
        result = JS_Call(m_context, fn, JS_UNDEFINED, 1, args);
        JS_FreeValue(m_context, arg);
    }
    JS_FreeValue(m_context, fn);

    if (JS_IsException(result)) {
        qWarning() << "[lx-source]" << function << takeException();
        JS_FreeValue(m_context, result);
        return {};
    }
    const QString text = jsString(m_context, result);
    JS_FreeValue(m_context, result);
    if (ok)
        *ok = true;
    if (text.isEmpty())
        return {};
    const QJsonDocument doc = QJsonDocument::fromJson(text.toUtf8());
    return doc.isObject() ? doc.object() : QJsonObject();
}

bool LxSourceEngine::callBool(const char *function)
{
    if (!m_context)
        return false;
    JSValue global = JS_GetGlobalObject(m_context);
    JSValue fn = JS_GetPropertyStr(m_context, global, function);
    JS_FreeValue(m_context, global);
    if (!JS_IsFunction(m_context, fn)) {
        JS_FreeValue(m_context, fn);
        return false;
    }
    JSValue result = JS_Call(m_context, fn, JS_UNDEFINED, 0, nullptr);
    JS_FreeValue(m_context, fn);
    bool value = false;
    if (JS_IsException(result))
        takeException();
    else
        value = JS_ToBool(m_context, result) > 0;
    JS_FreeValue(m_context, result);
    return value;
}

void LxSourceEngine::drainJobs()
{
    if (!m_runtime)
        return;
    JSContext *context = nullptr;
    for (int guard = 0; guard < 100000; ++guard) {
        const int status = JS_ExecutePendingJob(m_runtime, &context);
        if (status > 0)
            continue;
        if (status < 0)
            qWarning() << "[lx-source] async job failed:" << takeException();
        break;
    }
}

QString LxSourceEngine::takeException()
{
    if (!m_context)
        return {};
    JSValue exception = JS_GetException(m_context);
    QString text = jsString(m_context, exception);
    if (text.isEmpty() && JS_IsObject(exception)) {
        JSValue message = JS_GetPropertyStr(m_context, exception, "message");
        text = jsString(m_context, message);
        JS_FreeValue(m_context, message);
    }
    JS_FreeValue(m_context, exception);
    return text.isEmpty() ? QStringLiteral("unknown script error") : text;
}

JSValue LxSourceEngine::nativeHttp(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    Q_UNUSED(this_val)
    auto *self = static_cast<LxSourceEngine *>(JS_GetContextOpaque(ctx));
    if (!self || argc < 1)
        return JS_UNDEFINED;
    const QString url = jsString(ctx, argv[0]);
    QJsonObject options;
    if (argc > 1) {
        const QString raw = jsString(ctx, argv[1]);
        if (!raw.isEmpty())
            options = QJsonDocument::fromJson(raw.toUtf8()).object();
    }
    const QByteArray result = self->performHttp(url, options).toUtf8();
    return JS_NewStringLen(ctx, result.constData(), size_t(result.size()));
}

JSValue LxSourceEngine::nativeMd5(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    Q_UNUSED(this_val)
    if (argc < 1)
        return JS_UNDEFINED;
    const QByteArray data = jsString(ctx, argv[0]).toUtf8();
    const QByteArray digest = QCryptographicHash::hash(data, QCryptographicHash::Md5).toHex();
    return JS_NewStringLen(ctx, digest.constData(), size_t(digest.size()));
}

JSValue LxSourceEngine::nativeLog(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    Q_UNUSED(this_val)
    QStringList parts;
    for (int i = 0; i < argc; ++i)
        parts << jsString(ctx, argv[i]);
    qWarning() << "[lx-source]" << parts.join(QLatin1Char(' '));
    return JS_UNDEFINED;
}

QString LxSourceEngine::performHttp(const QString &url, const QJsonObject &options)
{
    auto encode = [](bool ok, int statusCode, const QString &statusMessage,
                     const QJsonObject &headers, const QString &raw, const QString &error) {
        QJsonObject out;
        out.insert(QStringLiteral("ok"), ok);
        out.insert(QStringLiteral("statusCode"), statusCode);
        out.insert(QStringLiteral("statusMessage"), statusMessage);
        out.insert(QStringLiteral("headers"), headers);
        out.insert(QStringLiteral("raw"), raw);
        if (!error.isEmpty())
            out.insert(QStringLiteral("error"), error);
        return QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact));
    };

    if (!m_network)
        return encode(false, 0, {}, {}, {}, QStringLiteral("network unavailable"));
    const QUrl requestUrl(url);
    const QString scheme = requestUrl.scheme().toLower();
    if (!requestUrl.isValid() || (scheme != QLatin1String("http") && scheme != QLatin1String("https")))
        return encode(false, 0, {}, {}, {}, QStringLiteral("invalid url"));

    QNetworkRequest request(requestUrl);
    request.setRawHeader("User-Agent", "lx-music");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    bool hasContentType = false;
    const QJsonObject headers = options.value(QStringLiteral("headers")).toObject();
    for (auto it = headers.begin(); it != headers.end(); ++it) {
        request.setRawHeader(it.key().toUtf8(), it.value().toString().toUtf8());
        if (it.key().compare(QStringLiteral("content-type"), Qt::CaseInsensitive) == 0)
            hasContentType = true;
    }

    int timeout = 15000;
    const QJsonValue timeoutValue = options.value(QStringLiteral("timeout"));
    if (timeoutValue.isDouble())
        timeout = timeoutValue.toInt(timeout);
    timeout = qBound(1000, timeout, 60000);
    request.setTransferTimeout(timeout);

    const QByteArray method = options.value(QStringLiteral("method")).toString(QStringLiteral("GET"))
                                  .trimmed().toUpper().toUtf8();
    QByteArray payload;
    if (options.contains(QStringLiteral("form"))) {
        QUrlQuery query;
        const QJsonObject form = options.value(QStringLiteral("form")).toObject();
        for (auto it = form.begin(); it != form.end(); ++it)
            query.addQueryItem(it.key(), it.value().toVariant().toString());
        payload = query.toString(QUrl::FullyEncoded).toUtf8();
        if (!hasContentType)
            request.setHeader(QNetworkRequest::ContentTypeHeader,
                              QStringLiteral("application/x-www-form-urlencoded"));
    } else if (options.contains(QStringLiteral("body"))) {
        const QJsonValue body = options.value(QStringLiteral("body"));
        if (body.isString()) {
            payload = body.toString().toUtf8();
        } else if (body.isObject()) {
            payload = QJsonDocument(body.toObject()).toJson(QJsonDocument::Compact);
            if (!hasContentType)
                request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        } else if (body.isArray()) {
            payload = QJsonDocument(body.toArray()).toJson(QJsonDocument::Compact);
            if (!hasContentType)
                request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        }
    }

    QNetworkReply *reply = nullptr;
    if (method == "POST")
        reply = m_network->post(request, payload);
    else if (method == "GET" || method.isEmpty())
        reply = m_network->get(request);
    else
        reply = m_network->sendCustomRequest(request, method, payload);
    if (!reply)
        return encode(false, 0, {}, {}, {}, QStringLiteral("request failed"));

    bool timedOut = false;
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(&timer, &QTimer::timeout, &loop, [&]() {
        timedOut = true;
        reply->abort();
        loop.quit();
    });
    timer.start(timeout);
    if (!reply->isFinished())
        loop.exec(QEventLoop::ExcludeUserInputEvents);
    timer.stop();

    const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString statusMessage = reply->attribute(QNetworkRequest::HttpReasonPhraseAttribute).toString();
    QJsonObject responseHeaders;
    for (const auto &pair : reply->rawHeaderPairs())
        responseHeaders.insert(QString::fromLatin1(pair.first).toLower(), QString::fromLatin1(pair.second));
    const QByteArray data = reply->readAll();
    const QString errorText = reply->errorString();
    reply->deleteLater();

    if (statusCode <= 0) {
        return encode(false, 0, {}, {}, {},
                      timedOut ? QStringLiteral("请求超时")
                               : (errorText.isEmpty() ? QStringLiteral("请求失败") : errorText));
    }
    if (data.size() > 8 * 1024 * 1024)
        return encode(false, statusCode, statusMessage, {}, {}, QStringLiteral("响应过大"));
    return encode(true, statusCode, statusMessage, responseHeaders, QString::fromUtf8(data), {});
}
