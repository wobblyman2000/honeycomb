#include "IncompleteAlbumsDialog.h"

#include <QDesktopServices>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMap>
#include <QSet>
#include <QUrl>
#include <QVBoxLayout>
#include <algorithm>

namespace honeycomb {

IncompleteAlbumsDialog::IncompleteAlbumsDialog(const QVector<Track>& allTracks, QWidget* parent)
    : QDialog(parent) {
    setWindowTitle("Incomplete Albums & Track-Gap Auditor");
    resize(900, 560);

    auto* root = new QVBoxLayout(this);
    root->setSpacing(8);

    m_summaryLabel = new QLabel("", this);
    m_summaryLabel->setStyleSheet("color: #f5a623; font-size: 13px; font-weight: 700;");
    root->addWidget(m_summaryLabel);

    m_table = new QTableWidget(0, 5, this);
    m_table->setHorizontalHeaderLabels({"Album Artist", "Album", "Disc", "Tracks", "Detected Issue"});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Interactive);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Interactive);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_table->setColumnWidth(0, 190);
    m_table->setColumnWidth(1, 240);
    root->addWidget(m_table, 1);

    auto* btnRow = new QHBoxLayout();
    auto* editBtn = new QPushButton("Edit Tags for Selected Album...", this);
    auto* openFolderBtn = new QPushButton("Open Album Folder", this);
    auto* closeBtn = new QPushButton("Close", this);

    connect(editBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_table->currentRow();
        if (r >= 0 && r < m_findings.size()) {
            emit editTracksRequested(m_findings[r].tracks);
        }
    });
    connect(m_table, &QTableWidget::cellDoubleClicked, this, [this](int r, int) {
        if (r >= 0 && r < m_findings.size()) {
            emit editTracksRequested(m_findings[r].tracks);
        }
    });
    connect(openFolderBtn, &QPushButton::clicked, this, [this]() {
        const int r = m_table->currentRow();
        if (r >= 0 && r < m_findings.size() && !m_findings[r].folderPath.isEmpty()) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(m_findings[r].folderPath));
        }
    });
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);

    btnRow->addWidget(editBtn);
    btnRow->addWidget(openFolderBtn);
    btnRow->addStretch(1);
    btnRow->addWidget(closeBtn);
    root->addLayout(btnRow);

    runAudit(allTracks);
}

