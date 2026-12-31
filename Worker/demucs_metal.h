// demucs_metal.h - HTDemucs 4-source window inference on the Mac GPU.
//
// Runs the same network as demucs.cpp's model_inference, from the same loaded
// weights, as one MPSGraph (Metal, a system framework: nothing to bundle). Only
// compiled when MM_HAVE_METAL is set. The rest of the pipeline (normalisation
// over the track, overlap-add, output files) is shared with the CPU path.
#ifndef MM_WORKER_DEMUCS_METAL_H
#define MM_WORKER_DEMUCS_METAL_H

#include <memory>
#include <string>

namespace demucscpp { struct demucs_model; }

namespace mm {

class MetalDemucs {
public:
    // Null when this Mac has no usable GPU; `why` then says so. `model` is only
    // read during the call.
    static std::unique_ptr<MetalDemucs> create(const demucscpp::demucs_model& model,
                                               std::string& why);
    ~MetalDemucs();

    // One window. `mix` holds planar stereo [2][segment], `out` receives planar
    // [4][2][segment] in the model's source order. False when the GPU reports
    // an error or returns non-finite samples.
    bool run(const float* mix, float* out, std::string& why);

private:
    struct Impl;
    explicit MetalDemucs(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

} // namespace mm

#endif // MM_WORKER_DEMUCS_METAL_H
