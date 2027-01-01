#pragma once

#include "audio/audio_engine.h"
#include "core/serial_executor.h"

#include <QTimer>
#include "gstreamer/sample_hub.h"

#include <QPointer>
#include <QString>

#include <array>
#include <memory>
#include <mutex>

typedef struct _GstElement GstElement;
typedef struct _GstMessage GstMessage;

namespace fusion::media {

class DeviceMonitor;

// Audio engine on GStreamer audiomixers: one per bus (Master, Bus A, Bus B) and one for
// the monitor:
//
//   audiotestsrc (silence, live) ─────────────────────────────────────────────┐ (each bus)
//   appsrc (channel) ─ audioconvert ─ audioresample ─ caps* ─ level ─ tee ─┬─ queue ─┤ bus audiomixer
//                                                                          │  ─ caps ─ volume*
//                                                                          │  ─ level ─ appsink → hub
//                                      (only while monitoring is on)       └─ queue ─ monitor audiomixer
//                                                                          ─ volume ─ convert ─ sink
//   * pad probes: channel processing (gate, EQ, compressor, pan; audio/channel_dsp.h)
//     on the channel caps, the bus limiter on the bus volume.
//
// Input audio arrives from the audio SampleHub on the inputs' streaming threads and is
// timestamped on arrival (continuous per channel while it stays within a tolerance), like
// the program output does with video; a channel delay is added to those timestamps. Channel
// gain, mute, AFV, routing and solo are the mixer pads' "volume", recomputed for every
// output block in the master mixer's samples-selected callback, so AFV fades follow the
// transition timing without the UI thread. A channel not routed to a bus is silent there.
// Channel meters are measured after processing, before the pad volume, and reported
// post-fader (pre-AFV); delay is not in the meters.
//
// Each bus mix is published to the audio hub under application::audioBusHubId() (the
// master under masterBusId(), the same id) for the encoders. The monitor hears one bus
// (MonitorSettings::source) or the solo channels, before the bus limiter. Changing the
// sample rate rebuilds the pipeline; channels, mix-minus and the output devices (monitor,
// master output) join and leave the running pipeline. Pad volumes
// are limited to 10 (+20 dB) by audiomixer.
class GstAudioEngine final : public audio::AudioEngine {
    Q_OBJECT

public:
    // outputMonitor resolves monitor device ids; monitorSinkFactory, if set, replaces the
    // device sink by that element (tests use "fakesink").
    explicit GstAudioEngine(SampleHub& audioHub, DeviceMonitor* outputMonitor = nullptr,
                            QString monitorSinkFactory = {}, QObject* parent = nullptr);
    ~GstAudioEngine() override;

    // Id under which the master mix is published to the audio hub.
    [[nodiscard]] static QUuid masterBusId();

    // An output opened exclusively whose device's clock runs this much faster or slower than
    // the system clock is opened shared (through Windows' mixer) instead: a laptop's Realtek
    // chip ran 2 % slow, later about half its rate, and the sink's clock corrections (up to
    // 25 a second) made its sound rough, while a USB sound card kept within 0.01 %
    // (2027-01-01). Measured over kRateWindowMs.
    static constexpr double kMaxExclusiveDrift = 0.005;
    static constexpr int kRateWindowMs = 4000;
    // How much faster (positive) or slower the device's clock ran: deviceElapsed and
    // clockElapsed in ns over the same time. 0 without time elapsed.
    [[nodiscard]] static double rateDrift(qint64 deviceElapsed, qint64 clockElapsed);

    void start(int sampleRate) override;
    void stop() override;
    void stopBlocking() override;
    void setState(const audio::MixState& state) override;
    void setMonitor(const audio::MonitorSettings& monitor) override;
    void setMasterOutput(const audio::OutputSettings& output) override;
    void setLatency(audio::Latency latency) override;
    void setExclusiveRefused(const QStringList& deviceIds) override { m_exclusiveRefused = deviceIds; }
    [[nodiscard]] audio::Latency latency() const { return m_latency; }
    [[nodiscard]] audio::AudioLevels levels() const override;
    [[nodiscard]] audio::Loudness masterLoudness() const override;
    void resetLoudness() override;

    // True while the monitor branch is part of the pipeline.
    [[nodiscard]] bool monitorActive() const;
    // True while the master output branch is part of the pipeline.
    [[nodiscard]] bool masterOutputActive() const;
    // Tests: the master output's sink element (a new reference), or null.
    [[nodiscard]] GstElement* masterOutputSinkForTests() const;
    // Tests: the monitor's sink element (a new reference), or null; to make it fail.
    [[nodiscard]] GstElement* monitorSinkForTests() const;

