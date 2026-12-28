# Copyright 2026 VST Orgue contributors (see AUTHORS)
# License MIT (https://opensource.org/license/mit)

# VST Orgue: a VST3 instrument that sends the notes of its host (a DAW or a
# notation program) to GrandOrgue over the bridge protocol. It builds as
# a part of GrandOrgue (GO_BUILD_VST_ORGUE=ON), and alone
# (cmake -S vst-orgue/plugin) for its tests.

cmake_minimum_required(VERSION 3.25)

file(READ "${CMAKE_CURRENT_SOURCE_DIR}/version.txt" VSTORGUE_VERSION)
string(STRIP "${VSTORGUE_VERSION}" VSTORGUE_VERSION)
project(VSTOrgue VERSION ${VSTORGUE_VERSION} LANGUAGES C CXX)

option(VSTORGUE_BUILD_TESTS "Build the plugin tests" ${PROJECT_IS_TOP_LEVEL})
set(VSTORGUE_VST3SDK_DIR "${CMAKE_CURRENT_SOURCE_DIR}/external/vst3sdk"
  CACHE PATH "VST3 SDK source tree")

include(cmake/VSTOrgueDependencies.cmake)

# Pure logic without SDK types: a library of its own, so that its tests do
# not need the SDK
add_library(VSTOrgueLogic STATIC
  src/VSTOrgueNoteMapper.cpp
  src/VSTOrgueSender.cpp
  src/VSTOrgueSettings.cpp
)
target_include_directories(VSTOrgueLogic PUBLIC src)
find_package(Threads REQUIRED)
target_link_libraries(VSTOrgueLogic PUBLIC GOBridge::Protocol Threads::Threads)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  target_compile_options(VSTOrgueLogic PRIVATE -Wall -Wextra)
endif()
target_compile_features(VSTOrgueLogic PUBLIC cxx_std_20)
set_target_properties(VSTOrgueLogic PROPERTIES POSITION_INDEPENDENT_CODE ON)

# The plugin's window is native: VSTGUI does not build with MinGW. Other
# platforms have no window yet; hosts show a generic one there.
if(WIN32)
  set(VSTORGUE_EDITOR_SOURCE src/VSTOrgueEditorWin.cpp)
  set(VSTORGUE_EDITOR_LIBRARIES gdi32 user32)
else()
  set(VSTORGUE_EDITOR_SOURCE src/VSTOrgueEditorNone.cpp)
  set(VSTORGUE_EDITOR_LIBRARIES)
endif()

smtg_add_vst3plugin(VSTOrgue
  src/VSTOrgueController.cpp
  ${VSTORGUE_EDITOR_SOURCE}
  src/VSTOrgueEntry.cpp
  src/VSTOrgueProcessor.cpp
  src/VSTOrgueStateStream.cpp
)
target_link_libraries(VSTOrgue PRIVATE
  VSTOrgueLogic sdk ${VSTORGUE_EDITOR_LIBRARIES})
target_compile_features(VSTOrgue PRIVATE cxx_std_20)
target_compile_definitions(VSTOrgue PRIVATE
  VSTORGUE_VERSION="${PROJECT_VERSION}")
if(MINGW)
  # hosts do not ship the MinGW runtime DLLs: link them into the plugin.
  # GrandOrgue compiles with debug symbols, which a release does not need (-s).
  target_link_options(VSTOrgue PRIVATE -static $<$<CONFIG:Release>:-s>)
endif()
if(WIN32 AND NOT SMTG_CREATE_BUNDLE_FOR_WINDOWS)
  # A cross-build makes the single-file plugin (see VSTOrgueDependencies);
  # it also gets the bundle layout, which hosts and the validator prefer
  set(VSTORGUE_BUNDLE_DIR "${CMAKE_BINARY_DIR}/bundle/VSTOrgue.vst3")
  add_custom_command(TARGET VSTOrgue POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:VSTOrgue>"
      "${VSTORGUE_BUNDLE_DIR}/Contents/x86_64-win/VSTOrgue.vst3")
endif()

# The bundle goes into the packages of GrandOrgue. On Linux that is the system
# VST3 folder; on Windows the user copies it from the installation to the
# VST3 folder, which is outside of the installation.
if(VSTORGUE_BUNDLE_DIR)
  set(VSTORGUE_INSTALLED_BUNDLE "${VSTORGUE_BUNDLE_DIR}")
else()
  # the SDK made the bundle
  get_target_property(
    VSTORGUE_INSTALLED_BUNDLE VSTOrgue SMTG_PLUGIN_PACKAGE_PATH)
endif()
if(WIN32)
  set(VSTORGUE_INSTALL_DIR "VST3")
else()
  set(VSTORGUE_INSTALL_DIR "lib/vst3")
endif()
if(NOT APPLE)
  install(DIRECTORY "${VSTORGUE_INSTALLED_BUNDLE}"
    DESTINATION "${VSTORGUE_INSTALL_DIR}" USE_SOURCE_PERMISSIONS)
  # the MIT licences of the plugin and the SDK require their notices in copies
  set(VSTORGUE_RESOURCES_DIR
    "${VSTORGUE_INSTALL_DIR}/VSTOrgue.vst3/Contents/Resources")
  install(FILES ../LICENSE ../AUTHORS
    DESTINATION "${VSTORGUE_RESOURCES_DIR}")
  install(FILES "${VSTORGUE_VST3SDK_DIR}/LICENSE.txt"
    DESTINATION "${VSTORGUE_RESOURCES_DIR}" RENAME LICENSE-VST3-SDK.txt)
endif()

if(VSTORGUE_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
