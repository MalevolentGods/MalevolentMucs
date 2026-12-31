// youtube_resolve.cpp - signed-out media resolution (T040/T041 groundwork).
//
// Parses a YouTube watch-page player response into a playability classification
// + audio formats, and selects a stream for the libcurl Transporter. The
// lightweight extractor is deliberate: it reads the exact fields we need and
// fails safe (no invented eligibility). Cipher/`n` resolution is a pluggable
// seam with a non-release-qualified default.
#include "Import/youtube_resolve.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>

namespace mm {
namespace {

std::size_t find_key_at(const std::string& html, const std::string& key,
                        std::size_t from = 0) {
    std::string pat = "\"" + key + "\":";
    return html.find(pat, from);
}

// Read a JSON string value at the position immediately after `"key":`.
// Returns true and sets out if it is a quoted string.
bool read_string_after(const std::string& html, std::size_t after, std::string& out) {
    std::size_t p = after;
    while (p < html.size() && (html[p]==' '||html[p]==':')) ++p;
    if (p >= html.size() || html[p] != '"') return false;
    ++p; out.clear();
    while (p < html.size() && html[p] != '"') {
        if (html[p]=='\\' && p+1<html.size()) { ++p; }
        out.push_back(html[p]); ++p;
    }
    return p < html.size();
}

bool read_uint_after(const std::string& html, std::size_t after, std::uint64_t& out) {
    std::size_t p = after;
    while (p < html.size() && (html[p]==' '||html[p]==':')) ++p;
    if (p<html.size() && html[p]=='"') ++p; // some numbers are quoted strings
    char* end = nullptr;
    unsigned long long v = std::strtoull(html.c_str()+p, &end, 10);
    if (end == html.c_str()+p) return false;
    out = static_cast<std::uint64_t>(v);
    return true;
}

bool read_bool_after(const std::string& html, std::size_t after, bool& out) {
    std::size_t p = after;
    while (p < html.size() && (html[p]==' '||html[p]==':')) ++p;
    if (html.compare(p, 4, "true")==0) { out=true; return true; }
    if (html.compare(p, 5,"false")==0) { out=false; return true; }
    return false;
}

// crude field read from a JSON object substring: value of first `"key":` within [beg,end)
bool field_in(const std::string& html, std::size_t beg, std::size_t end,
              const std::string& key, std::function<bool(const std::string&, std::size_t, std::uint64_t&)> reader,
              std::uint64_t& out) {
    std::size_t at = html.find("\"" + key + "\":", beg);
    if (at == std::string::npos || at > end) return false;
    return reader(html, at + key.size() + 3, out); // after `"key":`
}

} // namespace

PlayerResponse parse_youtube_player(const std::string& watch_html) {
    PlayerResponse pr;
    std::size_t mark = watch_html.find("ytInitialPlayerResponse");
    if (mark == std::string::npos) { pr.status = PlaybackStatus::unavailable; return pr; }

    // --- playabilityStatus.status ---
    auto stAt = find_key_at(watch_html, "status");
    std::string st;
    if (stAt != std::string::npos && read_string_after(watch_html, stAt + 8, st)) {
        if (st == "OK") pr.status = PlaybackStatus::ok;
        else if (st == "LOGIN_REQUIRED") pr.status = PlaybackStatus::login_required;
        else pr.status = PlaybackStatus::error_arg;
    } else {
        pr.status = PlaybackStatus::unavailable;
    }

    // --- videoDetails block: scope title / lengthSeconds / isPrivate ---------
    auto vdAt = find_key_at(watch_html, "videoDetails");
    if (vdAt != std::string::npos) {
        std::size_t vdBeg = vdAt;
        // find the matching closing brace of videoDetails (crude: next '}')
        std::size_t vdEnd = watch_html.find('}', vdBeg);
        if (vdEnd == std::string::npos) vdEnd = watch_html.size();

        auto isp = watch_html.find("\"isPrivate\":", vdBeg);
        if (isp != std::string::npos && isp < vdEnd) {
            bool b=false; if (read_bool_after(watch_html, isp+11, b)) pr.is_private=b;
        }
        if (pr.is_private && pr.status == PlaybackStatus::ok)
            pr.status = PlaybackStatus::private_video;

        auto tAt = watch_html.find("\"title\":", vdBeg);
        if (tAt != std::string::npos && tAt < vdEnd)
            read_string_after(watch_html, tAt+7, pr.title);

        std::uint64_t len=0;
        auto lAt = watch_html.find("\"lengthSeconds\":", vdBeg);
        if (lAt != std::string::npos && lAt < vdEnd &&
            read_uint_after(watch_html, lAt+15, len) && len>0)
            pr.length_seconds = len;
    }

    // --- streamingData.adaptiveFormats: enumerate plain-url/audio itags -------
    // We scan for `"adaptiveFormats":[...]`, then within each `{...}` object we
    // look for itag / mimeType / bitrate / approxDurationMs / url / cipher.
    auto af = watch_html.find("\"adaptiveFormats\":[{", mark);
    if (af != std::string::npos) {
        std::size_t i = af + 20; // just past "[{"
        // crude: iterate `{...}` blocks separated by `}, {` up to closing "]"
        while (i < watch_html.size()) {
            std::size_t openB = watch_html.find('{', i);
            if (openB == std::string::npos) break;
            std::size_t closeB = watch_html.find('}', openB);
            if (closeB == std::string::npos) break;
            std::string blk = watch_html.substr(openB, closeB - openB + 1);

            AudioFormat f;
            auto itagAt = blk.find("\"itag\":");
            if (itagAt != std::string::npos) f.itag = atoi(blk.c_str()+itagAt+7);
            auto mm = blk.find("\"mimeType\":");
            if (mm != std::string::npos) {
                std::string m; if (read_string_after(blk, mm+10, m)) f.mime = m;
                f.has_audio = (blk.find("\"audioChannels\":") != std::string::npos) ||
                              (f.mime.rfind("audio/",0)==0);
                if (f.mime.compare(0,6,"audio/")==0) f.has_audio = true;
            }
            f.container = (f.mime.rfind("webm")!=std::string::npos) ? "webm" : "mp4";
            auto br = blk.find("\"bitrate\":");
            if (br != std::string::npos) f.bitrate = strtoull(blk.c_str()+br+10, nullptr, 10);
            auto ad = blk.find("\"approxDurationMs\":");
            if (ad != std::string::npos) f.approx_ms = strtoull(blk.c_str()+ad+18, nullptr, 10);
            auto urlAt = blk.find("\"url\":");
            if (urlAt != std::string::npos) {
                std::string u; if (read_string_after(blk, urlAt+5, u)) f.url = u;
            }
            auto sc = blk.find("\"signatureCipher\":");
            if (sc != std::string::npos) {
                std::string c; if (read_string_after(blk, sc+17, c)) f.signature_cipher = c;
            } else {
                auto ci = blk.find("\"cipher\":");
                if (ci != std::string::npos) {
                    std::string c; if (read_string_after(blk, ci+8, c)) f.signature_cipher = c;
                }
            }
            if (f.itag != 0) pr.formats.push_back(std::move(f));
            i = closeB + 1;
            // bail once we clearly pass the adaptiveFormats array of this player
            // (the next `]` we hit terminates it).
            if (pr.formats.size() > 64) break;
        }
    }
    return pr;
}

ResolvedStream select_audio_stream(const PlayerResponse& pr,
                                   const SignatureResolver& resolve) {
    ResolvedStream out;
    if (pr.status != PlaybackStatus::ok) { out.outcome = ResolveOutcome::unavailable; return out; }

    // Prefer a direct-URL audio format; else cipher; else record the honest case.
    const AudioFormat* chosen = nullptr;
    bool saw_audio = false, saw_url = false;
    for (const auto& f : pr.formats) {
        if (f.has_audio) saw_audio = true;
        if (f.url.has_value() || f.signature_cipher.has_value()) saw_url = true;
        if (!f.has_audio) continue;
        if (f.url.has_value()) { chosen = &f; break; }
        if (f.signature_cipher.has_value() && !chosen) chosen = &f;
    }
    out.saw_audio_format = saw_audio;
    out.saw_any_url = saw_url;
    if (!chosen) {
        // We found audio formats but none carried any usable URL -> signed-out
        // page delivered no media stream (YouTube signed-url gating).
        out.outcome = saw_audio ? ResolveOutcome::no_stream : ResolveOutcome::no_audio;
        return out;
    }

    out.meta = *chosen;
    if (chosen->url.has_value()) {
        out.outcome = ResolveOutcome::ok;
        out.url = *chosen->url;
        out.had_cipher = false;
        return out;
    }
    // Cipher path
    out.had_cipher = true;
    if (resolve) {
        auto u = resolve(*chosen->signature_cipher);
        if (u) { out.outcome = ResolveOutcome::ok; out.url = *u; return out; }
    }
    out.outcome = ResolveOutcome::cipher_required;
    return out;
}

} // namespace mm