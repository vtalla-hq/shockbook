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

add_library(shockbook src/order_book.cpp)
target_include_directories(shockbook PUBLIC src)

enable_testing()
add_executable(test_book tests/test_book.cpp)
target_link_libraries(test_book shockbook doctest::doctest)
add_test(NAME book COMMAND test_book)
