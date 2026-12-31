// demucs_adapter.cpp - Balanced (HTDemucs 4-source) native adapter (T016).
//
// Requires MM_HAVE_DEMUCS (built when MM_ENABLE_ENGINE=ON with vendored
// demucs.cpp + Eigen + BLAS). Reads headerless little-endian interleaved stereo
// float32 input, runs demucs.cpp 4-source inference (7.8s windows, 25% overlap,
// shift; see model_apply.cpp), and writes per-part outputs as headerless f32 in
// the private output dir, one label per part, same encoding + length as input.
#include "Worker/demucs_adapter.h"

#include "Worker/demucs_metal.h"
#include "Worker/streaming.h"
#include "Protocol/diagnostics.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#if defined(MM_HAVE_DEMUCS)
#include "model.hpp"      // demucs_model, model_inference, buffers
#include "dsp.hpp"        // SUPPORTED_SAMPLE_RATE, FFT constants
#include <Eigen/Dense>
#endif

namespace mm {
namespace {

#if defined(MM_HAVE_DEMUCS)

// Labels in the order the network emits its sources (demucs.cpp cli-apps).
constexpr std::array<const char*, 4> kBalancedLabels = {"drums","bass","other","vocals"};

// Segment geometry (computed at runtime from demucs.cpp constants).
namespace {
const float kSegLenSecs = demucscpp::SEGMENT_LEN_SECS;
const float kOverlap    = demucscpp::OVERLAP;
const std::uint64_t kSegmentSamples =
    static_cast<std::uint64_t>(kSegLenSecs * demucscpp::SUPPORTED_SAMPLE_RATE);
const std::uint64_t kStrideSamples =
    static_cast<std::uint64_t>((1.0f - kOverlap) * kSegLenSecs * demucscpp::SUPPORTED_SAMPLE_RATE);
}

// Input file reader (headerless LE interleaved stereo f32).
class InputF32 {
public:
    InputF32(std::filesystem::path p, std::uint64_t frames, std::uint64_t lead)
        : frames_(frames), lead_(lead) {
        // Pass 2 serves the SHIFTED signal: [lead_ zero frames][original N]
        // so the per-track time-shift is implemented as a bounded left pad
        // (research.md §3 "one recorded shift per track").
        in_.open(p, std::ios::binary);
    }
    bool ok() const { return in_.good(); }
    std::uint64_t lead() const { return lead_; }
    std::uint64_t stream_frames() const { return lead_ + frames_; }

    // Pass 1: stream frames feeding stats; reject non-finite samples.
    bool pass1(TrackStatistics& stats, bool& all_silent, FailureCode& reason) {
        if (!in_ || !in_.is_open()) { reason = FailureCode::io_error; return false; }
        std::vector<float> buf(2 * 8192);
        std::uint64_t remaining = frames_;
        all_silent = true;
        while (remaining > 0) {
            std::size_t take = (std::size_t)std::min(static_cast<std::uint64_t>(buf.size()/2), remaining);
            in_.read(reinterpret_cast<char*>(buf.data()), (std::streamsize)(take*2*sizeof(float)));
            if (in_.gcount() != (std::streamsize)(take*2*sizeof(float))) { reason = FailureCode::input_invalid; return false; }
            for (std::size_t i = 0; i < take*2; ++i)
                if (!std::isfinite(buf[i])) { reason = FailureCode::input_invalid; return false; }
            for (std::size_t i = 0; i < take; ++i)
                if (buf[2*i] != 0.0f || buf[2*i+1] != 0.0f) { all_silent = false; }
            stats.feed(buf.data(), take);
            remaining -= take;
        }
        in_.clear();
        in_.seekg(0, std::ios::beg); // rewind to start of original for pass 2
        return true;
    }

