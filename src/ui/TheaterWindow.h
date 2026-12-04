#pragma once

#include "audio/AudioEngine.h"
#include "core/Track.h"
#include "ui/ArtCache.h"
#include "ui/LyricsReader.h"
#include "ui/SpectrumWidget.h"

#include <QLabel>
#include <QListWidget>
#include <QPixmap>
#include <QPushButton>
#include <QSlider>
#include <QStringList>
#include <QTimer>
#include <QWidget>

namespace honeycomb {

class TheaterWindow : public QWidget {
    Q_OBJECT
public:
    explicit TheaterWindow(ArtCache* artCache, QWidget* parent = nullptr);

    void setTrack(const Track& track, const LyricsData& lyrics);
    void setFanartBackdrop(const QPixmap& fanart);
    void setPlaybackState(AudioEngine::State state);
    void setPositionSeconds(double posSec, double durSec);
    void setLyricsOffsetMs(int64_t offsetMs) { m_lyricsOffsetMs = offsetMs; }

    enum class VisualMode { Off = 0, CircularSpectrum, AuroraWaves, Starfield, Oscilloscope };

    static QString artistLogosDir();
    static QPixmap findArtistLogo(const QString& artistName, const QString& sampleTrackPath = QString());
    static QPixmap prepareLogoForDarkBg(const QPixmap& logo);
    static bool saveArtistLogo(const QString& artistName, const QString& srcImagePath);

signals:
    void playPauseRequested();
    void nextRequested();
    void prevRequested();
    void seekRequested(double posSec);
    void exitRequested();

protected:
    void paintEvent(QPaintEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    void updateActiveLyric(int64_t posMs);
    void loadSlideshowForTrack(const Track& track);
    void advanceSlideshow();
    void cycleVisualMode();
    void updateVisualButtonLabel();

    ArtCache* m_artCache = nullptr;
    QPixmap m_blurredBg;
    QPixmap m_slideshowBg;

    QPushButton* m_visualBtn = nullptr;
    QPushButton* m_slideshowBtn = nullptr;
    QLabel* m_logoLabel = nullptr;
    QLabel* m_artLabel = nullptr;
    QLabel* m_titleLabel = nullptr;
    QLabel* m_artistLabel = nullptr;
    QLabel* m_albumLabel = nullptr;
    QLabel* m_formatLabel = nullptr;
    QListWidget* m_lyricsList = nullptr;
    SpectrumWidget* m_spectrum = nullptr;

    QPushButton* m_playPauseBtn = nullptr;
    QSlider* m_seekSlider = nullptr;
    QLabel* m_timeLabel = nullptr;

    QTimer* m_slideshowTimer = nullptr;
    QTimer* m_visualTimer = nullptr;
    QStringList m_slideshowPaths;
    int m_slideshowIdx = 0;

    VisualMode m_visualMode = VisualMode::Off;
    double m_visualPhase = 0.0;
    bool m_isPlaying = false;
    LyricsData m_lyrics;
    int64_t m_lyricsOffsetMs = 0;
    int m_activeLyricRow = -1;
    double m_durationSec = 0.0;
    bool m_userSeeking = false;
};

} // namespace honeycomb
