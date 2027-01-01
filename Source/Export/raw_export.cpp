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

bool write_one_flac(const ChannelData& data, FrameRate rate, ExportDepth depth,
                    const std::filesystem::path& out, std::string& err, CancelFlag cancel) {
#if !defined(MM_HAVE_JUCE_FLAC)
    (void)data; (void)rate; (void)depth; (void)out; (void)cancel;
    err = "FLAC export is not part of this build.";
    return false;
#else
    juce::File file(juce::String::fromUTF8(out.string().c_str()));
    auto stream = std::make_unique<juce::FileOutputStream>(file);
    if (stream->failedToOpen()) { err = "cannot open output file: " + out.string(); return false; }
    juce::FlacAudioFormat format;
    const int bits = depth == ExportDepth::bit16 ? 16 : 24;
    std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(
        stream.get(), static_cast<double>(rate), static_cast<unsigned>(data.channels), bits, {}, 0));
    if (!writer) { err = "FLAC cannot store " + std::to_string(rate) + " Hz."; return false; }
    stream.release(); // owned by the writer

    // Same sample values as the WAV writer, left-justified as JUCE expects.
    constexpr std::size_t kChunk = 4096;
    const std::size_t channels = static_cast<std::size_t>(data.channels);
    const std::size_t frames = data.samples.size() / channels;
    std::vector<int> planes[2] = {std::vector<int>(kChunk), std::vector<int>(kChunk)};
    for (std::size_t pos = 0; pos < frames; pos += kChunk) {
        if (is_cancelled(cancel)) { err = kCancelled; return false; }
        const std::size_t n = std::min(kChunk, frames - pos);
        for (std::size_t c = 0; c < channels; ++c)
            for (std::size_t i = 0; i < n; ++i)
                planes[c][i] = static_cast<int>(
                    sample_bits(data.samples[(pos + i) * channels + c], depth) << (32 - bits));
        const int* ptrs[3] = {planes[0].data(), channels > 1 ? planes[1].data() : nullptr, nullptr};
        if (!writer->write(ptrs, static_cast<int>(n))) { err = "write failed: " + out.string(); return false; }
    }
    return true;
#endif
}

} // namespace

