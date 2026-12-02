#include "ThumbnailBrowser.h"

#include <QDateTime>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHash>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QSettings>
#include <QVBoxLayout>
#include <algorithm>

namespace honeycomb {

namespace {

QPixmap makeBadgeThumb(const QString& text, int px) {
    QPixmap pm(px, px);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QColor("#34384a"));
    p.setBrush(QColor("#1c1f2b"));
    p.drawRoundedRect(1, 1, px - 2, px - 2, 8, 8);
    p.setPen(QColor("#f5a623"));
    QFont f = p.font();
    f.setBold(true);
    f.setPointSize(qMax(10, px / 5));
    p.setFont(f);
    p.drawText(pm.rect().adjusted(4, 4, -4, -4), Qt::AlignCenter | Qt::TextWordWrap, text.left(12));
    return pm;
}

} // namespace

ThumbnailBrowser::ThumbnailBrowser(ArtCache* artCache, QWidget* parent)
    : QWidget(parent), m_artCache(artCache) {
    setStyleSheet("QWidget#thumbBrowser { background: #14161e; border: 1px solid #262938; border-radius: 6px; }");
    setObjectName("thumbBrowser");

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(6, 6, 6, 6);
    root->setSpacing(6);

    auto* bar = new QHBoxLayout();
    bar->setSpacing(4);
    m_categoryCombo = new QComboBox(this);
    m_sizeCombo = new QComboBox(this);
    m_sizeCombo->addItem("S", 48);
    m_sizeCombo->addItem("M", 64);
    m_sizeCombo->addItem("L", 96);
    m_sizeCombo->setToolTip("Thumbnail Size");

    auto* manageTagsBtn = new QPushButton("Tags...", this);
    manageTagsBtn->setToolTip("Manage Custom & Virtual Tags");
    m_clearBtn = new QPushButton("×", this);
    m_clearBtn->setFixedWidth(24);
    m_clearBtn->setToolTip("Clear Thumbnail Browser Filter");
    m_clearBtn->setEnabled(false);

    bar->addWidget(m_categoryCombo, 1);
    bar->addWidget(m_sizeCombo);
    bar->addWidget(manageTagsBtn);
    bar->addWidget(m_clearBtn);
    root->addLayout(bar);

    m_tileList = new QListWidget(this);
    m_tileList->setMovement(QListView::Static);
    m_tileList->setResizeMode(QListView::Adjust);
    m_tileList->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_tileList->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_tileList->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tileList->setWordWrap(true);
    m_tileList->setSpacing(4);
    m_tileList->setStyleSheet("QListWidget { background: transparent; border: none; }");
    m_tileList->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_tileList, &QWidget::customContextMenuRequested, this, &ThumbnailBrowser::showTileContextMenu);
    root->addWidget(m_tileList, 1);

    QSettings s("Honeycomb", "Honeycomb");
    m_selectedCategory = s.value("ui/thumbBrowser/category", "albumArtist").toString();
    m_thumbPx = s.value("ui/thumbBrowser/size", 48).toInt();
    m_verticalMode = s.value("ui/thumbBrowserVertical", true).toBool();
    const int sizeIdx = m_sizeCombo->findData(m_thumbPx);
    m_sizeCombo->setCurrentIndex(sizeIdx >= 0 ? sizeIdx : 0);

    reloadCategories();
    applyTileSize();

    connect(m_categoryCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        m_selectedCategory = m_categoryCombo->currentData().toString();
        m_selectedValue.clear();
        m_clearBtn->setEnabled(false);
        QSettings("Honeycomb", "Honeycomb").setValue("ui/thumbBrowser/category", m_selectedCategory);
        rebuildTiles();
        emit filterChanged();
    });
    connect(m_sizeCombo, &QComboBox::currentIndexChanged, this, [this](int) {
        m_thumbPx = m_sizeCombo->currentData().toInt();
        QSettings("Honeycomb", "Honeycomb").setValue("ui/thumbBrowser/size", m_thumbPx);
        applyTileSize();
        rebuildTiles();
    });
    connect(m_clearBtn, &QPushButton::clicked, this, &ThumbnailBrowser::clearSelection);
    connect(manageTagsBtn, &QPushButton::clicked, this, &ThumbnailBrowser::manageTagsRequested);
    m_hydrateTimer = new QTimer(this);
    m_hydrateTimer->setInterval(16);
    connect(m_hydrateTimer, &QTimer::timeout, this, &ThumbnailBrowser::hydrateNextBatch);
    if (m_artCache) {
        connect(m_artCache, &ArtCache::artworkLoaded, this, &ThumbnailBrowser::onArtworkLoaded);
    }

    connect(m_tileList, &QListWidget::currentRowChanged, this, [this](int row) {
        if (row <= 0 || !m_tileList->item(row)) {
            m_selectedValue.clear();
        } else {
            m_selectedValue = m_tileList->item(row)->data(Qt::UserRole).toString();
        }
        m_clearBtn->setEnabled(!m_selectedValue.isEmpty());
        emit filterChanged();
    });
}

