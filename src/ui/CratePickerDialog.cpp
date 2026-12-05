#include "CratePickerDialog.h"

#include <QDateTime>
#include <QFrame>
#include <QHBoxLayout>
#include <QRandomGenerator>
#include <QScrollArea>
#include <QSet>
#include <QVBoxLayout>
#include <algorithm>

namespace honeycomb {

CratePickerDialog::CratePickerDialog(Database* db,
                                     ArtCache* artCache,
                                     QWidget* parent)
    : QDialog(parent), m_db(db), m_artCache(artCache) {
    setWindowTitle("🎲 Spin the Crate — Visual Album Discovery");
    resize(980, 680);

    auto* root = new QVBoxLayout(this);
    root->setSpacing(8);

    auto* tabs = new QTabWidget(this);

    // Tab 1: Random Covers with Genre / Decade / Type filters
    auto* randTab = new QWidget(tabs);
    auto* randLay = new QVBoxLayout(randTab);
    auto* filterBar = new QHBoxLayout();
    m_genreCombo = new QComboBox(randTab);
    m_genreCombo->addItem("All Genres", "");
    m_decadeCombo = new QComboBox(randTab);
    m_decadeCombo->addItem("All Decades", 0);
    m_typeCombo = new QComboBox(randTab);
    m_typeCombo->addItem("All Types", "");
    auto* rerollBtn = new QPushButton("🎲 Re-Roll 8 Covers", randTab);
    rerollBtn->setStyleSheet("QPushButton { background: #f5a623; color: #12141c; font-weight: 700; padding: 5px 14px; border-radius: 5px; }");
    filterBar->addWidget(new QLabel("Genre:", randTab));
    filterBar->addWidget(m_genreCombo);
    filterBar->addWidget(new QLabel("Decade:", randTab));
    filterBar->addWidget(m_decadeCombo);
    filterBar->addWidget(new QLabel("Type:", randTab));
    filterBar->addWidget(m_typeCombo);
    filterBar->addStretch(1);
    filterBar->addWidget(rerollBtn);
    randLay->addLayout(filterBar);

    auto* randScroll = new QScrollArea(randTab);
    randScroll->setWidgetResizable(true);
    randScroll->setFrameShape(QFrame::NoFrame);
    m_randomContainer = new QWidget(randScroll);
    m_randomGrid = new QGridLayout(m_randomContainer);
    m_randomGrid->setSpacing(14);
    randScroll->setWidget(m_randomContainer);
    randLay->addWidget(randScroll, 1);
    tabs->addTab(randTab, "🎲 Random Covers");

    // Tab 2: Forgotten Gems
    auto* forgTab = new QWidget(tabs);
    auto* forgLay = new QVBoxLayout(forgTab);
    auto* forgHdr = new QHBoxLayout();
    auto* forgInfo = new QLabel("4–5★ or ❤️ Loved albums you haven't spun recently.", forgTab);
    forgInfo->setStyleSheet("color: #9aa0b4; font-size: 12px;");
    auto* forgRollBtn = new QPushButton("🎲 Shuffle Gems", forgTab);
    forgHdr->addWidget(forgInfo);
    forgHdr->addStretch(1);
    forgHdr->addWidget(forgRollBtn);
    forgLay->addLayout(forgHdr);

    auto* forgScroll = new QScrollArea(forgTab);
    forgScroll->setWidgetResizable(true);
    forgScroll->setFrameShape(QFrame::NoFrame);
    m_forgottenContainer = new QWidget(forgScroll);
    m_forgottenGrid = new QGridLayout(m_forgottenContainer);
    m_forgottenGrid->setSpacing(14);
    forgScroll->setWidget(m_forgottenContainer);
    forgLay->addWidget(forgScroll, 1);
    tabs->addTab(forgTab, "💎 Forgotten Gems");

    // Tab 3: Never Played
    auto* unpTab = new QWidget(tabs);
    auto* unpLay = new QVBoxLayout(unpTab);
    auto* unpHdr = new QHBoxLayout();
    auto* unpInfo = new QLabel("Albums sitting in your collection with 0 plays — give something new a spin!", unpTab);
    unpInfo->setStyleSheet("color: #9aa0b4; font-size: 12px;");
    auto* unpRollBtn = new QPushButton("🎲 Roll Unplayed", unpTab);
    unpHdr->addWidget(unpInfo);
    unpHdr->addStretch(1);
    unpHdr->addWidget(unpRollBtn);
    unpLay->addLayout(unpHdr);

    auto* unpScroll = new QScrollArea(unpTab);
    unpScroll->setWidgetResizable(true);
    unpScroll->setFrameShape(QFrame::NoFrame);
    m_unplayedContainer = new QWidget(unpScroll);
    m_unplayedGrid = new QGridLayout(m_unplayedContainer);
    m_unplayedGrid->setSpacing(14);
    unpScroll->setWidget(m_unplayedContainer);
    unpLay->addWidget(unpScroll, 1);
    tabs->addTab(unpTab, "📦 Never Played");

    root->addWidget(tabs, 1);

    auto* bottomRow = new QHBoxLayout();
    bottomRow->addStretch(1);
    auto* closeBtn = new QPushButton("Close", this);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    bottomRow->addWidget(closeBtn);
    root->addLayout(bottomRow);

    loadCatalog();
    populateRandomGrid();
    populateForgottenGrid();
    populateNeverPlayedGrid();

    connect(rerollBtn, &QPushButton::clicked, this, &CratePickerDialog::populateRandomGrid);
    connect(m_genreCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, &CratePickerDialog::populateRandomGrid);
    connect(m_decadeCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, &CratePickerDialog::populateRandomGrid);
    connect(m_typeCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, &CratePickerDialog::populateRandomGrid);
    connect(forgRollBtn, &QPushButton::clicked, this, &CratePickerDialog::populateForgottenGrid);
    connect(unpRollBtn, &QPushButton::clicked, this, &CratePickerDialog::populateNeverPlayedGrid);
}

void CratePickerDialog::loadCatalog() {
    m_catalog.clear();
    if (!m_db) return;

    const QVector<Track> allTracks = m_db->queryTracks(
        RuleGroup{}, QString{}, SortOrder::AlbumArtistYear, QString{}, QString{}, 0, LimitOrder::Random);

    QHash<QString, CrateAlbum> byAlb;
    QSet<QString> genres;
    QSet<int> decades;
    QSet<QString> types;

    for (const Track& t : allTracks) {
        const QString aa = (t.isCompilation || t.albumArtist.compare("Various Artists", Qt::CaseInsensitive) == 0)
            ? QStringLiteral("Various Artists")
            : (!t.albumArtist.trimmed().isEmpty() ? t.albumArtist.trimmed() : t.artist.trimmed());
        const QString alb = t.album.trimmed().isEmpty() ? QStringLiteral("Unknown Album") : t.album.trimmed();
        const QString key = aa.toLower() + "||" + alb.toLower();

        auto& c = byAlb[key];
        if (c.info.trackCount == 0) {
            c.info.album = alb;
            c.info.albumArtist = aa;
            c.info.year = t.year;
            c.info.genre = t.genre;
            c.info.isCompilation = t.isCompilation;
            c.info.albumType = t.albumType;
            c.info.artHash = t.artHash;
            c.info.firstTrackPath = t.path;
        } else {
            if (c.info.artHash.isEmpty() && !t.artHash.isEmpty()) c.info.artHash = t.artHash;
            if (c.info.year == 0 && t.year > 0) c.info.year = t.year;
            if (c.info.albumType.isEmpty() && !t.albumType.isEmpty()) c.info.albumType = t.albumType;
        }
        c.info.trackCount += 1;
        c.info.totalDurationMs += t.durationMs;
        c.totalPlays += t.playCount;
        c.maxRating = qMax(c.maxRating, t.rating);
        if (t.isLoved) c.hasLoved = true;
        if (t.lastPlayed > c.lastPlayedAt) c.lastPlayedAt = t.lastPlayed;

        if (!t.genre.trimmed().isEmpty()) {
            for (const QString& g : t.genre.split(';', Qt::SkipEmptyParts)) {
                if (!g.trimmed().isEmpty()) genres.insert(g.trimmed());
            }
        }
        if (t.year >= 1920 && t.year <= 2099) decades.insert((t.year / 10) * 10);
        const QString effType = t.albumType.trimmed().isEmpty()
            ? (t.isCompilation ? QStringLiteral("Compilation") : QStringLiteral("Studio"))
            : t.albumType.split(';', Qt::SkipEmptyParts).value(0).trimmed();
        types.insert(effType);
    }

    m_catalog = byAlb.values().toVector();

    QStringList gList = genres.values();
    gList.sort(Qt::CaseInsensitive);
    for (const QString& g : gList) m_genreCombo->addItem(g, g);

    QList<int> dList = decades.values();
    std::sort(dList.begin(), dList.end(), std::greater<int>());
    for (int d : dList) m_decadeCombo->addItem(QString("%1s").arg(d), d);

    QStringList tList = types.values();
    tList.sort(Qt::CaseInsensitive);
    for (const QString& tp : tList) m_typeCombo->addItem(tp, tp);
}

void CratePickerDialog::populateRandomGrid() {
    const QString wantGenre = m_genreCombo->currentData().toString();
    const int wantDecade = m_decadeCombo->currentData().toInt();
    const QString wantType = m_typeCombo->currentData().toString();

    QVector<CrateAlbum> pool;
    for (const auto& c : m_catalog) {
        if (!wantGenre.isEmpty() && !c.info.genre.contains(wantGenre, Qt::CaseInsensitive)) continue;
        if (wantDecade > 0 && ((c.info.year / 10) * 10) != wantDecade) continue;
        if (!wantType.isEmpty()) {
            const QString effType = c.info.albumType.trimmed().isEmpty()
                ? (c.info.isCompilation ? QStringLiteral("Compilation") : QStringLiteral("Studio"))
                : c.info.albumType.split(';', Qt::SkipEmptyParts).value(0).trimmed();
            if (effType.compare(wantType, Qt::CaseInsensitive) != 0) continue;
        }
        pool.append(c);
    }
    std::shuffle(pool.begin(), pool.end(), *QRandomGenerator::global());
    if (pool.size() > 8) pool.resize(8);
    renderCards(m_randomGrid, m_randomContainer, pool, "No albums match those filters.");
}

void CratePickerDialog::populateForgottenGrid() {
    const int64_t nowSec = QDateTime::currentSecsSinceEpoch();
    const int64_t sixMonthsAgo = nowSec - (180LL * 86400LL);

    QVector<CrateAlbum> pool;
    for (const auto& c : m_catalog) {
        if ((c.maxRating >= 8 || c.hasLoved) && (c.lastPlayedAt == 0 || c.lastPlayedAt < sixMonthsAgo)) {
            pool.append(c);
        }
    }
    // Fallback if library is newer than 6 months: any 4-5* or loved albums
    if (pool.isEmpty()) {
        for (const auto& c : m_catalog) {
            if (c.maxRating >= 8 || c.hasLoved) pool.append(c);
        }
    }
    std::shuffle(pool.begin(), pool.end(), *QRandomGenerator::global());
    if (pool.size() > 8) pool.resize(8);
    renderCards(m_forgottenGrid, m_forgottenContainer, pool,
                "Rate some albums 4–5★ or ❤️ Love tracks to unlock Forgotten Gems!");
}

void CratePickerDialog::populateNeverPlayedGrid() {
    QVector<CrateAlbum> pool;
    for (const auto& c : m_catalog) {
        if (c.totalPlays == 0) pool.append(c);
    }
    std::shuffle(pool.begin(), pool.end(), *QRandomGenerator::global());
    if (pool.size() > 8) pool.resize(8);
    renderCards(m_unplayedGrid, m_unplayedContainer, pool, "Wow — you've played every album in your library!");
}

void CratePickerDialog::renderCards(QGridLayout* grid,
                                    QWidget* parentContainer,
                                    const QVector<CrateAlbum>& items,
                                    const QString& emptyMsg) {
    while (QLayoutItem* it = grid->takeAt(0)) {
        if (QWidget* w = it->widget()) w->deleteLater();
        delete it;
    }
    if (items.isEmpty()) {
        auto* lbl = new QLabel(emptyMsg, parentContainer);
        lbl->setAlignment(Qt::AlignCenter);
        lbl->setStyleSheet("color: #8c92a4; font-size: 13px; padding: 40px;");
        grid->addWidget(lbl, 0, 0);
        return;
    }

    static constexpr int kCols = 4;
    for (int i = 0; i < items.size(); ++i) {
        const auto& c = items[i];
        auto* card = new QFrame(parentContainer);
        card->setStyleSheet(
            "QFrame { background: #181c28; border: 1px solid #282d40; border-radius: 8px; }"
            "QFrame:hover { border-color: #f5a623; }");
        auto* clay = new QVBoxLayout(card);
        clay->setContentsMargins(10, 10, 10, 10);
        clay->setSpacing(6);

        auto* coverLbl = new QLabel(card);
        coverLbl->setFixedSize(190, 190);
        coverLbl->setAlignment(Qt::AlignCenter);
        coverLbl->setStyleSheet("border: none; background: #12151f; border-radius: 4px;");
        if (m_artCache) {
            coverLbl->setPixmap(m_artCache->getFullArtwork(c.info.artHash, 190));
        }
        clay->addWidget(coverLbl, 0, Qt::AlignHCenter);

        auto* titleLbl = new QLabel(c.info.album, card);
        titleLbl->setStyleSheet("font-weight: 700; font-size: 12px; color: #eef1fa; border: none;");
        titleLbl->setWordWrap(true);
        titleLbl->setMaximumHeight(34);
        clay->addWidget(titleLbl);

        const QString sub = c.info.year > 0
            ? QString("%1 • %2").arg(c.info.albumArtist).arg(c.info.year)
            : c.info.albumArtist;
        auto* subLbl = new QLabel(sub, card);
        subLbl->setStyleSheet("font-size: 11px; color: #969db2; border: none;");
        subLbl->setWordWrap(false);
        clay->addWidget(subLbl);

        auto* btnRow = new QHBoxLayout();
        btnRow->setSpacing(6);
        auto* playBtn = new QPushButton("▶ Play", card);
        auto* qBtn = new QPushButton("+ Queue", card);
        playBtn->setStyleSheet("QPushButton { background: #f5a623; color: #12141c; font-weight: 700; padding: 3px 10px; border-radius: 4px; }");
        const Album albCopy = c.info;
        connect(playBtn, &QPushButton::clicked, this, [this, albCopy]() {
            emit playAlbumRequested(albCopy);
            accept();
        });
        connect(qBtn, &QPushButton::clicked, this, [this, albCopy]() {
            emit queueAlbumRequested(albCopy);
        });
        btnRow->addWidget(playBtn, 1);
        btnRow->addWidget(qBtn, 1);
        clay->addLayout(btnRow);

        grid->addWidget(card, i / kCols, i % kCols);
    }
}

} // namespace honeycomb
