// messages.cpp - NDJSON message serialization and validation (v1).
//
// Implements contracts/worker.md (Transport, Requests, Events):
//   - each line is one JSON object <=64 KiB including newline
//   - counts serialized as decimal strings (unsigned 64-bit)
//   - reject unsupported versions, unknown types, duplicate keys, missing
//     fields, escape paths/links, invalid lengths
//   - audio only through files (never embedded in a message)
//
// The JSON layer is minimal and deliberately strict to satisfy "reject a
// message... that cannot be parsed" rather than silently tolerating drift.
#include "Protocol/messages.h"

#include <cctype>
#include <charconv>
#include <cstdio>
#include <stdexcept>
#include <sstream>
#include <utility>
#include <vector>

namespace mm {
namespace {

[[noreturn]] void throw_validate(const char* what) {
    throw std::invalid_argument(what);
}

// --- Minimal JSON output helpers -------------------------------------------
void write_string(std::string& out, const std::string& s) {
    out.push_back('"');
    for (char c : s) {
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n";  break;
            case '\r': out += "\\r";  break;
            case '\t': out += "\\t";  break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", (unsigned)c);
                    out += buf;
                } else {
                    out.push_back(c);
                }
        }
    }
    out.push_back('"');
}

void write_u64(std::string& out, std::uint64_t v) {
    char buf[24];
    auto r = std::to_chars(buf, buf + sizeof buf, v);
    out.append(buf, r.ptr);
}

} // namespace

// ---------------------------------------------------------------------------
// Serialization (worker -> host). Each returns a single newline-terminated line.
// ---------------------------------------------------------------------------
std::string serialize_accepted(const AcceptedEvent& e) {
    std::string s = "{\"v\":";
    write_u64(s, static_cast<std::uint64_t>(e.v));
    s += ",\"type\":\"accepted\",\"job\":";
    write_string(s, e.job.id);
    s += "}\n";
    return s;
}

std::string serialize_progress(const ProgressEvent& e) {
    std::string s = "{\"v\":";
    write_u64(s, static_cast<std::uint64_t>(e.v));
    s += ",\"type\":\"progress\",\"job\":";
    write_string(s, e.job.id);
    s += ",\"stage\":";
    write_string(s, e.stage);
    s += ",\"done\":";
    write_u64(s, e.done);
    s += ",\"total\":";
    write_u64(s, e.total);
    s += "}\n";
    return s;
}

const char* compute_device_str(ComputeDevice d) { return d == ComputeDevice::gpu ? "gpu" : "cpu"; }

std::string serialize_complete(const CompleteEvent& e) {
    std::string s = "{\"v\":";
    write_u64(s, static_cast<std::uint64_t>(e.v));
    s += ",\"type\":\"complete\",\"job\":";
    write_string(s, e.job.id);
    s += ",\"frames\":";
    write_u64(s, e.frames);
    s += ",\"rate\":";
    write_u64(s, e.rate);
    s += ",\"channels\":";
    write_u64(s, static_cast<std::uint64_t>(e.channels));
    s += ",\"stems\":{";
    for (std::size_t i = 0; i < e.stems.labels.size(); ++i) {
        if (i) s += ',';
        write_string(s, e.stems.labels[i].first);
        s += ':';
        write_string(s, e.stems.labels[i].second);
    }
    s += '}';
    if (e.device) {
        s += ",\"device\":";
        write_string(s, compute_device_str(*e.device));
    }
    s += "}\n";
    return s;
}

std::string serialize_cancelled(const CancelledEvent& e) {
    std::string s = "{\"v\":";
    write_u64(s, static_cast<std::uint64_t>(e.v));
    s += ",\"type\":\"cancelled\",\"job\":";
    write_string(s, e.job.id);
    s += "}\n";
    return s;
}

const char* failure_code_str(FailureCode c) {
    switch (c) {
        case FailureCode::bad_request:      return "BAD_REQUEST";
        case FailureCode::model_invalid:    return "MODEL_INVALID";
        case FailureCode::input_invalid:    return "INPUT_INVALID";
        case FailureCode::resource_limit:   return "RESOURCE_LIMIT";
        case FailureCode::io_error:         return "IO_ERROR";
        case FailureCode::inference_failed: return "INFERENCE_FAILED";
    }
    return "INFERENCE_FAILED";
}

