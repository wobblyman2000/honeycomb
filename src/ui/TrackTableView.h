#pragma once

#include "core/Track.h"
#include "ui/HighlightRulesDialog.h"

#include <QAbstractTableModel>
#include <QTableView>
#include <QVector>

namespace honeycomb {

class TrackTableModel : public QAbstractTableModel {
    Q_OBJECT
public:
    explicit TrackTableModel(QObject* parent = nullptr);

    void setTracks(const QVector<Track>& tracks);
    void reloadHighlightRules();
    const QVector<Track>& tracks() const { return m_tracks; }

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    bool setData(const QModelIndex& index, const QVariant& value, int role = Qt::EditRole) override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
    void sort(int column, Qt::SortOrder order = Qt::AscendingOrder) override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    QStringList mimeTypes() const override;
    QMimeData* mimeData(const QModelIndexList& indexes) const override;

signals:
    void trackEdited(const honeycomb::Track& updatedTrack);

private:
    QVector<Track> m_tracks;
    QVector<HighlightRule> m_highlightRules;
};

class TrackTableView : public QTableView {
    Q_OBJECT
public:
    explicit TrackTableView(QWidget* parent = nullptr);

    void setTracks(const QVector<Track>& tracks);
    void reloadHighlightRules();
    void updateTrackRating(int64_t trackId, int rating);
    void updateTrackLoved(int64_t trackId, bool loved);
    void setAvailablePlaylists(const QVector<QPair<QString, QString>>& playlists) { m_playlists = playlists; }
    void setActiveStaticPlaylistId(const QString& playlistId);
    void setInboxMode(bool inbox) { m_inboxMode = inbox; }
    QStringList selectedTrackPaths() const;

signals:
    void trackActivated(const QVector<honeycomb::Track>& queue, int startIndex);
    void trackPlayNextRequested(const honeycomb::Track& track);
    void trackQueueRequested(const honeycomb::Track& track);
    void playMoreLikeThisRequested(const honeycomb::Track& track);
    void trackRatingChanged(int64_t trackId, int rating);
    void trackLovedToggled(int64_t trackId, bool loved);
    void trackInlineEdited(const honeycomb::Track& updatedTrack);
    void autoNumberTracksRequested(const QVector<honeycomb::Track>& tracks);
    void findArtistRequested(const QString& artist);
    void findTrackRequested(const QString& title);
    void editTagsRequested(const QVector<honeycomb::Track>& tracks);
    void autoTagTracksRequested(const QVector<honeycomb::Track>& tracks);
    void identifyTracksRequested(const QVector<honeycomb::Track>& tracks);
    void autoTagFromFilenameRequested(const QVector<honeycomb::Track>& tracks);
    void batchTagToolsRequested(const QVector<honeycomb::Track>& tracks);
    void setCustomTagRequested(const QVector<honeycomb::Track>& tracks);
    void organizeTracksRequested(const QVector<honeycomb::Track>& tracks);
    void convertTracksRequested(const QVector<honeycomb::Track>& tracks);
    void analyzeReplayGainTracksRequested(const QVector<honeycomb::Track>& tracks);
    void groupAsSinglesChartRequested(const QVector<honeycomb::Track>& tracks);
    void addToPlaylistRequested(const QString& playlistId, const QStringList& trackPaths);
    void addToNewPlaylistRequested(const QStringList& trackPaths);
    void removeFromPlaylistRequested(const QString& playlistId, int row);
    void movePlaylistTrackRequested(const QString& playlistId, int fromRow, int toRow);
    void promoteFromInboxRequested(const QStringList& trackPaths);
    void removeFromInboxRequested(const QStringList& trackPaths);

protected:
    void contextMenuEvent(QContextMenuEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dropEvent(QDropEvent* event) override;

private:
    void applyDefaultColumns();
    void saveHeaderState();
    void showHeaderContextMenu(const QPoint& pos);

    TrackTableModel* m_model = nullptr;
    QVector<QPair<QString, QString>> m_playlists;
    QString m_activePlaylistId;
    bool m_inboxMode = false;
};

} // namespace honeycomb
