#pragma once

#include "db/Database.h"

#include <QCheckBox>
#include <QDialog>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QStringList>
#include <QTimer>

namespace honeycomb {

class BatchArtistLinksDialog : public QDialog {
    Q_OBJECT
public:
    explicit BatchArtistLinksDialog(Database* db,
                                    const QStringList& artists,
                                    QWidget* parent = nullptr);
    ~BatchArtistLinksDialog() override;

private:
    void startBatch();
    void stopBatch();
    void processNext();
    void fetchRelationsForMbid(const QString& artistName, const QString& mbid);

    Database* m_db = nullptr;
    QStringList m_allArtists;
    QStringList m_queue;
    QNetworkAccessManager* m_nam = nullptr;
    QTimer* m_rateTimer = nullptr;

    QCheckBox* m_skipLinkedCheck = nullptr;
    QProgressBar* m_progress = nullptr;
    QLabel* m_statusLabel = nullptr;
    QPlainTextEdit* m_logView = nullptr;
    QPushButton* m_startBtn = nullptr;

    bool m_running = false;
    int m_processed = 0;
    int m_totalQueued = 0;
    int m_linksAdded = 0;
};

} // namespace honeycomb
