// The virtual camera's component (fusion_vcam.dll), loaded into this process the way
// Windows' camera service loads it, but without registering it (no administrator rights):
// its class object makes the activation object, which makes the media source.

#include "gstreamer/device_monitor.h"
#include "virtualcam/vcam_shared.h"

#include <gtest/gtest.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <wrl/client.h>
// After the COM headers (ks.h defines GUID_NULL as a macro).
#include <ks.h>
#include <ksmedia.h>

#include <chrono>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace {

using GetClassObject = HRESULT(STDAPICALLTYPE*)(REFCLSID, REFIID, LPVOID*);

struct Picture {
    std::vector<BYTE> bytes;
    UINT32 width = 0;
    UINT32 height = 0;
    [[nodiscard]] BYTE y(UINT32 x, UINT32 row) const { return bytes[std::size_t(row) * width + x]; }
    [[nodiscard]] BYTE u(UINT32 x, UINT32 row) const
    {
        return bytes[std::size_t(width) * height + std::size_t(row / 2) * width + (x / 2) * 2];
    }
    [[nodiscard]] BYTE v(UINT32 x, UINT32 row) const
    {
        return bytes[std::size_t(width) * height + std::size_t(row / 2) * width + (x / 2) * 2 + 1];
    }
};

class VirtualCameraTest : public ::testing::Test {
protected:
    void SetUp() override
    {
        // Shared memory of the test's own (read by the component in this process and by
        // SharedFrames::open below): a camera in use on this computer is left alone.
        SetEnvironmentVariableW(L"FUSION_VCAM_TEST_NAME", L"Local\\FusionLiveStudioVirtualCameraTest");
        m_library = LoadLibraryW(L"fusion_vcam.dll");
        ASSERT_NE(m_library, nullptr) << "fusion_vcam.dll next to the tests";
        auto getClassObject = reinterpret_cast<GetClassObject>(GetProcAddress(m_library, "DllGetClassObject"));
        ASSERT_NE(getClassObject, nullptr);
        CLSID clsid{};
        ASSERT_EQ(CLSIDFromString(fusion::vcam::kSourceClsid, &clsid), S_OK);
        ComPtr<IClassFactory> factory;
        ASSERT_EQ(getClassObject(clsid, IID_PPV_ARGS(&factory)), S_OK);
        ASSERT_EQ(factory->CreateInstance(nullptr, IID_PPV_ARGS(&m_activate)), S_OK);
        ASSERT_EQ(m_activate->ActivateObject(IID_PPV_ARGS(&m_source)), S_OK);
    }

    void TearDown() override
    {
        m_stream.Reset();
        if (m_activate) {
            m_activate->ShutdownObject();
        }
        m_source.Reset();
        m_activate.Reset();
        // The library stays loaded: the camera service does not unload it either while
        // its work queues may still run.
    }

    // Starts the stream in the given format (index into the stream's media types).
    void start(DWORD typeIndex)
    {
        ComPtr<IMFPresentationDescriptor> descriptor;
        ASSERT_EQ(m_source->CreatePresentationDescriptor(&descriptor), S_OK);
        BOOL selected = FALSE;
        ComPtr<IMFStreamDescriptor> stream;
        ASSERT_EQ(descriptor->GetStreamDescriptorByIndex(0, &selected, &stream), S_OK);
        ComPtr<IMFMediaTypeHandler> handler;
        ASSERT_EQ(stream->GetMediaTypeHandler(&handler), S_OK);
        ComPtr<IMFMediaType> type;
        ASSERT_EQ(handler->GetMediaTypeByIndex(typeIndex, &type), S_OK);
        ASSERT_EQ(handler->SetCurrentMediaType(type.Get()), S_OK);

        PROPVARIANT position;
        PropVariantInit(&position);
        ASSERT_EQ(m_source->Start(descriptor.Get(), nullptr, &position), S_OK);

        ComPtr<IMFMediaEvent> event;
        ASSERT_EQ(m_source->GetEvent(0, &event), S_OK);
        MediaEventType eventType = MEUnknown;
        event->GetType(&eventType);
        ASSERT_EQ(eventType, MENewStream);
        PROPVARIANT value;
        PropVariantInit(&value);
        ASSERT_EQ(event->GetValue(&value), S_OK);
        ASSERT_EQ(value.vt, VT_UNKNOWN);
        ASSERT_EQ(value.punkVal->QueryInterface(IID_PPV_ARGS(&m_stream)), S_OK);
        PropVariantClear(&value);
        ASSERT_EQ(m_source->GetEvent(0, &event), S_OK);
        event->GetType(&eventType);
        ASSERT_EQ(eventType, MESourceStarted);
        ASSERT_EQ(m_stream->GetEvent(0, &event), S_OK);
        event->GetType(&eventType);
        ASSERT_EQ(eventType, MEStreamStarted);
    }

