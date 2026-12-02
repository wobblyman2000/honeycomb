#include "TagEditorDialog.h"
#include "TagInspectorDialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPixmap>
#include <QPushButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QSplitter>
#include <QTableWidget>
#include <QVBoxLayout>

#include <taglib/attachedpictureframe.h>
#include <taglib/fileref.h>
#include <taglib/flacfile.h>
#include <taglib/flacpicture.h>
#include <taglib/id3v2tag.h>
#include <taglib/mp4coverart.h>
#include <taglib/mp4file.h>
#include <taglib/mpegfile.h>
#include <taglib/opusfile.h>
#include <taglib/tag.h>
#include <taglib/tpropertymap.h>
#include <taglib/vorbisfile.h>
#include <taglib/xiphcomment.h>

namespace honeycomb {

QString saveArtBytesToCache(const QByteArray& bytes, const QString& artCacheDir) {
    if (bytes.isEmpty()) return {};
    const QString hash = QString::fromLatin1(
        QCryptographicHash::hash(bytes, QCryptographicHash::Sha1).toHex());
    const QString dest = artCacheDir + "/" + hash + ".img";
    if (!QFileInfo::exists(dest)) {
        QFile f(dest);
        if (f.open(QIODevice::WriteOnly)) {
            f.write(bytes);
        }
    }
    return hash;
}

bool writeEmbeddedCoverArt(const QString& path,
                           bool removeOnly,
                           const QByteArray& artBytes,
                           const QString& mimeType) {
    const QByteArray pathUtf8 = path.toUtf8();
    const QString ext = QFileInfo(path).suffix().toLower();

    if (ext == "mp3") {
        TagLib::MPEG::File f(pathUtf8.constData());
        if (!f.isValid()) return false;
        TagLib::ID3v2::Tag* id3 = f.ID3v2Tag(true);
        if (!id3) return false;
        id3->removeFrames("APIC");
        if (!removeOnly && !artBytes.isEmpty()) {
            auto* frame = new TagLib::ID3v2::AttachedPictureFrame();
            frame->setMimeType(mimeType.toUtf8().constData());
            frame->setType(TagLib::ID3v2::AttachedPictureFrame::FrontCover);
            frame->setPicture(TagLib::ByteVector(artBytes.constData(), static_cast<unsigned int>(artBytes.size())));
            id3->addFrame(frame);
        }
        return f.save();
    }

    if (ext == "flac") {
        TagLib::FLAC::File f(pathUtf8.constData());
        if (!f.isValid()) return false;
        f.removePictures();
        if (!removeOnly && !artBytes.isEmpty()) {
            auto* pic = new TagLib::FLAC::Picture();
            pic->setType(TagLib::FLAC::Picture::FrontCover);
            pic->setMimeType(mimeType.toUtf8().constData());
            pic->setData(TagLib::ByteVector(artBytes.constData(), static_cast<unsigned int>(artBytes.size())));
            f.addPicture(pic);
        }
        return f.save();
    }

    if (ext == "m4a" || ext == "mp4" || ext == "aac" || ext == "alac") {
        TagLib::MP4::File f(pathUtf8.constData());
        if (!f.isValid() || !f.tag()) return false;
        f.tag()->removeItem("covr");
        if (!removeOnly && !artBytes.isEmpty()) {
            const auto fmt = mimeType.contains("png", Qt::CaseInsensitive)
                                 ? TagLib::MP4::CoverArt::PNG
                                 : TagLib::MP4::CoverArt::JPEG;
            TagLib::MP4::CoverArt art(fmt, TagLib::ByteVector(artBytes.constData(), static_cast<unsigned int>(artBytes.size())));
            TagLib::MP4::CoverArtList list;
            list.append(art);
            f.tag()->setItem("covr", list);
        }
        return f.save();
    }

    if (ext == "ogg" || ext == "oga") {
        TagLib::Ogg::Vorbis::File f(pathUtf8.constData());
        if (!f.isValid() || !f.tag()) return false;
        f.tag()->removeAllPictures();
        if (!removeOnly && !artBytes.isEmpty()) {
            auto* pic = new TagLib::FLAC::Picture();
            pic->setType(TagLib::FLAC::Picture::FrontCover);
            pic->setMimeType(mimeType.toUtf8().constData());
            pic->setData(TagLib::ByteVector(artBytes.constData(), static_cast<unsigned int>(artBytes.size())));
            f.tag()->addPicture(pic);
        }
        return f.save();
    }

    if (ext == "opus") {
        TagLib::Ogg::Opus::File f(pathUtf8.constData());
        if (!f.isValid() || !f.tag()) return false;
        f.tag()->removeAllPictures();
        if (!removeOnly && !artBytes.isEmpty()) {
            auto* pic = new TagLib::FLAC::Picture();
            pic->setType(TagLib::FLAC::Picture::FrontCover);
            pic->setMimeType(mimeType.toUtf8().constData());
            pic->setData(TagLib::ByteVector(artBytes.constData(), static_cast<unsigned int>(artBytes.size())));
            f.tag()->addPicture(pic);
        }
        return f.save();
    }

    return true;
}

bool writeTrackTagsToFile(const Track& t) {
    if (t.path.isEmpty() || t.path.startsWith("cue://") || t.path.contains("#cue=") ||
        t.path.startsWith("http", Qt::CaseInsensitive)) {
        return false;
    }
    const QByteArray encodedPath = QFile::encodeName(t.path);
    TagLib::FileRef ref(encodedPath.constData());
    if (ref.isNull() || !ref.file() || !ref.tag()) return false;

    TagLib::PropertyMap props = ref.file()->properties();

    auto setOrErase = [&](const char* key, const QString& val) {
        if (val.trimmed().isEmpty()) {
            props.erase(key);
        } else {
            props.replace(key, TagLib::StringList(TagLib::String(val.trimmed().toStdWString())));
        }
    };

    // Update basic fields in PropertyMap FIRST so setProperties() never overwrites them with stale values
    setOrErase("TITLE", t.title);
    setOrErase("ALBUM", t.album);
    setOrErase("DATE", t.year > 0 ? QString::number(t.year) : QString());
    setOrErase("TRACKNUMBER", t.trackNumber > 0 ? QString::number(t.trackNumber) : QString());
    setOrErase("DISCNUMBER", t.discNumber > 0 ? QString::number(t.discNumber) : QString());
    setOrErase("DISCSUBTITLE", t.discSubtitle);
    if (t.discSubtitle.trimmed().isEmpty()) {
        props.erase("SETSUBTITLE");
        props.erase("TSST");
    }
    setOrErase("MOOD", t.mood);
    setOrErase("BPM", t.bpm > 0 ? QString::number(t.bpm) : QString());
    setOrErase("GROUPING", t.grouping);
    setOrErase("COMMENT", t.comment);
    setOrErase("COMPILATION", t.isCompilation ? QString("1") : QString());

    // MusicBee-style multi-value Artist, Album Artist, Genre, Composer, Publisher & Album Type support
    auto setMultiValue = [&](const char* key, const QString& raw) {
        TagLib::StringList list;
        for (const QString& part : raw.split(';', Qt::SkipEmptyParts)) {
            const QString clean = part.trimmed();
            if (!clean.isEmpty()) list.append(TagLib::String(clean.toStdWString()));
        }
        if (list.isEmpty()) props.erase(key);
        else props.replace(key, list);
    };
    setMultiValue("ARTIST", t.artist);
    setMultiValue("ALBUMARTIST", t.albumArtist);
    props.erase("ALBUM ARTIST");
    setMultiValue("GENRE", t.genre);
    setMultiValue("COMPOSER", t.composer);
    setMultiValue("PUBLISHER", t.publisher);
    setMultiValue("RELEASETYPE", t.albumType);
    if (t.albumType.trimmed().isEmpty()) {
        props.erase("ALBUMTYPE");
        props.erase("MUSICBRAINZ_ALBUMTYPE");
    }

    ref.file()->setProperties(props);

    // Also sync basic single-value fields on the TagUnion (e.g. ID3v1/ID3v2/APEv2/Xiph) AFTER setProperties()
    TagLib::Tag* tag = ref.tag();
    tag->setTitle(TagLib::String(t.title.toStdWString()));
    tag->setAlbum(TagLib::String(t.album.toStdWString()));
    tag->setYear(static_cast<unsigned int>(qMax(0, t.year)));
    tag->setTrack(static_cast<unsigned int>(qMax(0, t.trackNumber)));

    return ref.save();
}

QString readDiscSubtitleFromFile(const QString& path) {
    if (path.isEmpty() || path.startsWith("cue://")) return {};
    TagLib::FileRef ref(QFile::encodeName(path).constData(), false);
    if (ref.isNull() || !ref.file()) return {};
    const TagLib::PropertyMap props = ref.file()->properties();
    for (const char* key : {"DISCSUBTITLE", "SETSUBTITLE", "TSST", "SUBTITLE", "TIT3"}) {
        if (props.contains(key) && !props[key].isEmpty()) {
            const QString val = QString::fromStdWString(props[key].front().toWString()).trimmed();
            if (!val.isEmpty()) return val;
        }
    }
    return {};
}

namespace {

template <typename Getter>
bool allSameValue(const QVector<Track>& tracks, Getter getter) {
    if (tracks.isEmpty()) return true;
    const auto first = getter(tracks.first());
    for (int i = 1; i < tracks.size(); ++i) {
        if (getter(tracks[i]) != first) return false;
    }
    return true;
}

} // namespace

TagEditorDialog::TagEditorDialog(const QVector<Track>& tracks,
                                 Database* db,
                                 ArtCache* artCache,
                                 const QString& artCacheDir,
                                 QWidget* parent)
    : QDialog(parent),
      m_tracks(tracks),
      m_db(db),
      m_artCache(artCache),
      m_artCacheDir(artCacheDir),
      m_batch(tracks.size() > 1) {

    // Hydrate any missing disc subtitles live from file tags so they're visible in the editor
    for (Track& t : m_tracks) {
        if (t.discSubtitle.trimmed().isEmpty()) {
            t.discSubtitle = readDiscSubtitleFromFile(t.path);
        }
    }

    setWindowTitle(m_batch ? QString("Tag Editor — %1 Tracks").arg(m_tracks.size()) : "Tag Editor");
    resize(m_batch ? 1140 : 720, m_batch ? 740 : 600);
    setMinimumSize(640, 520);

    auto* root = new QVBoxLayout(this);
    root->setSpacing(10);

    auto* headerLbl = new QLabel(this);
    headerLbl->setStyleSheet("color: #9ba1b4; font-size: 11px;");
    headerLbl->setWordWrap(true);
    if (m_batch) {
        headerLbl->setText(
            QString("Editing %1 tracks. Edit individual tracks directly in the table below, "
                    "or edit album-wide fields above and click \"Apply Checked to All Tracks ↓\".")
                .arg(m_tracks.size()));
    } else if (!m_tracks.isEmpty()) {
        headerLbl->setText(m_tracks.first().path);
    }
    root->addWidget(headerLbl);

    auto* splitter = new QSplitter(Qt::Vertical, this);

    // ── Top Pane: Cover Art + Album / Batch Tag Form ──
    auto* topPane = new QWidget(splitter);
    auto* bodyRow = new QHBoxLayout(topPane);
    bodyRow->setContentsMargins(0, 0, 0, 0);
    bodyRow->setSpacing(16);

    // Left: Cover Art
    auto* artCol = new QVBoxLayout();
    artCol->setAlignment(Qt::AlignTop | Qt::AlignHCenter);
    m_artPreview = new QLabel(topPane);
    m_artPreview->setFixedSize(160, 160);
    m_artPreview->setAlignment(Qt::AlignCenter);
    m_artPreview->setStyleSheet("background: #16171d; border: 1px solid #2e3240; border-radius: 6px;");

    QString initialArtHash;
    if (!m_tracks.isEmpty()) {
        initialArtHash = m_tracks.first().artHash;
        if (m_batch && !allSameValue(m_tracks, [](const Track& t) { return t.artHash; })) {
            initialArtHash.clear();
        }
    }
    if (m_artCache && !initialArtHash.isEmpty()) {
        m_artPreview->setPixmap(m_artCache->getFullArtwork(initialArtHash, 160));
    } else {
        m_artPreview->setText(m_batch ? "Mixed / No Art" : "No Cover Art");
    }

    m_artStatusLabel = new QLabel(m_batch ? "Cover: unchanged" : "Embedded / Cached Art", topPane);
    m_artStatusLabel->setStyleSheet("color: #8c92a4; font-size: 11px;");
    m_artStatusLabel->setAlignment(Qt::AlignCenter);

    auto* chooseArtBtn = new QPushButton("Change Cover...", topPane);
    auto* removeArtBtn = new QPushButton("Remove Cover", topPane);
    connect(chooseArtBtn, &QPushButton::clicked, this, &TagEditorDialog::onChooseCover);
    connect(removeArtBtn, &QPushButton::clicked, this, &TagEditorDialog::onRemoveCover);

    artCol->addWidget(m_artPreview);
    artCol->addWidget(m_artStatusLabel);
    artCol->addWidget(chooseArtBtn);
    artCol->addWidget(removeArtBtn);
    artCol->addStretch();
    bodyRow->addLayout(artCol);

    // Right: Compact 2-column Tag Fields Grid
    auto* grid = new QGridLayout();
    grid->setHorizontalSpacing(10);
    grid->setVerticalSpacing(6);

    int rowIdx = 0;
    auto addFieldRow = [&](const QString& label, QCheckBox*& chk, QWidget* editor, bool checkedByDefault) {
        chk = new QCheckBox(label, topPane);
        chk->setChecked(checkedByDefault);
        if (!m_batch) {
            chk->setChecked(true);
            chk->setEnabled(false);
        }
        const int r = rowIdx / 2;
        const int colBase = (rowIdx % 2) * 2;
        grid->addWidget(chk, r, colBase);
        grid->addWidget(editor, r, colBase + 1);
        ++rowIdx;
    };

    const Track first = m_tracks.isEmpty() ? Track{} : m_tracks.first();

    // Title
    const bool sameTitle = allSameValue(m_tracks, [](const Track& t) { return t.title; });
    m_editTitle = new QLineEdit(sameTitle ? first.title : QString(), topPane);
    if (!sameTitle) m_editTitle->setPlaceholderText("<keep per-track>");
    addFieldRow("Title", m_chkTitle, m_editTitle, sameTitle && !m_batch);
    connect(m_editTitle, &QLineEdit::textEdited, this, [this]() { m_chkTitle->setChecked(true); });

    // Artist
    const bool sameArtist = allSameValue(m_tracks, [](const Track& t) { return t.artist; });
    m_editArtist = new QLineEdit(sameArtist ? first.artist : QString(), topPane);
    if (!sameArtist) m_editArtist->setPlaceholderText("<keep per-track>");
    addFieldRow("Artist", m_chkArtist, m_editArtist, sameArtist);
    connect(m_editArtist, &QLineEdit::textEdited, this, [this]() { m_chkArtist->setChecked(true); });

    // Album Artist
    const bool sameAlbArtist = allSameValue(m_tracks, [](const Track& t) { return t.albumArtist; });
    m_editAlbumArtist = new QLineEdit(sameAlbArtist ? first.albumArtist : QString(), topPane);
    if (!sameAlbArtist) m_editAlbumArtist->setPlaceholderText("<keep per-track>");
    addFieldRow("Album Artist", m_chkAlbumArtist, m_editAlbumArtist, sameAlbArtist);
    connect(m_editAlbumArtist, &QLineEdit::textEdited, this, [this]() { m_chkAlbumArtist->setChecked(true); });

    // Album
    const bool sameAlbum = allSameValue(m_tracks, [](const Track& t) { return t.album; });
    m_editAlbum = new QLineEdit(sameAlbum ? first.album : QString(), topPane);
    if (!sameAlbum) m_editAlbum->setPlaceholderText("<keep per-track>");
    addFieldRow("Album", m_chkAlbum, m_editAlbum, sameAlbum);
    connect(m_editAlbum, &QLineEdit::textEdited, this, [this]() { m_chkAlbum->setChecked(true); });

    // Genre
    const bool sameGenre = allSameValue(m_tracks, [](const Track& t) { return t.genre; });
    m_editGenre = new QLineEdit(sameGenre ? first.genre : QString(), topPane);
    m_editGenre->setPlaceholderText("e.g. Rock; Classic Rock; 80s (separate with ;)");
    m_editGenre->setToolTip("Separate multiple genres with semicolons (;) — saved as true multi-value GENRE tags");
    if (!sameGenre) m_editGenre->setPlaceholderText("<keep per-track>");
    addFieldRow("Genre", m_chkGenre, m_editGenre, sameGenre);
    connect(m_editGenre, &QLineEdit::textEdited, this, [this]() { m_chkGenre->setChecked(true); });

    // Year
    const bool sameYear = allSameValue(m_tracks, [](const Track& t) { return t.year; });
    m_spinYear = new QSpinBox(topPane);
    m_spinYear->setRange(0, 2100);
    m_spinYear->setSpecialValueText("Unset");
    m_spinYear->setValue(sameYear ? first.year : 0);
    addFieldRow("Year", m_chkYear, m_spinYear, sameYear);
    connect(m_spinYear, QOverload<int>::of(&QSpinBox::valueChanged), this, [this]() { m_chkYear->setChecked(true); });

    // Track #
    const bool sameTrack = allSameValue(m_tracks, [](const Track& t) { return t.trackNumber; });
    m_spinTrack = new QSpinBox(topPane);
    m_spinTrack->setRange(0, 999);
    m_spinTrack->setSpecialValueText("Unset");
    m_spinTrack->setValue(sameTrack ? first.trackNumber : 0);
    addFieldRow("Track #", m_chkTrack, m_spinTrack, sameTrack && !m_batch);
    connect(m_spinTrack, QOverload<int>::of(&QSpinBox::valueChanged), this, [this]() { m_chkTrack->setChecked(true); });

    // Disc #
    const bool sameDisc = allSameValue(m_tracks, [](const Track& t) { return t.discNumber; });
    m_spinDisc = new QSpinBox(topPane);
    m_spinDisc->setRange(1, 99);
    m_spinDisc->setValue(sameDisc ? qMax(1, first.discNumber) : 1);
    addFieldRow("Disc #", m_chkDisc, m_spinDisc, sameDisc);
    connect(m_spinDisc, QOverload<int>::of(&QSpinBox::valueChanged), this, [this]() { m_chkDisc->setChecked(true); });

    // Disc Subtitle
    const bool sameDiscSub = allSameValue(m_tracks, [](const Track& t) { return t.discSubtitle; });
    m_editDiscSubtitle = new QLineEdit(sameDiscSub ? first.discSubtitle : QString(), topPane);
    m_editDiscSubtitle->setPlaceholderText(sameDiscSub ? "e.g. Scores, Songs 1927-1953" : "<keep per-track>");
    addFieldRow("Disc Subtitle", m_chkDiscSubtitle, m_editDiscSubtitle, sameDiscSub);
    connect(m_editDiscSubtitle, &QLineEdit::textEdited, this, [this]() { m_chkDiscSubtitle->setChecked(true); });

    // Album Type
    const bool sameType = allSameValue(m_tracks, [](const Track& t) { return t.albumType; });
    m_comboAlbumType = new QComboBox(topPane);
    m_comboAlbumType->setEditable(true);
    QStringList types = {
        "", "Studio", "Live", "EP", "Single", "Compilation", "Box Set", "Bootleg",
        "Soundtrack", "Singles Chart", "Greatest Hits", "Remix", "Mixtape",
        "DJ-Mix", "Demo", "Broadcast", "Spoken Word", "Audiobook"
    };
    if (m_db) {
        for (const QString& t : m_db->distinctAlbumTypes()) {
            if (!types.contains(t, Qt::CaseInsensitive)) types.append(t);
        }
    }
    m_comboAlbumType->addItems(types);
    m_comboAlbumType->setCurrentText(sameType ? first.albumType : QString());
    addFieldRow("Album Type", m_chkAlbumType, m_comboAlbumType, sameType);
    connect(m_comboAlbumType, &QComboBox::editTextChanged, this, [this]() { m_chkAlbumType->setChecked(true); });

    // Mood
    const bool sameMood = allSameValue(m_tracks, [](const Track& t) { return t.mood; });
    m_editMood = new QLineEdit(sameMood ? first.mood : QString(), topPane);
    if (!sameMood) m_editMood->setPlaceholderText("<keep per-track>");
    addFieldRow("Mood", m_chkMood, m_editMood, sameMood);
    connect(m_editMood, &QLineEdit::textEdited, this, [this]() { m_chkMood->setChecked(true); });

    // BPM
    const bool sameBpm = allSameValue(m_tracks, [](const Track& t) { return t.bpm; });
    m_spinBpm = new QSpinBox(topPane);
    m_spinBpm->setRange(0, 400);
    m_spinBpm->setSpecialValueText("Unset");
    m_spinBpm->setValue(sameBpm ? first.bpm : 0);
    addFieldRow("BPM", m_chkBpm, m_spinBpm, sameBpm);
    connect(m_spinBpm, QOverload<int>::of(&QSpinBox::valueChanged), this, [this]() { m_chkBpm->setChecked(true); });

    // Compilation
    const bool sameComp = allSameValue(m_tracks, [](const Track& t) { return t.isCompilation; });
    m_editCompilation = new QCheckBox("Part of a compilation (Various Artists)", topPane);
    m_editCompilation->setChecked(sameComp ? first.isCompilation : false);
    addFieldRow("Compilation", m_chkCompilation, m_editCompilation, sameComp);
    connect(m_editCompilation, &QCheckBox::toggled, this, [this]() { m_chkCompilation->setChecked(true); });

    grid->setColumnStretch(1, 1);
    grid->setColumnStretch(3, 1);
    bodyRow->addLayout(grid, 1);
    splitter->addWidget(topPane);

    // ── Bottom Pane: Full Per-Track Editable Table (always shown for albums / multi-track) ──
    if (m_batch) {
        auto* bottomPane = new QWidget(splitter);
        auto* botLay = new QVBoxLayout(bottomPane);
        botLay->setContentsMargins(0, 4, 0, 0);
        botLay->setSpacing(6);

        auto* toolBar = new QHBoxLayout();
        toolBar->setSpacing(6);

        auto* applyBtn = new QPushButton("Apply Checked to All Tracks ↓", bottomPane);
        applyBtn->setStyleSheet("QPushButton { background: #f5a623; color: #121318; font-weight: 700; padding: 4px 10px; border-radius: 4px; }"
                                "QPushButton:hover { background: #ffc04d; }");
        connect(applyBtn, &QPushButton::clicked, this, &TagEditorDialog::onApplyBatchToTable);

        auto* autoNumBtn = new QPushButton("Auto-Number (01..N per Disc)", bottomPane);
        connect(autoNumBtn, &QPushButton::clicked, this, &TagEditorDialog::onAutoNumberTracks);

        auto* titleCaseBtn = new QPushButton("Title Case Titles", bottomPane);
        connect(titleCaseBtn, &QPushButton::clicked, this, &TagEditorDialog::onTitleCaseTitles);

        auto* guessBtn = new QPushButton("Guess Title from Filename", bottomPane);
        connect(guessBtn, &QPushButton::clicked, this, &TagEditorDialog::onGuessFromFilename);

        toolBar->addWidget(applyBtn);
        toolBar->addWidget(autoNumBtn);
        toolBar->addWidget(titleCaseBtn);
        toolBar->addWidget(guessBtn);
        toolBar->addStretch();
        botLay->addLayout(toolBar);

        m_trackTable = new QTableWidget(bottomPane);
        m_trackTable->setColumnCount(19);
        m_trackTable->setHorizontalHeaderLabels({
            "Disc", "#", "Title", "Artist", "Album", "Album Artist",
            "Genre", "Year", "Disc Subtitle", "Album Type", "Mood", "BPM",
            "Composer", "Publisher", "Grouping", "Comment", "Start (s)", "Stop (s)", "Filename"
        });
        m_trackTable->setAlternatingRowColors(true);
        m_trackTable->setSelectionBehavior(QAbstractItemView::SelectRows);
        m_trackTable->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed | QAbstractItemView::AnyKeyPressed);
        m_trackTable->verticalHeader()->setDefaultSectionSize(24);
        m_trackTable->verticalHeader()->setVisible(false);
        m_trackTable->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
        m_trackTable->setColumnWidth(0, 44);
        m_trackTable->setColumnWidth(1, 44);
        m_trackTable->setColumnWidth(2, 210);
        m_trackTable->setColumnWidth(3, 145);
        m_trackTable->setColumnWidth(4, 165);
        m_trackTable->setColumnWidth(5, 130);
        m_trackTable->setColumnWidth(6, 105);
        m_trackTable->setColumnWidth(7, 54);
        m_trackTable->setColumnWidth(8, 130);
        m_trackTable->setColumnWidth(9, 105);
        m_trackTable->setColumnWidth(10, 80);
        m_trackTable->setColumnWidth(11, 50);
        m_trackTable->setColumnWidth(12, 130);
        m_trackTable->setColumnWidth(13, 120);
        m_trackTable->setColumnWidth(14, 110);
        m_trackTable->setColumnWidth(15, 140);
        m_trackTable->setColumnWidth(16, 62);
        m_trackTable->setColumnWidth(17, 62);
        m_trackTable->setColumnWidth(18, 175);

        populateTrackTable();
        botLay->addWidget(m_trackTable, 1);
        splitter->addWidget(bottomPane);
        splitter->setStretchFactor(0, 0);
        splitter->setStretchFactor(1, 1);
    }

