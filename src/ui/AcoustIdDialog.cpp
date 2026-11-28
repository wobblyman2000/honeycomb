#include "AcoustIdDialog.h"
#include "TagEditorDialog.h"

#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QSettings>
#include <QStandardPaths>
#include <QUrlQuery>
#include <QVBoxLayout>

namespace honeycomb {

AcoustIdDialog::AcoustIdDialog(Database* db,
                               const QVector<Track>& tracks,
                               QWidget* parent)
    : QDialog(parent), m_db(db) {
    setWindowTitle("Identify Tracks via AcoustID Audio Fingerprint");
    resize(920, 560);
    m_nam = new QNetworkAccessManager(this);

    auto* root = new QVBoxLayout(this);
    root->setSpacing(8);

    auto* info = new QLabel(
        "Computes each track's Chromaprint acoustic fingerprint (via <b>fpcalc</b>) and looks up the "
        "matching song on <b>AcoustID / MusicBrainz</b> — even if existing tags are missing or wrong.",
        this);
    info->setWordWrap(true);
    root->addWidget(info);

    auto* keyRow = new QHBoxLayout();
    keyRow->addWidget(new QLabel("AcoustID API Key:", this));
    m_apiKeyEdit = new QLineEdit(this);
    m_apiKeyEdit->setPlaceholderText("Free key from acoustid.org/new-application (optional default included)");
    QSettings s("Honeycomb", "Honeycomb");
    m_apiKeyEdit->setText(s.value("acoustid/apiKey", "8XaBELgH").toString());
    keyRow->addWidget(m_apiKeyEdit, 1);
    root->addLayout(keyRow);

    m_table = new QTableWidget(this);
    m_table->setColumnCount(7);
    m_table->setHorizontalHeaderLabels({"Apply", "File", "Current", "Detected Title", "Detected Artist", "Detected Album", "Match"});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Interactive);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Interactive);
    m_table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(5, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(6, QHeaderView::ResizeToContents);
    root->addWidget(m_table, 1);

    m_progress = new QProgressBar(this);
    m_progress->setRange(0, qMax(1, tracks.size()));
    m_progress->setValue(0);
    root->addWidget(m_progress);

    m_statusLabel = new QLabel(this);
    root->addWidget(m_statusLabel);

    auto* btnRow = new QHBoxLayout();
    m_scanBtn = new QPushButton("Identify Tracks", this);
    m_stopBtn = new QPushButton("Stop", this);
    m_stopBtn->setEnabled(false);
    m_applyBtn = new QPushButton("Apply Checked Tags", this);
    m_applyBtn->setEnabled(false);
    auto* closeBtn = new QPushButton("Close", this);
    btnRow->addWidget(m_scanBtn);
    btnRow->addWidget(m_stopBtn);
    btnRow->addStretch(1);
    btnRow->addWidget(m_applyBtn);
    btnRow->addWidget(closeBtn);
    root->addLayout(btnRow);

    m_rows.reserve(tracks.size());
    m_table->setRowCount(tracks.size());
    for (int i = 0; i < tracks.size(); ++i) {
        MatchRow r;
        r.track = tracks[i];
        m_rows.append(r);

        auto* chk = new QTableWidgetItem();
        chk->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled);
        chk->setCheckState(Qt::Unchecked);
        m_table->setItem(i, 0, chk);
        m_table->setItem(i, 1, new QTableWidgetItem(QFileInfo(tracks[i].path).fileName()));
        m_table->setItem(i, 2, new QTableWidgetItem(QString("%1 — %2").arg(tracks[i].artist, tracks[i].title)));
        m_table->setItem(i, 3, new QTableWidgetItem(""));
        m_table->setItem(i, 4, new QTableWidgetItem(""));
        m_table->setItem(i, 5, new QTableWidgetItem(""));
        m_table->setItem(i, 6, new QTableWidgetItem("Pending"));
    }

    const QString fpcalc = QStandardPaths::findExecutable("fpcalc");
    if (fpcalc.isEmpty()) {
        m_statusLabel->setText("⚠ 'fpcalc' (Chromaprint) not found. Install with: sudo apt install libchromaprint-tools");
        m_scanBtn->setEnabled(false);
    } else {
        m_statusLabel->setText(QString("Ready to fingerprint %1 track(s) using %2.").arg(tracks.size()).arg(fpcalc));
    }

    connect(m_scanBtn, &QPushButton::clicked, this, &AcoustIdDialog::startScan);
    connect(m_stopBtn, &QPushButton::clicked, this, &AcoustIdDialog::stopScan);
    connect(m_applyBtn, &QPushButton::clicked, this, &AcoustIdDialog::applyCheckedTags);
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
}

