#pragma once

#include <QHash>
#include <QProcess>
#include <QString>
#include <QVector>
#include <QWidget>

namespace honeycomb {

struct WaveformBookmark {
    int64_t id = 0;
    double positionSec = 0.0;
    QString label;
};

class WaveformWidget : public QWidget {
    Q_OBJECT
public:
    explicit WaveformWidget(QWidget* parent = nullptr);
    ~WaveformWidget() override;

    void setTrack(const QString& filePath, double durationSec);
    void setPositionSeconds(double seconds);
    void setDurationSeconds(double durationSec);
    void setLoopRange(double aSec, double bSec);
    void setBookmarks(const QVector<WaveformBookmark>& bookmarks);

signals:
    void seekRequested(double seconds);
    void addBookmarkAtRequested(double seconds);
    void deleteBookmarkRequested(int64_t bookmarkId);
    void setLoopARequested(double seconds);
    void setLoopBRequested(double seconds);
    void clearLoopRequested();

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    void startExtraction(const QString& filePath);
    void emitSeekAtX(int x);
    double secondsAtX(int x) const;
    int bookmarkIndexNearX(int x, int tolerancePx = 7) const;

    QString m_trackPath;
    double m_durationSec = 0.0;
    double m_positionSec = 0.0;
    double m_loopASec = -1.0;
    double m_loopBSec = -1.0;
    bool m_dragging = false;
    QVector<WaveformBookmark> m_bookmarks;

    QVector<float> m_peaks;
    QHash<QString, QVector<float>> m_cache;
    QProcess* m_proc = nullptr;
    QByteArray m_pcmBuffer;
    QString m_extractingPath;
};

} // namespace honeycomb
