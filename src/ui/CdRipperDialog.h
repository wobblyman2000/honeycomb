#pragma once

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QLabel>
#include <QLineEdit>
#include <QNetworkAccessManager>
#include <QProcess>
#include <QProgressBar>
#include <QPushButton>
#include <QTableWidget>
#include <QVector>

namespace honeycomb {

class CdRipperDialog : public QDialog {
    Q_OBJECT
public:
    explicit CdRipperDialog(const QString& defaultOutputDir,
                            bool defaultToInbox,
                            QWidget* parent = nullptr);
    ~CdRipperDialog() override;

    QString rippedOutputDir() const { return m_rippedDir; }
    bool importToInbox() const { return m_toInboxCheck && m_toInboxCheck->isChecked(); }
    bool ripCompleted() const { return m_ripCompleted; }

private:
    struct CdTrackInfo {
        int number = 0;
        int startSector = 0;
        int lengthSectors = 0;
        int durationSec = 0;
        QString title;
        QString artist;
    };

    void detectCdDevices();
    void scanSelectedDisc();
    QString computeMusicBrainzDiscId() const;
    void lookupMusicBrainzByDiscId();
    void searchMusicBrainzManual();
    void fetchCoverArtForRelease(const QString& releaseMbid);
    void populateTrackTable();
    void startRip();
    void cancelRip();
    void ripNextTrack();
    void encodeCurrentWav();
    void finishRip(bool cancelled);
    void ejectDisc();

    QNetworkAccessManager* m_nam = nullptr;
    QComboBox* m_deviceCombo = nullptr;
    QLabel* m_discStatusLabel = nullptr;
    QLabel* m_coverPreview = nullptr;

    QLineEdit* m_artistEdit = nullptr;
    QLineEdit* m_albumEdit = nullptr;
    QLineEdit* m_yearEdit = nullptr;
    QLineEdit* m_genreEdit = nullptr;

    QTableWidget* m_table = nullptr;
    QComboBox* m_formatCombo = nullptr;
    QLineEdit* m_outDirEdit = nullptr;
    QCheckBox* m_toInboxCheck = nullptr;
    QCheckBox* m_ejectAfterCheck = nullptr;

    QProgressBar* m_progressBar = nullptr;
    QLabel* m_ripStatusLabel = nullptr;
    QPushButton* m_ripBtn = nullptr;
    QPushButton* m_cancelBtn = nullptr;

    int m_firstTrack = 1;
    int m_lastTrack = 0;
    int m_leadoutSector = 0;
    QVector<CdTrackInfo> m_tracks;
    QByteArray m_coverBytes;

    // Ripping state machine
    QProcess* m_proc = nullptr;
    QVector<int> m_ripQueue; // indices into m_tracks
    int m_ripPos = 0;
    bool m_ripping = false;
    bool m_cancelRequested = false;
    bool m_ripCompleted = false;
    QString m_currentWavPath;
    QString m_currentOutPath;
    QString m_rippedDir;
};

} // namespace honeycomb
