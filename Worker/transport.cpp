// transport.cpp - NDJSON framing reader.
#include "Worker/transport.h"

#include <sstream>

namespace mm {

static bool is_control_or_utf8_cont(char c) {
    // Allow UTF-8 continuation bytes (>=0x80) and printable ASCII, plus LF
    // handled by the frame reader. Reject stray CR/control in a line payload.
    auto b = static_cast<unsigned char>(c);
    return b >= 0x80 || (b >= 0x20 && b != 0x7f);
}

bool NdjsonReader::push_line(std::string& current, const LineHandler& on_line,
                             const ErrorHandler& on_error) const {
    if (current.size() > kMaxLineBytes) {
        on_error("line exceeds 64 KiB limit");
        return false;
    }
    on_line(current);
    current.clear();
    return true;
}

bool NdjsonReader::read(std::istream& in, const LineHandler& on_line,
                        const ErrorHandler& on_error) const {
    std::string current;
    char c;
    while (in.get(c)) {
        if (c == '\n') {
            // completed one line (LF-terminated; CR stripped)
            if (!current.empty() && current.back() == '\r') current.pop_back();
            // reject control bytes embedded mid-line (e.g. path escape)
            for (char x : current)
                if (!is_control_or_utf8_cont(x)) {
                    on_error("control byte in message line");
                    return false;
                }
            if (current.size() > kMaxLineBytes) {
                on_error("line exceeds 64 KiB limit");
                return false;
            }
            if (!push_line(current, on_line, on_error)) return false;
        } else {
            current.push_back(c);
            if (current.size() > kMaxLineBytes) {
                on_error("line exceeds 64 KiB limit");
                return false;
            }
        }
    }
    // A trailing non-empty line without LF is treated as a malformed frame and
    //, per worker.md, a premature EOF -> host failure rather than silent drop.
    if (!current.empty()) {
        on_error("premature EOF on unterminated JSON line");
        return false;
    }
    // Clean EOF: caller treats this as "control pipe closed -> cancellation".
    return true;
}

void write_event(std::ostream& out, const std::string& line) {
    out << line;
    out.flush();
}

} // namespace mm