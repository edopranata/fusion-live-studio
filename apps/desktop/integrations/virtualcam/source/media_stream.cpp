#include "source/media_stream.h"

#include <algorithm>
#include <chrono>
#include <cstring>

using Microsoft::WRL::ComPtr;

namespace fusion::vcam {

namespace {

struct Format {
    UINT32 width;
    UINT32 height;
    UINT32 fps;
};

// What applications can choose; the first is the default.
constexpr Format kFormats[] = {{1920, 1080, 30}, {1280, 720, 30}, {1920, 1080, 60}, {1280, 720, 60}};

// Dark grey while the application sends no picture.
constexpr std::uint8_t kIdleLuma = 40;

HRESULT makeType(const Format& format, IMFMediaType** result)
{
    ComPtr<IMFMediaType> type;
    HRESULT hr = MFCreateMediaType(&type);
    const UINT32 stride = format.width;
    const UINT32 bytes = format.width * format.height * 3 / 2;
    if (SUCCEEDED(hr)) hr = type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
    if (SUCCEEDED(hr)) hr = type->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
    if (SUCCEEDED(hr)) hr = MFSetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, format.width, format.height);
    if (SUCCEEDED(hr)) hr = MFSetAttributeRatio(type.Get(), MF_MT_FRAME_RATE, format.fps, 1);
    if (SUCCEEDED(hr)) hr = MFSetAttributeRatio(type.Get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1);
    if (SUCCEEDED(hr)) hr = type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
    if (SUCCEEDED(hr)) hr = type->SetUINT32(MF_MT_ALL_SAMPLES_INDEPENDENT, TRUE);
    if (SUCCEEDED(hr)) hr = type->SetUINT32(MF_MT_FIXED_SIZE_SAMPLES, TRUE);
    if (SUCCEEDED(hr)) hr = type->SetUINT32(MF_MT_DEFAULT_STRIDE, stride);
    if (SUCCEEDED(hr)) hr = type->SetUINT32(MF_MT_SAMPLE_SIZE, bytes);
    if (SUCCEEDED(hr)) hr = type->SetUINT32(MF_MT_AVG_BITRATE, bytes * 8 * format.fps);
    if (SUCCEEDED(hr)) {
        *result = type.Detach();
    }
    return hr;
}

// One shared memory for all streams of this process, kept while a stream uses it.
std::shared_ptr<SharedFrames> sharedFrames()
{
    static std::mutex mutex;
    static std::weak_ptr<SharedFrames> current;
    std::lock_guard lock(mutex);
    std::shared_ptr<SharedFrames> frames = current.lock();
    if (!frames) {
        frames = std::shared_ptr<SharedFrames>(SharedFrames::create());
        current = frames;
    }
    return frames;
}

} // namespace

HRESULT MediaStream::RuntimeClassInitialize(IMFMediaSource* source, DWORD id)
{
    m_source = source;
    HRESULT hr = MFCreateEventQueue(&m_queue);
    ComPtr<IMFMediaType> types[std::size(kFormats)];
    IMFMediaType* raw[std::size(kFormats)] = {};
    for (std::size_t i = 0; i < std::size(kFormats) && SUCCEEDED(hr); ++i) {
        hr = makeType(kFormats[i], &types[i]);
        raw[i] = types[i].Get();
    }
    if (SUCCEEDED(hr)) hr = MFCreateStreamDescriptor(id, static_cast<DWORD>(std::size(kFormats)), raw, &m_descriptor);
    ComPtr<IMFMediaTypeHandler> handler;
    if (SUCCEEDED(hr)) hr = m_descriptor->GetMediaTypeHandler(&handler);
    if (SUCCEEDED(hr)) hr = handler->SetCurrentMediaType(raw[0]);
    // What the camera service needs to know about the stream: a colour capture stream that
    // several applications may share.
    if (SUCCEEDED(hr)) hr = MFCreateAttributes(&m_attributes, 8);
    if (SUCCEEDED(hr)) hr = m_attributes->SetGUID(MF_DEVICESTREAM_STREAM_CATEGORY, PINNAME_VIDEO_CAPTURE);
    if (SUCCEEDED(hr)) hr = m_attributes->SetUINT32(MF_DEVICESTREAM_STREAM_ID, id);
    if (SUCCEEDED(hr)) hr = m_attributes->SetUINT32(MF_DEVICESTREAM_FRAMESERVER_SHARED, 1);
    if (SUCCEEDED(hr)) hr = m_attributes->SetUINT32(MF_DEVICESTREAM_ATTRIBUTE_FRAMESOURCE_TYPES, MFFrameSourceTypes_Color);
    if (SUCCEEDED(hr)) hr = m_attributes->CopyAllItems(m_descriptor.Get());
    return hr;
}

MediaStream::~MediaStream()
{
    shutdown();
}

