#include "capture/screen_capture_kit.h"

#include "application/input_definition.h"
#include "core/logging.h"

#include <QCoreApplication>
#include <QPointer>

#import <AppKit/AppKit.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>

#include <algorithm>
#include <cmath>
#include <mutex>
#include <vector>

using fusion::media::CapturableWindow;
using fusion::media::WindowCapturer;
using fusion::media::WindowCaptureRequest;

namespace {

QString text(NSString* string)
{
    return string ? QString::fromNSString(string) : QString();
}

int even(double value)
{
    return std::max(2, static_cast<int>(std::lround(value / 2.0)) * 2);
}

// Size in pixels for a window, scaled down to fit.
QSize fitted(double width, double height, QSize limit)
{
    const double scale = std::min({1.0, limit.width() / width, limit.height() / height});
    return {even(width * scale), even(height * scale)};
}

double screenScale()
{
    double scale = 1.0;
    for (NSScreen* screen in NSScreen.screens) {
        scale = std::max(scale, static_cast<double>(screen.backingScaleFactor));
    }
    return scale;
}

// State shared with the capture thread.
struct Handlers {
    std::mutex mutex;
    WindowCapturer::PictureHandler pictures;
    WindowCapturer::SoundHandler sound;
};

} // namespace

// Receives the samples of one stream on its queue.
@interface FusionStreamOutput : NSObject <SCStreamOutput, SCStreamDelegate> {
@public
    std::shared_ptr<Handlers> handlers;
    std::function<void(QString)> stopped;
    std::function<void(QSize)> resized;
    QSize limit;
    QSize configured;
    std::vector<float> interleaved;
}
@end

@implementation FusionStreamOutput

- (void)stream:(SCStream*)stream didOutputSampleBuffer:(CMSampleBufferRef)sample ofType:(SCStreamOutputType)type
{
    if (!CMSampleBufferIsValid(sample)) {
        return;
    }
    if (type == SCStreamOutputTypeScreen) {
        [self picture:sample];
    } else if (type == SCStreamOutputTypeAudio) {
        [self sound:sample];
    }
}

- (void)picture:(CMSampleBufferRef)sample
{
    CFArrayRef list = CMSampleBufferGetSampleAttachmentsArray(sample, false);
    if (!list || CFArrayGetCount(list) == 0) {
        return;
    }
    NSDictionary* info = (__bridge NSDictionary*)CFArrayGetValueAtIndex(list, 0);
    if ([info[SCStreamFrameInfoStatus] integerValue] != SCFrameStatusComplete) {
        return; // idle: nothing changed; suspended: minimized
    }
    CVImageBufferRef image = CMSampleBufferGetImageBuffer(sample);
    if (!image || CVPixelBufferGetPixelFormatType(image) != kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange) {
        return;
    }
    // The window fills the surface from the top left; after a resize it may cover only a
    // part of it until the stream has its new size.
    const int surfaceWidth = static_cast<int>(CVPixelBufferGetWidth(image));
    const int surfaceHeight = static_cast<int>(CVPixelBufferGetHeight(image));
    int width = surfaceWidth;
    int height = surfaceHeight;
    CGRect content = CGRectZero;
    const double scaleFactor = [info[SCStreamFrameInfoScaleFactor] doubleValue];
    const double contentScale = [info[SCStreamFrameInfoContentScale] doubleValue];
    if (info[SCStreamFrameInfoContentRect] && scaleFactor > 0 && contentScale > 0 &&
        CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)info[SCStreamFrameInfoContentRect], &content) &&
        content.size.width > 1 && content.size.height > 1) {
        width = std::min(surfaceWidth, even(content.size.width * scaleFactor));
        height = std::min(surfaceHeight, even(content.size.height * scaleFactor));
        const QSize wanted = fitted(content.size.width / contentScale * scaleFactor,
                                    content.size.height / contentScale * scaleFactor, limit);
        if (std::abs(wanted.width() - configured.width()) > 2 || std::abs(wanted.height() - configured.height()) > 2) {
            configured = wanted;
            if (resized) {
                resized(wanted);
            }
        }
    }
    std::lock_guard lock(handlers->mutex);
    if (!handlers->pictures || CVPixelBufferLockBaseAddress(image, kCVPixelBufferLock_ReadOnly) != kCVReturnSuccess) {
        return;
    }
    WindowCapturer::Picture picture;
    picture.luma = static_cast<const std::uint8_t*>(CVPixelBufferGetBaseAddressOfPlane(image, 0));
    picture.chroma = static_cast<const std::uint8_t*>(CVPixelBufferGetBaseAddressOfPlane(image, 1));
    picture.lumaStride = CVPixelBufferGetBytesPerRowOfPlane(image, 0);
    picture.chromaStride = CVPixelBufferGetBytesPerRowOfPlane(image, 1);
    picture.width = width & ~1;
    picture.height = height & ~1;
    if (picture.luma && picture.chroma && picture.width > 0 && picture.height > 0) {
        handlers->pictures(picture);
    }
    CVPixelBufferUnlockBaseAddress(image, kCVPixelBufferLock_ReadOnly);
}

