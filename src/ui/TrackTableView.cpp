#include "TrackTableView.h"

#include <QContextMenuEvent>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QDateTime>
#include <QDesktopServices>
#include <QFileInfo>
#include <QHeaderView>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QSet>
#include <QSettings>
#include <QUrl>
#include <algorithm>

namespace honeycomb {

namespace {

constexpr int kColumnCount = 18;

QString formatDuration(int64_t ms) {
    const int64_t secs = ms / 1000;
    return QString("%1:%2").arg(secs / 60).arg(secs % 60, 2, 10, QChar('0'));
}

QString formatEpoch(int64_t epochSec) {
    if (epochSec <= 0) return "";
    return QDateTime::fromSecsSinceEpoch(epochSec).toString("yyyy-MM-dd HH:mm");
}

} // namespace

TrackTableModel::TrackTableModel(QObject* parent) : QAbstractTableModel(parent) {
    m_highlightRules = HighlightRulesDialog::loadRules();
}

void TrackTableModel::reloadHighlightRules() {
    m_highlightRules = HighlightRulesDialog::loadRules();
    if (!m_tracks.isEmpty()) {
        emit dataChanged(index(0, 0), index(m_tracks.size() - 1, kColumnCount - 1),
                         {Qt::ForegroundRole, Qt::BackgroundRole});
    }
}

void TrackTableModel::setTracks(const QVector<Track>& tracks) {
    beginResetModel();
    m_tracks = tracks;
    endResetModel();
}

int TrackTableModel::rowCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : m_tracks.size();
}

int TrackTableModel::columnCount(const QModelIndex& parent) const {
    return parent.isValid() ? 0 : kColumnCount;
}

QVariant TrackTableModel::data(const QModelIndex& index, int role) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_tracks.size()) return {};
    const Track& t = m_tracks[index.row()];

    if (role == Qt::ForegroundRole) {
        if (index.column() == 13) return QColor("#f5a623");
        QColor txt, bg;
        if (HighlightRulesDialog::evaluateTrack(m_highlightRules, t, txt, bg) && txt.isValid()) {
            return txt;
        }
        return {};
    }
    if (role == Qt::BackgroundRole) {
        QColor txt, bg;
        if (HighlightRulesDialog::evaluateTrack(m_highlightRules, t, txt, bg) && bg.isValid()) {
            return bg;
        }
        return {};
    }
    if (role != Qt::DisplayRole && role != Qt::EditRole) return {};
    switch (index.column()) {
    case 0:
        if (t.discNumber > 1 && t.trackNumber > 0)
            return QString("%1-%2").arg(t.discNumber).arg(t.trackNumber, 2, 10, QChar('0'));
        return t.trackNumber > 0 ? QString::number(t.trackNumber) : "";
    case 1: return (role == Qt::DisplayRole && t.isLoved) ? ("❤️ " + t.title) : t.title;
    case 2: return t.artist;
    case 3: return t.album;
    case 4: return t.albumArtist;
    case 5: return t.genre;
    case 6: return t.year > 0 ? QString::number(t.year) : "";
    case 7: return t.albumType;
    case 8: return t.format;
    case 9: return t.bitrate > 0 ? QString("%1 kbps").arg(t.bitrate) : "";
    case 10: return t.playCount > 0 ? QString::number(t.playCount) : "";
    case 11: return formatEpoch(t.lastPlayed);
    case 12: return formatEpoch(t.dateAdded);
    case 13: return formatStarRating(t.rating);
    case 14: return formatDuration(t.durationMs);
    case 15: return t.path;
    case 16: return t.mood;
    case 17: return t.bpm > 0 ? QString::number(t.bpm) : "";
    default: return {};
    }
}

