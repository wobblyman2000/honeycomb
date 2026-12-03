#pragma once

#include "core/Track.h"
#include "db/Database.h"

#include <QDialog>
#include <QLabel>
#include <QTableWidget>
#include <QVector>

namespace honeycomb {

class DuplicateFinderDialog : public QDialog {
    Q_OBJECT
public:
    explicit DuplicateFinderDialog(Database* db, QWidget* parent = nullptr);

    bool libraryModified() const { return m_modified; }

private:
    void scanDuplicates();
    void selectLowerQuality();
    void uncheckAll();
    void removeChecked(bool moveToTrash);

    struct DupRow {
        Track track;
        int groupIndex = 0;
        bool isBest = false;
        int qualityScore = 0;
    };

    Database* m_db = nullptr;
    QLabel* m_summaryLabel = nullptr;
    QTableWidget* m_table = nullptr;
    QVector<DupRow> m_rows;
    bool m_modified = false;
};

} // namespace honeycomb
