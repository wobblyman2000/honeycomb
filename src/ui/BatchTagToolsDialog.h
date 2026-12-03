#pragma once

#include "core/Track.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QTableWidget>
#include <QVector>

namespace honeycomb {

class BatchTagToolsDialog : public QDialog {
    Q_OBJECT
public:
    explicit BatchTagToolsDialog(const QVector<Track>& tracks, QWidget* parent = nullptr);

    const QVector<Track>& updatedTracks() const { return m_updated; }

private:
    void rebuildPreview();
    QString transformString(const QString& in) const;

    QVector<Track> m_original;
    QVector<Track> m_updated;

    QComboBox* m_modeCombo = nullptr;
    QComboBox* m_fieldCombo = nullptr;
    QComboBox* m_field2Combo = nullptr;
    QLineEdit* m_findEdit = nullptr;
    QLineEdit* m_replaceEdit = nullptr;
    QCheckBox* m_caseSensitiveCheck = nullptr;
    QCheckBox* m_regexCheck = nullptr;
    QTableWidget* m_previewTable = nullptr;
    QLabel* m_statusLabel = nullptr;
};

} // namespace honeycomb
