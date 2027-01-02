// Fixed FTLC translation unit. Only the separate rules.cc is editable.
#include <live/host.hh>

float rule (int channel, int conditions);

float evaluate (int channel, int conditions) {
  return rule (channel, conditions);
}

int swap (unsigned long expected) {
  const auto revision = ftl::live::prepare ();
  return revision && revision == expected && ftl::live::commit (revision);
}

extern "C" void moppe_install (float (*) (int, int), int (*) (unsigned long));

int main () {
  moppe_install (evaluate, swap);
  return 0;
}
