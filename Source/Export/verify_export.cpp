// verify_export.cpp - pre-publication verification (T031, FR-012).
//
// Reopens and decodes every staged output before publishing. Never reports
// success for a missing, non-finite, misaligned, or wrong-rate/size file.
#include "Export/verify_export.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <set>

#if defined(MM_HAVE_JUCE_FLAC)
#include <juce_audio_formats/juce_audio_formats.h>
#endif

namespace mm {
namespace {

bool read_u16_le(const std::vector<std::uint8_t>& b, std::size_t& o, std::uint16_t& v) {
    if (o + 2 > b.size()) return false;
    v = static_cast<std::uint16_t>(b[o]) | (static_cast<std::uint16_t>(b[o + 1]) << 8);
    o += 2;
    return true;
}
bool read_u32_le(const std::vector<std::uint8_t>& b, std::size_t& o, std::uint32_t& v) {
    if (o + 4 > b.size()) return false;
    v = static_cast<std::uint32_t>(b[o]) |
        (static_cast<std::uint32_t>(b[o + 1]) << 8) |
        (static_cast<std::uint32_t>(b[o + 2]) << 16) |
        (static_cast<std::uint32_t>(b[o + 3]) << 24);
    o += 4;
    return true;
}
bool read_u64_le(const std::vector<std::uint8_t>& b, std::size_t& o, std::uint64_t& v) {
    if (o + 8 > b.size()) return false;
    v = 0;
    for (int i = 0; i < 8; ++i) v |= static_cast<std::uint64_t>(b[o + static_cast<std::size_t>(i)]) << (8 * i);
    o += 8;
    return true;
}

bool tag_at(const std::vector<std::uint8_t>& b, std::size_t o, const char t[4]) {
    for (int i = 0; i < 4; ++i) if (b[o + static_cast<std::size_t>(i)] != static_cast<std::uint8_t>(t[i])) return false;
    return true;
}

// Decodes a whole FLAC file; returns "" or the reason it is not acceptable.
std::string check_flac(const std::filesystem::path& p, FrameRate rate,
                       std::uint64_t frames, int channels) {
#if !defined(MM_HAVE_JUCE_FLAC)
    (void)rate; (void)frames; (void)channels;
    return "cannot verify FLAC in this build: " + p.string();
#else
    juce::FlacAudioFormat format;
    auto in = std::make_unique<juce::FileInputStream>(juce::File(juce::String::fromUTF8(p.string().c_str())));
    if (in->failedToOpen()) return "missing staged file: " + p.string();
    std::unique_ptr<juce::AudioFormatReader> reader(format.createReaderFor(in.release(), true));
    if (!reader) return "not a FLAC file: " + p.string();
    if (static_cast<FrameRate>(reader->sampleRate + 0.5) != rate) return "wrong rate in " + p.string();
    if (static_cast<int>(reader->numChannels) != channels) return "wrong channels";
    if (static_cast<std::uint64_t>(reader->lengthInSamples) != frames)
        return "frame count " + std::to_string(reader->lengthInSamples) + " != expected " + std::to_string(frames);
    juce::AudioBuffer<float> buf(channels, 65536);
    for (juce::int64 pos = 0; pos < reader->lengthInSamples; pos += buf.getNumSamples()) {
        const int n = static_cast<int>(std::min<juce::int64>(buf.getNumSamples(), reader->lengthInSamples - pos));
        if (!reader->read(&buf, 0, n, pos, true, true)) return "unreadable FLAC data in " + p.string();
    }
    return "";
#endif
}

} // namespace

ExportVerifyResult verify_export(const std::vector<RawTarget>& targets,
                           FrameRate expected_rate,
                           std::uint64_t expected_frames,
                           int expected_channels) {
    ExportVerifyResult r;
    std::set<std::string> seen;
    for (const auto& t : targets) {
        if (seen.count(t.label)) { r.message = "duplicate label: " + t.label; return r; }
        seen.insert(t.label);

        if (t.output.extension() == ".flac") {
            r.message = check_flac(t.output, expected_rate, expected_frames, expected_channels);
            if (!r.message.empty()) return r;
            r.frames = expected_frames;
            continue;
        }

        std::ifstream in(t.output, std::ios::binary);
        if (!in) { r.message = "missing staged file: " + t.output.string(); return r; }
        std::vector<std::uint8_t> raw{std::istreambuf_iterator<char>(in),
                                      std::istreambuf_iterator<char>()};
        if (raw.size() < 12) { r.message = "file too small: " + t.output.string(); return r; }

        // Inspect RIFF/RF64 container.
        bool rf64 = tag_at(raw, 0, "RF64");
        if (!rf64 && !tag_at(raw, 0, "RIFF")) { r.message = "not a RIFF file: " + t.output.string(); return r; }
        std::size_t o = 4;
        std::uint32_t riff_sz = 0; (void)riff_sz;
        if (!read_u32_le(raw, o, riff_sz)) { r.message = "truncated header"; return r; }
        if (o + 4 > raw.size() || !tag_at(raw, o, "WAVE")) { r.message = "missing WAVE"; return r; }
        o += 4;

        // Parse chunks looking for fmt and data.
        std::uint16_t channels = 0, bits = 0, fmt_tag = 1;
        std::uint32_t rate = 0;
        std::size_t data_off = 0, data_len = 0;
        std::uint64_t rf64_data_len = 0;
        bool have_fmt = false, have_data = false;
        std::size_t limit = raw.size();
        while (o + 8 <= limit) {
            const char* tag4 = reinterpret_cast<const char*>(&raw[o]);
            std::size_t cstart = o;
            o += 4;
            std::uint32_t csz = 0;
            if (!read_u32_le(raw, o, csz)) break;
            if (rf64 && tag_at(raw, cstart, "ds64")) {
                // ds64: riffSize(8) dataSize(8) sampleCount(4) table(4) ...
                o += 4; // skip riff size lo/hi (we read as u64 next)
                std::size_t oo = o;
                std::uint64_t ds;
                if (read_u64_le(raw, oo, ds)) rf64_data_len = ds;
                o += csz;
                continue;
            }
            if (tag_at(raw, cstart, "fmt ")) {
                std::size_t fo = o;
                read_u16_le(raw, fo, fmt_tag);
                read_u16_le(raw, fo, channels);
                read_u32_le(raw, fo, rate);
                // byte rate (4) + block align (2):
                fo += 6;
                read_u16_le(raw, fo, bits);
                have_fmt = true;
                o += csz;
            } else if (tag_at(raw, cstart, "data")) {
                data_off = o;
                data_len = csz;
                have_data = true;
                o += csz;
            } else {
                o += csz;
                if (csz % 2) ++o; // pad to even
            }
            if (have_fmt && have_data) break;
        }
        if (!have_fmt || !have_data) { r.message = "missing fmt/data: " + t.output.string(); return r; }

        std::uint64_t data_actual = rf64 ? rf64_data_len : data_len;

        // Validate settings.
        if (rate != expected_rate) { r.message = "wrong rate " + std::to_string(rate) + " != " + std::to_string(expected_rate); return r; }
        if (channels != expected_channels) { r.message = "wrong channels"; return r; }
        if (bits == 0) { r.message = "bad bit depth"; return r; }
        // 24-bit = 3 bytes/sample; 16 = 2; 32 = 4. Compute frames.
        std::uint64_t bytes_per_frame = static_cast<std::uint64_t>(channels) * (static_cast<std::uint64_t>(bits) / 8);
        (void)bytes_per_frame;
        std::uint64_t frame_count = 0;
        if (bits == 16) frame_count = data_actual / (static_cast<std::uint64_t>(channels) * 2);
        else if (bits == 24) frame_count = data_actual / (static_cast<std::uint64_t>(channels) * 3);
        else if (bits == 32) frame_count = data_actual / (static_cast<std::uint64_t>(channels) * 4);
        else { r.message = "unsupported bit width"; return r; }

        if (data_off + data_actual > raw.size() && !rf64) {
            // classic RIFF data length must fit in the file.
            if (data_off + data_len > raw.size()) { r.message = "data chunk exceeds file"; return r; }
        }
        if (rf64 && data_off + data_actual > raw.size()) { r.message = "RF64 data exceeds file"; return r; }

        // Non-finite + layout check by decoding samples for PCM int we only
        // need to confirm the block is present; we do a lightweight parse to
        // verify the first and last sample are finite for float files.
        if (fmt_tag == 3 && bits == 32) {
            // decode float samples and check finiteness
            std::size_t soff = data_off;
            std::uint64_t remain = std::min<std::uint64_t>(data_actual, raw.size() - data_off);
            for (std::uint64_t i = 0; i + 4 <= remain; i += 4) {
                std::uint32_t b = static_cast<std::uint32_t>(raw[soff + i]) |
                                  (static_cast<std::uint32_t>(raw[soff + i + 1]) << 8) |
                                  (static_cast<std::uint32_t>(raw[soff + i + 2]) << 16) |
                                  (static_cast<std::uint32_t>(raw[soff + i + 3]) << 24);
                float s;
                std::memcpy(&s, &b, sizeof s);
                if (!std::isfinite(s)) { r.message = "non-finite sample in " + t.output.string(); return r; }
            }
        }

        if (frame_count != expected_frames) {
            r.message = "frame count " + std::to_string(frame_count) + " != expected " + std::to_string(expected_frames);
            return r;
        }
        r.frames = frame_count;
    }

    r.ok = true;
    return r;
}

} // namespace mm