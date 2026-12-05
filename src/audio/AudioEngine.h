#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVector>
#include <mpv/client.h>

namespace honeycomb {

class AudioEngine : public QObject {
    Q_OBJECT
public:
    enum class State { Stopped, Playing, Paused };
    enum class ReplayGainMode { Off = 0, Track = 1, Album = 2, Smart = 3 };

    explicit AudioEngine(QObject* parent = nullptr);
    ~AudioEngine() override;

    void playFile(const QString& path, double startSec = 0.0, double stopSec = 0.0);
    void preloadNextFile(const QString& path);
    void clearPreloadedNext();
    void togglePause();
    void setPaused(bool paused);
    void stop();
    void seekSeconds(double pos);
    void setVolume(int vol0to100);
    int volume() const { return m_userVolume; }

    void setReplayGain(ReplayGainMode mode);
    void applySmartReplayGainContext(bool isSequentialAlbum);
    ReplayGainMode replayGain() const { return m_replayGain; }

    void setAbLoopA(double sec);
    void setAbLoopB(double sec);
    void clearAbLoop();
    double abLoopA() const { return m_abLoopA; }
    double abLoopB() const { return m_abLoopB; }

    void setCrossfadeSeconds(int seconds);
    int crossfadeSeconds() const { return m_crossfadeSec; }

    void setEqualizer(bool enabled, double preampDb, const QVector<double>& bands10Db);
    bool equalizerEnabled() const { return m_eqEnabled; }
    double equalizerPreamp() const { return m_eqPreampDb; }
    QVector<double> equalizerBands() const { return m_eqBandsDb; }

    void setSpeed(double speed);
    double speed() const { return m_speed; }
    void setPitchCorrection(bool enabled);
    bool pitchCorrection() const { return m_pitchCorrection; }
    void setSkipSilence(bool enabled);
    bool skipSilence() const { return m_skipSilence; }
    void setStereoBalance(double balance); // -1.0 (Left) to +1.0 (Right)
    double stereoBalance() const { return m_stereoBalance; }
    void setMonoDownmix(bool enabled);
    bool monoDownmix() const { return m_monoDownmix; }

    struct AudioDevice {
        QString name;
        QString description;
    };
    QVector<AudioDevice> availableAudioDevices() const;
    void setAudioDevice(const QString& deviceName);
    QString currentAudioDevice() const { return m_audioDevice; }
    void setExclusiveAudio(bool enabled);
    bool exclusiveAudio() const { return m_exclusiveAudio; }

    State state() const { return m_state; }

signals:
    void stateChanged(AudioEngine::State state);
    void positionChanged(double seconds);
    void durationChanged(double seconds);
    void trackFinished();
    void gaplessTrackAdvanced();
    void errorOccurred(const QString& message);

private:
    static void onMpvWakeup(void* ctx);
    void processMpvEvents();
    void applyMpvVolume(double vol);
    void rebuildAudioFilters();

    mpv_handle* createMpvDeck();
    void stopFadeOutDeck();

    mpv_handle* m_mpv = nullptr;
    mpv_handle* m_fadeOutMpv = nullptr;
    double m_fadeOutStartVol = 85.0;
    State m_state = State::Stopped;
    ReplayGainMode m_replayGain = ReplayGainMode::Album;
    int m_crossfadeSec = 0;
    int m_userVolume = 85;
    double m_durationSec = 0.0;
    bool m_crossfadeTriggered = false;
    QTimer* m_fadeInTimer = nullptr;
    double m_fadeInElapsed = 0.0;
    QString m_audioDevice = "auto";
    bool m_exclusiveAudio = false;
    QString m_preloadedPath;

    bool m_eqEnabled = false;
    double m_eqPreampDb = 0.0;
    QVector<double> m_eqBandsDb = QVector<double>(10, 0.0);
    double m_speed = 1.0;
    bool m_pitchCorrection = true;
    bool m_skipSilence = false;
    double m_stereoBalance = 0.0;
    bool m_monoDownmix = false;

    bool m_isCueTrack = false;
    double m_cueStartSec = 0.0;
    double m_cueEndSec = 0.0; // <= 0 means until EOF
    bool m_cueEndTriggered = false;

    double m_trimStopSec = 0.0;
    bool m_trimEndTriggered = false;
    double m_abLoopA = -1.0;
    double m_abLoopB = -1.0;
};

} // namespace honeycomb