void IncompleteAlbumsDialog::runAudit(const QVector<Track>& allTracks) {
    m_findings.clear();

    struct AlbGroup {
        QString artist;
        QString album;
        QMap<int, QVector<Track>> byDisc;
    };
    QHash<QString, AlbGroup> albums;

    for (const Track& t : allTracks) {
        if (t.album.trimmed().isEmpty()) continue;
        const QString aa = (t.isCompilation || t.albumArtist.compare("Various Artists", Qt::CaseInsensitive) == 0)
            ? QStringLiteral("Various Artists")
            : (!t.albumArtist.trimmed().isEmpty() ? t.albumArtist.trimmed() : t.artist.trimmed());
        const QString key = aa.toLower() + "||" + t.album.trimmed().toLower();
        auto& g = albums[key];
        if (g.album.isEmpty()) {
            g.artist = aa;
            g.album = t.album.trimmed();
        }
        g.byDisc[qMax(1, t.discNumber)].append(t);
    }

    for (auto it = albums.cbegin(); it != albums.cend(); ++it) {
        const AlbGroup& g = it.value();

        // Check for missing disc numbers in multi-disc sets
        if (g.byDisc.size() > 1) {
            const int maxDisc = g.byDisc.lastKey();
            QStringList missingDiscs;
            for (int d = 1; d <= maxDisc; ++d) {
                if (!g.byDisc.contains(d)) missingDiscs.append(QString::number(d));
            }
            if (!missingDiscs.isEmpty()) {
                Finding f;
                f.albumArtist = g.artist;
                f.album = g.album;
                f.discNumber = 0;
                for (const auto& dv : g.byDisc) {
                    f.trackCount += dv.size();
                    f.tracks.append(dv);
                }
                f.folderPath = f.tracks.isEmpty() ? QString() : QFileInfo(f.tracks.first().path).absolutePath();
                f.issue = QString("Missing Disc(s): %1 (found %2 of %3)")
                              .arg(missingDiscs.join(", "))
                              .arg(g.byDisc.size())
                              .arg(maxDisc);
                m_findings.append(f);
            }
        }

        // Check each disc for track numbering gaps, duplicates, or untagged numbers
        for (auto dit = g.byDisc.cbegin(); dit != g.byDisc.cend(); ++dit) {
            const int discNum = dit.key();
            const QVector<Track>& tracks = dit.value();
            if (tracks.size() < 2) continue;

            QMap<int, int> numCounts;
            int untagged = 0;
            int maxTrack = 0;
            for (const Track& t : tracks) {
                if (t.trackNumber <= 0) {
                    ++untagged;
                } else {
                    numCounts[t.trackNumber] += 1;
                    maxTrack = qMax(maxTrack, t.trackNumber);
                }
            }

            QStringList issues;
            if (untagged > 0) {
                issues.append(QString("%1 track(s) missing track #").arg(untagged));
            }
            if (maxTrack > 0 && maxTrack <= 200) {
                QStringList missingNums;
                for (int n = 1; n <= maxTrack; ++n) {
                    if (!numCounts.contains(n)) missingNums.append(QString::number(n));
                }
                if (!missingNums.isEmpty()) {
                    issues.append(QString("Missing track(s): %1").arg(missingNums.mid(0, 12).join(", ") +
                                                                      (missingNums.size() > 12 ? ", ..." : "")));
                }
            }
            QStringList dupNums;
            for (auto nit = numCounts.cbegin(); nit != numCounts.cend(); ++nit) {
                if (nit.value() > 1) dupNums.append(QString::number(nit.key()));
            }
            if (!dupNums.isEmpty()) {
                issues.append(QString("Duplicate track #: %1").arg(dupNums.join(", ")));
            }

            if (!issues.isEmpty()) {
                Finding f;
                f.albumArtist = g.artist;
                f.album = g.album;
                f.discNumber = discNum;
                f.trackCount = tracks.size();
                f.tracks = tracks;
                f.folderPath = QFileInfo(tracks.first().path).absolutePath();
                f.issue = issues.join("  •  ");
                m_findings.append(f);
            }
        }
    }

    std::sort(m_findings.begin(), m_findings.end(), [](const Finding& a, const Finding& b) {
        const int c = a.albumArtist.compare(b.albumArtist, Qt::CaseInsensitive);
        if (c != 0) return c < 0;
        return a.album.compare(b.album, Qt::CaseInsensitive) < 0;
    });

    m_table->setRowCount(m_findings.size());
    for (int i = 0; i < m_findings.size(); ++i) {
        const auto& f = m_findings[i];
        m_table->setItem(i, 0, new QTableWidgetItem(f.albumArtist));
        m_table->setItem(i, 1, new QTableWidgetItem(f.album));
        m_table->setItem(i, 2, new QTableWidgetItem(f.discNumber > 0 ? QString::number(f.discNumber) : "Multi"));
        m_table->setItem(i, 3, new QTableWidgetItem(QString::number(f.trackCount)));
        auto* issItem = new QTableWidgetItem(f.issue);
        issItem->setForeground(QColor("#ffb86c"));
        m_table->setItem(i, 4, issItem);
    }

    if (m_findings.isEmpty()) {
        m_summaryLabel->setText(QString("✅ Audited %1 album(s) — zero track gaps or missing discs found!").arg(albums.size()));
    } else {
        m_summaryLabel->setText(QString("Found %1 potential issue(s) across %2 album(s). Double-click any row to edit tags.")
                                    .arg(m_findings.size()).arg(albums.size()));
    }
}

} // namespace honeycomb
