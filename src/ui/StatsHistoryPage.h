#pragma once

#include "db/Database.h"

#include <QComboBox>
#include <QLabel>
#include <QTableWidget>
#include <QWidget>

namespace honeycomb {

class StatsHistoryPage : public QWidget {
    Q_OBJECT
public:
    explicit StatsHistoryPage(Database* db, QWidget* parent = nullptr);

    void refresh();

signals:
    void playTracksRequested(const QVector<honeycomb::Track>& tracks, int startIndex);
    void findArtistRequested(const QString& artist);
    void findAlbumRequested(const QString& album);

private:
    void populateStatTable(QTableWidget* table, const QVector<Database::StatItem>& items, bool showSub);

    Database* m_db = nullptr;
    QComboBox* m_periodCombo = nullptr;

    QLabel* m_playsVal = nullptr;
    QLabel* m_listenVal = nullptr;
    QLabel* m_tracksVal = nullptr;
    QLabel* m_albumsVal = nullptr;
    QLabel* m_artistsVal = nullptr;

    QTableWidget* m_topArtistsTable = nullptr;
    QTableWidget* m_topAlbumsTable = nullptr;
    QTableWidget* m_topTracksTable = nullptr;
    QTableWidget* m_topGenresTable = nullptr;
    QTableWidget* m_historyTable = nullptr;
    QTableWidget* m_forgottenTable = nullptr;

    QWidget* m_formatChart = nullptr;
    QWidget* m_decadeChart = nullptr;
    QWidget* m_genreChart = nullptr;
    QWidget* m_bitrateChart = nullptr;
    QWidget* m_monthlyChart = nullptr;
    QLabel* m_yearSummaryLabel = nullptr;

    QVector<Database::HistoryEntry> m_history;
    QVector<Track> m_forgottenGems;
};

} // namespace honeycomb
