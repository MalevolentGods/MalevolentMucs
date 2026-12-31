// demucs_metal.mm - Demucs on the GPU through MPSGraph. See demucs_metal.h.
//
// The graph follows demucs.cpp (model_inference.cpp, encdec.cpp, layers.cpp,
// crosstransformer.cpp) step by step, including its n-1 variances, so the CPU
// and GPU stems agree to within float rounding. Tensors are [1, C, F, T] (NCHW).
// The time branch uses F = 1, which lets both branches share every layer.
#include "Worker/demucs_metal.h"

#include "dsp.hpp"
#include "model.hpp"

#import <Metal/Metal.h>
#import <MetalPerformanceShadersGraph/MetalPerformanceShadersGraph.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace mm {
namespace {

using T = MPSGraphTensor*;

constexpr int kFft = demucscpp::FFT_WINDOW_SIZE;
constexpr int kHop = demucscpp::FFT_HOP_SIZE;
constexpr int kBins = kFft / 2;                       // the Nyquist bin is dropped
constexpr int kFrames = demucscpp::FREQ_BRANCH_LEN;
constexpr int kSegment = demucscpp::TIME_BRANCH_LEN_IN;
constexpr int kPad = kHop / 2 * 3;                    // demucs_segment_buffers::pad
constexpr int kPadded = 2 * kPad + kFrames * kHop;    // padded segment
constexpr int kBlocks = kPadded / kHop + kFft / kHop; // hops in the centre-padded STFT input
constexpr int kEdgeFrames = 2;                        // STFT frames dropped at each end
constexpr float kEps = 1e-5f;

NSArray<NSNumber*>* dims(std::initializer_list<int> d) {
    NSMutableArray* a = [NSMutableArray arrayWithCapacity:d.size()];
    for (int v : d) [a addObject:@(v)];
    return a;
}

// Eigen tensors are column-major, MPSGraph is row-major.
std::vector<float> row_major(const Eigen::Tensor1dXf& t) { return {t.data(), t.data() + t.size()}; }
std::vector<float> row_major(const Eigen::VectorXf& t) { return {t.data(), t.data() + t.size()}; }
std::vector<float> row_major(const Eigen::MatrixXf& m) {
    std::vector<float> v; v.reserve(static_cast<std::size_t>(m.size()));
    for (int i = 0; i < m.rows(); ++i) for (int j = 0; j < m.cols(); ++j) v.push_back(m(i, j));
    return v;
}
std::vector<float> row_major(const Eigen::Tensor3dXf& t) {
    std::vector<float> v; v.reserve(static_cast<std::size_t>(t.size()));
    for (int i = 0; i < t.dimension(0); ++i) for (int j = 0; j < t.dimension(1); ++j)
        for (int k = 0; k < t.dimension(2); ++k) v.push_back(t(i, j, k));
    return v;
}
std::vector<float> row_major(const Eigen::Tensor4dXf& t) {
    std::vector<float> v; v.reserve(static_cast<std::size_t>(t.size()));
    for (int i = 0; i < t.dimension(0); ++i) for (int j = 0; j < t.dimension(1); ++j)
        for (int k = 0; k < t.dimension(2); ++k) for (int l = 0; l < t.dimension(3); ++l) v.push_back(t(i, j, k, l));
    return v;
}

// Layers and transforms that every Demucs network uses.
struct Layers {
    MPSGraph* g;

    // ---- small helpers -----------------------------------------------------
    T constant(const std::vector<float>& v, NSArray<NSNumber*>* shape) {
        return [g constantWithData:[NSData dataWithBytes:v.data() length:v.size() * sizeof(float)]
                             shape:shape dataType:MPSDataTypeFloat32];
    }
    template <class W> T channels(const W& w) { return constant(row_major(w), dims({1, static_cast<int>(w.size()), 1, 1})); }
    template <class W> T last(const W& w) { return constant(row_major(w), dims({1, 1, static_cast<int>(w.size())})); }
    T scalar(double v) { return [g constantWithScalar:v dataType:MPSDataTypeFloat32]; }
    T add(T a, T b) { return [g additionWithPrimaryTensor:a secondaryTensor:b name:nil]; }
    T sub(T a, T b) { return [g subtractionWithPrimaryTensor:a secondaryTensor:b name:nil]; }
    T mul(T a, T b) { return [g multiplicationWithPrimaryTensor:a secondaryTensor:b name:nil]; }
    T div(T a, T b) { return [g divisionWithPrimaryTensor:a secondaryTensor:b name:nil]; }
    T matmul(T a, T b) { return [g matrixMultiplicationWithPrimaryTensor:a secondaryTensor:b name:nil]; }
    T reshape(T x, std::initializer_list<int> s) { return [g reshapeTensor:x withShape:dims(s) name:nil]; }
    T permute(T x, std::initializer_list<int> p) { return [g transposeTensor:x permutation:dims(p) name:nil]; }
    T slice(T x, int axis, int start, int len) { return [g sliceTensor:x dimension:axis start:start length:len name:nil]; }
    int size(T x, int axis) { return x.shape[static_cast<NSUInteger>(axis)].intValue; }

    T gelu(T x) {
        T e = [g erfWithTensor:mul(x, scalar(1.0 / std::sqrt(2.0))) name:nil];
        return mul(mul(x, scalar(0.5)), add(e, scalar(1.0)));
    }
    T glu(T x) {
        const int half = size(x, 1) / 2;
        return mul(slice(x, 1, 0, half), [g sigmoidWithTensor:slice(x, 1, half, half) name:nil]);
    }
    // Mean and sample standard deviation over `axes`, which hold n values.
    std::pair<T, T> stats(T x, NSArray<NSNumber*>* axes, double eps) {
        double n = 1;
        for (NSNumber* a in axes) n *= x.shape[a.unsignedIntegerValue].doubleValue;
        T mean = [g meanOfTensor:x axes:axes name:nil];
        T sq = [g squareWithTensor:sub(x, mean) name:nil];
        T var = div([g reductionSumWithTensor:sq axes:axes name:nil], scalar(n - 1));
        return {mean, [g squareRootWithTensor:add(var, scalar(eps)) name:nil]};
    }

