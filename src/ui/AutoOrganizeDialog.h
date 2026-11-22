#pragma once

#include "core/Track.h"
#include "db/Database.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QTableWidget>
#include <QVector>

namespace honeycomb {

class AutoOrganizeDialog : public QDialog {
    Q_OBJECT
public:
    explicit AutoOrganizeDialog(const QVector<Track>& tracks,
                                Database* db,
                                const QString& defaultDestRoot,
                                QWidget* parent = nullptr);

    int movedCount() const { return m_movedCount; }

private:
    struct MovePlan {
        Track track;
        QString oldPath;
        QString newPath;
    };

    void rebuildPreview();
    QString expandTemplate(const Track& t, const QString& tmpl) const;
    void executeOrganize();

    QVector<Track> m_tracks;
    QVector<MovePlan> m_plans;
    Database* m_db = nullptr;
    int m_movedCount = 0;

    QLineEdit* m_destRootEdit = nullptr;
    QComboBox* m_templateCombo = nullptr;
    QCheckBox* m_copyInsteadCheck = nullptr;
    QCheckBox* m_cleanEmptyDirsCheck = nullptr;
    QTableWidget* m_previewTable = nullptr;
    QLabel* m_statusLabel = nullptr;
};

} // namespace honeycomb
