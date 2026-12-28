# Bridge protocol

The wire protocol between GrandOrgue and the VST Orgue plugin, as a small
C++20 static library with no dependencies other than the standard library
and the operating system API.

- `include/gobridge/GOBridgeProtocol.h`: constants, frame types and the check
  of allowed MIDI messages
- `include/gobridge/GOBridgeFrameCodec.h`: frame encoding and stream decoding
- `include/gobridge/GOBridgeTransport.h`: local connections, a Unix domain
  socket on POSIX systems and a named pipe on Windows, limited to the
  current user
- `include/gobridge/GOBridgeEndpoint.h`: the default endpoint name for a user
  and a GrandOrgue instance
- `tools/GOBridgeTestClient.cpp`: a command-line client that plays notes on
  GrandOrgue without a plugin host, for example
  `GOBridgeTestClient --channel 2 60-72 cc:102=64`

The frame format and the design are described in
[docs/VST-BRIDGE.md](../../docs/VST-BRIDGE.md).

## Building and testing

The library is built as a part of GrandOrgue and of the plugin. To run its
tests, build it alone:

```bash
cmake -S . -B build && cmake --build build && ctest --test-dir build
```

The tests are plain CTest executables (`../tests/check.h`), so they do not depend
on any test framework.

The parsers read data from other processes, so run the tests with
AddressSanitizer and UndefinedBehaviorSanitizer after changing them
(GCC or Clang): a read past the end of a frame does not make a test fail
otherwise.

```bash
cmake -S . -B build-asan -DGOBRIDGE_SANITIZE=ON -DCMAKE_BUILD_TYPE=Debug
cmake --build build-asan && ctest --test-dir build-asan
```

On Windows the transport is a named pipe whose DACL admits only the current
user. The Windows tests (`GOBridgeTestTransportWin`) also run under Wine 10
when built statically with MinGW (`-DCMAKE_EXE_LINKER_FLAGS=-static`). Wine
ignores `FILE_FLAG_FIRST_PIPE_INSTANCE`, so the listener also checks whether
the pipe name is already in use before it creates the first instance.

## Licence

MIT, see [LICENSE](../LICENSE), so programs under any licence can use the
protocol. This includes GPL programs, such as GrandOrgue.