    // ---- layers --------------------------------------------------------------
    // Weights are [out, in, F, T]. `extra` pads the end, where demucs.cpp rounds
    // the output length up.
    template <class W>
    T conv(T x, const W& w, const Eigen::Tensor1dXf& b, bool along_f, int stride = 1, int pad = 0,
           int dilation = 1, int extra = 0) {
        const int k = static_cast<int>(w.dimension(2));
        T wt = constant(row_major(w), along_f ? dims({static_cast<int>(w.dimension(0)), static_cast<int>(w.dimension(1)), k, 1})
                                              : dims({static_cast<int>(w.dimension(0)), static_cast<int>(w.dimension(1)), 1, k}));
        return conv_with(x, wt, b, along_f ? stride : 1, along_f ? 1 : stride, along_f ? pad : 0, along_f ? extra : 0,
                         along_f ? 0 : pad, along_f ? 0 : extra, along_f ? dilation : 1, along_f ? 1 : dilation);
    }
    T conv_with(T x, T w, const Eigen::Tensor1dXf& b, int sf, int st, int pf, int ef, int pt, int et, int df, int dt) {
        auto* d = [MPSGraphConvolution2DOpDescriptor
            descriptorWithStrideInX:static_cast<NSUInteger>(st) strideInY:static_cast<NSUInteger>(sf)
                    dilationRateInX:static_cast<NSUInteger>(dt) dilationRateInY:static_cast<NSUInteger>(df) groups:1
                        paddingLeft:static_cast<NSUInteger>(pt) paddingRight:static_cast<NSUInteger>(pt + et)
                         paddingTop:static_cast<NSUInteger>(pf) paddingBottom:static_cast<NSUInteger>(pf + ef)
                       paddingStyle:MPSGraphPaddingStyleExplicit
                         dataLayout:MPSGraphTensorNamedDataLayoutNCHW
                      weightsLayout:MPSGraphTensorNamedDataLayoutOIHW];
        return add([g convolution2DWithSourceTensor:x weightsTensor:w descriptor:d name:nil], channels(b));
    }
    // Transposed convolution, uncropped. PyTorch stores these weights as
    // [in, out, k], which is what the gradient of a forward convolution expects
    // as OIHW.
    template <class W>
    T conv_tr(T x, const W& w, const Eigen::Tensor1dXf& b, bool along_f, int stride = 4) {
        const int in = static_cast<int>(w.dimension(0)), out = static_cast<int>(w.dimension(1)), k = static_cast<int>(w.dimension(2));
        T wt = constant(row_major(w), along_f ? dims({in, out, k, 1}) : dims({in, out, 1, k}));
        const int full = (size(x, along_f ? 2 : 3) - 1) * stride + k;
        auto* d = [MPSGraphConvolution2DOpDescriptor
            descriptorWithStrideInX:static_cast<NSUInteger>(along_f ? 1 : stride) strideInY:static_cast<NSUInteger>(along_f ? stride : 1)
                    dilationRateInX:1 dilationRateInY:1 groups:1
                        paddingLeft:0 paddingRight:0 paddingTop:0 paddingBottom:0
                       paddingStyle:MPSGraphPaddingStyleExplicit
                         dataLayout:MPSGraphTensorNamedDataLayoutNCHW
                      weightsLayout:MPSGraphTensorNamedDataLayoutOIHW];
        T y = [g convolutionTranspose2DWithSourceTensor:x weightsTensor:wt
                                            outputShape:along_f ? dims({1, out, full, size(x, 3)}) : dims({1, out, 1, full})
                                             descriptor:d name:nil];
        return add(y, channels(b));
    }

    // GroupNorm(1): each frequency row is a separate batch item in the model.
    T group_norm(T x, const Eigen::Tensor1dXf& w, const Eigen::Tensor1dXf& b) {
        auto [mean, sd] = stats(x, @[ @1, @3 ], kEps);
        return add(mul(div(sub(x, mean), sd), channels(w)), channels(b));
    }
    // GroupNorm over `groups` channel groups, all frequencies and all frames.
    T group_norm(T x, const Eigen::Tensor1dXf& w, const Eigen::Tensor1dXf& b, int groups) {
        const int c = size(x, 1), f = size(x, 2), t = size(x, 3);
        T y = reshape(x, {1, groups, c / groups, f, t});
        auto [mean, sd] = stats(y, @[ @2, @3, @4 ], kEps);
        return add(mul(reshape(div(sub(y, mean), sd), {1, c, f, t}), channels(w)), channels(b));
    }
    // Encoder and decoder steps. `inner` is the residual block of the layer.
    template <class M, class F> T encoder(const M& m, T x, int i, F&& inner) {
        T y = gelu(conv(x, m.encoder_conv_weight[i], m.encoder_conv_bias[i], true, 4, 2));
        return glu(conv(inner(y), m.encoder_rewrite_weight[i], m.encoder_rewrite_bias[i], true));
    }
    template <class M, class F> T time_encoder(const M& m, T x, int i, F&& inner) {
        const int extra = (4 - size(x, 3) % 4) % 4;
        T y = gelu(conv(x, m.tencoder_conv_weight[i], m.tencoder_conv_bias[i], false, 4, 2, 1, extra));
        return glu(conv(inner(y), m.tencoder_rewrite_weight[i], m.tencoder_rewrite_bias[i], false));
    }
    T conv_3x3(T x, const Eigen::Tensor4dXf& w, const Eigen::Tensor1dXf& b) {
        T wt = constant(row_major(w), dims({static_cast<int>(w.dimension(0)), static_cast<int>(w.dimension(1)), 3, 3}));
        return conv_with(x, wt, b, 1, 1, 1, 0, 1, 0, 1, 1);
    }