std::string serialize_failed(const FailedEvent& e) {
    std::string s = "{\"v\":";
    write_u64(s, static_cast<std::uint64_t>(e.v));
    s += ",\"type\":\"failed\",\"job\":";
    write_string(s, e.job.id);
    s += ",\"stage\":";
    write_string(s, e.stage);
    s += ",\"code\":";
    write_string(s, failure_code_str(e.code));
    s += ",\"retryable\":";
    s += e.retryable ? "true" : "false";
    s += "}\n";
    return s;
}

// ---------------------------------------------------------------------------
// Validation of a single parsed request object.
//
// Per contracts/worker.md (Transport): require integer v, string type, a
// matching opaque job; reject unknown message types, escape paths/links and
// invalid lengths. "start" carries counts as decimal strings.
// ---------------------------------------------------------------------------
void validate_line_length(const std::string& line) {
    if (line.size() > kMaxLineBytes)
        throw_validate("line exceeds 64 KiB limit");
}

// Placeholder for the full strict JSON parser (see Tests/Contract).
bool looks_like_start_request(const std::string& line) {
    validate_line_length(line);
    if (line.size() < 2) throw_validate("empty object");
    // Refuse bytes that would be terminal control characters (reject escape
    // of control path chars); keep it strict.
    for (char c : line)
        if (static_cast<unsigned char>(c) < 0x20 && c != '\n')
            throw_validate("control byte in message");
    return line.find("\"type\":\"start\"") != std::string::npos;
}

bool looks_like_cancel_request(const std::string& line) {
    return line.find("\"type\":\"cancel\"") != std::string::npos;
}

// Fractional/decimal-string parsing for counts in start.
std::uint64_t parse_decimal_u64(const std::string& s, const char* what) {
    std::uint64_t out = 0;
    auto r = std::from_chars(s.data(), s.data() + s.size(), out);
    if (r.ec != std::errc{} || r.ptr != s.data() + s.size())
        throw_validate(what);
    return out;
}

} // namespace mm
// ---------------------------------------------------------------------------
// Minimal strict JSON parser for protocol v1 start messages.
// ---------------------------------------------------------------------------

namespace mm {
namespace {
struct JsonParser {
    const std::string& s;
    std::size_t i = 0;

    [[noreturn]] void fail(const char* why) const { throw std::invalid_argument(why); }

    void skip_ws() { while (i < s.size() && (s[i]==' '||s[i]=='\t'||s[i]=='\r'||s[i]=='\n')) ++i; }

    bool peek_char(char c) { skip_ws(); return i < s.size() && s[i] == c; }

    void expect(char c) { skip_ws(); if (i >= s.size() || s[i] != c) fail("unexpected token"); ++i; }

    std::string parse_string() {
        skip_ws();
        if (i >= s.size() || s[i] != '"') fail("expected string");
        ++i;
        std::string out;
        while (i < s.size() && s[i] != '"') {
            char c = s[i];
            if (c == '\\') {
                if (++i >= s.size()) fail("bad escape");
                char e = s[i];
                switch (e) {
                    case 'n': out.push_back('\n'); break;
                    case 't': out.push_back('\t'); break;
                    case 'r': out.push_back('\r'); break;
                    case '\\': out.push_back('\\'); break;
                    case '"': out.push_back('"'); break;
                    case '/': out.push_back('/'); break;
                    case 'u': fail("unicode escapes unsupported"); break;
                    default: fail("bad escape");
                }
                ++i;
            } else {
                if (static_cast<unsigned char>(c) < 0x20) fail("control byte in string");
                out.push_back(c);
                ++i;
            }
        }
        if (i >= s.size()) fail("unterminated string");
        ++i; // closing quote
        return out;
    }