bool TrackTableModel::setData(const QModelIndex& index, const QVariant& value, int role) {
    if (role != Qt::EditRole || !index.isValid() || index.row() < 0 || index.row() >= m_tracks.size()) {
        return false;
    }
    Track& t = m_tracks[index.row()];
    const QString s = value.toString().trimmed();
    bool changed = false;
    switch (index.column()) {
    case 1: if (t.title != s && !s.isEmpty()) { t.title = s; changed = true; } break;
    case 2: if (t.artist != s) { t.artist = s; changed = true; } break;
    case 3: if (t.album != s) { t.album = s; changed = true; } break;
    case 4: if (t.albumArtist != s) { t.albumArtist = s; changed = true; } break;
    case 5: if (t.genre != s) { t.genre = s; changed = true; } break;
    case 6: {
        bool ok = false;
        const int y = s.isEmpty() ? 0 : s.toInt(&ok);
        if ((s.isEmpty() || ok) && t.year != y) { t.year = qBound(0, y, 2100); changed = true; }
        break;
    }
    case 16: if (t.mood != s) { t.mood = s; changed = true; } break;
    default: return false;
    }
    if (!changed) return false;
    emit dataChanged(index, index, {Qt::DisplayRole, Qt::EditRole});
    emit trackEdited(t);
    return true;
}

QVariant TrackTableModel::headerData(int section, Qt::Orientation orientation, int role) const {
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) return {};
    switch (section) {
    case 0: return "#";
    case 1: return "Title";
    case 2: return "Artist";
    case 3: return "Album";
    case 4: return "Album Artist";
    case 5: return "Genre";
    case 6: return "Year";
    case 7: return "Album Type";
    case 8: return "Format";
    case 9: return "Bitrate";
    case 10: return "Plays";
    case 11: return "Last Played";
    case 12: return "Date Added";
    case 13: return "Rating";
    case 14: return "Time";
    case 15: return "File Path";
    case 16: return "Mood";
    case 17: return "BPM";
    default: return {};
    }
}

void TrackTableModel::sort(int column, Qt::SortOrder order) {
    if (m_tracks.size() <= 1) return;
    emit layoutAboutToBeChanged();
    const bool asc = (order == Qt::AscendingOrder);
    std::stable_sort(m_tracks.begin(), m_tracks.end(), [column, asc](const Track& a, const Track& b) {
        int cmp = 0;
        switch (column) {
        case 0:
            cmp = (a.discNumber != b.discNumber) ? (a.discNumber - b.discNumber) : (a.trackNumber - b.trackNumber);
            break;
        case 1: cmp = a.title.compare(b.title, Qt::CaseInsensitive); break;
        case 2: cmp = a.artist.compare(b.artist, Qt::CaseInsensitive); break;
        case 3: cmp = a.album.compare(b.album, Qt::CaseInsensitive); break;
        case 4: cmp = a.albumArtist.compare(b.albumArtist, Qt::CaseInsensitive); break;
        case 5: cmp = a.genre.compare(b.genre, Qt::CaseInsensitive); break;
        case 6: cmp = a.year - b.year; break;
        case 7: cmp = a.albumType.compare(b.albumType, Qt::CaseInsensitive); break;
        case 8: cmp = a.format.compare(b.format, Qt::CaseInsensitive); break;
        case 9: cmp = a.bitrate - b.bitrate; break;
        case 10: cmp = a.playCount - b.playCount; break;
        case 11: cmp = (a.lastPlayed < b.lastPlayed) ? -1 : (a.lastPlayed > b.lastPlayed ? 1 : 0); break;
        case 12: cmp = (a.dateAdded < b.dateAdded) ? -1 : (a.dateAdded > b.dateAdded ? 1 : 0); break;
        case 13: cmp = a.rating - b.rating; break;
        case 14: cmp = (a.durationMs < b.durationMs) ? -1 : (a.durationMs > b.durationMs ? 1 : 0); break;
        case 15: cmp = a.path.compare(b.path, Qt::CaseInsensitive); break;
        case 16: cmp = a.mood.compare(b.mood, Qt::CaseInsensitive); break;
        default: break;
        }
        return asc ? (cmp < 0) : (cmp > 0);
    });
    emit layoutChanged();
}

Qt::ItemFlags TrackTableModel::flags(const QModelIndex& index) const {
    Qt::ItemFlags f = QAbstractTableModel::flags(index);
    if (index.isValid()) {
        f |= Qt::ItemIsDragEnabled;
        const int col = index.column();
        if (col == 1 || col == 2 || col == 3 || col == 4 || col == 5 || col == 6 || col == 16) {
            f |= Qt::ItemIsEditable;
        }
    }
    return f;
}

QStringList TrackTableModel::mimeTypes() const {
    return {"application/x-honeycomb-tracks"};
}

