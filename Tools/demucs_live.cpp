// demucs_live.cpp - download the real Demucs models. By hand only: 640 MB.
//
// Usage: mm_demucs_live ROOT           downloads all of them into ROOT; stops the
//                                      first one half way and continues it
//        mm_demucs_live ROOT remove    removes them again
#include "Models/demucs_setup.h"
#include "Platform/process.h"

#include <chrono>
#include <cstdio>
#include <string>

int main(int argc, char** argv) {
    using namespace mm;
    if (argc < 2) { std::fputs("usage: mm_demucs_live ROOT [remove]\n", stderr); return 2; }
    const DemucsSetup setup(utf8_path(argv[1]));
    const HostSystem host = detect_host(setup.root());
    if (argc > 2) {
        for (auto& m : demucs_models()) std::printf("%s: %s\n", m.key, setup.remove(m).empty() ? "removed" : "failed");
        return 0;
    }
    bool stop_half_way = true;
    for (auto& m : demucs_models()) {
        const auto start = std::chrono::steady_clock::now();
        std::uint64_t done = 0;
        const auto progress = [&](const SetupProgress& p) { done = p.done; };
        if (stop_half_way && !setup.installed(m)) {
            const auto r = setup.install(m, host, progress, [&] { return done > m.bytes() / 4; });
            std::printf("%s: stopped %s, %llu of %llu bytes left\n", m.key, r.cancelled ? "yes" : "no",
                        static_cast<unsigned long long>(setup.plan(m, host).download_bytes), static_cast<unsigned long long>(m.bytes()));
        }
        stop_half_way = false;
        const auto r = setup.install(m, host, progress, {});
        std::printf("%s: %s after %.0f s %s\n", m.key, r.ok && setup.installed(m) ? "installed" : "failed",
                    std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count(), (r.message + r.details).c_str());
        if (!r.ok) return 1;
    }
    return 0;
}
