#pragma once

#include "core/Track.h"
#include "db/Database.h"
#include "ui/ArtCache.h"

#include <QComboBox>
#include <QDialog>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QTabWidget>
#include <QVector>

namespace honeycomb {

class CratePickerDialog : public QDialog {
    Q_OBJECT
public:
    explicit CratePickerDialog(Database* db,
                               ArtCache* artCache,
                               QWidget* parent = nullptr);

signals:
    void playAlbumRequested(const honeycomb::Album& album);
    void queueAlbumRequested(const honeycomb::Album& album);

private:
    struct CrateAlbum {
        Album info;
        int totalPlays = 0;
        int maxRating = 0;
        bool hasLoved = false;
        int64_t lastPlayedAt = 0;
    };

    void loadCatalog();
    void populateRandomGrid();
    void populateForgottenGrid();
    void populateNeverPlayedGrid();
    void renderCards(QGridLayout* grid, QWidget* parentContainer, const QVector<CrateAlbum>& items, const QString& emptyMsg);

    Database* m_db = nullptr;
    ArtCache* m_artCache = nullptr;
    QVector<CrateAlbum> m_catalog;

    QComboBox* m_genreCombo = nullptr;
    QComboBox* m_decadeCombo = nullptr;
    QComboBox* m_typeCombo = nullptr;

    QWidget* m_randomContainer = nullptr;
    QGridLayout* m_randomGrid = nullptr;
    QWidget* m_forgottenContainer = nullptr;
    QGridLayout* m_forgottenGrid = nullptr;
    QWidget* m_unplayedContainer = nullptr;
    QGridLayout* m_unplayedGrid = nullptr;
};

} // namespace honeycomb
