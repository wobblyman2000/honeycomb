#pragma once

#include "core/Track.h"
#include "db/Database.h"

#include <QCheckBox>
#include <QHash>
#include <QLineEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTableWidget>
#include <QVector>
#include <QWidget>

namespace honeycomb {

class AudiobooksPage : public QWidget {
    Q_OBJECT
public:
    explicit AudiobooksPage(Database* db, QWidget* parent = nullptr);

    void setCurrentPlayback(const Track* currentTrack, double currentPosSec);
    void refresh();

signals:
    void playTrackAtPosition(const Track& track, double positionSec);

private:
    void reloadAudiobooks();
    void reloadBookmarks();

    Database* m_db = nullptr;
    Track m_currentTrack;
    bool m_hasCurrentTrack = false;
    double m_currentPosSec = 0.0;

    QLineEdit* m_filterEdit = nullptr;
    QCheckBox* m_showLongCheck = nullptr;
    QTabWidget* m_tabs = nullptr;
    QTableWidget* m_audioTable = nullptr;
    QTableWidget* m_bmTable = nullptr;
    QPushButton* m_addBookmarkBtn = nullptr;

    struct AudioItem {
        Track track;
        double resumeSec = 0.0;
    };
    QVector<AudioItem> m_audioItems;
    QVector<Database::Bookmark> m_bookmarks;
    QHash<QString, Track> m_tracksByPath;
};

} // namespace honeycomb