QMimeData* TrackTableModel::mimeData(const QModelIndexList& indexes) const {
    auto* mime = new QMimeData();
    QSet<int> rows;
    QStringList paths;
    for (const QModelIndex& idx : indexes) {
        if (idx.isValid() && !rows.contains(idx.row()) && idx.row() < m_tracks.size()) {
            rows.insert(idx.row());
            paths.append(m_tracks[idx.row()].path);
        }
    }
    mime->setData("application/x-honeycomb-tracks", paths.join('\n').toUtf8());
    return mime;
}

TrackTableView::TrackTableView(QWidget* parent) : QTableView(parent) {
    m_model = new TrackTableModel(this);
    setModel(m_model);
    connect(m_model, &TrackTableModel::trackEdited, this, &TrackTableView::trackInlineEdited);

    verticalHeader()->setVisible(false);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setEditTriggers(QAbstractItemView::EditKeyPressed);
    setShowGrid(false);
    setAlternatingRowColors(true);
    setSortingEnabled(true);
    setDragEnabled(true);
    setDragDropMode(QAbstractItemView::DragOnly);

    auto* hdr = horizontalHeader();
    hdr->setSectionsMovable(true);
    hdr->setStretchLastSection(false);
    hdr->setSortIndicatorShown(true);
    hdr->setContextMenuPolicy(Qt::CustomContextMenu);
    hdr->setToolTip("Click to sort • Right-click header to show/hide columns • Drag to reorder");
    connect(hdr, &QHeaderView::customContextMenuRequested, this, &TrackTableView::showHeaderContextMenu);
    connect(hdr, &QHeaderView::sectionMoved, this, [this]() { saveHeaderState(); });
    connect(hdr, &QHeaderView::sectionResized, this, [this]() { saveHeaderState(); });

    applyDefaultColumns();
    const QByteArray savedState = QSettings("Honeycomb", "Honeycomb").value("ui/trackTable/headerStateV3").toByteArray();
    if (!savedState.isEmpty()) {
        hdr->restoreState(savedState);
    }

    connect(this, &QTableView::doubleClicked, this, [this](const QModelIndex& idx) {
        if (idx.isValid()) {
            emit trackActivated(m_model->tracks(), idx.row());
        }
    });
}

void TrackTableView::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        const QModelIndex idx = indexAt(event->pos());
        if (idx.isValid() && idx.column() == 13 && idx.row() < m_model->tracks().size()) {
            const QRect rect = visualRect(idx);
            const double relX = qBound(0.0, double(event->pos().x() - rect.left()) / qMax(1, rect.width()), 1.0);
            int newRating = qBound(1, static_cast<int>(relX * 10.0) + 1, 10);
            const Track& t = m_model->tracks().at(idx.row());
            if (newRating == t.rating) newRating = 0; // clicking same half-star clears rating
            emit trackRatingChanged(t.id, newRating);
            updateTrackRating(t.id, newRating);
            event->accept();
            return;
        }
    }
    QTableView::mousePressEvent(event);
}

void TrackTableView::applyDefaultColumns() {
    auto* hdr = horizontalHeader();
    for (int col = 0; col < kColumnCount; ++col) {
        hdr->setSectionResizeMode(col, QHeaderView::Interactive);
        setColumnHidden(col, false);
    }
    setColumnWidth(0, 44);   // #
    setColumnWidth(1, 240);  // Title
    setColumnWidth(2, 180);  // Artist
    setColumnWidth(3, 190);  // Album
    setColumnWidth(4, 150);  // Album Artist
    setColumnWidth(5, 110);  // Genre
    setColumnWidth(6, 56);   // Year
    setColumnWidth(7, 100);  // Album Type
    setColumnWidth(8, 66);   // Format
    setColumnWidth(9, 82);   // Bitrate
    setColumnWidth(10, 54);  // Plays
    setColumnWidth(11, 130); // Last Played
    setColumnWidth(12, 130); // Date Added
    setColumnWidth(13, 86);  // Rating
    setColumnWidth(14, 60);  // Time
    setColumnWidth(15, 280); // File Path
    setColumnWidth(16, 110); // Mood
    setColumnWidth(17, 62);  // BPM

    // Hide optional extra columns by default (user can enable via header right-click)
    for (int col : {4, 7, 9, 10, 11, 12, 15, 16, 17}) {
        setColumnHidden(col, true);
    }
}