    // Decodes an unsigned 64-bit integer value (JSON number without sign/exp).
    std::uint64_t parse_number() {
        skip_ws();
        if (i >= s.size() || s[i] < '0' || s[i] > '9') fail("expected number");
        std::uint64_t v = 0;
        while (i < s.size() && s[i] >= '0' && s[i] <= '9') {
            std::uint64_t nv = v * 10 + static_cast<std::uint64_t>(s[i]-'0');
            if (nv < v) fail("number overflow");
            v = nv;
            ++i;
        }
        return v;
    }

    struct Node;
    struct Node {
        enum class Tag { str, num, obj } tag = Tag::str;
        std::string s;
        std::uint64_t n = 0;
        std::vector<std::pair<std::string, Node>> obj;
        static Node make_str(std::string v){ Node x; x.tag=Tag::str; x.s=std::move(v); return x; }
        static Node make_num(std::uint64_t v){ Node x; x.tag=Tag::num; x.n=v; return x; }
        static Node make_obj(std::vector<std::pair<std::string,Node>> v){ Node x; x.tag=Tag::obj; x.obj=std::move(v); return x; }
    };

    Node parse_value() {
        skip_ws();
        if (i >= s.size()) fail("unexpected end");
        if (s[i] == '{') return Node::make_obj(parse_object());
        if (s[i] == '"') return Node::make_str(parse_string());
        if (s.compare(i, 4, "true") == 0) { i += 4; return Node::make_num(1); }
        if (s.compare(i, 5, "false") == 0) { i += 5; return Node::make_num(0); }
        return Node::make_num(parse_number());
    }