- (void)sound:(CMSampleBufferRef)sample
{
    const AudioStreamBasicDescription* format =
        CMAudioFormatDescriptionGetStreamBasicDescription(CMSampleBufferGetFormatDescription(sample));
    if (!format || format->mBitsPerChannel != 32 || !(format->mFormatFlags & kAudioFormatFlagIsFloat)) {
        return;
    }
    AudioBufferList buffers[4]; // room for up to eight buffers
    CMBlockBufferRef block = nullptr;
    if (CMSampleBufferGetAudioBufferListWithRetainedBlockBuffer(sample, nullptr, &buffers[0], sizeof(buffers), nullptr, nullptr,
                                                                kCMSampleBufferFlag_AudioBufferList_Assure16ByteAlignment,
                                                                &block) != noErr) {
        return;
    }
    const int frames = static_cast<int>(CMSampleBufferGetNumSamples(sample));
    const AudioBufferList& audio = buffers[0];
    const float* left = static_cast<const float*>(audio.mBuffers[0].mData);
    const bool planar = audio.mNumberBuffers > 1;
    const float* right = planar ? static_cast<const float*>(audio.mBuffers[1].mData) : nullptr;
    const int channels = planar ? 1 : static_cast<int>(audio.mBuffers[0].mNumberChannels);
    if (left && frames > 0 && channels > 0) {
        interleaved.resize(static_cast<std::size_t>(frames) * 2);
        for (int i = 0; i < frames; ++i) {
            interleaved[static_cast<std::size_t>(i) * 2] = left[i * channels];
            interleaved[static_cast<std::size_t>(i) * 2 + 1] = right ? right[i] : left[i * channels + (channels > 1 ? 1 : 0)];
        }
        std::lock_guard lock(handlers->mutex);
        if (handlers->sound) {
            handlers->sound(interleaved.data(), frames);
        }
    }
    CFRelease(block);
}

- (void)stream:(SCStream*)stream didStopWithError:(NSError*)error
{
    if (stopped) {
        stopped(text(error.localizedDescription));
    }
}

@end

namespace fusion::capture {

namespace {

// Runs on the UI thread if the object is still there.
template <typename Object, typename Function>
void onUiThread(QPointer<Object> object, Function function)
{
    QMetaObject::invokeMethod(
        QCoreApplication::instance(),
        [object, function]() {
            if (object) {
                function(object.data());
            }
        },
        Qt::QueuedConnection);
}

bool isOrdinaryWindow(SCWindow* window)
{
    return window.windowLayer == 0 && window.title.length > 0 && window.owningApplication.bundleIdentifier.length > 0 &&
           window.frame.size.width >= 100 && window.frame.size.height >= 60 &&
           window.owningApplication.processID != NSProcessInfo.processInfo.processIdentifier;
}

class Capturer final : public WindowCapturer {
public:
    explicit Capturer(WindowCaptureRequest request) : m_request(std::move(request)) {}
    ~Capturer() override { Capturer::stop(); }