void ThumbnailBrowser::setVerticalMode(bool vertical) {
    if (m_verticalMode == vertical) return;
    m_verticalMode = vertical;
    applyTileSize();
    rebuildTiles();
}

void ThumbnailBrowser::refreshIcons() {
    rebuildTiles();
}

void ThumbnailBrowser::setArtistImageCache(ArtistImageCache* cache) {
    m_artistImageCache = cache;
    if (!m_artistImageCache) return;
    connect(m_artistImageCache, &ArtistImageCache::artistImageReady,
            this, &ThumbnailBrowser::updateArtistTile);
    connect(m_artistImageCache, &ArtistImageCache::artistImageCleared,
            this, [this](const QString&) {
                if (m_selectedCategory == "artist" || m_selectedCategory == "albumArtist") {
                    rebuildTiles();
                }
            });
}

void ThumbnailBrowser::reloadCategories() {
    m_virtualDefs = CustomTagsManager::loadVirtualTags();
    const auto customDefs = CustomTagsManager::loadCustomTags();

    m_categoryCombo->blockSignals(true);
    m_categoryCombo->clear();
    m_categoryCombo->addItem("Album Artist", "albumArtist");
    m_categoryCombo->addItem("Artist", "artist");
    m_categoryCombo->addItem("Album", "album");
    m_categoryCombo->addItem("Genre", "genre");
    m_categoryCombo->addItem("Decade", "decade");
    m_categoryCombo->addItem("Year", "year");
    m_categoryCombo->addItem("Album Type", "albumType");
    m_categoryCombo->addItem("Composer", "composer");
    m_categoryCombo->addItem("Publisher / Label", "publisher");
    m_categoryCombo->addItem("Grouping", "grouping");
    m_categoryCombo->addItem("Folder", "folder");
    m_categoryCombo->addItem("Format", "format");
    m_categoryCombo->addItem("Bitrate / Quality", "bitrate");
    m_categoryCombo->addItem("Rating", "rating");
    m_categoryCombo->addItem("Mood", "mood");
    m_categoryCombo->addItem("BPM / Tempo", "bpm");
    m_categoryCombo->addItem("Play Status", "playStatus");
    m_categoryCombo->addItem("Date Added (Month)", "dateAdded");

    for (const auto& c : customDefs) {
        m_categoryCombo->addItem(QString("Custom: %1").arg(c.name), QString("custom:%1").arg(c.name));
    }
    for (const auto& v : m_virtualDefs) {
        m_categoryCombo->addItem(QString("Virtual: %1").arg(v.name), QString("virtual:%1").arg(v.name));
    }

    const int idx = m_categoryCombo->findData(m_selectedCategory);
    m_categoryCombo->setCurrentIndex(idx >= 0 ? idx : 0);
    m_selectedCategory = m_categoryCombo->currentData().toString();
    m_categoryCombo->blockSignals(false);
    rebuildTiles();
}

