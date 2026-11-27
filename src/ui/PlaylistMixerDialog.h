#pragma once

#include "core/Collection.h"
#include "core/Track.h"
#include "db/Database.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QVector>

namespace honeycomb {

class PlaylistMixerDialog : public QDialog {
    Q_OBJECT
public:
    explicit PlaylistMixerDialog(Database* db,
                                 const QVector<Collection>& collections,
                                 const QVector<Database::Playlist>& playlists,
                                 QWidget* parent = nullptr);

    QVector<Track> generatedTracks() const { return m_generated; }
    bool playImmediately() const { return m_playNow; }
    QString savedPlaylistId() const { return m_savedPlaylistId; }

private:
    struct SourceOption {
        QString label;
        QString kind; // "collection", "playlist", "genre", "decade"
        QString key;
    };

    struct SourceRow {
        QWidget* container = nullptr;
        QComboBox* sourceCombo = nullptr;
        QSpinBox* weightSpin = nullptr;
    };

    void addSourceRow(int defaultOptionIdx = 0, int defaultWeight = 50);
    QVector<Track> fetchTracksForOption(const SourceOption& opt) const;
    QVector<Track> buildMix();
    void updateTotalWeightLabel();

    Database* m_db = nullptr;
    QVector<Collection> m_collections;
    QVector<Database::Playlist> m_playlists;
    QVector<SourceOption> m_options;

    QVBoxLayout* m_rowsLayout = nullptr;
    QVector<SourceRow> m_rows;
    QLabel* m_weightSummaryLabel = nullptr;

    QSpinBox* m_targetCountSpin = nullptr;
    QSpinBox* m_artistGapSpin = nullptr;
    QCheckBox* m_excludeLowRatedCheck = nullptr;
    QCheckBox* m_preferUnplayedCheck = nullptr;

    QVector<Track> m_generated;
    bool m_playNow = false;
    QString m_savedPlaylistId;
};

} // namespace honeycomb
