#include "ui/RadioPodcastPages.h"

#include <QDateTime>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPushButton>
#include <QRegularExpression>
#include <QSplitter>
#include <QStandardPaths>
#include <QUuid>
#include <QVBoxLayout>
#include <QXmlStreamReader>

namespace honeycomb {

RadioPage::RadioPage(Database* db, QWidget* parent) : QWidget(parent), m_db(db) {
    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(8);

    auto* hdr = new QHBoxLayout();
    auto* title = new QLabel("Internet Radio", this);
    title->setStyleSheet("font-size: 16px; font-weight: 700;");
    auto* addBtn = new QPushButton("+ Add Station...", this);
    auto* playBtn = new QPushButton("▶ Play", this);
    m_recordBtn = new QPushButton("🔴 Record", this);
    m_recordBtn->setToolTip("Record the selected live radio stream to MP3 using ffmpeg");
    auto* delBtn = new QPushButton("Remove", this);
    hdr->addWidget(title);
    hdr->addStretch();
    hdr->addWidget(addBtn);
    hdr->addWidget(playBtn);
    hdr->addWidget(m_recordBtn);
    hdr->addWidget(delBtn);
    root->addLayout(hdr);

    m_recordStatus = new QLabel("", this);
    m_recordStatus->setStyleSheet("color: #ff6b6b; font-size: 11px; font-weight: 600;");
    m_recordStatus->setVisible(false);
    root->addWidget(m_recordStatus);

    m_table = new QTableWidget(0, 3, this);
    m_table->setHorizontalHeaderLabels({"Station", "Genre", "Stream URL"});
    m_table->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::Stretch);
    m_table->verticalHeader()->setVisible(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setShowGrid(false);
    m_table->setAlternatingRowColors(true);
    root->addWidget(m_table, 1);

    m_recordTimer = new QTimer(this);
    m_recordTimer->setInterval(1000);
    connect(m_recordTimer, &QTimer::timeout, this, [this]() {
        ++m_recordElapsedSec;
        const int mins = m_recordElapsedSec / 60;
        const int secs = m_recordElapsedSec % 60;
        m_recordStatus->setText(
            QString("🔴 Recording (%1:%2)  →  %3")
                .arg(mins, 2, 10, QChar('0'))
                .arg(secs, 2, 10, QChar('0'))
                .arg(m_recordOutFile));
    });

    connect(addBtn, &QPushButton::clicked, this, &RadioPage::onAddStation);
    connect(delBtn, &QPushButton::clicked, this, &RadioPage::onRemoveSelected);
    connect(m_recordBtn, &QPushButton::clicked, this, &RadioPage::toggleRecording);
    connect(playBtn, &QPushButton::clicked, this, [this]() {
        playRow(m_table->currentRow());
    });
    connect(m_table, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        playRow(row);
    });

    reload();
}

RadioPage::~RadioPage() {
    stopRecording();
}

void RadioPage::toggleRecording() {
    if (m_recordProc && m_recordProc->state() != QProcess::NotRunning) {
        stopRecording();
        return;
    }
    const int row = m_table->currentRow();
    if (row < 0 || row >= m_stations.size()) {
        QMessageBox::information(this, "Record Radio Stream", "Select a radio station row first.");
        return;
    }
    const auto& s = m_stations[row];
    const QString outDir = QStandardPaths::writableLocation(QStandardPaths::MusicLocation) + "/Honeycomb Recordings";
    QDir().mkpath(outDir);

    QString safeName = s.name;
    safeName.replace(QRegularExpression("[^A-Za-z0-9 _-]"), "_");
    safeName = safeName.trimmed();
    if (safeName.isEmpty()) safeName = "Radio";

    const QString stamp = QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss");
    m_recordOutFile = QString("%1/%2_%3.mp3").arg(outDir, safeName, stamp);

    m_recordProc = new QProcess(this);
    connect(m_recordProc, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished), this, [this](int, QProcess::ExitStatus) {
        m_recordTimer->stop();
        m_recordBtn->setText("🔴 Record");
        m_recordBtn->setStyleSheet("");
        if (!m_recordOutFile.isEmpty()) {
            m_recordStatus->setStyleSheet("color: #6bcb77; font-size: 11px; font-weight: 600;");
            m_recordStatus->setText(QString("✓ Recording saved: %1").arg(m_recordOutFile));
            m_recordStatus->setVisible(true);
        }
        if (m_recordProc) {
            m_recordProc->deleteLater();
            m_recordProc = nullptr;
        }
    });

    m_recordProc->start("ffmpeg", {"-y", "-i", s.url, "-vn", "-c:a", "libmp3lame", "-q:a", "2", m_recordOutFile});
    if (!m_recordProc->waitForStarted(3000)) {
        QMessageBox::warning(this, "Record Radio Stream", "Could not start ffmpeg. Make sure ffmpeg is installed.");
        m_recordProc->deleteLater();
        m_recordProc = nullptr;
        return;
    }

    m_recordElapsedSec = 0;
    m_recordBtn->setText("⏹ Stop Recording");
    m_recordBtn->setStyleSheet("background: #b91c1c; color: white; font-weight: 700;");
    m_recordStatus->setStyleSheet("color: #ff6b6b; font-size: 11px; font-weight: 600;");
    m_recordStatus->setText(QString("🔴 Recording (00:00)  →  %1").arg(m_recordOutFile));
    m_recordStatus->setVisible(true);
    m_recordTimer->start();
}

