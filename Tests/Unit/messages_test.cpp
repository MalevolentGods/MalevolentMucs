// messages_test.cpp - protocol v1 serialization/validation tests.
#include "Protocol/messages.h"

#include <cassert>
#include <cstdio>
#include <stdexcept>

#define CHECK(cond) do { if (!(cond)) { std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); return 1; } } while (0)

int main() {
    using namespace mm;
    try {


    // accepted
    { AcceptedEvent e{kProtocolVersion, "accepted", {"j17"}};
      auto s = serialize_accepted(e);
      CHECK(s == "{\"v\":1,\"type\":\"accepted\",\"job\":\"j17\"}\n"); }

    // progress with decimal-string counts
    { ProgressEvent e{kProtocolVersion, "progress", {"j17"}, "separate", 22050, 44100};
      auto s = serialize_progress(e);
      CHECK(s == "{\"v\":1,\"type\":\"progress\",\"job\":\"j17\",\"stage\":\"separate\",\"done\":22050,\"total\":44100}\n"); }

    // complete with stem map preserving order
    { CompleteEvent e{kProtocolVersion, "complete", {"j17"}, 44100, 44100, 2,
        {{{"vocals","vocals.f32"},{"drums","drums.f32"},{"bass","bass.f32"},{"other","other.f32"}}}};
      auto s = serialize_complete(e);
      CHECK(s == "{\"v\":1,\"type\":\"complete\",\"job\":\"j17\",\"frames\":44100,\"rate\":44100,\"channels\":2,\"stems\":{\"vocals\":\"vocals.f32\",\"drums\":\"drums.f32\",\"bass\":\"bass.f32\",\"other\":\"other.f32\"}}\n"); }

    // cancelled
    { CancelledEvent e{kProtocolVersion, "cancelled", {"j17"}};
      CHECK(serialize_cancelled(e) == "{\"v\":1,\"type\":\"cancelled\",\"job\":\"j17\"}\n"); }

    // failed with error code mapping
    { FailedEvent e{kProtocolVersion, "failed", {"j17"}, "load", FailureCode::model_invalid, false};
      CHECK(serialize_failed(e) == "{\"v\":1,\"type\":\"failed\",\"job\":\"j17\",\"stage\":\"load\",\"code\":\"MODEL_INVALID\",\"retryable\":false}\n"); }

    // wire validation: reject oversized lines (>64 KiB)
    { std::string big(70 * 1024, 'x');
      bool threw = false;
      try { validate_line_length(big); } catch (const std::invalid_argument&) { threw = true; }
      CHECK(threw); }

    // reject control bytes in a message body (path escape guard)
    { std::string bad = "{\"type\":\"start\",\"input\":\"a\x01b\"}";
      bool threw = false;
      try { (void)looks_like_start_request(bad); } catch (const std::invalid_argument&) { threw = true; }
      CHECK(threw); }

    // message classification
    CHECK(looks_like_start_request(R"({"v":1,"type":"start",...})"));
    CHECK(looks_like_cancel_request(R"({"v":1,"type":"cancel"})"));

    // decimal string parser
    CHECK(parse_decimal_u64("44100", "frames") == 44100);
    bool threw2 = false;
    try { (void)parse_decimal_u64("12x", "frames"); } catch (const std::invalid_argument&) { threw2 = true; }
    CHECK(threw2);

    // start request with decimal-string counts (worker.md)
    {
        auto r = parse_start_request(R"({"v":1,"type":"start","job":"j17","input":"input.f32","frames":"44100","rate":"44100","model":"balanced","revision":"r1","mode":4,"threads":"2","shiftFrames":"0"})");
        CHECK(r.job.id == "j17");
        CHECK(r.input == "input.f32");
        CHECK(r.frames == 44100);
        CHECK(r.rate == 44100);
        CHECK(r.model == "balanced");
        CHECK(r.mode == 4);
        CHECK(r.threads == 2);
        CHECK(r.shift_frames == 0);
        CHECK(r.device == ComputeDevice::cpu); // absent means the CPU
    }
    // the device travels both ways, and only known devices are accepted
    {
        auto start = [](const char* d) {
            return parse_start_request(std::string(R"({"v":1,"type":"start","job":"j","input":"i.f32","model":"balanced","device":")") + d + "\"}");
        };
        CHECK(start("gpu").device == ComputeDevice::gpu);
        CHECK(start("cpu").device == ComputeDevice::cpu);
        bool refused = false;
        try { (void)start("tpu"); } catch (const std::invalid_argument&) { refused = true; }
        CHECK(refused);

        CompleteEvent done{kProtocolVersion, "complete", {"j"}, 10, 44100, 2, {}, {}};
        done.stems.labels = {{"vocals", "vocals.f32"}};
        CHECK(!parse_worker_event(serialize_complete(done)).complete->device);
        done.device = ComputeDevice::gpu;
        const auto ev = parse_worker_event(serialize_complete(done));
        CHECK(ev.complete->device == ComputeDevice::gpu && ev.complete->stems.labels.size() == 1);
    }
    // reject path delimiters / unapproved model
    {
        bool b = false;
        try { (void)parse_start_request(R"({"v":1,"type":"start","job":"j","input":"a/b","model":"balanced"})"); } catch (const std::invalid_argument&) { b = true; }
        CHECK(b);
        bool b2 = false;
        try { (void)parse_start_request(R"({"v":1,"type":"start","job":"j","input":"in.f32","model":"evil"})"); } catch (const std::invalid_argument&) { b2 = true; }
        CHECK(b2);
    }

    // worker events (host client parsing)
    {
        auto ev = parse_worker_event(R"({"v":1,"type":"complete","job":"j1","frames":44100,"rate":44100,"channels":2,"stems":{"vocals":"vocals.f32","drums":"drums.f32"}})");
        CHECK(ev.kind == WorkerEvent::Kind::complete);
        CHECK(ev.complete.has_value());
        CHECK(ev.complete->job.id == "j1");
        CHECK(ev.complete->frames == 44100);
        CHECK(ev.complete->rate == 44100);
        CHECK(ev.complete->channels == 2);
        CHECK(ev.complete->stems.labels.size() == 2);
        CHECK(ev.complete->stems.labels[0].first == "vocals");
        CHECK(ev.complete->stems.labels[0].second == "vocals.f32");
    }
    {
        auto ev = parse_worker_event(R"({"v":1,"type":"progress","job":"j1","stage":"separate","done":22050,"total":44100})");
        CHECK(ev.kind == WorkerEvent::Kind::progress);
        CHECK(ev.progress.has_value());
        CHECK(ev.progress->done == 22050);
        CHECK(ev.progress->total == 44100);
    }
    {
        auto ev = parse_worker_event(R"({"v":1,"type":"failed","job":"j1","stage":"load","code":"MODEL_INVALID","retryable":false})");
        CHECK(ev.kind == WorkerEvent::Kind::failed);
        CHECK(ev.failed.has_value());
        CHECK(ev.failed->code == FailureCode::model_invalid);
    }
    {
        auto ev = parse_worker_event(R"({"v":1,"type":"accepted","job":"j1"})");
        CHECK(ev.kind == WorkerEvent::Kind::accepted);
        auto ev2 = parse_worker_event(R"({"v":1,"type":"cancelled","job":"j1"})");
        CHECK(ev2.kind == WorkerEvent::Kind::cancelled);
    }

    } catch (const std::exception& e) {
        std::fprintf(stderr, "UNCAUGHT: %s\n", e.what());
        return 1;
    }
    std::puts("messages_test: OK");
    return 0;
}