// decode.cpp - FFmpeg-based media decoding (T014).
#include "Audio/decode.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#if defined(MM_HAVE_FFMPEG)
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/error.h>
#include <libswresample/swresample.h>
}
#endif

namespace mm {

DecodedTrack decode_media(const std::filesystem::path& path, const std::atomic<bool>* cancel) {
    DecodedTrack out;
#if !defined(MM_HAVE_FFMPEG)
    (void)cancel;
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

    out.samples.reserve(4096 * 2);
    std::uint64_t total_frames = 0;
    bool saw_data = false;
    bool frame_error = false;

    auto flush_frame = [&](AVFrame* fr) {
        // Resample/conver to float, append.
        int nb = swr_get_out_samples(swr, fr->nb_samples ? fr->nb_samples : 0);
        if (nb <= 0) return;
        std::vector<float> tmp(static_cast<std::size_t>(nb) * src_ch);
        // AV_SAMPLE_FMT_FLT is interleaved (packed), so out is a single buffer.
        uint8_t* out_ptr = reinterpret_cast<uint8_t*>(tmp.data());
        int got = swr_convert(swr, &out_ptr, nb,
                              const_cast<const uint8_t**>(fr->extended_data),
                              fr->nb_samples);
        if (got < 0) { frame_error = true; return; }
        for (int i = 0; i < got; ++i)
            for (int c = 0; c < src_ch; ++c)
                out.samples.push_back(tmp[static_cast<std::size_t>(i) * src_ch + c]);
        total_frames += static_cast<std::uint64_t>(got);
        saw_data = true;
    };

    auto cancelled = [&] { return cancel && cancel->load(std::memory_order_relaxed); };
    int ret = 0;
    while (!cancelled() && av_read_frame(fmt, pkt) >= 0) {
        if (pkt->stream_index == stream_idx) {
            ret = avcodec_send_packet(dec, pkt);
            if (ret < 0 && ret != AVERROR(EAGAIN)) { av_packet_unref(pkt); break; }
            while (ret >= 0) {
                int r = avcodec_receive_frame(dec, frame);
                if (r == AVERROR(EAGAIN) || r == AVERROR_EOF) break;
                if (r < 0) { ret = r; break; }
                flush_frame(frame);
                av_frame_unref(frame);
                if (frame_error) { ret = -1; break; }
            }
        }
        av_packet_unref(pkt);
        if (ret < 0) break;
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
    } else if (!saw_data || total_frames == 0) {
        out.error = frame_error ? DecodeError::corrupt : DecodeError::no_audio;
        out.message = frame_error ? "audio decode failed" : "no decodable audio samples";
    } else {
        // Validate finite + nonnegative frame count.
        bool finite = true;
        for (std::size_t i = 0; i < out.samples.size(); ++i)
            if (!std::isfinite(out.samples[i])) { finite = false; break; }
        if (!finite) {
            out.error = DecodeError::corrupt;
            out.message = "decoded audio contains non-finite values";
        } else {
            out.ok = true;
            out.error = DecodeError::none;
            out.frames = total_frames;
            out.rate = static_cast<FrameRate>(dec->sample_rate);
            out.channels = src_ch;
        }
    }

    av_packet_free(&pkt); av_frame_free(&frame); swr_free(&swr);
    avcodec_free_context(&dec); avformat_close_input(&fmt);
    return out;
#endif
}

} // namespace mm