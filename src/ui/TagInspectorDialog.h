#pragma once

#include <QDialog>
#include <QLabel>
#include <QString>
#include <QTableWidget>

namespace honeycomb {

class TagInspectorDialog : public QDialog {
    Q_OBJECT
public:
    explicit TagInspectorDialog(const QString& filePath, QWidget* parent = nullptr);

    bool savedChanges() const { return m_saved; }

private:
    void loadTags();
    void onAddTag();
    void onDeleteSelected();
    void onStripJunk();
    void onSave();

    QString m_filePath;
    bool m_saved = false;

    QLabel* m_fileInfoLabel = nullptr;
    QLabel* m_unsupportedLabel = nullptr;
    QTableWidget* m_table = nullptr;
};

} // namespace honeycomb