    // Live-sync top-pane edits straight into the track table (selected rows, or all rows if none selected)
    auto applyFieldLive = [this](int col, const QString& val) {
        if (!m_batch || !m_trackTable) return;
        QList<int> rows;
        if (m_trackTable->selectionModel()) {
            const auto selRows = m_trackTable->selectionModel()->selectedRows();
            for (const auto& idx : selRows) rows.append(idx.row());
        }
        if (rows.isEmpty()) {
            for (int r = 0; r < m_trackTable->rowCount(); ++r) rows.append(r);
        }
        for (int r : rows) {
            if (auto* it = m_trackTable->item(r, col)) {
                it->setText(val);
            } else {
                m_trackTable->setItem(r, col, new QTableWidgetItem(val));
            }
        }
    };

    if (m_batch) {
        connect(m_spinDisc, QOverload<int>::of(&QSpinBox::valueChanged), this, [applyFieldLive](int v) {
            applyFieldLive(0, QString::number(qMax(1, v)));
        });
        connect(m_spinTrack, QOverload<int>::of(&QSpinBox::valueChanged), this, [applyFieldLive](int v) {
            applyFieldLive(1, v > 0 ? QString::number(v) : QString());
        });
        connect(m_editTitle, &QLineEdit::textEdited, this, [applyFieldLive](const QString& s) {
            applyFieldLive(2, s.trimmed());
        });
        connect(m_editArtist, &QLineEdit::textEdited, this, [applyFieldLive](const QString& s) {
            applyFieldLive(3, s.trimmed());
        });
        connect(m_editAlbum, &QLineEdit::textEdited, this, [applyFieldLive](const QString& s) {
            applyFieldLive(4, s.trimmed());
        });
        connect(m_editAlbumArtist, &QLineEdit::textEdited, this, [applyFieldLive](const QString& s) {
            applyFieldLive(5, s.trimmed());
        });
        connect(m_editGenre, &QLineEdit::textEdited, this, [applyFieldLive](const QString& s) {
            applyFieldLive(6, s.trimmed());
        });
        connect(m_spinYear, QOverload<int>::of(&QSpinBox::valueChanged), this, [applyFieldLive](int v) {
            applyFieldLive(7, v > 0 ? QString::number(v) : QString());
        });
        connect(m_editDiscSubtitle, &QLineEdit::textEdited, this, [applyFieldLive](const QString& s) {
            applyFieldLive(8, s.trimmed());
        });
        connect(m_comboAlbumType, &QComboBox::editTextChanged, this, [applyFieldLive](const QString& s) {
            applyFieldLive(9, s.trimmed());
        });
        connect(m_editMood, &QLineEdit::textEdited, this, [applyFieldLive](const QString& s) {
            applyFieldLive(10, s.trimmed());
        });
        connect(m_spinBpm, QOverload<int>::of(&QSpinBox::valueChanged), this, [applyFieldLive](int v) {
            applyFieldLive(11, v > 0 ? QString::number(v) : QString());
        });
    }

