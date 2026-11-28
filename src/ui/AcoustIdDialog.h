#pragma once

#include "core/Track.h"
#include "db/Database.h"

#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkAccessManager>
#include <QProgressBar>
#include <QPushButton>
#include <QTableWidget>
#include <QVector>

namespace honeycomb {

class AcoustIdDialog : public QDialog {
    Q_OBJECT
public:
    explicit AcoustIdDialog(Database* db,
                            const QVector<Track>& tracks,
                            QWidget* parent = nullptr);

    bool hasChanges() const { return m_appliedCount > 0; }

private:
    struct MatchRow {
        Track track;
        QString newTitle;
        QString newArtist;
        QString newAlbum;
        int newYear = 0;
        double score = 0.0;
        bool matched = false;
    };

    void startScan();
    void stopScan();
    void processNext();
    void lookupFingerprint(int rowIdx, int durationSec, const QString& fingerprint);
    void applyCheckedTags();

    Database* m_db = nullptr;
    QNetworkAccessManager* m_nam = nullptr;
    QVector<MatchRow> m_rows;

    QLineEdit* m_apiKeyEdit = nullptr;
    QLabel* m_statusLabel = nullptr;
    QTableWidget* m_table = nullptr;
    QProgressBar* m_progress = nullptr;
    QPushButton* m_scanBtn = nullptr;
    QPushButton* m_stopBtn = nullptr;
    QPushButton* m_applyBtn = nullptr;

    int m_index = 0;
    bool m_running = false;
    bool m_stopRequested = false;
    int m_appliedCount = 0;
};

} // namespace honeycomb
