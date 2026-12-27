#include "LxSourceEngine.h"

#include <QCryptographicHash>
#include <QDebug>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QList>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QThread>
#include <QTimer>
#include <QUrlQuery>
#include <QRandomGenerator>

#include <cryptopp/aes.h>
#include <cryptopp/filters.h>
#include <cryptopp/integer.h>
#include <cryptopp/modes.h>
#include <cryptopp/rsa.h>

#include <zlib.h>

#include <cstring>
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
  var httpSeq = 1;
  var httpCallbacks = Object.create(null);
  var httpCancelled = Object.create(null);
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
    if (options.formData && typeof options.formData === 'object') {
      payload.form = payload.form || {};
      for (var fd in options.formData) {
        if (Object.prototype.hasOwnProperty.call(options.formData, fd)) payload.form[fd] = String(options.formData[fd]);
      }
    }
    var id = httpSeq++;
    if (typeof callback === 'function') httpCallbacks[id] = callback;
    __lx_http_start(id, String(url), JSON.stringify(payload));
    return function () {
      httpCancelled[id] = true;
      delete httpCallbacks[id];
      __lx_http_cancel(id);
    };
  }
  globalThis.__lx_http_deliver = function (id, resJson) {
    var cb = httpCallbacks[id];
    delete httpCallbacks[id];
    if (!cb || httpCancelled[id]) return;
    var res;
    try { res = JSON.parse(resJson); } catch (e) { res = { ok: false, error: errText(e) }; }
    var err = null, resp = null, body = null;
    if (!res.ok) {
      err = new Error(res.error || 'request failed');
      err.code = res.code || 'NETWORK_ERROR';
    } else {
      var raw = typeof res.raw === 'string' ? res.raw : '';
      var parsed = raw;
      if (raw) { try { parsed = JSON.parse(raw); } catch (e2) { parsed = raw; } }
      body = parsed;
      var rawBuf = LxBuffer.from(raw, 'utf8');
      resp = {
        statusCode: res.statusCode,
        statusMessage: res.statusMessage || '',
        headers: res.headers || {},
        bytes: rawBuf.length,
        raw: rawBuf,
        body: body
      };
    }
    try { cb.call(lx, err, resp, body); } catch (e3) { __lx_log('callback error: ' + errText(e3)); }
  };
  lx.request = request;
  lx.on = function (name, handler) {
    if (name === lx.EVENT_NAMES.request) requestHandler = handler;
    return Promise.resolve();
  };
  lx.send = function (name, data) {
    if (name === lx.EVENT_NAMES.inited) initedData = data;
    return Promise.resolve();
  };
  var cancelledIds = Object.create(null);
  function lxThrowIfError(text) {
    if (typeof text === 'string' && text.charAt(0) === '!') throw new Error(text.slice(1));
    return text;
  }
  function lxHexOf(u8) {
    var out = '';
    for (var i = 0; i < u8.length; i++) {
      var h = (u8[i] & 0xff).toString(16);
      out += h.length === 1 ? '0' + h : h;
    }
    return out;
  }
  function lxBytesFromHex(hex) {
    var text = String(hex || '');
    var n = text.length >> 1;
    var out = new LxBuffer(n);
    for (var i = 0; i < n; i++) out[i] = parseInt(text.slice(i * 2, i * 2 + 2), 16) || 0;
    return out;
  }
  var lxBufProto = Object.create(Uint8Array.prototype);
  lxBufProto.toString = function (encoding, start, end) {
    if (start !== undefined || end !== undefined) {
      var view = Uint8Array.prototype.subarray.call(this, start || 0, end === undefined ? this.length : end);
      return __lx_buf_to_string(lxHexOf(view), encoding ? String(encoding) : 'utf8');
    }
    return __lx_buf_to_string(lxHexOf(this), encoding ? String(encoding) : 'utf8');
  };
  lxBufProto.slice = function (start, end) {
    return lxBytesFromHex(lxHexOf(Uint8Array.prototype.subarray.call(this, start, end)));
  };
  lxBufProto.subarray = function (start, end) {
    return lxBytesFromHex(lxHexOf(Uint8Array.prototype.subarray.call(this, start, end)));
  };
  lxBufProto.copy = function (target, targetStart, sourceStart, sourceEnd) {
    var ts = targetStart || 0;
    var ss = sourceStart || 0;
    var se = sourceEnd === undefined ? this.length : sourceEnd;
    var count = Math.min(se - ss, target.length - ts, this.length - ss);
    for (var i = 0; i < count; i++) target[ts + i] = this[ss + i];
    return count;
  };
  lxBufProto.equals = function (other) {
    if (!other || other.length !== this.length) return false;
    for (var i = 0; i < this.length; i++) if (this[i] !== other[i]) return false;
    return true;
  };
  lxBufProto.compare = function (other) {
    var len = Math.min(this.length, other.length);
    for (var i = 0; i < len; i++) {
      if (this[i] !== other[i]) return this[i] < other[i] ? -1 : 1;
    }
    if (this.length === other.length) return 0;
    return this.length < other.length ? -1 : 1;
  };
  lxBufProto.toJSON = function () { return { type: 'Buffer', data: Array.prototype.slice.call(this) }; };
  function lxMakeBuffer(size) {
    var buf = new Uint8Array(size);
    Object.setPrototypeOf(buf, lxBufProto);
    return buf;
  }
  function LxBuffer(value) {
    if (typeof value === 'number') return lxMakeBuffer(value | 0);
    if (value instanceof Uint8Array) return lxBytesFromHex(lxHexOf(value));
    if (typeof value === 'string') return LxBuffer.from(value, 'utf8');
    if (value instanceof ArrayBuffer) return lxBytesFromHex(lxHexOf(new Uint8Array(value)));
    if (Array.isArray(value)) return LxBuffer.from(value);
    return lxMakeBuffer(0);
  }
  LxBuffer.prototype = lxBufProto;
  LxBuffer.alloc = function (size, fill) {
    var out = lxMakeBuffer(Number(size) | 0);
    if (fill !== undefined) out.fill(fill);
    return out;
  };
  LxBuffer.allocUnsafe = function (size) { return lxMakeBuffer(Number(size) | 0); };
  LxBuffer.isBuffer = function (value) { return value instanceof Uint8Array; };
  LxBuffer.byteLength = function (value, encoding) {
    if (typeof value === 'string') return LxBuffer.from(value, encoding).length;
    return value && value.length ? value.length : 0;
  };
  LxBuffer.from = function (value, encoding) {
    if (value instanceof Uint8Array) return lxBytesFromHex(lxHexOf(value));
    if (value instanceof ArrayBuffer) return lxBytesFromHex(lxHexOf(new Uint8Array(value)));
    if (Array.isArray(value)) {
      var arr = lxMakeBuffer(value.length);
      for (var i = 0; i < value.length; i++) arr[i] = value[i] & 0xff;
      return arr;
    }
    if (typeof value === 'string') {
      var hex = lxThrowIfError(__lx_buf_from(value, encoding ? String(encoding) : 'utf8'));
      return lxBytesFromHex(hex);
    }
    if (value && typeof value === 'object' && value.type === 'Buffer' && Array.isArray(value.data))
      return LxBuffer.from(value.data);
    if (typeof value === 'number') return lxMakeBuffer(value | 0);
    return lxMakeBuffer(0);
  };
  LxBuffer.concat = function (list, totalLength) {
    list = list || [];
    var size = Number(totalLength) || 0;
    if (!size) for (var i = 0; i < list.length; i++) size += list[i].length || 0;
    var out = lxMakeBuffer(size);
    var off = 0;
    for (var j = 0; j < list.length && off < size; j++) {
      var part = list[j];
      var take = Math.min(part.length || 0, size - off);
      for (var k = 0; k < take; k++) out[off + k] = part[k];
      off += take;
    }
    return out;
  };
  function lxBytesOf(value) {
    if (value instanceof Uint8Array) return value;
    if (typeof value === 'string') return LxBuffer.from(value, 'utf8');
    if (value instanceof ArrayBuffer) return LxBuffer.from(new Uint8Array(value));
    if (Array.isArray(value)) return LxBuffer.from(value);
    if (value && value.type === 'Buffer' && Array.isArray(value.data)) return LxBuffer.from(value.data);
    if (value && typeof value === 'object' && typeof value.length === 'number') return LxBuffer.from(value);
    if (value === undefined || value === null) return new LxBuffer(0);
    return LxBuffer.from(String(value), 'utf8');
  }
  function lxHash(algo, data) {
    return lxThrowIfError(__lx_hash(algo, lxHexOf(lxBytesOf(data))));
  }
  function lxAes(encrypt, data, mode, key, iv) {
    var ivBuf = (iv === undefined || iv === null || iv === '') ? new LxBuffer(0) : lxBytesOf(iv);
    var out = lxThrowIfError(__lx_aes(encrypt, lxHexOf(lxBytesOf(data)), String(mode || 'ecb'),
      lxHexOf(lxBytesOf(key)), lxHexOf(ivBuf)));
    return lxBytesFromHex(out);
  }
  lx.utils = {
    buffer: {
      from: function (value, encoding) { return LxBuffer.from(value, encoding); },
      bufToString: function (buf, encoding) { return LxBuffer.from(buf).toString(encoding || 'utf8'); }
    },
    crypto: {
      md5: function (data) { return lxHash('md5', data); },
      sha1: function (data) { return lxHash('sha1', data); },
      sha256: function (data) { return lxHash('sha256', data); },
      sha512: function (data) { return lxHash('sha512', data); },
      randomBytes: function (size) { return lxBytesFromHex(__lx_random_bytes(Number(size) || 0)); },
      aesEncrypt: function (data, mode, key, iv) { return lxAes(true, data, mode, key, iv); },
      aesDecrypt: function (data, mode, key, iv) { return lxAes(false, data, mode, key, iv); },
      rsaEncrypt: function (data, key) {
        var out = lxThrowIfError(__lx_rsa_encrypt(lxHexOf(lxBytesOf(data)), String(key)));
        return lxBytesFromHex(out);
      }
    },
    zlib: {
      inflate: function (data) {
        return Promise.resolve().then(function () {
          return lxBytesFromHex(lxThrowIfError(__lx_zlib_inflate(lxHexOf(lxBytesOf(data)))));
        });
      },
      deflate: function (data) {
        return Promise.resolve().then(function () {
          return lxBytesFromHex(lxThrowIfError(__lx_zlib_deflate(lxHexOf(lxBytesOf(data)))));
        });
      }
    }
  };
  globalThis.Buffer = LxBuffer;
  globalThis.btoa = function (value) { return LxBuffer.from(String(value), 'binary').toString('base64'); };
  globalThis.atob = function (value) { return LxBuffer.from(String(value), 'base64').toString('binary'); };
  globalThis.TextEncoder = function TextEncoder() {};
  globalThis.TextEncoder.prototype.encoding = 'utf-8';
  globalThis.TextEncoder.prototype.encode = function (text) { return LxBuffer.from(String(text), 'utf8'); };
  globalThis.TextDecoder = function TextDecoder(encoding) { this.encoding = encoding || 'utf-8'; };
  globalThis.TextDecoder.prototype.decode = function (input) {
    if (!input) return '';
    var view = input instanceof ArrayBuffer ? new Uint8Array(input) : input;
    return LxBuffer.from(view).toString(this.encoding);
  };
  globalThis.lx = lx;
  globalThis.setTimeout = function (fn, ms) {
    var id = timerSeq++;
    timers.push({ id: id, fn: fn, at: Date.now() + (Number(ms) || 0), interval: 0 });
    return id;
  };
  globalThis.setInterval = function (fn, ms) {
    var id = timerSeq++;
    var delay = Math.max(1, Number(ms) || 1);
    timers.push({ id: id, fn: fn, at: Date.now() + delay, interval: delay });
    return id;
  };
  globalThis.clearTimeout = function (id) {
    cancelledIds[id] = true;
    for (var i = 0; i < timers.length; i++) {
      if (timers[i].id === id) { timers[i].cancelled = true; timers.splice(i, 1); break; }
    }
  };
  globalThis.clearInterval = globalThis.clearTimeout;
  globalThis.setImmediate = function (fn) { return globalThis.setTimeout(fn, 0); };
  globalThis.clearImmediate = globalThis.clearTimeout;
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
      var timer = due[j];
      if (cancelledIds[timer.id]) continue;
      try { if (typeof timer.fn === 'function') timer.fn(); } catch (e) { __lx_log('timer error: ' + errText(e)); }
      if (timer.interval > 0 && !timer.cancelled && !cancelledIds[timer.id]) {
        timer.at = Date.now() + timer.interval;
        timers.push(timer);
      }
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
    for (HttpPending *pending : std::as_const(m_http)) {
        if (pending->reply) {
            QObject::disconnect(pending->reply, nullptr, nullptr, nullptr);
            pending->reply->abort();
            pending->reply->deleteLater();
        }
        delete pending;
    }
    m_http.clear();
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
    // 1MB 与 QuickJS 默认值一致；worker 线程栈已放大到 4MB，留足异常展开余量
    JS_SetMaxStackSize(m_runtime, 1024 * 1024);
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
    install("__lx_http_start", nativeHttpStart, 3);
    install("__lx_http_cancel", nativeHttpCancel, 1);
    install("__lx_md5", nativeMd5, 1);
    install("__lx_log", nativeLog, 1);
    install("__lx_hash", nativeHash, 2);
    install("__lx_random_bytes", nativeRandomBytes, 1);
    install("__lx_aes", nativeAes, 5);
    install("__lx_rsa_encrypt", nativeRsaEncrypt, 2);
    install("__lx_buf_from", nativeBufFrom, 2);
    install("__lx_buf_to_string", nativeBufToString, 2);
    install("__lx_zlib_inflate", nativeZlibInflate, 1);
    install("__lx_zlib_deflate", nativeZlibDeflate, 1);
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

    // 官方 API 的 lx.request 是异步的：脚本可能在请求回调里才 send(inited)，
    // 这里驱动事件循环并投递已完成的 HTTP 响应，最多等待 5 秒。
    bool stateOk = false;
    QJsonObject state;
    QElapsedTimer initTimer;
    initTimer.start();
    for (;;) {
        pumpEvents(10);
        state = callJson("__lx_state_json", QString(), &stateOk);
        const QJsonValue inited = state.value(QStringLiteral("inited"));
        if (stateOk && inited.isObject()
            && state.value(QStringLiteral("hasRequestHandler")).toBool(false))
            break;
        if (initTimer.elapsed() >= 5000)
            break;
        QThread::msleep(5);
    }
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
    qWarning() << "[diag] fetchMusicUrl" << source << quality << "dispatched";

    QElapsedTimer timer;
    timer.start();
    bool settled = false;
    while (timer.elapsed() < 30000) {
        pumpEvents(5);
        if (callBool("__lx_done")) {
            settled = true;
            break;
        }
        if (callBool("__lx_fire_timers")) {
            pumpEvents(1);
            if (callBool("__lx_done")) {
                settled = true;
                break;
            }
            continue;
        }
        QThread::msleep(5);
    }

    qWarning() << "[diag] fetchMusicUrl settled" << settled << "elapsed" << timer.elapsed();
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

