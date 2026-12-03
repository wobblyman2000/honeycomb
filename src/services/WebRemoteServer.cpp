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
    if (path == "/api/art-hash") {
        const QString h = q.queryItemValue("h");
        if (m_artHashFn && !h.isEmpty()) {
            const QString fp = m_artHashFn(h);
            QFile f(fp);
            if (!fp.isEmpty() && f.open(QIODevice::ReadOnly)) {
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
    if (path == "/api/seek") {
        emit seekSecondsRequested(qMax(0.0, q.queryItemValue("s").toDouble()));
        sendResponse(sock, 200, "application/json", "{\"ok\":true}");
        return;
    }
    if (path == "/api/queue") {
        emit playQueueIndexRequested(q.queryItemValue("idx").toInt());
        sendResponse(sock, 200, "application/json", "{\"ok\":true}");
        return;
    }
    if (path == "/api/queue-move") {
        emit moveQueueIndexRequested(q.queryItemValue("from").toInt(), q.queryItemValue("to").toInt());
        sendResponse(sock, 200, "application/json", "{\"ok\":true}");
        return;
    }
    if (path == "/api/play") {
        emit playTrackPathRequested(QUrl::fromPercentEncoding(q.queryItemValue("path", QUrl::FullyEncoded).toUtf8()));
        sendResponse(sock, 200, "application/json", "{\"ok\":true}");
        return;
    }
    if (path == "/api/enqueue") {
        emit enqueueTrackPathRequested(QUrl::fromPercentEncoding(q.queryItemValue("path", QUrl::FullyEncoded).toUtf8()));
        sendResponse(sock, 200, "application/json", "{\"ok\":true}");
        return;
    }
    if (path == "/api/play-album") {
        const QString alb = QUrl::fromPercentEncoding(q.queryItemValue("album", QUrl::FullyEncoded).toUtf8());
        const QString art = QUrl::fromPercentEncoding(q.queryItemValue("artist", QUrl::FullyEncoded).toUtf8());
        emit playAlbumRequested(alb, art);
        sendResponse(sock, 200, "application/json", "{\"ok\":true}");
        return;
    }
    if (path == "/api/albums") {
        const QString query = QUrl::fromPercentEncoding(q.queryItemValue("q", QUrl::FullyEncoded).toUtf8());
        QJsonArray arr;
        if (m_albumsFn) {
            const auto albums = m_albumsFn(query);
            for (int i = 0; i < albums.size() && i < 60; ++i) {
                arr.append(QJsonObject{
                    {"album", albums[i].album},
                    {"artist", albums[i].albumArtist},
                    {"year", albums[i].year},
                    {"tracks", albums[i].trackCount},
                    {"artHash", albums[i].artHash}
                });
            }
        }
        sendResponse(sock, 200, "application/json", QJsonDocument(arr).toJson(QJsonDocument::Compact));
        return;
    }
    if (path == "/api/lyrics") {
        const QString text = m_lyricsFn ? m_lyricsFn() : QString();
        const QJsonObject obj{{"lyrics", text}};
        sendResponse(sock, 200, "application/json", QJsonDocument(obj).toJson(QJsonDocument::Compact));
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
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no">
<meta name="theme-color" content="#12131a">
<meta name="apple-mobile-web-app-capable" content="yes">
<title>Honeycomb Remote</title>
<style>
  * { box-sizing:border-box; -webkit-tap-highlight-color:transparent; }
  body { margin:0; font-family:system-ui,-apple-system,sans-serif; background:#12131a; color:#eceff6; padding:12px 12px 74px; max-width:600px; margin:auto; }
  h1 { color:#f5a623; font-size:14px; letter-spacing:2.5px; text-align:center; margin:4px 0 12px; }
  .card { background:#1a1c26; border:1px solid #2b2f3f; border-radius:14px; padding:14px; margin-bottom:12px; }
  .art { width:220px; height:220px; border-radius:12px; object-fit:cover; display:block; margin:4px auto 14px; background:#101116; box-shadow:0 8px 24px rgba(0,0,0,0.45); }
  .title { font-size:19px; font-weight:800; text-align:center; }
  .sub { color:#9aa0b0; font-size:13px; text-align:center; margin-top:4px; }
  .seek-row { display:flex; align-items:center; gap:8px; margin-top:14px; font-size:11px; color:#8c92a4; }
  input[type=range] { width:100%; accent-color:#f5a623; }
  .controls { display:flex; justify-content:center; align-items:center; gap:18px; margin-top:14px; }
  button { background:#242736; color:#eceff6; border:1px solid #35394c; border-radius:12px; padding:10px 18px; font-size:18px; cursor:pointer; }
  button.primary { background:#f5a623; color:#12131a; border-color:#f5a623; font-weight:800; width:62px; height:54px; font-size:22px; }
  button.mini { padding:4px 8px; font-size:12px; border-radius:7px; }
  input[type=search] { width:100%; padding:11px 12px; border-radius:10px; border:1px solid #35394c; background:#12131a; color:#eceff6; font-size:15px; }
  .list { margin-top:8px; }
  .row { display:flex; align-items:center; justify-content:space-between; gap:8px; padding:9px 6px; border-bottom:1px solid #242736; font-size:13px; }
  .row .meta { flex:1; min-width:0; cursor:pointer; }
  .row .meta b { display:block; white-space:nowrap; overflow:hidden; text-overflow:ellipsis; }
  .row.active .meta b { color:#f5a623; }
  .row small { color:#8c92a4; display:block; white-space:nowrap; overflow:hidden; text-overflow:ellipsis; }
  .grid { display:grid; grid-template-columns:repeat(2, 1fr); gap:10px; margin-top:10px; }
  .alb { background:#151720; border:1px solid #282b3a; border-radius:10px; overflow:hidden; cursor:pointer; }
  .alb img { width:100%; aspect-ratio:1/1; object-fit:cover; display:block; background:#0e0f14; }
  .alb .info { padding:8px; }
  .alb .aname { font-size:12px; font-weight:700; white-space:nowrap; overflow:hidden; text-overflow:ellipsis; }
  .alb .aart { font-size:11px; color:#8c92a4; white-space:nowrap; overflow:hidden; text-overflow:ellipsis; margin-top:2px; }
  .lyrics { white-space:pre-wrap; line-height:1.75; font-size:15px; color:#d8dce8; text-align:center; padding:8px 4px; }
  .tab { display:none; }
  .tab.active { display:block; }
  .nav { position:fixed; bottom:0; left:0; right:0; background:#161822; border-top:1px solid #2b2f3f; display:flex; justify-content:space-around; padding:6px 4px; z-index:50; }
  .nav button { flex:1; background:transparent; border:none; color:#8c92a4; font-size:12px; padding:8px 4px; border-radius:8px; }
  .nav button.active { color:#f5a623; font-weight:800; background:#202332; }
</style>
</head>
<body>
<h1>HONEYCOMB REMOTE</h1>

<div id="tab-player" class="tab active">
  <div class="card">
    <img id="art" class="art" src="/api/art" onerror="this.style.opacity=0.2">
    <div id="title" class="title">Not Playing</div>
    <div id="sub" class="sub"></div>
    <div class="seek-row">
      <span id="tpos">0:00</span>
      <input id="seek" type="range" min="0" max="100" value="0" onchange="api('/api/seek?s='+this.value)">
      <span id="tdur">0:00</span>
    </div>
    <div class="controls">
      <button onclick="api('/api/prev')">⏮</button>
      <button id="pp" class="primary" onclick="api('/api/playpause')">▶</button>
      <button onclick="api('/api/next')">⏭</button>
    </div>
    <div class="seek-row" style="margin-top:16px">
      <span>🔊</span>
      <input id="vol" type="range" min="0" max="100" value="80" oninput="api('/api/volume?v='+this.value)">
      <span id="volTxt">80%</span>
    </div>
  </div>
</div>

<div id="tab-queue" class="tab">
  <div class="card">
    <div style="font-size:12px;color:#8c92a4;font-weight:700;margin-bottom:6px">PLAYING QUEUE</div>
    <div id="queue" class="list"></div>
  </div>
</div>

<div id="tab-browse" class="tab">
  <div class="card">
    <input id="q" type="search" placeholder="Search albums, artists, or tracks..." oninput="doBrowse(this.value)">
    <div id="results" class="list"></div>
    <div id="albums" class="grid"></div>
  </div>
</div>

<div id="tab-lyrics" class="tab">
  <div class="card">
    <div style="font-size:12px;color:#f5a623;font-weight:700;margin-bottom:8px;text-align:center">LYRICS</div>
    <div id="lyricsBox" class="lyrics">No lyrics loaded.</div>
  </div>
</div>

<div class="nav">
  <button id="nb-player" class="active" onclick="showTab('player')">🎵 Player</button>
  <button id="nb-queue" onclick="showTab('queue')">☰ Queue</button>
  <button id="nb-browse" onclick="showTab('browse')">💿 Browse</button>
  <button id="nb-lyrics" onclick="showTab('lyrics')">♪ Lyrics</button>
</div>

<script>
let lastTitle = '', albumsLoaded = false;
function fmt(s){ s=Math.max(0,Math.floor(s||0)); return Math.floor(s/60)+':'+String(s%60).padStart(2,'0'); }
function showTab(t){
  ['player','queue','browse','lyrics'].forEach(k=>{
    document.getElementById('tab-'+k).classList.toggle('active', k===t);
    document.getElementById('nb-'+k).classList.toggle('active', k===t);
  });
  if(t==='browse' && !albumsLoaded){ albumsLoaded=true; loadAlbums(''); }
  if(t==='lyrics') loadLyrics();
}
async function api(u){ await fetch(u); refresh(); }
async function loadLyrics(){
  try {
    const r = await (await fetch('/api/lyrics')).json();
    document.getElementById('lyricsBox').textContent = (r.lyrics && r.lyrics.trim()) ? r.lyrics : 'No lyrics found for this track.';
  } catch(e){}
}
async function loadAlbums(q){
  try {
    const list = await (await fetch('/api/albums?q='+encodeURIComponent(q))).json();
    const g = document.getElementById('albums'); g.innerHTML='';
    list.forEach(a=>{
      const c = document.createElement('div'); c.className='alb';
      const imgSrc = a.artHash ? ('/api/art-hash?h='+encodeURIComponent(a.artHash)) : '/api/art';
      c.innerHTML = '<img loading="lazy" src="'+imgSrc+'" onerror="this.style.opacity=0.15"><div class="info"><div class="aname"></div><div class="aart"></div></div>';
      c.querySelector('.aname').textContent = a.album;
      c.querySelector('.aart').textContent = a.artist + (a.year ? ' • '+a.year : '');
      c.onclick = ()=>{ api('/api/play-album?album='+encodeURIComponent(a.album)+'&artist='+encodeURIComponent(a.artist)); showTab('player'); };
      g.appendChild(c);
    });
  } catch(e){}
}
let stTimer;
function doBrowse(v){
  clearTimeout(stTimer);
  stTimer = setTimeout(async ()=>{
    loadAlbums(v);
    const el = document.getElementById('results'); el.innerHTML='';
    if(!v.trim()) return;
    const res = await (await fetch('/api/search?q='+encodeURIComponent(v))).json();
    res.slice(0,20).forEach(t=>{
      const d = document.createElement('div'); d.className='row';
      const m = document.createElement('div'); m.className='meta';
      m.innerHTML = '<b></b><small></small>';
      m.querySelector('b').textContent = t.title;
      m.querySelector('small').textContent = t.artist + ' — ' + t.album;
      m.onclick = ()=>{ api('/api/play?path='+encodeURIComponent(t.path)); showTab('player'); };
      const qb = document.createElement('button'); qb.className='mini'; qb.textContent='+Q';
      qb.onclick = ()=>api('/api/enqueue?path='+encodeURIComponent(t.path));
      d.appendChild(m); d.appendChild(qb); el.appendChild(d);
    });
  }, 240);
}
async function refresh(){
  try {
    const st = await (await fetch('/api/status')).json();
    document.getElementById('title').textContent = st.title || 'Not Playing';
    document.getElementById('sub').textContent = [st.artist, st.album].filter(Boolean).join(' — ');
    document.getElementById('pp').textContent = st.playing ? '⏸' : '▶';
    document.getElementById('vol').value = st.volume;
    document.getElementById('volTxt').textContent = st.volume + '%';
    const sk = document.getElementById('seek');
    sk.max = Math.max(1, Math.floor(st.dur || 1));
    sk.value = Math.floor(st.pos || 0);
    document.getElementById('tpos').textContent = fmt(st.pos);
    document.getElementById('tdur').textContent = fmt(st.dur);
    if (st.title !== lastTitle) {
      lastTitle = st.title;
      const img = document.getElementById('art');
      img.style.opacity = 1;
      img.src = '/api/art?t=' + Date.now();
      if (document.getElementById('tab-lyrics').classList.contains('active')) loadLyrics();
    }
    const qEl = document.getElementById('queue');
    qEl.innerHTML = '';
    const qList = st.queue || [];
    qList.forEach(it => {
      const d = document.createElement('div');
      d.className = 'row' + (it.idx === st.queueIndex ? ' active' : '');
      const m = document.createElement('div'); m.className = 'meta';
      m.innerHTML = '<b></b><small></small>';
      m.querySelector('b').textContent = (it.idx+1)+'. '+it.title;
      m.querySelector('small').textContent = it.artist;
      m.onclick = () => api('/api/queue?idx=' + it.idx);
      d.appendChild(m);
      if (it.idx > 0) {
        const up = document.createElement('button'); up.className='mini'; up.textContent='↑';
        up.onclick = () => api('/api/queue-move?from='+it.idx+'&to='+(it.idx-1));
        d.appendChild(up);
      }
      if (it.idx + 1 < qList.length) {
        const dn = document.createElement('button'); dn.className='mini'; dn.textContent='↓';
        dn.onclick = () => api('/api/queue-move?from='+it.idx+'&to='+(it.idx+1));
        d.appendChild(dn);
      }
      qEl.appendChild(d);
    });
  } catch(e) {}
}
refresh();
setInterval(refresh, 1500);
</script>
</body>
</html>)HTML";
}

} // namespace honeycomb
