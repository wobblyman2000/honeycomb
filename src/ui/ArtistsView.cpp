#include "ArtistsView.h"
#include "TheaterWindow.h"
#include "db/Database.h"

#include <QFileDialog>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QMenu>
#include <QPainter>
#include <QRandomGenerator>
#include <QSet>
#include <QSplitter>
#include <QVBoxLayout>
#include <algorithm>

namespace honeycomb {

namespace {

QPixmap makeArtistBadge(const QString& name, int px) {
    QPixmap pm(px, px);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QPen(QColor("#3a3f54"), 1.5));
    p.setBrush(QColor("#1e2230"));
    p.drawEllipse(1, 1, px - 2, px - 2);
    p.setPen(QColor("#f5a623"));
    QFont f = p.font();
    f.setBold(true);
    f.setPointSize(qMax(11, px / 3));
    p.setFont(f);
    const QString ch = name.trimmed().isEmpty() ? "?" : name.trimmed().left(1).toUpper();
    p.drawText(pm.rect(), Qt::AlignCenter, ch);
    return pm;
}

QString fmtMs(int64_t ms) {
    const int total = static_cast<int>(ms / 1000);
    return QString("%1:%2").arg(total / 60).arg(total % 60, 2, 10, QChar('0'));
}

} // namespace

