# Copyright 2026 VST Orgue contributors
# License MIT (https://opensource.org/license/mit)

# Bridge protocol library shared by GrandOrgue (server) and the VST Orgue
# plugin (client). It builds as a subdirectory of either user, and alone
# (cmake -S vst-orgue/protocol) for its tests and tools.
# It depends only on the C++ standard library and the operating system API.

cmake_minimum_required(VERSION 3.21)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/version.txt" GOBRIDGE_VERSION)
string(STRIP "${GOBRIDGE_VERSION}" GOBRIDGE_VERSION)
project(GOBridgeProtocol VERSION ${GOBRIDGE_VERSION} LANGUAGES CXX)

option(GOBRIDGE_BUILD_TESTS "Build the bridge protocol tests" ${PROJECT_IS_TOP_LEVEL})
option(GOBRIDGE_BUILD_TOOLS "Build GOBridgeTestClient" ${PROJECT_IS_TOP_LEVEL})
# The parsers read data from other processes: run the tests with this on
# to catch out of bounds reads, which a passing test does not show
option(GOBRIDGE_SANITIZE
  "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
if(GOBRIDGE_SANITIZE)
  if(NOT PROJECT_IS_TOP_LEVEL)
    message(FATAL_ERROR "GOBRIDGE_SANITIZE is only for building the protocol alone")
  endif()
  add_compile_options(
    -fsanitize=address,undefined -fno-sanitize-recover=all
    -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

add_library(GOBridgeProtocol STATIC
  src/GOBridgeProtocol.cpp
  src/GOBridgeFrameCodec.cpp
  src/GOBridgeEndpoint.cpp
  $<IF:$<PLATFORM_ID:Windows>,src/GOBridgeTransportWin.cpp,src/GOBridgeTransportPosix.cpp>
)
add_library(GOBridge::Protocol ALIAS GOBridgeProtocol)
target_include_directories(GOBridgeProtocol PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_compile_features(GOBridgeProtocol PUBLIC cxx_std_20)
# Linked into the plugin's shared library
set_target_properties(GOBridgeProtocol PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(GOBridgeProtocol PRIVATE -Wall -Wextra)
endif()

if(WIN32)
  target_link_libraries(GOBridgeProtocol PRIVATE advapi32)
endif()

if(GOBRIDGE_BUILD_TOOLS)
  add_executable(GOBridgeTestClient tools/GOBridgeTestClient.cpp)
  target_link_libraries(GOBridgeTestClient PRIVATE GOBridge::Protocol)
endif()

if(GOBRIDGE_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