    // ---- STFT ------------------------------------------------------------------
    MPSGraphFFTDescriptor* fft(bool inverse) {
        auto* d = [MPSGraphFFTDescriptor descriptor];
        d.inverse = inverse;
        d.scalingMode = MPSGraphFFTScalingModeUnitary;
        return d;
    }
    // [1, 2, 1, segment] -> [1, 4, bins, frames], complex as channels.
    T spectrogram(T mix, T window) {
        // Two mirrored paddings: demucs' own, then the centred STFT's.
        std::vector<std::int32_t> inner(kPadded), index(static_cast<std::size_t>(kBlocks) * kHop);
        for (int i = 0; i < kPadded; ++i) {
            const int s = i - kPad;
            inner[i] = s < 0 ? -1 - s : s >= kSegment ? 2 * kSegment - 1 - s : s;
        }
        for (int i = 0; i < kBlocks * kHop; ++i) {
            const int s = i - kFft / 2;
            index[i] = inner[s < 0 ? -1 - s : s >= kPadded ? 2 * kPadded - 1 - s : s];
        }
        T idx = [g constantWithData:[NSData dataWithBytes:index.data() length:index.size() * sizeof(std::int32_t)]
                              shape:dims({static_cast<int>(index.size())}) dataType:MPSDataTypeInt32];
        T x = [g gatherWithUpdatesTensor:reshape(mix, {2, kSegment}) indicesTensor:idx axis:1 batchDimensions:0 name:nil];
        x = reshape(x, {2, kBlocks, kHop});
        NSMutableArray<T>* parts = [NSMutableArray array];
        for (int k = 0; k < kFft / kHop; ++k) [parts addObject:slice(x, 1, kEdgeFrames + k, kFrames)];
        x = mul([g concatTensors:parts dimension:2 name:nil], window);
        x = slice([g realToHermiteanFFTWithTensor:x axes:@[ @2 ] descriptor:fft(false) name:nil], 2, 0, kBins);
        T re = reshape([g realPartOfTensor:x name:nil], {2, 1, kFrames, kBins});
        T im = reshape([g imaginaryPartOfTensor:x name:nil], {2, 1, kFrames, kBins});
        x = reshape([g concatTensors:@[ re, im ] dimension:1 name:nil], {1, 4, kFrames, kBins});
        return permute(x, {0, 1, 3, 2});
    }
    // [1, 4 * sources, bins, frames] -> [2 * sources, segment]
    T waveform(T spec, T window, const std::vector<float>& window_sum) {
        const int n = size(spec, 1) / 2;
        T x = permute(reshape(spec, {n, 2, kBins, kFrames}), {0, 1, 3, 2});
        x = [g padTensor:x withPaddingMode:MPSGraphPaddingModeConstant leftPadding:dims({0, 0, 0, 0})
            rightPadding:dims({0, 0, 0, 1}) constantValue:0.0 name:nil];
        T z = [g complexTensorWithRealTensor:reshape(slice(x, 1, 0, 1), {n, kFrames, kBins + 1})
                             imaginaryTensor:reshape(slice(x, 1, 1, 1), {n, kFrames, kBins + 1}) name:nil];
        x = mul([g HermiteanToRealFFTWithTensor:z axes:@[ @2 ] descriptor:fft(true) name:nil], window);
        T sum = nil;
        for (int k = 0; k < kFft / kHop; ++k) {
            const int before = kEdgeFrames + k;
            T part = [g padTensor:slice(x, 2, k * kHop, kHop) withPaddingMode:MPSGraphPaddingModeConstant
                      leftPadding:dims({0, before, 0}) rightPadding:dims({0, kBlocks - kFrames - before, 0})
                    constantValue:0.0 name:nil];
            sum = sum ? add(sum, part) : part;
        }
        std::vector<float> norm(window_sum);
        for (auto& v : norm) v = 1.0f / (v + 1e-8f);
        sum = mul(reshape(sum, {n, kBlocks * kHop}), constant(norm, dims({1, kBlocks * kHop})));
        return slice(sum, 1, kFft / 2 + kPad, kSegment);
    }

    // Everything around the network: [1, 2, 1, segment] -> [2 * outputs, segment].
    // `network` turns the normalised spectrogram and mix into those of the
    // outputs. `only` >= 0 keeps that single source.
    template <class F> T whole_window(T mix, int only, F&& network) {
        const auto w = demucscpp::stft_buffers::init_const_hann_window();
        const auto wsum = demucscpp::stft_buffers::init_const_normalized_window(w, kPadded / kHop + 1);
        T window = constant(w, dims({1, 1, kFft}));

        T x = spectrogram(mix, window);
        // demucs.cpp divides by sqrt(var) + 1e-5 here, not sqrt(var + eps).
        auto [mean, sd] = stats(x, @[ @0, @1, @2, @3 ], 0.0);
        auto [mean_t, sd_t] = stats(mix, @[ @0, @1, @2, @3 ], 0.0);
        x = div(sub(x, mean), add(sd, scalar(kEps)));
        T xt = div(sub(mix, mean_t), add(sd_t, scalar(kEps)));
        network(x, xt);
        if (only >= 0) {
            x = slice(x, 1, 4 * only, 4);
            xt = slice(xt, 1, 2 * only, 2);
        }
        const int outputs = size(xt, 1);
        x = waveform(add(mul(x, sd), mean), window, wsum);
        return add(x, reshape(add(mul(xt, sd_t), mean_t), {outputs, kSegment}));
    }
    // Added to the output of the first frequency encoder. Scale 10 * 0.2.
    T add_freq_embedding(T x, const Eigen::MatrixXf& weight) {
        const Eigen::MatrixXf emb = weight.transpose() * 2.0f;
        return add(x, constant(row_major(emb), dims({1, static_cast<int>(emb.rows()), static_cast<int>(emb.cols()), 1})));
    }
};

// Hybrid transformer: Balanced, High quality and Extended.
struct HtBuilder : Layers {
    const demucscpp::demucs_model& m;
    HtBuilder(MPSGraph* graph, const demucscpp::demucs_model& model) : Layers{graph}, m(model) {}

