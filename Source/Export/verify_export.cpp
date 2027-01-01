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

std::uint64_t le(const std::uint8_t* b, int bytes) {
    std::uint64_t v = 0;
    for (int i = 0; i < bytes; ++i) v |= static_cast<std::uint64_t>(b[i]) << (8 * i);
    return v;
}
bool tag_is(const std::uint8_t* b, const char* t) { return std::memcmp(b, t, 4) == 0; }

// Reads a whole WAV or RF64 file in pieces; returns "" or the reason it is not acceptable.
std::string check_wav(const std::filesystem::path& p, FrameRate expected_rate,
                      std::uint64_t expected_frames, int expected_channels, CancelFlag cancel) {
    std::ifstream in(p, std::ios::binary);
    std::error_code ec;
    const std::uint64_t size = std::filesystem::file_size(p, ec);
    if (!in || ec) return "missing staged file: " + p.string();
    const auto read = [&](std::uint8_t* to, std::size_t n) {
        return static_cast<bool>(in.read(reinterpret_cast<char*>(to), static_cast<std::streamsize>(n)));
    };

    std::uint8_t head[12];
    if (size < sizeof head || !read(head, sizeof head)) return "file too small: " + p.string();
    const bool rf64 = tag_is(head, "RF64");
    if (!rf64 && !tag_is(head, "RIFF")) return "not a RIFF file: " + p.string();
    if (!tag_is(head + 8, "WAVE")) return "missing WAVE";
    std::uint64_t riff_size = le(head + 4, 4);
    if (rf64 && riff_size != 0xFFFFFFFFULL) return "bad RF64 header in " + p.string();

    std::uint64_t ds64_data = 0, ds64_frames = 0, data_len = 0, pos = sizeof head;
    std::uint16_t fmt_tag = 0, channels = 0, block_align = 0, bits = 0;
    std::uint32_t rate = 0;
    bool have_ds64 = false, have_fmt = false, have_data = false;
    while (!have_data && pos + 8 <= size) {
        std::uint8_t ch[8];
        if (!read(ch, sizeof ch)) break;
        pos += sizeof ch;
        std::uint64_t len = le(ch + 4, 4);
        if (tag_is(ch, "data")) {
            if (rf64 && len == 0xFFFFFFFFULL) {
                if (!have_ds64) return "missing ds64: " + p.string();
                len = ds64_data;
            }
            data_len = len;
            have_data = true;
            break; // the samples follow
        }
        if (len > size - pos) return "chunk exceeds file: " + p.string();
        if (rf64 && tag_is(ch, "ds64") && len >= 28) {
            std::uint8_t b[28];
            if (!read(b, sizeof b)) break;
            riff_size = le(b, 8);
            ds64_data = le(b + 8, 8);
            ds64_frames = le(b + 16, 8);
            have_ds64 = true;
        } else if (tag_is(ch, "fmt ") && len >= 16) {
            std::uint8_t b[16];
            if (!read(b, sizeof b)) break;
            fmt_tag = static_cast<std::uint16_t>(le(b, 2));
            channels = static_cast<std::uint16_t>(le(b + 2, 2));
            rate = static_cast<std::uint32_t>(le(b + 4, 4));
            block_align = static_cast<std::uint16_t>(le(b + 12, 2));
            bits = static_cast<std::uint16_t>(le(b + 14, 2));
            have_fmt = true;
        }
        pos += len + len % 2;
        in.seekg(static_cast<std::streamoff>(pos));
    }
    if (!have_fmt || !have_data) return "missing fmt/data: " + p.string();

    if (rate != expected_rate) return "wrong rate " + std::to_string(rate) + " != " + std::to_string(expected_rate);
    if (channels != expected_channels) return "wrong channels";
    if (bits != 16 && bits != 24 && bits != 32) return "unsupported bit width";
    if (block_align != channels * bits / 8) return "bad block size in " + p.string();
    if (data_len > size - pos) return "data chunk exceeds file";
    if (riff_size != size - 8) return "wrong length in the header of " + p.string();
    const std::uint64_t frames = data_len / block_align;
    if (frames != expected_frames)
        return "frame count " + std::to_string(frames) + " != expected " + std::to_string(expected_frames);
    if (rf64 && ds64_frames != frames) return "wrong frame count in the header of " + p.string();

    std::vector<std::uint8_t> piece(std::size_t{4} << 20);
    for (std::uint64_t left = data_len; left > 0;) {
        if (is_cancelled(cancel)) return "cancelled";
        const std::size_t n = static_cast<std::size_t>(std::min<std::uint64_t>(left, piece.size()));
        if (!read(piece.data(), n)) return "unreadable audio in " + p.string();
        if (fmt_tag == 3 && bits == 32)
            for (std::size_t i = 0; i + 4 <= n; i += 4) {
                const std::uint32_t b = static_cast<std::uint32_t>(le(&piece[i], 4));
                float s;
                std::memcpy(&s, &b, sizeof s);
                if (!std::isfinite(s)) return "non-finite sample in " + p.string();
            }
        left -= n;
    }
    return "";
}

// Decodes a whole FLAC file; returns "" or the reason it is not acceptable.
std::string check_flac(const std::filesystem::path& p, FrameRate rate,
                       std::uint64_t frames, int channels, CancelFlag cancel) {
#if !defined(MM_HAVE_JUCE_FLAC)
    (void)rate; (void)frames; (void)channels; (void)cancel;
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
        if (is_cancelled(cancel)) return "cancelled";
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
                           int expected_channels, CancelFlag cancel) {
    ExportVerifyResult r;
    std::set<std::string> seen;
    for (const auto& t : targets) {
        if (seen.count(t.label)) { r.message = "duplicate label: " + t.label; return r; }
        seen.insert(t.label);

        r.message = t.output.extension() == ".flac"
            ? check_flac(t.output, expected_rate, expected_frames, expected_channels, cancel)
            : check_wav(t.output, expected_rate, expected_frames, expected_channels, cancel);
        if (!r.message.empty()) return r;
        r.frames = expected_frames;
    }

    r.ok = true;
    return r;
}

} // namespace mm