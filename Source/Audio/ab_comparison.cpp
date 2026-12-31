// ab_comparison.cpp - A/B original-vs-mix switching (T050; FR-009).
#include "Audio/ab_comparison.h"

namespace mm {
// AbComparison is a plain state holder; this translation unit exists so the
// Source/Audio target links independently and to host any future invariants
// tests (mixer state preserved across switching).
} // namespace mm