#pragma once

#include "core/Track.h"

#include <QObject>
#include <QTcpServer>
#include <QVector>
#include <functional>

namespace honeycomb {

class WebRemoteServer : public QObject {
    Q_OBJECT
public:
    struct StatusSnapshot {
        QString title;
        QString artist;
        QString album;
        QString artFilePath;
        bool playing = false;
        double positionSec = 0.0;
        double durationSec = 0.0;
        int volume = 80;
        int queueIndex = -1;
        QVector<Track> queue;
    };

    explicit WebRemoteServer(QObject* parent = nullptr);
    ~WebRemoteServer() override;

    bool start(quint16 port = 8765);
    void stop();
    bool isRunning() const { return m_server && m_server->isListening(); }
    quint16 port() const { return m_server ? m_server->serverPort() : 0; }
    QString localUrl() const;

    void setStatusProvider(std::function<StatusSnapshot()> fn) { m_statusFn = std::move(fn); }
    void setSearchProvider(std::function<QVector<Track>(const QString&)> fn) { m_searchFn = std::move(fn); }
    void setAlbumsProvider(std::function<QVector<Album>(const QString&)> fn) { m_albumsFn = std::move(fn); }
    void setArtHashPathProvider(std::function<QString(const QString&)> fn) { m_artHashFn = std::move(fn); }
    void setLyricsProvider(std::function<QString()> fn) { m_lyricsFn = std::move(fn); }

signals:
    void playPauseRequested();
    void nextRequested();
    void prevRequested();
    void volumeChangeRequested(int vol);
    void seekSecondsRequested(double sec);
    void playTrackPathRequested(const QString& path);
    void enqueueTrackPathRequested(const QString& path);
    void playAlbumRequested(const QString& album, const QString& artist);
    void playQueueIndexRequested(int index);
    void moveQueueIndexRequested(int fromIndex, int toIndex);

private:
    void handleConnection();
    void handleHttpRequest(QTcpSocket* sock, const QByteArray& raw);
    void sendResponse(QTcpSocket* sock, int code, const QByteArray& contentType, const QByteArray& body);
    QByteArray buildWebUiHtml() const;

    QTcpServer* m_server = nullptr;
    std::function<StatusSnapshot()> m_statusFn;
    std::function<QVector<Track>(const QString&)> m_searchFn;
    std::function<QVector<Album>(const QString&)> m_albumsFn;
    std::function<QString(const QString&)> m_artHashFn;
    std::function<QString()> m_lyricsFn;
};

} // namespace honeycomb