ArtistsView::ArtistsView(ArtCache* artCache,
                         ArtistImageCache* artistImages,
                         QWidget* parent)
    : QWidget(parent), m_artCache(artCache), m_artistImages(artistImages) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);

    auto* splitter = new QSplitter(Qt::Horizontal, this);

    // Left: Artist portrait list
    auto* leftPane = new QWidget(splitter);
    auto* leftLay = new QVBoxLayout(leftPane);
    leftLay->setContentsMargins(0, 0, 4, 0);
    leftLay->setSpacing(6);

    m_filterEdit = new QLineEdit(leftPane);
    m_filterEdit->setPlaceholderText("Filter artists...");
    m_filterEdit->setClearButtonEnabled(true);
    leftLay->addWidget(m_filterEdit);

    m_artistList = new QListWidget(leftPane);
    m_artistList->setIconSize(QSize(48, 48));
    m_artistList->setUniformItemSizes(true);
    m_artistList->setSpacing(2);
    m_artistList->setContextMenuPolicy(Qt::CustomContextMenu);
    leftLay->addWidget(m_artistList, 1);

    // Right: Artist header + Discography tree
    auto* rightPane = new QWidget(splitter);
    auto* rightLay = new QVBoxLayout(rightPane);
    rightLay->setContentsMargins(6, 0, 0, 0);
    rightLay->setSpacing(8);

    auto* banner = new QWidget(rightPane);
    banner->setObjectName("artistBanner");
    banner->setStyleSheet("#artistBanner { background: #181b25; border: 1px solid #262a3a; border-radius: 6px; }");
    auto* banLay = new QHBoxLayout(banner);
    banLay->setContentsMargins(12, 10, 12, 10);
    banLay->setSpacing(12);

    m_bannerPic = new QLabel(banner);
    m_bannerPic->setFixedSize(88, 88);
    m_bannerPic->setAlignment(Qt::AlignCenter);

    auto* banTextLay = new QVBoxLayout();
    banTextLay->setSpacing(4);
    m_bannerLogo = new QLabel(banner);
    m_bannerLogo->setVisible(false);
    m_bannerLogo->setMaximumHeight(54);
    m_bannerLogo->setStyleSheet("background: transparent; border: none;");
    m_bannerTitle = new QLabel("Select an artist", banner);
    m_bannerTitle->setStyleSheet("font-size: 18px; font-weight: 700; color: #eceff8; background: transparent; border: none;");
    m_bannerMeta = new QLabel("", banner);
    m_bannerMeta->setStyleSheet("font-size: 12px; color: #9096a8; background: transparent; border: none;");
    auto* banBtns = new QHBoxLayout();
    banBtns->setSpacing(6);
    m_playAllBtn = new QPushButton("▶ Play All", banner);
    m_shuffleBtn = new QPushButton("🔀 Shuffle", banner);
    m_setPicBtn = new QPushButton("Change Picture...", banner);
    m_setLogoBtn = new QPushButton("Set Logo...", banner);
    m_setLogoBtn->setToolTip("Choose a transparent PNG band logo (also shown in Theater Mode)");
    connect(m_setLogoBtn, &QPushButton::clicked, this, [this]() {
        if (m_selectedKey.isEmpty() || !m_groups.contains(m_selectedKey)) return;
        const QString file = QFileDialog::getOpenFileName(
            this, "Choose Artist / Band Logo", QString(), "Images (*.png *.webp *.jpg *.jpeg)");
        if (file.isEmpty()) return;
        const auto& g = m_groups.value(m_selectedKey);
        if (TheaterWindow::saveArtistLogo(g.name, file)) {
            selectArtist(m_selectedKey);
        }
    });
    banBtns->addWidget(m_playAllBtn);
    banBtns->addWidget(m_shuffleBtn);
    banBtns->addWidget(m_setPicBtn);
    banBtns->addWidget(m_setLogoBtn);
    banBtns->addStretch(1);
    banTextLay->addWidget(m_bannerLogo);
    banTextLay->addWidget(m_bannerTitle);
    banTextLay->addWidget(m_bannerMeta);
    banTextLay->addLayout(banBtns);

    banLay->addWidget(m_bannerPic);
    banLay->addLayout(banTextLay, 1);
    rightLay->addWidget(banner);

    // Album-type filter pills
    auto* pillRow = new QHBoxLayout();
    pillRow->setSpacing(6);
    const QStringList pillTypes = {"All", "Studio", "Live", "Compilation", "Box Set", "Soundtrack"};
    for (const QString& label : pillTypes) {
        auto* pill = new QPushButton(label, rightPane);
        pill->setCheckable(true);
        pill->setChecked(label == "All");
        pill->setStyleSheet("QPushButton { padding: 3px 10px; font-size: 11px; border-radius: 10px; }");
        connect(pill, &QPushButton::clicked, this, [this, label, pill]() {
            m_typeFilter = (label == "All") ? QString() : label;
            for (QPushButton* b : m_typePillButtons) {
                if (b != pill) b->setChecked(false);
            }
            pill->setChecked(true);
            if (!m_selectedKey.isEmpty()) selectArtist(m_selectedKey);
        });
        m_typePillButtons.append(pill);
        pillRow->addWidget(pill);
    }
    pillRow->addStretch();
    rightLay->addLayout(pillRow);

    m_discogTree = new QTreeWidget(rightPane);
    m_discogTree->setColumnCount(5);
    m_discogTree->setHeaderLabels({"#", "Title / Album", "Year", "Duration", "Rating"});
    m_discogTree->setRootIsDecorated(true);
    m_discogTree->setAlternatingRowColors(true);
    m_discogTree->setIconSize(QSize(40, 40));
    m_discogTree->header()->setStretchLastSection(false);
    m_discogTree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_discogTree->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_discogTree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_discogTree->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_discogTree->header()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    m_discogTree->setContextMenuPolicy(Qt::CustomContextMenu);
    rightLay->addWidget(m_discogTree, 1);

    splitter->addWidget(leftPane);
    splitter->addWidget(rightPane);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 3);
    splitter->setSizes({270, 730});
    root->addWidget(splitter);

    m_hydrateTimer = new QTimer(this);
    m_hydrateTimer->setInterval(16);
    connect(m_hydrateTimer, &QTimer::timeout, this, &ArtistsView::hydrateNextBatch);

    if (m_artistImages) {
        connect(m_artistImages, &ArtistImageCache::artistImageReady,
                this, &ArtistsView::onArtistImageReady);
    }

    connect(m_filterEdit, &QLineEdit::textChanged, this, &ArtistsView::rebuildArtistList);
    connect(m_artistList, &QListWidget::currentItemChanged, this,
            [this](QListWidgetItem* cur, QListWidgetItem*) {
                if (!cur) return;
                selectArtist(cur->data(Qt::UserRole).toString());
            });
    connect(m_artistList, &QWidget::customContextMenuRequested,
            this, &ArtistsView::showArtistContextMenu);

    connect(m_playAllBtn, &QPushButton::clicked, this, [this]() {
        if (!m_currentArtistTracks.isEmpty()) {
            emit playTracksRequested(m_currentArtistTracks, 0);
        }
    });
    connect(m_shuffleBtn, &QPushButton::clicked, this, [this]() {
        if (m_currentArtistTracks.isEmpty()) return;
        QVector<Track> shuffled = m_currentArtistTracks;
        std::shuffle(shuffled.begin(), shuffled.end(), *QRandomGenerator::global());
        emit playTracksRequested(shuffled, 0);
    });
    connect(m_setPicBtn, &QPushButton::clicked, this, [this]() {
        if (!m_artistImages || m_selectedKey.isEmpty() || !m_groups.contains(m_selectedKey)) return;
        const QString name = m_groups.value(m_selectedKey).name;
        const QString file = QFileDialog::getOpenFileName(
            this, QString("Choose Artist Picture for %1").arg(name),
            QString(), "Images (*.png *.jpg *.jpeg *.webp *.bmp)");
        if (!file.isEmpty()) {
            m_artistImages->setCustomArtistImage(name, file);
        }
    });

    connect(m_discogTree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* item, int) {
        if (!item) return;
        const int idx = item->data(0, Qt::UserRole).toInt();
        if (idx >= 0 && idx < m_currentArtistTracks.size()) {
            emit playTracksRequested(m_currentArtistTracks, idx);
        } else if (item->childCount() > 0) {
            const int firstIdx = item->child(0)->data(0, Qt::UserRole).toInt();
            if (firstIdx >= 0 && firstIdx < m_currentArtistTracks.size()) {
                emit playTracksRequested(m_currentArtistTracks, firstIdx);
            }
        }
    });

    connect(m_discogTree, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        QTreeWidgetItem* item = m_discogTree->itemAt(pos);
        if (!item) return;
        QVector<Track> chosen;
        const int idx = item->data(0, Qt::UserRole).toInt();
        if (idx >= 0 && idx < m_currentArtistTracks.size()) {
            chosen.append(m_currentArtistTracks[idx]);
        } else {
            for (int c = 0; c < item->childCount(); ++c) {
                const int ci = item->child(c)->data(0, Qt::UserRole).toInt();
                if (ci >= 0 && ci < m_currentArtistTracks.size()) {
                    chosen.append(m_currentArtistTracks[ci]);
                }
            }
        }
        if (chosen.isEmpty()) return;
        QMenu menu(this);
        connect(menu.addAction("▶ Play"), &QAction::triggered, this, [this, chosen]() {
            emit playTracksRequested(chosen, 0);
        });
        connect(menu.addAction("Queue Next"), &QAction::triggered, this, [this, chosen]() {
            emit queueTracksRequested(chosen, true);
        });
        connect(menu.addAction("Queue Last"), &QAction::triggered, this, [this, chosen]() {
            emit queueTracksRequested(chosen, false);
        });
        menu.exec(m_discogTree->viewport()->mapToGlobal(pos));
    });
}

