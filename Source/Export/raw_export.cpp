// raw_export.cpp - WAV (incl. RF64) export encoder (T030, FR-011/FR-012).
//
// Dependency-free WAV writer incl. RF64 for >4 GiB. FLAC export requires the
// FFmpeg media path (research.md §4 / plan.md), which is not yet linked; until
// then FLAC export returns a clear, honest error rather than a bogus file.
//
// Never normalizes stems individually; raw exports carry the source samples
// unchanged. Identical settings (format/rate/depth) across a set.
#include "Export/raw_export.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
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
        float f = std::clamp(x, -1.0f, 1.0f);
        std::uint32_t bits;
        std::memcpy(&bits, &f, sizeof bits);
        put_le32(out, bits);
        return;
    }
    std::uint32_t v = sample_bits(x, d);
    int bps = bytes_per_sample(d);
    for (int i = 0; i < bps; ++i) out.push_back(static_cast<std::uint8_t>((v >> (8 * i)) & 0xff));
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

bool write_export_files(const ExportSettings& settings, FrameCount frame_count,
                        const std::vector<RawTarget>& targets,
                        const std::filesystem::path& staging_dir,
                        ExportResult& result) {
    if (!settings.valid()) {
        result.message = "FLAC cannot use 32-bit float depth";
        return false;
    }
    if (settings.format == ExportFormat::flac) {
        // FLAC requires the FFmpeg media path (research.md §4). Not linked yet.
        result.message = "FLAC export requires FFmpeg (not linked)";
        return false;
    }
    // Rate conversion requires resampling (FFmpeg/libswresample, research §4).
    // Until the media path is linked, only Match Source (same rate) is supported;
    // silently writing source-length samples at another rate would misalign the
    // timeline (FR-012), so we reject it honestly instead.
    if (settings.target_rate.has_value() && *settings.target_rate != settings.source_rate) {
        result.message = "rate conversion to " + std::to_string(*settings.target_rate)
                       + " Hz requires FFmpeg resampling (not linked)";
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
        if (!write_one_wav(cd, settings.resolved_rate(), settings.depth, t.output, err)) {
            result.message = err;
            return false;
        }
    }
    result.ok = true;
    result.staging_folder = staging_dir;
    return true;
}

} // namespace mm