void ThumbnailBrowser::applyTileSize() {
    m_tileList->setIconSize(QSize(m_thumbPx, m_thumbPx));
    if (m_verticalMode) {
        m_tileList->setViewMode(QListWidget::ListMode);
        m_tileList->setFlow(QListView::TopToBottom);
        m_tileList->setWrapping(false);
        m_tileList->setGridSize(QSize());
        m_tileList->setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        m_tileList->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_tileList->setMinimumHeight(0);
        m_tileList->setMaximumHeight(QWIDGETSIZE_MAX);
        setMinimumHeight(0);
        setMaximumHeight(QWIDGETSIZE_MAX);
        setMinimumWidth(180);
        setMaximumWidth(QWIDGETSIZE_MAX);
    } else {
        m_tileList->setViewMode(QListWidget::IconMode);
        m_tileList->setFlow(QListView::LeftToRight);
        m_tileList->setWrapping(false);
        m_tileList->setGridSize(QSize(m_thumbPx + 26, m_thumbPx + 42));
        m_tileList->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        m_tileList->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
        m_tileList->setFixedHeight(m_thumbPx + 62);
        setMinimumWidth(0);
        setMaximumWidth(QWIDGETSIZE_MAX);
        setFixedHeight(m_thumbPx + 104);
    }
}

void ThumbnailBrowser::setTracks(const QVector<Track>& tracks) {
    m_tracks = tracks;
    rebuildTiles();
}

void ThumbnailBrowser::clearSelection() {
    m_selectedValue.clear();
    m_clearBtn->setEnabled(false);
    m_tileList->blockSignals(true);
    if (m_tileList->count() > 0) m_tileList->setCurrentRow(0);
    m_tileList->blockSignals(false);
    emit filterChanged();
}

QString ThumbnailBrowser::activeFilterSummary() const {
    if (m_selectedValue.isEmpty()) return {};
    return QString("%1: %2").arg(m_categoryCombo->currentText(), m_selectedValue);
}