namespace {

QString encodeHttpResult(bool ok, int statusCode, const QString &statusMessage,
                         const QJsonObject &headers, const QString &raw, const QString &error)
{
    QJsonObject out;
    out.insert(QStringLiteral("ok"), ok);
    out.insert(QStringLiteral("statusCode"), statusCode);
    out.insert(QStringLiteral("statusMessage"), statusMessage);
    out.insert(QStringLiteral("headers"), headers);
    out.insert(QStringLiteral("raw"), raw);
    if (!error.isEmpty())
        out.insert(QStringLiteral("error"), error);
    return QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact));
}

} // namespace

JSValue LxSourceEngine::nativeHttpStart(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    Q_UNUSED(this_val)
    auto *self = static_cast<LxSourceEngine *>(JS_GetContextOpaque(ctx));
    if (!self || argc < 3)
        return JS_UNDEFINED;
    int64_t id = 0;
    JS_ToInt64(ctx, &id, argv[0]);
    const QString url = jsString(ctx, argv[1]);
    const QString raw = jsString(ctx, argv[2]);
    QJsonObject options;
    if (!raw.isEmpty())
        options = QJsonDocument::fromJson(raw.toUtf8()).object();
    self->startHttp(quint64(id), url, options);
    return JS_UNDEFINED;
}