    // Pass 2: return the next window of the SHIFTED signal ([lead zeros][orig]).
    // Frames in [0,lead_) are zeros; frames >= lead_ come from the file. The
    // cursor advances by stride (windows overlap).
    std::size_t next_window(float* out, std::size_t cap) {
        if (closed_) return 0;
        std::uint64_t start = cursor_;
        std::uint64_t stream_len = lead_ + frames_;
        if (start >= stream_len) { closed_ = true; return 0; }
        std::size_t take = (std::size_t)std::min(static_cast<std::uint64_t>(cap), stream_len - start);

        const std::size_t zeros = start < lead_ ? (std::size_t)std::min<std::uint64_t>(lead_ - start, take) : 0;
        std::fill(out, out + 2 * zeros, 0.0f);
        if (take > zeros) {
            const auto bytes = (std::streamsize)((take - zeros) * 2 * sizeof(float));
            in_.seekg((std::streamoff)((start + zeros - lead_) * 2 * sizeof(float)), std::ios::beg);
            in_.read(reinterpret_cast<char*>(out + 2 * zeros), bytes);
            if (in_.gcount() != bytes) { closed_ = true; return 0; }
        }
        cursor_ += kStrideSamples; // advance by stride so windows overlap
        return take;
    }

private:
    std::ifstream in_;
    std::uint64_t frames_ = 0;
    std::uint64_t lead_ = 0;
    std::uint64_t cursor_ = 0;
    bool closed_ = false;
};

bool write_part_f32(const EngineRequest& req, const float* data, std::size_t count,
                    const std::string& label, FailureCode& reason) {
    std::filesystem::path out = std::filesystem::path(req.output_dir) / (label + ".f32");
    std::ofstream f(out, std::ios::binary);
    if (!f) { reason = FailureCode::io_error; return false; }
    f.write(reinterpret_cast<const char*>(data), static_cast<std::streamsize>(count * sizeof(float)));
    return f.good();
}
#endif // MM_HAVE_DEMUCS

} // namespace

bool run_balanced(const EngineRequest& req, const ProgressCb& progress,
                  StemMap& out, FailureCode& reason, ComputeDevice& used) {
    used = ComputeDevice::cpu;
#if !defined(MM_HAVE_DEMUCS)
    // Engine stack not linked. Safe, non-retryable failure -> host recovery.
    reason = FailureCode::model_invalid;
    return false;
#else
    // HTDemucs only understands 44.1 kHz; the host converts (contracts/worker.md).
    if (req.rate != static_cast<std::uint64_t>(demucscpp::SUPPORTED_SAMPLE_RATE)) {
        reason = FailureCode::input_invalid;
        return false;
    }

    std::filesystem::path model_root(req.model_root);
    auto model_file = model_root / "demucs.ggml";
    if (!std::filesystem::exists(model_file)) { reason = FailureCode::model_invalid; return false; }

    demucscpp::demucs_model model{};
    if (!demucscpp::load_demucs_model(model_file.string(), &model)) {
        reason = FailureCode::model_invalid;
        return false;
    }
    if (!model.is_4sources) { reason = FailureCode::model_invalid; return false; }

    std::filesystem::path in_path = std::filesystem::path(req.output_dir) / req.input_path;

    // ---- Per-track time shift (research.md §3: "one recorded shift per track") --
    // HTDemucs shift is bounded in [0, MAX_SHIFT_SECS). The streaming pass
    // implements it as a bounded left pad: stream = [lead zeros][original N],
    // and the first `lead` output frames are dropped.
    const std::uint64_t max_shift =
        static_cast<std::uint64_t>(demucscpp::MAX_SHIFT_SECS * demucscpp::SUPPORTED_SAMPLE_RATE);
    const std::uint64_t offset_shift =
        req.shift_frames < max_shift ? req.shift_frames : 0;
    const std::uint64_t lead = max_shift - offset_shift;

    InputF32 input(in_path, req.frames, lead);
    if (!input.ok()) { reason = FailureCode::io_error; return false; }

    TrackStatistics stats;
    bool all_silent = false;
    if (!input.pass1(stats, all_silent, reason)) return false;
    if (req.frames == 0) { reason = FailureCode::input_invalid; return false; }

    const float mean = stats.mean();
    const float sd = stats.std(req.frames);

    // ---- Output writers (one headerless f32 per part) ----------------------
    std::vector<std::vector<float>> part_buf(4);
    for (int t = 0; t < 4; ++t)
        part_buf[t].resize(static_cast<std::size_t>(req.frames) * 2, 0.0f);

    // Exact silence bypass (research.md §3): an all-zero track yields zero stems.
    if (all_silent) {
        out.labels.clear();
        for (int t = 0; t < 4; ++t) {
            if (!write_part_f32(req, part_buf[t].data(), part_buf[t].size(),
                                kBalancedLabels[t], reason))
                return false;
            out.labels.push_back({kBalancedLabels[t], std::string(kBalancedLabels[t]) + ".f32"});
        }
        return true;
    }

    out.labels.clear();
    for (int t = 0; t < 4; ++t)
        out.labels.push_back({kBalancedLabels[t], std::string(kBalancedLabels[t]) + ".f32"});

    auto write_finalized = [&](int source, float l, float r, std::uint64_t frame) {
        // The stream includes `lead` shift-pad frames at the front. Drop them:
        // output index = frame - lead, only for frame >= lead (within N).
        if (frame < lead) return;
        std::uint64_t oidx = frame - lead;
        if (oidx >= req.frames) return;
        part_buf[source][2*oidx]   = l * sd + mean;
        part_buf[source][2*oidx+1] = r * sd + mean;
    };

    // ---- Pass 2: bounded streaming overlap-add -----------------------------
    StreamingOverlapAdd::Params sp;
    sp.segment = kSegmentSamples;
    sp.stride = kStrideSamples;
    sp.nb_sources = 4;
    sp.transition_power = demucscpp::TRANSITION_POWER;
    sp.total = lead + req.frames; // includes the shift pad
    sp.parallel = std::max(1, req.threads);

    // Reusable CPU buffers for the per-window inference, one set per window that
    // runs at the same time, made on first use.
    struct CpuBuffers {
        explicit CpuBuffers(int segment) : seg(2, segment, 4), stft(seg.padded_segment_samples) {}
        demucscpp::demucs_segment_buffers seg;
        demucscpp::stft_buffers stft;
    };
    std::mutex mutex; // guards idle_buffers, windows_done and the progress callback
    std::vector<std::unique_ptr<CpuBuffers>> idle_buffers;

    // The GPU runs whole windows. A window it cannot finish, and all later ones,
    // run on the CPU, so a GPU problem costs time and never the job.
#if defined(MM_HAVE_METAL)
    std::unique_ptr<MetalDemucs> gpu;
    std::vector<float> gpu_mix, gpu_out;
    std::string gpu_problem;
    if (req.device == ComputeDevice::gpu) {
        gpu = MetalDemucs::create(model, gpu_problem);
        if (gpu) {
            gpu_mix.resize(2 * sp.segment);
            gpu_out.resize(8 * sp.segment);
            used = ComputeDevice::gpu;
        } else {
            std::cerr << redact("GPU not used: " + gpu_problem) << "\n";
        }
    }
#endif

    // Thrown from the inference callback so a cancel does not wait for the rest
    // of a multi-second window.
    struct InferenceCancelled {};
    std::uint64_t windows_done = 0;
    auto check_cancelled = [&]() {
        std::lock_guard<std::mutex> lock(mutex);
        if (progress && !progress("", 0, 0)) throw InferenceCancelled{};
    };
    auto report = [&](int finished) {
        std::lock_guard<std::mutex> lock(mutex);
        windows_done += finished;
        const std::uint64_t pos = windows_done * sp.stride;
        const std::uint64_t done = pos > lead ? std::min(pos - lead, req.frames) : 0;
        if (progress && !progress("separate", done, req.frames)) throw InferenceCancelled{};
    };
    auto window_fn = [&](const float* normalized, std::size_t len,
                         std::vector<std::vector<float>>& outp, bool& cancelled) {
        (void)cancelled;
        // The streaming core yields normalized interleaved [L R] frames. Build
        // a 2xlen chunk and symmetrically zero-pad to the segment length, run
        // demucs model_inference, undo the center trim, write into outp.
        int chunk_len = (int)len;
        int seg = (int)sp.segment;
        int left_padding = (seg - chunk_len) / 2;
#if defined(MM_HAVE_METAL)
        if (gpu) {
            std::fill(gpu_mix.begin(), gpu_mix.end(), 0.0f);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < chunk_len; ++i)
                    gpu_mix[ch * seg + left_padding + i] = normalized[2 * i + ch];
            if (gpu->run(gpu_mix.data(), gpu_out.data(), gpu_problem)) {
                for (int s = 0; s < 4; ++s)
                    for (int ch = 0; ch < 2; ++ch)
                        for (int k = 0; k < chunk_len; ++k)
                            outp[s][2 * k + ch] = gpu_out[(2 * s + ch) * seg + left_padding + k];
                report(1);
                return;
            }
            std::cerr << redact(gpu_problem + "; continuing on the CPU") << "\n";
            gpu.reset();
            used = ComputeDevice::cpu;
        }
#endif
        std::unique_ptr<CpuBuffers> cpu;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (!idle_buffers.empty()) {
                cpu = std::move(idle_buffers.back());
                idle_buffers.pop_back();
            }
        }
        if (!cpu) cpu = std::make_unique<CpuBuffers>(seg);
        auto& buffers = cpu->seg;
        Eigen::MatrixXf chunk(2, chunk_len);
        for (int i = 0; i < chunk_len; ++i) { chunk(0,i) = normalized[2*i]; chunk(1,i) = normalized[2*i+1]; }
        // buffers.mix is 2xsegment; place the chunk with symmetric zero padding.
        buffers.mix.setZero();
        buffers.mix.block(0, left_padding, 2, chunk_len) = chunk;
        // model_inference expects buffers.mix (2xsegment) and produces
        // buffers.targets_out (4,2,segment) with the center trim applied.
        demucscpp::model_inference(model, buffers, cpu->stft,
                                   [&](float, const std::string&) { check_cancelled(); },
                                   0.0f, 1.0f);
        for (int s = 0; s < 4; ++s)
            for (int k = 0; k < chunk_len; ++k) {
                int cidx = k + left_padding; // undo center trim
                outp[s][2*k]   = buffers.targets_out(s, 0, cidx);
                outp[s][2*k+1] = buffers.targets_out(s, 1, cidx);
            }
        {
            std::lock_guard<std::mutex> lock(mutex);
            idle_buffers.push_back(std::move(cpu));
        }
        report(1);
    };

    bool cancelled = false;
    StreamingOverlapAdd spa;
    bool ok = false;
    try {
        report(0);
        ok = spa.run(
            sp, stats,
            [&](float* buf, std::size_t cap) { return input.next_window(buf, cap); },
            window_fn, write_finalized, cancelled);
    } catch (const InferenceCancelled&) {
        cancelled = true;
    }
    if (!ok || cancelled) { reason = FailureCode::inference_failed; return false; }

    // Write each completed part to disk.
    for (int t = 0; t < 4; ++t) {
        if (!write_part_f32(req, part_buf[t].data(), part_buf[t].size(),
                            kBalancedLabels[t], reason))
            return false;
    }
    return true;
#endif // MM_HAVE_DEMUCS
}

} // namespace mm