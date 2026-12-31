// verify.cpp - digest verification for model artifacts.
#include "Models/verify.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <vector>

namespace mm {

// ---------------------------------------------------------------------------
// Minimal self-contained SHA-256 (FIPS 180-4). Kept dependency-free so digest
// verification works offline without a TLS library (constitution I/IV).
// ---------------------------------------------------------------------------
namespace sha256_impl {
namespace {
static constexpr std::array<std::uint32_t, 64> K{{
    0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
    0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
    0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
    0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
    0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
    0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
    0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
    0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2}};

inline std::uint32_t rotr(std::uint32_t x, int n) { return (x >> n) | (x << (32 - n)); }
} // namespace

// Takes the data in pieces, so that multi-gigabyte weights never sit in memory.
class Hasher {
public:
    void update(const std::uint8_t* data, std::size_t size) {
        length_ += size;
        while (size > 0) {
            if (used_ == 0 && size >= 64) {
                block(data);
                data += 64;
                size -= 64;
                continue;
            }
            const std::size_t n = std::min(size, buffer_.size() - used_);
            std::copy(data, data + n, buffer_.begin() + static_cast<std::ptrdiff_t>(used_));
            used_ += n;
            data += n;
            size -= n;
            if (used_ == 64) { block(buffer_.data()); used_ = 0; }
        }
    }
    std::array<std::uint8_t, 32> finish() {
        // Pad: 0x80, zero bytes, 8-byte big-endian bit length.
        const std::uint64_t bits = length_ * 8;
        const std::uint8_t one = 0x80, zero = 0;
        update(&one, 1);
        while (used_ != 56) update(&zero, 1);
        std::uint8_t tail[8];
        for (int i = 0; i < 8; ++i) tail[i] = static_cast<std::uint8_t>(bits >> (56 - 8 * i));
        update(tail, 8);
        std::array<std::uint8_t, 32> out{};
        for (std::size_t i = 0; i < 32; ++i) out[i] = static_cast<std::uint8_t>(h_[i / 4] >> (24 - 8 * (i % 4)));
        return out;
    }

private:
    void block(const std::uint8_t* m) {
        std::uint32_t w[64];
        for (int i = 0; i < 16; ++i)
            w[i] = (static_cast<std::uint32_t>(m[i*4])<<24) | (static_cast<std::uint32_t>(m[i*4+1])<<16) |
                   (static_cast<std::uint32_t>(m[i*4+2])<<8) | static_cast<std::uint32_t>(m[i*4+3]);
        for (int i = 16; i < 64; ++i) {
            auto s0 = rotr(w[i-15],7) ^ rotr(w[i-15],18) ^ (w[i-15]>>3);
            auto s1 = rotr(w[i-2],17) ^ rotr(w[i-2],19) ^ (w[i-2]>>10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        std::uint32_t a=h_[0],b=h_[1],c=h_[2],d=h_[3],e=h_[4],f=h_[5],g=h_[6],hh=h_[7];
        for (std::size_t i = 0; i < 64; ++i) {
            auto S1 = rotr(e,6) ^ rotr(e,11) ^ rotr(e,25);
            auto ch = (e & f) ^ (~e & g);
            auto t1 = hh + S1 + ch + K[i] + w[i];
            auto S0 = rotr(a,2) ^ rotr(a,13) ^ rotr(a,22);
            auto maj = (a & b) ^ (a & c) ^ (b & c);
            auto t2 = S0 + maj;
            hh=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
        }
        h_[0]+=a; h_[1]+=b; h_[2]+=c; h_[3]+=d; h_[4]+=e; h_[5]+=f; h_[6]+=g; h_[7]+=hh;
    }

    std::array<std::uint32_t, 8> h_{0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
                                    0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    std::array<std::uint8_t, 64> buffer_{};
    std::size_t used_ = 0;
    std::uint64_t length_ = 0;
};
} // namespace sha256_impl

static std::string to_hex(const std::array<std::uint8_t,32>& d) {
    std::ostringstream ss;
    ss << std::hex << std::setfill('0');
    for (auto b : d) ss << std::setw(2) << static_cast<unsigned>(b);
    return ss.str();
}

VerifyResult sha256_of_file(const std::filesystem::path& path, const std::function<bool()>& keep_going) {
    VerifyResult r;
    std::ifstream in(path, std::ios::binary);
    if (!in) { r.message = "cannot open file"; return r; }
    sha256_impl::Hasher hasher;
    std::vector<char> buf(1 << 20);
    while (in) {
        if (keep_going && !keep_going()) { r.message = "stopped"; return r; }
        in.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        const auto got = static_cast<std::size_t>(in.gcount());
        hasher.update(reinterpret_cast<const std::uint8_t*>(buf.data()), got);
        r.bytes += got;
    }
    if (in.bad()) { r.message = "cannot read file"; return r; }
    r.sha256 = to_hex(hasher.finish());
    r.ok = true;
    return r;
}

bool matches_catalog(const CatalogFile& expected, const std::filesystem::path& actual) {
    auto r = sha256_of_file(actual);
    if (!r.ok) return false;
    if (r.bytes != expected.bytes) return false;
    if (r.sha256.size() != expected.sha256.size()) return false;
    unsigned diff = 0;
    for (std::size_t i = 0; i < r.sha256.size(); ++i) diff |= static_cast<unsigned>(r.sha256[i] ^ expected.sha256[i]);
    return diff == 0;
}

} // namespace mm