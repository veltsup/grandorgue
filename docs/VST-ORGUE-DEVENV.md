# VST Orgue: building and code layout

[VST-BRIDGE.md](VST-BRIDGE.md) describes how the bridge works, and
[ARCHITECTURE.md](ARCHITECTURE.md) the structure of GrandOrgue. This document
tells how to build VST Orgue and how its code is divided.

## Setting up and building

The build runs in a container, so the host needs only git and podman or
docker. The commands are in
[Building in a container](../BUILD.md#building-in-a-container) of `BUILD.md`:
one fetches the submodules, and one per system builds GrandOrgue and the
plugin. The first build also makes the container image.

To build only the plugin or only the protocol library, and to run their tests,
see [vst-orgue/plugin/README.md](../vst-orgue/plugin/README.md#building-and-testing) and
[vst-orgue/protocol/README.md](../vst-orgue/protocol/README.md#building-and-testing).
The tests of GrandOrgue's side are part of
[GrandOrgue's own tests](../src/tests/README.md).

## Units

| Unit | Directory | Depends on |
|---|---|---|
| Bridge protocol | `vst-orgue/protocol/` | the C++ standard library and the operating system API |
| VST Orgue plugin | `vst-orgue/plugin/` | the bridge protocol, the VST3 SDK |
| GrandOrgue's side | `src/grandorgue/midi/bridge/`, `GOMidiBridge*` in `src/grandorgue/midi/ports/` | the bridge protocol, GrandOrgue |

The protocol library is the only code both sides share. The protocol and the
plugin have their own version, changelog and tests, and can be built alone to
run the tests. They share the licence and the test helper `vst-orgue/tests/`.
GrandOrgue always includes the protocol library, but the plugin is built with
it only when `GO_BUILD_VST_ORGUE` is on.

The protocol and the plugin are under the MIT licence, and GrandOrgue's side is
under GrandOrgue's GPL. Do not copy GrandOrgue code into the first two.
