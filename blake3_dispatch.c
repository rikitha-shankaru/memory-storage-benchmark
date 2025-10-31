#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "blake3_impl.h"

// Simplified dispatch - always use portable implementation
size_t blake3_simd_degree(void) {
  return 1; // Always use portable implementation
}

// For now, we'll use the portable implementation for everything
// In a full implementation, this would detect CPU features and dispatch
// to optimized implementations (SSE2, AVX2, AVX512, NEON, etc.)
