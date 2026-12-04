#pragma once

#include <QDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QTextBrowser>
#include <QVector>

namespace honeycomb {

class HelpDialog : public QDialog {
    Q_OBJECT
public:
    explicit HelpDialog(QWidget* parent = nullptr);

private:
    struct Section {
        QString title;
        QString icon;
        QString htmlBody;
        QString plainSearchText;
    };

    void buildSections();
    void filterSections(const QString& query);
    void showSection(int sectionIndex, const QString& highlightTerm = QString());

    QLineEdit* m_searchEdit = nullptr;
    QListWidget* m_tocList = nullptr;
    QTextBrowser* m_browser = nullptr;
    QPushButton* m_prevBtn = nullptr;
    QPushButton* m_nextBtn = nullptr;
    QVector<Section> m_sections;
    QVector<int> m_visibleIndices;
};

} // namespace honeycomb
