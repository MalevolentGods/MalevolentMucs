// demucs_adapter.cpp - native adapter for every Demucs model (T016).
//
// Requires MM_HAVE_DEMUCS (built when MM_ENABLE_ENGINE=ON with vendored
// demucs.cpp + Eigen + BLAS). Reads headerless little-endian interleaved stereo
// float32 input, runs the network (7.8s windows, 25% overlap, shift; see
// model_apply.cpp), and writes per-part outputs as headerless f32 in
// the private output dir, one label per part, same encoding + length as input.
#include "Worker/demucs_adapter.h"

#include "Worker/demucs_metal.h"
#include "Worker/streaming.h"
#include "Protocol/diagnostics.h"

#include <algorithm>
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

// The loaded weights: one hybrid transformer, one per part for the specialist
// models, or the older v3 network without a transformer (Fast).
struct Networks {
    std::vector<std::unique_ptr<demucscpp::demucs_model>> ht;
    std::unique_ptr<demucscpp_v3::demucs_v3_model> v3;

    bool load(const DemucsModel& spec, const std::filesystem::path& root) {
        for (const auto& f : spec.files) {
            const auto path = root / f.name;
            std::error_code ec;
            if (!std::filesystem::is_regular_file(path, ec)) return false;
            if (spec.family == EngineFamily::demucs_fast) {
                v3 = std::make_unique<demucscpp_v3::demucs_v3_model>();
                if (!demucscpp_v3::load_demucs_v3_model(path.string(), v3.get())) return false;
                continue;
            }
            auto m = std::make_unique<demucscpp::demucs_model>();
            if (!demucscpp::load_demucs_model(path.string(), m.get())) return false;
            if (m->is_4sources != (spec.parts.size() == 4)) return false;
            ht.push_back(std::move(m));
        }
        return true;
    }
};

// CPU inference of one window. The buffers are reused between windows.
class CpuDemucs {
public:
    CpuDemucs(const Networks& nets, int segment, int sources) : nets_(nets), sources_(sources) {
        if (nets.v3) v3_ = std::make_unique<demucscpp_v3::demucs_v3_segment_buffers>(2, segment, sources);
        else ht_ = std::make_unique<demucscpp::demucs_segment_buffers>(2, segment, sources);
        stft_ = std::make_unique<demucscpp::stft_buffers>(v3_ ? v3_->padded_segment_samples
                                                              : ht_->padded_segment_samples);
    }
    // `emit(source, targets)` receives each finished source of targets_out.
    template <class Emit>
    void run(const Eigen::MatrixXf& mix, const demucscpp::ProgressCallback& cb, Emit&& emit) {
        if (v3_) {
            v3_->mix = mix;
            demucscpp_v3::model_v3_inference(*nets_.v3, *v3_, *stft_, cb, 0.0f, 1.0f);
            for (int s = 0; s < sources_; ++s) emit(s, v3_->targets_out);
            return;
        }
        for (std::size_t i = 0; i < nets_.ht.size(); ++i) {
            ht_->mix = mix;
            demucscpp::model_inference(*nets_.ht[i], *ht_, *stft_, cb, 0.0f, 1.0f);
            if (nets_.ht.size() > 1) emit(static_cast<int>(i), ht_->targets_out); // specialist i
            else for (int s = 0; s < sources_; ++s) emit(s, ht_->targets_out);
        }
    }

private:
    const Networks& nets_;
    int sources_;
    std::unique_ptr<demucscpp::demucs_segment_buffers> ht_;
    std::unique_ptr<demucscpp_v3::demucs_v3_segment_buffers> v3_;
    std::unique_ptr<demucscpp::stft_buffers> stft_;
};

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

// One part's output, written as its frames are finished. Frames that are skipped are
// silent, so that the file always has the length of the input.
class PartFile {
public:
    PartFile(const EngineRequest& req, const std::string& label)
        : out_(std::filesystem::path(req.output_dir) / (label + ".f32"), std::ios::binary), frames_(req.frames) {
        buffer_.reserve(2 * kBuffered);
    }
    void put(std::uint64_t frame, float l, float r) {
        silence_until(frame);
        add(l, r);
    }
    bool finish() {
        silence_until(frames_);
        flush();
        out_.close();
        return !out_.fail();
    }

private:
    static constexpr std::size_t kBuffered = 16384;
    void silence_until(std::uint64_t frame) { while (at_ < frame) add(0.0f, 0.0f); }
    void add(float l, float r) {
        buffer_.push_back(l);
        buffer_.push_back(r);
        ++at_;
        if (buffer_.size() == 2 * kBuffered) flush();
    }
    void flush() {
        out_.write(reinterpret_cast<const char*>(buffer_.data()), static_cast<std::streamsize>(buffer_.size() * sizeof(float)));
        buffer_.clear();
    }
    std::ofstream out_;
    std::uint64_t frames_, at_ = 0;
    std::vector<float> buffer_;
};
#endif // MM_HAVE_DEMUCS

} // namespace

