# VST Orgue bridge: architecture

The bridge plays GrandOrgue from a VST3 host, such as a DAW or a notation
program, without a virtual MIDI cable. It exists only in this fork: the
[original GrandOrgue](https://github.com/GrandOrgue/grandorgue) has no bridge,
so the plugin cannot connect to it. This document describes how the parts
work together and why. Related documents:

- [vst-orgue/README.md](../vst-orgue/README.md): installing and using the
  plugin, its parameters
- [vst-orgue/protocol/README.md](../vst-orgue/protocol/README.md): the
  protocol library, its tests and the command-line test client
- [VST-ORGUE-DEVENV.md](VST-ORGUE-DEVENV.md): building and code layout
- [ARCHITECTURE.md](ARCHITECTURE.md): the structure of GrandOrgue

Classes and constants are documented in their header files, which are the
reference for details.

## Overview

A thin plugin in the host forwards notes over a local connection to a running
GrandOrgue. The plugin outputs silence: the sound comes from GrandOrgue's own
audio device.

```
Host process                                 GrandOrgue process
┌──────────────────────────────────┐         ┌──────────────────────────────────┐
│ VSTOrgueProcessor (audio thread) │         │ GOBridgeServer (server thread)   │
│   VSTOrgueNoteMapper: note→MIDI  │         │   GOBridgeConnection, one per    │
│   VSTOrgueEventRing (lock-free)  │         │   plugin instance                │
│        ▼                         │ bridge  │        ▼                         │
│ VSTOrgueSender (sender thread) ──┼─────────┼► GOMidiBridgeInPort              │
│                                  │protocol │   device "VST Orgue"             │
│ VSTOrgueController, editor       │         │        ▼                         │
│   parameters, window             │         │ GOMidiInPort::Receive            │
└──────────────────────────────────┘         │   → main thread, as for any      │
                                             │     MIDI device                  │
                                             └──────────────────────────────────┘
```

GrandOrgue's sound engine, organ model and MIDI processing are unchanged. The
bridge is one more MIDI port type, and the rest of the program sees an
ordinary MIDI input device.

## Design decisions

| Decision | Reason |
|---|---|
| The bridge is a MIDI input port (`GOMidiInPort`). | Device settings, channel shift, MIDI learning and Initial MIDI work as they are. |
| All instances share one device and are told apart by MIDI channel. | GrandOrgue identifies a source by device and channel, and its device list does not follow connections. |
| The plugin chooses the channel of each message, and the bridge delivers it unchanged. | The mapping is made in one place, where the host's own channel is known. |
| The plugin does the conversions, such as velocity to a swell pedal position. | GrandOrgue's swell pedals do not accept notes, and its MIDI processing need not change. |
| The device name does not contain "GrandOrgue". | `GOMidiPort::IsToUse` skips such devices, so that GrandOrgue does not listen to itself. |
| Local IPC instead of TCP. | No network exposure or firewall prompts, and the operating system limits access to the user. |
| Only notes, polyphonic aftertouch and control changes are accepted. | A client cannot send SysEx or program changes. |
| One server thread serves all connections. | `GOMidiInPort::Receive` is not thread-safe. |
| The audio thread of the host never waits. | Events go through a lock-free ring to a sender thread, and are dropped while there is no connection. |
| The bridge is on by default. | The plugin works without setting anything up. Only the same user can connect, and the input can be turned off in the MIDI settings. |

## Protocol

The transport is a Unix domain socket or, on Windows, a named pipe. The
endpoint name depends on the user and on GrandOrgue's `--instance` name, see
`GOBridgeEndpoint.h`. The limits and the numeric values are in
`GOBridgeProtocol.h`.

### Frames

All integers are little-endian. Every frame has a 4-byte header:

| Bytes | Field |
|---|---|
| 0 | frame type |
| 1 | reserved, 0 |
| 2–3 | payload length |

| Frame | Direction | Payload | Purpose |
|---|---|---|---|
| `HELLO` | plugin → GrandOrgue | magic (4), version (2), reserved (1), mode (1), instance name (32, UTF-8, NUL-padded) | the first frame |
| `WELCOME` | GrandOrgue → plugin | version (2), result (1), reserved (1), server name (32) | the answer: accepted or the reason for refusing |
| `MIDI` | plugin → GrandOrgue | message length (1), message (3) | one MIDI message |
| `RESET` | plugin → GrandOrgue | – | release the notes the instance holds |
| `STATUS` | GrandOrgue → plugin | – | reserved, not used |

For example, middle C with velocity 100 on channel 2 is
`03 00 04 00 | 03 91 3C 64`.

### Versioning

The version is compared in the handshake and must be equal on both sides. It
is incremented only for incompatible changes. The release versions of the
plugin and GrandOrgue do not matter.

### Errors

| Situation | Result |
|---|---|
| broken frame, or `HELLO`/`WELCOME` after the handshake | the connection is closed |
| invalid `HELLO`, wrong version or too many connections | `WELCOME` with the reason, then the connection is closed |
| no `HELLO` before the handshake timeout | the connection is closed |
| a MIDI message that is not allowed | the message is dropped, the connection stays |

## Runtime behaviour

- **Connecting.** The sender thread runs while the plugin is active, not while
  the host only scans plugins. It retries until GrandOrgue answers, so the two
  programs can be started in any order.
- **Listening.** GrandOrgue opens its MIDI devices only after its audio output
  has opened, so without a working audio device it does not listen.
- **Held notes.** GrandOrgue remembers the notes each connection holds, on
  each channel, and releases them with Note Off on `RESET` or when the
  connection ends. All Notes Off is not used, because it would also silence
  other instances on the same channel.
- **Reopening MIDI.** `GOMidiBridgeInPort::Open` keeps a running server, so
  connections survive when GrandOrgue only reapplies its MIDI settings.
- **Order.** In each cycle the server serves the control mode instances first,
  so that swell and registration changes usually precede the notes of the same
  moment. This is not guaranteed between separate connections.
- **Timing.** Events are sent with the time of their block plus the *Delay*
  parameter. Without a delay the timing follows the host's audio blocks; a
  delay of at least one block restores the timing inside the block. The delay
  can also hold the organ back to match the host's audio. An organ that is
  late cannot be corrected.
- **Audio export.** Nothing is sent during an offline export, because
  GrandOrgue plays in real time.

## Security

- No network port is opened, and remote pipe clients are rejected.
- Only the same user can connect: the pipe's access list and, on POSIX, the
  permissions of the socket and its directory and the peer's user id are
  checked.
- GrandOrgue does not start listening if the endpoint name is already in use,
  for example by another running GrandOrgue. It logs a warning.
- The parser accepts only small, fixed-form frames, and the number of
  connections and the handshake time are limited.
- A client can do what a MIDI device can: play notes and move controls. If
  the user has assigned a note or CC to another function, the bridge can
  trigger that too.

## Limitations

- The organ is not in the host's mixer or audio export, and its timing is not
  sample-accurate. This would need audio transfer over the bridge.
- The plugin connects only to the default instance of GrandOrgue.
- The plugin has a window only on Windows. The bridge and the plugin have code
  for macOS, but have not been tested there.
- The plugin does not verify which program answers at the endpoint.
- A host in a sandbox, such as Flatpak or Snap, may not reach the socket.
