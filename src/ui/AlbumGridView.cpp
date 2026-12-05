#include "AlbumGridView.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QDesktopServices>
#include <QFileInfo>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QResizeEvent>
#include <QUrl>
#include <QWheelEvent>

namespace honeycomb {

namespace {

QString groupHeaderForAlbum(const Album& a, const QString& mode) {
    if (mode == "decade") {
        if (a.year >= 1900) return QString("%1s").arg((a.year / 10) * 10);
        return "Unknown Year";
    }
    if (mode == "type") {
        if (a.albumType.trimmed().isEmpty()) return a.isCompilation ? "Compilation" : "Studio";
        return a.albumType.split(';', Qt::SkipEmptyParts).value(0).trimmed();
    }
    const QString src = (mode == "album") ? stripLeadingArticle(a.album) : stripLeadingArticle(a.albumArtist);
    if (src.isEmpty()) return "#";
    const QChar c = src.at(0).toUpper();
    return c.isLetter() ? QString(c) : QStringLiteral("#");
}

} // namespace

AlbumGridModel::AlbumGridModel(ArtCache* artCache, QObject* parent)
    : QAbstractListModel(parent), m_artCache(artCache) {
    connect(m_artCache, &ArtCache::artworkLoaded, this, [this](const QString&, int) {
        if (!m_items.isEmpty()) {
            emit dataChanged(index(0, 0), index(m_items.size() - 1, 0), {Qt::DecorationRole});
        }
    });
}

void AlbumGridModel::setAlbums(const QVector<Album>& albums, bool showHeaders, const QString& groupMode) {
    beginResetModel();
    m_items.clear();
    m_items.reserve(albums.size() + (showHeaders ? 32 : 0));
    QString lastHeader;
    for (const Album& a : albums) {
        if (showHeaders && !groupMode.isEmpty()) {
            const QString hdr = groupHeaderForAlbum(a, groupMode);
            if (hdr.compare(lastHeader, Qt::CaseInsensitive) != 0) {
                lastHeader = hdr;
                GridItem h;
                h.isHeader = true;
                h.headerText = hdr;
                m_items.append(h);
            }
        }
        GridItem item;
        item.isHeader = false;
        item.album = a;
        m_items.append(item);
    }
    endResetModel();
}

const Album* AlbumGridModel::albumAt(int row) const {
    if (row < 0 || row >= m_items.size() || m_items[row].isHeader) return nullptr;
    return &m_items[row].album;
}

bool AlbumGridModel::isHeaderAt(int row) const {
    return row >= 0 && row < m_items.size() && m_items[row].isHeader;
}

void AlbumGridModel::setArtworkSize(int sizePx) {
    m_artSize = sizePx;
    if (!m_items.isEmpty()) {
        emit dataChanged(index(0, 0), index(m_items.size() - 1, 0));
    }
}

int AlbumGridModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : m_items.size();
}

QVariant AlbumGridModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size()) return {};
    const GridItem& item = m_items[index.row()];
    if (role == IsHeaderRole) return item.isHeader;
    if (role == HeaderTextRole) return item.headerText;
    if (item.isHeader) {
        return (role == Qt::DisplayRole) ? QVariant(item.headerText) : QVariant();
    }
    const Album& a = item.album;
    switch (role) {
    case Qt::DisplayRole:
    case AlbumTitleRole: return a.album;
    case AlbumArtistRole: return a.albumArtist;
    case YearRole: return a.year;
    case TrackCountRole: return a.trackCount;
    case DiscCountRole: return a.discCount;
    case ArtHashRole: return a.artHash;
    case IsCompilationRole: return a.isCompilation;
    case AlbumTypeRole: return a.albumType;
    case Qt::DecorationRole: return m_artCache->getArtwork(a.artHash, m_artSize);
    case Qt::ToolTipRole: {
        const qint64 mins = a.totalDurationMs / 60000;
        const qint64 secs = (a.totalDurationMs / 1000) % 60;
        return QString("%1\n%2%3\n%4 track%5 • %6:%7")
            .arg(a.album)
            .arg(a.albumArtist)
            .arg(a.year > 0 ? QString(" (%1)").arg(a.year) : QString())
            .arg(a.trackCount)
            .arg(a.trackCount == 1 ? "" : "s")
            .arg(mins)
            .arg(secs, 2, 10, QChar('0'));
    }
    default: return {};
    }
}