IFACEMETHODIMP MediaStream::BeginGetEvent(IMFAsyncCallback* callback, IUnknown* state)
{
    std::lock_guard lock(m_mutex);
    return m_shutdown ? MF_E_SHUTDOWN : m_queue->BeginGetEvent(callback, state);
}

IFACEMETHODIMP MediaStream::EndGetEvent(IMFAsyncResult* result, IMFMediaEvent** event)
{
    std::lock_guard lock(m_mutex);
    return m_shutdown ? MF_E_SHUTDOWN : m_queue->EndGetEvent(result, event);
}

IFACEMETHODIMP MediaStream::GetEvent(DWORD flags, IMFMediaEvent** event)
{
    ComPtr<IMFMediaEventQueue> queue;
    {
        std::lock_guard lock(m_mutex);
        if (m_shutdown) {
            return MF_E_SHUTDOWN;
        }
        queue = m_queue;
    }
    return queue->GetEvent(flags, event); // may block: not under the lock
}

IFACEMETHODIMP MediaStream::QueueEvent(MediaEventType type, REFGUID extendedType, HRESULT status,
                                       const PROPVARIANT* value)
{
    std::lock_guard lock(m_mutex);
    return m_shutdown ? MF_E_SHUTDOWN : m_queue->QueueEventParamVar(type, extendedType, status, value);
}

IFACEMETHODIMP MediaStream::GetMediaSource(IMFMediaSource** source)
{
    if (!source) {
        return E_POINTER;
    }
    std::lock_guard lock(m_mutex);
    if (m_shutdown) {
        return MF_E_SHUTDOWN;
    }
    return m_source.CopyTo(source);
}

IFACEMETHODIMP MediaStream::GetStreamDescriptor(IMFStreamDescriptor** descriptor)
{
    if (!descriptor) {
        return E_POINTER;
    }
    std::lock_guard lock(m_mutex);
    if (m_shutdown) {
        return MF_E_SHUTDOWN;
    }
    return m_descriptor.CopyTo(descriptor);
}

IFACEMETHODIMP MediaStream::RequestSample(IUnknown* token)
{
    {
        std::lock_guard lock(m_mutex);
        if (m_shutdown) {
            return MF_E_SHUTDOWN;
        }
        if (m_state != MF_STREAM_STATE_RUNNING) {
            return MF_E_MEDIA_SOURCE_WRONGSTATE;
        }
        m_requests.emplace_back(token);
    }
    m_wake.notify_all();
    return S_OK;
}

IFACEMETHODIMP MediaStream::SetStreamState(MF_STREAM_STATE state)
{
    {
        std::lock_guard lock(m_mutex);
        if (m_shutdown) {
            return MF_E_SHUTDOWN;
        }
        switch (state) {
        case MF_STREAM_STATE_PAUSED:
            if (m_state != MF_STREAM_STATE_RUNNING) {
                return MF_E_INVALID_STATE_TRANSITION;
            }
            m_state = state;
            break;
        case MF_STREAM_STATE_RUNNING:
            m_state = state;
            break;
        case MF_STREAM_STATE_STOPPED:
            m_state = state;
            m_requests.clear();
            break;
        default:
            return MF_E_INVALID_STATE_TRANSITION;
        }
    }
    m_wake.notify_all();
    return S_OK;
}

IFACEMETHODIMP MediaStream::GetStreamState(MF_STREAM_STATE* state)
{
    if (!state) {
        return E_POINTER;
    }
    std::lock_guard lock(m_mutex);
    if (m_shutdown) {
        return MF_E_SHUTDOWN;
    }
    *state = m_state;
    return S_OK;
}

IFACEMETHODIMP MediaStream::KsProperty(PKSPROPERTY, ULONG, LPVOID, ULONG, ULONG*)
{
    return kNoKsProperty;
}

IFACEMETHODIMP MediaStream::KsMethod(PKSMETHOD, ULONG, LPVOID, ULONG, ULONG*)
{
    return kNoKsProperty;
}

IFACEMETHODIMP MediaStream::KsEvent(PKSEVENT, ULONG, LPVOID, ULONG, ULONG*)
{
    return kNoKsProperty;
}

HRESULT MediaStream::start(IMFMediaType* type)
{
    UINT32 width = 0;
    UINT32 height = 0;
    UINT32 numerator = 0;
    UINT32 denominator = 0;
    if (!type || FAILED(MFGetAttributeSize(type, MF_MT_FRAME_SIZE, &width, &height)) || width < 2 || height < 2 ||
        FAILED(MFGetAttributeRatio(type, MF_MT_FRAME_RATE, &numerator, &denominator)) || numerator == 0 ||
        denominator == 0) {
        return MF_E_INVALIDMEDIATYPE;
    }
    {
        std::lock_guard lock(m_mutex);
        if (m_shutdown) {
            return MF_E_SHUTDOWN;
        }
        m_width = width & ~1u;
        m_height = height & ~1u;
        m_frameDuration = static_cast<LONGLONG>(10'000'000) * denominator / numerator;
        m_nextSample = 0;
        m_state = MF_STREAM_STATE_RUNNING;
        m_requests.clear();
        if (!m_frames) {
            m_frames = sharedFrames();
        }
        if (!m_worker.joinable()) {
            m_worker = std::thread([this]() { run(); });
        }
    }
    m_wake.notify_all();
    PROPVARIANT time;
    PropVariantInit(&time);
    time.vt = VT_I8;
    time.hVal.QuadPart = MFGetSystemTime();
    return QueueEvent(MEStreamStarted, GUID_NULL, S_OK, &time);
}