JSValue LxSourceEngine::nativeHttpCancel(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    Q_UNUSED(this_val)
    auto *self = static_cast<LxSourceEngine *>(JS_GetContextOpaque(ctx));
    if (!self || argc < 1)
        return JS_UNDEFINED;
    int64_t id = 0;
    JS_ToInt64(ctx, &id, argv[0]);
    self->cancelHttp(quint64(id));
    return JS_UNDEFINED;
}

void LxSourceEngine::startHttp(quint64 id, const QString &url, const QJsonObject &options)
{
    auto failPending = [this, id](const QString &message) {
        auto *pending = new HttpPending;
        pending->id = id;
        pending->done = true;
        pending->result = encodeHttpResult(false, 0, {}, {}, {}, message);
        m_http.insert(id, pending);
    };

    if (!m_network) {
        failPending(QStringLiteral("network unavailable"));
        return;
    }
    const QUrl requestUrl(url);
    const QString scheme = requestUrl.scheme().toLower();
    if (!requestUrl.isValid() || (scheme != QLatin1String("http") && scheme != QLatin1String("https"))) {
        failPending(QStringLiteral("invalid url"));
        return;
    }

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

    // 官方桌面版 response_timeout 默认 60s，脚本传入时上限同为 60s
    int timeout = 60000;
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
    if (!reply) {
        failPending(QStringLiteral("request failed"));
        return;
    }

    auto *pending = new HttpPending;
    pending->id = id;
    pending->reply = reply;
    m_http.insert(id, pending);
    QObject::connect(reply, &QNetworkReply::finished, reply, [this, id]() { finishHttp(id); });
    if (reply->isFinished())
        finishHttp(id);
}