    root->addWidget(splitter, 1);

    auto* bottomRow = new QHBoxLayout();
    auto* inspectorBtn = new QPushButton("Tag Inspector (Raw Frames)...", this);
    inspectorBtn->setEnabled(!m_tracks.isEmpty() && !m_tracks.first().path.startsWith("cue://"));
    inspectorBtn->setToolTip("View, add, edit, or delete every raw metadata tag frame in the selected audio file");
    connect(inspectorBtn, &QPushButton::clicked, this, [this]() {
        if (m_tracks.isEmpty()) return;
        int idx = 0;
        if (m_trackTable && m_trackTable->currentRow() >= 0 && m_trackTable->currentRow() < m_tracks.size()) {
            idx = m_trackTable->currentRow();
        }
        TagInspectorDialog dlg(m_tracks[idx].path, this);
        dlg.exec();
    });

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &TagEditorDialog::onSave);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    bottomRow->addWidget(inspectorBtn);
    bottomRow->addStretch();
    bottomRow->addWidget(buttons);
    root->addLayout(bottomRow);
}

void TagEditorDialog::populateTrackTable() {
    if (!m_trackTable) return;
    m_trackTable->setRowCount(m_tracks.size());
    for (int i = 0; i < m_tracks.size(); ++i) {
        const Track& t = m_tracks[i];
        m_trackTable->setItem(i, 0, new QTableWidgetItem(QString::number(qMax(1, t.discNumber))));
        m_trackTable->setItem(i, 1, new QTableWidgetItem(t.trackNumber > 0 ? QString::number(t.trackNumber) : QString()));
        m_trackTable->setItem(i, 2, new QTableWidgetItem(t.title));
        m_trackTable->setItem(i, 3, new QTableWidgetItem(t.artist));
        m_trackTable->setItem(i, 4, new QTableWidgetItem(t.album));
        m_trackTable->setItem(i, 5, new QTableWidgetItem(t.albumArtist));
        m_trackTable->setItem(i, 6, new QTableWidgetItem(t.genre));
        m_trackTable->setItem(i, 7, new QTableWidgetItem(t.year > 0 ? QString::number(t.year) : QString()));
        m_trackTable->setItem(i, 8, new QTableWidgetItem(t.discSubtitle));
        m_trackTable->setItem(i, 9, new QTableWidgetItem(t.albumType));
        m_trackTable->setItem(i, 10, new QTableWidgetItem(t.mood));
        m_trackTable->setItem(i, 11, new QTableWidgetItem(t.bpm > 0 ? QString::number(t.bpm) : QString()));
        m_trackTable->setItem(i, 12, new QTableWidgetItem(t.composer));
        m_trackTable->setItem(i, 13, new QTableWidgetItem(t.publisher));
        m_trackTable->setItem(i, 14, new QTableWidgetItem(t.grouping));
        m_trackTable->setItem(i, 15, new QTableWidgetItem(t.comment));
        m_trackTable->setItem(i, 16, new QTableWidgetItem(t.startTimeSec > 0.0 ? QString::number(t.startTimeSec, 'f', 1) : QString()));
        m_trackTable->setItem(i, 17, new QTableWidgetItem(t.stopTimeSec > 0.0 ? QString::number(t.stopTimeSec, 'f', 1) : QString()));

        auto* fnItem = new QTableWidgetItem(QFileInfo(t.path).fileName());
        fnItem->setFlags(fnItem->flags() & ~Qt::ItemIsEditable);
        fnItem->setForeground(QColor("#8c92a4"));
        fnItem->setToolTip(t.path);
        m_trackTable->setItem(i, 18, fnItem);
    }
}

