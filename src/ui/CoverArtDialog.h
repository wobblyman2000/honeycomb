#pragma once

#include "core/Track.h"

#include <QByteArray>
#include <QCheckBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QNetworkAccessManager>
#include <QPushButton>
#include <QVector>

namespace honeycomb {

class CoverArtDialog : public QDialog {
    Q_OBJECT
public:
    explicit CoverArtDialog(const QString& artist,
                            const QString& album,
                            const QString& albumFolder,
                            const QString& artCacheDir,
                            QWidget* parent = nullptr);

    QString appliedArtHash() const { return m_appliedArtHash; }
    QByteArray appliedImageBytes() const { return m_appliedBytes; }
    bool embedInFiles() const { return m_embedCheck && m_embedCheck->isChecked(); }

private:
    struct ArtResult {
        QString title;
        QString source;
        QString thumbUrl;
        QString fullUrl;
        QString resolution;
    };

    void startSearch();
    void searchItunes(const QString& term);
    void searchMusicBrainz(const QString& artist, const QString& album);
    void addResultCard(const ArtResult& res);
    void applySelectedArtwork();

    QString m_albumFolder;
    QString m_artCacheDir;
    QString m_appliedArtHash;
    QByteArray m_appliedBytes;

    QNetworkAccessManager* m_nam = nullptr;
    QLineEdit* m_artistEdit = nullptr;
    QLineEdit* m_albumEdit = nullptr;
    QPushButton* m_searchBtn = nullptr;
    QListWidget* m_resultsList = nullptr;
    QCheckBox* m_embedCheck = nullptr;
    QLabel* m_statusLabel = nullptr;
    QPushButton* m_applyBtn = nullptr;
    QVector<ArtResult> m_results;
};

} // namespace honeycomb
