#include "test.h"

namespace pif::test {
Case*& registry() {
  static Case* head = nullptr;
  return head;
}
int& failures() {
  static int n = 0;
  return n;
}
}  // namespace pif::test

int main() {
  int count = 0;
  for (auto* c = pif::test::registry(); c; c = c->next) {
    const int before = pif::test::failures();
    c->fn();
    std::printf("%s %s\n", pif::test::failures() == before ? "ok  " : "FAIL", c->name);
    ++count;
  }
  std::printf("%d tests, %d failed checks\n", count, pif::test::failures());
  return pif::test::failures() == 0 ? 0 : 1;
}
