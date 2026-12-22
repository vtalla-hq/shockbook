cmake_minimum_required(VERSION 3.24)
project(shockbook CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

include(FetchContent)
FetchContent_Declare(doctest
  GIT_REPOSITORY https://github.com/doctest/doctest.git
  GIT_TAG 2d0a9359a60c51affe2a9bebb1be1dca47868151) # v2.5.3
FetchContent_MakeAvailable(doctest)

option(SANITIZE "Build with AddressSanitizer and UBSan" OFF)
add_compile_options(-Wall -Wextra -Wconversion)
if(SANITIZE)
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

add_library(shockbook src/order_book.cpp src/auction.cpp src/simulator.cpp)
target_include_directories(shockbook PUBLIC src)

enable_testing()
foreach(name book auction simulator)
  add_executable(test_${name} tests/test_${name}.cpp)
  target_link_libraries(test_${name} shockbook doctest::doctest)
  add_test(NAME ${name} COMMAND test_${name})
endforeach()

add_executable(experiments src/experiments.cpp)
target_link_libraries(experiments shockbook)

option(BENCH "Build the order book benchmark" OFF)
if(BENCH)
  set(BENCHMARK_ENABLE_TESTING OFF)
  FetchContent_Declare(benchmark
    GIT_REPOSITORY https://github.com/google/benchmark.git
    GIT_TAG eddb0241389718a23a42db6af5f0164b6e0139af) # v1.9.4
  FetchContent_MakeAvailable(benchmark)
  add_executable(bench_book bench/bench_book.cpp)
  target_link_libraries(bench_book shockbook benchmark::benchmark)
  target_compile_definitions(bench_book PRIVATE
    COMPILER="${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}"
    FLAGS="${CMAKE_CXX_FLAGS} ${CMAKE_CXX_FLAGS_RELEASE} -std=c++20")
endif()
