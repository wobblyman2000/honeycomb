#include "BatchArtistLinksDialog.h"

#include <QHBoxLayout>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSet>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>

namespace honeycomb {

BatchArtistLinksDialog::BatchArtistLinksDialog(Database* db,
                                               const QStringList& artists,
                                               QWidget* parent)
    : QDialog(parent), m_db(db) {
    setWindowTitle("Batch Fetch Band Members & Related Artists (MusicBrainz)");
    resize(680, 480);

    // Deduplicate & clean artist list
    QSet<QString> seen;
    for (const QString& raw : artists) {
        for (const QString& part : raw.split(';', Qt::SkipEmptyParts)) {
            const QString clean = part.trimmed();
            const QString key = clean.toLower();
            if (clean.isEmpty() || key == "various artists" || key == "unknown artist" || seen.contains(key)) {
                continue;
            }
            seen.insert(key);
            m_allArtists.append(clean);
        }
    }
    m_allArtists.sort(Qt::CaseInsensitive);

    m_nam = new QNetworkAccessManager(this);
    m_rateTimer = new QTimer(this);
    m_rateTimer->setSingleShot(true);
    m_rateTimer->setInterval(1100); // Respect MusicBrainz 1 req/sec policy
    connect(m_rateTimer, &QTimer::timeout, this, &BatchArtistLinksDialog::processNext);

    auto* root = new QVBoxLayout(this);
    root->setSpacing(8);

    auto* info = new QLabel(
        QString("Queries MusicBrainz for <b>%1</b> unique artist(s) in your library to automatically build "
                "bidirectional Band Member ↔ Solo Career links (politely rate-limited to 1 req/sec).")
            .arg(m_allArtists.size()),
        this);
    info->setWordWrap(true);
    info->setStyleSheet("color: #b4bacb; font-size: 12px;");
    root->addWidget(info);

    m_skipLinkedCheck = new QCheckBox("Skip artists that already have band/member links (safe to resume anytime)", this);
    m_skipLinkedCheck->setChecked(true);
    root->addWidget(m_skipLinkedCheck);

    m_progress = new QProgressBar(this);
    m_progress->setRange(0, qMax(1, m_allArtists.size()));
    m_progress->setValue(0);
    root->addWidget(m_progress);

    m_statusLabel = new QLabel("Ready.", this);
    m_statusLabel->setStyleSheet("color: #f5a623; font-size: 12px; font-weight: 600;");
    root->addWidget(m_statusLabel);

    m_logView = new QPlainTextEdit(this);
    m_logView->setReadOnly(true);
    m_logView->setStyleSheet("font-family: monospace; font-size: 11px; background: #141720; color: #d6ddef;");
    root->addWidget(m_logView, 1);

    auto* btnRow = new QHBoxLayout();
    m_startBtn = new QPushButton("▶ Start Batch Fetch", this);
    auto* closeBtn = new QPushButton("Close", this);
    connect(m_startBtn, &QPushButton::clicked, this, [this]() {
        if (m_running) stopBatch();
        else startBatch();
    });
    connect(closeBtn, &QPushButton::clicked, this, &QDialog::accept);
    btnRow->addWidget(m_startBtn);
    btnRow->addStretch(1);
    btnRow->addWidget(closeBtn);
    root->addLayout(btnRow);
}

BatchArtistLinksDialog::~BatchArtistLinksDialog() {
    m_running = false;
    if (m_rateTimer) m_rateTimer->stop();
}

void BatchArtistLinksDialog::startBatch() {
    if (!m_db) return;
    m_queue.clear();
    const bool skipExisting = m_skipLinkedCheck->isChecked();
    for (const QString& a : m_allArtists) {
        if (skipExisting && !m_db->artistLinksFor(a).isEmpty()) continue;
        m_queue.append(a);
    }

    if (m_queue.isEmpty()) {
        m_statusLabel->setText("All artists already have links! Uncheck 'Skip' to re-fetch.");
        return;
    }

    m_running = true;
    m_processed = 0;
    m_totalQueued = m_queue.size();
    m_linksAdded = 0;
    m_progress->setRange(0, m_totalQueued);
    m_progress->setValue(0);
    m_startBtn->setText("⏹ Stop");
    m_skipLinkedCheck->setEnabled(false);
    m_logView->appendPlainText(QString("--- Starting batch for %1 artist(s) ---").arg(m_totalQueued));
    processNext();
}

void BatchArtistLinksDialog::stopBatch() {
    m_running = false;
    m_rateTimer->stop();
    m_startBtn->setText("▶ Resume Batch Fetch");
    m_skipLinkedCheck->setEnabled(true);
    m_statusLabel->setText(QString("Stopped after %1 / %2 artists (%3 links added).")
                               .arg(m_processed).arg(m_totalQueued).arg(m_linksAdded));
}

void BatchArtistLinksDialog::processNext() {
    if (!m_running) return;
    if (m_queue.isEmpty()) {
        m_running = false;
        m_startBtn->setText("▶ Start Batch Fetch");
        m_skipLinkedCheck->setEnabled(true);
        m_statusLabel->setText(QString("Complete! Processed %1 artists, added %2 links.")
                                   .arg(m_processed).arg(m_linksAdded));
        m_logView->appendPlainText("--- Batch complete ---");
        return;
    }

    const QString artistName = m_queue.takeFirst();
    m_statusLabel->setText(QString("[%1 / %2] Looking up %3...")
                               .arg(m_processed + 1).arg(m_totalQueued).arg(artistName));

    QUrl searchUrl("https://musicbrainz.org/ws/2/artist/");
    QUrlQuery q;
    q.addQueryItem("query", QString("artist:\"%1\"").arg(artistName));
    q.addQueryItem("limit", "5");
    q.addQueryItem("fmt", "json");
    searchUrl.setQuery(q);

    QNetworkRequest req(searchUrl);
    req.setRawHeader("User-Agent", "Honeycomb/5.0.0 (https://github.com/wobblyman2000/honeycomb)");
    req.setTransferTimeout(12000);

    QNetworkReply* reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, artistName]() {
        const QByteArray body = reply->readAll();
        const auto err = reply->error();
        reply->deleteLater();
        if (!m_running) return;

        if (err != QNetworkReply::NoError) {
            ++m_processed;
            m_progress->setValue(m_processed);
            m_logView->appendPlainText(QString("✗ %1 — network error").arg(artistName));
            m_rateTimer->start();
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
            ++m_processed;
            m_progress->setValue(m_processed);
            m_logView->appendPlainText(QString("· %1 — not found").arg(artistName));
            m_rateTimer->start();
            return;
        }

        QTimer::singleShot(1100, this, [this, artistName, mbid]() {
            if (m_running) fetchRelationsForMbid(artistName, mbid);
        });
    });
}

