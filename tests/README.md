# Tests of sfizz

There are two test programs:

- **`sfizz_api_tests`** is in [`api/`](api). It only uses the public C API, as a host does: a test writes an instrument as SFZ text, with its files in memory, plays it, and checks the output or the answers to the messages. New tests of what sfizz does go here, and [`api/PolyphonyT.cpp`](api/PolyphonyT.cpp) shows the style. The helpers are in [`api/ApiHelpers.h`](api/ApiHelpers.h).
- **`sfizz_tests`** is in this directory. It uses the internal headers, for the parts that work alone (SIMD, buffers, parser, curves…) and for what the C API doesn't show. A file named `*InternalT.cpp` holds what is left of a subject whose main tests are in `api/`.

If a test of `api/` needs a value that no message gives, propose the message first.

## Where to look

| Subject | From the C API | Internal |
|---|---|---|
| Keys, velocities, timers, legato and random triggers | `RegionTriggersT` | `RegionTriggersInternalT`, `ActivationsT` |
| Keyswitches, program changes, aftertouch ranges | `RegionActivationT` | `RegionActivationInternalT`, `ActivationsT` |
| Release regions, sustain and sostenuto pedals | `SustainAndReleaseT` | |
| `off_by`, `off_mode` | `ChokingT` | |
| Polyphony limits | `PolyphonyT` | `PolyphonyInternalT` |
| Controllers, their first values and the extended ones | `ControllersT`, `ExtendedCCsT` | `MidiStateT`, `EventEnvelopesT` |
| Pitch, pitch bend and controllers of a single note | `PerNoteT` | `MidiStateT` |
| Modulations | `ModulationsT`, `ModConstantT` | `ModulationsInternalT`, `SmoothersT`, `LFOT` |
| Envelopes, delays | `EnvelopesAndDelayT`, `FlexEGT` | `ADSREnvelopeT`, `EGDescriptionT`, `FlexEGInternalT` |
| Gain, pan, crossfades | `RegionGainsT`, `VoiceGainStageT` | |
| Offset, end, loops and count of the samples | `SamplePlaybackT`, `SegmentWalkerT`, `LoopSeamT`, `VoiceStartT` | `LoopSeamInternalT`, `InterpolatorsT` |
| Oversampling | `MinSampleRateT` | `OversamplerT` |
| Filters and equalizers | `FilterEqT` | `FilterT`, `FiltersT` |
| Tempo and transport of the host | `TransportT` | |
| Effects | `EffectsT` | `MdaEffectsT` |
| Curves and tuning | `CurvesAndTuningT` | `CurveT`, `TuningT` |
| SFZ files, their headers, includes and paths | `FilesT` | `FilesInternalT`, `ParsingT`, `OpcodeT` |
| Audio files and wavetables | `AudioFilesT` | `AudioFilesInternalT`, `WavetablesT` |
| Files that the host gives | `HostFileSourceT` | `FileSourceT` |
| Loading a file while notes play | `InstrumentSwitchT`, `ReloadT` | `HandoffT` |
| Random values and their seed | `RandomT` | `RandomHelpersT` |
| Settings of the host | `OptionsT`, `LiveSettingsT` | `LiveSettingsInternalT` |
| Messages to the regions and the voices | `RegionValuesT`, `RegionValuesSetT`, `RegionUpdateT`, `VoiceMessagesT` | `MessagingT` |
| Saving SFZ files | `SfzExportT` | `SfzExportInternalT`, `RegionWriteT` |
| Logs and events | `LoggingT` | `LoggingInternalT` |
| Threads, real-time safety | `ConcurrencyT` | `ConcurrencyInternalT`, `RTSafetyT` |
| The synth as a whole | `SynthT` | `SynthInternalT` |

The other internal files are named after the class or the tool that they test, such as `SIMDHelpersT` or `SfizzRenderT`.

The tests of `api/` also have tags, so that a subject can run alone, whichever files it is in:

```sh
sfizz_api_tests "[sustain]"
sfizz_api_tests "[polyphony][choke]"
sfizz_api_tests --list-tags
```

## The round trips

`SfzExportInternalT` and `RegionWriteT` load instruments, write them back, and check that nothing changed. They find their instruments by themselves:

- The raw strings (`R"(…)"`) with a `<region>` in the sources of both programs. Write the SFZ of a new test this way and it is checked too.
- The files of [`TestFiles/`](TestFiles). Some of its `.sfz` files are only used there, so keep them even if no test names them.
