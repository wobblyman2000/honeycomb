#include "ArtistsView.h"
#include "TheaterWindow.h"
#include "db/Database.h"

#include <QCompleter>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QMenu>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QRandomGenerator>
#include <QScrollArea>
#include <QSet>
#include <QSettings>
#include <QSplitter>
#include <QUrl>
#include <QUrlQuery>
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

QString fmtTotalDuration(int64_t ms) {
    const int64_t totalMins = ms / 60000;
    const int64_t hrs = totalMins / 60;
    const int64_t mins = totalMins % 60;
    if (hrs > 0) return QString("%1h %2m").arg(hrs).arg(mins);
    return QString("%1m").arg(qMax<int64_t>(1, mins));
}

QString effectiveAlbumType(const QString& rawType, bool isCompilation) {
    const QString t = rawType.split(';', Qt::SkipEmptyParts).value(0).trimmed();
    if (!t.isEmpty()) return t;
    return isCompilation ? QStringLiteral("Compilation") : QStringLiteral("Studio");
}

int albumTypeRank(const QString& type) {
    static const QStringList kOrder = {
        "Studio", "EP", "Single", "Live", "Compilation", "Box Set", "Soundtrack", "Bootleg"
    };
    for (int i = 0; i < kOrder.size(); ++i) {
        if (type.compare(kOrder[i], Qt::CaseInsensitive) == 0) return i;
    }
    return kOrder.size();
}

} // namespace

