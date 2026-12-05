#include "AudioEngine.h"

#include <QMetaObject>
#include <clocale>

namespace honeycomb {

mpv_handle* AudioEngine::createMpvDeck() {
    mpv_handle* h = mpv_create();
    if (!h) return nullptr;
    mpv_set_option_string(h, "vid", "no");
    mpv_set_option_string(h, "audio-display", "no");
    mpv_set_option_string(h, "gapless-audio", "yes");
    mpv_set_option_string(h, "replaygain", "album");
    if (mpv_initialize(h) < 0) {
        mpv_destroy(h);
        return nullptr;
    }
    return h;
}

void AudioEngine::stopFadeOutDeck() {
    if (!m_fadeOutMpv) return;
    const char* cmd[] = {"stop", nullptr};
    mpv_command_async(m_fadeOutMpv, 0, cmd);
}

AudioEngine::AudioEngine(QObject* parent) : QObject(parent) {
    // libmpv requires C numeric locale
    std::setlocale(LC_NUMERIC, "C");

    m_mpv = createMpvDeck();
    if (!m_mpv) return;

    mpv_observe_property(m_mpv, 0, "time-pos", MPV_FORMAT_DOUBLE);
    mpv_observe_property(m_mpv, 0, "duration", MPV_FORMAT_DOUBLE);
    mpv_observe_property(m_mpv, 0, "pause", MPV_FORMAT_FLAG);

    mpv_set_wakeup_callback(m_mpv, &AudioEngine::onMpvWakeup, this);

    m_fadeInTimer = new QTimer(this);
    m_fadeInTimer->setInterval(50);
    connect(m_fadeInTimer, &QTimer::timeout, this, [this]() {
        if (m_crossfadeSec <= 0) {
            m_fadeInTimer->stop();
            applyMpvVolume(m_userVolume);
            stopFadeOutDeck();
            return;
        }
        m_fadeInElapsed += 0.05;
        const double fadeDur = qMax(0.6, double(m_crossfadeSec));
        const double ratio = qBound(0.0, m_fadeInElapsed / fadeDur, 1.0);
        applyMpvVolume(m_userVolume * ratio);
        if (m_fadeOutMpv) {
            double outVol = qBound(0.0, m_fadeOutStartVol * (1.0 - ratio), 100.0);
            mpv_set_property_async(m_fadeOutMpv, 0, "volume", MPV_FORMAT_DOUBLE, &outVol);
        }
        if (ratio >= 1.0) {
            m_fadeInTimer->stop();
            stopFadeOutDeck();
        }
    });
}

AudioEngine::~AudioEngine() {
    if (m_fadeOutMpv) {
        mpv_set_wakeup_callback(m_fadeOutMpv, nullptr, nullptr);
        mpv_terminate_destroy(m_fadeOutMpv);
        m_fadeOutMpv = nullptr;
    }
    if (m_mpv) {
        mpv_set_wakeup_callback(m_mpv, nullptr, nullptr);
        mpv_terminate_destroy(m_mpv);
        m_mpv = nullptr;
    }
}

void AudioEngine::onMpvWakeup(void* ctx) {
    auto* self = static_cast<AudioEngine*>(ctx);
    QMetaObject::invokeMethod(self, &AudioEngine::processMpvEvents, Qt::QueuedConnection);
}

void AudioEngine::applyMpvVolume(double vol) {
    if (!m_mpv) return;
    double v = qBound(0.0, vol, 100.0);
    mpv_set_property_async(m_mpv, 0, "volume", MPV_FORMAT_DOUBLE, &v);
}

void AudioEngine::playFile(const QString& path, double startSec, double stopSec) {
    if (!m_mpv) return;
    const bool wasPlaying = (m_state == State::Playing);
    m_durationSec = 0.0;
    m_crossfadeTriggered = false;
    m_cueEndTriggered = false;
    m_isCueTrack = false;
    m_cueStartSec = 0.0;
    m_cueEndSec = 0.0;
    m_trimStopSec = qMax(0.0, stopSec);
    m_trimEndTriggered = false;
    m_preloadedPath.clear();
    m_fadeInTimer->stop();

    // True dual-deck overlapping crossfade: keep outgoing track playing on m_fadeOutMpv while ramping down
    if (m_crossfadeSec > 0 && wasPlaying) {
        if (!m_fadeOutMpv) {
            m_fadeOutMpv = createMpvDeck();
        }
        if (m_fadeOutMpv) {
            stopFadeOutDeck();
            mpv_set_wakeup_callback(m_mpv, nullptr, nullptr);
            std::swap(m_mpv, m_fadeOutMpv);
            mpv_observe_property(m_mpv, 0, "time-pos", MPV_FORMAT_DOUBLE);
            mpv_observe_property(m_mpv, 0, "duration", MPV_FORMAT_DOUBLE);
            mpv_observe_property(m_mpv, 0, "pause", MPV_FORMAT_FLAG);
            mpv_set_wakeup_callback(m_mpv, &AudioEngine::onMpvWakeup, this);
            setAudioDevice(m_audioDevice);
            setReplayGain(m_replayGain);
            rebuildAudioFilters();
            m_fadeOutStartVol = double(m_userVolume);
        }
    } else {
        stopFadeOutDeck();
    }

    QString realPath = path;
    const int cueIdx = path.indexOf("#cue=");
    if (cueIdx > 0) {
        realPath = path.left(cueIdx);
        const QStringList parts = path.mid(cueIdx + 5).split(',');
        if (!parts.isEmpty()) {
            m_isCueTrack = true;
            m_cueStartSec = parts[0].toDouble();
            m_cueEndSec = parts.size() > 1 ? parts[1].toDouble() : 0.0;
        }
    }

    if (m_crossfadeSec > 0 && wasPlaying) {
        m_fadeInElapsed = 0.0;
        applyMpvVolume(0.0);
        m_fadeInTimer->start();
    } else {
        applyMpvVolume(m_userVolume);
    }

    const double effectiveStart = m_isCueTrack ? m_cueStartSec : qMax(0.0, startSec);
    clearAbLoop();
    const QByteArray p = realPath.toUtf8();
    if (effectiveStart > 0.0) {
        const QByteArray startOpt = QString("start=%1").arg(effectiveStart, 0, 'f', 3).toUtf8();
        const char* cmd[] = {"loadfile", p.constData(), "replace", "-1", startOpt.constData(), nullptr};
        mpv_command_async(m_mpv, 0, cmd);
    } else {
        const char* cmd[] = {"loadfile", p.constData(), "replace", nullptr};
        mpv_command_async(m_mpv, 0, cmd);
    }
    int flag = 0;
    mpv_set_property_async(m_mpv, 0, "pause", MPV_FORMAT_FLAG, &flag);
    m_state = State::Playing;
    emit stateChanged(m_state);
    if (m_isCueTrack && m_cueEndSec > m_cueStartSec) {
        m_durationSec = m_cueEndSec - m_cueStartSec;
        emit durationChanged(m_durationSec);
    }
}

void AudioEngine::preloadNextFile(const QString& path) {
    if (!m_mpv) return;
    clearPreloadedNext();
    if (path.isEmpty() || m_crossfadeSec > 0 || m_isCueTrack || m_trimStopSec > 0.0) return;
    if (path.contains("#cue=")) return;

    const QByteArray p = path.toUtf8();
    const char* cmd[] = {"loadfile", p.constData(), "append", nullptr};
    mpv_command_async(m_mpv, 0, cmd);
    m_preloadedPath = path;
}

void AudioEngine::clearPreloadedNext() {
    m_preloadedPath.clear();
    if (!m_mpv) return;
    const char* cmd[] = {"playlist-clear", nullptr};
    mpv_command_async(m_mpv, 0, cmd);
}

void AudioEngine::togglePause() {
    setPaused(m_state == State::Playing);
}

void AudioEngine::setPaused(bool paused) {
    if (!m_mpv) return;
    int flag = paused ? 1 : 0;
    mpv_set_property_async(m_mpv, 0, "pause", MPV_FORMAT_FLAG, &flag);
    if (paused) stopFadeOutDeck();
}

void AudioEngine::stop() {
    if (!m_mpv) return;
    m_fadeInTimer->stop();
    stopFadeOutDeck();
    clearAbLoop();
    m_crossfadeTriggered = false;
    m_cueEndTriggered = false;
    applyMpvVolume(m_userVolume);
    const char* cmd[] = {"stop", nullptr};
    mpv_command_async(m_mpv, 0, cmd);
    m_state = State::Stopped;
    emit stateChanged(m_state);
}

void AudioEngine::seekSeconds(double pos) {
    if (!m_mpv) return;
    m_crossfadeTriggered = false;
    m_cueEndTriggered = false;
    const double target = m_isCueTrack ? (m_cueStartSec + qMax(0.0, pos)) : qMax(0.0, pos);
    const QByteArray s = QByteArray::number(target, 'f', 2);
    const char* cmd[] = {"seek", s.constData(), "absolute", nullptr};
    mpv_command_async(m_mpv, 0, cmd);
}

void AudioEngine::setVolume(int vol0to100) {
    m_userVolume = qBound(0, vol0to100, 100);
    if (!m_fadeInTimer->isActive()) {
        applyMpvVolume(m_userVolume);
    }
}

void AudioEngine::setReplayGain(ReplayGainMode mode) {
    m_replayGain = mode;
    if (!m_mpv) return;
    const char* val = "album";
    switch (mode) {
    case ReplayGainMode::Off: val = "no"; break;
    case ReplayGainMode::Track: val = "track"; break;
    case ReplayGainMode::Album: val = "album"; break;
    case ReplayGainMode::Smart: val = "album"; break;
    }
    mpv_set_property_string(m_mpv, "replaygain", val);
}

void AudioEngine::applySmartReplayGainContext(bool isSequentialAlbum) {
    if (m_replayGain != ReplayGainMode::Smart || !m_mpv) return;
    mpv_set_property_string(m_mpv, "replaygain", isSequentialAlbum ? "album" : "track");
}

void AudioEngine::setAbLoopA(double sec) {
    m_abLoopA = qMax(0.0, sec);
    if (!m_mpv) return;
    const double target = m_isCueTrack ? (m_cueStartSec + m_abLoopA) : m_abLoopA;
    mpv_set_property_async(m_mpv, 0, "ab-loop-a", MPV_FORMAT_DOUBLE, const_cast<double*>(&target));
}

void AudioEngine::setAbLoopB(double sec) {
    m_abLoopB = qMax(0.0, sec);
    if (m_abLoopA >= 0.0 && m_abLoopB <= m_abLoopA) {
        m_abLoopB = m_abLoopA + 1.0;
    }
    if (!m_mpv) return;
    const double target = m_isCueTrack ? (m_cueStartSec + m_abLoopB) : m_abLoopB;
    mpv_set_property_async(m_mpv, 0, "ab-loop-b", MPV_FORMAT_DOUBLE, const_cast<double*>(&target));
}

void AudioEngine::clearAbLoop() {
    m_abLoopA = -1.0;
    m_abLoopB = -1.0;
    if (!m_mpv) return;
    mpv_set_property_string(m_mpv, "ab-loop-a", "no");
    mpv_set_property_string(m_mpv, "ab-loop-b", "no");
}

void AudioEngine::setCrossfadeSeconds(int seconds) {
    m_crossfadeSec = qBound(0, seconds, 12);
    if (m_crossfadeSec == 0) {
        m_fadeInTimer->stop();
        applyMpvVolume(m_userVolume);
    }
}

void AudioEngine::setEqualizer(bool enabled, double preampDb, const QVector<double>& bands10Db) {
    m_eqEnabled = enabled;
    m_eqPreampDb = qBound(-12.0, preampDb, 12.0);
    if (bands10Db.size() == 10) {
        m_eqBandsDb = bands10Db;
    }
    rebuildAudioFilters();
}

void AudioEngine::setSpeed(double speed) {
    m_speed = qBound(0.5, speed, 2.0);
    if (!m_mpv) return;
    mpv_set_property_async(m_mpv, 0, "speed", MPV_FORMAT_DOUBLE, &m_speed);
}

void AudioEngine::setPitchCorrection(bool enabled) {
    m_pitchCorrection = enabled;
    if (!m_mpv) return;
    mpv_set_property_string(m_mpv, "audio-pitch-correction", enabled ? "yes" : "no");
}

void AudioEngine::setSkipSilence(bool enabled) {
    m_skipSilence = enabled;
    rebuildAudioFilters();
}

void AudioEngine::setStereoBalance(double balance) {
    m_stereoBalance = qBound(-1.0, balance, 1.0);
    rebuildAudioFilters();
}

void AudioEngine::setMonoDownmix(bool enabled) {
    m_monoDownmix = enabled;
    rebuildAudioFilters();
}

void AudioEngine::rebuildAudioFilters() {
    if (!m_mpv) return;
    QStringList lavfiParts;
    if (m_eqEnabled) {
        static const int freqs[10] = {31, 62, 125, 250, 500, 1000, 2000, 4000, 8000, 16000};
        if (qAbs(m_eqPreampDb) > 0.05) {
            lavfiParts.append(QString("volume=%1dB").arg(m_eqPreampDb, 0, 'f', 1));
        }
        for (int i = 0; i < 10 && i < m_eqBandsDb.size(); ++i) {
            if (qAbs(m_eqBandsDb[i]) > 0.05) {
                lavfiParts.append(QString("equalizer=f=%1:t=o:w=1:g=%2")
                                      .arg(freqs[i])
                                      .arg(qBound(-12.0, m_eqBandsDb[i], 12.0), 0, 'f', 1));
            }
        }
    }
    if (m_monoDownmix) {
        lavfiParts.append("aformat=channel_layouts=mono");
    } else if (qAbs(m_stereoBalance) > 0.01) {
        // Attenuate opposite channel smoothly (-1.0 = full left, +1.0 = full right)
        const double leftGain = m_stereoBalance > 0.0 ? (1.0 - m_stereoBalance) : 1.0;
        const double rightGain = m_stereoBalance < 0.0 ? (1.0 + m_stereoBalance) : 1.0;
        lavfiParts.append(QString("pan=stereo|c0=%1*c0|c1=%2*c1")
                              .arg(leftGain, 0, 'f', 3)
                              .arg(rightGain, 0, 'f', 3));
    }
    if (m_skipSilence) {
        lavfiParts.append("silenceremove=start_periods=1:start_silence=0.1:start_threshold=-50dB:stop_periods=-1:stop_duration=0.4:stop_threshold=-50dB");
    }

    if (lavfiParts.isEmpty()) {
        mpv_set_property_string(m_mpv, "af", "");
    } else {
        const QByteArray af = QString("lavfi=[%1]").arg(lavfiParts.join(',')).toUtf8();
        mpv_set_property_string(m_mpv, "af", af.constData());
    }
}

void AudioEngine::processMpvEvents() {
    if (!m_mpv) return;
    while (true) {
        mpv_event* ev = mpv_wait_event(m_mpv, 0);
        if (!ev || ev->event_id == MPV_EVENT_NONE) break;

        switch (ev->event_id) {
        case MPV_EVENT_PROPERTY_CHANGE: {
            auto* prop = static_cast<mpv_event_property*>(ev->data);
            if (!prop || !prop->data) break;
            if (qstrcmp(prop->name, "time-pos") == 0 && prop->format == MPV_FORMAT_DOUBLE) {
                const double rawPos = *static_cast<double*>(prop->data);
                if (m_isCueTrack && m_cueEndSec > m_cueStartSec && rawPos >= m_cueEndSec - 0.08 && !m_cueEndTriggered) {
                    m_cueEndTriggered = true;
                    emit trackFinished();
                    break;
                }
                if (!m_isCueTrack && m_trimStopSec > 0.0 && rawPos >= m_trimStopSec - 0.08 && !m_trimEndTriggered) {
                    m_trimEndTriggered = true;
                    emit trackFinished();
                    break;
                }
                const double pos = m_isCueTrack ? qMax(0.0, rawPos - m_cueStartSec) : rawPos;
                emit positionChanged(pos);

                // Crossfade fade-out near end of track
                if (!m_isCueTrack && m_crossfadeSec > 0 && m_state == State::Playing &&
                    m_durationSec > (m_crossfadeSec * 2.0 + 2.0) && !m_crossfadeTriggered) {
                    const double fadeOut = qMax(0.5, m_crossfadeSec * 0.5);
                    const double remaining = m_durationSec - pos;
                    if (remaining <= fadeOut && remaining > 0.15) {
                        m_fadeInTimer->stop();
                        applyMpvVolume(m_userVolume * qBound(0.0, remaining / fadeOut, 1.0));
                    } else if (remaining <= 0.15) {
                        m_crossfadeTriggered = true;
                        emit trackFinished();
                    }
                }
            } else if (qstrcmp(prop->name, "duration") == 0 && prop->format == MPV_FORMAT_DOUBLE) {
                const double fileDur = *static_cast<double*>(prop->data);
                if (m_isCueTrack) {
                    m_durationSec = (m_cueEndSec > m_cueStartSec)
                                        ? (m_cueEndSec - m_cueStartSec)
                                        : qMax(0.0, fileDur - m_cueStartSec);
                } else {
                    m_durationSec = fileDur;
                }
                emit durationChanged(m_durationSec);
            } else if (qstrcmp(prop->name, "pause") == 0 && prop->format == MPV_FORMAT_FLAG) {
                const bool paused = (*static_cast<int*>(prop->data)) != 0;
                if (m_state != State::Stopped) {
                    m_state = paused ? State::Paused : State::Playing;
                    emit stateChanged(m_state);
                }
            }
            break;
        }
        case MPV_EVENT_END_FILE: {
            auto* ef = static_cast<mpv_event_end_file*>(ev->data);
            if (ef && ef->reason == MPV_END_FILE_REASON_EOF) {
                if (!m_preloadedPath.isEmpty()) {
                    m_preloadedPath.clear();
                    m_durationSec = 0.0;
                    m_trimStopSec = 0.0;
                    m_trimEndTriggered = false;
                    emit gaplessTrackAdvanced();
                } else if (!m_crossfadeTriggered && !m_cueEndTriggered && !m_trimEndTriggered) {
                    emit trackFinished();
                }
            } else if (ef && ef->reason == MPV_END_FILE_REASON_ERROR) {
                emit errorOccurred(QString("Playback error (mpv code %1)").arg(ef->error));
            }
            break;
        }
        default:
            break;
        }
    }
}

QVector<AudioEngine::AudioDevice> AudioEngine::availableAudioDevices() const {
    QVector<AudioDevice> result;
    if (!m_mpv) return result;

    mpv_node node;
    if (mpv_get_property(m_mpv, "audio-device-list", MPV_FORMAT_NODE, &node) < 0) {
        return result;
    }

    if (node.format == MPV_FORMAT_NODE_ARRAY && node.u.list) {
        for (int i = 0; i < node.u.list->num; ++i) {
            const mpv_node& entry = node.u.list->values[i];
            if (entry.format != MPV_FORMAT_NODE_MAP || !entry.u.list) continue;
            AudioDevice dev;
            for (int j = 0; j < entry.u.list->num; ++j) {
                const char* key = entry.u.list->keys[j];
                const mpv_node& val = entry.u.list->values[j];
                if (!key || val.format != MPV_FORMAT_STRING || !val.u.string) continue;
                if (qstrcmp(key, "name") == 0) dev.name = QString::fromUtf8(val.u.string);
                else if (qstrcmp(key, "description") == 0) dev.description = QString::fromUtf8(val.u.string);
            }
            if (!dev.name.isEmpty()) {
                if (dev.description.isEmpty()) dev.description = dev.name;
                result.append(dev);
            }
        }
    }
    mpv_free_node_contents(&node);
    return result;
}

void AudioEngine::setAudioDevice(const QString& deviceName) {
    m_audioDevice = deviceName.isEmpty() ? QString("auto") : deviceName;
    const QByteArray utf8 = m_audioDevice.toUtf8();
    if (m_mpv) mpv_set_property_string(m_mpv, "audio-device", utf8.constData());
    if (m_fadeOutMpv) mpv_set_property_string(m_fadeOutMpv, "audio-device", utf8.constData());
}

void AudioEngine::setExclusiveAudio(bool enabled) {
    m_exclusiveAudio = enabled;
    const char* val = enabled ? "yes" : "no";
    if (m_mpv) mpv_set_property_string(m_mpv, "audio-exclusive", val);
    if (m_fadeOutMpv) mpv_set_property_string(m_fadeOutMpv, "audio-exclusive", val);
}

} // namespace honeycomb