void AcoustIdDialog::startScan() {
    if (m_running || m_rows.isEmpty()) return;
    QSettings("Honeycomb", "Honeycomb").setValue("acoustid/apiKey", m_apiKeyEdit->text().trimmed());
    m_running = true;
    m_stopRequested = false;
    m_index = 0;
    m_progress->setRange(0, m_rows.size());
    m_progress->setValue(0);
    m_scanBtn->setEnabled(false);
    m_stopBtn->setEnabled(true);
    m_applyBtn->setEnabled(false);
    processNext();
}

void AcoustIdDialog::stopScan() {
    m_stopRequested = true;
    m_stopBtn->setEnabled(false);
    m_statusLabel->setText("Stopping...");
}

void AcoustIdDialog::processNext() {
    if (m_stopRequested || m_index >= m_rows.size()) {
        m_running = false;
        m_scanBtn->setEnabled(true);
        m_stopBtn->setEnabled(false);
        int matched = 0;
        for (const auto& r : m_rows) {
            if (r.matched) ++matched;
        }
        m_applyBtn->setEnabled(matched > 0);
        m_statusLabel->setText(QString("Finished: %1 of %2 track(s) identified.").arg(matched).arg(m_rows.size()));
        return;
    }

    const int idx = m_index;
    const QString path = m_rows[idx].track.path;
    m_table->item(idx, 6)->setText("Fingerprinting...");
    m_statusLabel->setText(QString("Fingerprinting %1 / %2: %3")
                               .arg(idx + 1)
                               .arg(m_rows.size())
                               .arg(QFileInfo(path).fileName()));

    auto* proc = new QProcess(this);
    connect(proc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this, proc, idx](int exitCode, QProcess::ExitStatus) {
                const QByteArray out = proc->readAllStandardOutput();
                proc->deleteLater();
                if (exitCode != 0) {
                    m_table->item(idx, 6)->setText("fpcalc error");
                    m_progress->setValue(idx + 1);
                    ++m_index;
                    processNext();
                    return;
                }
                const QJsonObject obj = QJsonDocument::fromJson(out).object();
                const int dur = static_cast<int>(obj.value("duration").toDouble(0.0));
                const QString fp = obj.value("fingerprint").toString();
                if (dur <= 0 || fp.isEmpty()) {
                    m_table->item(idx, 6)->setText("No fingerprint");
                    m_progress->setValue(idx + 1);
                    ++m_index;
                    processNext();
                    return;
                }
                lookupFingerprint(idx, dur, fp);
            });
    proc->start("fpcalc", {"-json", path});
}