    void start(PictureHandler pictures, SoundHandler sound) override
    {
        if (!CGPreflightScreenCaptureAccess()) {
            fail(QCoreApplication::translate("ScreenCaptureKit",
                                             "Allow Fusion Live Studio in System Settings › Privacy & Security › Screen & "
                                             "System Audio Recording, then restart it."));
            return;
        }
        m_handlers = std::make_shared<Handlers>();
        m_handlers->pictures = std::move(pictures);
        m_handlers->sound = std::move(sound);
        const quint64 generation = ++m_generation;
        const QPointer<Capturer> self(this);
        [SCShareableContent getShareableContentExcludingDesktopWindows:YES
                                                   onScreenWindowsOnly:NO
                                                     completionHandler:^(SCShareableContent* content, NSError* error) {
                                                       const QString problem = text(error.localizedDescription);
                                                       onUiThread(self, [=](Capturer* capturer) {
                                                           if (capturer->m_generation == generation) {
                                                               capturer->open(content, problem);
                                                           }
                                                       });
                                                     }];
    }

    void stop() override
    {
        ++m_generation;
        if (m_handlers) {
            // Waits for a running handler; none is called afterwards.
            std::lock_guard lock(m_handlers->mutex);
            m_handlers->pictures = nullptr;
            m_handlers->sound = nullptr;
        }
        m_handlers.reset();
        if (m_stream) {
            [m_stream stopCaptureWithCompletionHandler:^(NSError*){
            }];
            m_stream = nil;
        }
        m_output = nil;
    }

private:
    void fail(const QString& message)
    {
        // Not from within start(): the caller is still setting up.
        onUiThread(QPointer<Capturer>(this), [message](Capturer* capturer) {
            capturer->stop();
            emit capturer->failed(message);
        });
    }

    SCStreamConfiguration* configuration(QSize size) const
    {
        SCStreamConfiguration* config = [[SCStreamConfiguration alloc] init];
        config.width = static_cast<size_t>(size.width());
        config.height = static_cast<size_t>(size.height());
        config.pixelFormat = kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange;
        config.colorMatrix = kCVImageBufferYCbCrMatrix_ITU_R_709_2;
        config.minimumFrameInterval = CMTimeMake(1, m_request.fps);
        config.queueDepth = 4;
        config.scalesToFit = YES;
        config.showsCursor = m_request.cursor;
        if (@available(macOS 14.0, *)) {
            config.ignoreShadowsSingleWindow = YES;
        }
        config.capturesAudio = m_request.sound;
        config.sampleRate = 48000;
        config.channelCount = 2;
        config.excludesCurrentProcessAudio = YES;
        return config;
    }

