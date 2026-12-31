// diagnostics_test.cpp - sanitization & bounding.
#include "Protocol/diagnostics.h"

#include <cstdio>

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

int main() {
    using namespace mm;

    // A signed URL / credential must never appear in output.
    std::string raw = "fetch computeObject=sig=badtokenXZ key=abc123 https://example.com/video?x=1";
    auto out = redact(raw);
    CHECK(out.find("badtokenXZ") == std::string::npos);
    CHECK(out.find("abc123") == std::string::npos);
    CHECK(out.find("example.com") == std::string::npos);

    // Bounded output.
    std::string longline(5000, 'a');
    auto b = bounded_line(longline, 64);
    CHECK(b.size() <= 64 + 3); // 64 + "..."
    CHECK(b.rfind("...") + 3 == b.size() || b.size() <= 64);

    // Safe token survives.
    std::string safe = redact("balanced stage separate");
    CHECK(safe.find("balanced") != std::string::npos);

    std::puts("diagnostics_test: OK");
    return 0;
}