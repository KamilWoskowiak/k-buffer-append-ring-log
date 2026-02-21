cmake_minimum_required(VERSION 4.2.3)

project(k-buffer-append-ring-log VERSION 0.1.0 LANGUAGES CXX)

include(FetchContent)
include(CTest)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(K_BUFFER_APPEND_RING_LOG_ENABLE_TESTS "Enable tests" ON)
option(K_BUFFER_APPEND_RING_LOG_ENABLE_BENCHMARKS "Enable benchmarks" ON)

add_library(k_buffer_append_ring_log INTERFACE)
add_library(wosko::k_buffer_append_ring_log ALIAS k_buffer_append_ring_log)

target_compile_features(k_buffer_append_ring_log INTERFACE cxx_std_20)

target_include_directories(
  k_buffer_append_ring_log
  INTERFACE
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    $<INSTALL_INTERFACE:include>
)

FetchContent_Declare(
  microsoft_gsl
  GIT_REPOSITORY https://github.com/microsoft/GSL.git
  GIT_TAG v4.0.0
)
FetchContent_MakeAvailable(microsoft_gsl)

target_link_libraries(k_buffer_append_ring_log INTERFACE Microsoft.GSL::GSL)

if(BUILD_TESTING AND K_BUFFER_APPEND_RING_LOG_ENABLE_TESTS)
  set(BUILD_GMOCK OFF CACHE BOOL "" FORCE)
  set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)

  FetchContent_Declare(
    googletest
    GIT_REPOSITORY https://github.com/google/googletest.git
    GIT_TAG v1.15.2
  )
  FetchContent_MakeAvailable(googletest)

  add_executable(k_buffer_append_ring_log_tests tests/k_buffer_append_ring_log_tests.cpp)
  target_link_libraries(k_buffer_append_ring_log_tests PRIVATE wosko::k_buffer_append_ring_log GTest::gtest_main)

  include(GoogleTest)
  gtest_discover_tests(k_buffer_append_ring_log_tests)
endif()

if(K_BUFFER_APPEND_RING_LOG_ENABLE_BENCHMARKS)
  set(BENCHMARK_ENABLE_TESTING OFF CACHE BOOL "" FORCE)
  set(BENCHMARK_ENABLE_INSTALL OFF CACHE BOOL "" FORCE)

  FetchContent_Declare(
    googlebenchmark
    GIT_REPOSITORY https://github.com/google/benchmark.git
    GIT_TAG v1.9.1
  )
  FetchContent_MakeAvailable(googlebenchmark)

  add_executable(k_buffer_append_ring_log_benchmarks benchmarks/k_buffer_append_ring_log_benchmarks.cpp)
  target_link_libraries(
    k_buffer_append_ring_log_benchmarks
    PRIVATE
      wosko::k_buffer_append_ring_log
      benchmark::benchmark
      benchmark::benchmark_main
  )
endif()