bool write_one_wav(const ChannelData& data, FrameRate rate, ExportDepth depth,
                   const std::filesystem::path& out, std::string& err, bool force_rf64,
                   CancelFlag cancel) {
    if ((data.channels != 1 && data.channels != 2) || data.samples.empty()) {
        err = "invalid channel data";
        return false;
    }
    const std::uint16_t channels = static_cast<std::uint16_t>(data.channels);
    const std::uint16_t block_align = static_cast<std::uint16_t>(channels * bytes_per_sample(depth));
    const std::uint64_t frames = data.samples.size() / channels;
    const std::uint64_t data_size = frames * block_align;
    const std::uint64_t pad = data_size % 2; // chunks have an even length
    const bool rf64 = force_rf64 || needs_rf64(frames, rate, data.channels, depth);
    // Everything after the first 8 bytes. ds64 adds a 28-byte chunk with its 8-byte header.
    const std::uint64_t riff_size = 4 + (rf64 ? 8 + 28 : 0) + 8 + 16 + 8 + data_size + pad;

    std::vector<std::uint8_t> bytes;
    put_str(bytes, rf64 ? "RF64" : "RIFF");
    put_le32(bytes, rf64 ? 0xFFFFFFFFu : static_cast<std::uint32_t>(riff_size));
    put_str(bytes, "WAVE");
    if (rf64) { // the real sizes; the 32-bit fields hold 0xFFFFFFFF (EBU Tech 3306)
        put_str(bytes, "ds64");
        put_le32(bytes, 28);
        put_le64(bytes, riff_size);
        put_le64(bytes, data_size);
        put_le64(bytes, frames);
        put_le32(bytes, 0); // no further chunk sizes
    }
    put_str(bytes, "fmt ");
    put_le32(bytes, 16);
    put_le16(bytes, is_float(depth) ? 3 : 1);
    put_le16(bytes, channels);
    put_le32(bytes, static_cast<std::uint32_t>(rate));
    put_le32(bytes, static_cast<std::uint32_t>(rate) * block_align);
    put_le16(bytes, block_align);
    put_le16(bytes, static_cast<std::uint16_t>(bytes_per_sample(depth) * 8));
    put_str(bytes, "data");
    put_le32(bytes, rf64 ? 0xFFFFFFFFu : static_cast<std::uint32_t>(data_size));

    std::ofstream f(out, std::ios::binary | std::ios::trunc);
    if (!f) { err = "cannot open output file: " + out.string(); return false; }
    // Written in pieces, so that a long recording is not held in memory twice.
    const std::size_t total = static_cast<std::size_t>(frames) * channels;
    for (std::size_t i = 0; i < total && f.good();) {
        if (is_cancelled(cancel)) { err = kCancelled; return false; }
        for (const std::size_t end = std::min(total, i + kCancelStep); i < end; ++i)
            append_sample(bytes, data.samples[i], depth);
        f.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        bytes.clear();
    }
    if (pad) f.put('\0');
    f.close();
    if (!f) { err = "write failed: " + out.string(); return false; }
    return true;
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

bool write_audio_file(const ChannelData& data, const ExportSettings& settings,
                      FrameCount frame_count, const std::filesystem::path& out,
                      std::string& err, float* overflow_db, CancelFlag cancel) {
    if (overflow_db) *overflow_db = 0.0f;
    if (!settings.valid()) { err = "FLAC cannot use 32-bit float depth"; return false; }
    if (settings.format == ExportFormat::flac && !flac_export_available()) {
        err = "FLAC export is not part of this build.";
        return false;
    }

    const FrameRate rate = settings.resolved_rate();
    ChannelData converted;
    const ChannelData* src = &data;
    if (rate != settings.source_rate) {
        converted.channels = 2;
        if (data.channels != 2) { err = "rate conversion needs stereo audio"; return false; }
        if (!resample_stereo(data.samples, settings.source_rate, rate, frame_count,
                             converted.samples, err, cancel))
            return false;
        src = &converted;
    }

    if (!is_float(settings.depth)) {
        float peak = 0.0f;
        const auto& all = src->samples;
        for (std::size_t i = 0; i < all.size();) {
            if (is_cancelled(cancel)) { err = kCancelled; return false; }
            for (const std::size_t end = std::min(all.size(), i + kCancelStep); i < end; ++i)
                peak = std::max(peak, std::fabs(all[i]));
        }
        if (peak > 1.0f) {
            const float over = std::max(0.1f, std::ceil(200.0f * std::log10(peak)) / 10.0f);
            if (overflow_db) *overflow_db = over;
            char db[32];
            std::snprintf(db, sizeof db, "%.1f dB", static_cast<double>(over));
            err = "peaks " + std::string(db) + " over full scale, so " + depth_text(settings.depth) +
                  " would clip.";
            return false;
        }
    }
    return settings.format == ExportFormat::flac
               ? write_one_flac(*src, rate, settings.depth, out, err, cancel)
               : write_one_wav(*src, rate, settings.depth, out, err, false, cancel);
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
        // Read source f32 (headerless LE interleaved stereo).
        std::ifstream in(t.input, std::ios::binary);
        if (!in) { result.message = "cannot open source: " + t.input.string(); return false; }
        const std::uint64_t bytes = std::filesystem::file_size(t.input, ec);
        if (ec) { result.message = "cannot open source: " + t.input.string(); return false; }
        const std::size_t nfloats = static_cast<std::size_t>(bytes / sizeof(float));
        if (nfloats == 0 || nfloats % 2 != 0) { result.message = "invalid stem source"; return false; }
        ChannelData cd;
        cd.channels = 2;
        cd.samples.resize(nfloats);
        for (std::size_t i = 0; i < nfloats;) {
            if (is_cancelled(cancel)) { result.message = kCancelled; return false; }
            const std::size_t end = std::min(nfloats, i + kCancelStep);
            if (!in.read(reinterpret_cast<char*>(&cd.samples[i]), static_cast<std::streamsize>((end - i) * sizeof(float)))) {
                result.message = "cannot read source: " + t.input.string();
                return false;
            }
            for (; i < end; ++i) // Reject non-finite.
                if (!std::isfinite(cd.samples[i])) { result.message = "non-finite sample in stem"; return false; }
        }

        std::string err;
        float over = 0.0f;
        if (!write_audio_file(cd, settings, frame_count, t.output, err, &over, cancel)) {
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