void TagEditorDialog::syncTableToTracks() {
    if (!m_trackTable) return;
    auto cellText = [&](int r, int c) -> QString {
        if (auto* it = m_trackTable->item(r, c)) return it->text().trimmed();
        return {};
    };
    const int n = qMin(m_tracks.size(), m_trackTable->rowCount());
    for (int i = 0; i < n; ++i) {
        Track& t = m_tracks[i];
        const int disc = cellText(i, 0).toInt();
        t.discNumber = disc > 0 ? disc : 1;
        t.trackNumber = qMax(0, cellText(i, 1).toInt());
        t.title = cellText(i, 2);
        t.artist = cellText(i, 3);
        t.album = cellText(i, 4);
        t.albumArtist = cellText(i, 5);
        t.genre = cellText(i, 6);
        t.year = qMax(0, cellText(i, 7).toInt());
        t.discSubtitle = cellText(i, 8);
        t.albumType = cellText(i, 9);
        t.mood = cellText(i, 10);
        t.bpm = qMax(0, cellText(i, 11).toInt());
        t.composer = cellText(i, 12);
        t.publisher = cellText(i, 13);
        t.grouping = cellText(i, 14);
        t.comment = cellText(i, 15);
        t.startTimeSec = qMax(0.0, cellText(i, 16).toDouble());
        t.stopTimeSec = qMax(0.0, cellText(i, 17).toDouble());
    }
}