    // Implementation details shared with the GStreamer callbacks (C functions).
    struct Shared;
    // Loudness meter of the master: outlives pipeline rebuilds, so the integrated value
    // covers the whole show. Fed on the master appsink's streaming thread.
    struct MasterLoudness {
        std::mutex mutex;
        std::unique_ptr<audio::LoudnessMeter> meter; // guarded by mutex
    };
    void handleBusMessage(GstMessage* message);

private:
    void rebuild();
    void teardown(bool blocking);
    // The monitor device failed: the mix goes on without it, and it is tried again later
    // (Windows ends a sink when the default output changes, e.g. a USB device plugged in).
    // With rebuildPipeline (the pipeline did not start), the whole pipeline is built anew
    // without it; else only its branch is taken out of the running mix.
    void monitorFailed(const QString& message, bool rebuildPipeline = false);
    void retryMonitor();
    enum class Output { Monitor, Master };
    // Opens an output on its device again, or takes it out (off, failed), in the running
    // pipeline: the mix goes on meanwhile.
    void refreshOutput(Output output);
    // The outputs' warning is taken away once both work (or are off).
    void clearOutputMessage();
    [[nodiscard]] GstElement* makeMonitorSink() const;
    // An output element for a device (empty: the default output), named name; exclusive:
    // audio::OutputSettings::exclusive (ignored where the sink has no such mode).
    [[nodiscard]] GstElement* makeOutputSink(const QString& deviceId, bool exclusive, const char* name,
                                             const char* what) const;
    [[nodiscard]] GstElement* makeMasterOutSink() const;
    // Whether the output is opened exclusively now (asked for, a device chosen by name that
    // can be (MediaDevice::exclusiveCapable), not refused before in this session or
    // remembered as refused: setExclusiveRefused).
    [[nodiscard]] bool opensExclusively(Output output) const;
    // An output opened exclusively failed: the next try opens it shared. False if it was not
    // opened exclusively.
    bool fallBackToShared(Output output);
    // The output's device did not keep its rate exclusively and is opened shared: builds the
    // engine again.
    void reopenShared(Output output);
    // Compares the exclusive outputs' device clocks with the system clock (kMaxExclusiveDrift).
    void watchExclusiveRates();
    void masterOutputFailed(const QString& message, bool rebuildPipeline = false);
    void retryMasterOutput();
    [[nodiscard]] bool deviceMissing(const QString& deviceId) const;

    SampleHub& m_audioHub;
    QPointer<DeviceMonitor> m_outputMonitor;
    QString m_monitorSinkFactory;
    SampleHub::ConsumerId m_consumerId = 0;
    core::SerialExecutor m_executor{"fusion-audio"};
    int m_sampleRate = 0;
    audio::MixState m_state;
    audio::MonitorSettings m_monitor;
    bool m_monitorFailed = false; // monitor device failed: run without it until tried again
    int m_monitorRetries = 0;     // tries since it last worked
    QTimer m_monitorRetry;
    audio::OutputSettings m_masterOut;
    bool m_masterOutFailed = false; // its device failed: run without it until tried again
    // The device refused exclusive mode (fallBackToShared): it is opened shared until the
    // output's settings change.
    bool m_monitorShared = false;
    bool m_masterOutShared = false;
    QStringList m_exclusiveRefused; // setExclusiveRefused
    // watchExclusiveRates: the window being measured per output (Output as index).
    struct RateWindow {
        quintptr sink = 0; // the sink measured (a new one starts a new window)
        qint64 deviceStart = -1;
        qint64 clockStart = -1;
        bool reported = false; // its first good window was logged
    };
    std::array<RateWindow, 2> m_rateWindows;
    QTimer m_rateWatch;
    audio::Latency m_latency = audio::Latency::Normal; // audio::AudioEngine::setLatency
    int m_masterOutRetries = 0;
    QTimer m_masterOutRetry;
    // A chosen output device that was not listed when the outputs were opened (the list
    // is not ready yet at the start): the default output plays until it is listed.
    bool m_monitorWaiting = false;
    bool m_masterOutWaiting = false;
    GstElement* m_pipeline = nullptr;

    // Read by the SampleHub consumer on input streaming threads.
    mutable std::mutex m_sharedMutex;
    std::shared_ptr<Shared> m_shared;
    std::shared_ptr<MasterLoudness> m_loudness = std::make_shared<MasterLoudness>();
};

} // namespace fusion::media
