// streaming_test.cpp - validates the bounded two-pass streaming overlap-add
// against a whole-buffer reference, without requiring a model.
//
// Reference mirrors demucs.cpp split_inference on the full track; the bounded
// StreamingOverlapAdd must reproduce the same per-frame output (within float
// tolerance) while only ever retaining `segment` frames in memory.
#include "Worker/streaming.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

using namespace mm;

// WindowFn: pass-through of source0 = left, source1 = right (a trivial "model").
static void pass_through_fn(const float* w, std::size_t len,
                            std::vector<std::vector<float>>& out, bool& cancelled) {
    (void)cancelled;
    for (int s = 0; s < 2; ++s)
        for (std::size_t k = 0; k < len; ++k) {
            out[s][2 * k] = w[2 * k];      // source 0 = left
            out[s][2 * k + 1] = w[2 * k + 1]; // source 1 = right
        }
}

int main() {
    // Small geometry so the test is fast: segment=1600 (≈7.8s scaled), stride=1200.
    StreamingOverlapAdd::Params p;
    p.segment = 1600;
    p.stride = 1200;
    p.nb_sources = 2;
    p.transition_power = 1.0f;

    // Build a synthetic stereo track with known structure.
    const std::uint64_t N = 10000;
    std::vector<float> track(N * 2);
    for (std::uint64_t i = 0; i < N; ++i) {
        track[2 * i]     = std::sin(2.0f * 3.14159f * i / 301.0f);
        track[2 * i + 1] = std::cos(2.0f * 3.14159f * i / 257.0f) * 0.5f;
    }

    // ---- Whole-buffer reference (demucs split_inference semantics) ---------
    // Ref currently holds track-sized tensors (this is what the streaming
    // version must avoid).
    TrackStatistics ref_stats;
    ref_stats.feed(track.data(), N);
    const float mean = ref_stats.mean();
    const float sd = ref_stats.std(N);
    const auto weight = StreamingOverlapAdd::make_weight(p);

    std::vector<std::vector<std::vector<float>>> ref(  // [source][2][N]
        (std::size_t)p.nb_sources,
        std::vector<std::vector<float>>(2, std::vector<float>(N, 0.0f)));
    std::vector<float> ref_wsum(N, 0.0f);

    for (std::uint64_t offset = 0; offset < N; offset += p.stride) {
        std::uint64_t len = std::min<std::uint64_t>(p.segment, N - offset);
        // normalize window by global stats, run pass-through, accumulate
        std::vector<float> norm(len * 2);
        for (std::uint64_t k = 0; k < len * 2; ++k) norm[k] = (track[offset * 2 + k] - mean) / sd;
        std::vector<std::vector<float>> out(p.nb_sources);
        for (auto& s : out) s.assign(len * 2, 0.0f);
        bool cancelled = false;
        pass_through_fn(norm.data(), len, out, cancelled);
        for (std::uint64_t k = 0; k < len; ++k) {
            float w = weight[k % len];
            for (int s = 0; s < p.nb_sources; ++s)
                for (int ch = 0; ch < 2; ++ch)
                    ref[s][ch][offset + k] += w * out[s][2 * k + ch];
            ref_wsum[offset + k] += w;
        }
    }
    // normalize+inverse
    std::vector<std::vector<float>> ref_final(p.nb_sources); // l*r interleaved
    for (int s = 0; s < p.nb_sources; ++s) ref_final[s].resize(N * 2);
    for (std::uint64_t i = 0; i < N; ++i)
        for (int s = 0; s < p.nb_sources; ++s)
            for (int ch = 0; ch < 2; ++ch)
                ref_final[s][2 * i + ch] = ref[s][ch][i] / ref_wsum[i] * sd + mean;

    // ---- Bounded streaming ------------------------------------------------
    TrackStatistics st;
    st.feed(track.data(), N);

    std::size_t wpos = 0;
    auto nw = [&](float* buf, std::size_t cap) -> std::size_t {
        // The consumer expects each call to return the window starting at the
        // next stride-aligned offset in the source. We return up to `cap`
        // frames from the source cursor, then advance the cursor by `stride`
        // (not by the count returned) so consecutive windows overlap.
        std::size_t avail = N - wpos;
        if (avail == 0) return 0;
        std::size_t take = std::min(cap, avail);
        for (std::size_t i = 0; i < take; ++i) {
            buf[2 * i] = track[2 * (wpos + i)];
            buf[2 * i + 1] = track[2 * (wpos + i) + 1];
        }
        wpos += p.stride; // advance by stride so windows overlap
        return take;
    };

    std::vector<float> got(p.nb_sources * N * 2, -12345.0f);
    bool cancelled = false;
    StreamingOverlapAdd spa;
    bool ok = spa.run(
        p, st, nw,
        [&](const float* w2, std::size_t len2, std::vector<std::vector<float>>& o, bool& c) {
            pass_through_fn(w2, len2, o, c);
        },
        [&](int s, float l, float r, std::uint64_t frame) {
            // Streaming writes normalized-domain finalized values (sd+mean
            // inverse applied by the caller per TrackStatistics contract).
            l = l * sd + mean;
            r = r * sd + mean;
            got[s * (N * 2) + frame * 2] = l;
            got[s * (N * 2) + frame * 2 + 1] = r;
        },
        cancelled);
    CHECK(ok);
    CHECK(!cancelled);

    // Compare every finalized source frame to the reference, with tolerance.
    // A frame is only meaningful if the streaming wrote it (weight>0); the
    // reference finalizes by dividing by wsum, so both should agree.
    int mismatches = 0;
    for (int s = 0; s < p.nb_sources; ++s)
        for (std::uint64_t i = 0; i < N; ++i) {
            if (ref_wsum[i] <= 0.0f) continue; // uncovered frame
            float refl = ref_final[s][2 * i];
            float refr = ref_final[s][2 * i + 1];
            float gl = got[s * (N * 2) + i * 2];
            float gr = got[s * (N * 2) + i * 2 + 1];
            if (std::fabs(gl - refl) > 1e-3f || std::fabs(gr - refr) > 1e-3f) {
                if (mismatches < 5)
                    std::fprintf(stderr, "  mismatch s=%d frame=%llu got=(%.5f,%.5f) ref=(%.5f,%.5f)\n",
                                 s, (unsigned long long)i, gl, gr, refl, refr);
                ++mismatches;
            }
        }
    CHECK(mismatches == 0);

    // ---- Several windows at once give exactly the same result -------------
    for (int parallel : {2, 3, 64}) {
        auto pp = p;
        pp.parallel = parallel;
        wpos = 0;
        std::vector<float> again(got.size(), -12345.0f);
        CHECK(StreamingOverlapAdd().run(
            pp, st, nw, pass_through_fn,
            [&](int s, float l, float r, std::uint64_t frame) {
                again[s * (N * 2) + frame * 2] = l * sd + mean;
                again[s * (N * 2) + frame * 2 + 1] = r * sd + mean;
            },
            cancelled));
        CHECK(again == got);
    }
    // A window that throws stops the run with that error, after the others ended.
    {
        auto pp = p;
        pp.parallel = 3;
        wpos = 0;
        bool thrown = false;
        try {
            StreamingOverlapAdd().run(
                pp, st, nw,
                [](const float*, std::size_t, std::vector<std::vector<float>>&, bool&) { throw 7; },
                [](int, float, float, std::uint64_t) {}, cancelled);
        } catch (int e) { thrown = e == 7; }
        CHECK(thrown);
    }

    // ---- Edge case: exact-silence track (bypass) ---------------------------
    // A fully silent track must produce zero mean/std, and the streaming result
    // should be silent (we still run the window; a real adapter would bypass).
    {
        std::vector<float> silence(N * 2, 0.0f);
        TrackStatistics ss;
        ss.feed(silence.data(), N);
        CHECK(ss.std(N) == 1.0f); // neutral normalization, never NaN
        CHECK(ss.mean() == 0.0f);
    }

    // ---- Edge case: channel cancellation (L == -R) -------------------------
    // Channel-mean is ~0 everywhere -> variance ~0 -> neutral std, no NaN.
    {
        std::vector<float> canc(N * 2);
        for (std::uint64_t i = 0; i < N; ++i) {
            float v = std::sin(0.01f * static_cast<float>(i));
            canc[2 * i] = v;
            canc[2 * i + 1] = -v;
        }
        TrackStatistics cs;
        cs.feed(canc.data(), N);
        float s = cs.std(N);
        CHECK(std::isfinite(s));
        CHECK(s == 1.0f); // neutral fallback (variance ~ 0)
    }

    // ---- Edge case: single frame -------------------------------------------
    {
        float one[2] = {0.25f, -0.5f};
        TrackStatistics os;
        os.feed(one, 1);
        CHECK(os.std(1) == 1.0f); // n<2 -> neutral
    }

    // ---- Shift: verify streaming with a prepended lead reproduces the
    // unshifted output when the lead is dropped (research.md §3 "one recorded
    // shift per track"). This mirrors the adapter where stream = [lead zeros]
    // + original and output drops the first `lead` frames.
    {
        StreamingOverlapAdd::Params p2 = p;
        const std::uint64_t lead = 500; // arbitrary shift lead (max_shift - offset)
        p2.total = lead + N;            // stream includes the pad

        TrackStatistics s2;
        s2.feed(track.data(), N);
        const float m2 = s2.mean();
        const float d2 = s2.std(N);

        // next_window serves [lead zeros][original], cursor advances by stride.
        std::size_t wp2 = 0;
        auto nw2 = [&](float* buf, std::size_t cap) -> std::size_t {
            std::uint64_t stream_len = lead + N;
            if (wp2 >= stream_len) return 0;
            std::size_t take = (std::size_t)std::min((std::uint64_t)cap, stream_len - (std::uint64_t)wp2);
            std::uint64_t start = wp2;
            for (std::size_t k = 0; k < take; ++k) {
                std::uint64_t abs = start + k;
                if (abs < lead) { buf[2*k]=0; buf[2*k+1]=0; }
                else { std::uint64_t f = abs - lead; buf[2*k]=track[2*f]; buf[2*k+1]=track[2*f+1]; }
            }
            wp2 += p2.stride;
            return take;
        };

        std::vector<float> got2(4 * N * 2, -1.0f);
        bool cancelled2 = false;
        StreamingOverlapAdd s2run;
        bool ok2 = s2run.run(
            p2, s2, nw2,
            [&](const float* w, std::size_t len2, std::vector<std::vector<float>>& o, bool& c){ pass_through_fn(w,len2,o,c); },
            [&](int s, float l, float r, std::uint64_t frame) {
                if (frame < lead || frame - lead >= N) return; // drop pad, keep N
                std::uint64_t oidx = frame - lead;
                got2[s * (4 * N) + oidx * 2]   = l * d2 + m2;
                got2[s * (4 * N) + oidx * 2 + 1] = r * d2 + m2;
            },
            cancelled2);
        CHECK(ok2); CHECK(!cancelled2);

        // Correct oracle: whole-buffer split_inference over [lead zeros][orig],
        // drop lead, then compare to the shifted streaming output.
        std::vector<std::vector<std::vector<float>>> sref(
            (std::size_t)p.nb_sources,
            std::vector<std::vector<float>>(2, std::vector<float>(N, 0.0f)));
        std::vector<float> sref_wsum(N, 0.0f);
        const std::uint64_t stream_len = lead + N;
        for (std::uint64_t off = 0; off < stream_len; off += p2.stride) {
            std::uint64_t len = std::min<std::uint64_t>(p2.segment, stream_len - off);
            std::vector<float> norm(len * 2);
            for (std::uint64_t k = 0; k < len; ++k) {
                std::uint64_t abs = off + k;
                float l_, r_;
                if (abs < lead) { l_ = 0.0f; r_ = 0.0f; }
                else { std::uint64_t f = abs - lead; l_ = track[2*f]; r_ = track[2*f+1]; }
                norm[2*k] = (l_ - m2) / d2; norm[2*k+1] = (r_ - m2) / d2;
            }
            std::vector<std::vector<float>> o(p.nb_sources);
            for (auto& x : o) x.assign(len*2, 0.0f);
            bool c2 = false;
            pass_through_fn(norm.data(), len, o, c2);
            for (std::uint64_t k = 0; k < len; ++k) {
                // Only keep output frames that map back into the original N (drop lead).
                std::uint64_t output_frame = off + k;
                if (output_frame < lead || output_frame - lead >= N) continue;
                std::uint64_t oi = output_frame - lead;
                float w = weight[k % len];
                for (int s = 0; s < p.nb_sources; ++s)
                    for (int ch = 0; ch < 2; ++ch)
                        sref[s][ch][oi] += w * o[s][2*k+ch];
                sref_wsum[oi] += w;
            }
        }

        int mism2 = 0;
        for (int s = 0; s < p.nb_sources; ++s)
            for (std::uint64_t i = 0; i < N; ++i) {
                if (sref_wsum[i] <= 0.0f) continue;
                float refl = sref[s][0][i] / sref_wsum[i] * d2 + m2;
                float refr = sref[s][1][i] / sref_wsum[i] * d2 + m2;
                float gotl = got2[s * (4 * N) + i * 2];
                float gotr = got2[s * (4 * N) + i * 2 + 1];
                if (std::fabs(gotl - refl) > 1e-3f || std::fabs(gotr - refr) > 1e-3f) {
                    if (mism2 < 5) std::fprintf(stderr, "  shift mismatch s=%d i=%llu got=(%.5f,%.5f) ref=(%.5f,%.5f)\n", s, (unsigned long long)i, gotl, gotr, refl, refr);
                    ++mism2;
                }
            }
        CHECK(mism2 == 0);
    }

    std::puts("streaming_test: OK");
    return 0;
}