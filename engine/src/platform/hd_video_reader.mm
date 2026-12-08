#include "platform/hd_video_reader.h"

#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>

#include <stdexcept>
#include <string>

// Compiled with -fobjc-arc: the Objective-C members below are released with Impl.

namespace cwg2 {

struct HdVideoReader::Impl {
    AVAssetReader* reader = nil;
    AVAssetReaderTrackOutput* output = nil;
    CMSampleBufferRef sample = nullptr;  // the frame pixels() points into, base address locked
    CVPixelBufferRef image = nullptr;    // borrowed from `sample`
    bool primed = false;                 // the constructor decoded frame 0 to learn the size
    int width = 0, height = 0;

    void releaseFrame() {
        if (image) CVPixelBufferUnlockBaseAddress(image, kCVPixelBufferLock_ReadOnly);
        if (sample) CFRelease(sample);
        image = nullptr;
        sample = nullptr;
    }

    bool decode() {
        releaseFrame();
        @autoreleasepool {
            // The player's loop never returns to a run loop, so drain per frame.
            sample = [output copyNextSampleBuffer];
        }
        if (!sample) return false;
        image = CMSampleBufferGetImageBuffer(sample);
        if (!image) {
            CFRelease(sample);
            sample = nullptr;
            return false;
        }
        CVPixelBufferLockBaseAddress(image, kCVPixelBufferLock_ReadOnly);
        width = int(CVPixelBufferGetWidth(image));
        height = int(CVPixelBufferGetHeight(image));
        return true;
    }

    ~Impl() {
        releaseFrame();
        [reader cancelReading];
    }
};

HdVideoReader::HdVideoReader(const std::filesystem::path& file) : impl_(std::make_unique<Impl>()) {
    const std::string fail = "cannot read HD video " + file.string();
    const char* why = nullptr;  // set inside the pool, thrown outside it so the pool always pops
    @autoreleasepool {
        NSURL* url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:file.c_str()]];
        AVURLAsset* asset = [AVURLAsset URLAssetWithURL:url options:nil];

        __block NSArray<AVAssetTrack*>* tracks = nil;
        dispatch_semaphore_t done = dispatch_semaphore_create(0);
        [asset loadTracksWithMediaType:AVMediaTypeVideo
                     completionHandler:^(NSArray<AVAssetTrack*>* loaded, NSError*) {
                       tracks = loaded;
                       dispatch_semaphore_signal(done);
                     }];
        dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
        if (tracks.count == 0) {
            why = " (no video track; a Git LFS pointer? run `git lfs pull`)";
        } else {
            impl_->reader = [AVAssetReader assetReaderWithAsset:asset error:nil];
            if (impl_->reader) {
                NSDictionary* settings =
                    @{(id)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_32BGRA)};
                impl_->output = [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack:tracks[0]
                                                                           outputSettings:settings];
                impl_->output.alwaysCopiesSampleData = NO;
                [impl_->reader addOutput:impl_->output];
            }
            if (!impl_->reader || ![impl_->reader startReading]) why = " (reader failed to start)";
        }
    }
    if (why) throw std::runtime_error(fail + why);
    if (!impl_->decode()) throw std::runtime_error(fail + " (no frames)");
    impl_->primed = true;
}

HdVideoReader::~HdVideoReader() = default;

int HdVideoReader::width() const { return impl_->width; }
int HdVideoReader::height() const { return impl_->height; }

bool HdVideoReader::nextFrame() {
    if (impl_->primed) {
        impl_->primed = false;
        return true;
    }
    return impl_->decode();
}

const uint8_t* HdVideoReader::pixels() const {
    return impl_->image ? static_cast<const uint8_t*>(CVPixelBufferGetBaseAddress(impl_->image))
                        : nullptr;
}

int HdVideoReader::pitch() const {
    return impl_->image ? int(CVPixelBufferGetBytesPerRow(impl_->image)) : 0;
}

}  // namespace cwg2