void RadioPage::stopRecording() {
    if (m_recordTimer) m_recordTimer->stop();
    if (m_recordProc && m_recordProc->state() != QProcess::NotRunning) {
        m_recordProc->write("q");
        m_recordProc->closeWriteChannel();
        if (!m_recordProc->waitForFinished(2500)) {
            m_recordProc->terminate();
            m_recordProc->waitForFinished(1500);
        }
    }
}

void RadioPage::reload() {
    m_stations = m_db->loadRadioStations();
    m_table->setRowCount(0);
    for (const auto& s : m_stations) {
        const int r = m_table->rowCount();
        m_table->insertRow(r);
        m_table->setItem(r, 0, new QTableWidgetItem(s.name));
        m_table->setItem(r, 1, new QTableWidgetItem(s.genre));
        m_table->setItem(r, 2, new QTableWidgetItem(s.url));
    }
}

void RadioPage::onAddStation() {
    QDialog dlg(this);
    dlg.setWindowTitle("Add Internet Radio Station");
    auto* form = new QFormLayout(&dlg);
    auto* nameEdit = new QLineEdit(&dlg);
    auto* genreEdit = new QLineEdit(&dlg);
    auto* urlEdit = new QLineEdit(&dlg);
    urlEdit->setPlaceholderText("https://... (.mp3, .aac, .m3u8, .pls)");
    form->addRow("Station Name:", nameEdit);
    form->addRow("Genre:", genreEdit);
    form->addRow("Stream URL:", urlEdit);
    auto* btns = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dlg);
    form->addRow(btns);
    connect(btns, &QDialogButtonBox::accepted, &dlg, &QDialog::accept);
    connect(btns, &QDialogButtonBox::rejected, &dlg, &QDialog::reject);

    if (dlg.exec() != QDialog::Accepted) return;
    const QString name = nameEdit->text().trimmed();
    const QString url = urlEdit->text().trimmed();
    if (name.isEmpty() || url.isEmpty()) return;

    Database::RadioStation st;
    st.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    st.name = name;
    st.genre = genreEdit->text().trimmed();
    st.url = url;
    m_db->saveRadioStation(st);
    reload();
}

void RadioPage::onRemoveSelected() {
    const int row = m_table->currentRow();
    if (row < 0 || row >= m_stations.size()) return;
    m_db->deleteRadioStation(m_stations[row].id);
    reload();
}

void RadioPage::playRow(int row) {
    if (row < 0 || row >= m_stations.size()) return;
    const auto& s = m_stations[row];
    Track t;
    t.path = s.url;
    t.title = s.name;
    t.artist = s.genre.isEmpty() ? QString("Internet Radio") : s.genre;
    t.album = "Live Stream";
    t.format = "STREAM";
    emit streamPlayRequested(t);
}

PodcastPage::PodcastPage(Database* db, QWidget* parent) : QWidget(parent), m_db(db) {
    m_nam = new QNetworkAccessManager(this);

    auto* root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(8);

    auto* hdr = new QHBoxLayout();
    auto* title = new QLabel("Podcasts", this);
    title->setStyleSheet("font-size: 16px; font-weight: 700;");
    auto* subBtn = new QPushButton("+ Subscribe RSS...", this);
    auto* refreshBtn = new QPushButton("Refresh", this);
    auto* playBtn = new QPushButton("▶ Play Episode", this);
    auto* delBtn = new QPushButton("Unsubscribe", this);
    hdr->addWidget(title);
    hdr->addStretch();
    hdr->addWidget(subBtn);
    hdr->addWidget(refreshBtn);
    hdr->addWidget(playBtn);
    hdr->addWidget(delBtn);
    root->addLayout(hdr);

    auto* split = new QSplitter(Qt::Horizontal, this);
    m_feedList = new QListWidget(split);
    m_feedList->setMaximumWidth(260);
    m_epTable = new QTableWidget(0, 3, split);
    m_epTable->setHorizontalHeaderLabels({"Episode", "Published", "Duration"});
    m_epTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    m_epTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_epTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_epTable->verticalHeader()->setVisible(false);
    m_epTable->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_epTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_epTable->setShowGrid(false);
    m_epTable->setAlternatingRowColors(true);
    split->addWidget(m_feedList);
    split->addWidget(m_epTable);
    split->setStretchFactor(1, 1);
    root->addWidget(split, 1);

    connect(subBtn, &QPushButton::clicked, this, &PodcastPage::onSubscribe);
    connect(refreshBtn, &QPushButton::clicked, this, &PodcastPage::fetchSelectedFeed);
    connect(delBtn, &QPushButton::clicked, this, &PodcastPage::onRemoveFeed);
    connect(m_feedList, &QListWidget::currentRowChanged, this, [this](int) {
        fetchSelectedFeed();
    });
    connect(playBtn, &QPushButton::clicked, this, [this]() {
        playEpisodeRow(m_epTable->currentRow());
    });
    connect(m_epTable, &QTableWidget::cellDoubleClicked, this, [this](int row, int) {
        playEpisodeRow(row);
    });

    reload();
}

