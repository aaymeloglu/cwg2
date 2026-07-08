#include "assets/smk_video.h"

#include <stdexcept>
#include <string>

#include "smacker.h"

namespace cwg2 {

int smkDisplayHeight(int storedHeight, YScaleMode mode) {
    return mode == YScaleMode::None ? storedHeight : storedHeight * 2;
}

struct SmkVideo::Impl {
    smk s = nullptr;
    std::string name;
    unsigned long w = 0, h = 0, frames = 0;
    YScaleMode yscale = YScaleMode::None;
    unsigned long decoded = 0;
    double usf = 0;  // microseconds per frame
    std::optional<AudioTrack> track;
    bool audioTaken = false;
    enum class State { Unstarted, Playing, Done } state = State::Unstarted;
    ~Impl() {
        if (s) smk_close(s);
    }
};

SmkVideo::SmkVideo(const std::filesystem::path& path) : impl_(std::make_unique<Impl>()) {
    impl_->s = smk_open_file(path.string().c_str(), SMK_MODE_MEMORY);
    if (!impl_->s)
        throw std::runtime_error(path.string() + ": smk_open_file failed (not a Smacker file?)");
    impl_->name = path.string();

    unsigned long frame = 0;
    smk_info_all(impl_->s, &frame, &impl_->frames, &impl_->usf);
    if (impl_->frames == 0)
        throw std::runtime_error(path.string() + ": zero-frame Smacker file");
    // usf (microseconds per frame) divides fps(); a zero/negative value from a
    // corrupt header would make fps() blow up or hand callers a nonsense pace.
    // Reject at open so downstream pacing can trust fps() > 0.
    if (impl_->usf <= 0)
        throw std::runtime_error(path.string() + ": invalid frame rate");
    unsigned char yscale = 0;
    smk_info_video(impl_->s, &impl_->w, &impl_->h, &yscale);
    // SMK_FLAG_Y_INTERLACE (0x01) / SMK_FLAG_Y_DOUBLE (0x02): the frame is
    // stored half-height and must present doubled. INTRO2.SMK carries DOUBLE;
    // ignoring it renders the movie vertically squished (shellflow.md port bug 1).
    impl_->yscale = yscale == SMK_FLAG_Y_INTERLACE  ? YScaleMode::Interlace
                    : yscale == SMK_FLAG_Y_DOUBLE   ? YScaleMode::Double
                                                    : YScaleMode::None;
    smk_enable_video(impl_->s, 1);

    unsigned char mask = 0, channels[7] = {}, depth[7] = {};
    unsigned long rate[7] = {};
    smk_info_audio(impl_->s, &mask, channels, depth, rate);
    if (mask & ~1u)
        throw std::runtime_error(path.string() + ": audio tracks beyond track 0 (mask " +
                                 std::to_string(mask) + ") — unsupported assumption, investigate");
    if (mask & 1u) {
        impl_->track = AudioTrack{int(rate[0]), int(channels[0]), int(depth[0])};
        smk_enable_audio(impl_->s, 0, 1);
    }
}

SmkVideo::~SmkVideo() = default;
SmkVideo::SmkVideo(SmkVideo&&) noexcept = default;
SmkVideo& SmkVideo::operator=(SmkVideo&&) noexcept = default;

int SmkVideo::width() const { return int(impl_->w); }
int SmkVideo::height() const { return int(impl_->h); }
YScaleMode SmkVideo::yScaleMode() const { return impl_->yscale; }
int SmkVideo::displayHeight() const { return smkDisplayHeight(int(impl_->h), impl_->yscale); }
long SmkVideo::frameCount() const { return long(impl_->frames); }
double SmkVideo::fps() const { return 1e6 / impl_->usf; }  // usf > 0 guaranteed at open
std::optional<SmkVideo::AudioTrack> SmkVideo::audioTrack() const { return impl_->track; }

bool SmkVideo::nextFrame() {
    if (impl_->state == Impl::State::Done) return false;
    char r;
    if (impl_->state == Impl::State::Unstarted) {
        r = smk_first(impl_->s);
        impl_->state = Impl::State::Playing;
    } else {
        r = smk_next(impl_->s);
    }
    // smk_first/smk_next return the library's `char`; SMK_ERROR is the int -1.
    // Where `char` is unsigned (arm64/Apple Silicon) a bare `r == SMK_ERROR`
    // promotes r to 255 and never matches, so fold the sentinel to char first.
    if (r == static_cast<char>(SMK_ERROR)) {
        impl_->state = Impl::State::Done;
        throw std::runtime_error(impl_->name + ": smk decode error at frame " +
                                 std::to_string(impl_->decoded));
    }
    if (r == SMK_DONE) {
        impl_->state = Impl::State::Done;
        return false;
    }
    if (r == SMK_LAST) impl_->state = Impl::State::Done;  // this frame is valid; next call ends
    ++impl_->decoded;
    impl_->audioTaken = false;
    return true;
}

const uint8_t* SmkVideo::pixels() const { return smk_get_video(impl_->s); }

std::array<Color, 256> SmkVideo::palette() const {
    const unsigned char* p = smk_get_palette(impl_->s);
    std::array<Color, 256> out{};
    for (int i = 0; i < 256; ++i) out[i] = Color{p[i * 3], p[i * 3 + 1], p[i * 3 + 2]};
    return out;
}

std::vector<uint8_t> SmkVideo::takeAudio() {
    if (!impl_->track || impl_->audioTaken || impl_->state == Impl::State::Unstarted) return {};
    impl_->audioTaken = true;
    const unsigned char* a = smk_get_audio(impl_->s, 0);
    const unsigned long n = smk_get_audio_size(impl_->s, 0);
    return std::vector<uint8_t>(a, a + n);
}

}  // namespace cwg2
