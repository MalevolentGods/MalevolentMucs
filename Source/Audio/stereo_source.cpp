// stereo_source.cpp - interleaved stereo audio, read in pieces.
#include "Audio/stereo_source.h"

#include <algorithm>
#include <fstream>

namespace mm {
namespace {

class FileSource final : public StereoSource {
public:
    explicit FileSource(const std::filesystem::path& file) : in_(file, std::ios::binary) {
        if (!in_) error_ = "The audio could not be read.";
    }
    std::size_t read(float* out, std::size_t frames) override {
        if (!error_.empty() || done_) return 0;
        in_.read(reinterpret_cast<char*>(out), static_cast<std::streamsize>(frames * 2 * sizeof(float)));
        const auto got = static_cast<std::size_t>(in_.gcount());
        done_ = got < frames * 2 * sizeof(float);
        if (in_.bad() || got % (2 * sizeof(float)) != 0) {
            error_ = "The audio could not be read.";
            return 0;
        }
        return got / (2 * sizeof(float));
    }

private:
    std::ifstream in_;
    bool done_ = false;
};

class MemorySource final : public StereoSource {
public:
    explicit MemorySource(const std::vector<float>& s) : samples_(s) {}
    std::size_t read(float* out, std::size_t frames) override {
        const std::size_t n = std::min(frames, samples_.size() / 2 - at_);
        std::copy_n(samples_.begin() + static_cast<std::ptrdiff_t>(at_ * 2), n * 2, out);
        at_ += n;
        return n;
    }

private:
    const std::vector<float>& samples_;
    std::size_t at_ = 0;
};

class SumSource final : public StereoSource {
public:
    SumSource(const std::vector<std::pair<std::filesystem::path, float>>& files, FrameCount frames) : left_(frames) {
        for (auto& f : files) parts_.emplace_back(open_f32(f.first), f.second);
    }
    std::size_t read(float* out, std::size_t frames) override {
        const auto n = static_cast<std::size_t>(std::min<FrameCount>(frames, left_));
        std::fill(out, out + n * 2, 0.0f);
        piece_.resize(n * 2);
        for (auto& [source, gain] : parts_) {
            if (source->read(piece_.data(), n) != n) {
                error_ = source->error().empty() ? "A part has the wrong length." : source->error();
                return 0;
            }
            for (std::size_t i = 0; i < n * 2; ++i) out[i] += gain * piece_[i];
        }
        left_ -= n;
        return n;
    }

private:
    std::vector<std::pair<std::unique_ptr<StereoSource>, float>> parts_;
    std::vector<float> piece_;
    FrameCount left_;
};

} // namespace

std::unique_ptr<StereoSource> open_f32(const std::filesystem::path& file) { return std::make_unique<FileSource>(file); }
std::unique_ptr<StereoSource> from_memory(const std::vector<float>& samples) { return std::make_unique<MemorySource>(samples); }
std::unique_ptr<StereoSource> sum_of(const std::vector<std::pair<std::filesystem::path, float>>& files, FrameCount frames) {
    return std::make_unique<SumSource>(files, frames);
}

bool write_f32(StereoSource& in, const std::filesystem::path& file, std::string& err, CancelFlag cancel) {
    err.clear();
    std::ofstream f(file, std::ios::binary | std::ios::trunc);
    std::vector<float> piece(kPieceFrames * 2);
    while (f) {
        if (is_cancelled(cancel)) return false;
        const std::size_t n = in.read(piece.data(), kPieceFrames);
        if (n == 0) {
            err = in.error();
            f.close();
            if (!err.empty() || f) return err.empty();
            break;
        }
        f.write(reinterpret_cast<const char*>(piece.data()), static_cast<std::streamsize>(n * 2 * sizeof(float)));
    }
    err = "Could not store the audio. Check the free disk space.";
    return false;
}

} // namespace mm