bool run_demucs(const DemucsModel& spec, const EngineRequest& req, const ProgressCb& progress,
                StemMap& out, FailureCode& reason, ComputeDevice& used) {
    used = ComputeDevice::cpu;
#if !defined(MM_HAVE_DEMUCS)
    // Engine stack not linked. Safe, non-retryable failure -> host recovery.
    (void)spec; (void)req; (void)progress; (void)out;
    reason = FailureCode::model_invalid;
    return false;
#else
    // Demucs only understands 44.1 kHz; the host converts (contracts/worker.md).
    if (req.rate != static_cast<std::uint64_t>(demucscpp::SUPPORTED_SAMPLE_RATE)) {
        reason = FailureCode::input_invalid;
        return false;
    }

    Networks nets;
    if (!nets.load(spec, req.model_root)) { reason = FailureCode::model_invalid; return false; }
    const int parts = static_cast<int>(spec.parts.size());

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
    std::vector<std::unique_ptr<PartFile>> files;
    out.labels.clear();
    for (const auto& part : spec.parts) {
        files.push_back(std::make_unique<PartFile>(req, part));
        out.labels.push_back({part, std::string(part) + ".f32"});
    }
    auto finish_files = [&] {
        for (auto& f : files)
            if (!f->finish()) { reason = FailureCode::io_error; return false; }
        return true;
    };

    // Exact silence bypass (research.md §3): an all-zero track yields zero stems.
    if (all_silent) return finish_files();

    auto write_finalized = [&](int source, float l, float r, std::uint64_t frame) {
        // The stream includes `lead` shift-pad frames at the front. Drop them:
        // output index = frame - lead, only for frame >= lead (within N).
        if (frame < lead) return;
        std::uint64_t oidx = frame - lead;
        if (oidx >= req.frames) return;
        files[static_cast<std::size_t>(source)]->put(oidx, l * sd + mean, r * sd + mean);
    };

    // ---- Pass 2: bounded streaming overlap-add -----------------------------
    StreamingOverlapAdd::Params sp;
    sp.segment = kSegmentSamples;
    sp.stride = kStrideSamples;
    sp.nb_sources = parts;
    sp.transition_power = demucscpp::TRANSITION_POWER;
    sp.total = lead + req.frames; // includes the shift pad
    sp.parallel = std::max(1, req.threads);

    // One set of CPU buffers per window that runs at the same time, made on first use.
    std::mutex mutex; // guards idle, windows_done and the progress callback
    std::vector<std::unique_ptr<CpuDemucs>> idle;

    // The GPU runs whole windows. A window it cannot finish, and all later ones,
    // run on the CPU, so a GPU problem costs time and never the job.
#if defined(MM_HAVE_METAL)
    std::unique_ptr<MetalDemucs> gpu;
    std::mutex gpu_mutex; // one window at a time: guards everything named gpu, and used
    std::vector<float> gpu_mix, gpu_out;
    std::string gpu_problem;
    if (req.device == ComputeDevice::gpu) {
        std::vector<const demucscpp::demucs_model*> ht;
        for (const auto& m : nets.ht) ht.push_back(m.get());
        gpu = MetalDemucs::create(ht, nets.v3.get(), parts, gpu_problem);
        if (gpu) {
            gpu_mix.resize(2 * sp.segment);
            gpu_out.resize(2 * parts * sp.segment);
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
        if (std::unique_lock<std::mutex> gpu_lock(gpu_mutex); gpu) {
            std::fill(gpu_mix.begin(), gpu_mix.end(), 0.0f);
            for (int ch = 0; ch < 2; ++ch)
                for (int i = 0; i < chunk_len; ++i)
                    gpu_mix[ch * seg + left_padding + i] = normalized[2 * i + ch];
            if (gpu->run(gpu_mix.data(), gpu_out.data(), gpu_problem)) {
                for (int s = 0; s < parts; ++s)
                    for (int ch = 0; ch < 2; ++ch)
                        for (int k = 0; k < chunk_len; ++k)
                            outp[s][2 * k + ch] = gpu_out[(2 * s + ch) * seg + left_padding + k];
                gpu_lock.unlock();
                report(1);
                return;
            }
            std::cerr << redact(gpu_problem + "; continuing on the CPU") << "\n";
            gpu.reset();
            used = ComputeDevice::cpu;
        }
#endif
        std::unique_ptr<CpuDemucs> cpu;
        {
            std::lock_guard<std::mutex> lock(mutex);
            if (!idle.empty()) {
                cpu = std::move(idle.back());
                idle.pop_back();
            }
        }
        if (!cpu) cpu = std::make_unique<CpuDemucs>(nets, seg, parts);
        Eigen::MatrixXf mix = Eigen::MatrixXf::Zero(2, seg);
        for (int i = 0; i < chunk_len; ++i)
            for (int ch = 0; ch < 2; ++ch) mix(ch, left_padding + i) = normalized[2 * i + ch];
        cpu->run(mix,
                 [&](float, const std::string&) { check_cancelled(); },
                 [&](int s, const auto& targets) {
                     for (int k = 0; k < chunk_len; ++k)
                         for (int ch = 0; ch < 2; ++ch)
                             outp[s][2 * k + ch] = targets(s, ch, k + left_padding); // undo center trim
                 });
        {
            std::lock_guard<std::mutex> lock(mutex);
            idle.push_back(std::move(cpu));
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

    return finish_files();
#endif // MM_HAVE_DEMUCS
}

} // namespace mm