// decode.cpp - FFmpeg-based media decoding (T014).
#include "Audio/decode.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>

#if defined(MM_HAVE_FFMPEG)
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/error.h>
#include <libswresample/swresample.h>
}
#endif

namespace mm {
#if defined(MM_HAVE_FFMPEG)
namespace {

struct WavLength {
    bool cut_off = false;
    std::uint64_t frames = 0; // the header's length, when cut off
};

// FFmpeg shortens the length of a cut-off WAV to what is there, so the header is
// read here. Programs that stream leave the size at 0 or near 2 or 4 GB; those
// files are not cut off.
WavLength wav_length(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::error_code ec;
    const std::uint64_t size = std::filesystem::file_size(path, ec);
    std::uint8_t b[28];
    const auto read = [&](int n) { return static_cast<bool>(in.read(reinterpret_cast<char*>(b), n)); };
    const auto le = [&](int at, int n) {
        std::uint64_t v = 0;
        for (int i = 0; i < n; ++i) v |= static_cast<std::uint64_t>(b[at + i]) << (8 * i);
        return v;
    };
    if (ec || !read(12) || std::memcmp(b + 8, "WAVE", 4) != 0) return {};
    std::uint64_t ds64 = 0, block = 0, pos = 12;
    while (read(8)) {
        pos += 8;
        std::uint64_t len = le(4, 4);
        if (std::memcmp(b, "data", 4) == 0) {
            const auto near = [&](std::uint64_t x) { return len <= x && x - len <= 4096; };
            if (len == 0xFFFFFFFFULL && ds64 > 0) len = ds64;
            else if (len == 0 || near(0x7FFFFFFFULL) || near(0xFFFFFFFFULL)) return {};
            if (size - pos >= len) return {};
            return {true, block ? len / block : 0};
        }
        const bool is_ds64 = std::memcmp(b, "ds64", 4) == 0, is_fmt = std::memcmp(b, "fmt ", 4) == 0;
        if (is_ds64 && len >= 28 && read(28)) ds64 = le(8, 8);
        else if (is_fmt && len >= 16 && read(16)) block = le(12, 2);
        pos += len + len % 2;
        in.clear();
        in.seekg(static_cast<std::streamoff>(pos));
    }
    return {};
}

} // namespace
#endif

DecodedTrack decode_media(const std::filesystem::path& path, const std::atomic<bool>* cancel, const DecodeSink& sink) {
    DecodedTrack out;
#if !defined(MM_HAVE_FFMPEG)
    (void)cancel; (void)sink;
    out.error = DecodeError::unsupported;
    out.message = "media decoding unavailable (FFmpeg not linked)";
    return out;
#else
    if (!std::filesystem::exists(path)) {
        out.error = DecodeError::cannot_open;
        out.message = "source file not found";
        return out;
    }

    AVFormatContext* fmt = nullptr;
    if (avformat_open_input(&fmt, path.string().c_str(), nullptr, nullptr) != 0) {
        out.error = DecodeError::cannot_open;
        out.message = "cannot open media container";
        return out;
    }
    if (avformat_find_stream_info(fmt, nullptr) < 0) {
        out.error = DecodeError::corrupt;
        out.message = "cannot read stream info";
        avformat_close_input(&fmt);
        return out;
    }

    // Find best audio stream.
    int stream_idx = av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
    if (stream_idx < 0) {
        out.error = DecodeError::no_audio;
        out.message = "no audio track in this file";
        avformat_close_input(&fmt);
        return out;
    }
    AVStream* stream = fmt->streams[stream_idx];
    const AVCodec* codec = avcodec_find_decoder(stream->codecpar->codec_id);
    if (!codec) {
        out.error = DecodeError::unsupported;
        out.message = "unsupported audio codec";
        avformat_close_input(&fmt);
        return out;
    }
    AVCodecContext* dec = avcodec_alloc_context3(codec);
    if (!dec) { out.error = DecodeError::io; out.message="codec alloc failed"; avformat_close_input(&fmt); return out; }
    if (avcodec_parameters_to_context(dec, stream->codecpar) < 0) {
        out.error = DecodeError::io; out.message = "codec params failed";
        avcodec_free_context(&dec); avformat_close_input(&fmt); return out;
    }
    if (avcodec_open2(dec, codec, nullptr) < 0) {
        out.error = DecodeError::corrupt; out.message = "codec could not be opened";
        avcodec_free_context(&dec); avformat_close_input(&fmt); return out;
    }

    // Mono/stereo only (data-model: one mono or stereo track).
    if (dec->ch_layout.nb_channels != 1 && dec->ch_layout.nb_channels != 2) {
        out.error = DecodeError::too_many_channels;
        out.message = "only mono or stereo audio is supported";
        avcodec_free_context(&dec); avformat_close_input(&fmt); return out;
    }
    int src_ch = static_cast<int>(dec->ch_layout.nb_channels);
    // FLAC carries checksums: a frame that fails its own counts as damaged.
    if (dec->codec_id == AV_CODEC_ID_FLAC) dec->err_recognition |= AV_EF_CRCCHECK | AV_EF_EXPLODE;

    // Resample to float32 at the source rate (swresample).
    SwrContext* swr = nullptr;
    int swr_ret = swr_alloc_set_opts2(&swr, &dec->ch_layout, AV_SAMPLE_FMT_FLT,
                                      dec->sample_rate,
                                      &dec->ch_layout, dec->sample_fmt,
                                      dec->sample_rate, 0, nullptr);
    if (swr_ret < 0 || !swr || swr_init(swr) < 0) {
        out.error = DecodeError::io; out.message = "resampler init failed";
        if (swr) swr_free(&swr);
        avcodec_free_context(&dec); avformat_close_input(&fmt); return out;
    }

    AVPacket* pkt = av_packet_alloc();
    AVFrame* frame = av_frame_alloc();
    if (!pkt || !frame) {
        out.error = DecodeError::io; out.message = "alloc failed";
        av_packet_free(&pkt); av_frame_free(&frame); swr_free(&swr);
        avcodec_free_context(&dec); avformat_close_input(&fmt); return out;
    }

    std::uint64_t total_frames = 0;
    bool saw_data = false;
    bool frame_error = false, finite = true, stored = true;
    std::vector<float> tmp;

    auto flush_frame = [&](AVFrame* fr) {
        // Resample/conver to float, append.
        int nb = swr_get_out_samples(swr, fr->nb_samples ? fr->nb_samples : 0);
        if (nb <= 0) return;
        tmp.resize(static_cast<std::size_t>(nb) * src_ch);
        // AV_SAMPLE_FMT_FLT is interleaved (packed), so out is a single buffer.
        uint8_t* out_ptr = reinterpret_cast<uint8_t*>(tmp.data());
        int got = swr_convert(swr, &out_ptr, nb,
                              const_cast<const uint8_t**>(fr->extended_data),
                              fr->nb_samples);
        if (got < 0) { frame_error = true; return; }
        tmp.resize(static_cast<std::size_t>(got) * src_ch);
        for (float v : tmp) finite = finite && std::isfinite(v);
        if (sink) stored = stored && (got == 0 || sink(tmp.data(), static_cast<std::size_t>(got), src_ch));
        else out.samples.insert(out.samples.end(), tmp.begin(), tmp.end());
        total_frames += static_cast<std::uint64_t>(got);
        saw_data = true;
    };

    auto cancelled = [&] { return cancel && cancel->load(std::memory_order_relaxed); };
    int ret = 0, read = 0;
    int bad_packets = 0;
    std::int64_t packets = 0;
    // A damaged packet is skipped and counted, and decoding goes on after it.
    while (!cancelled() && !frame_error && stored && (read = av_read_frame(fmt, pkt)) >= 0) {
        if (pkt->stream_index == stream_idx) {
            ret = avcodec_send_packet(dec, pkt);
            ++packets;
            bool bad = (pkt->flags & AV_PKT_FLAG_CORRUPT) != 0 || (ret < 0 && ret != AVERROR(EAGAIN));
            while (ret >= 0) {
                int r = avcodec_receive_frame(dec, frame);
                if (r == AVERROR(EAGAIN) || r == AVERROR_EOF) break;
                if (r < 0) { bad = true; break; }
                flush_frame(frame);
                av_frame_unref(frame);
                if (frame_error) break;
            }
            if (bad) ++bad_packets;
        }
        av_packet_unref(pkt);
    }
    // Flush decoder (codec priming/padding -> deliver delayed/last frames).
    avcodec_send_packet(dec, nullptr);
    while (avcodec_receive_frame(dec, frame) >= 0) {
        flush_frame(frame);
        av_frame_unref(frame);
    }

    if (cancelled()) {
        out.samples.clear();
        out.error = DecodeError::cancelled;
        out.message = "cancelled";
    } else if (!stored) {
        out.error = DecodeError::not_stored;
        out.message = "the decoded audio could not be stored";
    } else if (!saw_data || total_frames == 0) {
        out.error = frame_error ? DecodeError::corrupt : DecodeError::no_audio;
        out.message = frame_error ? "audio decode failed" : "no decodable audio samples";
    } else {
        if (!finite) {
            out.error = DecodeError::corrupt;
            out.message = "decoded audio contains non-finite values";
        } else {
            out.ok = true;
            out.error = DecodeError::none;
            out.frames = total_frames;
            out.rate = static_cast<FrameRate>(dec->sample_rate);
            out.channels = src_ch;

            // ---- is anything missing?
            const bool mov = std::strstr(fmt->iformat->name, "mov") != nullptr;
            const bool lossy = dec->codec_id == AV_CODEC_ID_MP3 || dec->codec_id == AV_CODEC_ID_AAC;
            // The length is only used when the file states it. An MP4 edit list makes
            // the stated length differ from the audible one, so there the packet table
            // is compared instead.
            const bool wav = std::strcmp(fmt->iformat->name, "wav") == 0;
            if (!mov && !wav && fmt->duration_estimation_method != AVFMT_DURATION_FROM_BITRATE) {
                const AVRational per_frame{1, dec->sample_rate};
                std::int64_t stated = 0;
                if (stream->duration != AV_NOPTS_VALUE) stated = av_rescale_q(stream->duration, stream->time_base, per_frame);
                else if (fmt->nb_streams == 1 && fmt->duration != AV_NOPTS_VALUE)
                    stated = av_rescale_q(fmt->duration, AVRational{1, AV_TIME_BASE}, per_frame);
                if (stated > 0) out.expected_frames = static_cast<FrameCount>(stated);
            }
            // Encoder padding is dropped from lossy audio and counts as no loss.
            const FrameCount slack = static_cast<FrameCount>(dec->sample_rate) / (lossy ? 12 : 20);
            if (wav) { // PCM has no other sign of damage; stray bytes at the end are harmless
                const auto length = wav_length(path);
                out.damaged = length.cut_off;
                out.expected_frames = length.frames;
            } else out.damaged = bad_packets > 0 || (read < 0 && read != AVERROR_EOF)
                          || total_frames + slack < out.expected_frames
                          || (mov && packets < avformat_index_get_entries_count(stream));
        }
    }

    av_packet_free(&pkt); av_frame_free(&frame); swr_free(&swr);
    avcodec_free_context(&dec); avformat_close_input(&fmt);
    return out;
#endif
}

} // namespace mm