QStringList ThumbnailBrowser::valuesForTrack(const Track& t, const QString& categoryKey) const {
    if (categoryKey == "album") {
        return {t.album.trimmed().isEmpty() ? "Unknown Album" : t.album.trimmed()};
    }
    if (categoryKey == "folder") {
        const QString dir = QFileInfo(t.path).dir().dirName();
        return {dir.isEmpty() ? "(Root)" : dir};
    }
    if (categoryKey == "bitrate") {
        const QString fmt = t.format.toUpper();
        if (fmt == "FLAC" || fmt == "WAV" || fmt == "ALAC" || fmt == "APE" || fmt == "WV") {
            return {"Lossless"};
        }
        if (t.bitrate >= 300) return {"320 kbps"};
        if (t.bitrate >= 192) return {"192–256 kbps"};
        if (t.bitrate > 0) return {"< 192 kbps"};
        return {"Unknown Bitrate"};
    }
    if (categoryKey == "bpm") {
        if (t.bpm <= 0) return {"Unanalyzed"};
        if (t.bpm < 90) return {"Slow (< 90 BPM)"};
        if (t.bpm < 120) return {"Medium (90–119 BPM)"};
        if (t.bpm < 140) return {"Upbeat (120–139 BPM)"};
        return {"Fast (140+ BPM)"};
    }
    if (categoryKey == "playStatus") {
        if (t.playCount <= 0) return {"Never Played"};
        if (t.playCount >= 5) return {"Most Played (5+)"};
        return {"Played (1–4)"};
    }
    if (categoryKey == "dateAdded") {
        if (t.dateAdded <= 0) return {"Unknown Date"};
        return {QDateTime::fromSecsSinceEpoch(t.dateAdded).toString("yyyy-MM")};
    }
    if (categoryKey == "decade") {
        if (t.year >= 1900 && t.year <= 2099) {
            return {QString("%1s").arg((t.year / 10) * 10)};
        }
        return {"Unknown Decade"};
    }
    if (categoryKey == "genre") {
        if (t.genre.trimmed().isEmpty()) return {"Unknown Genre"};
        QStringList out;
        for (const QString& p : t.genre.split(';', Qt::SkipEmptyParts)) {
            const QString g = p.trimmed();
            if (!g.isEmpty()) out.append(g);
        }
        return out.isEmpty() ? QStringList{"Unknown Genre"} : out;
    }
    if (categoryKey == "albumArtist") {
        if (t.isCompilation || t.albumArtist.compare("Various Artists", Qt::CaseInsensitive) == 0) {
            return {"Various Artists"};
        }
        const QString aa = !t.albumArtist.trimmed().isEmpty() ? t.albumArtist : t.artist;
        if (aa.trimmed().isEmpty()) return {"Unknown Artist"};
        QStringList out;
        for (const QString& p : aa.split(';', Qt::SkipEmptyParts)) {
            const QString a = p.trimmed();
            if (!a.isEmpty()) out.append(a);
        }
        return out.isEmpty() ? QStringList{"Unknown Artist"} : out;
    }
    if (categoryKey == "artist") {
        if (t.artist.trimmed().isEmpty()) return {"Unknown Artist"};
        QStringList out;
        for (const QString& p : t.artist.split(';', Qt::SkipEmptyParts)) {
            const QString a = p.trimmed();
            if (!a.isEmpty()) out.append(a);
        }
        return out.isEmpty() ? QStringList{"Unknown Artist"} : out;
    }
    if (categoryKey == "year") {
        return {t.year > 0 ? QString::number(t.year) : "Unknown Year"};
    }
    if (categoryKey == "albumType") {
        if (t.albumType.trimmed().isEmpty()) return {"Studio"};
        QStringList out;
        for (const QString& p : t.albumType.split(';', Qt::SkipEmptyParts)) {
            const QString clean = p.trimmed();
            if (!clean.isEmpty()) out.append(clean);
        }
        return out.isEmpty() ? QStringList{"Studio"} : out;
    }
    if (categoryKey == "format") {
        return {t.format.isEmpty() ? "Unknown" : t.format.toUpper()};
    }
    if (categoryKey == "rating") {
        return {t.rating > 0 ? QString("★").repeated(qMax(1, t.rating / 2)) : "Unrated"};
    }
    if (categoryKey == "mood") {
        return {t.mood.isEmpty() ? "No Mood" : t.mood};
    }
    if (categoryKey == "composer") {
        if (t.composer.trimmed().isEmpty()) return {"Unknown Composer"};
        QStringList out;
        for (const QString& p : t.composer.split(';', Qt::SkipEmptyParts)) {
            const QString c = p.trimmed();
            if (!c.isEmpty()) out.append(c);
        }
        return out.isEmpty() ? QStringList{"Unknown Composer"} : out;
    }
    if (categoryKey == "grouping") {
        return {t.grouping.trimmed().isEmpty() ? "(Ungrouped)" : t.grouping.trimmed()};
    }
    if (categoryKey == "publisher") {
        if (t.publisher.trimmed().isEmpty()) return {"Unknown Label"};
        QStringList out;
        for (const QString& p : t.publisher.split(';', Qt::SkipEmptyParts)) {
            const QString l = p.trimmed();
            if (!l.isEmpty()) out.append(l);
        }
        return out.isEmpty() ? QStringList{"Unknown Label"} : out;
    }
    if (categoryKey.startsWith("custom:")) {
        const QString name = categoryKey.mid(7);
        for (auto it = t.customTags.begin(); it != t.customTags.end(); ++it) {
            if (it.key().compare(name, Qt::CaseInsensitive) == 0 && !it.value().trimmed().isEmpty()) {
                return {it.value().trimmed()};
            }
        }
        return {"(Unassigned)"};
    }
    if (categoryKey.startsWith("virtual:")) {
        const QString name = categoryKey.mid(8);
        for (const auto& v : m_virtualDefs) {
            if (v.name == name) {
                const QString res = CustomTagsManager::evaluateVirtualTag(v.formula, t);
                return {res.isEmpty() ? "(Empty)" : res};
            }
        }
    }
    return {};
}

bool ThumbnailBrowser::matchesTrack(const Track& t) const {
    if (m_selectedValue.isEmpty()) return true;
    for (const QString& v : valuesForTrack(t, m_selectedCategory)) {
        if (v.compare(m_selectedValue, Qt::CaseInsensitive) == 0) return true;
    }
    return false;
}

