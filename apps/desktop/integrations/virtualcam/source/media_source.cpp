#include "source/media_source.h"

using Microsoft::WRL::ComPtr;

namespace fusion::vcam {

namespace {

constexpr DWORD kStreamId = 0;

} // namespace

HRESULT MediaSource::RuntimeClassInitialize()
{
    HRESULT hr = MFStartup(MF_VERSION, MFSTARTUP_LITE);
    m_mfStarted = SUCCEEDED(hr);
    if (SUCCEEDED(hr)) hr = MFCreateEventQueue(&m_queue);
    if (SUCCEEDED(hr)) hr = Microsoft::WRL::MakeAndInitialize<MediaStream>(&m_stream, this, kStreamId);
    IMFStreamDescriptor* streams[1] = {};
    ComPtr<IMFStreamDescriptor> stream;
    if (SUCCEEDED(hr)) hr = m_stream->GetStreamDescriptor(&stream);
    streams[0] = stream.Get();
    if (SUCCEEDED(hr)) hr = MFCreatePresentationDescriptor(1, streams, &m_descriptor);
    if (SUCCEEDED(hr)) hr = m_descriptor->SelectStream(0);
    if (SUCCEEDED(hr)) hr = MFCreateAttributes(&m_attributes, 4);
    // A sensor profile with every format of the stream (the camera service lists profiles).
    if (SUCCEEDED(hr)) {
        ComPtr<IMFSensorProfileCollection> profiles;
        ComPtr<IMFSensorProfile> profile;
        if (SUCCEEDED(MFCreateSensorProfileCollection(&profiles)) &&
            SUCCEEDED(MFCreateSensorProfile(KSCAMERAPROFILE_Legacy, 0, nullptr, &profile)) &&
            SUCCEEDED(profile->AddProfileFilter(kStreamId, L"((RES==;FRT<=60,1;SUT==))")) &&
            SUCCEEDED(profiles->AddProfile(profile.Get()))) {
            m_attributes->SetUnknown(MF_DEVICEMFT_SENSORPROFILE_COLLECTION, profiles.Get());
        }
    }
    return hr;
}

MediaSource::~MediaSource()
{
    Shutdown();
    if (m_mfStarted) {
        MFShutdown();
    }
}

IFACEMETHODIMP MediaSource::BeginGetEvent(IMFAsyncCallback* callback, IUnknown* state)
{
    std::lock_guard lock(m_mutex);
    const HRESULT hr = checkShutdown();
    return FAILED(hr) ? hr : m_queue->BeginGetEvent(callback, state);
}

IFACEMETHODIMP MediaSource::EndGetEvent(IMFAsyncResult* result, IMFMediaEvent** event)
{
    std::lock_guard lock(m_mutex);
    const HRESULT hr = checkShutdown();
    return FAILED(hr) ? hr : m_queue->EndGetEvent(result, event);
}

IFACEMETHODIMP MediaSource::GetEvent(DWORD flags, IMFMediaEvent** event)
{
    ComPtr<IMFMediaEventQueue> queue;
    {
        std::lock_guard lock(m_mutex);
        if (const HRESULT hr = checkShutdown(); FAILED(hr)) {
            return hr;
        }
        queue = m_queue;
    }
    return queue->GetEvent(flags, event); // may block: not under the lock
}

IFACEMETHODIMP MediaSource::QueueEvent(MediaEventType type, REFGUID extendedType, HRESULT status,
                                       const PROPVARIANT* value)
{
    std::lock_guard lock(m_mutex);
    const HRESULT hr = checkShutdown();
    return FAILED(hr) ? hr : m_queue->QueueEventParamVar(type, extendedType, status, value);
}

IFACEMETHODIMP MediaSource::CreatePresentationDescriptor(IMFPresentationDescriptor** descriptor)
{
    if (!descriptor) {
        return E_POINTER;
    }
    std::lock_guard lock(m_mutex);
    const HRESULT hr = checkShutdown();
    return FAILED(hr) ? hr : m_descriptor->Clone(descriptor);
}

IFACEMETHODIMP MediaSource::GetCharacteristics(DWORD* characteristics)
{
    if (!characteristics) {
        return E_POINTER;
    }
    std::lock_guard lock(m_mutex);
    if (const HRESULT hr = checkShutdown(); FAILED(hr)) {
        return hr;
    }
    *characteristics = MFMEDIASOURCE_IS_LIVE;
    return S_OK;
}

IFACEMETHODIMP MediaSource::Pause()
{
    std::lock_guard lock(m_mutex);
    const HRESULT hr = checkShutdown();
    return FAILED(hr) ? hr : MF_E_INVALID_STATE_TRANSITION; // a live source does not pause
}

IFACEMETHODIMP MediaSource::Shutdown()
{
    ComPtr<MediaStream> stream;
    ComPtr<IMFMediaEventQueue> queue;
    {
        std::lock_guard lock(m_mutex);
        if (m_shutdown) {
            return MF_E_SHUTDOWN;
        }
        m_shutdown = true;
        stream = std::move(m_stream);
        queue = m_queue;
    }
    if (stream) {
        stream->shutdown();
    }
    if (queue) {
        queue->Shutdown();
    }
    return S_OK;
}

IFACEMETHODIMP MediaSource::Start(IMFPresentationDescriptor* descriptor, const GUID* timeFormat,
                                  const PROPVARIANT* startPosition)
{
    if (!descriptor || !startPosition) {
        return E_INVALIDARG;
    }
    if (timeFormat && *timeFormat != GUID_NULL) {
        return MF_E_UNSUPPORTED_TIME_FORMAT;
    }
    ComPtr<MediaStream> stream;
    {
        std::lock_guard lock(m_mutex);
        if (const HRESULT hr = checkShutdown(); FAILED(hr)) {
            return hr;
        }
        stream = m_stream;
    }
    DWORD count = 0;
    HRESULT hr = descriptor->GetStreamDescriptorCount(&count);
    for (DWORD i = 0; i < count && SUCCEEDED(hr); ++i) {
        BOOL selected = FALSE;
        ComPtr<IMFStreamDescriptor> streamDescriptor;
        hr = descriptor->GetStreamDescriptorByIndex(i, &selected, &streamDescriptor);
        DWORD id = 0;
        if (SUCCEEDED(hr)) hr = streamDescriptor->GetStreamIdentifier(&id);
        if (SUCCEEDED(hr) && id != kStreamId) {
            hr = MF_E_INVALIDSTREAMNUMBER;
        }
        if (FAILED(hr)) {
            break;
        }
        const bool wasStarted = stream->isStarted();
        if (selected) {
            ComPtr<IMFMediaTypeHandler> handler;
            ComPtr<IMFMediaType> type;
            hr = streamDescriptor->GetMediaTypeHandler(&handler);
            if (SUCCEEDED(hr)) hr = handler->GetCurrentMediaType(&type);
            if (SUCCEEDED(hr)) {
                ComPtr<IUnknown> unknown;
                stream.As(&unknown);
                hr = m_queue->QueueEventParamUnk(wasStarted ? MEUpdatedStream : MENewStream, GUID_NULL, S_OK,
                                                 unknown.Get());
            }
            if (SUCCEEDED(hr)) hr = stream->start(type.Get());
        } else if (wasStarted) {
            hr = stream->stop();
        }
    }
    PROPVARIANT time;
    PropVariantInit(&time);
    time.vt = VT_I8;
    time.hVal.QuadPart = MFGetSystemTime();
    if (SUCCEEDED(hr)) {
        hr = QueueEvent(MESourceStarted, GUID_NULL, S_OK, &time);
    } else {
        QueueEvent(MESourceStarted, GUID_NULL, hr, nullptr);
    }
    return hr;
}

IFACEMETHODIMP MediaSource::Stop()
{
    ComPtr<MediaStream> stream;
    {
        std::lock_guard lock(m_mutex);
        if (const HRESULT hr = checkShutdown(); FAILED(hr)) {
            return hr;
        }
        stream = m_stream;
    }
    if (stream->isStarted()) {
        stream->stop();
    }
    return QueueEvent(MESourceStopped, GUID_NULL, S_OK, nullptr);
}

IFACEMETHODIMP MediaSource::GetSourceAttributes(IMFAttributes** attributes)
{
    if (!attributes) {
        return E_POINTER;
    }
    std::lock_guard lock(m_mutex);
    const HRESULT hr = checkShutdown();
    return FAILED(hr) ? hr : m_attributes.CopyTo(attributes);
}

IFACEMETHODIMP MediaSource::GetStreamAttributes(DWORD streamId, IMFAttributes** attributes)
{
    if (!attributes) {
        return E_POINTER;
    }
    std::lock_guard lock(m_mutex);
    if (const HRESULT hr = checkShutdown(); FAILED(hr)) {
        return hr;
    }
    if (streamId != kStreamId) {
        return MF_E_INVALIDSTREAMNUMBER;
    }
    *attributes = m_stream->attributes();
    (*attributes)->AddRef();
    return S_OK;
}

IFACEMETHODIMP MediaSource::SetD3DManager(IUnknown*)
{
    return S_OK; // samples are in system memory
}

IFACEMETHODIMP MediaSource::GetService(REFGUID, REFIID, LPVOID* object)
{
    if (object) {
        *object = nullptr;
    }
    return MF_E_UNSUPPORTED_SERVICE;
}

IFACEMETHODIMP MediaSource::KsProperty(PKSPROPERTY, ULONG, LPVOID, ULONG, ULONG*)
{
    return kNoKsProperty;
}

IFACEMETHODIMP MediaSource::KsMethod(PKSMETHOD, ULONG, LPVOID, ULONG, ULONG*)
{
    return kNoKsProperty;
}

IFACEMETHODIMP MediaSource::KsEvent(PKSEVENT, ULONG, LPVOID, ULONG, ULONG*)
{
    return kNoKsProperty;
}

} // namespace fusion::vcam
