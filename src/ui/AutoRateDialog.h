#pragma once

#include "core/Track.h"
#include "db/Database.h"

#include <QCheckBox>
#include <QDialog>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QVector>

namespace honeycomb {

class AutoRateDialog : public QDialog {
    Q_OBJECT
public:
    explicit AutoRateDialog(Database* db, QWidget* parent = nullptr);

    bool hasChanges() const { return m_appliedCount > 0; }

private:
    struct Candidate {
        Track track;
        int suggestedRating = 0; // 0..10 half-star units
    };

    void recompute();
    void applyChecked();

    Database* m_db = nullptr;
    QCheckBox* m_onlyUnratedCheck = nullptr;
    QCheckBox* m_lovedFiveStarCheck = nullptr;
    QLabel* m_summaryLabel = nullptr;
    QTableWidget* m_table = nullptr;
    QPushButton* m_applyBtn = nullptr;

    QVector<Track> m_allTracks;
    QVector<Candidate> m_candidates;
    int m_appliedCount = 0;
};

} // namespace honeycomb
