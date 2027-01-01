#include "gstreamer/sample_hub.h"

#include <gst/gst.h>

#include <algorithm>

namespace fusion::media {

SampleHub::~SampleHub()
{
    for (GstSample* sample : std::as_const(m_lastSamples)) {
        gst_sample_unref(sample);
    }
}

void SampleHub::publish(const QUuid& inputId, GstSample* sample)
{
    if (!sample) {
        return;
    }
    GstSample* replaced = nullptr;
    {
        std::lock_guard lock(m_samplesMutex);
        GstSample*& slot = m_lastSamples[inputId];
        replaced = slot;
        slot = gst_sample_ref(sample);
        ++m_publishCounts[inputId];
    }
    if (replaced) {
        gst_sample_unref(replaced);
    }

    std::shared_lock lock(m_consumerMutex);
    for (const auto& [id, consumer] : m_consumers) {
        consumer(inputId, sample);
    }
}

SampleHub::ConsumerId SampleHub::addConsumer(Consumer consumer)
{
    std::unique_lock lock(m_consumerMutex);
    const ConsumerId id = m_nextConsumerId++;
    if (consumer) {
        m_consumers.emplace_back(id, std::move(consumer));
    }
    return id;
}

void SampleHub::removeConsumer(ConsumerId id)
{
    std::unique_lock lock(m_consumerMutex);
    std::erase_if(m_consumers, [id](const auto& entry) { return entry.first == id; });
}

GstSample* SampleHub::lastSample(const QUuid& inputId) const
{
    std::lock_guard lock(m_samplesMutex);
    GstSample* sample = m_lastSamples.value(inputId, nullptr);
    return sample ? gst_sample_ref(sample) : nullptr;
}

QHash<QUuid, quint64> SampleHub::publishCounts() const
{
    std::lock_guard lock(m_samplesMutex);
    return m_publishCounts;
}

void SampleHub::forget(const QUuid& inputId)
{
    GstSample* removed = nullptr;
    {
        std::lock_guard lock(m_samplesMutex);
        removed = m_lastSamples.take(inputId);
    }
    if (removed) {
        gst_sample_unref(removed);
    }
}

namespace {
constexpr const char* kSoundInfo = "fusion-sound";
constexpr const char* kJitterField = "jitter-ms";
} // namespace

GstSample* withSoundJitter(GstSample* sample, int jitterMs)
{
    GstStructure* info = gst_structure_new(kSoundInfo, kJitterField, G_TYPE_INT, jitterMs, nullptr);
    return gst_sample_new(gst_sample_get_buffer(sample), gst_sample_get_caps(sample),
                          gst_sample_get_segment(sample), info); // takes info
}

int soundJitterOf(GstSample* sample)
{
    const GstStructure* info = sample ? gst_sample_get_info(sample) : nullptr;
    gint jitterMs = 0;
    if (!info || !gst_structure_has_name(info, kSoundInfo) ||
        !gst_structure_get_int(info, kJitterField, &jitterMs)) {
        return 0;
    }
    return std::max(jitterMs, 0);
}

} // namespace fusion::media