void ThumbnailBrowser::rebuildTiles() {
    struct GroupInfo {
        QString label;
        QString artHash;
        QString sampleTrackPath;
        int count = 0;
    };

    QHash<QString, GroupInfo> groups;
    for (const Track& t : m_tracks) {
        for (const QString& val : valuesForTrack(t, m_selectedCategory)) {
            const QString key = val.toLower();
            auto it = groups.find(key);
            if (it == groups.end()) {
                groups.insert(key, {val, t.artHash, t.path, 1});
            } else {
                ++it.value().count;
                if (it.value().artHash.isEmpty() && !t.artHash.isEmpty()) {
                    it.value().artHash = t.artHash;
                }
            }
        }
    }

    QVector<GroupInfo> sorted = groups.values().toVector();
    const bool numericDesc = (m_selectedCategory == "decade" || m_selectedCategory == "year");
    const bool isArtistCat = (m_selectedCategory == "artist" || m_selectedCategory == "albumArtist");
    std::sort(sorted.begin(), sorted.end(), [numericDesc](const GroupInfo& a, const GroupInfo& b) {
        if (numericDesc) {
            const bool aUnk = a.label.startsWith("Unknown");
            const bool bUnk = b.label.startsWith("Unknown");
            if (aUnk != bUnk) return !aUnk;
            return a.label > b.label;
        }
        return a.label.compare(b.label, Qt::CaseInsensitive) < 0;
    });

    if (m_hydrateTimer) m_hydrateTimer->stop();
    m_hydrateIndex = 1;
    m_autoFetchQueued = 0;

    m_tileList->setUpdatesEnabled(false);
    m_tileList->blockSignals(true);
    m_tileList->clear();

    const QIcon defaultPlaceholder(makeBadgeThumb("...", m_thumbPx));
    auto* allItem = new QListWidgetItem(
        QIcon(makeBadgeThumb("ALL", m_thumbPx)),
        QString("All\n(%1)").arg(m_tracks.size()));
    allItem->setData(Qt::UserRole, "");
    m_tileList->addItem(allItem);

    int restoreRow = 0;
    for (int i = 0; i < sorted.size(); ++i) {
        const auto& g = sorted[i];
        auto* item = new QListWidgetItem(
            defaultPlaceholder,
            QString("%1\n(%2)").arg(g.label).arg(g.count));
        item->setData(Qt::UserRole, g.label);
        item->setData(Qt::UserRole + 1, g.artHash);
        item->setData(Qt::UserRole + 2, g.sampleTrackPath);
        item->setToolTip(QString("%1 — %2 track(s)%3")
                             .arg(g.label)
                             .arg(g.count)
                             .arg(isArtistCat ? "\nRight-click to set or re-fetch artist picture" : ""));
        m_tileList->addItem(item);

        if (!m_selectedValue.isEmpty() && g.label.compare(m_selectedValue, Qt::CaseInsensitive) == 0) {
            restoreRow = i + 1;
        }
    }

    m_tileList->setCurrentRow(restoreRow);
    if (restoreRow == 0) {
        m_selectedValue.clear();
        m_clearBtn->setEnabled(false);
    }
    m_tileList->blockSignals(false);
    m_tileList->setUpdatesEnabled(true);

    if (m_tileList->count() > 1 && m_hydrateTimer) {
        m_hydrateTimer->start();
    }
}

void ThumbnailBrowser::hydrateNextBatch() {
    if (!m_tileList || m_hydrateIndex >= m_tileList->count()) {
        if (m_hydrateTimer) m_hydrateTimer->stop();
        return;
    }

    const bool isArtistCat = (m_selectedCategory == "artist" || m_selectedCategory == "albumArtist");
    static constexpr int kBatchSize = 12;
    const int end = qMin(m_tileList->count(), m_hydrateIndex + kBatchSize);

    for (int i = m_hydrateIndex; i < end; ++i) {
        QListWidgetItem* item = m_tileList->item(i);
        if (!item) continue;
        const QString label = item->data(Qt::UserRole).toString();
        const QString artHash = item->data(Qt::UserRole + 1).toString();
        const QString samplePath = item->data(Qt::UserRole + 2).toString();

        QPixmap px;
        if (isArtistCat && m_artistImageCache) {
            QPixmap artistPx = m_artistImageCache->getArtistImage(label, samplePath);
            if (!artistPx.isNull()) {
                px = ArtistImageCache::makeCircularPixmap(artistPx, m_thumbPx);
            } else if (m_autoFetchQueued < 30) {
                ++m_autoFetchQueued;
                m_artistImageCache->requestArtistImage(label, samplePath);
            }
        }
        if (px.isNull() && !artHash.isEmpty() && m_artCache) {
            // Asynchronous non-blocking fetch; returns cached pixmap or lightweight placeholder
            QPixmap art = m_artCache->getArtwork(artHash, m_thumbPx);
            if (!art.isNull()) {
                px = isArtistCat
                    ? ArtistImageCache::makeCircularPixmap(art, m_thumbPx)
                    : art;
            }
        }
        if (px.isNull()) {
            px = makeBadgeThumb(label, m_thumbPx);
        }
        item->setIcon(QIcon(px));
    }

    m_hydrateIndex = end;
    if (m_hydrateIndex >= m_tileList->count() && m_hydrateTimer) {
        m_hydrateTimer->stop();
    }
}