    void open(SCShareableContent* content, const QString& problem)
    {
        SCWindow* found = nil;
        bool exact = false;
        for (SCWindow* window in content.windows) {
            if (!isOrdinaryWindow(window) || text(window.owningApplication.bundleIdentifier) != m_request.app) {
                continue;
            }
            const QString title = text(window.title);
            if (title == m_request.title && !exact) {
                found = window;
                exact = true;
            } else if (!found && application::matchesWindowTitle(m_request.title, title)) {
                found = window;
            }
        }
        if (!found) {
            // No title: the status is logged, and titles hold names and e-mail addresses.
            fail(problem.isEmpty() ? QCoreApplication::translate("ScreenCaptureKit", "The window is not open; waiting for it.")
                                   : problem);
            return;
        }
        const double scale = screenScale();
        const QSize size = fitted(found.frame.size.width * scale, found.frame.size.height * scale, m_request.maxSize);
        const QPointer<Capturer> self(this);
        const quint64 generation = m_generation;
        m_output = [[FusionStreamOutput alloc] init];
        m_output->handlers = m_handlers;
        m_output->limit = m_request.maxSize;
        m_output->configured = size;
        m_output->stopped = [self, generation](const QString& reason) {
            onUiThread(self, [generation, reason](Capturer* capturer) {
                if (capturer->m_generation == generation) {
                    qCInfo(lcMedia).noquote() << "Window capture ended:" << reason;
                    capturer->fail(QCoreApplication::translate("ScreenCaptureKit", "The window was closed; waiting for it."));
                }
            });
        };
        m_output->resized = [self, generation](QSize wanted) {
            onUiThread(self, [generation, wanted](Capturer* capturer) {
                if (capturer->m_generation == generation && capturer->m_stream) {
                    [capturer->m_stream updateConfiguration:capturer->configuration(wanted)
                                          completionHandler:^(NSError*){
                                          }];
                }
            });
        };
        SCContentFilter* filter = [[SCContentFilter alloc] initWithDesktopIndependentWindow:found];
        m_stream = [[SCStream alloc] initWithFilter:filter configuration:configuration(size) delegate:m_output];
        dispatch_queue_t queue = dispatch_queue_create("fusion.window-capture", DISPATCH_QUEUE_SERIAL);
        NSError* error = nil;
        bool ready = [m_stream addStreamOutput:m_output type:SCStreamOutputTypeScreen sampleHandlerQueue:queue error:&error];
        if (ready && m_request.sound) {
            ready = [m_stream addStreamOutput:m_output type:SCStreamOutputTypeAudio sampleHandlerQueue:queue error:&error];
        }
        if (!ready) {
            fail(text(error.localizedDescription));
            return;
        }
        qCInfo(lcMedia).noquote() << "Capturing a window of" << m_request.app << size.width() << "x" << size.height();
        [m_stream startCaptureWithCompletionHandler:^(NSError* startError) {
          if (startError) {
              const QString reason = text(startError.localizedDescription);
              onUiThread(self, [generation, reason](Capturer* capturer) {
                  if (capturer->m_generation == generation) {
                      capturer->fail(reason);
                  }
              });
          }
        }];
    }

    WindowCaptureRequest m_request;
    std::shared_ptr<Handlers> m_handlers;
    quint64 m_generation = 0; // answers of an earlier start are ignored
    SCStream* m_stream = nil;
    FusionStreamOutput* m_output = nil;
};

} // namespace

std::unique_ptr<WindowCapturer> ScreenCaptureKit::create(const WindowCaptureRequest& request)
{
    return std::make_unique<Capturer>(request);
}

void ScreenCaptureKit::listWindows(WindowList done)
{
    if (!CGPreflightScreenCaptureAccess() && !CGRequestScreenCaptureAccess()) {
        done(core::makeError(core::ErrorCode::InvalidArgument, "media.capture",
                             QCoreApplication::translate("ScreenCaptureKit", "macOS does not allow Fusion Live Studio to capture windows yet."),
                             QCoreApplication::translate("ScreenCaptureKit",
                                                         "Switch it on in System Settings › Privacy & Security › Screen & System "
                                                         "Audio Recording, then restart Fusion Live Studio. If it is already on, "
                                                         "remove it from that list with the − button first, then add it again.")));
        return;
    }
    [SCShareableContent getShareableContentExcludingDesktopWindows:YES
                                               onScreenWindowsOnly:NO
                                                 completionHandler:^(SCShareableContent* content, NSError* error) {
                                                   QList<CapturableWindow> windows;
                                                   for (SCWindow* window in content.windows) {
                                                       if (isOrdinaryWindow(window)) {
                                                           windows.append({text(window.owningApplication.bundleIdentifier),
                                                                           text(window.owningApplication.applicationName),
                                                                           text(window.title),
                                                                           QSize(static_cast<int>(window.frame.size.width),
                                                                                 static_cast<int>(window.frame.size.height))});
                                                       }
                                                   }
                                                   const QString problem = text(error.localizedDescription);
                                                   QMetaObject::invokeMethod(
                                                       QCoreApplication::instance(),
                                                       [done, windows, problem]() {
                                                           if (!problem.isEmpty() && windows.isEmpty()) {
                                                               done(core::makeError(core::ErrorCode::IoError, "media.capture", problem));
                                                           } else {
                                                               done(windows);
                                                           }
                                                       },
                                                       Qt::QueuedConnection);
                                                 }];
}

} // namespace fusion::capture
