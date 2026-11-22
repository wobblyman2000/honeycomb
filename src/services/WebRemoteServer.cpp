#include "WebRemoteServer.h"

#include <QFile>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkInterface>
#include <QTcpSocket>
#include <QUrl>
#include <QUrlQuery>

namespace honeycomb {

WebRemoteServer::WebRemoteServer(QObject* parent) : QObject(parent) {
    m_server = new QTcpServer(this);
    connect(m_server, &QTcpServer::newConnection, this, &WebRemoteServer::handleConnection);
}

WebRemoteServer::~WebRemoteServer() {
    stop();
}

bool WebRemoteServer::start(quint16 port) {
    if (m_server->isListening()) return true;
    return m_server->listen(QHostAddress::AnyIPv4, port);
}

void WebRemoteServer::stop() {
    if (m_server && m_server->isListening()) {
        m_server->close();
    }
}

QString WebRemoteServer::localUrl() const {
    QString ip = "127.0.0.1";
    for (const QNetworkInterface& iface : QNetworkInterface::allInterfaces()) {
        if (!(iface.flags() & QNetworkInterface::IsUp) || (iface.flags() & QNetworkInterface::IsLoopBack)) {
            continue;
        }
        for (const QNetworkAddressEntry& entry : iface.addressEntries()) {
            const QHostAddress addr = entry.ip();
            if (addr.protocol() == QAbstractSocket::IPv4Protocol) {
                ip = addr.toString();
                return QString("http://%1:%2").arg(ip).arg(port());
            }
        }
    }
    return QString("http://%1:%2").arg(ip).arg(port());
}

void WebRemoteServer::handleConnection() {
    while (QTcpSocket* sock = m_server->nextPendingConnection()) {
        connect(sock, &QTcpSocket::readyRead, this, [this, sock]() {
            const QByteArray raw = sock->readAll();
            handleHttpRequest(sock, raw);
        });
        connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
    }
}

void WebRemoteServer::sendResponse(QTcpSocket* sock, int code, const QByteArray& contentType, const QByteArray& body) {
    const QByteArray statusText = (code == 200) ? "OK" : "Not Found";
    QByteArray resp;
    resp += "HTTP/1.1 " + QByteArray::number(code) + " " + statusText + "\r\n";
    resp += "Content-Type: " + contentType + "\r\n";
    resp += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    resp += "Cache-Control: no-cache\r\n";
    resp += "Connection: close\r\n\r\n";
    resp += body;
    sock->write(resp);
    sock->flush();
    sock->disconnectFromHost();
}

void WebRemoteServer::handleHttpRequest(QTcpSocket* sock, const QByteArray& raw) {
    const int nl = raw.indexOf("\r\n");
    const QByteArray firstLine = (nl > 0) ? raw.left(nl) : raw;
    const QList<QByteArray> parts = firstLine.split(' ');
    if (parts.size() < 2) {
        sendResponse(sock, 404, "text/plain", "Bad Request");
        return;
    }

    const QUrl reqUrl = QUrl::fromEncoded(parts[1]);
    const QString path = reqUrl.path();
    const QUrlQuery q(reqUrl);

    if (path == "/" || path == "/index.html") {
        sendResponse(sock, 200, "text/html; charset=utf-8", buildWebUiHtml());
        return;
    }
    if (path == "/api/status") {
        StatusSnapshot st = m_statusFn ? m_statusFn() : StatusSnapshot{};
        QJsonArray qArr;
        for (int i = 0; i < st.queue.size() && i < 60; ++i) {
            qArr.append(QJsonObject{
                {"idx", i},
                {"title", st.queue[i].title},
                {"artist", st.queue[i].artist}
            });
        }
        const QJsonObject obj{
            {"title", st.title},
            {"artist", st.artist},
            {"album", st.album},
            {"playing", st.playing},
            {"pos", st.positionSec},
            {"dur", st.durationSec},
            {"volume", st.volume},
            {"queueIndex", st.queueIndex},
            {"queue", qArr}
        };
        sendResponse(sock, 200, "application/json", QJsonDocument(obj).toJson(QJsonDocument::Compact));
        return;
    }
    if (path == "/api/art") {
        StatusSnapshot st = m_statusFn ? m_statusFn() : StatusSnapshot{};
        if (!st.artFilePath.isEmpty()) {
            QFile f(st.artFilePath);
            if (f.open(QIODevice::ReadOnly)) {
                sendResponse(sock, 200, "image/jpeg", f.readAll());
                return;
            }
        }
        sendResponse(sock, 404, "text/plain", "");
        return;
    }
    if (path == "/api/playpause") {
        emit playPauseRequested();
        sendResponse(sock, 200, "application/json", "{\"ok\":true}");
        return;
    }
    if (path == "/api/next") {
        emit nextRequested();
        sendResponse(sock, 200, "application/json", "{\"ok\":true}");
        return;
    }
    if (path == "/api/prev") {
        emit prevRequested();
        sendResponse(sock, 200, "application/json", "{\"ok\":true}");
        return;
    }
    if (path == "/api/volume") {
        emit volumeChangeRequested(qBound(0, q.queryItemValue("v").toInt(), 100));
        sendResponse(sock, 200, "application/json", "{\"ok\":true}");
        return;
    }
    if (path == "/api/queue") {
        emit playQueueIndexRequested(q.queryItemValue("idx").toInt());
        sendResponse(sock, 200, "application/json", "{\"ok\":true}");
        return;
    }
    if (path == "/api/play") {
        emit playTrackPathRequested(QUrl::fromPercentEncoding(q.queryItemValue("path", QUrl::FullyEncoded).toUtf8()));
        sendResponse(sock, 200, "application/json", "{\"ok\":true}");
        return;
    }
    if (path == "/api/search") {
        const QString query = QUrl::fromPercentEncoding(q.queryItemValue("q", QUrl::FullyEncoded).toUtf8());
        QJsonArray arr;
        if (m_searchFn && !query.trimmed().isEmpty()) {
            const auto results = m_searchFn(query);
            for (int i = 0; i < results.size() && i < 40; ++i) {
                arr.append(QJsonObject{
                    {"title", results[i].title},
                    {"artist", results[i].artist},
                    {"album", results[i].album},
                    {"path", results[i].path}
                });
            }
        }
        sendResponse(sock, 200, "application/json", QJsonDocument(arr).toJson(QJsonDocument::Compact));
        return;
    }

    sendResponse(sock, 404, "text/plain", "Not Found");
}

QByteArray WebRemoteServer::buildWebUiHtml() const {
    return R"HTML(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Honeycomb Remote</title>
<style>
  body { margin:0; font-family: system-ui, sans-serif; background:#12131a; color:#eceff6; padding:16px; max-width:520px; margin:auto; }
  h1 { color:#f5a623; font-size:16px; letter-spacing:2px; text-align:center; margin:0 0 14px; }
  .card { background:#1a1c26; border:1px solid #2b2f3f; border-radius:12px; padding:14px; margin-bottom:14px; }
  .art { width:180px; height:180px; border-radius:10px; object-fit:cover; display:block; margin:0 auto 12px; background:#101116; }
  .title { font-size:18px; font-weight:700; text-align:center; }
  .sub { color:#9aa0b0; font-size:13px; text-align:center; margin-top:4px; }
  .controls { display:flex; justify-content:center; gap:16px; margin-top:14px; }
  button { background:#242736; color:#eceff6; border:1px solid #35394c; border-radius:10px; padding:10px 18px; font-size:18px; cursor:pointer; }
  button.primary { background:#f5a623; color:#12131a; border-color:#f5a623; font-weight:700; }
  .vol { width:100%; margin-top:14px; accent-color:#f5a623; }
  input[type=search] { width:100%; box-sizing:border-box; padding:10px; border-radius:8px; border:1px solid #35394c; background:#12131a; color:#eceff6; font-size:14px; }
  .list { max-height:240px; overflow-y:auto; margin-top:8px; }
  .row { padding:8px; border-bottom:1px solid #242736; cursor:pointer; font-size:13px; }
  .row.active { color:#f5a623; font-weight:700; }
  .row small { color:#8c92a4; display:block; }
</style>
</head>
<body>
<h1>HONEYCOMB REMOTE</h1>
<div class="card">
  <img id="art" class="art" src="/api/art" onerror="this.style.opacity=0.2">
  <div id="title" class="title">Not Playing</div>
  <div id="sub" class="sub"></div>
  <div class="controls">
    <button onclick="api('/api/prev')">⏮</button>
    <button id="pp" class="primary" onclick="api('/api/playpause')">▶</button>
    <button onclick="api('/api/next')">⏭</button>
  </div>
  <input id="vol" class="vol" type="range" min="0" max="100" value="80" oninput="api('/api/volume?v='+this.value)">
</div>
<div class="card">
  <input id="q" type="search" placeholder="Search library..." oninput="doSearch(this.value)">
  <div id="results" class="list"></div>
</div>
<div class="card">
  <div style="font-size:12px;color:#8c92a4;font-weight:700;margin-bottom:6px">PLAYING QUEUE</div>
  <div id="queue" class="list"></div>
</div>
<script>
let lastTitle = '';
async function api(u){ await fetch(u); refresh(); }
async function refresh(){
  try {
    const st = await (await fetch('/api/status')).json();
    document.getElementById('title').textContent = st.title || 'Not Playing';
    document.getElementById('sub').textContent = [st.artist, st.album].filter(Boolean).join(' — ');
    document.getElementById('pp').textContent = st.playing ? '⏸' : '▶';
    document.getElementById('vol').value = st.volume;
    if (st.title !== lastTitle) {
      lastTitle = st.title;
      const img = document.getElementById('art');
      img.style.opacity = 1;
      img.src = '/api/art?t=' + Date.now();
    }
    const qEl = document.getElementById('queue');
    qEl.innerHTML = '';
    (st.queue || []).forEach(it => {
      const d = document.createElement('div');
      d.className = 'row' + (it.idx === st.queueIndex ? ' active' : '');
      d.innerHTML = it.title + '<small>' + it.artist + '</small>';
      d.onclick = () => api('/api/queue?idx=' + it.idx);
      qEl.appendChild(d);
    });
  } catch(e){}
}
async function doSearch(val){
  const el = document.getElementById('results');
  if (!val.trim()) { el.innerHTML = ''; return; }
  const items = await (await fetch('/api/search?q=' + encodeURIComponent(val))).json();
  el.innerHTML = '';
  items.forEach(it => {
    const d = document.createElement('div');
    d.className = 'row';
    d.innerHTML = it.title + '<small>' + it.artist + ' — ' + it.album + '</small>';
    d.onclick = () => api('/api/play?path=' + encodeURIComponent(it.path));
    el.appendChild(d);
  });
}
refresh();
setInterval(refresh, 1500);
</script>
</body>
</html>)HTML";
}

} // namespace honeycomb
