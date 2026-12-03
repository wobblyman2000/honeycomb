#include "CommandPaletteDialog.h"

#include <QKeyEvent>
#include <QLabel>
#include <QVBoxLayout>

namespace honeycomb {

CommandPaletteDialog::CommandPaletteDialog(Database* db,
                                           const QVector<Collection>& collections,
                                           const QVector<Database::Playlist>& playlists,
                                           QWidget* parent)
    : QDialog(parent, Qt::Dialog | Qt::FramelessWindowHint),
      m_db(db),
      m_collections(collections),
      m_playlists(playlists) {
    setModal(true);
    resize(620, 440);
    setStyleSheet(
        "QDialog { background: #181a24; border: 2px solid #f5a623; border-radius: 10px; }"
        "QLineEdit { background: #11131b; color: #f0f2f8; border: 1px solid #35394c; border-radius: 8px; "
        "padding: 10px 12px; font-size: 15px; }"
        "QListWidget { background: transparent; border: none; outline: none; font-size: 13px; }"
        "QListWidget::item { padding: 8px 10px; border-radius: 6px; color: #dce0ec; }"
        "QListWidget::item:selected { background: #f5a623; color: #12131a; font-weight: 700; }");

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(14, 14, 14, 12);
    root->setSpacing(8);

    m_searchEdit = new QLineEdit(this);
    m_searchEdit->setPlaceholderText("Jump to album, track, playlist, collection, or action... (Esc to close)");
    m_searchEdit->installEventFilter(this);
    root->addWidget(m_searchEdit);

    m_list = new QListWidget(this);
    root->addWidget(m_list, 1);

    auto* hint = new QLabel("↑/↓ Navigate   •   Enter Open / Play   •   Esc Close", this);
    hint->setStyleSheet("color: #7e8599; font-size: 11px;");
    hint->setAlignment(Qt::AlignCenter);
    root->addWidget(hint);

    connect(m_searchEdit, &QLineEdit::textChanged, this, &CommandPaletteDialog::updateResults);
    connect(m_list, &QListWidget::itemActivated, this, [this](QListWidgetItem*) { acceptCurrent(); });

    updateResults(QString());
    m_searchEdit->setFocus();
}

bool CommandPaletteDialog::eventFilter(QObject* watched, QEvent* event) {
    if (watched == m_searchEdit && event->type() == QEvent::KeyPress) {
        auto* ke = static_cast<QKeyEvent*>(event);
        if (ke->key() == Qt::Key_Down) {
            const int next = qMin(m_list->count() - 1, m_list->currentRow() + 1);
            if (next >= 0) m_list->setCurrentRow(next);
            return true;
        }
        if (ke->key() == Qt::Key_Up) {
            const int prev = qMax(0, m_list->currentRow() - 1);
            if (prev >= 0) m_list->setCurrentRow(prev);
            return true;
        }
        if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
            acceptCurrent();
            return true;
        }
        if (ke->key() == Qt::Key_Escape) {
            reject();
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}

void CommandPaletteDialog::updateResults(const QString& query) {
    m_results.clear();
    m_list->clear();
    const QString q = query.trimmed();

    auto matches = [&](const QString& text) -> bool {
        if (q.isEmpty()) return true;
        for (const QString& tok : q.split(' ', Qt::SkipEmptyParts)) {
            if (!text.contains(tok, Qt::CaseInsensitive)) return false;
        }
        return true;
    };

    auto addRow = [&](const Result& r, const QString& display) {
        m_results.append(r);
        m_list->addItem(display);
    };

    // 1. Built-in quick actions
    const QVector<QPair<QString, QString>> actions = {
        {"theater", "🎬  Open Theater Mode"},
        {"duplicates", "🔍  Find Duplicate Tracks & Compare Quality..."},
        {"radio", "📻  Start Smart Radio from Current Track"},
        {"stats", "📊  Open Listening Stats & Year in Review"},
        {"inbox", "📥  Open Inbox"},
        {"scan_inbox", "📂  Scan Folder into Inbox..."},
        {"rescan", "🔄  Rescan Library Folders"},
        {"eq", "🎚  Open 10-Band Equalizer"},
        {"export_catalog", "📄  Export Library Catalog (HTML / CSV)..."},
        {"web_remote", "📱  Toggle Mobile Web Remote Server"},
        {"settings", "⚙  Open Appearance & Preferences..."}
    };
    for (const auto& act : actions) {
        if (matches(act.second)) {
            Result r;
            r.type = ResultType::Action;
            r.id = act.first;
            r.label = act.second;
            addRow(r, act.second);
        }
    }

    // 2. Collections & Playlists
    for (const Collection& c : m_collections) {
        if (matches(c.name)) {
            Result r;
            r.type = ResultType::CollectionItem;
            r.id = c.id;
            r.label = c.name;
            addRow(r, QString("📁  Collection: %1").arg(c.name));
        }
    }
    for (const Database::Playlist& pl : m_playlists) {
        if (matches(pl.name)) {
            Result r;
            r.type = ResultType::PlaylistItem;
            r.id = pl.id;
            r.label = pl.name;
            addRow(r, QString("🎵  Playlist: %1").arg(pl.name));
        }
    }

    // 3. Albums & Tracks (when query has >= 2 chars)
    if (m_db && q.size() >= 2) {
        const auto albums = m_db->queryAlbums(RuleGroup{}, q, SortOrder::AlbumArtistYear);
        for (int i = 0; i < albums.size() && i < 15; ++i) {
            const Album& a = albums[i];
            Result r;
            r.type = ResultType::AlbumItem;
            r.album = a;
            const QString yr = a.year > 0 ? QString(" (%1)").arg(a.year) : QString();
            addRow(r, QString("💿  Album: %1%2  —  %3").arg(a.album, yr, a.albumArtist));
        }

        const auto tracks = m_db->queryTracks(RuleGroup{}, q, SortOrder::TrackTitle);
        for (int i = 0; i < tracks.size() && i < 20; ++i) {
            const Track& t = tracks[i];
            Result r;
            r.type = ResultType::TrackItem;
            r.track = t;
            addRow(r, QString("▶  Track: %1  —  %2  [%3]").arg(t.title, t.artist, t.album));
        }
    }

    if (m_list->count() > 0) {
        m_list->setCurrentRow(0);
    }
}

void CommandPaletteDialog::acceptCurrent() {
    const int row = m_list->currentRow();
    if (row >= 0 && row < m_results.size()) {
        m_selected = m_results[row];
        accept();
    }
}

} // namespace honeycomb
