#pragma once

#include "db/Database.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>

namespace honeycomb {

class TagCleanupDialog : public QDialog {
    Q_OBJECT
public:
    explicit TagCleanupDialog(Database* db, QWidget* parent = nullptr);

    bool wasModified() const { return m_modified; }

private:
    void reloadTable();
    void applyFilter();
    void updateTargetFromSelection();
    void mergeSelected();
    static QString normalizeKey(const QString& s);

    Database* m_db = nullptr;
    bool m_modified = false;

    QComboBox* m_fieldCombo = nullptr;
    QLineEdit* m_filterEdit = nullptr;
    QCheckBox* m_dupsOnlyCheck = nullptr;
    QTableWidget* m_table = nullptr;
    QLineEdit* m_targetEdit = nullptr;
    QCheckBox* m_writeFilesCheck = nullptr;
    QPushButton* m_mergeBtn = nullptr;
    QLabel* m_statusLabel = nullptr;

    struct RowEntry {
        QString value;
        int count = 0;
        QString normKey;
        int clusterSize = 1;
    };
    QVector<RowEntry> m_entries;
};

} // namespace honeycomb
