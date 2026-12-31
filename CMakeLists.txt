cmake_minimum_required(VERSION 3.22)
project(horn LANGUAGES C CXX)   # C (and OBJC/OBJCXX on macOS) for the plugin build
if(APPLE)
  enable_language(OBJC OBJCXX)
endif()

# Without a build type nothing is optimised, and the horn is about five times slower.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()

# The browser: WebAssembly SIMD (Chrome, Edge, Firefox; Safari from 16.4), for src/model/Simd.h.
set(SYNTHKIT_WASM_SIMD ON)
add_subdirectory(synthkit)
include(CTest)

synthkit_add_synth(horn SOURCES src/Synth.cpp src/model/Horn.cpp src/model/Filters.cpp)

# Tests of the model on its own (native only)
if(NOT SYNTHKIT_WASM AND NOT SYNTHKIT_PLUGIN)
  add_executable(horn_tables_test tests/tables_test.cpp)
  target_compile_features(horn_tables_test PRIVATE cxx_std_20)
  add_test(NAME horn_tables COMMAND horn_tables_test "${CMAKE_CURRENT_SOURCE_DIR}")
  add_executable(horn_model_test tests/model_test.cpp src/model/Horn.cpp src/model/Filters.cpp)
  target_compile_features(horn_model_test PRIVATE cxx_std_20)
  add_test(NAME horn_model COMMAND horn_model_test "${CMAKE_CURRENT_SOURCE_DIR}")
  add_executable(horn_probe tools/probe.cpp src/model/Horn.cpp src/model/Filters.cpp)   # for tools/fit_range.py
  target_compile_features(horn_probe PRIVATE cxx_std_20)
  add_executable(horn_play tools/play.cpp src/model/Horn.cpp src/model/Filters.cpp)   # the model on its own
  target_compile_features(horn_play PRIVATE cxx_std_20)
endif()
