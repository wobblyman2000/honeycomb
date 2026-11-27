#pragma once

#include "core/Track.h"
#include "db/Database.h"

#include <QCheckBox>
#include <QDialog>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QProgressBar>
#include <QPushButton>
#include <QTableWidget>
#include <QVector>

namespace honeycomb {

class BatchCoverArtDialog : public QDialog {
    Q_OBJECT
public:
    explicit BatchCoverArtDialog(Database* db,
                                 const QString& artCacheDir,
                                 QWidget* parent = nullptr);

    bool hasChanges() const { return m_appliedCount > 0; }

private:
    struct PendingAlbum {
        Album album;
        QByteArray fetchedBytes;
        QString status = "Pending";
    };

    void scanMissingAlbums();
    void startFetching();
    void stopFetching();
    void fetchNext();
    void applyCheckedCovers();

    Database* m_db = nullptr;
    QString m_artCacheDir;
    QNetworkAccessManager* m_nam = nullptr;

    QLabel* m_summaryLabel = nullptr;
    QCheckBox* m_embedFilesCheck = nullptr;
    QCheckBox* m_saveFolderJpgCheck = nullptr;
    QTableWidget* m_table = nullptr;
    QProgressBar* m_progress = nullptr;
    QPushButton* m_fetchBtn = nullptr;
    QPushButton* m_stopBtn = nullptr;
    QPushButton* m_applyBtn = nullptr;

    QVector<PendingAlbum> m_items;
    int m_fetchIndex = 0;
    bool m_fetching = false;
    bool m_stopRequested = false;
    int m_appliedCount = 0;
};

} // namespace honeycomb