void LxSourceEngine::finishHttp(quint64 id)
{
    auto it = m_http.find(id);
    if (it == m_http.end())
        return;
    HttpPending *pending = it.value();
    if (pending->done)
        return;
    QNetworkReply *reply = pending->reply;
    pending->reply = nullptr;
    pending->done = true;
    if (!reply) {
        pending->result = encodeHttpResult(false, 0, {}, {}, {}, QStringLiteral("request failed"));
        return;
    }
    const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString statusMessage = reply->attribute(QNetworkRequest::HttpReasonPhraseAttribute).toString();
    QJsonObject responseHeaders;
    for (const auto &pair : reply->rawHeaderPairs())
        responseHeaders.insert(QString::fromLatin1(pair.first).toLower(), QString::fromLatin1(pair.second));
    const QByteArray data = reply->isOpen() ? reply->readAll() : QByteArray();
    const QString errorText = reply->errorString();
    const bool timedOut = reply->error() == QNetworkReply::TimeoutError;
    reply->deleteLater();

    if (statusCode <= 0) {
        pending->result = encodeHttpResult(false, 0, {}, {}, {},
                                           timedOut ? QStringLiteral("请求超时")
                                                    : (errorText.isEmpty() ? QStringLiteral("请求失败") : errorText));
    } else if (data.size() > 8 * 1024 * 1024) {
        pending->result = encodeHttpResult(false, statusCode, statusMessage, {}, {},
                                           QStringLiteral("响应过大"));
    } else {
        pending->result = encodeHttpResult(true, statusCode, statusMessage, responseHeaders,
                                           QString::fromUtf8(data), {});
    }
}