void TagEditorDialog::onApplyBatchToTable() {
    if (!m_trackTable) return;
    syncTableToTracks();
    for (Track& t : m_tracks) {
        if (m_chkTitle->isChecked()) t.title = m_editTitle->text().trimmed();
        if (m_chkArtist->isChecked()) t.artist = m_editArtist->text().trimmed();
        if (m_chkAlbumArtist->isChecked()) t.albumArtist = m_editAlbumArtist->text().trimmed();
        if (m_chkAlbum->isChecked()) t.album = m_editAlbum->text().trimmed();
        if (m_chkGenre->isChecked()) t.genre = m_editGenre->text().trimmed();
        if (m_chkYear->isChecked()) t.year = m_spinYear->value();
        if (m_chkTrack->isChecked()) t.trackNumber = m_spinTrack->value();
        if (m_chkDisc->isChecked()) t.discNumber = m_spinDisc->value();
        if (m_chkDiscSubtitle->isChecked()) t.discSubtitle = m_editDiscSubtitle->text().trimmed();
        if (m_chkAlbumType->isChecked()) t.albumType = m_comboAlbumType->currentText().trimmed();
        if (m_chkMood->isChecked()) t.mood = m_editMood->text().trimmed();
        if (m_chkBpm->isChecked()) t.bpm = m_spinBpm->value();
        if (m_chkCompilation->isChecked()) t.isCompilation = m_editCompilation->isChecked();
    }
    populateTrackTable();
}