    T dconv(T x, int branch, int encdec, int layer) {
        for (int i = 0; i < 2; ++i) {
            T y = conv(x, m.dconv_layers_0_conv1d_weight[branch][encdec][layer][i],
                       m.dconv_layers_0_conv1d_bias[branch][encdec][layer][i], false, 1, 1 << i, 1 << i);
            y = gelu(group_norm(y, m.dconv_layers_1_groupnorm_weight[branch][encdec][layer][i],
                                m.dconv_layers_1_groupnorm_bias[branch][encdec][layer][i]));
            y = conv(y, m.dconv_layers_3_conv1d_weight[branch][encdec][layer][i],
                     m.dconv_layers_3_conv1d_bias[branch][encdec][layer][i], false);
            y = glu(group_norm(y, m.dconv_layers_4_groupnorm_weight[branch][encdec][layer][i],
                               m.dconv_layers_4_groupnorm_bias[branch][encdec][layer][i]));
            x = add(x, mul(y, channels(m.dconv_layers_6_scale[branch][encdec][layer][i])));
        }
        return x;
    }
    T decoder(T x, T skip, int i) {
        T y = glu(conv_3x3(add(x, skip), m.decoder_rewrite_weight[i], m.decoder_rewrite_bias[i]));
        y = slice(conv_tr(dconv(y, 0, 1, 3 - i), m.decoder_conv_tr_weight[i], m.decoder_conv_tr_bias[i], true), 2, 2, size(x, 2) * 4);
        return i < 3 ? gelu(y) : y;
    }
    T time_decoder(T x, T skip, int i, int out_len) {
        T y = glu(conv(add(x, skip), m.tdecoder_rewrite_weight[i], m.tdecoder_rewrite_bias[i], false, 1, 1));
        y = slice(conv_tr(dconv(y, 1, 1, 3 - i), m.tdecoder_conv_tr_weight[i], m.tdecoder_conv_tr_bias[i], false), 3, 2, out_len);
        return i < 3 ? gelu(y) : y;
    }

    // ---- transformer, on [1, tokens, channels] ---------------------------------
    T layer_norm(T x, const Eigen::Tensor1dXf& w, const Eigen::Tensor1dXf& b) {
        auto [mean, sd] = stats(x, @[ @2 ], kEps);
        return add(mul(div(sub(x, mean), sd), last(w)), last(b));
    }
    T linear(T x, const Eigen::MatrixXf& w, const Eigen::VectorXf& b) {
        const Eigen::MatrixXf wt = w.transpose();
        return add(matmul(x, constant(row_major(wt), dims({static_cast<int>(wt.rows()), static_cast<int>(wt.cols())}))), last(b));
    }
    T heads(T x, int c) { return permute(reshape(x, {1, size(x, 1), 8, c / 8}), {0, 2, 1, 3}); }

