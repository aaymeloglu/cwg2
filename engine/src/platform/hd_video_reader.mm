#include "platform/hd_video_reader.h"

#import <AVFoundation/AVFoundation.h>
#import <CoreMedia/CoreMedia.h>
#import <CoreVideo/CoreVideo.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <string>

// Compiled with -fobjc-arc: the Objective-C members below are released with Impl, inside a pool.

namespace cwg2 {

namespace {

NSArray<AVAssetTrack*>* loadTracksSync(AVURLAsset* asset, AVMediaType mediaType,
                                       std::string& loadErrorOut) {
    __block NSArray<AVAssetTrack*>* tracks = nil;
    __block NSString* loadError = nil;
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    [asset loadTracksWithMediaType:mediaType
                 completionHandler:^(NSArray<AVAssetTrack*>* loaded, NSError* error) {
                   tracks = loaded;
                   loadError = error.localizedDescription;
                   dispatch_semaphore_signal(done);
                 }];
    dispatch_semaphore_wait(done, DISPATCH_TIME_FOREVER);
    if (loadError) loadErrorOut = loadError.UTF8String;
    return tracks;
}

}  // namespace

struct HdVideoReader::Impl {
    AVAssetReader* reader = nil;
    AVAssetReaderTrackOutput* output = nil;
    AVAssetReaderTrackOutput* audioOutput = nil;
    CMSampleBufferRef sample = nullptr;  // the frame pixels() points into, base address locked
    CVPixelBufferRef image = nullptr;    // borrowed from `sample`
    bool primed = false;                 // the constructor decoded frame 0 to learn the size
    int width = 0, height = 0;           // frame 0's; later frames must match
    double fps = 0.0;
    std::optional<HdVideoReader::AudioTrack> audioTrack;
    uint64_t audioBytesDecoded = 0;
    bool audioEnded = false;
    std::string failure;

    void releaseFrame() {
        if (image) CVPixelBufferUnlockBaseAddress(image, kCVPixelBufferLock_ReadOnly);
        if (sample) CFRelease(sample);
        image = nullptr;
        sample = nullptr;
    }

    // The game's thread has no autorelease pool of its own and the player's loop never returns to a
    // run loop, so every Objective-C call that may autorelease runs inside a pool here.
    bool decode() {
        releaseFrame();
        @autoreleasepool {
            sample = [output copyNextSampleBuffer];
            if (!sample && reader.status == AVAssetReaderStatusFailed)
                failure = reader.error ? reader.error.localizedDescription.UTF8String : "decode failed";
        }
        if (!sample) return false;
        image = CMSampleBufferGetImageBuffer(sample);
        if (!image) {
            CFRelease(sample);
            sample = nullptr;
            failure = "a sample without an image";
            return false;
        }
        CVPixelBufferLockBaseAddress(image, kCVPixelBufferLock_ReadOnly);
        const int w = int(CVPixelBufferGetWidth(image)), h = int(CVPixelBufferGetHeight(image));
        if (width == 0) {
            width = w;
            height = h;
        } else if (w != width || h != height) {
            releaseFrame();  // the caller's texture is frame 0's size
            failure = "frame size changed";
            return false;
        }
        return true;
    }

