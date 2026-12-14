#include "gstreamer/device_in_use.h"

#import <AVFoundation/AVFoundation.h>

namespace fusion::media {

bool cameraInUseElsewhere(const QString& deviceId)
{
    if (deviceId.isEmpty()) {
        return false;
    }
    @autoreleasepool {
        AVCaptureDevice* device = [AVCaptureDevice deviceWithUniqueID:deviceId.toNSString()];
        return device != nil && device.isInUseByAnotherApplication;
    }
}

int cameraIndex(const QString& deviceId)
{
    if (deviceId.isEmpty()) {
        return -1;
    }
    @autoreleasepool {
        // The same list as avfvideosrc in GStreamer 1.28 (devicesWithMediaType, deprecated).
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
        NSArray<AVCaptureDevice*>* devices = [AVCaptureDevice devicesWithMediaType:AVMediaTypeVideo];
#pragma clang diagnostic pop
        NSString* wanted = deviceId.toNSString();
        for (NSUInteger i = 0; i < devices.count; ++i) {
            if ([devices[i].uniqueID isEqualToString:wanted]) {
                return static_cast<int>(i);
            }
        }
    }
    return -1;
}

} // namespace fusion::media