    struct LayerWeights {
        const Eigen::Tensor1dXf &norm_q_w, &norm_q_b, &norm_k_w, &norm_k_b;
        const Eigen::MatrixXf& in_w; const Eigen::VectorXf& in_b;
        const Eigen::MatrixXf& out_w; const Eigen::VectorXf& out_b;
        const Eigen::VectorXf& gamma1;
        const Eigen::Tensor1dXf &norm_ff_w, &norm_ff_b;
        const Eigen::MatrixXf& l1_w; const Eigen::VectorXf& l1_b;
        const Eigen::MatrixXf& l2_w; const Eigen::VectorXf& l2_b;
        const Eigen::VectorXf& gamma2;
        const Eigen::Tensor1dXf &norm_out_w, &norm_out_b;
    };
    T transformer_layer(T q, T k, const LayerWeights& w) {
        const int c = size(q, 2), tokens = size(q, 1);
        T qn = layer_norm(q, w.norm_q_w, w.norm_q_b);
        T kn = q == k ? qn : layer_norm(k, w.norm_k_w, w.norm_k_b);
        auto project = [&](T x, int i) {
            const Eigen::MatrixXf p = w.in_w.block(i * c, 0, c, c);
            const Eigen::VectorXf b = w.in_b.segment(i * c, c);
            return heads(linear(x, p, b), c);
        };
        T Q = project(qn, 0), K = project(kn, 1), V = project(kn, 2);
        T scores = mul(matmul(Q, permute(K, {0, 1, 3, 2})), scalar(1.0 / std::sqrt(c / 8.0)));
        T att = matmul([g softMaxWithTensor:scores axis:3 name:nil], V);
        att = reshape(permute(att, {0, 2, 1, 3}), {1, tokens, c});
        q = add(q, mul(linear(att, w.out_w, w.out_b), last(w.gamma1)));
        T ff = gelu(linear(layer_norm(q, w.norm_ff_w, w.norm_ff_b), w.l1_w, w.l1_b));
        q = add(q, mul(linear(ff, w.l2_w, w.l2_b), last(w.gamma2)));
        auto [mean, sd] = stats(q, @[ @1, @2 ], kEps); // GroupNorm(1) over all tokens
        return add(mul(div(sub(q, mean), sd), last(w.norm_out_w)), last(w.norm_out_b));
    }
    T self_layer(T x, int branch, int i) {
        const auto& c = *m.crosstransformer;
        return transformer_layer(x, x, {
            c.crosstransformer_my_layers_norm1_weight[branch][i], c.crosstransformer_my_layers_norm1_bias[branch][i],
            c.crosstransformer_my_layers_norm1_weight[branch][i], c.crosstransformer_my_layers_norm1_bias[branch][i],
            c.crosstransformer_my_layers_self_attn_in_proj_weight[branch][i], c.crosstransformer_my_layers_self_attn_in_proj_bias[branch][i],
            c.crosstransformer_my_layers_self_attn_out_proj_weight[branch][i], c.crosstransformer_my_layers_self_attn_out_proj_bias[branch][i],
            c.crosstransformer_my_layers_gamma_1_scale[branch][i],
            c.crosstransformer_my_layers_norm2_weight[branch][i], c.crosstransformer_my_layers_norm2_bias[branch][i],
            c.crosstransformer_my_layers_linear1_weight[branch][i], c.crosstransformer_my_layers_linear1_bias[branch][i],
            c.crosstransformer_my_layers_linear2_weight[branch][i], c.crosstransformer_my_layers_linear2_bias[branch][i],
            c.crosstransformer_my_layers_gamma_2_scale[branch][i],
            c.crosstransformer_my_layers_norm_out_weight[branch][i], c.crosstransformer_my_layers_norm_out_bias[branch][i]});
    }
    T cross_layer(T q, T k, int branch, int i) {
        const auto& c = *m.crosstransformer;
        return transformer_layer(q, k, {
            c.crosstransformer_cross_layers_norm1_weight[branch][i], c.crosstransformer_cross_layers_norm1_bias[branch][i],
            c.crosstransformer_cross_layers_norm2_weight[branch][i], c.crosstransformer_cross_layers_norm2_bias[branch][i],
            c.crosstransformer_cross_layers_cross_attn_in_proj_weight[branch][i], c.crosstransformer_cross_layers_cross_attn_in_proj_bias[branch][i],
            c.crosstransformer_cross_layers_cross_attn_out_proj_weight[branch][i], c.crosstransformer_cross_layers_cross_attn_out_proj_bias[branch][i],
            c.crosstransformer_cross_layers_gamma_1_scale[branch][i],
            c.crosstransformer_cross_layers_norm3_weight[branch][i], c.crosstransformer_cross_layers_norm3_bias[branch][i],
            c.crosstransformer_cross_layers_linear1_weight[branch][i], c.crosstransformer_cross_layers_linear1_bias[branch][i],
            c.crosstransformer_cross_layers_linear2_weight[branch][i], c.crosstransformer_cross_layers_linear2_bias[branch][i],
            c.crosstransformer_cross_layers_gamma_2_scale[branch][i],
            c.crosstransformer_cross_layers_norm_out_weight[branch][i], c.crosstransformer_cross_layers_norm_out_bias[branch][i]});
    }

    // Positions as in crosstransformer.cpp: 2-D for frequency, 1-D for time.
    T freq_positions(int c, int bins, int frames) {
        std::vector<float> v(static_cast<std::size_t>(c) * bins * frames);
        const int half = c / 2;
        for (int t = 0; t < frames; ++t) for (int f = 0; f < bins; ++f) {
            float* p = &v[(static_cast<std::size_t>(t) * bins + f) * c];
            for (int j = 0; j < half / 2; ++j) {
                const float w = std::exp(2.0f * j * (-std::log(10000.0f) / half));
                p[2 * j] = std::sin(t * w);          p[2 * j + 1] = std::cos(t * w);
                p[half + 2 * j] = std::sin(f * w);   p[half + 2 * j + 1] = std::cos(f * w);
            }
        }
        return constant(v, dims({1, frames * bins, c}));
    }
    T time_positions(int c, int length) {
        std::vector<float> v(static_cast<std::size_t>(c) * length);
        const int half = c / 2;
        for (int t = 0; t < length; ++t) for (int i = 0; i < half; ++i) {
            const float phase = t / std::pow(10000.0f, static_cast<float>(i) / (half - 1));
            v[static_cast<std::size_t>(t) * c + i] = std::cos(phase);
            v[static_cast<std::size_t>(t) * c + i + half] = std::sin(phase);
        }
        return constant(v, dims({1, length, c}));
    }
    void crosstransformer(__strong T& x, __strong T& xt) {
        // The 4-source models widen the channels for the transformer; the
        // 6-source model does not.
        const auto& c = *m.crosstransformer;
        const auto* wide = m.is_4sources ? static_cast<const demucscpp::demucs_crosstransformer_4s*>(&c) : nullptr;
        T f = wide ? conv(x, wide->channel_upsampler_weight, wide->channel_upsampler_bias, true) : x;
        T t = wide ? conv(xt, wide->channel_upsampler_t_weight, wide->channel_upsampler_t_bias, false) : xt;
        const int bins = size(x, 2), frames = size(x, 3), length = size(xt, 3), ch = size(f, 1);
        f = reshape(permute(f, {0, 3, 2, 1}), {1, frames * bins, ch}); // time-major tokens
        t = reshape(permute(t, {0, 3, 2, 1}), {1, length, ch});
        f = add(layer_norm(f, c.crosstransformer_norm_in_weight, c.crosstransformer_norm_in_bias), freq_positions(ch, bins, frames));
        t = add(layer_norm(t, c.crosstransformer_norm_in_t_weight, c.crosstransformer_norm_in_t_bias), time_positions(ch, length));
        for (int i = 0; i < 3; ++i) {
            f = self_layer(f, 0, i);
            t = self_layer(t, 1, i);
            if (i == 2) break;
            T before = f;
            f = cross_layer(f, t, 0, i);
            t = cross_layer(t, before, 1, i);
        }
        f = permute(reshape(f, {1, frames, bins, ch}), {0, 3, 2, 1});
        t = permute(reshape(t, {1, length, 1, ch}), {0, 3, 2, 1});
        x = wide ? conv(f, wide->channel_downsampler_weight, wide->channel_downsampler_bias, true) : f;
        xt = wide ? conv(t, wide->channel_downsampler_t_weight, wide->channel_downsampler_t_bias, false) : t;
    }

