#include "ui/PlaylistMixerDialog.h"

#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QMessageBox>
#include <QPushButton>
#include <QRandomGenerator>
#include <QScrollArea>
#include <QSet>
#include <QUuid>
#include <algorithm>

namespace honeycomb {

PlaylistMixerDialog::PlaylistMixerDialog(Database* db,
                                         const QVector<Collection>& collections,
                                         const QVector<Database::Playlist>& playlists,
                                         QWidget* parent)
    : QDialog(parent), m_db(db), m_collections(collections), m_playlists(playlists) {
    setWindowTitle("Playlist Mixer");
    resize(660, 560);

    // Populate source options (Collections, Smart Playlists, Static Playlists, Genres, Decades)
    for (const auto& c : m_collections) {
        const QString prefix = c.isSystem ? "[Library] " : (c.isSmartPlaylist ? "[Smart] " : "[Collection] ");
        m_options.append({prefix + c.name, "collection", c.id});
    }
    for (const auto& pl : m_playlists) {
        m_options.append({QString("[Playlist] %1 (%2)").arg(pl.name).arg(pl.trackCount), "playlist", pl.id});
    }
    if (m_db) {
        const QStringList genres = m_db->distinctValuesForField(FilterField::Genre);
        for (const QString& g : genres) {
            if (!g.trimmed().isEmpty()) {
                m_options.append({"[Genre] " + g, "genre", g});
            }
        }
        for (int dec : {1950, 1960, 1970, 1980, 1990, 2000, 2010, 2020}) {
            m_options.append({QString("[Decade] %1s").arg(dec), "decade", QString::number(dec)});
        }
    }

    auto* root = new QVBoxLayout(this);

    auto* intro = new QLabel("Blend multiple collections, playlists, genres, or decades using percentage weights:", this);
    intro->setWordWrap(true);
    intro->setStyleSheet("color: #9aa0b0;");
    root->addWidget(intro);

    // ── Sources Box ────────────────────────────────────────────────────────
    auto* srcGroup = new QGroupBox("Mix Sources & Weights", this);
    auto* srcLayout = new QVBoxLayout(srcGroup);

    auto* scroll = new QScrollArea(srcGroup);
    scroll->setWidgetResizable(true);
    auto* inner = new QWidget(scroll);
    m_rowsLayout = new QVBoxLayout(inner);
    m_rowsLayout->setAlignment(Qt::AlignTop);
    scroll->setWidget(inner);
    srcLayout->addWidget(scroll, 1);

    auto* addRowBar = new QHBoxLayout();
    auto* addSrcBtn = new QPushButton("+ Add Source", srcGroup);
    m_weightSummaryLabel = new QLabel("Total Weight: 100%", srcGroup);
    m_weightSummaryLabel->setStyleSheet("font-weight: 600; color: #f5a623;");
    addRowBar->addWidget(addSrcBtn);
    addRowBar->addStretch();
    addRowBar->addWidget(m_weightSummaryLabel);
    srcLayout->addLayout(addRowBar);
    root->addWidget(srcGroup, 1);

    // ── Mix Rules ──────────────────────────────────────────────────────────
    auto* rulesGroup = new QGroupBox("Mix Options & Variety", this);
    auto* rulesForm = new QFormLayout(rulesGroup);

    m_targetCountSpin = new QSpinBox(rulesGroup);
    m_targetCountSpin->setRange(5, 500);
    m_targetCountSpin->setValue(40);
    m_targetCountSpin->setSuffix(" tracks");
    rulesForm->addRow("Target Length:", m_targetCountSpin);

    m_artistGapSpin = new QSpinBox(rulesGroup);
    m_artistGapSpin->setRange(0, 20);
    m_artistGapSpin->setValue(3);
    m_artistGapSpin->setSuffix(" tracks apart");
    rulesForm->addRow("Artist Separation:", m_artistGapSpin);

    m_excludeLowRatedCheck = new QCheckBox("Exclude low-rated tracks (< 2.5 ★)", rulesGroup);
    m_excludeLowRatedCheck->setChecked(true);
    rulesForm->addRow("", m_excludeLowRatedCheck);

    m_preferUnplayedCheck = new QCheckBox("Prefer unplayed / least-played tracks", rulesGroup);
    m_preferUnplayedCheck->setChecked(false);
    rulesForm->addRow("", m_preferUnplayedCheck);
    root->addWidget(rulesGroup);

    // ── Action Buttons ─────────────────────────────────────────────────────
    auto* btnRow = new QHBoxLayout();
    auto* playBtn = new QPushButton("▶ Generate & Play Now", this);
    playBtn->setStyleSheet("font-weight: 700; padding: 6px 14px;");
    auto* saveBtn = new QPushButton("Save as Playlist...", this);
    auto* closeBtn = new QPushButton("Cancel", this);
    btnRow->addWidget(playBtn);
    btnRow->addWidget(saveBtn);
    btnRow->addStretch();
    btnRow->addWidget(closeBtn);
    root->addLayout(btnRow);

    connect(addSrcBtn, &QPushButton::clicked, this, [this]() {
        addSourceRow(qMin(m_rows.size(), qMax(0, static_cast<int>(m_options.size()) - 1)), 25);
    });
    connect(playBtn, &QPushButton::clicked, this, [this]() {
        m_generated = buildMix();
        if (m_generated.isEmpty()) {
            QMessageBox::information(this, "Empty Mix", "No tracks matched the selected sources and rules.");
            return;
        }
        m_playNow = true;
        accept();
    });
    connect(saveBtn, &QPushButton::clicked, this, [this]() {
        m_generated = buildMix();
        if (m_generated.isEmpty()) {
            QMessageBox::information(this, "Empty Mix", "No tracks matched the selected sources and rules.");
            return;
        }
        bool ok = false;
        const QString name = QInputDialog::getText(this, "Save Mix as Playlist", "Playlist name:", QLineEdit::Normal, "My Mix", &ok).trimmed();
        if (!ok || name.isEmpty() || !m_db) return;

        const QString id = "pl_" + QUuid::createUuid().toString(QUuid::WithoutBraces);
        if (m_db->createPlaylist(id, name)) {
            QStringList paths;
            paths.reserve(m_generated.size());
            for (const Track& t : m_generated) paths.append(t.path);
            m_db->addTracksToPlaylist(id, paths);
            m_savedPlaylistId = id;
            m_playNow = false;
            accept();
        }
    });
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::reject);