Qt::ItemFlags AlbumGridModel::flags(const QModelIndex& index) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_items.size()) return Qt::NoItemFlags;
    if (m_items[index.row()].isHeader) return Qt::ItemIsEnabled;
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled;
}

QStringList AlbumGridModel::mimeTypes() const {
    return {"application/x-honeycomb-albums"};
}

QMimeData* AlbumGridModel::mimeData(const QModelIndexList& indexes) const {
    auto* mime = new QMimeData();
    QJsonArray arr;
    QSet<int> seenRows;
    for (const QModelIndex& idx : indexes) {
        if (!idx.isValid() || seenRows.contains(idx.row())) continue;
        seenRows.insert(idx.row());
        const Album* a = albumAt(idx.row());
        if (!a) continue;
        QJsonObject obj;
        obj["album"] = a->album;
        obj["albumArtist"] = a->albumArtist;
        obj["isCompilation"] = a->isCompilation;
        obj["folderPath"] = a->folderPath;
        arr.append(obj);
    }
    mime->setData("application/x-honeycomb-albums", QJsonDocument(arr).toJson(QJsonDocument::Compact));
    return mime;
}

namespace {
bool g_squareAlbumCovers = true;
bool g_showAlbumBadges = true;
}

void AlbumGridView::setSquareCovers(bool square) {
    g_squareAlbumCovers = square;
}

bool AlbumGridView::squareCovers() {
    return g_squareAlbumCovers;
}

void AlbumGridView::setShowBadges(bool show) {
    g_showAlbumBadges = show;
}

bool AlbumGridView::showBadges() {
    return g_showAlbumBadges;
}

AlbumGridDelegate::AlbumGridDelegate(ArtCache* artCache, int* artSizePtr, QListView* view, QObject* parent)
    : QStyledItemDelegate(parent), m_artCache(artCache), m_artSizePtr(artSizePtr), m_view(view) {}

QSize AlbumGridDelegate::sizeHint(const QStyleOptionViewItem&, const QModelIndex& index) const {
    if (index.data(AlbumGridModel::IsHeaderRole).toBool()) {
        const int vpW = (m_view && m_view->viewport()) ? qMax(300, m_view->viewport()->width() - 24) : 800;
        return QSize(vpW, 34);
    }
    const int art = *m_artSizePtr;
    return QSize(art + 20, art + 58);
}

void AlbumGridDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const {
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setRenderHint(QPainter::SmoothPixmapTransform);

    if (index.data(AlbumGridModel::IsHeaderRole).toBool()) {
        const QString hdr = index.data(AlbumGridModel::HeaderTextRole).toString();
        const QRect r = option.rect.adjusted(4, 6, -4, -2);
        QFont f = option.font;
        f.setBold(true);
        f.setPointSizeF(f.pointSizeF() * 1.05);
        painter->setFont(f);
        painter->setPen(QColor("#f5a623"));
        const int textW = QFontMetrics(f).horizontalAdvance(hdr);
        painter->drawText(r, Qt::AlignLeft | Qt::AlignVCenter, hdr);
        painter->setPen(QPen(QColor(245, 166, 35, 70), 1));
        const int lineY = r.center().y();
        painter->drawLine(r.left() + textW + 12, lineY, r.right(), lineY);
        painter->restore();
        return;
    }

    const int artSize = *m_artSizePtr;
    const QRect cardRect = option.rect.adjusted(4, 4, -4, -4);

    const bool hovered = option.state & QStyle::State_MouseOver;
    const bool selected = option.state & QStyle::State_Selected;
    const bool sq = g_squareAlbumCovers;

    if (selected) {
        painter->setBrush(QColor("#2c2920"));
        painter->setPen(QPen(QColor("#f5a623"), 1.5));
        if (sq) painter->drawRect(cardRect);
        else painter->drawRoundedRect(cardRect, 10, 10);
    } else if (hovered) {
        painter->setBrush(QColor("#1e2028"));
        painter->setPen(QPen(QColor("#343746"), 1.0));
        if (sq) painter->drawRect(cardRect);
        else painter->drawRoundedRect(cardRect, 10, 10);
    }

    const QRect artRect(cardRect.left() + (cardRect.width() - artSize) / 2,
                        cardRect.top() + 6,
                        artSize,
                        artSize);

    const QString artHash = index.data(AlbumGridModel::ArtHashRole).toString();
    const QPixmap pm = m_artCache->getArtwork(artHash, artSize);

    if (sq) {
        painter->drawPixmap(artRect, pm);
        painter->setPen(QPen(QColor(255, 255, 255, 28), 1));
        painter->setBrush(Qt::NoBrush);
        painter->drawRect(artRect);
    } else {
        QPainterPath clipPath;
        clipPath.addRoundedRect(artRect, 8, 8);
        painter->save();
        painter->setClipPath(clipPath);
        painter->drawPixmap(artRect, pm);
        painter->restore();

        // Subtle border around artwork
        painter->setPen(QPen(QColor(255, 255, 255, 22), 1));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(artRect, 8, 8);
    }

    if (AlbumGridView::showBadges()) {
        const int discCount = index.data(AlbumGridModel::DiscCountRole).toInt();
        if (discCount > 1) {
            const QString badge = QString("%1 CDs").arg(discCount);
            QFont bFont = option.font;
            bFont.setPointSizeF(bFont.pointSizeF() * 0.78);
            bFont.setBold(true);
            painter->setFont(bFont);
            const int bw = QFontMetrics(bFont).horizontalAdvance(badge) + 12;
            const QRect bRect(artRect.right() - bw - 6, artRect.top() + 6, bw, 18);
            painter->setBrush(QColor(16, 17, 22, 210));
            painter->setPen(QPen(QColor("#f5a623"), 1));
            painter->drawRoundedRect(bRect, 5, 5);
            painter->setPen(QColor("#f5a623"));
            painter->drawText(bRect, Qt::AlignCenter, badge);
        }

        const QString albumType = index.data(AlbumGridModel::AlbumTypeRole).toString();
        if (!albumType.isEmpty()) {
            QFont tFont = option.font;
            tFont.setPointSizeF(tFont.pointSizeF() * 0.76);
            tFont.setBold(true);
            painter->setFont(tFont);
            const int maxW = discCount > 1 ? (artRect.width() - 68) : (artRect.width() - 12);
            const QString elidedBadge = QFontMetrics(tFont).elidedText(albumType, Qt::ElideRight, qMax(30, maxW - 12));
            const int tw = qMin(maxW, QFontMetrics(tFont).horizontalAdvance(elidedBadge) + 12);
            const QRect tRect(artRect.left() + 6, artRect.top() + 6, tw, 18);
            painter->setBrush(QColor(16, 17, 22, 210));
            painter->setPen(QPen(QColor("#7dd3fc"), 1));
            painter->drawRoundedRect(tRect, 5, 5);
            painter->setPen(QColor("#7dd3fc"));
            painter->drawText(tRect, Qt::AlignCenter, elidedBadge);
        }

        if (const auto* mdl = qobject_cast<const AlbumGridModel*>(index.model())) {
            if (const Album* alb = mdl->albumAt(index.row()); alb && !alb->firstTrackPath.isEmpty()) {
                QString p = alb->firstTrackPath;
                const int cueIdx = p.indexOf("#cue=");
                if (cueIdx > 0) p = p.left(cueIdx);
                const QString ext = QFileInfo(p).suffix().toUpper();
                if (!ext.isEmpty() && ext.size() <= 5) {
                    const bool lossless = (ext == "FLAC" || ext == "WAV" || ext == "ALAC" || ext == "WV" || ext == "APE" || ext == "DSF");
                    QFont fFont = option.font;
                    fFont.setPointSizeF(fFont.pointSizeF() * 0.72);
                    fFont.setBold(true);
                    painter->setFont(fFont);
                    const int fw = QFontMetrics(fFont).horizontalAdvance(ext) + 10;
                    const QRect fRect(artRect.left() + 6, artRect.bottom() - 22, fw, 16);
                    painter->setBrush(QColor(16, 17, 22, 210));
                    painter->setPen(QPen(lossless ? QColor("#4ade80") : QColor("#9aa0b0"), 1));
                    painter->drawRoundedRect(fRect, 4, 4);
                    painter->setPen(lossless ? QColor("#4ade80") : QColor("#c4c8d4"));
                    painter->drawText(fRect, Qt::AlignCenter, ext);
                }
            }
        }
    }

    if (hovered) {
        const QRect playBtn(artRect.right() - 34, artRect.bottom() - 34, 28, 28);
        painter->setPen(Qt::NoPen);
        painter->setBrush(QColor(245, 166, 35, 232));
        painter->drawEllipse(playBtn);
        painter->setPen(QColor("#14151a"));
        QFont pf = option.font;
        pf.setBold(true);
        pf.setPointSizeF(11.0);
        painter->setFont(pf);
        painter->drawText(playBtn.adjusted(2, 0, 0, 0), Qt::AlignCenter, "▶");
    }

    // Title
    const QString title = index.data(AlbumGridModel::AlbumTitleRole).toString();
    const QString artist = index.data(AlbumGridModel::AlbumArtistRole).toString();
    const int year = index.data(AlbumGridModel::YearRole).toInt();
    const QString sub = year > 0 ? QString("%1 • %2").arg(artist).arg(year) : artist;

    QFont titleFont = option.font;
    titleFont.setBold(true);
    titleFont.setPointSizeF(titleFont.pointSizeF() * 0.95);
    painter->setFont(titleFont);
    painter->setPen(QColor("#f0f1f5"));

    const QRect titleRect(artRect.left(), artRect.bottom() + 6, artSize, 18);
    const QString elidedTitle = QFontMetrics(titleFont).elidedText(title, Qt::ElideRight, titleRect.width());
    painter->drawText(titleRect, Qt::AlignLeft | Qt::AlignVCenter, elidedTitle);

    QFont subFont = option.font;
    subFont.setPointSizeF(subFont.pointSizeF() * 0.85);
    painter->setFont(subFont);
    painter->setPen(QColor("#9aa0b0"));

    const QRect subRect(artRect.left(), titleRect.bottom() + 1, artSize, 16);
    const QString elidedSub = QFontMetrics(subFont).elidedText(sub, Qt::ElideRight, subRect.width());
    painter->drawText(subRect, Qt::AlignLeft | Qt::AlignVCenter, elidedSub);

    painter->restore();
}