void TagEditorDialog::onAutoNumberTracks() {
    if (!m_trackTable) return;
    syncTableToTracks();
    QHash<int, int> discCounter;
    for (Track& t : m_tracks) {
        const int d = qMax(1, t.discNumber);
        t.trackNumber = ++discCounter[d];
    }
    populateTrackTable();
}

void TagEditorDialog::onTitleCaseTitles() {
    if (!m_trackTable) return;
    syncTableToTracks();
    for (Track& t : m_tracks) {
        QStringList words = t.title.split(' ', Qt::KeepEmptyParts);
        for (QString& w : words) {
            if (!w.isEmpty()) {
                w = w.left(1).toUpper() + w.mid(1).toLower();
            }
        }
        t.title = words.join(' ');
    }
    populateTrackTable();
}

void TagEditorDialog::onGuessFromFilename() {
    if (!m_trackTable) return;
    syncTableToTracks();
    static const QRegularExpression leadNumRe(R"(^\s*(\d{1,3})\s*[-._)]\s*(.+)$)");
    for (Track& t : m_tracks) {
        QString base = QFileInfo(t.path).completeBaseName();
        base.replace('_', ' ');
        const auto m = leadNumRe.match(base);
        if (m.hasMatch()) {
            if (t.trackNumber <= 0) t.trackNumber = m.captured(1).toInt();
            t.title = m.captured(2).trimmed();
        } else if (!base.trimmed().isEmpty()) {
            t.title = base.trimmed();
        }
    }
    populateTrackTable();
}

