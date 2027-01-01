// raw_export.cpp - WAV (incl. RF64) and FLAC export encoder (T030, FR-011/FR-012).
//
// Dependency-free WAV writer incl. RF64 for >4 GiB. FLAC uses JUCE's encoder,
// which only GUI builds link; rate conversion uses FFmpeg's swresample. Builds
// without them return a clear error instead of a wrong file.
//
// Never normalizes stems individually; raw exports carry the source samples
// unchanged. Identical settings (format/rate/depth) across a set.
#include "Export/raw_export.h"

#include "Audio/resample.h"

#if defined(MM_HAVE_JUCE_FLAC)
#include <juce_audio_formats/juce_audio_formats.h>
#endif

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>

namespace mm {
namespace {

constexpr const char* kCancelled = "cancelled";

int bytes_per_sample(ExportDepth d) {
    switch (d) {
        case ExportDepth::bit16: return 2;
        case ExportDepth::bit24: return 3;
        case ExportDepth::bit32_float: return 4;
    }
    return 2;
}
bool is_float(ExportDepth d) { return d == ExportDepth::bit32_float; }

void put_le16(std::vector<std::uint8_t>& b, std::uint16_t v) {
    b.push_back(static_cast<std::uint8_t>(v & 0xff));
    b.push_back(static_cast<std::uint8_t>((v >> 8) & 0xff));
}
void put_le32(std::vector<std::uint8_t>& b, std::uint32_t v) {
    b.push_back(static_cast<std::uint8_t>(v & 0xff));
    b.push_back(static_cast<std::uint8_t>((v >> 8) & 0xff));
    b.push_back(static_cast<std::uint8_t>((v >> 16) & 0xff));
    b.push_back(static_cast<std::uint8_t>((v >> 24) & 0xff));
}
void put_le64(std::vector<std::uint8_t>& b, std::uint64_t v) {
    for (int i = 0; i < 8; ++i) b.push_back(static_cast<std::uint8_t>((v >> (8 * i)) & 0xff));
}
void put_str(std::vector<std::uint8_t>& b, const char* s) {
    for (int i = 0; i < 4; ++i) b.push_back(static_cast<std::uint8_t>(s[i]));
}

// Convert float -> raw sample bits (no dither). 24-bit stored sign-extended 32.
std::uint32_t sample_bits(float x, ExportDepth d) {
    float clamped = std::clamp(x, -1.0f, 1.0f);
    if (d == ExportDepth::bit16) {
        std::int32_t v = static_cast<std::int32_t>(clamped * 32767.0f);
        return static_cast<std::uint32_t>(static_cast<std::uint16_t>(v));
    }
    std::int32_t v = static_cast<std::int32_t>(clamped * 8388607.0f);
    return static_cast<std::uint32_t>(static_cast<std::int32_t>(v & 0xFFFFFF | (v < 0 ? 0xFF000000 : 0)));
}

void append_sample(std::vector<std::uint8_t>& out, float x, ExportDepth d) {
    if (is_float(d)) {
        std::uint32_t bits; // float carries peaks over full scale unchanged
        std::memcpy(&bits, &x, sizeof bits);
        put_le32(out, bits);
        return;
    }
    std::uint32_t v = sample_bits(x, d);
    int bps = bytes_per_sample(d);
    for (int i = 0; i < bps; ++i) out.push_back(static_cast<std::uint8_t>((v >> (8 * i)) & 0xff));
}

// One output file that takes interleaved audio in pieces. Each returns false with
// `err` set when it fails.
class Encoder {
public:
    virtual ~Encoder() = default;
    virtual bool open(std::string& err) = 0;
    virtual bool write(const float* samples, std::size_t frames, std::string& err) = 0;
    virtual bool finish(std::string& err) = 0;
};

#if defined(MM_HAVE_JUCE_FLAC)
class FlacEncoder final : public Encoder {
public:
    FlacEncoder(std::filesystem::path out, FrameRate rate, ExportDepth depth)
        : out_(std::move(out)), rate_(rate), depth_(depth), bits_(depth == ExportDepth::bit16 ? 16 : 24) {}
    bool open(std::string& err) override {
        juce::File file(juce::String::fromUTF8(out_.string().c_str()));
        auto stream = std::make_unique<juce::FileOutputStream>(file);
        if (stream->failedToOpen()) { err = "cannot open output file: " + out_.string(); return false; }
        juce::FlacAudioFormat format;
        writer_.reset(format.createWriterFor(stream.get(), static_cast<double>(rate_), 2, bits_, {}, 0));
        if (!writer_) { err = "FLAC cannot store " + std::to_string(rate_) + " Hz."; return false; }
        stream.release(); // owned by the writer
        return true;
    }
    bool write(const float* samples, std::size_t frames, std::string& err) override {
        // Same sample values as the WAV writer, left-justified as JUCE expects.
        for (std::size_t pos = 0; pos < frames; pos += kChunk) {
            const std::size_t n = std::min(kChunk, frames - pos);
            for (std::size_t c = 0; c < 2; ++c)
                for (std::size_t i = 0; i < n; ++i)
                    planes_[c][i] = static_cast<int>(sample_bits(samples[(pos + i) * 2 + c], depth_) << (32 - bits_));
            const int* ptrs[3] = {planes_[0].data(), planes_[1].data(), nullptr};
            if (!writer_->write(ptrs, static_cast<int>(n))) { err = "write failed: " + out_.string(); return false; }
        }
        return true;
    }
    bool finish(std::string&) override { writer_.reset(); return true; }

private:
    static constexpr std::size_t kChunk = 4096;
    std::filesystem::path out_;
    FrameRate rate_;
    ExportDepth depth_;
    int bits_;
    std::unique_ptr<juce::AudioFormatWriter> writer_;
    std::vector<int> planes_[2] = {std::vector<int>(kChunk), std::vector<int>(kChunk)};
};
#endif

class WavEncoder final : public Encoder {
public:
    WavEncoder(std::filesystem::path out, FrameRate rate, ExportDepth depth, int channels, FrameCount frames, bool force_rf64)
        : out_(std::move(out)), rate_(rate), depth_(depth), channels_(channels), frames_(frames),
          rf64_(force_rf64 || needs_rf64(frames, rate, channels, depth)) {}

