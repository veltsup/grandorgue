# VST Orgue

A VST3 instrument plugin that plays GrandOrgue from a VST3 host, such as a
DAW or a notation program, without a virtual MIDI cable. Each plugin
instance sends the notes of its track to GrandOrgue's "VST Orgue" MIDI input
device over a local connection. The plugin outputs silence: the sound comes
from GrandOrgue.

The plugin needs the GrandOrgue of
[this fork](https://github.com/veltsup/grandorgue/releases), running on the same
computer. The [original GrandOrgue](https://github.com/GrandOrgue/grandorgue)
does not have the VST Orgue MIDI input.

This document is for users. The code is in two parts:

- [plugin/](plugin/README.md): the plugin
- [protocol/](protocol/README.md): the bridge protocol, which GrandOrgue and
  the plugin share

## Setting up

### Installing the plugin

The `.deb` and `.rpm` packages of this fork install the plugin into
`/usr/lib/vst3`, where hosts find it. On Windows, with the Linux `.tar.gz`
package, or for a plugin you have built, copy the whole `VSTOrgue.vst3` folder
(from `VST3` of the GrandOrgue installation, from `lib/vst3` of the `.tar.gz`
package, or from the build) to the VST3 folder of the system:

- Windows: `C:\Program Files\Common Files\VST3\`
- Linux: `~/.vst3/`
- macOS: `~/Library/Audio/Plug-Ins/VST3/` (not tested, and there are no
  packages for it)

The plugin needs no other files. Keep the folder structure: on Windows the
plugin is `VSTOrgue.vst3\Contents\x86_64-win\VSTOrgue.vst3`. A host can
also be told about another folder in its preferences.

### The input in GrandOrgue

GrandOrgue listens for plugins by default. When a host has the plugin loaded,
the log window shows `VST Orgue connected: "VST Orgue"` within a second or two.

If it does not, check Program Settings → MIDI Devices: **VST Orgue** must be
ticked both in the **MIDI ports** box and in the **MIDI input devices** list.
Untick it in the box to turn the input off. If **Auto add new devices** is
off, the device must be ticked in the list by hand. GrandOrgue also needs a
working audio output: it opens the MIDI devices only after the audio output.

Without a MIDI keyboard GrandOrgue opens its settings at startup, because it
finds no active MIDI input device. Untick **Check on startup** on the same page
to prevent that.

The plugin plays a manual like any MIDI device: the manual must receive
notes on the channel the plugin sends, from "Any device" or from VST Orgue
(right-click the manual, or Program Settings → Initial MIDI). The stops
must be drawn as for playing from a keyboard.

### Using it in a host

1. Restart the host after installing the plugin, so that it finds it.
2. Choose **VST Orgue** as the instrument plugin of a track or staff. On
   Windows the plugin has a window.
3. Choose the MIDI channel in the window, and map that channel to a manual
   in GrandOrgue. The window also shows whether the plugin is connected to
   GrandOrgue.

The channel is **From host** by default: each note keeps the channel the
host gives it. The item shows that channel, for example "From host
(now 1)", after the first note. A fixed channel 1-16 overrides it.

To send the staves of an organ score to different manuals and the pedal,
make each of them a separate instrument, each with its own VST Orgue and a
fixed channel: a notation program typically gives one sound to an
instrument, and so all staves of one instrument reach GrandOrgue on the
same channel.
In a DAW that passes its tracks' MIDI channels on, one instance with From
host can play several manuals.

The window is on Windows only, and has only the status and the channel.
The other parameters, such as the mode, can be set in hosts that show a
generic parameter list, such as Reaper. On Linux and macOS, hosts without
one cannot set them yet, so every instance plays on the host's channel in
play mode.

The plugin connects to GrandOrgue's default instance; GrandOrgue started
with `--instance` is not supported yet.

If nothing sounds on playback, check in this order: the
`VST Orgue connected` line in GrandOrgue's log; the incoming notes with
the "Log MIDI events" menu item; the manual's MIDI channel; the stops.

## Parameters

| Parameter | Values | Meaning |
|---|---|---|
| MIDI channel | From host, 1-16 | the channel of the notes sent: the host's (default) or a fixed one |
| Mode | Play, Control | Control: the swell pedal notes set the swell pedals |
| Swell pedal lowest note | C-1 .. G9 | the first note of the swell pedal range (default C1) |
| Swell pedals | 0-6 | the number of swell pedal notes (default 2) |
| First swell pedal CC | 0-119 | pedal *n* sends CC *first* + *n* - 1 (default 102) |
| Delay | 0-500 ms | sends each note later, to line up with the host's own audio |
| GrandOrgue connection | read-only | Not connected, Connected, Version mismatch, Refused |

In control mode a note in the swell pedal range sends its velocity, set by
the dynamics in the score, as the pedal's position; releasing the note
leaves the pedal where it is. Other notes pass as in play mode, for
pistons and the sequencer.

## Licence

The plugin and the protocol are under the MIT licence, see
[LICENSE](LICENSE). It allows using the code also in GPL programs, such as
GrandOrgue. The plugin contains parts of the VST3 SDK by Steinberg
Media Technologies GmbH, which is also under the MIT licence.