ArtistsView::ArtistsView(ArtCache* artCache,
                         ArtistImageCache* artistImages,
                         QWidget* parent)
    : QWidget(parent), m_artCache(artCache), m_artistImages(artistImages) {
    QSettings settings("Honeycomb", "Honeycomb");
    m_coversMode = settings.value("artistsView/coversMode", true).toBool();
    const int savedArtSize = qBound(120, settings.value("artistsView/artSize", 240).toInt(), 360);
    const int savedAlbumSort = qBound(0, settings.value("artistsView/albumSort", 0).toInt(), 4);
    const int savedArtistSort = qBound(0, settings.value("artistsView/artistSort", 0).toInt(), 2);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);

    auto* splitter = new QSplitter(Qt::Horizontal, this);

    // Left: Artist portrait list + filter + sort
    auto* leftPane = new QWidget(splitter);
    auto* leftLay = new QVBoxLayout(leftPane);
    leftLay->setContentsMargins(0, 0, 4, 0);
    leftLay->setSpacing(6);

    m_filterEdit = new QLineEdit(leftPane);
    m_filterEdit->setPlaceholderText("Filter artists...");
    m_filterEdit->setClearButtonEnabled(true);
    leftLay->addWidget(m_filterEdit);

    auto* sortRow = new QHBoxLayout();
    sortRow->setContentsMargins(0, 0, 0, 0);
    sortRow->setSpacing(6);
    auto* sortLbl = new QLabel("Sort:", leftPane);
    sortLbl->setStyleSheet("color: #8c92a4; font-size: 11px;");
    m_artistSortCombo = new QComboBox(leftPane);
    m_artistSortCombo->addItems({"A–Z", "Most Albums", "Most Tracks"});
    m_artistSortCombo->setCurrentIndex(savedArtistSort);
    m_artistSortCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    m_artistSortCombo->setMinimumWidth(120);
    m_artistSortCombo->setToolTip("Sort artist list");
    m_artistCountLabel = new QLabel("", leftPane);
    m_artistCountLabel->setStyleSheet("color: #8c92a4; font-size: 11px;");
    m_artistCountLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    sortRow->addWidget(sortLbl);
    sortRow->addWidget(m_artistSortCombo);
    sortRow->addStretch(1);
    sortRow->addWidget(m_artistCountLabel);
    leftLay->addLayout(sortRow);

    m_artistList = new QListWidget(leftPane);
    m_artistList->setIconSize(QSize(48, 48));
    m_artistList->setUniformItemSizes(true);
    m_artistList->setSpacing(2);
    m_artistList->setContextMenuPolicy(Qt::CustomContextMenu);
    leftLay->addWidget(m_artistList, 1);

    // Right: Artist hero banner + Controls bar + Discography stack (Large Covers Grid / Tracks Tree)
    auto* rightPane = new QWidget(splitter);
    auto* rightLay = new QVBoxLayout(rightPane);
    rightLay->setContentsMargins(6, 0, 0, 0);
    rightLay->setSpacing(8);

    auto* banner = new QWidget(rightPane);
    banner->setObjectName("artistBanner");
    banner->setStyleSheet("#artistBanner { background: #181b25; border: 1px solid #262a3a; border-radius: 8px; }");
    auto* banLay = new QHBoxLayout(banner);
    banLay->setContentsMargins(14, 12, 14, 12);
    banLay->setSpacing(14);

    m_bannerPic = new QLabel(banner);
    m_bannerPic->setFixedSize(104, 104);
    m_bannerPic->setAlignment(Qt::AlignCenter);

    auto* banTextLay = new QVBoxLayout();
    banTextLay->setSpacing(4);
    m_bannerLogo = new QLabel(banner);
    m_bannerLogo->setVisible(false);
    m_bannerLogo->setMaximumHeight(58);
    m_bannerLogo->setStyleSheet("background: transparent; border: none;");
    m_bannerTitle = new QLabel("Select an artist", banner);
    m_bannerTitle->setStyleSheet("font-size: 20px; font-weight: 700; color: #eceff8; background: transparent; border: none;");
    m_bannerMeta = new QLabel("", banner);
    m_bannerMeta->setStyleSheet("font-size: 12px; color: #a4abbe; background: transparent; border: none;");
    m_bannerGenres = new QLabel("", banner);
    m_bannerGenres->setStyleSheet("font-size: 11px; color: #f5a623; background: transparent; border: none;");
    m_bannerGenres->setVisible(false);

    auto* banPlayRow = new QHBoxLayout();
    banPlayRow->setSpacing(6);
    m_playAllBtn = new QPushButton("▶ Play All", banner);
    m_shuffleBtn = new QPushButton("🔀 Shuffle", banner);
    m_queueAllBtn = new QPushButton("+ Queue", banner);
    banPlayRow->addWidget(m_playAllBtn);
    banPlayRow->addWidget(m_shuffleBtn);
    banPlayRow->addWidget(m_queueAllBtn);
    banPlayRow->addStretch(1);

    auto* banToolsRow = new QHBoxLayout();
    banToolsRow->setSpacing(6);
    m_setPicBtn = new QPushButton("Picture...", banner);
    m_setPicBtn->setToolTip("Set custom artist portrait picture");
    m_setLogoBtn = new QPushButton("Logo...", banner);
    m_setLogoBtn->setToolTip("Choose a transparent PNG band logo (shown in Artist View, Now Playing & Theater Mode)");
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
    m_addLinkBtn = new QPushButton("+ Link Member / Band", banner);
    m_addLinkBtn->setToolTip("Link band members, solo projects, or related artists bidirectionally");
    connect(m_addLinkBtn, &QPushButton::clicked, this, &ArtistsView::openAddLinkDialog);
    m_fetchMembersBtn = new QPushButton("✨ Fetch Members", banner);
    m_fetchMembersBtn->setToolTip("Auto-fetch band members & associated bands from MusicBrainz");
    connect(m_fetchMembersBtn, &QPushButton::clicked, this, &ArtistsView::fetchMembersFromMusicBrainz);
    banToolsRow->addWidget(m_setPicBtn);
    banToolsRow->addWidget(m_setLogoBtn);
    banToolsRow->addWidget(m_addLinkBtn);
    banToolsRow->addWidget(m_fetchMembersBtn);
    banToolsRow->addStretch(1);

    banTextLay->addWidget(m_bannerLogo);
    banTextLay->addWidget(m_bannerTitle);
    banTextLay->addWidget(m_bannerMeta);
    banTextLay->addWidget(m_bannerGenres);
    banTextLay->addLayout(banPlayRow);
    banTextLay->addLayout(banToolsRow);

    banLay->addWidget(m_bannerPic);
    banLay->addLayout(banTextLay, 1);
    rightLay->addWidget(banner);

    // Band Members / Member Of / Related Artists clickable strip
    m_linksBar = new QWidget(rightPane);
    m_linksBar->setObjectName("artistLinksBar");
    m_linksBar->setStyleSheet("#artistLinksBar { background: #141720; border: 1px solid #242838; border-radius: 6px; }");
    auto* linksOuter = new QHBoxLayout(m_linksBar);
    linksOuter->setContentsMargins(8, 5, 8, 5);
    linksOuter->setSpacing(6);

    auto* linksScroll = new QScrollArea(m_linksBar);
    linksScroll->setWidgetResizable(true);
    linksScroll->setFrameShape(QFrame::NoFrame);
    linksScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    linksScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    linksScroll->setFixedHeight(32);
    linksScroll->setStyleSheet("background: transparent;");

    auto* linksInner = new QWidget(linksScroll);
    linksInner->setStyleSheet("background: transparent;");
    m_linksLayout = new QHBoxLayout(linksInner);
    m_linksLayout->setContentsMargins(0, 0, 0, 0);
    m_linksLayout->setSpacing(6);
    linksScroll->setWidget(linksInner);

    m_linksStatusLabel = new QLabel("", m_linksBar);
    m_linksStatusLabel->setStyleSheet("color: #8c92a4; font-size: 11px; background: transparent;");
    m_linksStatusLabel->setVisible(false);

    linksOuter->addWidget(linksScroll, 1);
    linksOuter->addWidget(m_linksStatusLabel);
    m_linksBar->setVisible(false);
    rightLay->addWidget(m_linksBar);

    // Row 1: Album-type filter pills (scrollable horizontally so many types never crush controls)
    auto* pillScroll = new QScrollArea(rightPane);
    pillScroll->setWidgetResizable(true);
    pillScroll->setFrameShape(QFrame::NoFrame);
    pillScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    pillScroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    pillScroll->setFixedHeight(30);
    pillScroll->setStyleSheet("background: transparent;");
    m_pillContainer = new QWidget(pillScroll);
    m_pillContainer->setStyleSheet("background: transparent;");
    m_pillLayout = new QHBoxLayout(m_pillContainer);
    m_pillLayout->setContentsMargins(0, 0, 0, 0);
    m_pillLayout->setSpacing(5);
    pillScroll->setWidget(m_pillContainer);
    rightLay->addWidget(pillScroll);

    // Row 2: Sort / Group selector + Cover Size slider + Covers / Tracks view toggle
    auto* controlsRow = new QHBoxLayout();
    controlsRow->setContentsMargins(0, 0, 0, 0);
    controlsRow->setSpacing(8);

    auto* albSortLbl = new QLabel("Sort:", rightPane);
    albSortLbl->setStyleSheet("color: #8c92a4; font-size: 11px;");
    m_albumSortCombo = new QComboBox(rightPane);
    m_albumSortCombo->addItems({
        "Year ↑ (Oldest)",
        "Year ↓ (Newest)",
        "Title A–Z",
        "Group by Type",
        "Group by Decade"
    });
    m_albumSortCombo->setCurrentIndex(savedAlbumSort);
    m_albumSortCombo->setSizeAdjustPolicy(QComboBox::AdjustToContents);
    m_albumSortCombo->setMinimumWidth(145);
    m_albumSortCombo->setToolTip("Sort or group this artist's discography");
    controlsRow->addWidget(albSortLbl);
    controlsRow->addWidget(m_albumSortCombo);
    controlsRow->addStretch(1);

    m_zoomLabel = new QLabel("Cover:", rightPane);
    m_zoomLabel->setStyleSheet("color: #8c92a4; font-size: 11px;");
    m_coverSizeSlider = new QSlider(Qt::Horizontal, rightPane);
    m_coverSizeSlider->setRange(120, 360);
    m_coverSizeSlider->setValue(savedArtSize);
    m_coverSizeSlider->setFixedWidth(110);
    m_coverSizeSlider->setToolTip("Adjust album cover size (or Ctrl+Scroll over covers)");
    controlsRow->addWidget(m_zoomLabel);
    controlsRow->addWidget(m_coverSizeSlider);

    m_coversModeBtn = new QPushButton("🖼 Covers", rightPane);
    m_coversModeBtn->setCheckable(true);
    m_coversModeBtn->setToolTip("Show large album covers with full Album View options");
    m_tracksModeBtn = new QPushButton("☰ Tracks", rightPane);
    m_tracksModeBtn->setCheckable(true);
    m_tracksModeBtn->setToolTip("Show expanded albums & tracks list");
    const QString modeBtnStyle =
        "QPushButton { padding: 4px 10px; font-size: 11px; border-radius: 5px; }"
        "QPushButton:checked { background: #f5a623; color: #12141c; font-weight: 700; }";
    m_coversModeBtn->setStyleSheet(modeBtnStyle);
    m_tracksModeBtn->setStyleSheet(modeBtnStyle);
    controlsRow->addWidget(m_coversModeBtn);
    controlsRow->addWidget(m_tracksModeBtn);

    rightLay->addLayout(controlsRow);

    // Content stack: Page 0 = AlbumGridView (large covers), Page 1 = Discography Tree
    m_contentStack = new QStackedWidget(rightPane);

    m_albumGrid = new AlbumGridView(m_artCache, m_contentStack);
    m_albumGrid->setArtworkSize(savedArtSize);
    m_contentStack->addWidget(m_albumGrid);

    m_discogTree = new QTreeWidget(m_contentStack);
    m_discogTree->setColumnCount(5);
    m_discogTree->setHeaderLabels({"#", "Title / Album", "Year", "Duration", "Rating"});
    m_discogTree->setRootIsDecorated(true);
    m_discogTree->setAlternatingRowColors(true);
    m_discogTree->setIconSize(QSize(44, 44));
    m_discogTree->header()->setStretchLastSection(false);
    m_discogTree->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_discogTree->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    m_discogTree->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_discogTree->header()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
    m_discogTree->header()->setSectionResizeMode(4, QHeaderView::ResizeToContents);
    m_discogTree->setContextMenuPolicy(Qt::CustomContextMenu);
    m_contentStack->addWidget(m_discogTree);

    rightLay->addWidget(m_contentStack, 1);

    splitter->addWidget(leftPane);
    splitter->addWidget(rightPane);
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 3);
    splitter->setSizes({260, 780});
    root->addWidget(splitter);

    setDisplayMode(m_coversMode);

    m_hydrateTimer = new QTimer(this);
    m_hydrateTimer->setInterval(16);
    connect(m_hydrateTimer, &QTimer::timeout, this, &ArtistsView::hydrateNextBatch);

    m_nam = new QNetworkAccessManager(this);

    if (m_artistImages) {
        connect(m_artistImages, &ArtistImageCache::artistImageReady,
                this, &ArtistsView::onArtistImageReady);
        connect(m_artistImages, &ArtistImageCache::artistLogoReady,
                this, &ArtistsView::onArtistLogoReady);
    }

    connect(m_filterEdit, &QLineEdit::textChanged, this, &ArtistsView::rebuildArtistList);
    connect(m_artistSortCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int idx) {
        QSettings("Honeycomb", "Honeycomb").setValue("artistsView/artistSort", idx);
        rebuildArtistList();
    });
    connect(m_artistList, &QListWidget::currentItemChanged, this,
            [this](QListWidgetItem* cur, QListWidgetItem*) {
                if (!cur) return;
                selectArtist(cur->data(Qt::UserRole).toString());
            });
    connect(m_artistList, &QWidget::customContextMenuRequested,
            this, &ArtistsView::showArtistContextMenu);

    connect(m_coversModeBtn, &QPushButton::clicked, this, [this]() { setDisplayMode(true); });
    connect(m_tracksModeBtn, &QPushButton::clicked, this, [this]() { setDisplayMode(false); });
    connect(m_albumSortCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int idx) {
        QSettings("Honeycomb", "Honeycomb").setValue("artistsView/albumSort", idx);
        if (!m_selectedKey.isEmpty()) selectArtist(m_selectedKey);
    });
    connect(m_coverSizeSlider, &QSlider::valueChanged, this, [this](int px) {
        if (m_albumGrid) m_albumGrid->setArtworkSize(px);
        QSettings("Honeycomb", "Honeycomb").setValue("artistsView/artSize", px);
    });
    connect(m_albumGrid, &AlbumGridView::artworkSizeChanged, this, [this](int px) {
        if (m_coverSizeSlider) {
            m_coverSizeSlider->blockSignals(true);
            m_coverSizeSlider->setValue(qBound(m_coverSizeSlider->minimum(), px, m_coverSizeSlider->maximum()));
            m_coverSizeSlider->blockSignals(false);
        }
        QSettings("Honeycomb", "Honeycomb").setValue("artistsView/artSize", px);
    });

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
    connect(m_queueAllBtn, &QPushButton::clicked, this, [this]() {
        if (!m_currentArtistTracks.isEmpty()) {
            emit queueTracksRequested(m_currentArtistTracks, false);
        }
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

void ArtistsView::setDisplayMode(bool coversMode) {
    m_coversMode = coversMode;
    QSettings("Honeycomb", "Honeycomb").setValue("artistsView/coversMode", coversMode);
    if (m_coversModeBtn) m_coversModeBtn->setChecked(coversMode);
    if (m_tracksModeBtn) m_tracksModeBtn->setChecked(!coversMode);
    if (m_contentStack) m_contentStack->setCurrentIndex(coversMode ? 0 : 1);
    if (m_zoomLabel) m_zoomLabel->setVisible(coversMode);
    if (m_coverSizeSlider) m_coverSizeSlider->setVisible(coversMode);
}

void ArtistsView::rebuildTypePills(const QMap<QString, int>& typeCounts, int totalAlbums, int appearsOnAlbums) {
    for (QPushButton* b : m_typePillButtons) {
        m_pillLayout->removeWidget(b);
        b->deleteLater();
    }
    m_typePillButtons.clear();

    // Remove trailing stretch item if present
    while (QLayoutItem* it = m_pillLayout->takeAt(0)) {
        delete it;
    }

    // If current filter isn't present for this artist, reset to All
    if (!m_typeFilter.isEmpty()) {
        bool exists = (m_typeFilter == "__APPEARS_ON__" && appearsOnAlbums > 0);
        if (!exists) {
            for (auto it = typeCounts.cbegin(); it != typeCounts.cend(); ++it) {
                if (it.key().compare(m_typeFilter, Qt::CaseInsensitive) == 0 && it.value() > 0) {
                    exists = true;
                    break;
                }
            }
        }
        if (!exists) m_typeFilter.clear();
    }

    const QString pillStyle =
        "QPushButton { padding: 3px 10px; font-size: 11px; border-radius: 11px; "
        "background: #1f2330; color: #c8cedf; border: 1px solid #2e3346; }"
        "QPushButton:hover { border-color: #f5a623; color: #ffffff; }"
        "QPushButton:checked { background: #f5a623; color: #12141c; border-color: #f5a623; font-weight: 700; }";

    auto addPill = [&](const QString& filterVal, const QString& text) {
        auto* pill = new QPushButton(text, m_pillContainer);
        pill->setCheckable(true);
        const bool active = filterVal.isEmpty()
            ? m_typeFilter.isEmpty()
            : (m_typeFilter.compare(filterVal, Qt::CaseInsensitive) == 0);
        pill->setChecked(active);
        pill->setStyleSheet(pillStyle);
        connect(pill, &QPushButton::clicked, this, [this, filterVal]() {
            m_typeFilter = filterVal;
            if (!m_selectedKey.isEmpty()) selectArtist(m_selectedKey);
        });
        m_typePillButtons.append(pill);
        m_pillLayout->addWidget(pill);
    };

    addPill(QString(), QString("All (%1)").arg(totalAlbums));

    QStringList types = typeCounts.keys();
    std::sort(types.begin(), types.end(), [](const QString& a, const QString& b) {
        const int ra = albumTypeRank(a);
        const int rb = albumTypeRank(b);
        if (ra != rb) return ra < rb;
        return a.compare(b, Qt::CaseInsensitive) < 0;
    });

    for (const QString& t : types) {
        const int cnt = typeCounts.value(t);
        if (cnt > 0) {
            addPill(t, QString("%1 (%2)").arg(t).arg(cnt));
        }
    }
    if (appearsOnAlbums > 0) {
        addPill(QStringLiteral("__APPEARS_ON__"), QString("Appears On (%1)").arg(appearsOnAlbums));
    }
    m_pillLayout->addStretch(1);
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
                g.totalDurationMs = t.durationMs;
                m_groups.insert(key, g);
            } else {
                it->tracks.append(t);
                it->totalDurationMs += t.durationMs;
                if (it->artHash.isEmpty() && !t.artHash.isEmpty()) it->artHash = t.artHash;
            }
            albumsPerArtist[key].insert(t.album.toLower());
        }

        // Collect "Appears On" tracks where track artist differs from albumArtist (compilations, soundtracks, duets)
        if (!t.artist.trimmed().isEmpty()) {
            for (const QString& part : t.artist.split(';', Qt::SkipEmptyParts)) {
                const QString clean = part.trimmed();
                const QString key = clean.toLower();
                if (clean.isEmpty() || key == "various artists" || key == "unknown artist" || seenForTrack.contains(key)) {
                    continue;
                }
                seenForTrack.insert(key);
                auto it = m_groups.find(key);
                if (it == m_groups.end()) {
                    ArtistGroup g;
                    g.name = clean;
                    g.artHash = t.artHash;
                    g.samplePath = t.path;
                    g.appearsOnTracks.append(t);
                    m_groups.insert(key, g);
                } else {
                    it->appearsOnTracks.append(t);
                }
            }
        }
    }
    for (auto it = m_groups.begin(); it != m_groups.end(); ++it) {
        it->albumCount = albumsPerArtist.value(it.key()).size();
    }

    rebuildArtistList();
}

