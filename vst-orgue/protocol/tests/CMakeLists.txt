# Copyright 2026 VST Orgue contributors
# License MIT (https://opensource.org/license/mit)

# Each test is a plain executable registered with CTest (see
# ../../tests/check.h).
function(gobridge_add_test name)
  add_executable(${name} ${name}.cpp)
  target_link_libraries(${name} PRIVATE GOBridge::Protocol ${ARGN})
  target_include_directories(${name} PRIVATE ../../tests)
  if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(${name} PRIVATE -Wall -Wextra)
  endif()
  add_test(NAME ${name} COMMAND ${name})
endfunction()

gobridge_add_test(GOBridgeTestFrameCodec)

find_package(Threads REQUIRED)
if(WIN32)
  gobridge_add_test(GOBridgeTestTransportWin Threads::Threads)
else()
  gobridge_add_test(GOBridgeTestTransport Threads::Threads)
endif()