void TrackTableView::saveHeaderState() {
    QSettings("Honeycomb", "Honeycomb").setValue("ui/trackTable/headerStateV3", horizontalHeader()->saveState());
}

void TrackTableView::reloadHighlightRules() {
    if (m_model) m_model->reloadHighlightRules();
}

void TrackTableView::showHeaderContextMenu(const QPoint& pos) {
    QMenu menu(this);
    menu.setTitle("Columns");
    QVector<QPair<QAction*, int>> colActions;
    for (int col = 0; col < kColumnCount; ++col) {
        const QString name = m_model->headerData(col, Qt::Horizontal, Qt::DisplayRole).toString();
        QAction* act = menu.addAction(name);
        act->setCheckable(true);
        act->setChecked(!isColumnHidden(col));
        if (col == 1) act->setEnabled(false); // Keep Title always visible
        colActions.append({act, col});
    }
    menu.addSeparator();
    QAction* resetAct = menu.addAction("Reset Default Columns");

    QAction* chosen = menu.exec(horizontalHeader()->mapToGlobal(pos));
    if (!chosen) return;
    if (chosen == resetAct) {
        // Restore visual order to logical order first
        auto* hdr = horizontalHeader();
        for (int logical = 0; logical < kColumnCount; ++logical) {
            const int vis = hdr->visualIndex(logical);
            if (vis != logical) hdr->moveSection(vis, logical);
        }
        applyDefaultColumns();
        saveHeaderState();
        return;
    }
    for (const auto& pair : colActions) {
        if (chosen == pair.first) {
            setColumnHidden(pair.second, !pair.first->isChecked());
            saveHeaderState();
            break;
        }
    }
}

void TrackTableView::setTracks(const QVector<Track>& tracks) {
    m_model->setTracks(tracks);
}

void TrackTableView::updateTrackRating(int64_t trackId, int rating) {
    auto tracks = m_model->tracks();
    for (int i = 0; i < tracks.size(); ++i) {
        if (tracks[i].id == trackId) {
            tracks[i].rating = rating;
            m_model->setTracks(tracks);
            break;
        }
    }
}

void TrackTableView::updateTrackLoved(int64_t trackId, bool loved) {
    auto tracks = m_model->tracks();
    for (int i = 0; i < tracks.size(); ++i) {
        if (tracks[i].id == trackId) {
            tracks[i].isLoved = loved;
            m_model->setTracks(tracks);
            break;
        }
    }
}