void TagEditorDialog::onChooseCover() {
    const QString file = QFileDialog::getOpenFileName(
        this, "Select Cover Art", QString(), "Images (*.png *.jpg *.jpeg *.webp)");
    if (file.isEmpty()) return;

    QFile f(file);
    if (!f.open(QIODevice::ReadOnly)) {
        QMessageBox::warning(this, "Cover Art", "Could not read the selected image file.");
        return;
    }

    const QByteArray bytes = f.readAll();
    QImage img;
    if (!img.loadFromData(bytes)) {
        QMessageBox::warning(this, "Cover Art", "The selected file is not a valid image.");
        return;
    }

    m_newArtBytes = bytes;
    const QString ext = QFileInfo(file).suffix().toLower();
    m_newArtMime = (ext == "png") ? "image/png" : "image/jpeg";
    m_artAction = ArtAction::Replace;

    m_artPreview->setPixmap(QPixmap::fromImage(img.scaled(160, 160, Qt::KeepAspectRatio, Qt::SmoothTransformation)));
    m_artStatusLabel->setText("New cover pending save");
}

void TagEditorDialog::onRemoveCover() {
    m_newArtBytes.clear();
    m_newArtMime.clear();
    m_artAction = ArtAction::Remove;
    m_artPreview->setPixmap(QPixmap());
    m_artPreview->setText("Cover Removed");
    m_artStatusLabel->setText("Cover will be removed");
}