void LxSourceEngine::pumpHttp()
{
    if (!m_context || m_http.isEmpty())
        return;
    QList<quint64> ready;
    for (auto it = m_http.cbegin(); it != m_http.cend(); ++it) {
        if (it.value()->done)
            ready.append(it.key());
    }
    for (quint64 id : ready) {
        auto it = m_http.find(id);
        if (it == m_http.end())
            continue;
        HttpPending *pending = it.value();
        m_http.erase(it);
        if (m_context) {
            JSValue global = JS_GetGlobalObject(m_context);
            JSValue deliver = JS_GetPropertyStr(m_context, global, "__lx_http_deliver");
            JS_FreeValue(m_context, global);
            if (JS_IsFunction(m_context, deliver)) {
                JSValue jid = JS_NewInt64(m_context, qint64(id));
                const QByteArray resultUtf8 = pending->result.toUtf8();
                JSValue jres = JS_NewStringLen(m_context, resultUtf8.constData(), size_t(resultUtf8.size()));
                JSValueConst args[2] = {jid, jres};
                JSValue ret = JS_Call(m_context, deliver, JS_UNDEFINED, 2, args);
                if (JS_IsException(ret)) {
                    qWarning() << "[lx-source] http callback failed:" << takeException();
                    JS_FreeValue(m_context, ret);
                }
                JS_FreeValue(m_context, jid);
                JS_FreeValue(m_context, jres);
            }
            JS_FreeValue(m_context, deliver);
        }
        delete pending;
    }
}

void LxSourceEngine::cancelHttp(quint64 id)
{
    auto it = m_http.find(id);
    if (it == m_http.end())
        return;
    HttpPending *pending = it.value();
    m_http.erase(it);
    if (pending->reply) {
        QObject::disconnect(pending->reply, nullptr, nullptr, nullptr);
        pending->reply->abort();
        pending->reply->deleteLater();
    }
    delete pending;
}