void PodcastPage::reload() {
    m_feeds = m_db->loadPodcastFeeds();
    m_feedList->clear();
    for (const auto& f : m_feeds) {
        m_feedList->addItem(f.title);
    }
    if (!m_feeds.isEmpty()) {
        m_feedList->setCurrentRow(0);
    } else {
        m_epTable->setRowCount(0);
        m_episodes.clear();
    }
}

void PodcastPage::onSubscribe() {
    bool ok = false;
    const QString url = QInputDialog::getText(
        this, "Subscribe to Podcast", "Podcast RSS Feed URL:", QLineEdit::Normal, "", &ok).trimmed();
    if (!ok || url.isEmpty()) return;

    Database::PodcastFeed feed;
    feed.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    feed.title = QUrl(url).host().isEmpty() ? url : QUrl(url).host();
    feed.url = url;
    m_db->savePodcastFeed(feed);
    reload();
    for (int i = 0; i < m_feeds.size(); ++i) {
        if (m_feeds[i].id == feed.id) {
            m_feedList->setCurrentRow(i);
            break;
        }
    }
}

void PodcastPage::onRemoveFeed() {
    const int row = m_feedList->currentRow();
    if (row < 0 || row >= m_feeds.size()) return;
    m_db->deletePodcastFeed(m_feeds[row].id);
    reload();
}

void PodcastPage::fetchSelectedFeed() {
    const int row = m_feedList->currentRow();
    if (row < 0 || row >= m_feeds.size()) return;

    Database::PodcastFeed feed = m_feeds[row];
    m_activeFeedTitle = feed.title;
    m_epTable->setRowCount(0);
    m_episodes.clear();

    QNetworkRequest req(QUrl(feed.url));
    req.setRawHeader("User-Agent", "Honeycomb/0.1");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);

    QNetworkReply* reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, feed]() {
        if (reply->error() != QNetworkReply::NoError) {
            reply->deleteLater();
            return;
        }
        const QByteArray xmlBytes = reply->readAll();
        reply->deleteLater();

        QXmlStreamReader xml(xmlBytes);
        bool inItem = false;
        bool gotChannelTitle = false;
        QString channelTitle;
        Episode cur;

        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.isStartElement()) {
                const QString name = xml.name().toString();
                if (name == "item") {
                    inItem = true;
                    cur = Episode{};
                } else if (!inItem && name == "title" && !gotChannelTitle) {
                    channelTitle = xml.readElementText().trimmed();
                    gotChannelTitle = true;
                } else if (inItem) {
                    if (name == "title") cur.title = xml.readElementText().trimmed();
                    else if (name == "pubDate") cur.pubDate = xml.readElementText().trimmed().left(16);
                    else if (name == "duration") cur.duration = xml.readElementText().trimmed();
                    else if (name == "enclosure") {
                        cur.audioUrl = xml.attributes().value("url").toString().trimmed();
                    }
                }
            } else if (xml.isEndElement() && xml.name().toString() == "item") {
                if (inItem && !cur.audioUrl.isEmpty()) {
                    m_episodes.append(cur);
                }
                inItem = false;
            }
        }

        if (!channelTitle.isEmpty() && channelTitle != feed.title) {
            Database::PodcastFeed updated = feed;
            updated.title = channelTitle;
            m_db->savePodcastFeed(updated);
            m_activeFeedTitle = channelTitle;
            const int curRow = m_feedList->currentRow();
            if (curRow >= 0 && curRow < m_feedList->count()) {
                m_feedList->item(curRow)->setText(channelTitle);
            }
        }

        m_epTable->setRowCount(0);
        for (const auto& ep : m_episodes) {
            const int r = m_epTable->rowCount();
            m_epTable->insertRow(r);
            m_epTable->setItem(r, 0, new QTableWidgetItem(ep.title));
            m_epTable->setItem(r, 1, new QTableWidgetItem(ep.pubDate));
            m_epTable->setItem(r, 2, new QTableWidgetItem(ep.duration));
        }
    });
}

void PodcastPage::playEpisodeRow(int row) {
    if (row < 0 || row >= m_episodes.size()) return;
    const auto& ep = m_episodes[row];
    Track t;
    t.path = ep.audioUrl;
    t.title = ep.title;
    t.artist = m_activeFeedTitle.isEmpty() ? QString("Podcast") : m_activeFeedTitle;
    t.album = "Podcast";
    t.format = "PODCAST";
    emit streamPlayRequested(t);
}

} // namespace honeycomb
