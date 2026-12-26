#pragma once

#include "source/source_common.h"
#include "virtualcam/vcam_shared.h"

#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>

namespace fusion::vcam {

// The camera's only stream: NV12 pictures of the application's Program, in the size and
// rate the application that opened the camera chose (1080p or 720p, 30 or 60 fps). Each
// sample is the newest picture in shared memory, or dark grey while the application does
// not send. Samples are made on a thread of the stream, one per request, at the chosen
// rate.
class MediaStream final
    : public Microsoft::WRL::RuntimeClass<
          Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
          Microsoft::WRL::ChainInterfaces<IMFMediaStream2, IMFMediaStream, IMFMediaEventGenerator>, IKsControl> {
public:
    HRESULT RuntimeClassInitialize(IMFMediaSource* source, DWORD id);
    ~MediaStream() override;

    // IMFMediaEventGenerator
    IFACEMETHODIMP BeginGetEvent(IMFAsyncCallback* callback, IUnknown* state) override;
    IFACEMETHODIMP EndGetEvent(IMFAsyncResult* result, IMFMediaEvent** event) override;
    IFACEMETHODIMP GetEvent(DWORD flags, IMFMediaEvent** event) override;
    IFACEMETHODIMP QueueEvent(MediaEventType type, REFGUID extendedType, HRESULT status,
                              const PROPVARIANT* value) override;
    // IMFMediaStream
    IFACEMETHODIMP GetMediaSource(IMFMediaSource** source) override;
    IFACEMETHODIMP GetStreamDescriptor(IMFStreamDescriptor** descriptor) override;
    IFACEMETHODIMP RequestSample(IUnknown* token) override;
    // IMFMediaStream2
    IFACEMETHODIMP SetStreamState(MF_STREAM_STATE state) override;
    IFACEMETHODIMP GetStreamState(MF_STREAM_STATE* state) override;
    // IKsControl
    IFACEMETHODIMP KsProperty(PKSPROPERTY property, ULONG propertyLength, LPVOID data, ULONG dataLength,
                              ULONG* bytesReturned) override;
    IFACEMETHODIMP KsMethod(PKSMETHOD method, ULONG methodLength, LPVOID data, ULONG dataLength,
                            ULONG* bytesReturned) override;
    IFACEMETHODIMP KsEvent(PKSEVENT event, ULONG eventLength, LPVOID data, ULONG dataLength,
                           ULONG* bytesReturned) override;

    // Called by the source.
    HRESULT start(IMFMediaType* type);
    HRESULT stop();
    void shutdown();
    [[nodiscard]] bool isStarted();
    [[nodiscard]] IMFAttributes* attributes() const { return m_attributes.Get(); }

private:
    void run();
    HRESULT deliver(IUnknown* token);

    ObjectCount m_count;
    std::mutex m_mutex;
    std::condition_variable m_wake;
    std::deque<Microsoft::WRL::ComPtr<IUnknown>> m_requests; // tokens (may be null)
    std::thread m_worker;
    bool m_shutdown = false;
    MF_STREAM_STATE m_state = MF_STREAM_STATE_STOPPED;

    Microsoft::WRL::ComPtr<IMFMediaSource> m_source; // released at shutdown
    Microsoft::WRL::ComPtr<IMFMediaEventQueue> m_queue;
    Microsoft::WRL::ComPtr<IMFStreamDescriptor> m_descriptor;
    Microsoft::WRL::ComPtr<IMFAttributes> m_attributes;

    // Of the chosen media type; used by the worker only after start().
    UINT32 m_width = kFrameWidth;
    UINT32 m_height = kFrameHeight;
    LONGLONG m_frameDuration = 333333; // 100 ns units
    LONGLONG m_nextSample = 0;
    std::shared_ptr<SharedFrames> m_frames;
};

} // namespace fusion::vcam
