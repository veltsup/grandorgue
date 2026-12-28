# Copyright 2026 VST Orgue contributors (see AUTHORS)
# License MIT (https://opensource.org/license/mit)

# Adds the two dependencies of the plugin.

# 1. The bridge protocol. GrandOrgue has already added it when the plugin is
# built as a part of GrandOrgue.
if(NOT TARGET GOBridge::Protocol)
  add_subdirectory(
    "${CMAKE_CURRENT_SOURCE_DIR}/../protocol"
    "${CMAKE_CURRENT_BINARY_DIR}/protocol"
    EXCLUDE_FROM_ALL)
endif()

# 2. The VST3 SDK, only the parts the plugin needs
if(NOT EXISTS "${VSTORGUE_VST3SDK_DIR}/pluginterfaces/vst/ivstaudioprocessor.h")
  message(FATAL_ERROR
    "VST3 SDK not found in ${VSTORGUE_VST3SDK_DIR}. Run: git submodule update "
    "--init vst-orgue/plugin/external/vst3sdk, then in that directory: "
    "git submodule update --init base cmake pluginterfaces public.sdk")
endif()
set(SMTG_ENABLE_VSTGUI_SUPPORT OFF CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VST3_PLUGIN_EXAMPLES OFF CACHE BOOL "" FORCE)
set(SMTG_ENABLE_VST3_HOSTING_EXAMPLES OFF CACHE BOOL "" FORCE)
# never link the plugin into the user's VST3 folder during a build
set(SMTG_CREATE_PLUGIN_LINK OFF CACHE BOOL "" FORCE)
# the validator runs as a CTest step instead
set(SMTG_RUN_VST_VALIDATOR OFF CACHE BOOL "" FORCE)
# A cross-build cannot run what the SDK runs after building a Windows
# bundle: the moduleinfo tool built for Windows, and attrib to set the
# bundle's folder icon. It builds the single-file VSTOrgue.vst3 instead,
# which hosts load as well; packaging can put it into the bundle layout.
if(CMAKE_CROSSCOMPILING AND NOT CMAKE_HOST_WIN32)
  set(SMTG_CREATE_MODULE_INFO OFF CACHE BOOL "" FORCE)
  set(SMTG_CREATE_BUNDLE_FOR_WINDOWS OFF CACHE BOOL "" FORCE)
endif()
set(vst3sdk_SOURCE_DIR "${VSTORGUE_VST3SDK_DIR}")
add_subdirectory(
  "${VSTORGUE_VST3SDK_DIR}" "${CMAKE_CURRENT_BINARY_DIR}/vst3sdk" EXCLUDE_FROM_ALL)
smtg_enable_vst3_sdk()

# The SDK's data exchange helper calls std::aligned_alloc, which the MinGW C
# runtime does not have. The plugin does not use data exchange, so the
# helper is left out instead of patching the SDK.
if(MINGW)
  get_target_property(VSTORGUE_SDK_SOURCES sdk SOURCES)
  list(FILTER VSTORGUE_SDK_SOURCES EXCLUDE REGEX "/dataexchange\\.cpp$")
  set_property(TARGET sdk PROPERTY SOURCES ${VSTORGUE_SDK_SOURCES})
  # the validator's entry point is wmain, which MinGW links only with this
  target_compile_options(validator PRIVATE -municode)
  target_link_options(validator PRIVATE -municode -static)
endif()