    // Asks the stream for a sample and waits for it.
    Picture nextPicture(IUnknown* token = nullptr, LONGLONG* duration = nullptr, IUnknown** returnedToken = nullptr)
    {
        Picture picture;
        EXPECT_EQ(m_stream->RequestSample(token), S_OK);
        ComPtr<IMFMediaEvent> event;
        if (m_stream->GetEvent(0, &event) != S_OK) {
            return picture;
        }
        MediaEventType eventType = MEUnknown;
        event->GetType(&eventType);
        EXPECT_EQ(eventType, MEMediaSample);
        PROPVARIANT value;
        PropVariantInit(&value);
        event->GetValue(&value);
        ComPtr<IMFSample> sample;
        if (value.vt == VT_UNKNOWN) {
            value.punkVal->QueryInterface(IID_PPV_ARGS(&sample));
        }
        PropVariantClear(&value);
        if (!sample) {
            return picture;
        }
        if (duration) {
            sample->GetSampleDuration(duration);
        }
        if (returnedToken) {
            sample->GetUnknown(MFSampleExtension_Token, IID_PPV_ARGS(returnedToken));
        }
        ComPtr<IMFMediaBuffer> buffer;
        sample->ConvertToContiguousBuffer(&buffer);
        BYTE* data = nullptr;
        DWORD length = 0;
        buffer->Lock(&data, nullptr, &length);
        picture.bytes.assign(data, data + length);
        buffer->Unlock();
        return picture;
    }

    HMODULE m_library = nullptr;
    ComPtr<IMFActivate> m_activate;
    ComPtr<IMFMediaSource> m_source;
    ComPtr<IMFMediaStream> m_stream;
};

TEST_F(VirtualCameraTest, OffersAColourCaptureStreamIn1080pAnd720p)
{
    DWORD characteristics = 0;
    ASSERT_EQ(m_source->GetCharacteristics(&characteristics), S_OK);
    EXPECT_TRUE(characteristics & MFMEDIASOURCE_IS_LIVE);

    ComPtr<IMFPresentationDescriptor> descriptor;
    ASSERT_EQ(m_source->CreatePresentationDescriptor(&descriptor), S_OK);
    DWORD streams = 0;
    descriptor->GetStreamDescriptorCount(&streams);
    ASSERT_EQ(streams, 1u);
    BOOL selected = FALSE;
    ComPtr<IMFStreamDescriptor> stream;
    descriptor->GetStreamDescriptorByIndex(0, &selected, &stream);
    EXPECT_TRUE(selected);
    ComPtr<IMFMediaTypeHandler> handler;
    stream->GetMediaTypeHandler(&handler);
    DWORD types = 0;
    handler->GetMediaTypeCount(&types);
    ASSERT_EQ(types, 4u);
    const UINT32 expected[][3] = {{1920, 1080, 30}, {1280, 720, 30}, {1920, 1080, 60}, {1280, 720, 60}};
    for (DWORD i = 0; i < types; ++i) {
        ComPtr<IMFMediaType> type;
        handler->GetMediaTypeByIndex(i, &type);
        GUID subtype{};
        type->GetGUID(MF_MT_SUBTYPE, &subtype);
        EXPECT_EQ(subtype, MFVideoFormat_NV12);
        UINT32 width = 0;
        UINT32 height = 0;
        UINT32 numerator = 0;
        UINT32 denominator = 0;
        MFGetAttributeSize(type.Get(), MF_MT_FRAME_SIZE, &width, &height);
        MFGetAttributeRatio(type.Get(), MF_MT_FRAME_RATE, &numerator, &denominator);
        EXPECT_EQ(width, expected[i][0]);
        EXPECT_EQ(height, expected[i][1]);
        EXPECT_EQ(numerator / denominator, expected[i][2]);
    }

    ComPtr<IMFMediaSourceEx> sourceEx;
    ASSERT_EQ(m_source.As(&sourceEx), S_OK);
    ComPtr<IMFAttributes> attributes;
    ASSERT_EQ(sourceEx->GetStreamAttributes(0, &attributes), S_OK);
    GUID category{};
    attributes->GetGUID(MF_DEVICESTREAM_STREAM_CATEGORY, &category);
    EXPECT_EQ(category, PINNAME_VIDEO_CAPTURE);
    EXPECT_EQ(MFGetAttributeUINT32(attributes.Get(), MF_DEVICESTREAM_FRAMESERVER_SHARED, 0), 1u);
    EXPECT_EQ(sourceEx->GetStreamAttributes(1, &attributes), MF_E_INVALIDSTREAMNUMBER);
}

