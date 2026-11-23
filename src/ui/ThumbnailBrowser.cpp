#include "ThumbnailBrowser.h"

#include <QHBoxLayout>
#include <QHash>
#include <QLabel>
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
    root->setContentsMargins(8, 6, 8, 6);
    root->setSpacing(6);

    auto* bar = new QHBoxLayout();
    bar->setSpacing(8);
    auto* lbl = new QLabel("Thumbnail Browser:", this);
    lbl->setStyleSheet("font-size: 11px; font-weight: 700; color: #f5a623;");

    m_categoryCombo = new QComboBox(this);
    m_sizeCombo = new QComboBox(this);
    m_sizeCombo->addItem("Small", 64);
    m_sizeCombo->addItem("Medium", 84);
    m_sizeCombo->addItem("Large", 112);

    auto* manageTagsBtn = new QPushButton("Custom / Virtual Tags...", this);
    m_clearBtn = new QPushButton("Clear", this);
    m_clearBtn->setEnabled(false);

    bar->addWidget(lbl);
    bar->addWidget(m_categoryCombo);
    bar->addSpacing(8);
    bar->addWidget(new QLabel("Size:", this));
    bar->addWidget(m_sizeCombo);
    bar->addStretch();
    bar->addWidget(manageTagsBtn);
    bar->addWidget(m_clearBtn);
    root->addLayout(bar);

    m_tileList = new QListWidget(this);
    m_tileList->setViewMode(QListWidget::IconMode);
    m_tileList->setFlow(QListView::LeftToRight);
    m_tileList->setWrapping(false);
    m_tileList->setMovement(QListView::Static);
    m_tileList->setResizeMode(QListView::Adjust);
    m_tileList->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_tileList->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_tileList->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    m_tileList->setSelectionMode(QAbstractItemView::SingleSelection);
    m_tileList->setWordWrap(true);
    m_tileList->setSpacing(6);
    m_tileList->setStyleSheet("QListWidget { background: transparent; border: none; }");
    root->addWidget(m_tileList);

    QSettings s("Honeycomb", "Honeycomb");
    m_selectedCategory = s.value("ui/thumbBrowser/category", "decade").toString();
    m_thumbPx = s.value("ui/thumbBrowser/size", 84).toInt();
    const int sizeIdx = m_sizeCombo->findData(m_thumbPx);
    m_sizeCombo->setCurrentIndex(sizeIdx >= 0 ? sizeIdx : 1);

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

void ThumbnailBrowser::reloadCategories() {
    m_virtualDefs = CustomTagsManager::loadVirtualTags();
    const auto customDefs = CustomTagsManager::loadCustomTags();

    m_categoryCombo->blockSignals(true);
    m_categoryCombo->clear();
    m_categoryCombo->addItem("Decade", "decade");
    m_categoryCombo->addItem("Genre", "genre");
    m_categoryCombo->addItem("Album Artist", "albumArtist");
    m_categoryCombo->addItem("Artist", "artist");
    m_categoryCombo->addItem("Year", "year");
    m_categoryCombo->addItem("Album Type", "albumType");
    m_categoryCombo->addItem("Format", "format");
    m_categoryCombo->addItem("Rating", "rating");
    m_categoryCombo->addItem("Mood", "mood");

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
    m_tileList->setGridSize(QSize(m_thumbPx + 26, m_thumbPx + 42));
    m_tileList->setFixedHeight(m_thumbPx + 62);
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
        const QString aa = !t.albumArtist.isEmpty() ? t.albumArtist : t.artist;
        return {aa.isEmpty() ? "Unknown Artist" : aa};
    }
    if (categoryKey == "artist") {
        return {t.artist.isEmpty() ? "Unknown Artist" : t.artist};
    }
    if (categoryKey == "year") {
        return {t.year > 0 ? QString::number(t.year) : "Unknown Year"};
    }
    if (categoryKey == "albumType") {
        return {t.albumType.isEmpty() ? "Studio" : t.albumType};
    }
    if (categoryKey == "format") {
        return {t.format.isEmpty() ? "Unknown" : t.format.toUpper()};
    }
    if (categoryKey == "rating") {
        return {t.rating > 0 ? QString("★").repeated(t.rating) : "Unrated"};
    }
    if (categoryKey == "mood") {
        return {t.mood.isEmpty() ? "No Mood" : t.mood};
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
        int count = 0;
    };

    QHash<QString, GroupInfo> groups;
    for (const Track& t : m_tracks) {
        for (const QString& val : valuesForTrack(t, m_selectedCategory)) {
            const QString key = val.toLower();
            auto it = groups.find(key);
            if (it == groups.end()) {
                groups.insert(key, {val, t.artHash, 1});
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
    std::sort(sorted.begin(), sorted.end(), [numericDesc](const GroupInfo& a, const GroupInfo& b) {
        if (numericDesc) {
            const bool aUnk = a.label.startsWith("Unknown");
            const bool bUnk = b.label.startsWith("Unknown");
            if (aUnk != bUnk) return !aUnk;
            return a.label > b.label;
        }
        return a.label.compare(b.label, Qt::CaseInsensitive) < 0;
    });

    m_tileList->blockSignals(true);
    m_tileList->clear();

    auto* allItem = new QListWidgetItem(
        QIcon(makeBadgeThumb("ALL", m_thumbPx)),
        QString("All\n(%1)").arg(m_tracks.size()));
    allItem->setData(Qt::UserRole, "");
    m_tileList->addItem(allItem);

    int restoreRow = 0;
    for (int i = 0; i < sorted.size(); ++i) {
        const auto& g = sorted[i];
        QPixmap px;
        if (!g.artHash.isEmpty() && m_artCache) {
            px = m_artCache->getFullArtwork(g.artHash, m_thumbPx);
        }
        if (px.isNull()) {
            px = makeBadgeThumb(g.label, m_thumbPx);
        }
        auto* item = new QListWidgetItem(
            QIcon(px.scaled(m_thumbPx, m_thumbPx, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation)),
            QString("%1\n(%2)").arg(g.label).arg(g.count));
        item->setData(Qt::UserRole, g.label);
        item->setToolTip(QString("%1 — %2 track(s)").arg(g.label).arg(g.count));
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
}

} // namespace honeycomb
