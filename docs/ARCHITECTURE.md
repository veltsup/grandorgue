# GrandOrgue: architecture, interfaces and modules

This document describes the structure of GrandOrgue in this fork, which adds
VST Orgue to the [original project](https://github.com/GrandOrgue/grandorgue).
Only the parts named VST Orgue or bridge, `vst-orgue/` and the container build
are specific to the fork; the rest describes the original program.

Paths are relative to `src/grandorgue/`, except when they start with `src/`,
`cmake/`, `build-scripts/` or `vst-orgue/`. Points that have not been verified by running or from the
code are marked *[inferred]*.

Related documents:

- [BUILD.md](../BUILD.md): building, also in a container
- [src/tests/README.md](../src/tests/README.md): the tests
- [VST-BRIDGE.md](VST-BRIDGE.md): the VST Orgue bridge
- [VST-ORGUE-DEVENV.md](VST-ORGUE-DEVENV.md): building and code layout of
  VST Orgue

## Contents

1. [Summary](#1-summary)
2. [Layers and build targets](#2-layers-and-build-targets)
3. [Modules and their responsibilities](#3-modules-and-their-responsibilities)
4. [Runtime structure](#4-runtime-structure)
5. [Sound engine and threads](#5-sound-engine-and-threads)
6. [MIDI path](#6-midi-path)
7. [User interface and model](#7-user-interface-and-model)
8. [Internal interfaces](#8-internal-interfaces)
9. [External interfaces](#9-external-interfaces)
10. [Module dependencies](#10-module-dependencies)
11. [Risks and security](#11-risks-and-security)

---

## 1. Summary

GrandOrgue is a sample-based organ simulator. It is written in C++20, and the
user interface is built with wxWidgets. The program loads the organ definition (ODF) and
the samples (WAV/WavPack), draws the console panels and plays sound
in real time on many threads. Sound goes out through PortAudio, RtAudio or
JACK, and MIDI goes through RtMidi. The VST Orgue plugin sends its notes over a
local connection.

Key design decisions:

- **The programs share a common core.** The `GrandOrgue` program contains only
  `gui/GOGuiApp.cpp`; everything else is in the static library `golib`. The same
  library is also used by the performance test and the unit tests.
- **`src/core` is an independent utility library.** It is the shared library
  `GrandOrgueCore`, which does not include a single `src/grandorgue` header.
- **A loaded organ is one object.** `GOOrganController` *inherits* the classes
  `GOOrganModel` (the organ structure) and `GOEventDistributor` (event distribution).
  Neither is a member of it.
- **Registries connect the objects to each other.** Model objects register themselves
  by role in their constructor (MIDI handler, saveable, cache object,
  lifecycle listener…) in the class `GOEventHandlerList`. Loading and saving
  go through these lists.
- **The sound engine is a pull-based task network.** The audio device callback
  requests an output buffer, and the request lazily pulls the prerequisite tasks: audio groups,
  windchests and samplers. Worker threads compute the next period in advance
  between callbacks.
- **All MIDI is handled in the GUI thread.** A MIDI port's thread wraps the message
  in a wx event (`AddPendingEvent`). The model is changed only in the main thread.

## 2. Layers and build targets

### 2.1 Layers (actual structure)

```
┌───────────────────────────────────────────────────────────────────────┐
│ Programs                                                              │
│  GrandOrgue (gui/GOGuiApp.cpp)  GrandOrguePerfTest  GOTestExe         │
│  GrandOrgueTool (GrandOrgueCore only)                                 │
├───────────────────────────────────────────────────────────────────────┤
│ golib (STATIC) = src/grandorgue/**                                    │
│  Presentation: gui/  help/                                            │
│  Application:  GOOrganController, combinations/, control/, midi/,     │
│                GOMetronome, GOAudioRecorder, updater/                 │
│  Model:        model/ (+pipe-config, registry), temperaments/,        │
│                modification/                                          │
│  Persistence:  loader/ (+cache), config/, yaml/                       │
│  Sound:        sound/** , scheduler/                                  │
├───────────────────────────────────────────────────────────────────────┤
│ GrandOrgueCore (SHARED) = src/core: INI config, archive (.orgue),     │
│   files, settings, threading, GOWave/GOWavPack, GOMemoryPool, SHA1,   │
│   GOSaveableObject/GOEventHandler interfaces                          │
│ GrandOrgueImages (SHARED): images embedded in the code (src/images)   │
│ GOBridgeProtocol (STATIC) = vst-orgue/protocol, shared with the       │
│   VST Orgue plugin (vst-orgue/plugin), which runs in the VST3 host    │
├───────────────────────────────────────────────────────────────────────┤
│ Third-party libraries                                                 │
│  From submodules: RtAudio, RtMidi, PortAudio, zita-convolver,         │
│                   cpptrace (+libdwarf-lite), VST3 SDK (plugin only)   │
│  From the system: wxWidgets, JACK, FFTW3f, WavPack, zlib, yaml-cpp,   │
│                   libcurl, ALSA/udev (Linux)                          │
└───────────────────────────────────────────────────────────────────────┘
```

### 2.2 CMake targets

| Target | Type | Content / purpose | Links |
|---|---|---|---|
| `GrandOrgueCore` | shared library (`cmake/BuildLibrary.cmake`) | `src/core` | wxWidgets base, WavPack, zlib, cpptrace |
| `GrandOrgueImages` | shared library | images as C arrays (`src/images`, `cmake/ConvertImages.cmake`) | wxWidgets |
| `golib` | static library | all of `src/grandorgue` except `GOGuiApp.cpp`, plus `zita-convolver.cc` | Images, Core, wx, yaml-cpp, RtAudio/RtMidi, PortAudio, FFTW, curl, JACK, `GOBridge::Protocol` |
| `GrandOrgue` | program | `gui/GOGuiApp.cpp` | `golib` |
| `GrandOrgueTool` | console program | creation of `.orgue` packages (`src/tools/GOTool.cpp`) | `GrandOrgueCore` only |
| `GrandOrguePerfTest` | console program | performance test of the playback engine (`src/tools/GOPerfTest.cpp`) | `golib` |
| `GOBridgeProtocol` | static library | `vst-orgue/protocol/`, shared with the VST Orgue plugin | – |
| `VSTOrgue` | VST3 plugin | `vst-orgue/plugin/`; built only with `GO_BUILD_VST_ORGUE=ON` | `GOBridge::Protocol`, VST3 SDK; nothing of GrandOrgue |
| `GOTestExe` | test program | `GOTestLib` (framework) + `GOTests` (tests) | `golib` |
| `imageconverter` | build-time tool | image → C array (`src/build`) | – |
| `RtAudio`, `RtMidi`, `PortAudio` | static libraries | `src/rt`, `src/portaudio` compile the submodule sources | – |

The tests are run with ctest as two suites (`src/tests/CMakeLists.txt`):
`GOTestFunctional` (`--no-perf`) and `GOTestPerf` (`--perf-only`). `GOTestExe`
can select tests with a regex, see `src/tests/README.md`.

The build options are described at the start of the root `CMakeLists.txt` and
in the `option()` calls of it and of `src/`.

## 3. Modules and their responsibilities

### 3.1 `src/core` – GrandOrgueCore

| Directory / file | Responsibility | Key classes |
|---|---|---|
| `config/` | reading and writing INI-format ODF, CMB and settings files | `GOConfigFileReader` (UTF-8/BOM or ISO-8859-1, gzip is detected), `GOConfigReaderDB` (keys "group/key", reporting of unused keys), `GOConfigReader` (typed and range-checked values), `GOConfigWriter`, `GOConfigFileWriter` |
| `archive/` | `.orgue` organ packages (ZIP) | `GOArchiveManager`, `GOArchiveReader`, `GOArchiveIndex` (`.idx` cache), `GOArchiveCreator`, `GOArchiveWriter`, `GOArchiveEntryFile` |
| `files/` | file abstraction | `GOOpenedFile` (interface), `GOStandardFile`, `GOInvalidFile`, `GOStdFileName` |
| `settings/` | typed settings | `GOSetting*`, `GOSettingStore` |
| `threading/` | threads and synchronisation | `GOThread`, `GOMutex` (stop-aware timed_mutex), `GOMutexLocker`, `GOCondition`, `GOVersioned<T>` (seqlock) |
| root | general utility classes | `GOWave`, `GOWavPack`, `GOWavPackWriter`, `GOMemoryPool` (sample memory and cache mmap), `GOHash`/`contrib/sha1`, `GOCompress` (gzip), `GOOrgan`/`GOOrganList`, `GOSaveableObject`, `GOEventHandler`, `GOTimer`, `GOCrashHandler`, `GOStdPath`, `GOInterfaceProxy` |

### 3.2 `src/grandorgue` – the application

| Directory | Responsibility | Key classes |
|---|---|---|
| root files | root of the loaded organ and helper objects | `GOOrganController` (inherits `GOOrganModel`, `GOEventDistributor`, `GOModificationProxy`), `GOVirtualCouplerController`, `GOMetronome`, `GOAudioRecorder`, `GOEvent` (custom wx events), `go_ids.h` |
| `model/` | organ structure | `GOOrganModel` (owns everything created from the ODF), `GOManual`, `GOStop`, `GORank`, `GOPipe` → `GOSoundingPipe`/`GOReferencePipe`/`GODummyPipe`, `GOWindchest`, `GOEnclosure`, `GOTremulant`, `GOCoupler`, `GOSwitch`, `GODrawstop` (logic functions AND/OR/NOT), `GOEventHandlerList` |
| `model/pipe-config/` | tree of voicing values (ODF defaults + CMB changes) | `GOPipeConfig`, `GOPipeConfigNode`, `GOPipeConfigTreeNode`, `GOPipeConfigListener`, `GOPipeUpdateCallback` |
| `model/registry/` | registries | `GORegistryBase`, `GOFreezableRegistry` (locked after loading), `GODynamicRegistry` |
| `control/` | control elements and event distribution | `GOControl`, `GOButtonControl`, `GOPushbuttonControl`, `GOPistonControl`, `GOLabelControl`, `GOElementCreator`, `GOEventDistributor`, `GOControlChangedHandler` |
| `combinations/` | combinations and the setter | `GOSetter` (setter, general banks, crescendo, combination files), `GODivisionalSetter`, `model/GOCombination` + `GOGeneralCombination`/`GODivisionalCombination`, `GOCombinationDefinition`, `control/GOCombinationController` |
| `modification/` | propagation of the "modified" state | `GOModificationListener`, `GOModificationProxy` |
| `temperaments/` | temperaments | `GOTemperament`, `GOTemperamentCent`, `GOTemperamentUser`, `GOTemperamentList` (the built-in temperaments are in the code) |
| `loader/` | control of loading | `GOOrganReader` (ODF + CMB), `GOFileStore` (directory or attached packages), `GOLoaderFilename`, `GOLoadThread`/`GOLoadWorker` (parallel sample loading), `GOObjectDistributor`, `GOProgressMonitor` |
| `loader/cache/` | sample cache | `GOCache`, `GOCacheWriter`, `GOCacheCleaner` |
| `config/` | application settings and device settings | `GOConfig`, `GORegisteredOrgan`, `GOAudioDeviceConfig`/`GODeviceNamePattern`, `GOMidiDeviceConfig(List)`, `GOPortsConfig`, `GOPortFactory` |
| `yaml/` | YAML export and import | `GOSaveableToYaml`, `GOYamlModel::In/Out`, `go-wx-yaml` |
| `updater/` | check for a new version (GitHub, libcurl) | `GOUpdateChecker`, `settings.h` |
| `midi/` | MIDI hub, recording and playback | `GOMidiSystem`, `GOMidiListener`, `GOMidiMap`, `GOMidiMerger`, `GOMidiOutputMerger`, `GOMidiRecorder`, `GOMidiPlayer` |
| `midi/ports/` | MIDI devices | `GOMidiPort`, `GOMidiInPort`/`GOMidiOutPort`, `GOMidiRtInPort`/`GOMidiRtOutPort`, `GOMidiRtPortFactory`, `GOMidiBridgeInPort`, `GOMidiBridgePortFactory` |
| `midi/bridge/` | server of the VST Orgue bridge | `GOBridgeServer`, `GOBridgeConnection` |
| `midi/events/` | events and patterns | `GOMidiEvent` (`FromMidi`/`ToMidi`), `GOMidiWxEvent`, `GOMidiCallback`, `GOMidiReceiverEventPattern`, `GOMidiSenderEventPattern`, `GORodgers` |
| `midi/elements/` | MIDI settings of an object | `GOMidiReceiver` (matching, debounce, element identifier protocol), `GOMidiSender`, `GOMidiShortcutReceiver`, `GOMidiSendProxy` |
| `midi/objects/` | base classes of MIDI-capable model objects | `GOMidiObject` → `GOMidiPlayingObject` → `GOMidiSendingObject` → `GOMidiReceivingSendingObject` → `…WithShortcut`/`…WithDivision` |
| `midi/files/` | SMF files | `GOMidiFileReader` |
| `gui/` | application and document | `GOGuiApp` (wxApp), `GOGuiOrgan` (document), `GOGuiImageCache`, `GOGuiLog` |
| `gui/frames/` | windows | `GOAppWindow` (main window, menus, toolbar), `GOStopsWindow`, `GOLogWindow`, `GOMainWindowData` |
| `gui/document-base/` | document and view registry | `GODocumentBase`, `GODocumentView` |
| `gui/panels/` | console panels | `GOGUIPanel`, `GOGUIControl` + `GOGUIButton`/`GOGUIManual`/`GOGUIEnclosure`/`GOGUILabel`/…, `GOGUILayoutEngine`, `GOGUIHW1DisplayMetrics`, `GOGUIPanelCreator` (9 built-in panels), `GOGUIPanelView`, `GOGUIPanelWidget` |
| `gui/dialogs/` | dialogs | `GOSettingsDialog` (9 tabs), `GOOrganSettingsDialog`, `GOMidiEventDialog`, `GOMidiObjectsDialog`, `GOProgressDialog`, shared `GODialog<T>`/`GOTabbedDialog` |
| `gui/size`, `gui/wxcontrols`, `gui/panels/primitives` | window sizes and helper components | `GOSizeKeeper`, `GOGrid`, `GOChoice<T>`, `GOBitmap`, `GODC` |
| `help/` | displaying the help | `GOHelpController` (wxHtmlHelp), `GOHelpRequestor` |
| `scheduler/` | generic parallel scheduler; depends only on the `core/threading` directory | `GOScheduler`, `GOSchedulerTask`, `GOSchedulerThread`, `GORoundCounter` |
| `resource/` | only the macOS `Info.plist.in` | – |

### 3.3 `src/grandorgue/sound` – the sound engine

| Subdirectory | Responsibility | Key classes |
|---|---|---|
| root | composition | `GOSoundSystem` (device management for the whole application, one `GOSoundPort` per device), `GOSoundOrganEngine` (organ-dependent engine; states IDLE→BUILT→WORKING→USED→STREAMING), `GOSoundWindchestGroupTaskGrid`, `GOSoundDevInfo`, `GOSoundDefs.h` |
| `buffer/` | buffer views, independent leaf module | `GOSoundBuffer(Mutable)` (interleaved), `GOSoundBufferPlanar(Mutable)` (per channel), `…Managed`, `GO_DECLARE_LOCAL_SOUND_BUFFER(_PLANAR)` |
| `dsp-kernels/` | stateless computation | `GOSoundResample`, `GOSoundOnePoleFilter`, `GOSoundLinearFaderCore`, `GOSoundConversions` |
| `processing/` | DSP chain framework | `GOSoundProcessor`, `GOSoundProcessorState`, `GOSoundProcessorTyped<T>`, `GOSoundProcessingChain(State)`, `GOSoundProcessingPrmMapper` |
| `effects/` | concrete processors | `GOSoundShelfFilterProcessor`, `GOSoundVibratoProcessor`, `GOSoundVibratoPitchRateCurve`, `GOSoundReverbProcessor` (not yet used in the chain) |
| `mappers/` | model values to processor parameters | `GOSoundEnclosureShelfMapper` (enclosure → shelf EQ), `GOSoundTremulantVibratoMapper` (tremulant → vibrato) |
| `playing/` | playback | `GOSoundSamplerPlayer`, `GOSoundSampler`, `GOSoundSamplerPool`, `GOSoundSamplerList` (lock-free CAS list), `GOSoundStream` (decoding and resampling), `GOSoundAudioSection` (attack/loop/release, compressed in memory), `GOSoundPlayingFader`, `GOSoundToneBalanceFilter` |
| `providers/` | sound sources | `GOSoundProvider`, `GOSoundProviderWave`, `GOSoundTremulantProvider(Synth)` |
| `tasks/` | scheduler tasks | `GOSoundTaskBase`, `GOSoundBufferTaskBase`, tremulant, windchest, windchest group, group, output, recorder, release and touch tasks |
| `ports/` | audio devices | `GOSoundPort`, `GOSoundPortaudioPort`, `GOSoundRtPort`, `GOSoundJackPort`, `GOSoundPortFactory` |
| `interfaces/` | contracts | `GOSoundCallbackConnector`, `GOSoundCloseListener`, `GOSoundSamplerPlayerInterface` + `…Proxy` |
| `reverb/` | convolution reverb | `GOSoundReverb` (zita-convolver). `GOSoundReverbEngine`/`…Partition` are compiled, but they are not used anywhere. |

## 4. Runtime structure

### 4.1 Ownership

```
GOGuiApp (wxApp)                                 gui/GOGuiApp.h
├── unique_ptr<GOConfig>         application settings
├── unique_ptr<GOSoundSystem>    audio devices
├── unique_ptr<GOMidiSystem>     MIDI ports and listeners
├── unique_ptr<GOGuiLog>
└── GOAppWindow*  (owned by wx)  main window
    └── unique_ptr<GOGuiOrgan>   document (GODocumentBase)
        ├── optional<Controller>         GOOrganController subclass
        │   ├── [inherits] GOOrganModel  ptr_vector: windchests, manuals, enclosures,
        │   │                            switches, tremulants, ranks, pistons,
        │   │                            divisional couplers, generals; root of
        │   │                            the pipe-config tree
        │   ├── [inherits] GOEventDistributor
        │   ├── GOFileStore, GOMemoryPool, GOTimer
        │   ├── GOSoundOrganEngine       scheduler, tasks, samplers, worker threads
        │   └── element creators: GOSetter, GODivisionalSetter, GOAudioRecorder,
        │                         GOMidiPlayer, GOMidiRecorder, GOMetronome
        ├── ptr_vector<GOGUIPanel>
        └── GOGuiImageCache
```

### 4.2 Startup

1. `IMPLEMENT_APP(GOGuiApp)` (`gui/GOGuiApp.cpp`). On the command line:
   - `-g/--gui-only`: samples are not loaded;
   - `-i/--instance NAME`: a parallel instance that has its own settings and
     cache paths;
   - `-c/--config FILE`;
   - `-v`;
   - an optional organ file.

   There is no single-instance restriction.
2. `OnInit` creates, in order, `GOConfig` (and calls `Load()`), the locale,
   the crash handler, `GOSoundSystem`, `GOMidiSystem` and `GOAppWindow`. Finally
   it calls `GOAppWindow::Init` (`GOGuiApp.cpp`).
3. `GOAppWindow::Init` does the following (`gui/frames/GOAppWindow.cpp`):
   - starts the update check, if it is enabled;
   - opens audio and then MIDI, which is opened only if audio opens;
   - opens the settings if needed;
   - sends the event `wxEVT_LOADFILE`.

### 4.3 Loading an organ

1. `GOAppWindow::SendLoadFile` starts. If the file is an `.orgue` package, it is
   installed first (`GOArchiveManager::InstallPackage`), and the most recent
   organ is then loaded (`LoadLastOrgan`). The event `wxEVT_LOADFILE` leads to
   `OnLoadFile` → `Open()` → `GOGuiOrgan::LoadOrgan` →
   `GOOrganController::Load` (`GOOrganController.cpp`).
2. `GOOrganReader`:
   - attaches the packages or sets the directory;
   - forms the names of the settings and cache files from the organ hash
     (`GOOrgan::GetOrganHash`): SHA1 of the normalised ODF path, or of the
     package identifier and the path;
   - parses the ODF;
   - selects the CMB in this order: the given file, the one saved by the user,
     then `<odf>.cmb` next to the ODF, in the directory or in the package. Without any of them,
     settings saved in the ODF itself by GrandOrgue 0.2 can be imported;
   - asks the user if the CMB's `ODFHash` does not match the ODF.
3. `LoadOrganCoreData` → `GOOrganModel::Load` creates the objects in this order:
   windchests, manuals, enclosures, switches, tremulants, windchest
   contents, ranks and pipes, manual contents (stops and couplers), pistons and
   divisional couplers.
   After that, references are resolved. Finally the metronome's windchest, the
   internal enclosures and tremulants, the virtual couplers, the generals and
   divisionals, and the elements of the element creators are created.
4. `OnLoad` → `GOGuiOrgan::LoadOrganGui` builds the panels.
5. The registries are locked (`SetFrozen(true)`).
6. `ReadCombinations` reads the CMB for every saveable object.
7. `ReportUnused` warns about ODF and CMB keys that were not read.
8. `LoadObjects` loads the samples, except with `-g`:
   - If the cache is intact (the magic number and the SHA1 hash match), the samples
     are read from it. An uncompressed cache file is mapped into memory with `mmap`.
   - Otherwise `LoadConcurrency` loader threads are started. They and
     the main thread fetch objects with an atomic counter
     (`GOObjectDistributor`) and load `GOSoundProviderWave` → `GOWave`
     (WAV/WavPack).
   - Finally a new cache is written, if the setting is on.
9. `GOAppWindow::EnsureOrganStartedIfReady` → `GOOrganController::StartOrgan`
   does the following:
   - builds and starts the sound engine and connects it to `GOSoundSystem`;
   - connects the MIDI output and the sampler player (`GOSoundSamplerPlayerProxy`);
   - sends the `PreparePlayback`, `StartPlayback` and `PrepareRecording` calls.

### 4.4 Saving and the modified state

- **Propagation of the modified state.** A model change goes `SetOrganModelModified` →
  `GOModificationProxy` → `GOOrganController::OnIsModifiedChanged` →
  `SetOrganModified`, which lights the save button of the setter and notifies
  `GOAppWindow`, which updates the release length control. The window asks
  about saving when the organ is closed (`IsOrganModified`).
- **Saving.** `GOOrganController::Save` first writes the keys of the
  `[Organ]` group. Then it calls the `Save` method of every `GOSaveableObject`
  through `GOEventDistributor`, and finally writes the dialog sizes, the
  virtual couplers and the size of the stops window. The file is first written
  under a `.new` name and then renamed.

### 4.5 Shutdown

1. `CloseProgram`:
   - stops the update check;
   - closes the organ (asks about saving, stops the engine, destroys `GOGuiOrgan`);
   - calls `Destroy()`.
2. `GOGuiApp::CleanUp` releases, in order, `GOSoundSystem`, `GOConfig` and
   `GOGuiLog`.
3. `GOMidiSystem` is destroyed only in `~GOGuiApp`, see 11.1.

## 5. Sound engine and threads

### 5.1 Real-time path

```
Audio device callback thread (one port = one thread)
 GOSoundPortaudioPort::Callback | GOSoundRtPort::Callback | GOSoundJackPort::jackProcessCallback
  → GOSoundPort::AudioCallback(GOSoundBufferPlanarMutable&)          ports/GOSoundPort.cpp
  → GOSoundCallbackConnector::AudioCallback(devIndex, buf)           atomic engine pointer
  → GOSoundOrganEngine::ProcessAudioCallback(outputIndex, buf)       GOSoundOrganEngine.cpp
      → GOSoundOutputTask::EnsureBufferReady                         pulls lazily:
          GOSoundGroupTask                  audio group sum
            GOSoundWindchestGroupTask       windchest × audio group, many threads together
              GOSoundWindchestTask          gain × enclosure × tremulant
                GOSoundTremulantTask
              GOSoundSamplerPlayer::ProcessSampler   sound per pipe
                GOSoundStream::ReadBlock             decoding + resampling
                fader → GOSoundToneBalanceFilter
              OnMixed: windchest chain (vibrato, enclosure shelf EQ)
          GOSoundReverb (zita-convolver), clipping, meters
      → last output of the period: FinishPeriod
          GOScheduler::CompleteRound  (release, recorder and touch tasks)
          GOSoundSamplerPlayer::AdvanceTime
      → StartPeriod: GOScheduler::NewRound + waking the worker threads
      → GOSoundSystem::UpdateMeter → wxEVT_METERS (AddPendingEvent)

GOSchedulerThread × "Concurrency" (default = number of processors)
  loop GetNextTask()->Run(): computes the next period in advance
```

The task priorities are in `tasks/GOSoundTaskBase.h`. Because the prerequisite tasks are pulled lazily, the order is only an optimisation.

### 5.2 Key press (main thread)

1. `GOSoundingPipe::VelocityChanged` calls the `GOOrganModel` object, which is a
   `GOSoundSamplerPlayerProxy`.
2. The proxy forwards the call to the `GOSoundSamplerPlayer::StartPipeSample` method.
3. It creates a sampler (`CreateTaskSample`) and adds it without locking to the list of the
   correct `GOSoundWindchestGroupTask` task.
4. Stopping only marks the sampler to be stopped (`sampler->stop`).

### 5.3 Threads and synchronisation

| Thread | Responsibility |
|---|---|
| Main/wx thread | GUI, model, MIDI handling, starting and stopping the engine |
| Audio device callback (one per port) | computing what the worker threads have not yet done, copying the output, finishing the period |
| `GOSchedulerThread` × N | DSP tasks |
| `GOLoadThread` × N | only while an organ is loading |
| RtMidi thread | receiving and decoding MIDI messages; handling is moved to the main thread |
| `GOBridgeServer` | connections of VST Orgue plugins; handling is moved to the main thread as for RtMidi |
| `CheckForUpdatesThread` | HTTP request to GitHub |
| zita-convolver threads | *[inferred]* later convolution partitions |

Synchronisation tools (`src/core/threading`):

- `GOMutex` and `GOCondition`: locks and conditions with timeouts that
  respect stop requests;
- `GOVersioned<T>`: publishing filter coefficients without locking;
- atomic variables: the engine pointer and the period counters;
- C++20 `atomic::wait`/`notify` in the worker threads.

The engine state is changed from the main thread as follows:

- **Stopping.** `DisconnectFromEngine` first performs a handshake at the period boundary (at most
  1 s). Then it clears the pointer and waits until all callbacks have
  exited. Finally `StopEngine` waits for the worker threads to become idle.
- **Changing settings.** The settings dialog closes audio completely
  (`OnBeforeSoundClose` stops the organ), reopens it and starts the organ
  (`GOAppWindow.cpp`).
- **Audio group routing.** The change is done in two phases:
  `PrepareSoundRoutingFor` runs during playback and `CommitSoundRoutingFor`
  during a pause.

"Lock-free scheduler" is only partly true:

- only `GetNextTask` is lock-free;
- `Add`, `Clear`, `NewRound` and `CompleteRound` take a lock;
- the callback waits on a condition variable.

## 6. MIDI path

```
RtMidi thread
 GOMidiRtInPort::MIDICallback
  → GOMidiInPort::Receive          GOMidiEvent::FromMidi (notes, CC, PC, SysEx: Johannus,
                                   Viscount, Ahlborn-Galanti, Rodgers, GO's own),
                                   GOMidiMerger (bank/RPN/NRPN), channel shift
  → GOMidiSystem::Recv → AddPendingEvent(GOMidiWxEvent)        ← crossing the thread boundary
Main thread
 GOMidiSystem::OnMidiEvent → GOMidiListener::Send → GOMidiCallback::OnMidiEvent
  ├─ GOAppWindow        MIDI monitor, switching organs with a MIDI message
  ├─ GOGuiOrgan         → GOOrganController::ProcessMidi → GOEventDistributor::SendMidi
  │                       → GOEventHandler::ProcessMidi  (GOMidiReceivingSendingObject)
  │                       → GOMidiReceiver::Match → OnMidiReceived (manual, stop…)
  └─ GOMidiEventRecvTab MIDI learning ("Detect complex MIDI setup")

Output (feedback to the console: lamps, displays)
 GOMidiSender::SetKey/SetValue/SetLabel… → GOMidiSendProxy (= GOOrganModel)
  → GOMidiSystem::Send → GOMidiOutPort::Send → GOMidiOutputMerger → RtMidiOut::sendMessage
```

- **Devices.** MIDI ports are identified by physical name or by regex
  (`GOMidiDeviceConfigList::FindByPhysicalName`). Logical names are converted
  to numbers with `GOMidiMap`, and the numbering starts from one. Ports whose
  name contains "GrandOrgue" are skipped. While a configured device is
  missing, a timer looks for it and opens it when it appears.
- **Recording.** `GOMidiRecorder` writes an SMF type 0 file. Elements
  are identified with GO_SETUP SysEx and NRPN, so the file can be played
  back to the same elements.
- **Playback.** The timer of `GOMidiPlayer` (`GOTimer`) feeds the events back to
  the `GOMidiSystem::Recv` method.

## 7. User interface and model

- **Panels.** They are created from the ODF `Panel000…PanelNNN` groups and from nine
  built-in `GOGUIPanelCreator`s (couplers, metronome, crescendo,
  divisionals, general banks, sequencer, master, recorder…). Images
  come from the organ's files or from the internal image store (`../GO:<name>`).
- **View → model.** Works as direct calls in the GUI thread:
  - `GOGUIPanelWidget` → `GOGUIPanel::HandleMousePress/HandleKey` → control element
    (`Push()`, `SetMidiNoteState`, `SetEnclosureValue`);
  - a right click opens the element's MIDI dialog.
- **Model → view.** Always goes through the event queue:
  - `GOEventHandlerList::SendControlChanged` → `GOGUIControl::ControlChanged`;
  - → `wxEVT_GOCONTROL`;
  - → `GOGUIPanelWidget::OnGOControl` redraws only that element.
- **Other layers → GUI.** They send events to the `wxTheApp->GetTopWindow()` window:
  - meters from the audio thread;
  - the setter's `wxEVT_SETVALUE`;
  - the message boxes `GOMessageBox` and `GOAskRenameFile`.
- **Document and views.** `GODocumentBase` keeps track of open views
  by a key (window type, data pointer). The window types are ORGAN_DIALOG,
  MIDI_EVENT, MIDI_LIST, STOPS and PANEL.

## 8. Internal interfaces

| Interface | Location | Abstracts | Key methods | Implementations |
|---|---|---|---|---|
| `GOSaveableObject` | core | object saved to the CMB | `Save`, `LoadCombination` | all MIDI objects (that is, the control elements), `GOCombination`, `GOPipeConfigNode`, the setters, the metronome, the GUI size objects |
| `GOEventHandler` | core | MIDI and key input | `ProcessMidi`, `HandleKey` | `GOMidiReceivingSendingObject` |
| `GOOpenedFile` | core/files | an opened file (disk or package) | `Open`, `Read`, `Close`, `GetSize`, `GetName`, `GetPath` | `GOStandardFile`, `GOArchiveEntryFile`, `GOInvalidFile` |
| `GOThread` | core/threading | a thread that can be stopped | `Entry`, `MarkForStop` | `GOSchedulerThread`, `GOLoadThread`, `CheckForUpdatesThread`, `GOBridgeServer` |
| `GOControl` / `GOControlChangedHandler` | control | control element and the listener of its changes | `ControlChanged` | `GOGUIControl`, `GOPistonControl`, `GOSetter`, `GOStopsWindow` |
| `GOOrganLifecycleListener` | model | playback lifecycle | `PreparePlayback`, `StartPlayback`, `AbortPlayback`, `PrepareRecording` | `GOPipe`, `GOWindchest`, `GOMidiPlayingObject`, `GOSetter`, `GOMetronome` |
| `GOCacheObject` | model | loadable sample data | `Initialize`, `LoadData`, `LoadCache`, `SaveCache`, `UpdateHash` | `GOSoundingPipe`, `GOTremulant` |
| `GOReferencingObject` | model | resolving references after loading | `OnResolvingReferences` | `GOReferencePipe` |
| `GOPipeConfigListener` / `GOPipeUpdateCallback` | model/pipe-config | voicing changes up and down the tree | `NotifyPipeConfigModified`, `UpdateAmplitude`, `UpdateTuning`… | `GOOrganModel` / `GOSoundingPipe`, `GOPipeConfigTreeNode` |
| `GOCombinationElement` | combinations | element that belongs to a combination | `Get/SetCombinationState` | `GODrawstop` |
| `GOCombinationController` | combinations | pushing combinations | `PushGeneral`, `ProcessPushDivisional` | `GOSetter` (through a proxy) |
| `GOElementCreator` | control | named panel elements | `Load`, `GetButtonControl`, `GetEnclosure`… | setters, recorders, MIDI player, metronome |
| `GOSaveableToYaml` | yaml | YAML export and import | `ToYaml`, `FromYaml` | `GOCombination`, `GOSetter`, `GODivisionalSetter` |
| `GOProgressMonitor` | loader | loading progress and cancellation | `Setup`, `Update` | `GOProgressDialog` |
| `GOModificationListener` | modification | modified state | `OnIsModifiedChanged` | `GOModificationProxy` (inherited by `GOOrganController`), `GOAppWindow`, `GOOrganSettingsDialog` |
| `GOMidiCallback` | midi/events | receiver of MIDI events | `OnMidiEvent` | `GOAppWindow`, `GOGuiOrgan`, `GOMidiEventRecvTab` |
| `GOMidiSendProxy` | midi/elements | forwarding MIDI output to `GOMidiSystem` and to the recorder (a concrete forwarding class, no virtual methods) | `SendMidiMessage`, `SendMidiRecorderMessage` | inherited by `GOOrganModel` |
| `GOMidiPort` / `GOMidiOutPort` | midi/ports | MIDI device | `Open`, `Close`, `SendData` | `GOMidiRtInPort`, `GOMidiRtOutPort`, `GOMidiBridgeInPort` |
| `GOPortFactory` | config | list of port types and APIs | `GetPortNames`, `GetPortApiNames` | `GOSoundPortFactory`, `GOMidiPortFactory` |
| `GOSoundPort` | sound/ports | audio device | pure virtual `Open`, `StartStream` and `Close`; shared `AudioCallback` | PortAudio, RtAudio, JACK |
| `GOSoundCallbackConnector` | sound/interfaces | routing callbacks to the engine | `AudioCallback`, `OnNewAudioPeriod`… | `GOSoundSystem` |
| `GOSoundCloseListener` | sound/interfaces | advance notice of audio closing | `OnBeforeSoundClose` | `GOAppWindow` |
| `GOSoundSamplerPlayerInterface` | sound/interfaces | the model's view of the player | `StartPipeSample`, `StopSample`, `UpdateVelocity`, `SwitchSample` | `GOSoundSamplerPlayer`, null-safe `…Proxy` (inherited by `GOOrganModel`) |
| `GOSchedulerTask` | scheduler | scheduler task | `GetPriority`, `GetCost`, `Run`, `CompleteRound`, `NewRound` | `GOSoundTaskBase` and its subclasses |
| `GOSoundProcessor` / `…State` / `…PrmMapper` | sound/processing | a DSP chain element, its state and parameters | `CreateState`, `Process`, `EnsureParametersUpToDate` | shelf, vibrato and reverb processors; `GOSoundEnclosureShelfMapper`, `GOSoundTremulantVibratoMapper` |
| `GOSoundTremulantProvider` | sound/providers | tremulant waveform | `RenderOnePeriod` | `GOSoundTremulantProviderSynth` |

The registries (`model/GOEventHandlerList.h`) tie the above together:

- Seven lockable lists:
  - cache objects
  - referencing objects
  - combination button sets
  - MIDI objects
  - MIDI handlers
  - lifecycle listeners
  - saveable objects
- One dynamic list: handlers of control changes (`GOControlChangedHandler`).
- While a lockable registry is not locked, items can only be added to it and removed from it. When it
  is locked, it can only be read.

## 9. External interfaces

### 9.1 Devices and services

| Interface | Protocol / library | Implementation | Notes |
|---|---|---|---|
| Audio output | PortAudio (ALSA, JACK, OSS; WASAPI, ASIO, DirectSound, WMME, WDMKS; CoreAudio) | `sound/ports/GOSoundPortaudioPort` | float32, non-interleaved |
| Audio output | RtAudio (ALSA, JACK, OSS; ASIO, DirectSound; CoreAudio) | `GOSoundRtPort` | non-interleaved, the buffer is not copied |
| Audio output | JACK natively | `GOSoundJackPort` | client `GrandOrgueAudio`, ports `out_%d`; the sample rate and the buffer must match the server |
| Device names | `[Port: ]Api: Device` | `config/GOPortFactory.cpp` | matching by regex or by logical name (`GODeviceNamePattern`) |
| MIDI in and out | RtMidi (ALSA, JACK, CoreMIDI, WinMM) | `midi/ports/GOMidiRt*` | client `GrandOrgue`, ports `GrandOrgue Input`/`GrandOrgue Output`; the clients `GrandOrgueMidiIn-<api>`/`…Out-<api>` only look for devices; vendor-specific SysEx messages |
| MIDI in from the VST Orgue plugin | bridge protocol over a Unix domain socket or a named pipe | `midi/ports/GOMidiBridge*`, `midi/bridge/` | on by default, see [VST-BRIDGE.md](VST-BRIDGE.md) |
| Update check | HTTPS GET `api.github.com/repos/<project>/releases` (libcurl), the JSON is parsed with yaml-cpp | `updater/GOUpdateChecker.cpp` | the only network connection; on by default (`CheckForUpdatesAtStartup`); the response is only displayed, nothing is downloaded |
| Help | DocBook 4.5 → `.htb` (wxHtmlHelp), translations with po4a | `help/grandorgue.xml`, `cmake/BuildHelp.cmake`, `help/GOHelp*` | – |
| Translations | gettext `.po` → `.mo`, 12 languages (`po/LINGUAS`) | `po/`, `cmake/GetText.cmake` | – |

### 9.2 Files

| File | Format | Reader / writer | Notes |
|---|---|---|---|
| ODF `*.organ` | INI; UTF-8 with BOM, otherwise ISO-8859-1; gzip is detected | `core/config/GOConfigFileReader`, `GOConfigReaderDB`, `GOConfigReader` | Hauptwerk-compatible structure; version keys are read but ignored |
| CMB `*.cmb` | INI, UTF-8 BOM, gzip | `GOConfigFileWriter`, `GOOrganController::Save` | name `<organ hash>[-preset].cmb` in the settings directory |
| Sample cache `*.cache` | binary: magic `0x12341238`, SHA1 hash, object data; optionally zlib | `loader/cache/GOCache`, `GOCacheWriter` | uncompressed is mapped into memory with `mmap`; the byte order is the platform's own |
| Organ package `*.orgue` | ZIP, only uncompressed (stored) members; `organindex.ini` | `core/archive/*` | package identifier = SHA1 of the whole file; directory cache `.idx` (magic `0x43214321`) |
| Application settings | INI + gzip, name `GrandOrgueConfig<instance>` | `config/GOConfig` | also contains the user's temperaments and the initial MIDI settings |
| YAML | yaml-cpp, identification data (`content-type`, `organ-name`, version) | `yaml/GOYamlModel` | export of combinations ("GrandOrgue Combinations") and MIDI settings |
| Samples | WAV, WavPack | `core/GOWave`, `GOWavPack` | decoded during loading; playback uses GO's own memory format |
| Reverb impulse response | WAV | `sound/reverb/GOSoundReverb::loadIRData` | – |
| Audio recording | WAV (PCM or float) | `tasks/GOSoundRecorderTask` | written in a worker thread, or in the audio callback when it completes the period |
| MIDI recording and playback | SMF: writing type 0; reading types 0 and 1 | `GOMidiRecorder`, `midi/files/GOMidiFileReader` | – |

### 9.3 Command line

| Program | Usage |
|---|---|
| `GrandOrgue` | `[-g] [-i NAME] [-c FILE] [-v] [organfile]` |
| `GrandOrgueTool` | `--create -o package.orgue -i directory -t title [-p1 … -p5 dependency] [-o1 … -o10 odf]`; converts WAVs to WavPack and compresses `.organ` files with gzip |
| `GrandOrguePerfTest` | `[testdatadirectory]` |
| `GOTestExe` | `[--perf-only \| --no-perf \| --list \| --timing-top N] [patterns…]` |

## 10. Module dependencies

The table is based on the `#include "…"` lines at the directory level, without
the tests. A number in parentheses is the number of references.

| Module | Depends on |
|---|---|
| `core` | – (no dependencies on the `src/grandorgue` directory) |
| `scheduler`, `yaml`, `temperaments`, `help` | only `core` |
| `loader` | core, config, model |
| `model` | core, combinations, config, control, midi, sound/{dsp-kernels, interfaces, playing, providers}, temperaments, loader, gui (1) |
| `control` | core, model, midi, gui (1) |
| `combinations` | core, model, control, yaml, config, midi |
| `midi` | core, config, control, model, yaml, root, bridge protocol (`vst-orgue/protocol`) |
| `config` | core, midi, model, control, combinations, sound/{ports, dsp-kernels}, gui (2), temperaments |
| `sound/*` | core, buffer, config, model, loader, scheduler |
| `gui` | almost everything |

**Rules that hold:**

- `core` does not depend on the application.
- `scheduler` depends only on threading.
- `sound/buffer` is a leaf module.
- `dsp-kernels` depends only on `buffer`.
- `processing` does not depend on `model`.

**Deviations and cycles:**

- **Non-GUI code includes `gui/` headers.**
  - `config/GOConfig.h` includes `GODialogSizeSet.h` and
    `GOLogicalRect.h`. Because almost everything includes `GOConfig.h`, GUI headers
    spread into the model and the sound engine.
  - `GOOrganController.cpp` includes `go-message-boxes.h` and uses it.
  - `model/GOManual.cpp` and `control/GOButtonControl.cpp` include
    `gui/GOGuiOrgan.h` without using it. These includes can be removed.
- **Cycles:**
  - `model` ↔ `midi`: `GOOrganModel` inherits `GOMidiSendProxy`, and `midi/objects`
    includes `GOOrganModel.h`.
  - `model` ↔ `sound`
  - `model` ↔ `combinations`
  - `config` ↔ `sound/ports`
  - `sound/playing` ↔ `sound/tasks`
  - `sound/playing` ↔ `sound/providers`
- **The CLAUDE.md placement rule "only `mappers/` sees the model" is not met.**
  - `tasks/GOSoundWindchestTask.h`
  - `tasks/GOSoundTremulantTask.cpp`
  - `tasks/GOSoundTremulantWaveForm.h`
  - `playing/GOSoundAudioSection.cpp`
  - `sound/GOSoundOrganEngine.cpp` (the composition root, so acceptable)
- **`sound/interfaces` depends on the concrete engine:**
  `GOSoundCallbackConnector.cpp` includes `GOSoundOrganEngine.h`.
- **`effects` depends on `reverb`** (`GOSoundReverbProcessor`).

## 11. Risks and security

### 11.1 Risks *[inferred, not verified by running]*

- **Shutdown order.** `GOMidiSystem` refers to the `GOMidiMap` contained in
  `GOConfig`, but it is destroyed only after `GOConfig`, and the MIDI ports are not
  closed first. If a message arrives from an RtMidi callback or the bridge
  server during shutdown, it can use freed memory.
- **Race conditions in the MIDI port threads.** `GOMidiEvent::FromMidi` can modify
  the unlocked `GONameMap` (`EnsureRecorderElementName`).
- **Blocking operations on the real-time path.** The callback path has:
  - mutexes and a wait on a condition variable without a timeout;
  - `wxLogError`;
  - allocation of an event object (`UpdateMeter`);
  - writing a WAV file in `CompleteRound`.
- **Deliberate unsynchronised reads.** For example, the windchest gain and
  the enclosure value are read from another thread without synchronisation.

### 11.2 Unused code

`GOSoundReverbEngine` and `GOSoundReverbPartition` (compiled but not used),
`GOMultiMutexLocker`, `GOStackPrinter` and `GOSoundSystem::m_lock`.

### 11.3 Security and supply chain

Points to take into account in development:

**Untrusted input.** Organ packages are downloaded from the internet and parsed
in C++, so they are the program's main attack surface. For the bridge, see
[VST-BRIDGE.md](VST-BRIDGE.md#security).

- `.orgue` packages are not extracted to disk. `core/archive/GOArchiveReader` reads
  the members in place and checks the bounds of the ZIP headers, so the paths in a package
  cannot write outside the application's directories.
- `core/GOWave.cpp` checks the chunk bounds (`check_for_bounds`). For new
  chunk types the check must be done in the same way.
- The parsers and the handling of SysEx messages have not been fuzz-tested.
  Natural fuzz targets are
  `GOArchiveReader`, `GOWave`, `GOWavPack`, `GOConfigFileReader` and
  `GOMidiFileReader`.

**Externally visible behaviour.** These properties are worth preserving when
the code is changed.

- **Network:** the only network connection is the update check (9.1). The target is set by
  the CMake variable `GITHUB_PROJECT` (default `GrandOrgue/grandorgue`, the
  original project also in this fork, whose own releases it therefore does not
  notice). The VST Orgue bridge is local and opens no network port.
  The download button opens a fixed address in the browser (`updater/settings.h`).
  There is no telemetry, and crash reports (`GOCrashHandler`) stay on the machine.
- **Processes:** `wxExecute` is used only to restart the application
  with the same arguments (`GOGuiApp::OnExit`). `wxLaunchDefaultBrowser` opens
  a GitHub address or the organ's `InfoFilename` page. The page is accepted only if it
  is an existing `.html` or `.htm` file and the organ is not in a package
  (`GOOrganController.cpp`).
- **File deletion:** `loader/cache/GOCacheCleaner` deletes from the
  cache directory (not recursively) the `.cache` and `.idx` files
  that do not belong to known organs, when `ManageCache` is on.
  The Organs settings also delete files of unknown organs, from the settings
  and cache directories and their subdirectories (`GOSettingsOrgans.cpp`).
- **Registry and system files:** the application does not write to the registry.
  The NSIS installer registers the `.organ` and `.orgue` file types in HKCR
  and removes them on uninstall (`CMakeLists.txt`); the ZIP package does not
  change anything. The DEB package writes to the directory `/etc/ld.so.conf.d`.

**Supply chain**

- **PortAudio:** `.gitmodules` points to the official repository, but the pinned
  commit `8e417ec` exists only in the ref of pull request #659
  (`refs/pull/659/head`), not on any branch. Compared with upstream, it adds
  `#include <pthread.h>` to the JACK backend and fixes the letter case of a mingw include.
  If the submodule is updated to an upstream branch, these changes must be made
  again.
- **Forks:** `GrandOrgue/RtAudio` (branch `bugfix/6.0.1-asio`) contains one
  ASIO crash fix (`getDeviceIds`). `GrandOrgue/ZitaConvolver` contains
  C++11 synchronisation, handling of `pthread_create` errors and a fix for a
  hang at shutdown. In an upstream update, the changes must be carried over.
  CppTrace, LibDwarfLite and RtMidi are pinned to commits on upstream
  branches.
- **VST3 SDK:** `vst-orgue/plugin/external/vst3sdk` is Steinberg's official
  repository, pinned to the release 3.8.1 (`v3.8.1_build_84`). Only the plugin
  uses it.
- **Downloads without a checksum:** the build scripts download the following
  files without a checksum:
  - cv2pdb 0.51 (`for-win64/download-cv2pdb.sh`)
  - `VC2019.zip` (GrandOrgue/DockerMsvcCpp) and the `libyaml-cpp-static` package
    (GrandOrgue/YamlCppAdd)
  - the ASIO SDK from `steinberg.net/asiosdk` (`for-win64/download-asio-sdk.sh`).
    The address has no version, so the content can change.
  - the AppImage tools from the `continuous` releases, and a plugin of them from
    the `master` branch
  - the MSYS2 installer and `vswhere.exe` for building on Windows, from the
    latest releases

  `msys2dl` verifies the MSYS2 packages with a GPG signature. `sha256sum -c`
  would make the other downloads reproducible as well.
- **cv2pdb modifies the distributed Windows binaries** (`cmake/BuildExecutable.cmake`,
  `BuildLibrary.cmake`). Checked: the code sections, the entry point and the
  PE data directories stay the same, and only the debug information changes.
