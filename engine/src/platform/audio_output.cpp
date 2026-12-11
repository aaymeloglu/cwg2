#include "platform/audio_output.h"

#include <stdexcept>
#include <string>

namespace cwg2::sdl {

AudioOutput::AudioOutput(int sampleRate, int channels, int bitsPerSample) {
    if (channels != 1 && channels != 2)
        throw std::runtime_error("AudioOutput: unsupported channel count " +
                                 std::to_string(channels));
    SDL_AudioSpec want{};
    want.freq = sampleRate;
    want.channels = static_cast<Uint8>(channels);
    want.samples = 2048;
    if (bitsPerSample == 8) {
        want.format = AUDIO_U8;
    } else if (bitsPerSample == 16) {
        want.format = AUDIO_S16LSB;
    } else {
        throw std::runtime_error("AudioOutput: unsupported bits/sample " +
                                 std::to_string(bitsPerSample));
    }
    SDL_AudioSpec have{};
    dev_ = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);  // 0: no format changes
    if (dev_ == 0)
        throw std::runtime_error(std::string("SDL_OpenAudioDevice failed: ") + SDL_GetError());
}

AudioOutput::~AudioOutput() { SDL_CloseAudioDevice(dev_); }

void AudioOutput::queue(const uint8_t* data, size_t bytes) {
    if (SDL_QueueAudio(dev_, data, static_cast<Uint32>(bytes)) != 0)
        throw std::runtime_error(std::string("SDL_QueueAudio failed: ") + SDL_GetError());
}

size_t AudioOutput::queuedBytes() const { return SDL_GetQueuedAudioSize(dev_); }

void AudioOutput::clearQueued() { SDL_ClearQueuedAudio(dev_); }

void AudioOutput::pause(bool paused) { SDL_PauseAudioDevice(dev_, paused ? 1 : 0); }

}  // namespace cwg2::sdl
