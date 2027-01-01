#include "../src/hw/aux_jack.h"
#include <cassert>

int main() {
  for (int initial : {0, 1}) {
    cs::AuxJack jack;
    assert(!jack.update(-1) && jack.state == -1);
    assert(!jack.update(initial));
    assert(jack.update(initial) && jack.state == initial);
    assert(!jack.update(initial));
    int next = 1 - initial;
    for (int sample : {next, initial, next, -1, next})
      assert(!jack.update(sample) && jack.state == initial);
    assert(jack.update(next) && jack.state == next);
    assert(!jack.update(next));
  }
  for (bool plugged : {false, true}) {
    for (float distance : {0.f, .5f, 1.f}) {
      assert(cs::AuxJack::brightness(plugged, 0, distance) == 0);
      assert(cs::AuxJack::brightness(plugged, 1, distance) == 0);
      assert(cs::AuxJack::brightness(plugged, plugged ? .7f : .3f, distance) > 0);
    }
    assert(cs::AuxJack::brightness(plugged, plugged ? .2f : .8f, 1.f) == 0);
  }
}