AlbumGridView::AlbumGridView(ArtCache* artCache, QWidget* parent)
    : QListView(parent), m_artCache(artCache) {
    m_model = new AlbumGridModel(artCache, this);
    setModel(m_model);
    setItemDelegate(new AlbumGridDelegate(artCache, &m_artSize, this, this));

    setViewMode(QListView::IconMode);
    setResizeMode(QListView::Adjust);
    setMovement(QListView::Static);
    setUniformItemSizes(true);
    setMouseTracking(true);
    setSpacing(8);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setDragEnabled(true);
    setDragDropMode(QAbstractItemView::DragOnly);
    setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);

    connect(this, &QListView::clicked, this, [this](const QModelIndex& idx) {
        if (QApplication::keyboardModifiers() & (Qt::ControlModifier | Qt::ShiftModifier)) {
            return;
        }
        if (const Album* a = m_model->albumAt(idx.row())) {
            const QRect itemRect = visualRect(idx);
            const QRect cardRect = itemRect.adjusted(4, 4, -4, -4);
            const QRect artRect(cardRect.left() + (cardRect.width() - m_artSize) / 2,
                                cardRect.top() + 6, m_artSize, m_artSize);
            const QRect playBtn(artRect.right() - 36, artRect.bottom() - 36, 32, 32);
            const QPoint vpPos = viewport()->mapFromGlobal(QCursor::pos());
            if (playBtn.contains(vpPos)) {
                emit albumActivated(*a);
                return;
            }
            emit albumClicked(*a);
        }
    });

    connect(this, &QListView::doubleClicked, this, [this](const QModelIndex& idx) {
        if (const Album* a = m_model->albumAt(idx.row())) {
            emit albumActivated(*a);
        }
    });
}

