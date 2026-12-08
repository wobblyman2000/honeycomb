#pragma once

#include <QDialog>
#include <QLabel>
#include <QListWidget>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QScrollArea>
#include <QStackedWidget>
#include <QStringList>

namespace honeycomb {

class AlbumExtrasDialog : public QDialog {
    Q_OBJECT
public:
    explicit AlbumExtrasDialog(const QStringList& files, const QString& albumTitle = QString(),
                               QWidget* parent = nullptr);

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void showFileAt(int row);
    void updateImageDisplay();
    static bool isImageFile(const QString& path);
    static bool isPdfFile(const QString& path);

    QStringList m_files;
    QListWidget* m_list = nullptr;
    QStackedWidget* m_stack = nullptr;

    // Page 0: Image viewer
    QScrollArea* m_imgScroll = nullptr;
    QLabel* m_imgLabel = nullptr;
    QLabel* m_imgMetaLabel = nullptr;
    QPixmap m_currentPixmap;
    double m_zoomFactor = 0.0; // 0.0 = fit to viewport

    // Page 1: Text/Log viewer
    QPlainTextEdit* m_textView = nullptr;

    // Page 2: PDF page
    QLabel* m_pdfPreviewLabel = nullptr;
    QLabel* m_pdfInfoLabel = nullptr;

    QLabel* m_pathLabel = nullptr;
    QString m_currentPath;
};

} // namespace honeycomb
