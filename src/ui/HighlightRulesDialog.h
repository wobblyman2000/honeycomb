#pragma once

#include "core/Track.h"

#include <QColor>
#include <QDialog>
#include <QTableWidget>
#include <QVector>

namespace honeycomb {

struct HighlightRule {
    bool enabled = true;
    QString name;
    QString field;   // rating, format, bitrate, genre, year, playCount, bpm, artwork
    QString op;      // >=, <=, ==, contains, missing
    QString value;
    QColor textColor;
    QColor bgColor;
};

class HighlightRulesDialog : public QDialog {
    Q_OBJECT
public:
    explicit HighlightRulesDialog(QWidget* parent = nullptr);

    static QVector<HighlightRule> loadRules();
    static void saveRules(const QVector<HighlightRule>& rules);
    static bool matchesRule(const HighlightRule& r, const Track& t);
    static bool evaluateTrack(const QVector<HighlightRule>& rules,
                              const Track& t,
                              QColor& outText,
                              QColor& outBg);

private:
    void rebuildTable();
    void addRule();
    void deleteSelected();
    void pickColor(int row, bool isBg);

    QVector<HighlightRule> m_rules;
    QTableWidget* m_table = nullptr;
};

} // namespace honeycomb