void TrackTableView::contextMenuEvent(QContextMenuEvent* event) {
    const QModelIndex idx = indexAt(event->pos());
    if (!idx.isValid()) return;
    const Track& t = m_model->tracks().at(idx.row());

    QMenu menu(this);
    QAction* playAct = menu.addAction("Play Track");
    QAction* playNextAct = menu.addAction("Play Next");
    QAction* queueAct = menu.addAction("Add to Queue");
    QAction* similarAct = menu.addAction("✨ Play More Like This");
    QAction* loveAct = menu.addAction(t.isLoved ? "💔 Remove Love (Unfavorite)" : "❤️ Love Track (Favorite)");
    QMenu* plMenu = menu.addMenu("Add to Playlist");
    QVector<QPair<QAction*, QString>> plActions;
    for (const auto& pl : m_playlists) {
        plActions.append({plMenu->addAction(pl.second), pl.first});
    }
    if (!m_playlists.isEmpty()) plMenu->addSeparator();
    QAction* newPlAct = plMenu->addAction("New Playlist...");

    QAction* moveUpAct = nullptr;
    QAction* moveDownAct = nullptr;
    QAction* removeFromPlAct = nullptr;
    if (!m_activePlaylistId.isEmpty()) {
        menu.addSeparator();
        moveUpAct = menu.addAction("Move Up");
        moveUpAct->setEnabled(idx.row() > 0);
        moveDownAct = menu.addAction("Move Down");
        moveDownAct->setEnabled(idx.row() + 1 < m_model->tracks().size());
        removeFromPlAct = menu.addAction("Remove from Playlist");
    }

    QMenu* rateMenu = menu.addMenu("Set Rating");
    QAction* rateActs[6]{};
    rateActs[0] = rateMenu->addAction("Clear Rating");
    for (int r = 1; r <= 5; ++r) {
        rateActs[r] = rateMenu->addAction(QString("★").repeated(r));
    }
    menu.addSeparator();
    QVector<Track> selectedTracks;
    QStringList selectedPaths;
    const auto selectedRows = selectionModel() ? selectionModel()->selectedRows() : QModelIndexList{};
    for (const QModelIndex& s : selectedRows) {
        if (s.row() >= 0 && s.row() < m_model->tracks().size()) {
            const Track& st = m_model->tracks().at(s.row());
            selectedTracks.append(st);
            selectedPaths.append(st.path);
        }
    }
    if (selectedTracks.isEmpty()) {
        selectedTracks.append(t);
        selectedPaths.append(t.path);
    }

    QAction* editTagsAct = menu.addAction(
        selectedTracks.size() > 1
            ? QString("Edit Tags (%1 tracks)...").arg(selectedTracks.size())
            : QString("Edit Tags..."));
    QMenu* toolsMenu = menu.addMenu("Tools");
    QAction* autoTagAct = toolsMenu->addAction("Auto-Tag & Fetch Art (MusicBrainz)...");
    QAction* identifyAct = toolsMenu->addAction("Identify via AcoustID Fingerprint...");
    QAction* autoTagFileAct = toolsMenu->addAction("Auto-Tag from Filename...");
    QAction* autoNumAct = toolsMenu->addAction("Auto-Number Tracks (01..N)...");
    QAction* batchTagAct = toolsMenu->addAction("Batch Tag Tools (Find/Replace & Case)...");
    QAction* customTagAct = toolsMenu->addAction("Set Custom Tag...");
    toolsMenu->addSeparator();
    QAction* organizeAct = toolsMenu->addAction("Auto-Organize Files (Rename / Move)...");
    QAction* convertAct = toolsMenu->addAction("Convert Audio Format (ffmpeg)...");
    QAction* rgAct = toolsMenu->addAction("Analyze Volume (ReplayGain)...");
    toolsMenu->addSeparator();
    QAction* singlesChartAct = toolsMenu->addAction("Group as Singles Chart (from Folder Name)");
    QAction* promoteInboxAct = nullptr;
    QAction* removeInboxAct = nullptr;
    if (m_inboxMode) {
        menu.addSeparator();
        promoteInboxAct = menu.addAction("Move to Main Library");
        removeInboxAct = menu.addAction("Remove from Inbox");
    }
    menu.addSeparator();
    QAction* openFolderAct = (!t.path.isEmpty() && !t.path.startsWith("http", Qt::CaseInsensitive))
                                 ? menu.addAction("Open Folder in File Manager")
                                 : nullptr;
    QAction* findArtistAct = !t.artist.isEmpty() ? menu.addAction(QString("Find Artist: %1").arg(t.artist)) : nullptr;
    QAction* findTrackAct = !t.title.isEmpty() ? menu.addAction(QString("Find Track: %1").arg(t.title)) : nullptr;

    QAction* chosen = menu.exec(event->globalPos());
    if (!chosen) return;
    if (chosen == playAct) {
        emit trackActivated(m_model->tracks(), idx.row());
    } else if (chosen == playNextAct) {
        emit trackPlayNextRequested(t);
    } else if (chosen == queueAct) {
        emit trackQueueRequested(t);
    } else if (chosen == similarAct) {
        emit playMoreLikeThisRequested(t);
    } else if (chosen == loveAct) {
        const bool nextLoved = !t.isLoved;
        emit trackLovedToggled(t.id, nextLoved);
        updateTrackLoved(t.id, nextLoved);
    } else if (chosen == newPlAct) {
        emit addToNewPlaylistRequested(selectedPaths);
    } else if (moveUpAct && chosen == moveUpAct) {
        emit movePlaylistTrackRequested(m_activePlaylistId, idx.row(), idx.row() - 1);
    } else if (moveDownAct && chosen == moveDownAct) {
        emit movePlaylistTrackRequested(m_activePlaylistId, idx.row(), idx.row() + 1);
    } else if (removeFromPlAct && chosen == removeFromPlAct) {
        emit removeFromPlaylistRequested(m_activePlaylistId, idx.row());
    } else if (chosen == editTagsAct) {
        emit editTagsRequested(selectedTracks);
    } else if (chosen == autoTagAct) {
        emit autoTagTracksRequested(selectedTracks);
    } else if (chosen == identifyAct) {
        emit identifyTracksRequested(selectedTracks);
    } else if (chosen == autoTagFileAct) {
        emit autoTagFromFilenameRequested(selectedTracks);
    } else if (chosen == autoNumAct) {
        emit autoNumberTracksRequested(selectedTracks);
    } else if (chosen == batchTagAct) {
        emit batchTagToolsRequested(selectedTracks);
    } else if (chosen == customTagAct) {
        emit setCustomTagRequested(selectedTracks);
    } else if (chosen == organizeAct) {
        emit organizeTracksRequested(selectedTracks);
    } else if (chosen == convertAct) {
        emit convertTracksRequested(selectedTracks);
    } else if (chosen == rgAct) {
        emit analyzeReplayGainTracksRequested(selectedTracks);
    } else if (chosen == singlesChartAct) {
        emit groupAsSinglesChartRequested(selectedTracks);
    } else if (promoteInboxAct && chosen == promoteInboxAct) {
        emit promoteFromInboxRequested(selectedPaths);
    } else if (removeInboxAct && chosen == removeInboxAct) {
        emit removeFromInboxRequested(selectedPaths);
    } else if (openFolderAct && chosen == openFolderAct) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(t.path).absolutePath()));
    } else if (findArtistAct && chosen == findArtistAct) {
        emit findArtistRequested(t.artist);
    } else if (findTrackAct && chosen == findTrackAct) {
        emit findTrackRequested(t.title);
    } else {
        for (const auto& pair : plActions) {
            if (chosen == pair.first) {
                emit addToPlaylistRequested(pair.second, selectedPaths);
                return;
            }
        }
        for (int r = 0; r <= 5; ++r) {
            if (chosen == rateActs[r]) {
                emit trackRatingChanged(t.id, r);
                updateTrackRating(t.id, r);
                break;
            }
        }
    }
}

