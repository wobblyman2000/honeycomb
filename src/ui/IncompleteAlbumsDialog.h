#pragma once

#include "core/Track.h"

#include <QDialog>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QVector>

namespace honeycomb {

class IncompleteAlbumsDialog : public QDialog {
    Q_OBJECT
public:
    explicit IncompleteAlbumsDialog(const QVector<Track>& allTracks, QWidget* parent = nullptr);

signals:
    void editTracksRequested(const QVector<honeycomb::Track>& tracks);

private:
    struct Finding {
        QString albumArtist;
        QString album;
        int discNumber = 1;
        int trackCount = 0;
        QString issue;
        QString folderPath;
        QVector<Track> tracks;
    };

    void runAudit(const QVector<Track>& allTracks);

    QLabel* m_summaryLabel = nullptr;
    QTableWidget* m_table = nullptr;
    QVector<Finding> m_findings;
};

} // namespace honeycomb