void TagEditorDialog::onSave() {
    QString newArtHash;
    if (m_artAction == ArtAction::Replace) {
        newArtHash = saveArtBytesToCache(m_newArtBytes, m_artCacheDir);
    }

    if (m_batch && m_trackTable) {
        syncTableToTracks();
        if (m_chkCompilation->isChecked()) {
            for (Track& t : m_tracks) t.isCompilation = m_editCompilation->isChecked();
        }
    } else {
        for (Track& t : m_tracks) {
            if (m_chkTitle->isChecked()) t.title = m_editTitle->text().trimmed();
            if (m_chkArtist->isChecked()) t.artist = m_editArtist->text().trimmed();
            if (m_chkAlbumArtist->isChecked()) t.albumArtist = m_editAlbumArtist->text().trimmed();
            if (m_chkAlbum->isChecked()) t.album = m_editAlbum->text().trimmed();
            if (m_chkGenre->isChecked()) t.genre = m_editGenre->text().trimmed();
            if (m_chkYear->isChecked()) t.year = m_spinYear->value();
            if (m_chkTrack->isChecked()) t.trackNumber = m_spinTrack->value();
            if (m_chkDisc->isChecked()) t.discNumber = m_spinDisc->value();
            if (m_chkDiscSubtitle->isChecked()) t.discSubtitle = m_editDiscSubtitle->text().trimmed();
            if (m_chkAlbumType->isChecked()) t.albumType = m_comboAlbumType->currentText().trimmed();
            if (m_chkMood->isChecked()) t.mood = m_editMood->text().trimmed();
            if (m_chkBpm->isChecked()) t.bpm = m_spinBpm->value();
            if (m_chkCompilation->isChecked()) t.isCompilation = m_editCompilation->isChecked();
        }
    }

    QStringList failedFiles;
    for (Track& t : m_tracks) {
        if (m_artAction == ArtAction::Replace) {
            t.artHash = newArtHash;
        } else if (m_artAction == ArtAction::Remove) {
            t.artHash.clear();
        }

        if (!writeTrackTagsToFile(t)) {
            failedFiles.append(QFileInfo(t.path).fileName());
        } else if (m_artAction != ArtAction::Keep) {
            writeEmbeddedCoverArt(t.path, m_artAction == ArtAction::Remove, m_newArtBytes, m_newArtMime);
        }
    }

    if (m_db) {
        m_db->updateTracksTags(m_tracks);
    }

    if (!failedFiles.isEmpty()) {
        QMessageBox::warning(
            this, "Tag Editor",
            QString("Some files could not be written to disk (read-only or unsupported format):\n%1")
                .arg(failedFiles.join(", ")));
    }

    m_saved = true;
    accept();
}

} // namespace honeycomb
