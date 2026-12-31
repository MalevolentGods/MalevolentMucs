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
                    const std::filesystem::path& out, std::string& err) {
#if !defined(MM_HAVE_JUCE_FLAC)
    (void)data; (void)rate; (void)depth; (void)out;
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
                   const std::filesystem::path& out, std::string& err) {
    if ((data.channels != 1 && data.channels != 2) || data.samples.empty()) {
        err = "invalid channel data";
        return false;
    }
    std::uint16_t format_tag = is_float(depth) ? 3 : 1;
    std::uint16_t channels = static_cast<std::uint16_t>(data.channels);
    int bps = bytes_per_sample(depth);
    std::uint16_t bits_per_sample = static_cast<std::uint16_t>(bps * 8);
    std::uint16_t block_align = static_cast<std::uint16_t>(channels * bps);
    std::uint64_t frame_count = data.samples.size() / (data.channels ? data.channels : 1);

    // fmt chunk
    std::vector<std::uint8_t> fmt;
    put_le16(fmt, format_tag);
    put_le16(fmt, channels);
    put_le32(fmt, static_cast<std::uint32_t>(rate));
    put_le32(fmt, static_cast<std::uint32_t>(rate) * block_align);
    put_le16(fmt, block_align);
    put_le16(fmt, bits_per_sample);

    // data chunk
    std::vector<std::uint8_t> data_bytes;
    data_bytes.reserve(data.samples.size() * static_cast<std::size_t>(bps));
    for (float s : data.samples) append_sample(data_bytes, s, depth);
    std::uint64_t data_size = data_bytes.size();

    bool rf64 = (static_cast<std::uint64_t>(fmt.size()) + data_size + 12ULL) > 0xFFFFFFFFULL
                || (data_size + 8ULL + fmt.size() + 8ULL + 44ULL) > 0xFFFFFFFFULL;
    // Force RF64 when data alone cannot fit classic RIFF 32-bit size.
    if (data_size + 36ULL > 0xFFFFFFFFULL) rf64 = true;

    std::vector<std::uint8_t> file;
    if (!rf64) {
        put_str(file, "RIFF");
        put_le32(file, static_cast<std::uint32_t>(4 + 8 + fmt.size() + 8 + data_size));
        put_str(file, "WAVE");
        put_str(file, "fmt ");
        put_le32(file, static_cast<std::uint32_t>(fmt.size()));
        file.insert(file.end(), fmt.begin(), fmt.end());
        put_str(file, "data");
        put_le32(file, static_cast<std::uint32_t>(data_size));
        file.insert(file.end(), data_bytes.begin(), data_bytes.end());
    } else {
        // RF64
        put_str(file, "RF64");
        put_le32(file, 0xFFFFFFFF);
        put_str(file, "WAVE");
        put_str(file, "ds64");
        put_le32(file, 28);
        std::uint64_t riff_size = 4 + 8 + 12 + 28 + 8 + fmt.size() + 8 + data_size;
        std::uint64_t sample_count = frame_count;
        put_le64(file, riff_size);
        put_le64(file, data_size);
        put_le32(file, static_cast<std::uint32_t>(sample_count));
        put_le32(file, 0);
        put_str(file, "fmt ");
        put_le32(file, static_cast<std::uint32_t>(fmt.size()));
        file.insert(file.end(), fmt.begin(), fmt.end());
        put_str(file, "data");
        put_le64(file, data_size);
        file.insert(file.end(), data_bytes.begin(), data_bytes.end());
    }

    std::ofstream f(out, std::ios::binary | std::ios::trunc);
    if (!f) { err = "cannot open output file: " + out.string(); return false; }
    f.write(reinterpret_cast<const char*>(file.data()), static_cast<std::streamsize>(file.size()));
    if (!f.good()) { err = "write failed: " + out.string(); return false; }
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
                      std::string& err, float* overflow_db) {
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
                             converted.samples, err))
            return false;
        src = &converted;
    }

    if (!is_float(settings.depth)) {
        float peak = 0.0f;
        for (float s : src->samples) peak = std::max(peak, std::fabs(s));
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
               ? write_one_flac(*src, rate, settings.depth, out, err)
               : write_one_wav(*src, rate, settings.depth, out, err);
}

bool write_export_files(const ExportSettings& settings, FrameCount frame_count,
                        const std::vector<RawTarget>& targets,
                        const std::filesystem::path& staging_dir,
                        ExportResult& result) {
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
        std::vector<std::uint8_t> raw{std::istreambuf_iterator<char>(in),
                                      std::istreambuf_iterator<char>()};
        std::size_t nfloats = raw.size() / sizeof(float);
        if (nfloats == 0 || nfloats % 2 != 0) { result.message = "invalid stem source"; return false; }
        ChannelData cd;
        cd.channels = 2;
        cd.samples.resize(nfloats);
        std::memcpy(cd.samples.data(), raw.data(), raw.size());
        // Reject non-finite.
        for (float s : cd.samples) if (!std::isfinite(s)) { result.message = "non-finite sample in stem"; return false; }

        std::string err;
        float over = 0.0f;
        if (!write_audio_file(cd, settings, frame_count, t.output, err, &over)) {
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