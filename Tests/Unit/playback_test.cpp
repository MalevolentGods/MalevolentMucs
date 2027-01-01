// playback_test.cpp - synchronized stem playback (T017; desktop.md Audition).
//
// Drives StemPlayer::render() directly, without an audio device. Track t holds
// the value (t + 1) * frame, so every output sample tells which frames were
// mixed. Also checks that render() never allocates (constitution III).
#include "Audio/playback.h"
#include "Platform/platform.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <new>
#include <thread>
#include <vector>

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

namespace {
thread_local bool in_callback = false;
std::atomic<int> callback_allocations{0};
} // namespace
void* operator new(std::size_t n) {
    if (in_callback) ++callback_allocations;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { if (in_callback) ++callback_allocations; std::free(p); }
void operator delete(void* p, std::size_t) noexcept { if (in_callback) ++callback_allocations; std::free(p); }

using namespace mm;
using namespace std::chrono_literals;

namespace {

constexpr int kN = 256;
struct Out { std::vector<float> l = std::vector<float>(kN), r = std::vector<float>(kN); };

void render(StemPlayer& p, Out& o) {
    float* ch[2] = {o.l.data(), o.r.data()};
    in_callback = true;
    p.render(ch, 2, kN);
    in_callback = false;
}

// Render until the player produces its first block after a start or seek.
bool prime(StemPlayer& p, Out& o) {
    for (int i = 0; i < 2000; ++i) {
        render(p, o);
        if (!p.buffering()) return true;
        std::this_thread::sleep_for(1ms);
    }
    return false;
}

StemPlayer::ReadFn ramp() {
    return [](std::size_t t, FrameCount start, std::size_t n, float* out) {
        for (std::size_t i = 0; i < n; ++i)
            out[2 * i] = out[2 * i + 1] = static_cast<float>((t + 1) * (start + i));
        return true;
    };
}

} // namespace

int main() {
    // ---- BlockRing capacity + ordering --------------------------------------
    {
        BlockRing ring(4, 32);
        for (int i = 0; i < 3; ++i) {
            AudioBlock* b = ring.acquire();
            CHECK(b != nullptr);
            b->frames = static_cast<FrameCount>(i + 1);
            ring.publish();
        }
        CHECK(ring.acquire() == nullptr && ring.readable() == 3);
        for (int i = 1; i <= 3; ++i) {
            AudioBlock* b = ring.acquire_consumer();
            CHECK(b && b->frames == static_cast<FrameCount>(i));
            ring.release_consumer();
        }
        CHECK(ring.acquire_consumer() == nullptr);
    }

    Out o;
    const FrameCount total = 100000;

    // ---- Every track plays from the same frame; gains apply per track -------
    {
        StemPlayer p(3, total, ramp());
        for (std::size_t t = 0; t < 3; ++t) p.set_gain(t, 1.0f);
        render(p, o);
        CHECK(o.l[kN - 1] == 0.0f && p.position() == 0 && !p.playing()); // silent until Play
        p.play();
        CHECK(prime(p, o));
        for (int block = 1; block < 20; ++block) {
            render(p, o);
            for (int i = 0; i < kN; ++i) CHECK(o.l[i] == 6.0f * static_cast<float>(block * kN + i) && o.r[i] == o.l[i]);
        }
        CHECK(p.position() == 20 * kN);

        p.set_gain(0, 0.0f); // mute one; the change ramps, then holds
        render(p, o);
        render(p, o);
        CHECK(o.l[5] == 5.0f * static_cast<float>(21 * kN + 5));

        // ---- Pause holds the position, Play resumes there --------------------
        p.pause();
        render(p, o); // fades out
        const auto held = p.position();
        render(p, o);
        CHECK(p.position() == held && o.l[0] == 0.0f && !p.playing());
        p.play();
        render(p, o);
        CHECK(p.position() == held + kN);

        // ---- Seeks land exactly, ten times (SC-002) --------------------------
        for (int i = 0; i < 10; ++i) {
            const FrameCount to = static_cast<FrameCount>(i * 7919 + 13);
            p.seek(to);
            CHECK(p.position() == to);
            CHECK(prime(p, o));
            render(p, o);
            CHECK(o.l[0] == 5.0f * static_cast<float>(to + kN) && p.position() == to + 2 * kN);
        }
        p.stop();
        CHECK(p.position() == 0 && !p.playing());
    }

    // ---- The loop wraps on the exact frame and keeps the position -----------
    {
        StemPlayer p(1, total, ramp());
        p.set_gain(0, 1.0f);
        p.set_loop(5, 5); // empty: ignored
        p.seek(3000);
        p.set_loop(2000, 4001);
        CHECK(p.position() == 3000);
        p.play();
        CHECK(prime(p, o));
        FrameCount expect = 3000 + kN;
        int wraps = 0;
        while (wraps < 10) {
            render(p, o);
            for (int i = 0; i < kN; ++i) {
                CHECK(o.l[i] == static_cast<float>(expect));
                if (++expect == 4001) { expect = 2000; ++wraps; }
            }
            std::this_thread::sleep_for(100us); // let read-ahead keep up
        }
        p.set_loop(50000, 60000); // playhead outside: move to the loop start
        CHECK(p.position() == 50000);
        p.clear_loop();
        CHECK(p.position() == 50000);
    }

    // ---- The end stops playback; Play then starts over ----------------------
    {
        StemPlayer p(1, total, ramp());
        p.set_gain(0, 1.0f);
        p.seek(total - 300);
        p.play();
        CHECK(prime(p, o));
        render(p, o);
        CHECK(!p.playing() && p.position() == total);
        CHECK(o.l[43] == static_cast<float>(total - 1) && o.l[44] == 0.0f);
        p.play();
        CHECK(p.playing() && p.position() == 0);
    }

    // ---- Underrun: silence, held clock, then resume without a skip ----------
    {
        std::atomic<bool> stalled{false};
        auto read = ramp();
        StemPlayer p(2, total, [&](std::size_t t, FrameCount s, std::size_t n, float* out) {
            while (stalled) std::this_thread::sleep_for(1ms);
            return read(t, s, n, out);
        });
        p.set_gain(0, 1.0f);
        p.play();
        CHECK(prime(p, o));
        stalled = true;
        for (int i = 0; i < 200 && !p.buffering(); ++i) render(p, o);
        CHECK(p.buffering());
        const auto held = p.position();
        render(p, o);
        CHECK(p.position() == held && o.l[0] == 0.0f);
        stalled = false;
        CHECK(prime(p, o));
        CHECK(p.position() == held + kN);
        render(p, o);
        CHECK(o.l[0] == static_cast<float>(held + kN));
    }

    // ---- Files, and a read error --------------------------------------------
    {
        namespace fs = std::filesystem;
        const fs::path f = fs::temp_directory_path() / ("mm_playback_" + std::to_string(process_id()) + ".f32");
        std::vector<float> s;
        for (int i = 0; i < 5000; ++i) { s.push_back(static_cast<float>(i)); s.push_back(static_cast<float>(-i)); }
        std::ofstream(f, std::ios::binary).write(reinterpret_cast<const char*>(s.data()),
                                                 static_cast<std::streamsize>(s.size() * sizeof(float)));
        StemPlayer::ReadFn read = read_f32_files({f});
        std::vector<float> got(200);
        CHECK(read(0, 4000, 100, got.data()) && got[0] == 4000.0f && got[199] == -4099.0f);
        CHECK(!read(0, 4950, 100, got.data()));
        CHECK(read(0, 0, 100, got.data()) && got[2] == 1.0f); // usable after an error
        read = nullptr; // closes the file: Windows does not remove an open one
        fs::remove(f);
    }

    CHECK(callback_allocations == 0);
    std::puts("playback_test: OK");
    return 0;
}
