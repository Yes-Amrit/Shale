cmake_minimum_required(VERSION 3.14)
project(Shale VERSION 1.0 LANGUAGES CXX)

# Force modern C++20
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED True)
set(CMAKE_CXX_EXTENSIONS OFF)

# Tell CMake where our header files live
include_directories(${CMAKE_SOURCE_DIR}/include)

# ---------------------------------------------------------
# 1. MAIN EXECUTABLE (The "Hello World")
# ---------------------------------------------------------
add_executable(shale_app src/main.cpp)

# Skip list test binary — separate executable so tests can be run
# independently of the main program.
add_executable(test_skiplist
    tests/test_skiplist.cpp
    src/skiplist.cpp
)
target_include_directories(test_skiplist PRIVATE include)

enable_testing()
add_test(NAME SkipListTests COMMAND test_skiplist)

# ---------------------------------------------------------
# 2. GOOGLE TEST SETUP (For Step 3 later today)
# ---------------------------------------------------------
include(FetchContent)
FetchContent_Declare(
  googletest
  URL https://github.com/google/googletest/archive/refs/tags/v1.14.0.zip
)
# Crucial for Windows/MinGW to prevent build conflicts
set(gtest_force_shared_crt ON CACHE BOOL "" FORCE)
FetchContent_MakeAvailable(googletest)

enable_testing()