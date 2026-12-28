#pragma once

#include "core/serial_executor.h"
#include "gstreamer/sample_hub.h"
#include "gstreamer/page_renderer.h"
#include "gstreamer/window_capture.h"
#include "inputs/input_source_factory.h"

#include <QPointer>

namespace fusion::core {
class SecretStore;
}
namespace fusion::guest {
class GuestServer;
}

namespace fusion::media {

class DeviceMonitor;

// Creates GStreamer-backed input sources. Owns the serial executor on which all pipeline
// state changes run, so it must outlive every source it creates.
class GstInputSourceFactory final : public inputs::InputSourceFactory {
public:
    explicit GstInputSourceFactory(DeviceMonitor* cameraMonitor,
                                   DeviceMonitor* audioMonitor = nullptr);
    ~GstInputSourceFactory() override;

    [[nodiscard]] std::unique_ptr<inputs::InputSource>
    create(const application::InputDefinition& input,
           const application::VideoFormat& format) override;

    // Credential store for IP camera passwords, handed to every source created afterwards.
    // Not owned; must outlive the sources.
    void setSecretStore(core::SecretStore* secrets) { m_secrets = secrets; }
    // Captures windows for window inputs; without one they say that the system cannot. Not
    // owned; must outlive the sources.
    void setWindowCaptureSystem(WindowCaptureSystem* system) { m_windowSystem = system; }
    // Guest server of remote guest inputs; without one they report that guests cannot join.
    // Not owned; must outlive the sources.
    void setGuestServer(guest::GuestServer* server) { m_guestServer = server; }
    // NDI discovery for NDI inputs (see GstInputSource::setNdiMonitor). Not owned; must
    // outlive the sources.
    void setNdiMonitor(DeviceMonitor* monitor);
    // Renders the pages of browser inputs (Qt WebEngine); without one, browser inputs
    // report that this build cannot show web pages.
    void setPageRendererFactory(PageRendererFactory factory) { m_pageRenderers = std::move(factory); }

    // Renders the pages of document inputs (Qt PDF); without one they report that this build
    // cannot show documents.
    void setDocumentRendererFactory(PageRendererFactory factory) { m_documentRenderers = std::move(factory); }
    void setSlideshowRendererFactory(PageRendererFactory factory) { m_slideshowRenderers = std::move(factory); }

    // Blocks until all pending pipeline operations have finished (tests, shutdown).
    void waitIdle() { m_executor.waitIdle(); }

    // Raw video samples of all created sources, for the program output and scenes.
    [[nodiscard]] SampleHub& sampleHub() { return m_sampleHub; }
    // Raw audio samples (F32 stereo) of all created sources, for the audio engine.
    [[nodiscard]] SampleHub& audioHub() { return m_audioHub; }

private:
    QPointer<DeviceMonitor> m_cameraMonitor;
    QPointer<DeviceMonitor> m_audioMonitor;
    QPointer<DeviceMonitor> m_ndiMonitor;
    core::SecretStore* m_secrets = nullptr;
    PageRendererFactory m_pageRenderers;
    PageRendererFactory m_documentRenderers;
    PageRendererFactory m_slideshowRenderers;
    WindowCaptureSystem* m_windowSystem = nullptr;
    guest::GuestServer* m_guestServer = nullptr;
    // Declared before the executor: destroyed after it, i.e. after every pipeline stopped.
    SampleHub m_sampleHub;
    SampleHub m_audioHub;
    core::SerialExecutor m_executor{"fusion-pipelines"};
};

} // namespace fusion::media
