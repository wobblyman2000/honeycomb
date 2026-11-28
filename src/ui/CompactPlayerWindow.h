#pragma once

#include "core/Track.h"
#include "ui/ArtCache.h"

#include <QLabel>
#include <QPoint>
#include <QPushButton>
#include <QSlider>
#include <QWidget>

namespace honeycomb {

class CompactPlayerWindow : public QWidget {
    Q_OBJECT
public:
    explicit CompactPlayerWindow(ArtCache* artCache, QWidget* parent = nullptr);

    void setTrack(const Track& track);
    void setPlaying(bool playing);
    void setPosition(double posSec, double durSec);
    void setVolume(int vol);

signals:
    void prevClicked();
    void playPauseClicked();
    void nextClicked();
    void seekRequested(double sec);
    void volumeChanged(int vol);
    void restoreMainRequested();

protected:
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;

private:
    ArtCache* m_artCache = nullptr;
    QLabel* m_artLabel = nullptr;
    QLabel* m_titleLabel = nullptr;
    QLabel* m_subLabel = nullptr;
    QPushButton* m_playBtn = nullptr;
    QSlider* m_seekSlider = nullptr;
    QLabel* m_timeLabel = nullptr;
    QSlider* m_volSlider = nullptr;

    double m_durationSec = 0.0;
    bool m_userSeeking = false;
    QPoint m_dragOffset;
};

} // namespace honeycomb
