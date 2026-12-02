#pragma once

#include <QMap>
#include <QString>
#include <cstdint>

namespace honeycomb {

struct Track {
    int64_t id = 0;
    QString path;
    QString title;
    QString artist;
    QString albumArtist;
    QString album;
    QString genre;
    int year = 0;
    int trackNumber = 0;
    int discNumber = 1;
    QString discSubtitle;
    int64_t durationMs = 0;
    int bitrate = 0;
    int sampleRate = 0;
    QString format;
    int rating = 0; // 0..10 (half-star units: 0 = unrated, 1 = 0.5★, ..., 10 = 5.0★)
    int playCount = 0;
    int skipCount = 0;
    bool isLoved = false;
    int64_t dateAdded = 0; // Unix timestamp (seconds)
    int64_t lastPlayed = 0;
    bool isCompilation = false;
    QString albumType;
    QString mood;
    int bpm = 0;
    QString composer;
    QString grouping;
    QString comment;
    QString publisher;
    double startTimeSec = 0.0;
    double stopTimeSec = 0.0;
    int64_t fileMtime = 0;
    int64_t fileSize = 0;
    QMap<QString, QString> customTags;
    QString artHash;
};

inline QString stripLeadingArticle(const QString& s) {
    const QString t = s.trimmed();
    if (t.startsWith("The ", Qt::CaseInsensitive) && t.size() > 4) return t.mid(4);
    if (t.startsWith("An ", Qt::CaseInsensitive) && t.size() > 3) return t.mid(3);
    if (t.startsWith("A ", Qt::CaseInsensitive) && t.size() > 2) return t.mid(2);
    return t;
}

inline QString formatStarRating(int halfStars) {
    const int hs = qBound(0, halfStars, 10);
    if (hs == 0) return QStringLiteral("☆☆☆☆☆");
    QString out;
    out.reserve(5);
    for (int i = 0; i < 5; ++i) {
        const int rem = hs - i * 2;
        if (rem >= 2) out += QChar(0x2605);      // ★
        else if (rem == 1) out += QChar(0x00BD); // ½
        else out += QChar(0x2606);               // ☆
    }
    return out;
}

struct Album {
    QString album;
    QString albumArtist;
    int year = 0;
    QString genre;
    bool isCompilation = false;
    QString albumType;
    int trackCount = 0;
    int discCount = 1;
    int64_t totalDurationMs = 0;
    QString artHash;
    QString firstTrackPath;
    QString folderPath; // populated when grouped by parent folder
};

} // namespace honeycomb
