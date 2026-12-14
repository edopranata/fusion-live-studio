#pragma once

#include <QHash>
#include <QUuid>

#include <functional>
#include <mutex>
#include <shared_mutex>
#include <utility>
#include <vector>

typedef struct _GstSample GstSample;

namespace fusion::media {

// Hands raw video samples from input pipelines to the program pipeline without going
// through the UI thread, and remembers the newest sample of each input so that a newly
// selected input can be shown immediately.
//
// Thread-safe. publish() is called on input streaming threads.
class SampleHub {
public:
    // Receives (input id, sample). The sample is borrowed for the duration of the call.
    // Must not block: it runs on an input's streaming thread.
    using Consumer = std::function<void(const QUuid&, GstSample*)>;

    SampleHub() = default;
    ~SampleHub();
    SampleHub(const SampleHub&) = delete;
    SampleHub& operator=(const SampleHub&) = delete;

    void publish(const QUuid& inputId, GstSample* sample);

    using ConsumerId = quint64;

    // Registers a consumer that receives every published sample (inputs and scenes).
    [[nodiscard]] ConsumerId addConsumer(Consumer consumer);

    // When this returns, the consumer is no longer running and will not be called again.
    // Must not be called from inside a consumer.
    void removeConsumer(ConsumerId id);

    // Newest sample of the input with an added reference (caller unrefs), or nullptr.
    [[nodiscard]] GstSample* lastSample(const QUuid& inputId) const;

    // Drops the remembered sample of a stopped input (its publish count stays).
    void forget(const QUuid& inputId);

    // Samples published so far per source id, since the hub was created (health log).
    [[nodiscard]] QHash<QUuid, quint64> publishCounts() const;

private:
    mutable std::mutex m_samplesMutex;
    QHash<QUuid, GstSample*> m_lastSamples; // owned references
    QHash<QUuid, quint64> m_publishCounts;

    std::shared_mutex m_consumerMutex; // shared while calling, exclusive while changing
    std::vector<std::pair<ConsumerId, Consumer>> m_consumers;
    ConsumerId m_nextConsumerId = 1;
};

} // namespace fusion::media