    ~Impl() {
        @autoreleasepool {
            releaseFrame();
            [reader cancelReading];
            reader = nil;
            output = nil;
            audioOutput = nil;
        }
    }
};

HdVideoReader::HdVideoReader(const std::filesystem::path& file) : impl_(std::make_unique<Impl>()) {
    const std::string fail = "cannot read HD video " + file.string();
    if (!std::filesystem::is_regular_file(file)) throw std::runtime_error(fail + " (no such file)");
    std::string why;  // set inside the pool, thrown outside it so the pool always pops
    @autoreleasepool {
        NSURL* url = [NSURL fileURLWithFileSystemRepresentation:file.c_str()
                                                    isDirectory:NO
                                                  relativeToURL:nil];
        AVURLAsset* asset = [AVURLAsset URLAssetWithURL:url options:nil];

        std::string loadError;
        NSArray<AVAssetTrack*>* tracks = loadTracksSync(asset, AVMediaTypeVideo, loadError);
        NSError* error = nil;
        if (tracks.count == 0) {
            why = std::string(" (no video track: ") + (loadError.empty() ? "none" : loadError) +
                  "; a Git LFS pointer? run `git lfs pull`)";
        } else if (!(impl_->reader = [AVAssetReader assetReaderWithAsset:asset error:&error])) {
            why = std::string(" (") + (error ? error.localizedDescription.UTF8String : "no reader") + ")";
        } else {
            AVAssetTrack* videoTrack = tracks[0];
            double fps = double(videoTrack.nominalFrameRate);
            if (fps <= 0.0) {
                const CMTime minDur = videoTrack.minFrameDuration;
                if (CMTIME_IS_VALID(minDur)) {
                    const double sec = CMTimeGetSeconds(minDur);
                    if (sec > 0.0) fps = 1.0 / sec;
                }
            }
            if (fps <= 0.0) {
                why = " (unknown frame rate)";
            } else {
                impl_->fps = fps;
                NSDictionary* settings =
                    @{(id)kCVPixelBufferPixelFormatTypeKey : @(kCVPixelFormatType_32BGRA)};
                impl_->output = [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack:videoTrack
                                                                           outputSettings:settings];
                impl_->output.alwaysCopiesSampleData = NO;
                if (![impl_->reader canAddOutput:impl_->output]) {
                    why = " (cannot decode the video track)";
                } else {
                    [impl_->reader addOutput:impl_->output];

                    std::string audioLoadError;
                    NSArray<AVAssetTrack*>* audioTracks =
                        loadTracksSync(asset, AVMediaTypeAudio, audioLoadError);
                    if (audioTracks.count > 0) {
                        AVAssetTrack* audioTrack = audioTracks[0];
                        int sampleRate = 0;
                        int channels = 0;
                        for (id descObj in audioTrack.formatDescriptions) {
                            CMAudioFormatDescriptionRef desc = (__bridge CMAudioFormatDescriptionRef)descObj;
                            const AudioStreamBasicDescription* asbd =
                                CMAudioFormatDescriptionGetStreamBasicDescription(desc);
                            if (asbd && asbd->mSampleRate > 0 && asbd->mChannelsPerFrame > 0) {
                                sampleRate = int(std::lround(asbd->mSampleRate));
                                channels = int(asbd->mChannelsPerFrame);
                                break;
                            }
                        }
                        if (sampleRate > 0 && channels > 0) {
                            const int outChannels = std::min(channels, 2);
                            NSDictionary* audioSettings = @{
                                AVFormatIDKey : @(kAudioFormatLinearPCM),
                                AVLinearPCMBitDepthKey : @(16),
                                AVLinearPCMIsBigEndianKey : @(NO),
                                AVLinearPCMIsFloatKey : @(NO),
                                AVLinearPCMIsNonInterleaved : @(NO),
                                AVSampleRateKey : @(sampleRate),
                                AVNumberOfChannelsKey : @(outChannels),
                            };
                            impl_->audioOutput =
                                [AVAssetReaderTrackOutput assetReaderTrackOutputWithTrack:audioTrack
                                                                           outputSettings:audioSettings];
                            impl_->audioOutput.alwaysCopiesSampleData = NO;
                            if (![impl_->reader canAddOutput:impl_->audioOutput]) {
                                why = " (cannot decode the audio track)";
                            } else {
                                [impl_->reader addOutput:impl_->audioOutput];
                                impl_->audioTrack = AudioTrack{sampleRate, outChannels, 16};
                            }
                        }
                    }

                    if (why.empty() && ![impl_->reader startReading]) {
                        why = std::string(" (") +
                              (impl_->reader.error ? impl_->reader.error.localizedDescription.UTF8String
                                                   : "reader failed to start") + ")";
                    }
                }
            }
        }
    }
    if (!why.empty()) throw std::runtime_error(fail + why);
    if (!impl_->decode())
        throw std::runtime_error(fail + " (" + (impl_->failure.empty() ? "no frames" : impl_->failure) + ")");
    impl_->primed = true;
}

HdVideoReader::~HdVideoReader() = default;

int HdVideoReader::width() const { return impl_->width; }
int HdVideoReader::height() const { return impl_->height; }
double HdVideoReader::fps() const { return impl_->fps; }
std::optional<HdVideoReader::AudioTrack> HdVideoReader::audioTrack() const { return impl_->audioTrack; }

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

const std::string& HdVideoReader::failure() const { return impl_->failure; }

std::vector<uint8_t> HdVideoReader::readAudioUntil(double upToSeconds) {
    std::vector<uint8_t> out;
    if (!impl_->audioOutput || !impl_->audioTrack || impl_->audioEnded) return out;
    const double bytesPerSec =
        double(impl_->audioTrack->sampleRate) * impl_->audioTrack->channels * (impl_->audioTrack->bitsPerSample / 8);
    const uint64_t targetBytes =
        upToSeconds < 0.0 ? std::numeric_limits<uint64_t>::max()
                          : uint64_t(std::ceil(std::max(0.0, upToSeconds) * bytesPerSec));
    @autoreleasepool {
        while (impl_->audioBytesDecoded < targetBytes) {
            CMSampleBufferRef buf = [impl_->audioOutput copyNextSampleBuffer];
            if (!buf) {
                impl_->audioEnded = true;
                break;
            }
            CMBlockBufferRef block = CMSampleBufferGetDataBuffer(buf);
            if (block) {
                const size_t len = CMBlockBufferGetDataLength(block);
                if (len > 0) {
                    const size_t offset = out.size();
                    out.resize(offset + len);
                    if (CMBlockBufferCopyDataBytes(block, 0, len, out.data() + offset) == kCMBlockBufferNoErr) {
                        impl_->audioBytesDecoded += len;
                    } else {
                        out.resize(offset);
                        impl_->audioEnded = true;
                        CFRelease(buf);
                        break;
                    }
                }
            }
            CFRelease(buf);
        }
    }
    return out;
}

}  // namespace cwg2
