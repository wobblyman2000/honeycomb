#include "TrackTableView.h"

#include <QContextMenuEvent>
#include <QDateTime>
#include <QDesktopServices>
#include <QFileInfo>
#include <QHeaderView>
#include <QMenu>
#include <QSettings>
#include <QUrl>

namespace honeycomb {

namespace {

constexpr int kColumnCount = 16;

QString formatDuration(int64_t ms) {
    const int64_t secs = ms / 1000;
    return QString("%1:%2").arg(secs / 60).arg(secs % 60, 2, 10, QChar('0'));
}

QString formatEpoch(int64_t epochSec) {
    if (epochSec <= 0) return "";
    return QDateTime::fromSecsSinceEpoch(epochSec).toString("yyyy-MM-dd HH:mm");
}

} // namespace

TrackTableModel::TrackTableModel(QObject* parent) : QAbstractTableModel(parent) {}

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
    if (role != Qt::DisplayRole) return {};

    const Track& t = m_tracks[index.row()];
    switch (index.column()) {
    case 0:
        if (t.discNumber > 1 && t.trackNumber > 0)
            return QString("%1-%2").arg(t.discNumber).arg(t.trackNumber, 2, 10, QChar('0'));
        return t.trackNumber > 0 ? QString::number(t.trackNumber) : "";
    case 1: return t.title;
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
    case 13: return t.rating > 0 ? QString("★").repeated(t.rating) : "";
    case 14: return formatDuration(t.durationMs);
    case 15: return t.path;
    default: return {};
    }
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
    default: return {};
    }
}

TrackTableView::TrackTableView(QWidget* parent) : QTableView(parent) {
    m_model = new TrackTableModel(this);
    setModel(m_model);

    verticalHeader()->setVisible(false);
    setSelectionBehavior(QAbstractItemView::SelectRows);
    setSelectionMode(QAbstractItemView::ExtendedSelection);
    setEditTriggers(QAbstractItemView::NoEditTriggers);
    setShowGrid(false);
    setAlternatingRowColors(true);

    auto* hdr = horizontalHeader();
    hdr->setSectionsMovable(true);
    hdr->setStretchLastSection(false);
    hdr->setContextMenuPolicy(Qt::CustomContextMenu);
    hdr->setToolTip("Right-click header to show/hide columns, drag to reorder");
    connect(hdr, &QHeaderView::customContextMenuRequested, this, &TrackTableView::showHeaderContextMenu);
    connect(hdr, &QHeaderView::sectionMoved, this, [this]() { saveHeaderState(); });
    connect(hdr, &QHeaderView::sectionResized, this, [this]() { saveHeaderState(); });

    applyDefaultColumns();
    const QByteArray savedState = QSettings("Honeycomb", "Honeycomb").value("ui/trackTable/headerStateV2").toByteArray();
    if (!savedState.isEmpty()) {
        hdr->restoreState(savedState);
    }

    connect(this, &QTableView::doubleClicked, this, [this](const QModelIndex& idx) {
        if (idx.isValid()) {
            emit trackActivated(m_model->tracks(), idx.row());
        }
    });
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
    setColumnWidth(13, 80);  // Rating
    setColumnWidth(14, 60);  // Time
    setColumnWidth(15, 280); // File Path

    // Hide optional extra columns by default (user can enable via header right-click)
    for (int col : {4, 7, 9, 10, 11, 12, 15}) {
        setColumnHidden(col, true);
    }
}

void TrackTableView::saveHeaderState() {
    QSettings("Honeycomb", "Honeycomb").setValue("ui/trackTable/headerStateV2", horizontalHeader()->saveState());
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

void TrackTableView::contextMenuEvent(QContextMenuEvent* event) {
    const QModelIndex idx = indexAt(event->pos());
    if (!idx.isValid()) return;
    const Track& t = m_model->tracks().at(idx.row());

    QMenu menu(this);
    QAction* playAct = menu.addAction("Play Track");
    QAction* playNextAct = menu.addAction("Play Next");
    QAction* queueAct = menu.addAction("Add to Queue");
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
    QAction* autoTagFileAct = toolsMenu->addAction("Auto-Tag from Filename...");
    QAction* batchTagAct = toolsMenu->addAction("Batch Tag Tools (Find/Replace & Case)...");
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
    } else if (chosen == autoTagFileAct) {
        emit autoTagFromFilenameRequested(selectedTracks);
    } else if (chosen == batchTagAct) {
        emit batchTagToolsRequested(selectedTracks);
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

} // namespace honeycomb