    void network(__strong T& x, __strong T& xt) {
        T skip[4], skip_t[4];
        for (int i = 0; i < 4; ++i) {
            xt = time_encoder(m, xt, i, [&](T y) { return dconv(y, 1, 0, i); });
            x = encoder(m, x, i, [&](T y) { return dconv(y, 0, 0, i); });
            if (i == 0) x = add_freq_embedding(x, m.freq_emb_embedding_weight);
            skip[i] = x;
            skip_t[i] = xt;
        }
        crosstransformer(x, xt);
        for (int i = 0; i < 4; ++i) {
            x = decoder(x, skip[3 - i], i);
            xt = time_decoder(xt, skip_t[3 - i], i, i < 3 ? size(skip_t[2 - i], 3) : kSegment);
        }
    }
};

// Hybrid Demucs v3, without a transformer: Fast. The two branches meet in a
// shared encoder, and the deepest layers use an LSTM and local attention.
struct V3Builder : Layers {
    const demucscpp_v3::demucs_v3_model& m;
    V3Builder(MPSGraph* graph, const demucscpp_v3::demucs_v3_model& model) : Layers{graph}, m(model) {}

    T dconv(T x, int branch, int layer) {
        for (int i = 0; i < 2; ++i) {
            T y = conv(x, m.dconv_layers_0_conv1d_weight[branch][layer][i],
                       m.dconv_layers_0_conv1d_bias[branch][layer][i], false, 1, 1 << i, 1 << i);
            y = gelu(group_norm(y, m.dconv_layers_1_groupnorm_weight[branch][layer][i],
                                m.dconv_layers_1_groupnorm_bias[branch][layer][i]));
            y = conv(y, m.dconv_layers_3_conv1d_weight[branch][layer][i],
                     m.dconv_layers_3_conv1d_bias[branch][layer][i], false);
            y = glu(group_norm(y, m.dconv_layers_4_groupnorm_weight[branch][layer][i],
                               m.dconv_layers_4_groupnorm_bias[branch][layer][i]));
            x = add(x, mul(y, channels(m.dconv_layers_6_scale[branch][layer][i])));
        }
        return x;
    }

