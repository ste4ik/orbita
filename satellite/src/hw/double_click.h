#pragma once
#include <cstdint>

namespace cs {
// GPIO414 latches on every press. Count changes, never synthesize a mic state.
struct DoubleClick {
  int64_t first = -1;
  bool edge(int64_t now) {
    const auto delta = now - first;
    if (first >= 0 && delta >= 80 && delta <= 500) {
      first = -1;
      return true;
    }
    first = now;
    return false;
  }
};
}