    // Seed two starter rows
    addSourceRow(0, 60);
    if (m_options.size() > 1) addSourceRow(1, 40);
    else addSourceRow(0, 40);
}

void PlaylistMixerDialog::addSourceRow(int defaultOptionIdx, int defaultWeight) {
    SourceRow row;
    row.container = new QWidget(this);
    auto* h = new QHBoxLayout(row.container);
    h->setContentsMargins(0, 2, 0, 2);

    row.sourceCombo = new QComboBox(row.container);
    for (int i = 0; i < m_options.size(); ++i) {
        row.sourceCombo->addItem(m_options[i].label, i);
    }
    if (defaultOptionIdx >= 0 && defaultOptionIdx < row.sourceCombo->count()) {
        row.sourceCombo->setCurrentIndex(defaultOptionIdx);
    }

    row.weightSpin = new QSpinBox(row.container);
    row.weightSpin->setRange(1, 100);
    row.weightSpin->setValue(defaultWeight);
    row.weightSpin->setSuffix(" %");
    row.weightSpin->setFixedWidth(78);

    auto* remBtn = new QPushButton("✕", row.container);
    remBtn->setFixedWidth(30);

    h->addWidget(row.sourceCombo, 1);
    h->addWidget(row.weightSpin);
    h->addWidget(remBtn);

    m_rowsLayout->addWidget(row.container);
    m_rows.append(row);

    connect(row.weightSpin, &QSpinBox::valueChanged, this, &PlaylistMixerDialog::updateTotalWeightLabel);
    connect(remBtn, &QPushButton::clicked, this, [this, cont = row.container]() {
        if (m_rows.size() <= 1) return;
        for (int i = 0; i < m_rows.size(); ++i) {
            if (m_rows[i].container == cont) {
                m_rows.removeAt(i);
                break;
            }
        }
        cont->deleteLater();
        updateTotalWeightLabel();
    });

    updateTotalWeightLabel();
}

void PlaylistMixerDialog::updateTotalWeightLabel() {
    int total = 0;
    for (const auto& r : m_rows) total += r.weightSpin->value();
    m_weightSummaryLabel->setText(QString("Total Weight: %1% (auto-normalized)").arg(total));
}

