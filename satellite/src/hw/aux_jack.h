#pragma once
#include <algorithm>

namespace cs {
struct AuxJack {
  int state = -1;
  int previous = -1;

  // Two consecutive valid samples. A failed read never means unplugged.
  bool update(int sample) {
    const bool changed = sample >= 0 && sample == previous && sample != state;
    previous = sample;
    if (changed) state = sample;
    return changed;
  }

  // The wave travels from the front along both halves of the ring.
  static float brightness(bool plugged, float progress, float distance) {
    const float reach = (plugged ? progress : 1.f - progress) * 1.65f;
    const float edge = std::clamp((reach - distance) * 3.f, 0.f, 1.f);
    const float fade = std::clamp(std::min(progress * 9.f, (1.f - progress) * 4.f), 0.f, 1.f);
    return edge * fade;
  }
};
}  // namespace cs