QVector<Album> AlbumGridView::selectedAlbums() const {
    QVector<Album> out;
    if (!selectionModel()) return out;
    QModelIndexList indices = selectionModel()->selectedIndexes();
    std::sort(indices.begin(), indices.end(), [](const QModelIndex& a, const QModelIndex& b) {
        return a.row() < b.row();
    });
    for (const QModelIndex& idx : indices) {
        if (const Album* a = m_model->albumAt(idx.row())) {
            out.append(*a);
        }
    }
    return out;
}

void AlbumGridView::setAlbums(const QVector<Album>& albums, bool showHeaders, const QString& groupMode) {
    m_showHeaders = showHeaders && !groupMode.isEmpty();
    setUniformItemSizes(!m_showHeaders);
    m_model->setAlbums(albums, m_showHeaders, groupMode);
}

void AlbumGridView::resizeEvent(QResizeEvent* event) {
    QListView::resizeEvent(event);
    if (m_showHeaders) {
        scheduleDelayedItemsLayout();
    }
}

void AlbumGridView::setArtworkSize(int sizePx) {
    const int clamped = qBound(120, sizePx, 360);
    if (m_artSize == clamped) return;
    m_artSize = clamped;
    m_model->setArtworkSize(clamped);
    scheduleDelayedItemsLayout();
    emit artworkSizeChanged(clamped);
}

void AlbumGridView::wheelEvent(QWheelEvent* event) {
    if (event->modifiers() & Qt::ControlModifier) {
        const int delta = event->angleDelta().y() > 0 ? 20 : -20;
        setArtworkSize(m_artSize + delta);
        event->accept();
        return;
    }
    QListView::wheelEvent(event);
}

