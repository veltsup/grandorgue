/*
 * Copyright 2026 VST Orgue contributors (see AUTHORS)
 * License MIT (https://opensource.org/license/mit)
 */

#ifndef VSTORGUE_CHECK_H
#define VSTORGUE_CHECK_H

#include <iostream>
#include <type_traits>

/**
 * Minimal test helpers for CTest executables. A failed check prints the
 * location and makes check_result() return a non-zero exit code; the test
 * continues so that all failures are reported at once.
 */
/** Converts a value to something printable: enums and chars as numbers. */
template <typename T> auto check_printable(const T &value) {
  if constexpr (std::is_enum_v<T>)
    return +static_cast<std::underlying_type_t<T>>(value);
  else if constexpr (std::is_integral_v<T>)
    return +value;
  else
    return value;
}

inline int &check_failure_count() {
  static int nFailures = 0;
  return nFailures;
}

#define CHECK(condition)                                                       \
  do {                                                                         \
    if (!(condition)) {                                                        \
      std::cerr << __FILE__ << ":" << __LINE__ << ": CHECK(" #condition        \
                << ") failed\n";                                               \
      ++check_failure_count();                                                 \
    }                                                                          \
  } while (false)

#define CHECK_EQ(actual, expected)                                             \
  do {                                                                         \
    const auto &checkActual = (actual);                                        \
    const auto &checkExpected = (expected);                                    \
    if (!(checkActual == checkExpected)) {                                     \
      std::cerr << __FILE__ << ":" << __LINE__ << ": CHECK_EQ(" #actual        \
                << ", " #expected ") failed: " << check_printable(checkActual) \
                << " != " << check_printable(checkExpected) << "\n";           \
      ++check_failure_count();                                                 \
    }                                                                          \
  } while (false)

/** @return the process exit code: 0 if every check passed */
inline int check_result() {
  const int nFailures = check_failure_count();

  if (nFailures)
    std::cerr << nFailures << " check(s) failed\n";
  return nFailures ? 1 : 0;
}

#endif /* VSTORGUE_CHECK_H */