QStringList TrackTableView::selectedTrackPaths() const {
    QStringList paths;
    const QModelIndexList rows = selectionModel()->selectedRows();
    for (const QModelIndex& idx : rows) {
        if (idx.row() >= 0 && idx.row() < m_model->tracks().size()) {
            paths.append(m_model->tracks().at(idx.row()).path);
        }
    }
    return paths;
}

void TrackTableView::setActiveStaticPlaylistId(const QString& playlistId) {
    m_activePlaylistId = playlistId;
    const bool allowReorder = !m_activePlaylistId.isEmpty();
    setAcceptDrops(allowReorder);
    viewport()->setAcceptDrops(allowReorder);
    setDropIndicatorShown(allowReorder);
    setDragDropMode(allowReorder ? QAbstractItemView::DragDrop : QAbstractItemView::DragOnly);
}

void TrackTableView::dragEnterEvent(QDragEnterEvent* event) {
    if (!m_activePlaylistId.isEmpty() && event->source() == this) {
        event->acceptProposedAction();
        return;
    }
    QTableView::dragEnterEvent(event);
}

void TrackTableView::dragMoveEvent(QDragMoveEvent* event) {
    if (!m_activePlaylistId.isEmpty() && event->source() == this) {
        event->acceptProposedAction();
        return;
    }
    QTableView::dragMoveEvent(event);
}

void TrackTableView::dropEvent(QDropEvent* event) {
    if (!m_activePlaylistId.isEmpty() && event->source() == this) {
        const int fromRow = currentIndex().row();
        const QModelIndex dropIdx = indexAt(event->position().toPoint());
        const int total = m_model ? m_model->tracks().size() : 0;
        const int toRow = dropIdx.isValid() ? dropIdx.row() : qMax(0, total - 1);
        if (fromRow >= 0 && fromRow < total && toRow >= 0 && toRow < total && fromRow != toRow) {
            emit movePlaylistTrackRequested(m_activePlaylistId, fromRow, toRow);
            event->acceptProposedAction();
            return;
        }
    }
    QTableView::dropEvent(event);
}

} // namespace honeycomb