void ArtistsView::setTracks(const QVector<Track>& tracks) {
    m_allTracks = tracks;
    m_groups.clear();
    QHash<QString, QSet<QString>> albumsPerArtist;

    for (const Track& t : tracks) {
        const QString raw = !t.albumArtist.trimmed().isEmpty() ? t.albumArtist.trimmed() : t.artist.trimmed();
        QStringList artistNames;
        if (raw.isEmpty()) {
            artistNames.append("Unknown Artist");
        } else {
            for (const QString& part : raw.split(';', Qt::SkipEmptyParts)) {
                const QString clean = part.trimmed();
                if (!clean.isEmpty()) artistNames.append(clean);
            }
            if (artistNames.isEmpty()) artistNames.append("Unknown Artist");
        }
        QSet<QString> seenForTrack;
        for (const QString& a : artistNames) {
            const QString key = a.toLower();
            if (seenForTrack.contains(key)) continue;
            seenForTrack.insert(key);
            auto it = m_groups.find(key);
            if (it == m_groups.end()) {
                ArtistGroup g;
                g.name = a;
                g.artHash = t.artHash;
                g.samplePath = t.path;
                g.tracks.append(t);
                m_groups.insert(key, g);
            } else {
                it->tracks.append(t);
                if (it->artHash.isEmpty() && !t.artHash.isEmpty()) it->artHash = t.artHash;
            }
            albumsPerArtist[key].insert(t.album.toLower());
        }
    }
    for (auto it = m_groups.begin(); it != m_groups.end(); ++it) {
        it->albumCount = albumsPerArtist.value(it.key()).size();
    }

    m_sortedKeys = m_groups.keys();
    const bool ignoreArt = Database::ignoreLeadingArticles();
    std::sort(m_sortedKeys.begin(), m_sortedKeys.end(), [this, ignoreArt](const QString& ka, const QString& kb) {
        const QString na = ignoreArt ? stripLeadingArticle(m_groups.value(ka).name) : m_groups.value(ka).name;
        const QString nb = ignoreArt ? stripLeadingArticle(m_groups.value(kb).name) : m_groups.value(kb).name;
        return na.compare(nb, Qt::CaseInsensitive) < 0;
    });

    rebuildArtistList();
}

