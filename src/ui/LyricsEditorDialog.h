#pragma once

#include "core/Track.h"

#include <QDialog>
#include <QLabel>
#include <QPlainTextEdit>
#include <functional>

namespace honeycomb {

class LyricsEditorDialog : public QDialog {
    Q_OBJECT
public:
    explicit LyricsEditorDialog(const Track& track,
                                const QString& initialLyricsText,
                                std::function<double()> currentPosSecProvider,
                                QWidget* parent = nullptr);

    bool savedChanges() const { return m_saved; }

private:
    void shiftTimestampsMs(int deltaMs);
    void stampCurrentLine();
    void saveToLrcFile();
    void saveEmbeddedTag();

    Track m_track;
    std::function<double()> m_posProvider;
    QPlainTextEdit* m_editor = nullptr;
    QLabel* m_statusLabel = nullptr;
    bool m_saved = false;
};

} // namespace honeycomb
