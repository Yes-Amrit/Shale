// check.h
//
// My own CHECK for tests. Unlike assert, it still works in Release builds.

#ifndef SHALE_TESTS_CHECK_H
#define SHALE_TESTS_CHECK_H

#include <cstdlib>
#include <iostream>

#define CHECK(cond)                                             \
  do {                                                          \
    if (!(cond)) {                                              \
      std::cerr << "[FAIL] line " << __LINE__ << ": " << #cond \
                << std::endl;                                   \
      std::exit(1);                                             \
    }                                                           \
  } while (0)

#endif  // SHALE_TESTS_CHECK_H