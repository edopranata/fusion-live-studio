#include "gstreamer/gst_input_source_factory.h"

#include "gstreamer/device_monitor.h"
#include "gstreamer/gst_input_source.h"

namespace fusion::media {

GstInputSourceFactory::GstInputSourceFactory(DeviceMonitor* cameraMonitor,
                                             DeviceMonitor* audioMonitor)
    : m_cameraMonitor(cameraMonitor), m_audioMonitor(audioMonitor)
{
}

GstInputSourceFactory::~GstInputSourceFactory()
{
    // SerialExecutor's destructor runs the remaining teardown tasks before joining.
}

void GstInputSourceFactory::setNdiMonitor(DeviceMonitor* monitor)
{
    m_ndiMonitor = monitor;
}

std::unique_ptr<inputs::InputSource>
GstInputSourceFactory::create(const application::InputDefinition& input,
                              const application::VideoFormat& format)
{
    DeviceMonitor* monitor = input.type == application::InputType::AudioDevice
                                 ? m_audioMonitor.data()
                                 : m_cameraMonitor.data();
    auto source = std::make_unique<GstInputSource>(input, format, monitor, m_executor,
                                                   &m_sampleHub, &m_audioHub);
    source->setSecretStore(m_secrets);
    source->setPageRendererFactory(input.type == application::InputType::Document    ? m_documentRenderers
                                   : input.type == application::InputType::Slideshow ? m_slideshowRenderers
                                                                                     : m_pageRenderers);
    source->setWindowCaptureSystem(m_windowSystem);
    source->setAudioMonitor(m_audioMonitor);
    source->setNdiMonitor(m_ndiMonitor);
    source->setGuestServer(m_guestServer);
    return source;
}

} // namespace fusion::media