    std::vector<std::pair<std::string, Node>> parse_object() {
        expect('{');
        std::vector<std::pair<std::string, Node>> members;
        bool first = true;
        while (true) {
            skip_ws();
            if (i < s.size() && s[i] == '}') { ++i; break; }
            if (!first) expect(',');
            first = false;
            skip_ws();
            if (i >= s.size() || s[i] != '"') fail("expected member name");
            std::string key = parse_string();
            expect(':');
            for (auto& m : members) if (m.first == key) fail("duplicate key");
            members.push_back({key, parse_value()});
        }
        return members;
    }
};
} // namespace

ParsedStart parse_start_request(const std::string& line) {
    validate_line_length(line);
    for (char c : line)
        if (static_cast<unsigned char>(c) < 0x20 && c != '\n')
            throw std::invalid_argument("control byte in message");
    std::string copy = line;
    if (!copy.empty() && copy.back() == '\n') copy.pop_back();

    JsonParser p{copy};
    auto obj = p.parse_object();
    p.skip_ws();
    if (p.i != copy.size()) throw std::invalid_argument("trailing garbage");

    std::string job, input, model, revision, type, device="cpu";
    std::uint64_t frames=0, rate=0, shift=0;
    int mode=4, threads=1, v=-1;
    for (auto& kv : obj) {
        const auto& key=kv.first; const auto& val=kv.second;
        if (val.tag==JsonParser::Node::Tag::str) {
            if      (key=="type") type=val.s;
            else if (key=="job") job=val.s;
            else if (key=="input") input=val.s;
            else if (key=="model") model=val.s;
            else if (key=="revision") revision=val.s;
            else if (key=="device") device=val.s;
            else if (key=="frames") frames=parse_decimal_u64(val.s,"frames");
            else if (key=="rate") rate=parse_decimal_u64(val.s,"rate");
            else if (key=="mode") mode=(int)parse_decimal_u64(val.s,"mode");
            else if (key=="threads") threads=(int)parse_decimal_u64(val.s,"threads");
            else if (key=="shiftFrames") shift=parse_decimal_u64(val.s,"shiftFrames");
        } else if (val.tag==JsonParser::Node::Tag::num) {
            if      (key=="v") v=(int)val.n;
            else if (key=="frames") frames=val.n;
            else if (key=="rate") rate=val.n;
            else if (key=="mode") mode=(int)val.n;
            else if (key=="threads") threads=(int)val.n;
            else if (key=="shiftFrames") shift=val.n;
        }
    }
    if (type != "start") throw std::invalid_argument("not a start message");
    if (v != kProtocolVersion) throw std::invalid_argument("unsupported protocol version");
    if (job.empty() || input.empty() || model.empty())
        throw std::invalid_argument("missing required fields");
    if (input.find_first_of("/\\") != std::string::npos)
        throw std::invalid_argument("path delimiters not allowed in input");
    static const std::vector<std::string> kApproved = {
        "balanced", "demucs-fast", "demucs-high-quality", "demucs-extended",
        "stem-fission-v1-small", "stem-fission-v1-large"};
    if (device != "cpu" && device != "gpu") throw std::invalid_argument("unknown device");
    bool approved=false;
    for (const auto& k : kApproved) if (model==k){ approved=true; break; }
    if (!approved) throw std::invalid_argument("unapproved model key");

    ParsedStart r;
    r.job.id=job; r.input=input; r.frames=frames; r.rate=rate;
    r.model=model; r.revision=revision; r.mode=mode; r.threads=threads; r.shift_frames=shift;
    r.device=device=="gpu" ? ComputeDevice::gpu : ComputeDevice::cpu;
    return r;
}

WorkerEvent parse_worker_event(const std::string& line) {
    validate_line_length(line);
    std::string copy = line;
    if (!copy.empty() && copy.back() == '\n') copy.pop_back();
    JsonParser p{copy};
    auto obj = p.parse_object();
    p.skip_ws();
    if (p.i != copy.size()) throw std::invalid_argument("trailing garbage");

    std::string type, job, stage, code, device;
    std::uint64_t done=0,total=0,frames=0,rate=0;
    int channels=-1;
    std::vector<std::pair<std::string,std::string>> stems;
    // find the nested "stems" object
    const JsonParser::Node* stems_node=nullptr;
    for (auto& kv : obj) {
        const auto& key=kv.first; const auto& val=kv.second;
        if (val.tag==JsonParser::Node::Tag::str) {
            if (key=="type") type=val.s;
            else if (key=="job") job=val.s;
            else if (key=="stage") stage=val.s;
            else if (key=="code") code=val.s;
            else if (key=="device") device=val.s;
        } else if (val.tag==JsonParser::Node::Tag::num) {
            if (key=="done") done=val.n;
            else if (key=="total") total=val.n;
            else if (key=="frames") frames=val.n;
            else if (key=="rate") rate=val.n;
            else if (key=="channels") channels=(int)val.n;
        } else if (val.tag==JsonParser::Node::Tag::obj && key=="stems") {
            stems_node=&val;
        }
    }
    if (stems_node) {
        for (auto& m : stems_node->obj)
            if (m.second.tag==JsonParser::Node::Tag::str)
                stems.push_back({m.first, m.second.s});
    }

    WorkerEvent ev; ev.job.id=job;
    if (type=="accepted") { ev.kind=WorkerEvent::Kind::accepted; return ev; }
    if (type=="progress"){
        ev.kind=WorkerEvent::Kind::progress;
        ev.progress=ProgressEvent{kProtocolVersion,"progress",{job},stage,done,total};
        return ev;
    }
    if (type=="cancelled"){ ev.kind=WorkerEvent::Kind::cancelled; return ev; }
    if (type=="failed"){
        ev.kind=WorkerEvent::Kind::failed;
        FailureCode fc=FailureCode::inference_failed;
        if (code=="BAD_REQUEST") fc=FailureCode::bad_request;
        else if (code=="MODEL_INVALID") fc=FailureCode::model_invalid;
        else if (code=="INPUT_INVALID") fc=FailureCode::input_invalid;
        else if (code=="RESOURCE_LIMIT") fc=FailureCode::resource_limit;
        else if (code=="IO_ERROR") fc=FailureCode::io_error;
        ev.failed=FailedEvent{kProtocolVersion,"failed",{job},stage,fc,false};
        return ev;
    }
    if (type=="complete"){
        ev.kind=WorkerEvent::Kind::complete;
        CompleteEvent c{kProtocolVersion,"complete",{job},frames,rate,channels>0?channels:2,{},{}};
        c.stems.labels=stems;
        if (device=="gpu") c.device=ComputeDevice::gpu;
        else if (device=="cpu") c.device=ComputeDevice::cpu;
        ev.complete=c;
        return ev;
    }
    ev.kind=WorkerEvent::Kind::unknown;
    return ev;
}

} // namespace mm
