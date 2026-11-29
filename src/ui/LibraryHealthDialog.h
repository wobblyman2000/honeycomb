#pragma once

#include "core/Track.h"
#include "db/Database.h"

#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QTabWidget>
#include <QTableWidget>
#include <QVector>

namespace honeycomb {

class LibraryHealthDialog : public QDialog {
    Q_OBJECT
public:
    explicit LibraryHealthDialog(Database* db, QWidget* parent = nullptr);

signals:
    void libraryModified();
    void editTagsRequested(const QVector<Track>& tracks);
    void findCoverArtRequested(const Album& album);

private:
    void runScan();
    void populateDuplicates();
    void populateMissingFiles();
    void populateUntagged();
    void populateMissingArt();
    void populateMissingAlbumTracks();

    void selectLowerQualityDuplicates();
    void removeSelectedDuplicates(bool moveFilesToTrash);
    void pruneAllMissingFiles();

    Database* m_db = nullptr;
    QVector<Track> m_allTracks;

    QTabWidget* m_tabs = nullptr;
    QLabel* m_summaryLabel = nullptr;

    // Tab 1: Duplicates
    QComboBox* m_dupModeCombo = nullptr;
    QTableWidget* m_dupTable = nullptr;
    QVector<Track> m_dupRows;
    QVector<bool> m_dupIsBest;

    // Tab 2: Missing Files
    QTableWidget* m_missingTable = nullptr;
    QStringList m_missingPaths;

    // Tab 3: Untagged Tracks
    QTableWidget* m_untaggedTable = nullptr;
    QVector<Track> m_untaggedTracks;

    // Tab 4: Missing Cover Art
    QTableWidget* m_missingArtTable = nullptr;
    QVector<Album> m_missingArtAlbums;

    // Tab 5: Missing Album Tracks (Gaps)
    QTableWidget* m_missingTrackGapsTable = nullptr;
};

} // namespace honeycomb
