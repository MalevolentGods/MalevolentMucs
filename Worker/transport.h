// transport.h - NDJSON framing for the worker protocol (contracts/worker.md).
//
// Reads newline-delimited UTF-8 JSON objects up to 64 KiB from a stream,
// invokes a per-line handler, and writes serialized lines back. Reserved stderr
// for diagnostics; audio moves only through files.
#ifndef MM_WORKER_TRANSPORT_H
#define MM_WORKER_TRANSPORT_H

#include "Protocol/messages.h"

#include <functional>
#include <istream>
#include <ostream>
#include <string>

namespace mm {

// Consumes one logical NDJSON stream. For each line (<=64 KiB, LF-terminated)
// it calls on_line with the raw line. Malformed/oversized input results in a
// hard stop with an explanatory error via error_out. This is intentionally a
// streaming scanner: it never buffers more than one line at a time.
class NdjsonReader {
public:
    using LineHandler = std::function<void(const std::string& line)>;
    using ErrorHandler = std::function<void(const std::string& message)>;

    // read() blocks until EOF or an unrecoverable framing error.
    //   - each call to on_line is a complete LF-delimited line without the LF
    //   - on a frame that exceeds kMaxLineBytes it invokes error and aborts
    // The control stream is treated as cancellation on EOF (per worker.md:
    // "Treat a closed control pipe as cancellation").
    bool read(std::istream& in, const LineHandler& on_line,
              const ErrorHandler& on_error) const;

private:
    bool push_line(std::string& current, const LineHandler& on_line,
                   const ErrorHandler& on_error) const;
};

// Sends one event back to the host on out (newline-terminated JSON). Writes
// are unbuffered per object to guarantee prompt delivery of progress/cancel.
void write_event(std::ostream& out, const std::string& serialized_line);

} // namespace mm

#endif // MM_WORKER_TRANSPORT_H