    // Two-layer bidirectional LSTM and a linear layer, on [1, H, 1, frames].
    T lstm(T x, int e, int i) {
        const int h = size(x, 1), frames = size(x, 3);
        auto both = [](std::vector<float> a, const std::vector<float>& b) { a.insert(a.end(), b.begin(), b.end()); return a; };
        T y = reshape(permute(x, {3, 0, 1, 2}), {frames, 1, h});
        for (int l = 0; l < 2; ++l) {
            const auto& ih = m.encoder_4_5_dconv_layers_3_lstm_ih_w[e][i][l];
            const auto& hh = m.encoder_4_5_dconv_layers_3_lstm_hh_w[e][i][l];
            const auto& ihb = m.encoder_4_5_dconv_layers_3_lstm_ih_b[e][i][l];
            const auto& hhb = m.encoder_4_5_dconv_layers_3_lstm_hh_b[e][i][l];
            const Eigen::MatrixXf b0 = ihb[0] + hhb[0], b1 = ihb[1] + hhb[1];
            auto* d = [MPSGraphLSTMDescriptor descriptor]; // gate order i, f, z, o as in PyTorch
            d.bidirectional = YES;
            y = [g LSTMWithSourceTensor:y
                        recurrentWeight:constant(both(row_major(hh[0]), row_major(hh[1])), dims({2, 4 * h, h}))
                            inputWeight:constant(both(row_major(ih[0]), row_major(ih[1])), dims({8 * h, size(y, 2)}))
                                   bias:constant(both(row_major(b0), row_major(b1)), dims({8 * h}))
                              initState:nil initCell:nil descriptor:d name:nil][0];
        }
        const Eigen::MatrixXf w = m.encoder_4_5_dconv_layers_3_linear_weight[e][i].transpose();
        y = matmul(reshape(y, {frames, 2 * h}), constant(row_major(w), dims({2 * h, h})));
        y = add(y, constant(row_major(m.encoder_4_5_dconv_layers_3_linear_bias[e][i]), dims({1, h})));
        return add(x, reshape(permute(y, {1, 0}), {1, h, 1, frames}));
    }
    // Attention over frames with a learned penalty for distance. A frame does
    // not attend to itself.
    T local_attention(T x, int e, int i) {
        const int c = size(x, 1), frames = size(x, 3), heads = demucscpp_v3::LOCAL_ATTN_N_HEADS, decays = demucscpp_v3::LOCAL_ATTN_N_DECAY;
        auto split = [&](T y) { return permute(reshape(y, {1, heads, c / heads, frames}), {0, 1, 3, 2}); };
        T q = split(conv(x, m.encoder_4_5_dconv_layers_4_query_weight[e][i], m.encoder_4_5_dconv_layers_4_query_bias[e][i], false));
        T k = split(conv(x, m.encoder_4_5_dconv_layers_4_key_weight[e][i], m.encoder_4_5_dconv_layers_4_key_bias[e][i], false));
        T v = split(conv(x, m.encoder_4_5_dconv_layers_4_content_weight[e][i], m.encoder_4_5_dconv_layers_4_content_bias[e][i], false));
        T decay = [g sigmoidWithTensor:conv(x, m.encoder_4_5_dconv_layers_4_query_decay_weight[e][i],
                                            m.encoder_4_5_dconv_layers_4_query_decay_bias[e][i], false) name:nil];

        std::vector<float> level(static_cast<std::size_t>(decays)), distance(static_cast<std::size_t>(frames) * frames),
            others(distance.size(), 1.0f), self(distance.size(), 0.0f);
        for (int n = 0; n < decays; ++n) level[n] = 0.5f * (n + 1) / std::sqrt(static_cast<float>(decays));
        for (int s = 0; s < frames; ++s) {
            for (int t = 0; t < frames; ++t) distance[s * frames + t] = -static_cast<float>(std::abs(s - t));
            others[s * frames + s] = 0.0f;
            self[s * frames + s] = -100.0f;
        }
        const auto square = dims({1, 1, frames, frames});
        decay = mul(reshape(decay, {1, heads, decays, frames}), constant(level, dims({1, 1, decays, 1})));
        decay = permute([g reductionSumWithTensor:decay axis:2 name:nil], {0, 1, 3, 2}); // [1, heads, frames, 1]
        T scores = mul(matmul(q, permute(k, {0, 1, 3, 2})), scalar(1.0 / std::sqrt(static_cast<double>(c / heads))));
        scores = add(scores, mul(decay, constant(distance, square)));
        scores = add(mul(scores, constant(others, square)), constant(self, square));
        T y = matmul([g softMaxWithTensor:scores axis:3 name:nil], v);
        y = reshape(permute(y, {0, 1, 3, 2}), {1, c, 1, frames});
        return add(x, conv(y, m.encoder_4_5_dconv_layers_4_proj_weight[e][i], m.encoder_4_5_dconv_layers_4_proj_bias[e][i], false));
    }
    // The two deepest encoders after their first convolution. e: 0 or 1.
    T deep_encoder(T x, int e) {
        x = gelu(group_norm(x, m.encoder_4_5_norm1_weight[e], m.encoder_4_5_norm1_bias[e], 4));
        for (int i = 0; i < 2; ++i) {
            T y = conv(x, m.encoder_4_5_dconv_layers_0_conv1d_weight[e][i],
                       m.encoder_4_5_dconv_layers_0_conv1d_bias[e][i], false, 1, 1 << i, 1 << i);
            y = gelu(group_norm(y, m.encoder_4_5_dconv_layers_1_groupnorm_weight[e][i],
                                m.encoder_4_5_dconv_layers_1_groupnorm_bias[e][i]));
            y = local_attention(lstm(y, e, i), e, i);
            y = conv(y, m.encoder_4_5_dconv_layers_5_conv1d_weight[e][i], m.encoder_4_5_dconv_layers_5_conv1d_bias[e][i], false);
            y = glu(group_norm(y, m.encoder_4_5_dconv_layers_6_groupnorm_weight[e][i],
                               m.encoder_4_5_dconv_layers_6_groupnorm_bias[e][i]));
            x = add(x, mul(y, channels(m.encoder_4_5_dconv_layers_8_scale[e][i])));
        }
        x = conv(x, m.encoder_4_5_rewrite_weight[e], m.encoder_4_5_rewrite_bias[e], false);
        return glu(group_norm(x, m.encoder_4_5_norm2_weight[e], m.encoder_4_5_norm2_bias[e], 4));
    }

    void network(__strong T& x, __strong T& xt) {
        T skip[4], skip_t[4];
        for (int i = 0; i < 4; ++i) {
            xt = time_encoder(m, xt, i, [&](T y) { return dconv(y, 1, i); });
            x = encoder(m, x, i, [&](T y) { return dconv(y, 0, i); });
            if (i == 0) x = add_freq_embedding(x, m.freq_emb_embedding_weight);
            skip[i] = x;
            skip_t[i] = xt;
        }
        // The frequency axis has shrunk to one row, so the branches can merge.
        T inject = conv(xt, m.tencoder_4_conv_weight, m.tencoder_4_conv_bias, false, 4, 2);
        T merged = deep_encoder(add(conv(x, m.encoder_4_conv_weight, m.encoder_4_5_conv_bias[0], true, 4), inject), 0);
        T y = deep_encoder(conv(merged, m.encoder_5_conv_weight, m.encoder_4_5_conv_bias[1], false, 2, 1), 1);

        y = conv(y, m.decoder_0_rewrite_weight, m.decoder_0_1_rewrite_bias[0], false, 1, 1);
        y = glu(group_norm(y, m.decoder_0_1_norm1_weight[0], m.decoder_0_1_norm1_bias[0], 4));
        y = conv_tr(y, m.decoder_0_conv_tr_weight, m.decoder_0_1_conv_tr_bias[0], false, 2);
        y = gelu(group_norm(y, m.decoder_0_1_norm2_weight[0], m.decoder_0_1_norm2_bias[0], 4));
        y = slice(y, 3, 1, kFrames);

        y = conv_3x3(add(y, merged), m.decoder_1_rewrite_weight, m.decoder_0_1_rewrite_bias[1]);
        y = glu(group_norm(y, m.decoder_0_1_norm1_weight[1], m.decoder_0_1_norm1_bias[1], 4));
        x = conv_tr(y, m.decoder_1_conv_tr_weight, m.decoder_0_1_conv_tr_bias[1], true);
        x = gelu(group_norm(x, m.decoder_0_1_norm2_weight[1], m.decoder_0_1_norm2_bias[1], 4));
        xt = conv_tr(y, m.tdecoder_0_conv_tr_weight, m.tdecoder_0_conv_tr_bias, false);
        xt = gelu(group_norm(xt, m.tdecoder_0_norm2_weight, m.tdecoder_0_norm2_bias, 4));
        xt = slice(xt, 3, 2, size(skip_t[3], 3));

        for (int i = 0; i < 4; ++i) {
            const int bins = size(x, 2) * 4, length = i < 3 ? size(skip_t[2 - i], 3) : kSegment;
            x = glu(conv_3x3(add(x, skip[3 - i]), m.freq_decoders_rewrite_weight[i], m.decoders_rewrite_bias[0][i]));
            x = slice(conv_tr(x, m.freq_decoders_conv_tr_weight[i], m.decoders_conv_tr_bias[0][i], true), 2, 2, bins);
            xt = glu(conv(add(xt, skip_t[3 - i]), m.time_decoders_rewrite_weight[i], m.decoders_rewrite_bias[1][i], false, 1, 1));
            xt = slice(conv_tr(xt, m.time_decoders_conv_tr_weight[i], m.decoders_conv_tr_bias[1][i], false), 3, 2, length);
            if (i < 3) { x = gelu(x); xt = gelu(xt); }
        }
    }
};

} // namespace

