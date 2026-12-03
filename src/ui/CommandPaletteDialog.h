#pragma once

#include "core/Collection.h"
#include "core/Track.h"
#include "db/Database.h"

#include <QDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QVector>

namespace honeycomb {

class CommandPaletteDialog : public QDialog {
    Q_OBJECT
public:
    enum class ResultType { None, Action, CollectionItem, PlaylistItem, AlbumItem, TrackItem };

    struct Result {
        ResultType type = ResultType::None;
        QString id;
        QString label;
        Album album;
        Track track;
    };

    CommandPaletteDialog(Database* db,
                         const QVector<Collection>& collections,
                         const QVector<Database::Playlist>& playlists,
                         QWidget* parent = nullptr);

    Result selectedResult() const { return m_selected; }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void updateResults(const QString& query);
    void acceptCurrent();

    Database* m_db = nullptr;
    QVector<Collection> m_collections;
    QVector<Database::Playlist> m_playlists;

    QLineEdit* m_searchEdit = nullptr;
    QListWidget* m_list = nullptr;
    QVector<Result> m_results;
    Result m_selected;
};

} // namespace honeycomb
