#pragma once

#include <cstdlib>
#include <iostream>

namespace check {

// NOLINTNEXTLINE(cppcoreguidelines-avoid-non-const-global-variables)
inline int failures = 0;

inline void Check(bool ok, const char* what, const char* file, int line) {
  if (!ok) {
    std::cerr << file << ':' << line << ": FAILED " << what << '\n';
    ++failures;
  }
}

inline int Finish(const char* name) {
  if (failures != 0) return EXIT_FAILURE;
  std::cout << name << ": ok\n";
  return EXIT_SUCCESS;
}

}  // namespace check

// Macro so the failure line names the expression.
// NOLINTNEXTLINE(cppcoreguidelines-macro-usage)
#define CHECK(x) check::Check((x), #x, __FILE__, __LINE__)
