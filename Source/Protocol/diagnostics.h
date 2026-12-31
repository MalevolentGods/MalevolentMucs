// diagnostics.h - sanitized, bounded logging (spec.md FR-014, constitution IV).
//
// Diagnostics MUST exclude credentials, signed URLs, media content, display
// paths/titles, video identifiers and raw service errors. This module provides
// a single function that redacts a raw string and resizes bounded log lines.
#ifndef MM_PROTOCOL_DIAGNOSTICS_H
#define MM_PROTOCOL_DIAGNOSTICS_H

#include <string>
#include <string_view>

namespace mm {

// Redact sensitive substrings: anything that looks like a credential, a signed
// URL parameter, or a media path. Conservative by design: this never returns a
// substring the caller passed in verbatim; it returns a bounded sanitized line.
std::string redact(std::string_view raw);

// Bound a log line to max_len bytes, appending "..." if truncated.
// Keeps diagnostic volume bounded (constitution III, contracts/worker.md).
std::string bounded_line(std::string_view raw, std::size_t max_len = 1024);

} // namespace mm

#endif // MM_PROTOCOL_DIAGNOSTICS_H