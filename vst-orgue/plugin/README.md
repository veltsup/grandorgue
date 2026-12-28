# VST Orgue plugin

The VST3 plugin's code. [../README.md](../README.md) tells how to install and
use the plugin.

## How it works

The audio thread converts note events and hands them to a sender thread
through a lock-free queue: it never waits, allocates or makes system calls.
The sender connects to GrandOrgue (retrying every second), sends each note
when its time plus the delay has come and drops notes while there is no
connection, so a reconnection never plays a burst of old notes. The plugin
chooses each note's channel, and GrandOrgue plays it unchanged. When
playback stops, the instance is deactivated or its channel or mode changes,
GrandOrgue releases the notes the instance holds, on all channels. Nothing is
sent during an offline export, because GrandOrgue plays in real time.

## Getting the sources

The VST3 SDK (MIT licence) is a submodule. Only four of its own submodules
are needed:

```bash
git submodule update --init vst-orgue/plugin/external/vst3sdk
git -C vst-orgue/plugin/external/vst3sdk submodule update --init base cmake pluginterfaces public.sdk
```

## Building and testing

To build only the plugin and run its tests (CMake 3.25 or later):

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build
```

The tests are unit tests of the logic, a test of the sender against a fake
GrandOrgue, tests that drive the processor and the controller as a host does,
on Windows a test of the plugin's window, and Steinberg's validator, which
loads the built plugin and runs the SDK conformance tests on it.

The plugin also builds as part of GrandOrgue with `-DGO_BUILD_VST_ORGUE=ON`,
and is then included in its packages. `build-scripts/for-container/build.sh` of
GrandOrgue does so in a container, for Linux and Windows.

### Windows with MinGW

The plugin cross-builds with MinGW-w64 (UCRT). The MinGW runtime is linked
statically, so the plugin needs only system DLLs. A cross-build cannot run
the post-build steps the SDK runs for Windows bundles, so it builds the
single-file `VST3/VSTOrgue.vst3` and copies it into the bundle layout in
`bundle/VSTOrgue.vst3`. The SDK's data exchange helper is left out, because
it needs `std::aligned_alloc`, which the MinGW C runtime lacks. The
validator is built as `bin/validator.exe` and runs under Wine.