struct MetalDemucs::Impl {
    id<MTLCommandQueue> queue = nil;
    id<MTLBuffer> in = nil;
    MPSGraphTensorData* in_data = nil;
    // One network, with its part of the output.
    struct Program {
        MPSGraphExecutable* run = nil;
        id<MTLBuffer> out = nil;
        MPSGraphTensorData* out_data = nil;
        std::size_t samples = 0;
    };
    std::vector<Program> programs;
};

MetalDemucs::MetalDemucs(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
MetalDemucs::~MetalDemucs() = default;

std::unique_ptr<MetalDemucs> MetalDemucs::create(const std::vector<const demucscpp::demucs_model*>& ht,
                                                 const demucscpp_v3::demucs_v3_model* v3, int sources,
                                                 std::string& why) {
    @autoreleasepool {
        @try {
            id<MTLDevice> device = MTLCreateSystemDefaultDevice();
            if (!device || ![device supportsFamily:MTLGPUFamilyApple7]) { why = "no supported GPU"; return nullptr; }
            auto impl = std::make_unique<Impl>();
            impl->queue = [device newCommandQueue];
            NSArray* in_shape = dims({1, 2, 1, kSegment});
            impl->in = [device newBufferWithLength:2 * kSegment * sizeof(float) options:MTLResourceStorageModeShared];
            if (!impl->queue || !impl->in) { why = "GPU setup failed"; return nullptr; }
            impl->in_data = [[MPSGraphTensorData alloc] initWithMTLBuffer:impl->in shape:in_shape dataType:MPSDataTypeFloat32];

            const std::size_t networks = v3 ? 1 : ht.size();
            for (std::size_t i = 0; i < networks; ++i) {
                @autoreleasepool { // frees each network's copied weights early
                    const int only = networks > 1 ? static_cast<int>(i) : -1;
                    MPSGraph* graph = [MPSGraph new];
                    T input = [graph placeholderWithShape:in_shape dataType:MPSDataTypeFloat32 name:@"mix"];
                    T output = nil;
                    if (v3) {
                        V3Builder b(graph, *v3);
                        output = b.whole_window(input, only, [&](__strong T& x, __strong T& xt) { b.network(x, xt); });
                    } else {
                        HtBuilder b(graph, *ht[i]);
                        output = b.whole_window(input, only, [&](__strong T& x, __strong T& xt) { b.network(x, xt); });
                    }
                    Impl::Program p;
                    const int channels = output.shape[0].intValue;
                    if (channels != (only < 0 ? 2 * sources : 2)) { why = "unexpected GPU network"; return nullptr; }
                    p.samples = static_cast<std::size_t>(channels) * kSegment;
                    p.run = [graph compileWithDevice:[MPSGraphDevice deviceWithMTLDevice:device]
                                               feeds:@{input : [[MPSGraphShapedType alloc] initWithShape:in_shape dataType:MPSDataTypeFloat32]}
                                       targetTensors:@[ output ]
                                    targetOperations:nil
                               compilationDescriptor:nil];
                    p.out = [device newBufferWithLength:p.samples * sizeof(float) options:MTLResourceStorageModeShared];
                    if (!p.run || !p.out) { why = "GPU setup failed"; return nullptr; }
                    p.out_data = [[MPSGraphTensorData alloc] initWithMTLBuffer:p.out shape:dims({channels, kSegment}) dataType:MPSDataTypeFloat32];
                    impl->programs.push_back(p);
                }
            }
            return std::unique_ptr<MetalDemucs>(new MetalDemucs(std::move(impl)));
        } @catch (NSException* e) {
            why = std::string("GPU setup failed: ") + (e.name.UTF8String ? e.name.UTF8String : "unknown");
            return nullptr;
        }
    }
}

bool MetalDemucs::run(const float* mix, float* out, std::string& why) {
    float* end = out;
    @autoreleasepool {
        @try {
            std::memcpy(impl_->in.contents, mix, 2 * kSegment * sizeof(float));
            for (auto& p : impl_->programs) {
                MPSCommandBuffer* cb = [MPSCommandBuffer commandBufferFromCommandQueue:impl_->queue];
                [p.run encodeToCommandBuffer:cb inputsArray:@[ impl_->in_data ]
                                resultsArray:@[ p.out_data ] executionDescriptor:nil];
                [cb commit];
                [cb waitUntilCompleted];
                if (cb.error) { why = "GPU error " + std::to_string(cb.error.code); return false; }
                std::memcpy(end, p.out.contents, p.samples * sizeof(float));
                end += p.samples;
            }
        } @catch (NSException* e) {
            why = std::string("GPU error: ") + (e.name.UTF8String ? e.name.UTF8String : "unknown");
            return false;
        }
    }
    if (!std::all_of(out, end, [](float v) { return std::isfinite(v); })) {
        why = "GPU returned invalid samples";
        return false;
    }
    return true;
}

} // namespace mm
