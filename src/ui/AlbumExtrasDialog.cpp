#include "ui/AlbumExtrasDialog.h"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeyEvent>
#include <QProcess>
#include <QPushButton>
#include <QSplitter>
#include <QTemporaryDir>
#include <QUrl>
#include <QVBoxLayout>

namespace honeycomb {

namespace {
QString formatFileSize(qint64 bytes) {
    if (bytes >= 1024 * 1024) return QString("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 2);
    if (bytes >= 1024) return QString("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
    return QString("%1 B").arg(bytes);
}
} // namespace

bool AlbumExtrasDialog::isImageFile(const QString& path) {
    const QString ext = QFileInfo(path).suffix().toLower();
    return ext == "jpg" || ext == "jpeg" || ext == "png" || ext == "webp" || ext == "bmp";
}

bool AlbumExtrasDialog::isPdfFile(const QString& path) {
    return QFileInfo(path).suffix().compare("pdf", Qt::CaseInsensitive) == 0;
}

AlbumExtrasDialog::AlbumExtrasDialog(const QStringList& files, const QString& albumTitle, QWidget* parent)
    : QDialog(parent), m_files(files) {
    setWindowTitle(albumTitle.isEmpty()
                       ? QStringLiteral("Album Booklet, Artwork & Liner Notes")
                       : QString("Album Extras — %1").arg(albumTitle));
    resize(980, 680);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(10, 10, 10, 10);
    root->setSpacing(8);

    auto* splitter = new QSplitter(Qt::Horizontal, this);

    // Left: file list with thumbnails for images
    m_list = new QListWidget(splitter);
    m_list->setIconSize(QSize(44, 44));
    m_list->setMinimumWidth(220);
    m_list->setStyleSheet(
        "QListWidget { background: #14161e; border: 1px solid #2b2f3f; border-radius: 6px; padding: 4px; }"
        "QListWidget::item { padding: 6px 8px; border-radius: 4px; }"
        "QListWidget::item:selected { background: #2d3247; color: #f5a623; }");

    for (const QString& f : m_files) {
        const QFileInfo fi(f);
        QString prefix = "📄 ";
        if (isPdfFile(f)) prefix = "📖 ";
        else if (isImageFile(f)) prefix = "🖼 ";

        const QString parentName = fi.dir().dirName();
        QString label = prefix + fi.fileName();
        if (!parentName.isEmpty()) {
            const QString lowerP = parentName.toLower();
            if (lowerP.contains("scan") || lowerP.contains("art") || lowerP.contains("cover") ||
                lowerP.contains("booklet") || lowerP.contains("liner")) {
                label += QString("  [%1]").arg(parentName);
            }
        }
        auto* item = new QListWidgetItem(label, m_list);
        item->setToolTip(f);
        if (isImageFile(f)) {
            QPixmap px(f);
            if (!px.isNull()) {
                item->setIcon(QIcon(px.scaled(44, 44, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
            }
        }
    }

    // Right: stacked preview
    m_stack = new QStackedWidget(splitter);

    // Page 0: Image gallery viewer
    auto* imgPage = new QWidget(m_stack);
    auto* imgLay = new QVBoxLayout(imgPage);
    imgLay->setContentsMargins(0, 0, 0, 0);
    imgLay->setSpacing(6);

    auto* imgTools = new QHBoxLayout();
    auto* prevBtn = new QPushButton("◀ Prev", imgPage);
    auto* nextBtn = new QPushButton("Next ▶", imgPage);
    auto* fitBtn = new QPushButton("Fit", imgPage);
    auto* actualBtn = new QPushButton("100%", imgPage);
    auto* zoomOutBtn = new QPushButton("−", imgPage);
    auto* zoomInBtn = new QPushButton("+", imgPage);
    zoomOutBtn->setFixedWidth(30);
    zoomInBtn->setFixedWidth(30);
    m_imgMetaLabel = new QLabel(imgPage);
    m_imgMetaLabel->setStyleSheet("color: #8c92a4; font-size: 11px;");
    imgTools->addWidget(prevBtn);
    imgTools->addWidget(nextBtn);
    imgTools->addSpacing(8);
    imgTools->addWidget(fitBtn);
    imgTools->addWidget(actualBtn);
    imgTools->addWidget(zoomOutBtn);
    imgTools->addWidget(zoomInBtn);
    imgTools->addStretch();
    imgTools->addWidget(m_imgMetaLabel);
    imgLay->addLayout(imgTools);

    m_imgScroll = new QScrollArea(imgPage);
    m_imgScroll->setWidgetResizable(true);
    m_imgScroll->setAlignment(Qt::AlignCenter);
    m_imgScroll->setStyleSheet("QScrollArea { background: #101218; border: 1px solid #2b2f3f; border-radius: 6px; }");
    m_imgLabel = new QLabel(m_imgScroll);
    m_imgLabel->setAlignment(Qt::AlignCenter);
    m_imgScroll->setWidget(m_imgLabel);
    imgLay->addWidget(m_imgScroll, 1);
    m_stack->addWidget(imgPage);

    // Page 1: Text / Log / NFO viewer
    m_textView = new QPlainTextEdit(m_stack);
    m_textView->setReadOnly(true);
    m_textView->setStyleSheet(
        "QPlainTextEdit { font-family: monospace; font-size: 12px; background: #14161e; "
        "color: #e6e9f2; border: 1px solid #2b2f3f; border-radius: 6px; padding: 8px; }");
    m_stack->addWidget(m_textView);

    // Page 2: PDF Booklet preview + external open
    auto* pdfPage = new QWidget(m_stack);
    auto* pdfLay = new QVBoxLayout(pdfPage);
    pdfLay->setContentsMargins(16, 16, 16, 16);
    pdfLay->setSpacing(10);
    m_pdfPreviewLabel = new QLabel(pdfPage);
    m_pdfPreviewLabel->setAlignment(Qt::AlignCenter);
    m_pdfPreviewLabel->setStyleSheet("background: #101218; border: 1px solid #2b2f3f; border-radius: 6px;");
    m_pdfInfoLabel = new QLabel(pdfPage);
    m_pdfInfoLabel->setAlignment(Qt::AlignCenter);
    m_pdfInfoLabel->setStyleSheet("color: #c4c8d4; font-size: 13px;");
    auto* openPdfBtn = new QPushButton("📖 Open PDF Booklet in External Viewer", pdfPage);
    openPdfBtn->setStyleSheet("padding: 8px 18px; font-weight: 600;");
    connect(openPdfBtn, &QPushButton::clicked, this, [this]() {
        if (!m_currentPath.isEmpty()) QDesktopServices::openUrl(QUrl::fromLocalFile(m_currentPath));
    });
    pdfLay->addWidget(m_pdfPreviewLabel, 1);
    pdfLay->addWidget(m_pdfInfoLabel);
    pdfLay->addWidget(openPdfBtn, 0, Qt::AlignCenter);
    m_stack->addWidget(pdfPage);

    splitter->addWidget(m_list);
    splitter->addWidget(m_stack);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({260, 700});
    root->addWidget(splitter, 1);

    // Bottom bar
    auto* bottom = new QHBoxLayout();
    m_pathLabel = new QLabel(this);
    m_pathLabel->setStyleSheet("color: #8c92a4; font-size: 11px;");
    m_pathLabel->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto* openExtBtn = new QPushButton("Open in External App", this);
    auto* openDirBtn = new QPushButton("Open Folder", this);
    auto* closeBtn = new QPushButton("Close", this);
    connect(openExtBtn, &QPushButton::clicked, this, [this]() {
        if (!m_currentPath.isEmpty()) QDesktopServices::openUrl(QUrl::fromLocalFile(m_currentPath));
    });
    connect(openDirBtn, &QPushButton::clicked, this, [this]() {
        if (!m_currentPath.isEmpty()) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(m_currentPath).absolutePath()));
        }
    });
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    bottom->addWidget(m_pathLabel, 1);
    bottom->addWidget(openExtBtn);
    bottom->addWidget(openDirBtn);
    bottom->addWidget(closeBtn);
    root->addLayout(bottom);

    connect(m_list, &QListWidget::currentRowChanged, this, &AlbumExtrasDialog::showFileAt);
    connect(prevBtn, &QPushButton::clicked, this, [this]() {
        if (m_list->count() > 0) {
            m_list->setCurrentRow((m_list->currentRow() - 1 + m_list->count()) % m_list->count());
        }
    });
    connect(nextBtn, &QPushButton::clicked, this, [this]() {
        if (m_list->count() > 0) {
            m_list->setCurrentRow((m_list->currentRow() + 1) % m_list->count());
        }
    });
    connect(fitBtn, &QPushButton::clicked, this, [this]() {
        m_zoomFactor = 0.0;
        updateImageDisplay();
    });
    connect(actualBtn, &QPushButton::clicked, this, [this]() {
        m_zoomFactor = 1.0;
        updateImageDisplay();
    });
    connect(zoomInBtn, &QPushButton::clicked, this, [this]() {
        m_zoomFactor = (m_zoomFactor <= 0.0) ? 1.25 : qMin(4.0, m_zoomFactor * 1.25);
        updateImageDisplay();
    });
    connect(zoomOutBtn, &QPushButton::clicked, this, [this]() {
        m_zoomFactor = (m_zoomFactor <= 0.0) ? 0.75 : qMax(0.2, m_zoomFactor * 0.8);
        updateImageDisplay();
    });

    if (!m_files.isEmpty()) {
        m_list->setCurrentRow(0);
    }
}

void AlbumExtrasDialog::showFileAt(int row) {
    if (row < 0 || row >= m_files.size()) return;
    m_currentPath = m_files[row];
    const QFileInfo fi(m_currentPath);
    m_pathLabel->setText(m_currentPath);

    if (isImageFile(m_currentPath)) {
        m_currentPixmap = QPixmap(m_currentPath);
        m_zoomFactor = 0.0;
        m_stack->setCurrentIndex(0);
        if (!m_currentPixmap.isNull()) {
            m_imgMetaLabel->setText(QString("%1 × %2 px  •  %3")
                                        .arg(m_currentPixmap.width())
                                        .arg(m_currentPixmap.height())
                                        .arg(formatFileSize(fi.size())));
        } else {
            m_imgMetaLabel->setText("Unable to load image");
        }
        updateImageDisplay();
    } else if (isPdfFile(m_currentPath)) {
        m_stack->setCurrentIndex(2);
        m_pdfInfoLabel->setText(QString("%1  (%2)").arg(fi.fileName(), formatFileSize(fi.size())));
        m_pdfPreviewLabel->setPixmap(QPixmap());
        m_pdfPreviewLabel->setText("📖 PDF Booklet");

        // Try rendering page 1 thumbnail with pdftoppm if available
        QTemporaryDir tmp;
        if (tmp.isValid()) {
            const QString outBase = tmp.filePath("page");
            const int rc = QProcess::execute("pdftoppm", {"-png", "-f", "1", "-l", "1", "-scale-to", "520", m_currentPath, outBase});
            if (rc == 0) {
                const QStringList imgs = QDir(tmp.path()).entryList({"page*.png"}, QDir::Files);
                if (!imgs.isEmpty()) {
                    QPixmap px(tmp.filePath(imgs.first()));
                    if (!px.isNull()) {
                        m_pdfPreviewLabel->setText(QString());
                        m_pdfPreviewLabel->setPixmap(px.scaled(480, 480, Qt::KeepAspectRatio, Qt::SmoothTransformation));
                    }
                }
            }
        }
    } else {
        m_stack->setCurrentIndex(1);
        QFile f(m_currentPath);
        if (f.open(QIODevice::ReadOnly)) {
            m_textView->setPlainText(QString::fromUtf8(f.readAll()));
        } else {
            m_textView->setPlainText(QString("Unable to read:\n%1").arg(m_currentPath));
        }
    }
}

void AlbumExtrasDialog::updateImageDisplay() {
    if (m_currentPixmap.isNull()) {
        m_imgLabel->setPixmap(QPixmap());
        m_imgLabel->setText("Unable to load image");
        return;
    }
    if (m_zoomFactor <= 0.0) {
        const QSize avail = m_imgScroll->viewport()->size() - QSize(16, 16);
        if (avail.width() > 32 && avail.height() > 32) {
            m_imgLabel->setPixmap(m_currentPixmap.scaled(avail, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        } else {
            m_imgLabel->setPixmap(m_currentPixmap.scaled(640, 520, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        }
    } else {
        const QSize sz(qMax(16, static_cast<int>(m_currentPixmap.width() * m_zoomFactor)),
                       qMax(16, static_cast<int>(m_currentPixmap.height() * m_zoomFactor)));
        m_imgLabel->setPixmap(m_currentPixmap.scaled(sz, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }
}

void AlbumExtrasDialog::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Left && m_list->count() > 1) {
        m_list->setCurrentRow((m_list->currentRow() - 1 + m_list->count()) % m_list->count());
        return;
    }
    if (event->key() == Qt::Key_Right && m_list->count() > 1) {
        m_list->setCurrentRow((m_list->currentRow() + 1) % m_list->count());
        return;
    }
    QDialog::keyPressEvent(event);
}

void AlbumExtrasDialog::resizeEvent(QResizeEvent* event) {
    QDialog::resizeEvent(event);
    if (m_stack && m_stack->currentIndex() == 0 && m_zoomFactor <= 0.0) {
        updateImageDisplay();
    }
}

} // namespace honeycomb