void LxSourceEngine::pumpEvents(int maxMs)
{
    // 在 worker 线程跑一个短的嵌套事件循环：QCoreApplication::processEvents 在非主线程
    // 不会可靠地驱动 QNetworkAccessManager 的 socket 事件，QEventLoop 会。
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    timer.start(qMax(1, maxMs));
    loop.exec(QEventLoop::ExcludeUserInputEvents);
    pumpHttp();
    drainJobs();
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

namespace {

QByteArray lxHexDecode(const QString &hex)
{
    const QByteArray text = hex.trimmed().toLatin1();
    if (text.size() % 2 != 0)
        return {};
    return QByteArray::fromHex(text);
}

QByteArray lxRandomBytes(int count)
{
    QByteArray out(qBound(0, count, 4096), Qt::Uninitialized);
    for (int i = 0; i < out.size(); i += 4) {
        const quint32 value = QRandomGenerator::global()->generate();
        for (int j = 0; j < 4 && i + j < out.size(); ++j)
            out[i + j] = char((value >> (j * 8)) & 0xFF);
    }
    return out;
}

bool lxAesTransform(bool encrypt, const QByteArray &data, const QString &mode,
                    const QByteArray &key, const QByteArray &iv, QByteArray *output, QString *error)
{
    if (key.size() != 16 && key.size() != 24 && key.size() != 32) {
        if (error) *error = QStringLiteral("AES key must be 16, 24 or 32 bytes");
        return false;
    }
    const QString m = mode.toLower();
    const bool useEcb = m.contains(QLatin1String("ecb"));
    const bool useCbc = m.contains(QLatin1String("cbc"));
    if (!useEcb && !useCbc) {
        if (error) *error = QStringLiteral("unsupported AES mode: ") + mode;
        return false;
    }
    std::string result;
    try {
        if (useEcb) {
            if (encrypt) {
                CryptoPP::ECB_Mode<CryptoPP::AES>::Encryption enc;
                enc.SetKey(reinterpret_cast<const CryptoPP::byte *>(key.constData()), size_t(key.size()));
                CryptoPP::StringSource(reinterpret_cast<const CryptoPP::byte *>(data.constData()),
                                       size_t(data.size()), true,
                                       new CryptoPP::StreamTransformationFilter(
                                           enc, new CryptoPP::StringSink(result)));
            } else {
                CryptoPP::ECB_Mode<CryptoPP::AES>::Decryption dec;
                dec.SetKey(reinterpret_cast<const CryptoPP::byte *>(key.constData()), size_t(key.size()));
                CryptoPP::StringSource(reinterpret_cast<const CryptoPP::byte *>(data.constData()),
                                       size_t(data.size()), true,
                                       new CryptoPP::StreamTransformationFilter(
                                           dec, new CryptoPP::StringSink(result)));
            }
        } else {
            CryptoPP::byte ivBuf[CryptoPP::AES::BLOCKSIZE] = {};
            if (!iv.isEmpty())
                std::memcpy(ivBuf, iv.constData(),
                            size_t(qMin<qsizetype>(iv.size(), qsizetype(sizeof(ivBuf)))));
            if (encrypt) {
                CryptoPP::CBC_Mode<CryptoPP::AES>::Encryption enc;
                enc.SetKeyWithIV(reinterpret_cast<const CryptoPP::byte *>(key.constData()), size_t(key.size()), ivBuf);
                CryptoPP::StringSource(reinterpret_cast<const CryptoPP::byte *>(data.constData()),
                                       size_t(data.size()), true,
                                       new CryptoPP::StreamTransformationFilter(
                                           enc, new CryptoPP::StringSink(result)));
            } else {
                CryptoPP::CBC_Mode<CryptoPP::AES>::Decryption dec;
                dec.SetKeyWithIV(reinterpret_cast<const CryptoPP::byte *>(key.constData()), size_t(key.size()), ivBuf);
                CryptoPP::StringSource(reinterpret_cast<const CryptoPP::byte *>(data.constData()),
                                       size_t(data.size()), true,
                                       new CryptoPP::StreamTransformationFilter(
                                           dec, new CryptoPP::StringSink(result)));
            }
        }
    } catch (const CryptoPP::Exception &e) {
        if (error) *error = QString::fromStdString(e.what());
        return false;
    }
    *output = QByteArray(result.data(), int(result.size()));
    return true;
}

} // namespace

JSValue LxSourceEngine::nativeBufFrom(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    Q_UNUSED(this_val)
    if (argc < 1)
        return JS_NewString(ctx, "");
    const QString text = jsString(ctx, argv[0]);
    const QString encoding = argc > 1 ? jsString(ctx, argv[1]).trimmed().toLower() : QStringLiteral("utf8");
    QByteArray bytes;
    if (encoding.isEmpty() || encoding == QLatin1String("utf8") || encoding == QLatin1String("utf-8"))
        bytes = text.toUtf8();
    else if (encoding == QLatin1String("base64") || encoding == QLatin1String("base64url")) {
        QByteArray b64 = text.toLatin1();
        if (encoding == QLatin1String("base64url")) {
            b64.replace('-', '+');
            b64.replace('_', '/');
        }
        bytes = QByteArray::fromBase64(b64);
    } else if (encoding == QLatin1String("hex"))
        bytes = QByteArray::fromHex(text.toLatin1());
    else if (encoding == QLatin1String("binary") || encoding == QLatin1String("latin1")
             || encoding == QLatin1String("ascii")) {
        bytes.reserve(text.size());
        for (const QChar ch : text)
            bytes.append(char(ch.unicode() & 0xFF));
    } else {
        bytes = text.toUtf8();
    }
    const QByteArray hex = bytes.toHex();
    return JS_NewStringLen(ctx, hex.constData(), size_t(hex.size()));
}

JSValue LxSourceEngine::nativeBufToString(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    Q_UNUSED(this_val)
    if (argc < 1)
        return JS_NewString(ctx, "");
    const QByteArray bytes = lxHexDecode(jsString(ctx, argv[0]));
    const QString encoding = argc > 1 ? jsString(ctx, argv[1]).trimmed().toLower() : QStringLiteral("utf8");
    QByteArray out;
    if (encoding.isEmpty() || encoding == QLatin1String("utf8") || encoding == QLatin1String("utf-8"))
        out = bytes;
    else if (encoding == QLatin1String("hex"))
        out = bytes.toHex();
    else if (encoding == QLatin1String("base64"))
        out = bytes.toBase64();
    else if (encoding == QLatin1String("base64url")) {
        out = bytes.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    } else if (encoding == QLatin1String("binary") || encoding == QLatin1String("latin1")
               || encoding == QLatin1String("ascii")) {
        const QString latin = QString::fromLatin1(bytes);
        const QByteArray utf8 = latin.toUtf8();
        return JS_NewStringLen(ctx, utf8.constData(), size_t(utf8.size()));
    } else {
        out = bytes;
    }
    const QString result = QString::fromUtf8(out);
    const QByteArray utf8 = result.toUtf8();
    return JS_NewStringLen(ctx, utf8.constData(), size_t(utf8.size()));
}

JSValue LxSourceEngine::nativeHash(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    Q_UNUSED(this_val)
    if (argc < 2)
        return JS_NewString(ctx, "");
    const QString algo = jsString(ctx, argv[0]).trimmed().toLower();
    const QByteArray data = lxHexDecode(jsString(ctx, argv[1]));
    QCryptographicHash::Algorithm method = QCryptographicHash::Md5;
    if (algo == QLatin1String("sha1")) method = QCryptographicHash::Sha1;
    else if (algo == QLatin1String("sha256")) method = QCryptographicHash::Sha256;
    else if (algo == QLatin1String("sha512")) method = QCryptographicHash::Sha512;
    else if (algo != QLatin1String("md5")) {
        const QByteArray err = (QStringLiteral("!unsupported hash: ") + algo).toUtf8();
        return JS_NewStringLen(ctx, err.constData(), size_t(err.size()));
    }
    const QByteArray digest = QCryptographicHash::hash(data, method).toHex();
    return JS_NewStringLen(ctx, digest.constData(), size_t(digest.size()));
}

JSValue LxSourceEngine::nativeRandomBytes(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    Q_UNUSED(this_val)
    int count = 16;
    if (argc > 0)
        JS_ToInt32(ctx, &count, argv[0]);
    const QByteArray bytes = lxRandomBytes(count).toHex();
    return JS_NewStringLen(ctx, bytes.constData(), size_t(bytes.size()));
}

JSValue LxSourceEngine::nativeAes(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    Q_UNUSED(this_val)
    if (argc < 5)
        return JS_NewString(ctx, "!aes arguments missing");
    const bool encrypt = JS_ToBool(ctx, argv[0]) > 0;
    const QByteArray data = lxHexDecode(jsString(ctx, argv[1]));
    const QString mode = jsString(ctx, argv[2]);
    const QByteArray key = lxHexDecode(jsString(ctx, argv[3]));
    const QByteArray iv = lxHexDecode(jsString(ctx, argv[4]));
    QByteArray output;
    QString error;
    if (!lxAesTransform(encrypt, data, mode, key, iv, &output, &error)) {
        const QByteArray msg = (QStringLiteral("!") + error).toUtf8();
        return JS_NewStringLen(ctx, msg.constData(), size_t(msg.size()));
    }
    const QByteArray hex = output.toHex();
    return JS_NewStringLen(ctx, hex.constData(), size_t(hex.size()));
}

JSValue LxSourceEngine::nativeRsaEncrypt(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    Q_UNUSED(this_val)
    auto fail = [ctx](const QString &message) {
        const QByteArray msg = (QStringLiteral("!") + message).toUtf8();
        return JS_NewStringLen(ctx, msg.constData(), size_t(msg.size()));
    };
    if (argc < 2)
        return fail(QStringLiteral("rsa arguments missing"));
    const QByteArray data = lxHexDecode(jsString(ctx, argv[0]));
    QString pem = jsString(ctx, argv[1]);
    pem.replace(QLatin1String("\\n"), QLatin1String("\n"));
    pem.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    QStringList lines = pem.split(QLatin1Char('\n'));
    QString body;
    for (const QString &line : std::as_const(lines)) {
        const QString trimmed = line.trimmed();
        if (trimmed.isEmpty() || trimmed.startsWith(QLatin1String("-----")))
            continue;
        body += trimmed;
    }
    while (body.size() % 4 != 0)
        body += QLatin1Char('=');
    const QByteArray der = QByteArray::fromBase64(body.toLatin1());
    if (der.isEmpty())
        return fail(QStringLiteral("invalid RSA public key"));
    try {
        // 与 LX 桌面端一致：原始 RSA 公钥运算（无填充），明文左侧补零到模长。
        CryptoPP::StringSource derSource(reinterpret_cast<const CryptoPP::byte *>(der.constData()),
                                         size_t(der.size()), true);
        CryptoPP::RSA::PublicKey publicKey;
        publicKey.Load(derSource);
        const CryptoPP::Integer modulus = publicKey.GetModulus();
        const int keySize = int(modulus.ByteCount());
        if (keySize <= 0)
            return fail(QStringLiteral("invalid RSA key size"));
        QByteArray padded(keySize, '\0');
        const int copyLen = data.size() >= keySize ? keySize : int(data.size());
        std::memcpy(padded.data() + (keySize - copyLen), data.constData(), size_t(copyLen));
        const CryptoPP::Integer message(reinterpret_cast<const CryptoPP::byte *>(padded.constData()),
                                        size_t(padded.size()));
        const CryptoPP::Integer encrypted = publicKey.ApplyFunction(message);
        QByteArray out(keySize, '\0');
        encrypted.Encode(reinterpret_cast<CryptoPP::byte *>(out.data()), size_t(out.size()),
                         CryptoPP::Integer::UNSIGNED);
        const QByteArray hex = out.toHex();
        return JS_NewStringLen(ctx, hex.constData(), size_t(hex.size()));
    } catch (const CryptoPP::Exception &e) {
        return fail(QString::fromStdString(e.what()));
    } catch (const std::exception &e) {
        return fail(QString::fromStdString(e.what()));
    }
}

JSValue LxSourceEngine::nativeZlibInflate(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    Q_UNUSED(this_val)
    auto fail = [ctx](const QString &message) {
        const QByteArray msg = (QStringLiteral("!") + message).toUtf8();
        return JS_NewStringLen(ctx, msg.constData(), size_t(msg.size()));
    };
    if (argc < 1)
        return JS_NewString(ctx, "");
    const QByteArray input = lxHexDecode(jsString(ctx, argv[0]));
    z_stream stream{};
    if (inflateInit(&stream) != Z_OK)
        return fail(QStringLiteral("zlib inflate init failed"));
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(input.constData()));
    stream.avail_in = uInt(input.size());
    QByteArray output;
    char buffer[16384];
    int status = Z_OK;
    do {
        stream.next_out = reinterpret_cast<Bytef *>(buffer);
        stream.avail_out = sizeof(buffer);
        status = inflate(&stream, Z_NO_FLUSH);
        if (status != Z_OK && status != Z_STREAM_END && status != Z_BUF_ERROR) {
            inflateEnd(&stream);
            return fail(QStringLiteral("zlib inflate failed: %1").arg(status));
        }
        output.append(buffer, int(sizeof(buffer) - stream.avail_out));
    } while (status != Z_STREAM_END && (stream.avail_in > 0 || stream.avail_out == 0));
    inflateEnd(&stream);
    if (status != Z_STREAM_END)
        return fail(QStringLiteral("zlib inflate incomplete"));
    const QByteArray hex = output.toHex();
    return JS_NewStringLen(ctx, hex.constData(), size_t(hex.size()));
}