TEST_F(VirtualCameraTest, ShowsGreyUntilTheApplicationSendsThenItsPicture)
{
    start(1); // 1280 × 720 at 30 fps
    const Picture idle = nextPicture();
    ASSERT_EQ(idle.bytes.size(), 1280u * 720 * 3 / 2);
    EXPECT_EQ(idle.bytes[std::size_t(360) * 1280 + 640], 40);

    // The application side: the stream has created the shared memory.
    auto program = fusion::vcam::SharedFrames::open();
    ASSERT_TRUE(program) << "shared memory of the camera";
    EXPECT_TRUE(program->readerActive());
    std::vector<std::uint8_t> frame(std::size_t(1920) * 1080 * 3 / 2);
    const fusion::vcam::Nv12Picture picture{frame.data(), 1920, frame.data() + 1920 * 1080, 1920, 1920, 1080};
    fusion::vcam::fillNv12(picture, 200, 60, 180);
    program->write(picture);

    ComPtr<IMFAttributes> tokenObject;
    ASSERT_EQ(MFCreateAttributes(&tokenObject, 1), S_OK);
    ComPtr<IUnknown> token;
    ASSERT_EQ(tokenObject.As(&token), S_OK);
    LONGLONG duration = 0;
    ComPtr<IUnknown> returned;
    Picture shown = nextPicture(token.Get(), &duration, &returned);
    shown.width = 1280;
    shown.height = 720;
    ASSERT_EQ(shown.bytes.size(), 1280u * 720 * 3 / 2);
    EXPECT_EQ(shown.y(640, 360), 200);
    EXPECT_EQ(shown.u(640, 360), 60);
    EXPECT_EQ(shown.v(640, 360), 180);
    EXPECT_EQ(duration, 333333);
    EXPECT_EQ(returned.Get(), token.Get()) << "the request's token comes back with its sample";
}

TEST_F(VirtualCameraTest, SamplesComeAtTheChosenRate)
{
    start(0); // 1920 × 1080 at 30 fps
    nextPicture();
    const auto begin = std::chrono::steady_clock::now();
    for (int i = 0; i < 10; ++i) {
        ASSERT_EQ(nextPicture().bytes.size(), 1920u * 1080 * 3 / 2);
    }
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - begin);
    EXPECT_GE(elapsed.count(), 300);
    EXPECT_LT(elapsed.count(), 1000);
}

TEST(VirtualCameraListing, TheOwnCameraIsNotOfferedAsAnInput)
{
    using fusion::media::DeviceMonitor;
    EXPECT_TRUE(DeviceMonitor::isOwnVirtualCamera(QStringLiteral("Fusion Live Studio (Windows Virtual Camera)")));
    EXPECT_TRUE(DeviceMonitor::isOwnVirtualCamera(QStringLiteral("Fusion Live Studio")));
    EXPECT_FALSE(DeviceMonitor::isOwnVirtualCamera(QStringLiteral("OBSBOT Tiny 2 StreamCamera")));
    EXPECT_FALSE(DeviceMonitor::isOwnVirtualCamera(QStringLiteral("Fusion Live Studio Mini")));
}

TEST_F(VirtualCameraTest, StopAndShutdownEndTheStream)
{
    start(0);
    ASSERT_EQ(m_source->Stop(), S_OK);
    ComPtr<IMFMediaEvent> event;
    ASSERT_EQ(m_stream->GetEvent(0, &event), S_OK);
    MediaEventType type = MEUnknown;
    event->GetType(&type);
    EXPECT_EQ(type, MEStreamStopped);
    ASSERT_EQ(m_source->GetEvent(0, &event), S_OK);
    event->GetType(&type);
    EXPECT_EQ(type, MESourceStopped);
    EXPECT_EQ(m_stream->RequestSample(nullptr), MF_E_MEDIA_SOURCE_WRONGSTATE);

    ASSERT_EQ(m_activate->ShutdownObject(), S_OK);
    EXPECT_EQ(m_source->GetEvent(MF_EVENT_FLAG_NO_WAIT, &event), MF_E_SHUTDOWN);
    EXPECT_EQ(m_stream->RequestSample(nullptr), MF_E_SHUTDOWN);
}

} // namespace