QVector<Track> PlaylistMixerDialog::fetchTracksForOption(const SourceOption& opt) const {
    if (!m_db) return {};
    if (opt.kind == "collection") {
        for (const auto& c : m_collections) {
            if (c.id == opt.key) {
                return m_db->queryTracks(c.rules, QString(), SortOrder::AlbumArtistYear);
            }
        }
    } else if (opt.kind == "playlist") {
        return m_db->queryPlaylistTracks(opt.key);
    } else if (opt.kind == "genre") {
        RuleGroup rg;
        rg.conditions.append({FilterField::Genre, FilterOp::Is, opt.key});
        return m_db->queryTracks(rg, QString(), SortOrder::AlbumArtistYear);
    } else if (opt.kind == "decade") {
        const int dec = opt.key.toInt();
        RuleGroup rg;
        rg.conditions.append({FilterField::Year, FilterOp::GreaterOrEqual, QString::number(dec)});
        rg.conditions.append({FilterField::Year, FilterOp::LessOrEqual, QString::number(dec + 9)});
        return m_db->queryTracks(rg, QString(), SortOrder::AlbumArtistYear);
    }
    return {};
}

QVector<Track> PlaylistMixerDialog::buildMix() {
    if (m_rows.isEmpty() || m_options.isEmpty()) return {};

    const int targetCount = m_targetCountSpin->value();
    const int artistGap = m_artistGapSpin->value();
    const bool exclLow = m_excludeLowRatedCheck->isChecked();
    const bool prefUnplayed = m_preferUnplayedCheck->isChecked();

    struct Bucket {
        QVector<Track> pool;
        int weight = 1;
        int cursor = 0;
    };

    QVector<Bucket> buckets;
    int totalWeight = 0;
    auto* rng = QRandomGenerator::global();

    for (const auto& r : m_rows) {
        const int optIdx = r.sourceCombo->currentData().toInt();
        if (optIdx < 0 || optIdx >= m_options.size()) continue;
        QVector<Track> raw = fetchTracksForOption(m_options[optIdx]);
        QVector<Track> filtered;
        for (const Track& t : raw) {
            if (exclLow && t.rating > 0 && t.rating < 5) continue; // < 2.5★ (5 half-stars)
            filtered.append(t);
        }
        if (filtered.isEmpty()) continue;

        std::shuffle(filtered.begin(), filtered.end(), *rng);
        if (prefUnplayed) {
            std::stable_sort(filtered.begin(), filtered.end(), [](const Track& a, const Track& b) {
                return a.playCount < b.playCount;
            });
        }
        Bucket b;
        b.pool = std::move(filtered);
        b.weight = r.weightSpin->value();
        totalWeight += b.weight;
        buckets.append(std::move(b));
    }

    if (buckets.isEmpty() || totalWeight <= 0) return {};

    QVector<Track> result;
    result.reserve(targetCount);
    QSet<QString> usedPaths;
    QStringList recentArtists;

    // Weighted round-robin selection with artist-separation enforcement
    int stallCount = 0;
    while (result.size() < targetCount && stallCount < buckets.size() * 4) {
        int roll = rng->bounded(totalWeight);
        int bIdx = 0;
        for (int i = 0; i < buckets.size(); ++i) {
            roll -= buckets[i].weight;
            if (roll < 0) { bIdx = i; break; }
        }

        Bucket& b = buckets[bIdx];
        bool picked = false;
        for (int pass = 0; pass < 2 && !picked; ++pass) {
            const bool relaxArtist = (pass == 1);
            for (int tries = 0; tries < b.pool.size(); ++tries) {
                const int idx = (b.cursor + tries) % b.pool.size();
                const Track& cand = b.pool[idx];
                if (usedPaths.contains(cand.path)) continue;
                const QString artKey = cand.artist.trimmed().toLower();
                if (!relaxArtist && artistGap > 0 && !artKey.isEmpty() && recentArtists.contains(artKey)) {
                    continue;
                }
                result.append(cand);
                usedPaths.insert(cand.path);
                if (!artKey.isEmpty()) {
                    recentArtists.append(artKey);
                    while (recentArtists.size() > artistGap) recentArtists.removeFirst();
                }
                b.cursor = (idx + 1) % b.pool.size();
                picked = true;
                break;
            }
        }
        if (picked) stallCount = 0;
        else ++stallCount;
    }

    return result;
}

} // namespace honeycomb