JSValue LxSourceEngine::nativeZlibDeflate(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    Q_UNUSED(this_val)
    auto fail = [ctx](const QString &message) {
        const QByteArray msg = (QStringLiteral("!") + message).toUtf8();
        return JS_NewStringLen(ctx, msg.constData(), size_t(msg.size()));
    };
    if (argc < 1)
        return JS_NewString(ctx, "");
    const QByteArray input = lxHexDecode(jsString(ctx, argv[0]));
    z_stream stream{};
    if (deflateInit(&stream, Z_DEFAULT_COMPRESSION) != Z_OK)
        return fail(QStringLiteral("zlib deflate init failed"));
    stream.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(input.constData()));
    stream.avail_in = uInt(input.size());
    QByteArray output;
    char buffer[16384];
    int status = Z_OK;
    do {
        stream.next_out = reinterpret_cast<Bytef *>(buffer);
        stream.avail_out = sizeof(buffer);
        status = deflate(&stream, Z_FINISH);
        if (status == Z_STREAM_ERROR) {
            deflateEnd(&stream);
            return fail(QStringLiteral("zlib deflate failed"));
        }
        output.append(buffer, int(sizeof(buffer) - stream.avail_out));
    } while (status != Z_STREAM_END);
    deflateEnd(&stream);
    const QByteArray hex = output.toHex();
    return JS_NewStringLen(ctx, hex.constData(), size_t(hex.size()));
}