void ArtistsView::rebuildArtistList() {
    if (m_hydrateTimer) m_hydrateTimer->stop();
    m_hydrateIndex = 0;
    m_autoFetchQueued = 0;

    const QString flt = m_filterEdit ? m_filterEdit->text().trimmed() : QString();
    m_artistList->setUpdatesEnabled(false);
    m_artistList->blockSignals(true);
    m_artistList->clear();

    const QIcon placeholder(makeArtistBadge("♪", 48));
    int restoreRow = -1;
    int row = 0;
    for (const QString& key : m_sortedKeys) {
        const auto& g = m_groups.value(key);
        if (!flt.isEmpty() && !g.name.contains(flt, Qt::CaseInsensitive)) continue;
        auto* item = new QListWidgetItem(
            placeholder,
            QString("%1\n%2 album%3 • %4 track%5")
                .arg(g.name)
                .arg(g.albumCount)
                .arg(g.albumCount == 1 ? "" : "s")
                .arg(g.tracks.size())
                .arg(g.tracks.size() == 1 ? "" : "s"));
        item->setData(Qt::UserRole, key);
        m_artistList->addItem(item);
        if (key == m_selectedKey) restoreRow = row;
        ++row;
    }

    m_artistList->blockSignals(false);
    m_artistList->setUpdatesEnabled(true);

    if (restoreRow >= 0) {
        m_artistList->setCurrentRow(restoreRow);
    } else if (m_artistList->count() > 0) {
        m_artistList->setCurrentRow(0);
    } else {
        m_selectedKey.clear();
        m_currentArtistTracks.clear();
        m_discogTree->clear();
        m_bannerTitle->setText("No artists match");
        m_bannerMeta->setText("");
        m_bannerPic->clear();
    }

    if (m_artistList->count() > 0 && m_hydrateTimer) {
        m_hydrateTimer->start();
    }
}

void ArtistsView::hydrateNextBatch() {
    if (m_hydrateIndex >= m_artistList->count()) {
        if (m_hydrateTimer) m_hydrateTimer->stop();
        return;
    }
    static constexpr int kBatch = 14;
    const int end = qMin(m_artistList->count(), m_hydrateIndex + kBatch);
    for (int i = m_hydrateIndex; i < end; ++i) {
        QListWidgetItem* item = m_artistList->item(i);
        if (!item) continue;
        const QString key = item->data(Qt::UserRole).toString();
        if (!m_groups.contains(key)) continue;
        const auto& g = m_groups.value(key);

        QPixmap px;
        if (m_artistImages) {
            QPixmap ap = m_artistImages->getArtistImage(g.name, g.samplePath);
            if (!ap.isNull()) {
                px = ArtistImageCache::makeCircularPixmap(ap, 48);
            } else if (m_autoFetchQueued < 25) {
                ++m_autoFetchQueued;
                m_artistImages->requestArtistImage(g.name, g.samplePath);
            }
        }
        if (px.isNull() && m_artCache && !g.artHash.isEmpty()) {
            QPixmap art = m_artCache->getArtwork(g.artHash, 48);
            if (!art.isNull()) px = ArtistImageCache::makeCircularPixmap(art, 48);
        }
        if (px.isNull()) {
            px = makeArtistBadge(g.name, 48);
        }
        item->setIcon(QIcon(px));
    }
    m_hydrateIndex = end;
    if (m_hydrateIndex >= m_artistList->count() && m_hydrateTimer) {
        m_hydrateTimer->stop();
    }
}