void AcoustIdDialog::lookupFingerprint(int rowIdx, int durationSec, const QString& fingerprint) {
    m_table->item(rowIdx, 6)->setText("Querying AcoustID...");

    QString key = m_apiKeyEdit->text().trimmed();
    if (key.isEmpty()) key = "8XaBELgH";

    QUrl url("https://api.acoustid.org/v2/lookup");
    QUrlQuery q;
    q.addQueryItem("client", key);
    q.addQueryItem("meta", "recordings releasegroups");
    q.addQueryItem("duration", QString::number(durationSec));
    q.addQueryItem("fingerprint", fingerprint);
    url.setQuery(q);

    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", "Honeycomb/2.2.0");
    req.setTransferTimeout(12000);

    QNetworkReply* reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, rowIdx]() {
        const QByteArray body = reply->readAll();
        const auto err = reply->error();
        reply->deleteLater();

        if (err == QNetworkReply::NoError) {
            const QJsonObject root = QJsonDocument::fromJson(body).object();
            const QJsonArray results = root.value("results").toArray();
            double bestScore = 0.0;
            QString bestTitle, bestArtist, bestAlbum;
            int bestYear = 0;

            for (const QJsonValue& rv : results) {
                const QJsonObject resObj = rv.toObject();
                const double score = resObj.value("score").toDouble(0.0);
                const QJsonArray recs = resObj.value("recordings").toArray();
                for (const QJsonValue& recV : recs) {
                    const QJsonObject rec = recV.toObject();
                    const QString title = rec.value("title").toString().trimmed();
                    if (title.isEmpty()) continue;

                    QStringList artists;
                    for (const QJsonValue& av : rec.value("artists").toArray()) {
                        const QString an = av.toObject().value("name").toString().trimmed();
                        if (!an.isEmpty()) artists.append(an);
                    }
                    QString album;
                    int year = 0;
                    const QJsonArray rgs = rec.value("releasegroups").toArray();
                    if (!rgs.isEmpty()) {
                        const QJsonObject rg = rgs.first().toObject();
                        album = rg.value("title").toString().trimmed();
                    }

                    if (score > bestScore || (qFuzzyCompare(score, bestScore) && bestAlbum.isEmpty() && !album.isEmpty())) {
                        bestScore = score;
                        bestTitle = title;
                        bestArtist = artists.join("; ");
                        bestAlbum = album;
                        bestYear = year;
                    }
                }
            }

            if (!bestTitle.isEmpty()) {
                auto& r = m_rows[rowIdx];
                r.newTitle = bestTitle;
                r.newArtist = bestArtist;
                r.newAlbum = bestAlbum;
                r.newYear = bestYear;
                r.score = bestScore;
                r.matched = true;

                m_table->item(rowIdx, 3)->setText(bestTitle);
                m_table->item(rowIdx, 4)->setText(bestArtist);
                m_table->item(rowIdx, 5)->setText(bestAlbum);
                m_table->item(rowIdx, 6)->setText(QString("%1%").arg(qRound(bestScore * 100.0)));
                if (bestScore >= 0.70) {
                    m_table->item(rowIdx, 0)->setCheckState(Qt::Checked);
                }
            } else {
                m_table->item(rowIdx, 6)->setText("No match");
            }
        } else {
            m_table->item(rowIdx, 6)->setText("API error");
        }

        m_progress->setValue(rowIdx + 1);
        ++m_index;
        processNext();
    });
}

void AcoustIdDialog::applyCheckedTags() {
    QVector<Track> updated;
    int written = 0;
    for (int i = 0; i < m_rows.size(); ++i) {
        if (!m_rows[i].matched) continue;
        if (m_table->item(i, 0)->checkState() != Qt::Checked) continue;

        Track t = m_rows[i].track;
        if (!m_rows[i].newTitle.isEmpty()) t.title = m_rows[i].newTitle;
        if (!m_rows[i].newArtist.isEmpty()) {
            t.artist = m_rows[i].newArtist;
            if (t.albumArtist.isEmpty()) t.albumArtist = m_rows[i].newArtist;
        }
        if (!m_rows[i].newAlbum.isEmpty()) t.album = m_rows[i].newAlbum;
        if (m_rows[i].newYear > 0) t.year = m_rows[i].newYear;

        if (writeTrackTagsToFile(t)) {
            updated.append(t);
            ++written;
            m_table->item(i, 6)->setText("Saved ✓");
            m_table->item(i, 0)->setCheckState(Qt::Unchecked);
        } else {
            m_table->item(i, 6)->setText("Write failed");
        }
    }

    if (!updated.isEmpty() && m_db) {
        m_db->upsertTracks(updated);
        m_appliedCount += written;
    }
    QMessageBox::information(this, "AcoustID Tags Applied",
                             QString("Updated tags on %1 audio file(s).").arg(written));
}

} // namespace honeycomb