    bool open(std::string& err) override {
        const std::uint16_t block_align = static_cast<std::uint16_t>(channels_ * bytes_per_sample(depth_));
        const std::uint64_t data_size = frames_ * block_align;
        pad_ = data_size % 2 != 0; // chunks have an even length
        // Everything after the first 8 bytes. ds64 adds a 28-byte chunk with its 8-byte header.
        const std::uint64_t riff_size = 4 + (rf64_ ? 8 + 28 : 0) + 8 + 16 + 8 + data_size + (pad_ ? 1 : 0);
        put_str(bytes_, rf64_ ? "RF64" : "RIFF");
        put_le32(bytes_, rf64_ ? 0xFFFFFFFFu : static_cast<std::uint32_t>(riff_size));
        put_str(bytes_, "WAVE");
        if (rf64_) { // the real sizes; the 32-bit fields hold 0xFFFFFFFF (EBU Tech 3306)
            put_str(bytes_, "ds64");
            put_le32(bytes_, 28);
            put_le64(bytes_, riff_size);
            put_le64(bytes_, data_size);
            put_le64(bytes_, frames_);
            put_le32(bytes_, 0); // no further chunk sizes
        }
        put_str(bytes_, "fmt ");
        put_le32(bytes_, 16);
        put_le16(bytes_, is_float(depth_) ? 3 : 1);
        put_le16(bytes_, static_cast<std::uint16_t>(channels_));
        put_le32(bytes_, static_cast<std::uint32_t>(rate_));
        put_le32(bytes_, static_cast<std::uint32_t>(rate_) * block_align);
        put_le16(bytes_, block_align);
        put_le16(bytes_, static_cast<std::uint16_t>(bytes_per_sample(depth_) * 8));
        put_str(bytes_, "data");
        put_le32(bytes_, rf64_ ? 0xFFFFFFFFu : static_cast<std::uint32_t>(data_size));
        f_.open(out_, std::ios::binary | std::ios::trunc);
        if (!f_) { err = "cannot open output file: " + out_.string(); return false; }
        return flush(err);
    }
    bool write(const float* samples, std::size_t frames, std::string& err) override {
        for (std::size_t i = 0; i < frames * static_cast<std::size_t>(channels_); ++i) append_sample(bytes_, samples[i], depth_);
        return flush(err);
    }
    bool finish(std::string& err) override {
        if (pad_) f_.put('\0');
        f_.close();
        if (!f_) err = "write failed: " + out_.string();
        return static_cast<bool>(f_);
    }

private:
    bool flush(std::string& err) {
        f_.write(reinterpret_cast<const char*>(bytes_.data()), static_cast<std::streamsize>(bytes_.size()));
        bytes_.clear();
        if (!f_) err = "write failed: " + out_.string();
        return static_cast<bool>(f_);
    }

