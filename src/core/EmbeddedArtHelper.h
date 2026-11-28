#pragma once

#include <QByteArray>
#include <QPair>
#include <QPixmap>
#include <QString>
#include <QVector>

namespace honeycomb {

struct EmbeddedArtImage {
    QString typeName; // e.g. "Front Cover", "Back Cover", "Disc", "Booklet"
    QPixmap pixmap;
};

// Extract all embedded artworks from MP3 (ID3v2 APIC), FLAC, or MP4 audio files.
QVector<EmbeddedArtImage> extractAllEmbeddedArtworks(const QString& filePath);

// Append an extra artwork (e.g. Back Cover = 4, Leaflet = 5, Media/Disc = 6, Artist = 8) without removing Front Cover.
bool appendEmbeddedArtwork(const QString& filePath, const QByteArray& jpegBytes, int pictureType = 4);

} // namespace honeycomb