void ArtistsView::selectArtist(const QString& artistKey) {
    m_selectedKey = artistKey;
    m_discogTree->clear();
    m_currentArtistTracks.clear();

    if (!m_groups.contains(artistKey)) return;
    const auto& g = m_groups.value(artistKey);

    const QPixmap logo = TheaterWindow::findArtistLogo(g.name, g.samplePath);
    if (!logo.isNull()) {
        m_bannerLogo->setPixmap(logo.scaled(280, 50, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        m_bannerLogo->setVisible(true);
        m_bannerTitle->setVisible(false);
    } else {
        m_bannerLogo->clear();
        m_bannerLogo->setVisible(false);
        m_bannerTitle->setVisible(true);
    }
    m_bannerTitle->setText(g.name);

    int minYr = 9999, maxYr = 0;
    for (const Track& t : g.tracks) {
        if (t.year >= 1900 && t.year <= 2099) {
            minYr = qMin(minYr, t.year);
            maxYr = qMax(maxYr, t.year);
        }
    }
    const QString yearSpan = (maxYr > 0)
        ? (minYr == maxYr ? QString("%1  •  ").arg(minYr) : QString("%1–%2  •  ").arg(minYr).arg(maxYr))
        : QString();
    m_bannerMeta->setText(QString("%1%2 album%3  •  %4 track%5")
                              .arg(yearSpan)
                              .arg(g.albumCount)
                              .arg(g.albumCount == 1 ? "" : "s")
                              .arg(g.tracks.size())
                              .arg(g.tracks.size() == 1 ? "" : "s"));

    QPixmap pic;
    if (m_artistImages) {
        QPixmap ap = m_artistImages->getArtistImage(g.name, g.samplePath);
        if (!ap.isNull()) {
            pic = ArtistImageCache::makeCircularPixmap(ap, 88);
        } else {
            m_artistImages->requestArtistImage(g.name, g.samplePath);
        }
    }
    if (pic.isNull() && m_artCache && !g.artHash.isEmpty()) {
        QPixmap art = m_artCache->getFullArtwork(g.artHash, 88);
        if (!art.isNull()) pic = ArtistImageCache::makeCircularPixmap(art, 88);
    }
    if (pic.isNull()) pic = makeArtistBadge(g.name, 88);
    m_bannerPic->setPixmap(pic);

    // Group tracks by album sorted by year then album title
    struct AlbumBucket {
        QString album;
        int year = 0;
        QString artHash;
        QString albumType;
        QVector<Track> tracks;
    };
    QHash<QString, AlbumBucket> byAlbum;
    for (const Track& t : g.tracks) {
        const QString ak = t.album.toLower();
        auto& b = byAlbum[ak];
        if (b.album.isEmpty()) {
            b.album = t.album.isEmpty() ? "Unknown Album" : t.album;
            b.year = t.year;
            b.artHash = t.artHash;
            b.albumType = t.albumType;
        } else if (b.albumType.isEmpty() && !t.albumType.isEmpty()) {
            b.albumType = t.albumType;
        }
        b.tracks.append(t);
    }

    QVector<AlbumBucket> albums;
    for (const auto& b : byAlbum) {
        if (!m_typeFilter.isEmpty()) {
            const QString effType = b.albumType.trimmed().isEmpty() ? QStringLiteral("Studio") : b.albumType;
            if (!effType.contains(m_typeFilter, Qt::CaseInsensitive)) continue;
        }
        albums.append(b);
    }
    std::sort(albums.begin(), albums.end(), [](const AlbumBucket& a, const AlbumBucket& b) {
        if (a.year != b.year) return a.year < b.year;
        return a.album.compare(b.album, Qt::CaseInsensitive) < 0;
    });

    for (auto& alb : albums) {
        std::sort(alb.tracks.begin(), alb.tracks.end(), [](const Track& a, const Track& b) {
            if (a.discNumber != b.discNumber) return a.discNumber < b.discNumber;
            if (a.trackNumber != b.trackNumber) return a.trackNumber < b.trackNumber;
            return a.title.compare(b.title, Qt::CaseInsensitive) < 0;
        });

        auto* albItem = new QTreeWidgetItem(m_discogTree);
        albItem->setData(0, Qt::UserRole, -1);
        albItem->setText(1, QString("%1  (%2 tracks)").arg(alb.album).arg(alb.tracks.size()));
        albItem->setText(2, alb.year > 0 ? QString::number(alb.year) : "");
        QFont bf = albItem->font(1);
        bf.setBold(true);
        albItem->setFont(1, bf);
        if (m_artCache && !alb.artHash.isEmpty()) {
            QPixmap cov = m_artCache->getFullArtwork(alb.artHash, 40);
            if (!cov.isNull()) albItem->setIcon(1, QIcon(cov));
        }

        for (const Track& t : alb.tracks) {
            const int flatIdx = m_currentArtistTracks.size();
            m_currentArtistTracks.append(t);

            auto* trItem = new QTreeWidgetItem(albItem);
            trItem->setData(0, Qt::UserRole, flatIdx);
            trItem->setText(0, t.trackNumber > 0 ? QString::number(t.trackNumber) : "-");
            trItem->setText(1, t.title);
            trItem->setText(2, t.year > 0 ? QString::number(t.year) : "");
            trItem->setText(3, fmtMs(t.durationMs));
            const int fullStars = t.rating / 2;
            const bool half = (t.rating % 2) != 0;
            QString stars;
            if (t.rating > 0) {
                stars = QString("★").repeated(fullStars) + (half ? "½" : "");
            }
            trItem->setText(4, stars);
        }
        albItem->setExpanded(true);
    }
}

void ArtistsView::onArtistImageReady(const QString& artistName, const QPixmap& px) {
    if (px.isNull()) return;
    const QString target = ArtistImageCache::primaryArtistName(artistName).toLower();
    if (target.isEmpty()) return;

    const QIcon listIcon(ArtistImageCache::makeCircularPixmap(px, 48));
    for (int i = 0; i < m_artistList->count(); ++i) {
        QListWidgetItem* item = m_artistList->item(i);
        if (!item) continue;
        const QString key = item->data(Qt::UserRole).toString();
        if (ArtistImageCache::primaryArtistName(key).toLower() == target) {
            item->setIcon(listIcon);
        }
    }

    if (!m_selectedKey.isEmpty() &&
        ArtistImageCache::primaryArtistName(m_selectedKey).toLower() == target) {
        m_bannerPic->setPixmap(ArtistImageCache::makeCircularPixmap(px, 88));
    }
}

void ArtistsView::showArtistContextMenu(const QPoint& pos) {
    QListWidgetItem* item = m_artistList->itemAt(pos);
    if (!item) return;
    const QString key = item->data(Qt::UserRole).toString();
    if (!m_groups.contains(key)) return;
    const auto& g = m_groups.value(key);

    QMenu menu(this);
    connect(menu.addAction("▶ Play All Tracks"), &QAction::triggered, this, [this, g]() {
        emit playTracksRequested(g.tracks, 0);
    });
    connect(menu.addAction("🔀 Shuffle Artist"), &QAction::triggered, this, [this, g]() {
        QVector<Track> s = g.tracks;
        std::shuffle(s.begin(), s.end(), *QRandomGenerator::global());
        emit playTracksRequested(s, 0);
    });
    menu.addSeparator();
    if (m_artistImages) {
        connect(menu.addAction("Set Artist Picture from File..."), &QAction::triggered, this, [this, g]() {
            const QString file = QFileDialog::getOpenFileName(
                this, QString("Choose Artist Picture for %1").arg(g.name),
                QString(), "Images (*.png *.jpg *.jpeg *.webp *.bmp)");
            if (!file.isEmpty()) m_artistImages->setCustomArtistImage(g.name, file);
        });
        connect(menu.addAction("Re-fetch Artist Picture Online"), &QAction::triggered, this, [this, g]() {
            m_artistImages->requestArtistImage(g.name, g.samplePath, true);
        });
    }
    menu.exec(m_artistList->viewport()->mapToGlobal(pos));
}

} // namespace honeycomb