void AlbumGridView::contextMenuEvent(QContextMenuEvent* event) {
    const QModelIndex idx = indexAt(event->pos());
    if (!idx.isValid()) return;
    const Album* a = m_model->albumAt(idx.row());
    if (!a) return;

    QVector<Album> sel = selectedAlbums();
    const bool idxInSel = selectionModel() && selectionModel()->isSelected(idx);
    if (!idxInSel || sel.isEmpty()) {
        sel = {*a};
    }
    const bool multi = sel.size() > 1;
    const QString unit = multi ? QString("%1 Albums").arg(sel.size()) : QStringLiteral("Album");

    QMenu menu(this);
    QAction* playAct = menu.addAction("Play " + unit);
    QAction* playNextAct = menu.addAction("Play " + unit + " Next");
    QAction* queueAct = menu.addAction("Add " + unit + " to Queue");

    QMenu* plMenu = menu.addMenu("Add " + unit + " to Playlist");
    QVector<QPair<QAction*, QString>> plActions;
    for (const auto& pl : m_playlists) {
        plActions.append({plMenu->addAction(pl.second), pl.first});
    }
    if (!m_playlists.isEmpty()) plMenu->addSeparator();
    QAction* newPlAct = plMenu->addAction("New Playlist...");

    QAction* editTagsAct = menu.addAction(multi ? QString("Edit Tags (%1 Albums)...").arg(sel.size()) : QStringLiteral("Edit Album Tags..."));
    QAction* combineAct = multi ? menu.addAction(QString("Combine %1 Albums into Multi-Disc Album...").arg(sel.size())) : nullptr;
    QAction* promoteAct = m_inboxMode
        ? menu.addAction(multi ? QString("Promote %1 Albums to Library").arg(sel.size()) : QStringLiteral("Promote Album to Library"))
        : nullptr;
    QAction* radioAct = !multi ? menu.addAction(QString("📻 Start Smart Radio from \"%1\"").arg(a->album)) : nullptr;
    QMenu* toolsMenu = menu.addMenu("Tools");
    QAction* autoTagAct = toolsMenu->addAction("Auto-Tag & Fetch Art (MusicBrainz)...");
    QAction* autoTagFileAct = toolsMenu->addAction("Auto-Tag from Filename...");
    QAction* batchTagAct = toolsMenu->addAction(multi ? QString("Batch Tag Tools (%1 Albums)...").arg(sel.size()) : QStringLiteral("Batch Tag Tools (Find/Replace & Case)..."));
    QAction* customTagAct = toolsMenu->addAction(multi ? QString("Set Custom Tag (%1 Albums)...").arg(sel.size()) : QStringLiteral("Set Custom Tag..."));
    QAction* pickLocalCoverAct = toolsMenu->addAction("Pick Cover from Album Folder...");
    QAction* coverArtAct = toolsMenu->addAction("Search Cover Art Online...");
    toolsMenu->addSeparator();
    QAction* organizeAct = toolsMenu->addAction(multi ? QString("Auto-Organize Files (%1 Albums)...").arg(sel.size()) : QStringLiteral("Auto-Organize Files (Rename / Move)..."));
    QAction* convertAct = toolsMenu->addAction(multi ? QString("Convert Audio Format (%1 Albums)...").arg(sel.size()) : QStringLiteral("Convert Audio Format (ffmpeg)..."));
    QAction* rgAct = toolsMenu->addAction(multi ? QString("Analyze Volume / ReplayGain (%1 Albums)...").arg(sel.size()) : QStringLiteral("Analyze Volume (ReplayGain)..."));
    QAction* drAct = !multi ? toolsMenu->addAction("Analyze Dynamic Range & Loudness (LUFS / DR)...") : nullptr;
    QAction* verifyIntAct = toolsMenu->addAction(multi ? QString("Verify Audio Integrity (%1 Albums)...").arg(sel.size()) : QStringLiteral("Verify Audio File Integrity (FLAC / ffmpeg)..."));
    QAction* copyFolderAct = toolsMenu->addAction(multi ? QString("Copy %1 Albums to Folder...").arg(sel.size()) : QStringLiteral("Copy Album to Folder..."));

    QMenu* typeMenu = menu.addMenu("Set Album Type");
    QStringList presets = {
        "Studio", "Live", "EP", "Single", "Compilation", "Box Set", "Bootleg",
        "Soundtrack", "Singles Chart", "Greatest Hits", "Remix", "Mixtape",
        "DJ-Mix", "Demo", "Broadcast", "Spoken Word", "Audiobook"
    };
    for (const QString& custom : m_customAlbumTypes) {
        if (!presets.contains(custom, Qt::CaseInsensitive)) {
            presets.append(custom);
        }
    }
    QStringList currentTypes;
    for (const QString& part : a->albumType.split(';', Qt::SkipEmptyParts)) {
        const QString clean = part.trimmed();
        if (!clean.isEmpty() && !currentTypes.contains(clean, Qt::CaseInsensitive)) {
            currentTypes.append(clean);
        }
    }
    QVector<QPair<QAction*, QString>> typeActions;
    for (const QString& p : presets) {
        QAction* act = typeMenu->addAction(p);
        act->setCheckable(true);
        act->setChecked(!multi && currentTypes.contains(p, Qt::CaseInsensitive));
        typeActions.append({act, p});
    }
    typeMenu->addSeparator();
    QAction* customTypeAct = typeMenu->addAction("Custom (semicolon-separated)...");
    QAction* clearTypeAct = typeMenu->addAction("Clear Album Type");

    QAction* openFolderAct = nullptr;
    if (!multi && !a->firstTrackPath.isEmpty()) {
        menu.addSeparator();
        openFolderAct = menu.addAction("Open Folder in File Manager");
    }

    QAction* findArtistAct = nullptr;
    if (!multi && !a->albumArtist.isEmpty() && a->albumArtist != "Various Artists") {
        if (!openFolderAct) menu.addSeparator();
        findArtistAct = menu.addAction(QString("Find Artist: %1").arg(a->albumArtist));
    }
    QAction* chosen = menu.exec(event->globalPos());
    if (!chosen) return;
    if (chosen == playAct) {
        if (multi) emit albumsActivated(sel);
        else emit albumActivated(*a);
    } else if (chosen == playNextAct) {
        if (multi) emit albumsPlayNextRequested(sel);
        else emit albumPlayNextRequested(*a);
    } else if (chosen == queueAct) {
        if (multi) emit albumsQueueRequested(sel);
        else emit albumQueueRequested(*a);
    } else if (chosen == newPlAct) {
        if (multi) emit albumsAddToNewPlaylistRequested(sel);
        else emit albumAddToNewPlaylistRequested(*a);
    } else if (chosen == editTagsAct) {
        if (multi) emit editAlbumsTagsRequested(sel);
        else emit editAlbumTagsRequested(*a);
    } else if (combineAct && chosen == combineAct) {
        emit combineAlbumsRequested(sel);
    } else if (promoteAct && chosen == promoteAct) {
        emit promoteAlbumsFromInboxRequested(sel);
    } else if (radioAct && chosen == radioAct) {
        emit startRadioFromAlbumRequested(*a);
    } else if (chosen == autoTagAct) {
        emit autoTagAlbumRequested(*a);
    } else if (chosen == autoTagFileAct) {
        emit autoTagFromFilenameAlbumRequested(*a);
    } else if (chosen == batchTagAct) {
        if (multi) emit batchTagToolsAlbumsRequested(sel);
        else emit batchTagToolsAlbumRequested(*a);
    } else if (chosen == customTagAct) {
        if (multi) emit setCustomTagAlbumsRequested(sel);
        else emit setCustomTagAlbumRequested(*a);
    } else if (chosen == organizeAct) {
        if (multi) emit organizeAlbumsRequested(sel);
        else emit organizeAlbumRequested(*a);
    } else if (chosen == convertAct) {
        if (multi) emit convertAlbumsRequested(sel);
        else emit convertAlbumRequested(*a);
    } else if (chosen == pickLocalCoverAct) {
        emit pickLocalCoverArtRequested(*a);
    } else if (chosen == coverArtAct) {
        emit searchCoverArtRequested(*a);
    } else if (chosen == rgAct) {
        if (multi) emit analyzeReplayGainAlbumsRequested(sel);
        else emit analyzeReplayGainAlbumRequested(*a);
    } else if (drAct && chosen == drAct) {
        emit analyzeDynamicRangeAlbumRequested(*a);
    } else if (chosen == verifyIntAct) {
        emit verifyIntegrityAlbumsRequested(sel);
    } else if (chosen == copyFolderAct) {
        emit copyAlbumsToFolderRequested(sel);
    } else if (openFolderAct && chosen == openFolderAct) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(a->firstTrackPath).absolutePath()));
    } else if (chosen == customTypeAct) {
        bool ok = false;
        const QString text = QInputDialog::getText(
            this, "Custom Album Type(s)",
            QString("Enter album type(s) for %1 (separate multiple with ';', e.g. Box Set; Soundtrack):")
                .arg(multi ? unit : QString("\"%1\"").arg(a->album)),
            QLineEdit::Normal, multi ? QString() : a->albumType, &ok);
        if (ok) {
            for (const Album& item : sel) emit albumTypeChangeRequested(item, text.trimmed());
        }
    } else if (chosen == clearTypeAct) {
        for (const Album& item : sel) emit albumTypeChangeRequested(item, QString());
    } else if (findArtistAct && chosen == findArtistAct) {
        emit findArtistRequested(a->albumArtist);
    } else {
        for (const auto& pair : plActions) {
            if (chosen == pair.first) {
                if (multi) emit albumsAddToPlaylistRequested(sel, pair.second);
                else emit albumAddToPlaylistRequested(*a, pair.second);
                return;
            }
        }
        for (const auto& pair : typeActions) {
            if (chosen == pair.first) {
                if (multi) {
                    for (const Album& item : sel) {
                        QStringList parts;
                        for (const QString& p : item.albumType.split(';', Qt::SkipEmptyParts)) {
                            const QString clean = p.trimmed();
                            if (!clean.isEmpty() && !parts.contains(clean, Qt::CaseInsensitive)) parts.append(clean);
                        }
                        if (!parts.contains(pair.second, Qt::CaseInsensitive)) parts.append(pair.second);
                        emit albumTypeChangeRequested(item, parts.join("; "));
                    }
                } else {
                    QStringList updated = currentTypes;
                    int existingIdx = -1;
                    for (int i = 0; i < updated.size(); ++i) {
                        if (updated[i].compare(pair.second, Qt::CaseInsensitive) == 0) {
                            existingIdx = i;
                            break;
                        }
                    }
                    if (existingIdx >= 0) updated.removeAt(existingIdx);
                    else updated.append(pair.second);
                    emit albumTypeChangeRequested(*a, updated.join("; "));
                }
                break;
            }
        }
    }
}

} // namespace honeycomb