    std::filesystem::path out_;
    FrameRate rate_;
    ExportDepth depth_;
    int channels_;
    FrameCount frames_;
    bool rf64_, pad_ = false;
    std::vector<std::uint8_t> bytes_;
    std::ofstream f_;
};

} // namespace

bool write_one_wav(const ChannelData& data, FrameRate rate, ExportDepth depth,
                   const std::filesystem::path& out, std::string& err, bool force_rf64,
                   CancelFlag cancel) {
    if ((data.channels != 1 && data.channels != 2) || data.samples.empty()) {
        err = "invalid channel data";
        return false;
    }
    const auto channels = static_cast<std::size_t>(data.channels);
    const std::size_t frames = data.samples.size() / channels;
    WavEncoder wav(out, rate, depth, data.channels, frames, force_rf64);
    if (!wav.open(err)) return false;
    for (std::size_t pos = 0; pos < frames; pos += kPieceFrames) {
        if (is_cancelled(cancel)) { err = kCancelled; return false; }
        if (!wav.write(&data.samples[pos * channels], std::min(kPieceFrames, frames - pos), err)) return false;
    }
    return wav.finish(err);
}

bool flac_export_available() {
#if defined(MM_HAVE_JUCE_FLAC)
    return true;
#else
    return false;
#endif
}

bool rate_conversion_available() {
#if defined(MM_HAVE_FFMPEG)
    return true;
#else
    return false;
#endif
}

std::string depth_text(ExportDepth d) {
    switch (d) {
        case ExportDepth::bit16: return "16-bit";
        case ExportDepth::bit32_float: return "32-bit float";
        case ExportDepth::bit24: break;
    }
    return "24-bit";
}

bool write_audio(std::unique_ptr<StereoSource> in, const ExportSettings& settings,
                 FrameCount frame_count, const std::filesystem::path& out,
                 std::string& err, float* overflow_db, CancelFlag cancel) {
    if (overflow_db) *overflow_db = 0.0f;
    if (!settings.valid()) { err = "FLAC cannot use 32-bit float depth"; return false; }
    if (settings.format == ExportFormat::flac && !flac_export_available()) {
        err = "FLAC export is not part of this build.";
        return false;
    }
    const FrameRate rate = settings.resolved_rate();
    in = resampled(std::move(in), settings.source_rate, rate, frame_count);

    std::unique_ptr<Encoder> encoder;
#if defined(MM_HAVE_JUCE_FLAC)
    if (settings.format == ExportFormat::flac) encoder = std::make_unique<FlacEncoder>(out, rate, settings.depth);
#endif
    if (!encoder) encoder = std::make_unique<WavEncoder>(out, rate, settings.depth, 2, frame_count, false);
    if (!encoder->open(err)) return false;

    std::vector<float> piece(kPieceFrames * 2);
    FrameCount done = 0;
    float peak = 0.0f;
    for (;;) {
        if (is_cancelled(cancel)) { err = kCancelled; return false; }
        const std::size_t n = in->read(piece.data(), kPieceFrames);
        if (!in->error().empty()) { err = in->error(); return false; }
        if (n == 0) break;
        for (std::size_t i = 0; i < n * 2; ++i) { // also rejects what is not a number
            if (!std::isfinite(piece[i])) { err = "non-finite sample in stem"; return false; }
            peak = std::max(peak, std::fabs(piece[i]));
        }
        done += n;
        if (done > frame_count) break;
        // Once it would clip, the rest is only read to tell by how much.
        if ((is_float(settings.depth) || peak <= 1.0f) && !encoder->write(piece.data(), n, err)) return false;
    }
    if (done != frame_count) { err = "The audio has the wrong length."; return false; }
    if (!is_float(settings.depth) && peak > 1.0f) {
        const float over = std::max(0.1f, std::ceil(200.0f * std::log10(peak)) / 10.0f);
        if (overflow_db) *overflow_db = over;
        char db[32];
        std::snprintf(db, sizeof db, "%.1f dB", static_cast<double>(over));
        err = "peaks " + std::string(db) + " over full scale, so " + depth_text(settings.depth) + " would clip.";
        return false;
    }
    return encoder->finish(err);
}

bool write_audio_file(const ChannelData& data, const ExportSettings& settings,
                      FrameCount frame_count, const std::filesystem::path& out,
                      std::string& err, float* overflow_db, CancelFlag cancel) {
    if (data.channels != 2) { err = "invalid channel data"; return false; }
    return write_audio(from_memory(data.samples), settings, frame_count, out, err, overflow_db, cancel);
}

bool write_export_files(const ExportSettings& settings, FrameCount frame_count,
                        const std::vector<RawTarget>& targets,
                        const std::filesystem::path& staging_dir,
                        ExportResult& result, CancelFlag cancel) {
    if (!settings.valid()) {
        result.message = "FLAC cannot use 32-bit float depth";
        return false;
    }
    std::error_code ec;
    if (!std::filesystem::exists(staging_dir, ec))
        std::filesystem::create_directories(staging_dir, ec);
    if (ec) { result.message = "cannot create staging dir"; return false; }

    for (const auto& t : targets) {
        std::string err;
        float over = 0.0f;
        if (!write_audio(open_f32(t.input), settings, frame_count, t.output, err, &over, cancel)) {
            std::string label = t.label;
            if (!label.empty()) label[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(label[0])));
            result.message = over > 0.0f ? label + " " + err + " Choose WAV at 32-bit float to keep it intact."
                                         : err;
            return false;
        }
    }
    result.ok = true;
    result.staging_folder = staging_dir;
    return true;
}

} // namespace mm