void ThumbnailBrowser::onArtworkLoaded(const QString& artHash, int sizePx) {
    if (sizePx != m_thumbPx || artHash.isEmpty() || !m_artCache) return;
    const bool isArtistCat = (m_selectedCategory == "artist" || m_selectedCategory == "albumArtist");
    const QPixmap art = m_artCache->getArtwork(artHash, m_thumbPx);
    if (art.isNull()) return;
    const QIcon icon(isArtistCat ? ArtistImageCache::makeCircularPixmap(art, m_thumbPx) : art);

    for (int i = 1; i < m_tileList->count(); ++i) {
        QListWidgetItem* item = m_tileList->item(i);
        if (!item) continue;
        if (item->data(Qt::UserRole + 1).toString() != artHash) continue;
        // Don't overwrite an already-loaded artist picture with album art
        if (isArtistCat && m_artistImageCache &&
            m_artistImageCache->hasCachedImage(item->data(Qt::UserRole).toString())) {
            continue;
        }
        item->setIcon(icon);
    }
}

void ThumbnailBrowser::updateArtistTile(const QString& artistName, const QPixmap& px) {
    if (px.isNull()) return;
    if (m_selectedCategory != "artist" && m_selectedCategory != "albumArtist") return;
    const QString target = ArtistImageCache::primaryArtistName(artistName).toLower();
    if (target.isEmpty()) return;

    const QIcon circularIcon(ArtistImageCache::makeCircularPixmap(px, m_thumbPx));
    for (int i = 1; i < m_tileList->count(); ++i) {
        QListWidgetItem* item = m_tileList->item(i);
        if (!item) continue;
        const QString itemArtist = ArtistImageCache::primaryArtistName(item->data(Qt::UserRole).toString()).toLower();
        if (itemArtist == target) {
            item->setIcon(circularIcon);
        }
    }
}

void ThumbnailBrowser::showTileContextMenu(const QPoint& pos) {
    if (!m_artistImageCache) return;
    if (m_selectedCategory != "artist" && m_selectedCategory != "albumArtist") return;
    QListWidgetItem* item = m_tileList->itemAt(pos);
    if (!item) return;
    const QString artist = item->data(Qt::UserRole).toString().trimmed();
    if (artist.isEmpty() || artist.compare("Various Artists", Qt::CaseInsensitive) == 0 ||
        artist.compare("Unknown Artist", Qt::CaseInsensitive) == 0) {
        return;
    }

    QMenu menu(this);
    connect(menu.addAction("Set Artist Picture from File..."), &QAction::triggered, this, [this, artist]() {
        const QString file = QFileDialog::getOpenFileName(
            this, QString("Choose Artist Picture for %1").arg(artist),
            QString(), "Images (*.png *.jpg *.jpeg *.webp *.bmp)");
        if (!file.isEmpty()) {
            m_artistImageCache->setCustomArtistImage(artist, file);
        }
    });
    connect(menu.addAction("Re-fetch Artist Picture Online"), &QAction::triggered, this, [this, artist]() {
        m_artistImageCache->requestArtistImage(artist, QString(), true);
    });
    QAction* clearAct = menu.addAction("Clear Cached Artist Picture");
    clearAct->setEnabled(m_artistImageCache->hasCachedImage(artist));
    connect(clearAct, &QAction::triggered, this, [this, artist]() {
        m_artistImageCache->clearArtistImage(artist);
    });
    menu.exec(m_tileList->viewport()->mapToGlobal(pos));
}

} // namespace honeycomb