void BatchArtistLinksDialog::fetchRelationsForMbid(const QString& artistName, const QString& mbid) {
    QUrl relUrl(QString("https://musicbrainz.org/ws/2/artist/%1?inc=artist-rels&fmt=json").arg(mbid));
    QNetworkRequest req(relUrl);
    req.setRawHeader("User-Agent", "Honeycomb/5.0.0 (https://github.com/wobblyman2000/honeycomb)");
    req.setTransferTimeout(12000);

    QNetworkReply* reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, artistName]() {
        const QByteArray body = reply->readAll();
        const auto err = reply->error();
        reply->deleteLater();
        if (!m_running) return;

        int addedHere = 0;
        QStringList names;
        if (err == QNetworkReply::NoError) {
            const QJsonArray rels = QJsonDocument::fromJson(body).object().value("relations").toArray();
            for (const QJsonValue& rv : rels) {
                const QJsonObject rel = rv.toObject();
                const QString type = rel.value("type").toString().toLower();
                const QString dir = rel.value("direction").toString().toLower();
                const QString target = rel.value("artist").toObject().value("name").toString().trimmed();
                if (target.isEmpty() || target.compare(artistName, Qt::CaseInsensitive) == 0) continue;

                QStringList attrs;
                for (const QJsonValue& av : rel.value("attributes").toArray()) {
                    const QString a = av.toString().trimmed();
                    if (!a.isEmpty() && a.compare("original", Qt::CaseInsensitive) != 0 &&
                        a.compare("past", Qt::CaseInsensitive) != 0) {
                        attrs.append(a);
                    }
                }
                const QString role = attrs.mid(0, 2).join(", ");

                bool ok = false;
                if (type == "member of band") {
                    if (dir == "backward") ok = m_db->addArtistLink(artistName, target, "member", role);
                    else ok = m_db->addArtistLink(target, artistName, "member", role);
                } else if (type == "subgroup" || type == "collaboration" || type == "is person") {
                    ok = m_db->addArtistLink(artistName, target, "related", role);
                }
                if (ok) {
                    ++addedHere;
                    ++m_linksAdded;
                    if (names.size() < 5) names.append(target);
                }
            }
        }

        ++m_processed;
        m_progress->setValue(m_processed);
        if (addedHere > 0) {
            m_logView->appendPlainText(QString("✓ %1 → %2 link(s): %3%4")
                                           .arg(artistName)
                                           .arg(addedHere)
                                           .arg(names.join(", "))
                                           .arg(addedHere > names.size() ? ", ..." : ""));
        } else {
            m_logView->appendPlainText(QString("· %1 — no relations").arg(artistName));
        }
        m_rateTimer->start();
    });
}

} // namespace honeycomb
