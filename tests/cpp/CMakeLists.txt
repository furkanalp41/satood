# Trick'siz model testleri (ADR-001). Kullanım: make test-cpp
cmake_minimum_required(VERSION 3.20)
project(satood_model_tests CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
add_compile_options(-Wall -Wextra -Werror)

find_package(GTest QUIET)
if(NOT GTest_FOUND)
  include(FetchContent)
  FetchContent_Declare(googletest URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz
                        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_MakeAvailable(googletest)  # defines GTest::gtest_main
endif()

set(MODELS ${CMAKE_CURRENT_SOURCE_DIR}/../../sim/models)
file(GLOB_RECURSE MODEL_SOURCES CONFIGURE_DEPENDS ${MODELS}/*/src/*.cpp)
add_library(satood_models STATIC ${MODEL_SOURCES})
target_include_directories(satood_models PUBLIC ${MODELS})

file(GLOB TEST_SOURCES CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/test_*.cc)
# The browser build's C interface, compiled natively so that CI (which has no Emscripten) still builds and
# exercises it (test_web_api.cc).
add_library(satood_web STATIC ${CMAKE_CURRENT_SOURCE_DIR}/../../web/src/satood_wasm.cc)
target_link_libraries(satood_web PUBLIC satood_models)

add_executable(model_tests ${TEST_SOURCES})
target_link_libraries(model_tests PRIVATE satood_models satood_web GTest::gtest_main)

# Trick-free reference run of the whole spacecraft (compared with the Trick log by sim_smoke_check.py).
add_executable(satood_run ${CMAKE_CURRENT_SOURCE_DIR}/tools/satood_run.cc)
target_link_libraries(satood_run PRIVATE satood_models)

include(GoogleTest)
enable_testing()
gtest_discover_tests(model_tests)
