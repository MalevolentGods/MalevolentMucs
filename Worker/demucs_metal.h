// demucs_metal.h - Demucs window inference on the Mac GPU, for every model.
//
// Runs the same networks as demucs.cpp (model_inference, model_v3_inference),
// from the same loaded weights, each as one MPSGraph (Metal, a system framework: nothing to bundle). Only
// compiled when MM_HAVE_METAL is set. The rest of the pipeline (normalisation
// over the track, overlap-add, output files) is shared with the CPU path.
#ifndef MM_WORKER_DEMUCS_METAL_H
#define MM_WORKER_DEMUCS_METAL_H

#include <memory>
#include <string>
#include <vector>

namespace demucscpp { struct demucs_model; }
namespace demucscpp_v3 { struct demucs_v3_model; }

namespace mm {

class MetalDemucs {
public:
    // Null when this Mac has no usable GPU; `why` then says so. Runs `v3` when
    // it is set, else `ht`: one network for all `sources`, or one per source.
    // The weights are only read during the call.
    static std::unique_ptr<MetalDemucs> create(const std::vector<const demucscpp::demucs_model*>& ht,
                                               const demucscpp_v3::demucs_v3_model* v3,
                                               int sources, std::string& why);
    ~MetalDemucs();

    // One window. `mix` holds planar stereo [2][segment], `out` receives planar
    // [sources][2][segment] in the model's source order. False when the GPU reports
    // an error or returns non-finite samples.
    bool run(const float* mix, float* out, std::string& why);

private:
    struct Impl;
    explicit MetalDemucs(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

} // namespace mm

#endif // MM_WORKER_DEMUCS_METAL_H
