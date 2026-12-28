# Copyright 2026 VST Orgue contributors (see AUTHORS)
# License MIT (https://opensource.org/license/mit)

# The tests are plain executables registered with CTest (see
# ../../tests/check.h). The tests of the logic need neither the SDK nor a host.
function(vstorgue_add_test name)
  add_executable(${name} ${name}.cpp)
  target_include_directories(${name} PRIVATE ../../tests)
  target_link_libraries(${name} PRIVATE VSTOrgueLogic Threads::Threads)
  add_test(NAME ${name} COMMAND ${name})
endfunction()

find_package(Threads REQUIRED)

vstorgue_add_test(VSTOrgueTestEventRing)
vstorgue_add_test(VSTOrgueTestNoteMapper)
vstorgue_add_test(VSTOrgueTestSender)
target_sources(VSTOrgueTestSender PRIVATE VSTOrgueFakeServer.cpp)
vstorgue_add_test(VSTOrgueTestSettings)

# The processor driven as a host drives it, against the fake server
vstorgue_add_test(VSTOrgueTestProcessor)
target_sources(VSTOrgueTestProcessor PRIVATE
  VSTOrgueFakeServer.cpp
  ../src/VSTOrgueProcessor.cpp
  ../src/VSTOrgueStateStream.cpp
  ${VSTORGUE_VST3SDK_DIR}/public.sdk/source/common/memorystream.cpp)
target_link_libraries(VSTOrgueTestProcessor PRIVATE sdk sdk_hosting)

# Steinberg's validator loads the built plugin and runs the SDK conformance
# tests on it. It cannot run a Windows plugin from a Linux build.
if(NOT CMAKE_CROSSCOMPILING)
  get_target_property(VSTORGUE_PACKAGE_PATH VSTOrgue SMTG_PLUGIN_PACKAGE_PATH)
  set_target_properties(validator PROPERTIES EXCLUDE_FROM_ALL OFF)
  add_test(NAME VSTOrgueValidator
    COMMAND validator "${VSTORGUE_PACKAGE_PATH}")
endif()