HRESULT MediaStream::stop()
{
    {
        std::lock_guard lock(m_mutex);
        if (m_shutdown) {
            return MF_E_SHUTDOWN;
        }
        m_state = MF_STREAM_STATE_STOPPED;
        m_requests.clear();
    }
    m_wake.notify_all();
    return QueueEvent(MEStreamStopped, GUID_NULL, S_OK, nullptr);
}

bool MediaStream::isStarted()
{
    std::lock_guard lock(m_mutex);
    return !m_shutdown && m_state != MF_STREAM_STATE_STOPPED;
}

void MediaStream::shutdown()
{
    std::thread worker;
    ComPtr<IMFMediaEventQueue> queue;
    {
        std::lock_guard lock(m_mutex);
        if (m_shutdown) {
            return;
        }
        m_shutdown = true;
        m_requests.clear();
        worker = std::move(m_worker);
        queue = m_queue;
    }
    m_wake.notify_all();
    if (worker.joinable()) {
        worker.join();
    }
    if (queue) {
        queue->Shutdown();
    }
    std::lock_guard lock(m_mutex);
    m_source.Reset();
    m_frames.reset();
}

void MediaStream::run()
{
    std::unique_lock lock(m_mutex);
    while (true) {
        m_wake.wait(lock, [this]() {
            return m_shutdown || (m_state == MF_STREAM_STATE_RUNNING && !m_requests.empty());
        });
        if (m_shutdown) {
            return;
        }
        // At the chosen rate: a request that comes early waits for its time.
        const LONGLONG now = MFGetSystemTime();
        if (m_nextSample > now) {
            const auto wait = std::chrono::microseconds((m_nextSample - now) / 10);
            if (m_wake.wait_for(lock, wait, [this]() { return m_shutdown || m_state != MF_STREAM_STATE_RUNNING; })) {
                continue;
            }
        }
        if (m_requests.empty()) {
            continue;
        }
        ComPtr<IUnknown> token = std::move(m_requests.front());
        m_requests.pop_front();
        m_nextSample = std::max(MFGetSystemTime(), m_nextSample) + m_frameDuration;
        lock.unlock();
        const HRESULT hr = deliver(token.Get());
        if (FAILED(hr)) {
            QueueEvent(MEError, GUID_NULL, hr, nullptr);
        }
        lock.lock();
    }
}

HRESULT MediaStream::deliver(IUnknown* token)
{
    UINT32 width = 0;
    UINT32 height = 0;
    LONGLONG duration = 0;
    std::shared_ptr<SharedFrames> frames;
    {
        std::lock_guard lock(m_mutex);
        width = m_width;
        height = m_height;
        duration = m_frameDuration;
        frames = m_frames;
    }
    const DWORD bytes = width * height * 3 / 2;
    ComPtr<IMFMediaBuffer> buffer;
    HRESULT hr = MFCreateMemoryBuffer(bytes, &buffer);
    BYTE* data = nullptr;
    if (SUCCEEDED(hr)) hr = buffer->Lock(&data, nullptr, nullptr);
    if (SUCCEEDED(hr)) {
        const Nv12Picture picture{data, static_cast<int>(width), data + std::size_t(width) * height,
                                  static_cast<int>(width), static_cast<int>(width), static_cast<int>(height)};
        if (!frames || !frames->read(picture)) {
            fillNv12(picture, kIdleLuma, 128, 128);
        }
        buffer->Unlock();
        hr = buffer->SetCurrentLength(bytes);
    }
    ComPtr<IMFSample> sample;
    if (SUCCEEDED(hr)) hr = MFCreateSample(&sample);
    if (SUCCEEDED(hr)) hr = sample->AddBuffer(buffer.Get());
    if (SUCCEEDED(hr)) hr = sample->SetSampleTime(MFGetSystemTime());
    if (SUCCEEDED(hr)) hr = sample->SetSampleDuration(duration);
    if (SUCCEEDED(hr) && token) hr = sample->SetUnknown(MFSampleExtension_Token, token);
    if (SUCCEEDED(hr)) {
        std::lock_guard lock(m_mutex);
        hr = m_shutdown ? MF_E_SHUTDOWN : m_queue->QueueEventParamUnk(MEMediaSample, GUID_NULL, S_OK, sample.Get());
    }
    return hr;
}

} // namespace fusion::vcam
