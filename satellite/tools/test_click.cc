#include "../src/hw/double_click.h"
#include <cassert>
int main() {
  cs::DoubleClick d;
  assert(!d.edge(0));
  assert(!d.edge(600));
  assert(d.edge(1100));
  assert(!d.edge(1200));
  assert(d.edge(1380));
  assert(!d.edge(1500));
  assert(!d.edge(1550));
  assert(!d.edge(2200));
  assert(d.edge(2280));
}
