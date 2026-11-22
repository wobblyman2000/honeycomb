#pragma once

#include "core/Track.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QTableWidget>
#include <QVector>

namespace honeycomb {

class AutoTagFilenameDialog : public QDialog {
    Q_OBJECT
public:
    explicit AutoTagFilenameDialog(const QVector<Track>& tracks, QWidget* parent = nullptr);

    const QVector<Track>& updatedTracks() const { return m_updated; }

private:
    void rebuildPreview();
    Track parseTrackWithPattern(const Track& orig, const QString& pattern, bool onlyEmpty) const;

    QVector<Track> m_original;
    QVector<Track> m_updated;

    QComboBox* m_patternCombo = nullptr;
    QCheckBox* m_onlyEmptyCheck = nullptr;
    QTableWidget* m_previewTable = nullptr;
    QLabel* m_statusLabel = nullptr;
};

} // namespace honeycomb
