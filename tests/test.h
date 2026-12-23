#pragma once
// Minimal host test harness: no exceptions, no RTTI, no third-party deps.
#include <cstdio>

namespace pif::test {
struct Case {
  const char* name;
  void (*fn)();
  Case* next;
};
Case*& registry();
int& failures();
struct Registrar {
  Case c;
  Registrar(const char* n, void (*f)()) : c{n, f, registry()} { registry() = &c; }
};
}  // namespace pif::test

#define PIF_TEST(name)                                                   \
  static void name();                                                    \
  static ::pif::test::Registrar name##_registrar(#name, &name);          \
  static void name()

#define PIF_EXPECT_EQ(a, b)                                                                  \
  do {                                                                                       \
    const auto pif_a_ = (a);                                                                 \
    const auto pif_b_ = (b);                                                                 \
    if (!(pif_a_ == pif_b_)) {                                                               \
      std::printf("  FAIL %s:%d: %s == %s (%lld vs %lld)\n", __FILE__, __LINE__, #a, #b,     \
                  static_cast<long long>(pif_a_), static_cast<long long>(pif_b_));           \
      ++::pif::test::failures();                                                             \
    }                                                                                        \
  } while (0)
