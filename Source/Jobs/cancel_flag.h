// cancel_flag.h - lets long loops stop soon after the user cancels (SC-004).
#ifndef MM_JOBS_CANCEL_FLAG_H
#define MM_JOBS_CANCEL_FLAG_H

#include <atomic>
#include <cstddef>

namespace mm {

// Null means that the work can't be cancelled.
using CancelFlag = const std::atomic<bool>*;
inline bool is_cancelled(CancelFlag c) { return c && c->load(std::memory_order_relaxed); }

// Samples handled between two looks at the flag: a few milliseconds of work.
constexpr std::size_t kCancelStep = std::size_t{1} << 20;

} // namespace mm

#endif // MM_JOBS_CANCEL_FLAG_H