void ArtistsView::rebuildArtistList() {
    if (m_hydrateTimer) m_hydrateTimer->stop();
    m_hydrateIndex = 0;
    m_autoFetchQueued = 0;

    m_sortedKeys = m_groups.keys();
    const bool ignoreArt = Database::ignoreLeadingArticles();
    const int sortMode = m_artistSortCombo ? m_artistSortCombo->currentIndex() : 0;
    std::sort(m_sortedKeys.begin(), m_sortedKeys.end(), [this, ignoreArt, sortMode](const QString& ka, const QString& kb) {
        const auto& ga = m_groups.value(ka);
        const auto& gb = m_groups.value(kb);
        if (sortMode == 1 && ga.albumCount != gb.albumCount) {
            return ga.albumCount > gb.albumCount;
        }
        if (sortMode == 2 && ga.tracks.size() != gb.tracks.size()) {
            return ga.tracks.size() > gb.tracks.size();
        }
        const QString na = ignoreArt ? stripLeadingArticle(ga.name) : ga.name;
        const QString nb = ignoreArt ? stripLeadingArticle(gb.name) : gb.name;
        return na.compare(nb, Qt::CaseInsensitive) < 0;
    });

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

    if (m_artistCountLabel) {
        m_artistCountLabel->setText(QString("%1 artist%2").arg(row).arg(row == 1 ? "" : "s"));
    }

    if (restoreRow >= 0) {
        m_artistList->setCurrentRow(restoreRow);
        selectArtist(m_selectedKey);
    } else if (m_artistList->count() > 0) {
        m_artistList->setCurrentRow(0);
    } else {
        m_selectedKey.clear();
        m_currentArtistTracks.clear();
        m_discogTree->clear();
        if (m_albumGrid) m_albumGrid->setAlbums({});
        rebuildTypePills({}, 0);
        m_bannerTitle->setText("No artists match");
        m_bannerMeta->setText("");
        m_bannerGenres->setVisible(false);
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

    if (!m_groups.contains(artistKey)) {
        if (m_albumGrid) m_albumGrid->setAlbums({});
        return;
    }
    const auto& g = m_groups.value(artistKey);

    const QPixmap logo = TheaterWindow::prepareLogoForDarkBg(TheaterWindow::findArtistLogo(g.name, g.samplePath));
    if (!logo.isNull()) {
        m_bannerLogo->setPixmap(logo.scaled(320, 56, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        m_bannerLogo->setVisible(true);
        m_bannerTitle->setVisible(false);
    } else {
        m_bannerLogo->clear();
        m_bannerLogo->setVisible(false);
        m_bannerTitle->setVisible(true);
    }
    m_bannerTitle->setText(g.name);
    rebuildLinksBar(g.name);

    int minYr = 9999, maxYr = 0;
    QHash<QString, int> genreCounts;
    for (const Track& t : g.tracks) {
        if (t.year >= 1900 && t.year <= 2099) {
            minYr = qMin(minYr, t.year);
            maxYr = qMax(maxYr, t.year);
        }
        if (!t.genre.trimmed().isEmpty()) {
            for (const QString& gp : t.genre.split(';', Qt::SkipEmptyParts)) {
                const QString clean = gp.trimmed();
                if (!clean.isEmpty()) genreCounts[clean] += 1;
            }
        }
    }
    const QString yearSpan = (maxYr > 0)
        ? (minYr == maxYr ? QString("%1  •  ").arg(minYr) : QString("%1–%2  •  ").arg(minYr).arg(maxYr))
        : QString();
    m_bannerMeta->setText(QString("%1%2 album%3  •  %4 track%5  •  %6")
                              .arg(yearSpan)
                              .arg(g.albumCount)
                              .arg(g.albumCount == 1 ? "" : "s")
                              .arg(g.tracks.size())
                              .arg(g.tracks.size() == 1 ? "" : "s")
                              .arg(fmtTotalDuration(g.totalDurationMs)));

    if (!genreCounts.isEmpty()) {
        QList<QPair<int, QString>> topG;
        for (auto it = genreCounts.cbegin(); it != genreCounts.cend(); ++it) {
            topG.append({it.value(), it.key()});
        }
        std::sort(topG.begin(), topG.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        QStringList gNames;
        for (int i = 0; i < qMin(4, topG.size()); ++i) gNames.append(topG[i].second);
        m_bannerGenres->setText(gNames.join("  •  "));
        m_bannerGenres->setVisible(true);
    } else {
        m_bannerGenres->setVisible(false);
    }

    QPixmap pic;
    if (m_artistImages) {
        QPixmap ap = m_artistImages->getArtistImage(g.name, g.samplePath);
        if (!ap.isNull()) {
            pic = ArtistImageCache::makeCircularPixmap(ap, 104);
        } else {
            m_artistImages->requestArtistImage(g.name, g.samplePath);
        }
    }
    if (pic.isNull() && m_artCache && !g.artHash.isEmpty()) {
        QPixmap art = m_artCache->getFullArtwork(g.artHash, 104);
        if (!art.isNull()) pic = ArtistImageCache::makeCircularPixmap(art, 104);
    }
    if (pic.isNull()) pic = makeArtistBadge(g.name, 104);
    m_bannerPic->setPixmap(pic);

    // Group tracks into rich Album buckets
    struct AlbumBucket {
        Album info;
        QString effType;
        QVector<Track> tracks;
    };
    auto buildBuckets = [&](const QVector<Track>& srcTracks) {
        QHash<QString, AlbumBucket> map;
        for (const Track& t : srcTracks) {
            const QString ak = (t.albumArtist.toLower() + "||" + t.album.toLower());
            auto& b = map[ak];
            if (b.tracks.isEmpty()) {
                b.info.album = t.album.isEmpty() ? "Unknown Album" : t.album;
                b.info.albumArtist = (t.isCompilation || t.albumArtist.compare("Various Artists", Qt::CaseInsensitive) == 0)
                    ? QStringLiteral("Various Artists")
                    : (!t.albumArtist.trimmed().isEmpty() ? t.albumArtist.trimmed() : g.name);
                b.info.year = t.year;
                b.info.genre = t.genre;
                b.info.isCompilation = t.isCompilation;
                b.info.albumType = t.albumType;
                b.info.artHash = t.artHash;
                b.info.firstTrackPath = t.path;
                b.info.discCount = qMax(1, t.discNumber);
            } else {
                if (b.info.artHash.isEmpty() && !t.artHash.isEmpty()) b.info.artHash = t.artHash;
                if (b.info.albumType.isEmpty() && !t.albumType.isEmpty()) b.info.albumType = t.albumType;
                if (b.info.year == 0 && t.year > 0) b.info.year = t.year;
                if (t.isCompilation) b.info.isCompilation = true;
                if (t.discNumber > b.info.discCount) b.info.discCount = t.discNumber;
            }
            b.info.trackCount += 1;
            b.info.totalDurationMs += t.durationMs;
            b.tracks.append(t);
        }
        for (auto it = map.begin(); it != map.end(); ++it) {
            it->effType = effectiveAlbumType(it->info.albumType, it->info.isCompilation);
        }
        return map;
    };

    QHash<QString, AlbumBucket> byAlbum = buildBuckets(g.tracks);
    QHash<QString, AlbumBucket> appearsByAlbum = buildBuckets(g.appearsOnTracks);

    // Count album types for dynamic filter pills
    QMap<QString, int> typeCounts;
    for (auto it = byAlbum.cbegin(); it != byAlbum.cend(); ++it) {
        typeCounts[it->effType] += 1;
    }
    if (byAlbum.isEmpty() && !appearsByAlbum.isEmpty() && m_typeFilter.isEmpty()) {
        m_typeFilter = QStringLiteral("__APPEARS_ON__");
    }
    rebuildTypePills(typeCounts, byAlbum.size(), appearsByAlbum.size());

    // Filter by selected album-type pill (or Appears On)
    QVector<AlbumBucket> albums;
    if (m_typeFilter == "__APPEARS_ON__") {
        albums.reserve(appearsByAlbum.size());
        for (const auto& b : appearsByAlbum) albums.append(b);
    } else {
        albums.reserve(byAlbum.size());
        for (const auto& b : byAlbum) {
            if (!m_typeFilter.isEmpty()) {
                if (b.effType.compare(m_typeFilter, Qt::CaseInsensitive) != 0) continue;
            }
            albums.append(b);
        }
    }

    // Sort albums according to user's sort selection
    const int sortMode = m_albumSortCombo ? m_albumSortCombo->currentIndex() : 0;
    std::sort(albums.begin(), albums.end(), [sortMode](const AlbumBucket& a, const AlbumBucket& b) {
        if (sortMode == 1) { // Year desc
            if (a.info.year != b.info.year) return a.info.year > b.info.year;
            return a.info.album.compare(b.info.album, Qt::CaseInsensitive) < 0;
        }
        if (sortMode == 2) { // Title A-Z
            return stripLeadingArticle(a.info.album).compare(stripLeadingArticle(b.info.album), Qt::CaseInsensitive) < 0;
        }
        if (sortMode == 3) { // Group by Type
            const int ra = albumTypeRank(a.effType);
            const int rb = albumTypeRank(b.effType);
            if (ra != rb) return ra < rb;
            const int tc = a.effType.compare(b.effType, Qt::CaseInsensitive);
            if (tc != 0) return tc < 0;
            if (a.info.year != b.info.year) return a.info.year < b.info.year;
            return a.info.album.compare(b.info.album, Qt::CaseInsensitive) < 0;
        }
        // 0: Year asc, 4: Group by Decade (Year asc)
        if (a.info.year != b.info.year) return a.info.year < b.info.year;
        return a.info.album.compare(b.info.album, Qt::CaseInsensitive) < 0;
    });

    // Populate Large Album Covers Grid
    QVector<Album> gridAlbums;
    gridAlbums.reserve(albums.size());
    for (const auto& b : albums) {
        gridAlbums.append(b.info);
    }
    if (m_albumGrid) {
        const bool showHeaders = (sortMode == 3 || sortMode == 4);
        const QString groupMode = (sortMode == 3) ? QStringLiteral("type")
                                : (sortMode == 4) ? QStringLiteral("decade")
                                                  : QString();
        m_albumGrid->setAlbums(gridAlbums, showHeaders, groupMode);
    }

    // Populate Tracks Tree & flat playable track list
    for (auto& alb : albums) {
        std::sort(alb.tracks.begin(), alb.tracks.end(), [](const Track& a, const Track& b) {
            if (a.discNumber != b.discNumber) return a.discNumber < b.discNumber;
            if (a.trackNumber != b.trackNumber) return a.trackNumber < b.trackNumber;
            return a.title.compare(b.title, Qt::CaseInsensitive) < 0;
        });

        auto* albItem = new QTreeWidgetItem(m_discogTree);
        albItem->setData(0, Qt::UserRole, -1);
        const QString typeTag = alb.effType.isEmpty() ? QString() : QString("  [%1]").arg(alb.effType);
        albItem->setText(1, QString("%1%2  (%3 tracks)")
                                .arg(alb.info.album, typeTag)
                                .arg(alb.tracks.size()));
        albItem->setText(2, alb.info.year > 0 ? QString::number(alb.info.year) : "");
        albItem->setText(3, fmtTotalDuration(alb.info.totalDurationMs));
        QFont bf = albItem->font(1);
        bf.setBold(true);
        albItem->setFont(1, bf);
        if (m_artCache && !alb.info.artHash.isEmpty()) {
            QPixmap cov = m_artCache->getFullArtwork(alb.info.artHash, 44);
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
        m_bannerPic->setPixmap(ArtistImageCache::makeCircularPixmap(px, 104));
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
    connect(menu.addAction("+ Queue All Tracks"), &QAction::triggered, this, [this, g]() {
        emit queueTracksRequested(g.tracks, false);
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

void ArtistsView::onArtistLogoReady(const QString& artistName, const QPixmap& px) {
    if (px.isNull() || m_selectedKey.isEmpty()) return;
    const QString target = ArtistImageCache::primaryArtistName(artistName).toLower();
    if (ArtistImageCache::primaryArtistName(m_selectedKey).toLower() == target) {
        const QPixmap styled = TheaterWindow::prepareLogoForDarkBg(px);
        m_bannerLogo->setPixmap(styled.scaled(320, 56, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        m_bannerLogo->setVisible(true);
        m_bannerTitle->setVisible(false);
    }
}

void ArtistsView::jumpToArtist(const QString& artistName) {
    const QString key = artistName.trimmed().toLower();
    if (key.isEmpty() || !m_groups.contains(key)) return;

    // Clear filter if the target artist is hidden by the filter box
    if (m_filterEdit && !m_filterEdit->text().trimmed().isEmpty()) {
        bool visible = false;
        for (int i = 0; i < m_artistList->count(); ++i) {
            if (m_artistList->item(i)->data(Qt::UserRole).toString() == key) {
                visible = true;
                break;
            }
        }
        if (!visible) {
            m_filterEdit->clear();
        }
    }

    for (int i = 0; i < m_artistList->count(); ++i) {
        if (m_artistList->item(i)->data(Qt::UserRole).toString() == key) {
            m_artistList->setCurrentRow(i);
            m_artistList->scrollToItem(m_artistList->item(i), QAbstractItemView::PositionAtCenter);
            return;
        }
    }
    selectArtist(key);
}

void ArtistsView::rebuildLinksBar(const QString& artistName) {
    if (!m_linksBar || !m_linksLayout) return;

    while (QLayoutItem* it = m_linksLayout->takeAt(0)) {
        if (QWidget* w = it->widget()) w->deleteLater();
        delete it;
    }

    if (!m_db || artistName.trimmed().isEmpty()) {
        m_linksBar->setVisible(false);
        return;
    }

    const QVector<Database::ArtistLink> links = m_db->artistLinksFor(artistName);
    if (links.isEmpty()) {
        m_linksBar->setVisible(m_linksStatusLabel && m_linksStatusLabel->isVisible());
        return;
    }

    QVector<Database::ArtistLink> members, memberOf, related;
    for (const auto& l : links) {
        if (l.relation == "member") members.append(l);
        else if (l.relation == "member_of") memberOf.append(l);
        else related.append(l);
    }

    const QString inLibStyle =
        "QPushButton { padding: 2px 9px; font-size: 11px; border-radius: 10px; "
        "background: #23283a; color: #f4f6fc; border: 1px solid #f5a623; font-weight: 600; }"
        "QPushButton:hover { background: #f5a623; color: #12141c; }";
    const QString notInLibStyle =
        "QPushButton { padding: 2px 9px; font-size: 11px; border-radius: 10px; "
        "background: #1a1d28; color: #7e8599; border: 1px solid #2b3042; }"
        "QPushButton:hover { border-color: #4f5670; color: #b8bfd2; }";

    auto addGroup = [&](const QString& heading, const QVector<Database::ArtistLink>& grp) {
        if (grp.isEmpty()) return;
        auto* lbl = new QLabel(heading, m_linksBar);
        lbl->setStyleSheet("color: #f5a623; font-size: 11px; font-weight: 700; background: transparent;");
        m_linksLayout->addWidget(lbl);

        for (const auto& l : grp) {
            const bool inLib = m_groups.contains(l.otherArtist.toLower());
            const QString label = l.role.isEmpty()
                ? l.otherArtist
                : QString("%1 (%2)").arg(l.otherArtist, l.role);
            auto* btn = new QPushButton(label, m_linksBar);
            btn->setStyleSheet(inLib ? inLibStyle : notInLibStyle);
            btn->setCursor(inLib ? Qt::PointingHandCursor : Qt::ArrowCursor);
            btn->setToolTip(inLib
                                ? QString("Click to open %1 in Artist View (right-click to unlink)").arg(l.otherArtist)
                                : QString("%1 is not in your library yet (right-click to remove link)").arg(l.otherArtist));
            btn->setContextMenuPolicy(Qt::CustomContextMenu);

            const QString targetName = l.otherArtist;
            if (inLib) {
                connect(btn, &QPushButton::clicked, this, [this, targetName]() {
                    jumpToArtist(targetName);
                });
            }
            connect(btn, &QWidget::customContextMenuRequested, this, [this, btn, artistName, targetName, inLib](const QPoint& pos) {
                QMenu m(this);
                if (inLib) {
                    connect(m.addAction(QString("Open %1").arg(targetName)), &QAction::triggered, this, [this, targetName]() {
                        jumpToArtist(targetName);
                    });
                }
                connect(m.addAction(QString("Remove Link to %1").arg(targetName)), &QAction::triggered, this, [this, artistName, targetName]() {
                    if (m_db && m_db->removeArtistLink(artistName, targetName)) {
                        rebuildLinksBar(artistName);
                    }
                });
                m.exec(btn->mapToGlobal(pos));
            });
            m_linksLayout->addWidget(btn);
        }
    };

    addGroup("Members:", members);
    addGroup("Member of:", memberOf);
    addGroup("Related:", related);
    m_linksLayout->addStretch(1);
    m_linksBar->setVisible(true);
}

void ArtistsView::openAddLinkDialog() {
    if (!m_db || m_selectedKey.isEmpty() || !m_groups.contains(m_selectedKey)) return;
    const QString currentArtist = m_groups.value(m_selectedKey).name;

    QDialog dlg(this);
    dlg.setWindowTitle(QString("Link Band Member / Related Artist — %1").arg(currentArtist));
    dlg.resize(440, 190);

    auto* root = new QVBoxLayout(&dlg);
    auto* form = new QFormLayout();

    auto* relCombo = new QComboBox(&dlg);
    relCombo->addItem(QString("Band Member of %1 (e.g. solo artist)").arg(currentArtist), "member");
    relCombo->addItem(QString("%1 is a Member of Band...").arg(currentArtist), "member_of");
    relCombo->addItem("Related Artist / Side Project", "related");

    auto* otherEdit = new QLineEdit(&dlg);
    otherEdit->setPlaceholderText("Artist or Band name (type to autocomplete from library)...");
    QStringList allNames;
    allNames.reserve(m_groups.size());
    for (const auto& g : m_groups) allNames.append(g.name);
    allNames.sort(Qt::CaseInsensitive);
    auto* comp = new QCompleter(allNames, otherEdit);
    comp->setCaseSensitivity(Qt::CaseInsensitive);
    comp->setFilterMode(Qt::MatchContains);
    otherEdit->setCompleter(comp);

    auto* roleEdit = new QLineEdit(&dlg);
    roleEdit->setPlaceholderText("Optional role (e.g. Vocals, Guitar, Keyboards)");

    form->addRow("Relationship:", relCombo);
    form->addRow("Artist / Band:", otherEdit);
    form->addRow("Role (optional):", roleEdit);
    root->addLayout(form);

    auto* btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);
    root->addWidget(btns);

    if (dlg.exec() != QDialog::Accepted) return;

    const QString other = otherEdit->text().trimmed();
    const QString role = roleEdit->text().trimmed();
    const QString relMode = relCombo->currentData().toString();
    if (other.isEmpty()) return;

    if (relMode == "member") {
        m_db->addArtistLink(currentArtist, other, "member", role);
    } else if (relMode == "member_of") {
        m_db->addArtistLink(other, currentArtist, "member", role);
    } else {
        m_db->addArtistLink(currentArtist, other, "related", role);
    }
    rebuildLinksBar(currentArtist);
}

void ArtistsView::fetchMembersFromMusicBrainz() {
    if (!m_db || !m_nam || m_selectedKey.isEmpty() || !m_groups.contains(m_selectedKey)) return;
    const QString artistName = m_groups.value(m_selectedKey).name;
    const QString reqKey = m_selectedKey;

    if (m_fetchMembersBtn) m_fetchMembersBtn->setEnabled(false);
    if (m_linksStatusLabel) {
        m_linksStatusLabel->setText(QString("Searching MusicBrainz for %1...").arg(artistName));
        m_linksStatusLabel->setVisible(true);
    }
    if (m_linksBar) m_linksBar->setVisible(true);

    QUrl searchUrl("https://musicbrainz.org/ws/2/artist/");
    QUrlQuery q;
    q.addQueryItem("query", QString("artist:\"%1\"").arg(artistName));
    q.addQueryItem("limit", "5");
    q.addQueryItem("fmt", "json");
    searchUrl.setQuery(q);

    QNetworkRequest req(searchUrl);
    req.setRawHeader("User-Agent", "Honeycomb/4.7.0 (https://github.com/wobblyman2000/honeycomb)");
    req.setTransferTimeout(12000);

    QNetworkReply* reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, artistName, reqKey]() {
        const QByteArray body = reply->readAll();
        const auto err = reply->error();
        reply->deleteLater();

        auto finishStatus = [this, artistName, reqKey](const QString& msg) {
            if (m_fetchMembersBtn) m_fetchMembersBtn->setEnabled(true);
            if (m_linksStatusLabel) {
                m_linksStatusLabel->setText(msg);
                m_linksStatusLabel->setVisible(!msg.isEmpty());
            }
            if (m_selectedKey == reqKey) {
                rebuildLinksBar(artistName);
            }
        };

        if (err != QNetworkReply::NoError) {
            finishStatus("MusicBrainz lookup failed");
            return;
        }

        const QJsonArray artists = QJsonDocument::fromJson(body).object().value("artists").toArray();
        QString mbid;
        for (const QJsonValue& v : artists) {
            const QJsonObject obj = v.toObject();
            if (obj.value("name").toString().compare(artistName, Qt::CaseInsensitive) == 0) {
                mbid = obj.value("id").toString();
                break;
            }
        }
        if (mbid.isEmpty() && !artists.isEmpty()) {
            mbid = artists.first().toObject().value("id").toString();
        }
        if (mbid.isEmpty()) {
            finishStatus("Artist not found on MusicBrainz");
            return;
        }

        QUrl relUrl(QString("https://musicbrainz.org/ws/2/artist/%1?inc=artist-rels&fmt=json").arg(mbid));
        QNetworkRequest relReq(relUrl);
        relReq.setRawHeader("User-Agent", "Honeycomb/4.7.0 (https://github.com/wobblyman2000/honeycomb)");
        relReq.setTransferTimeout(12000);

        QNetworkReply* relReply = m_nam->get(relReq);
        connect(relReply, &QNetworkReply::finished, this, [this, relReply, artistName, reqKey, finishStatus]() {
            const QByteArray rBody = relReply->readAll();
            const auto rErr = relReply->error();
            relReply->deleteLater();

            if (rErr != QNetworkReply::NoError) {
                finishStatus("Could not fetch artist relations");
                return;
            }

            const QJsonArray rels = QJsonDocument::fromJson(rBody).object().value("relations").toArray();
            int added = 0;
            for (const QJsonValue& rv : rels) {
                const QJsonObject rel = rv.toObject();
                const QString type = rel.value("type").toString().toLower();
                const QString dir = rel.value("direction").toString().toLower();
                const QString targetName = rel.value("artist").toObject().value("name").toString().trimmed();
                if (targetName.isEmpty() || targetName.compare(artistName, Qt::CaseInsensitive) == 0) continue;

                QStringList attrs;
                for (const QJsonValue& av : rel.value("attributes").toArray()) {
                    const QString a = av.toString().trimmed();
                    if (!a.isEmpty() && a.compare("original", Qt::CaseInsensitive) != 0 &&
                        a.compare("past", Qt::CaseInsensitive) != 0) {
                        attrs.append(a);
                    }
                }
                const QString role = attrs.mid(0, 2).join(", ");

                if (type == "member of band") {
                    if (dir == "backward") {
                        // targetName is a member of artistName (band)
                        if (m_db->addArtistLink(artistName, targetName, "member", role)) ++added;
                    } else {
                        // artistName is a member of targetName (band)
                        if (m_db->addArtistLink(targetName, artistName, "member", role)) ++added;
                    }
                } else if (type == "subgroup" || type == "collaboration" || type == "is person") {
                    if (m_db->addArtistLink(artistName, targetName, "related", role)) ++added;
                }
            }

            if (added > 0) {
                finishStatus(QString("Synced %1 link%2 from MusicBrainz").arg(added).arg(added == 1 ? "" : "s"));
            } else {
                finishStatus("No band/member relations found on MusicBrainz");
            }
        });
    });
}

} // namespace honeycomb
