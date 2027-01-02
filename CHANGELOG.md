# Changelog

The format is based on [Keep a Changelog][1].

This project tries to adhere to [Semantic Versioning][2].

## [Unreleased]

### Added

- `sfizz_set_option` and `sfizz_get_option` set and read the engine options by
  path, such as `/tuning_frequency`, from any thread, using typed `sfizz_value_t`
  values (`sfizz_value_float`, `sfizz_value_int`, `sfizz_value_bool`). The audio
  thread applies a new value at its next call. The same paths work as messages.
- The `/random_seed` option fixes the random values and the noise of a synth, for
  the same output each time. `sfizz_render` has `--seed` for it, with a fixed
  seed by default.
- `sfizz_query_instrument` reads what a load fixes into a `sfizz_value_t` (such
  as region/sample counts, labels, used keys and CCs, unknown opcodes, and
  missing files) on the control thread while the audio thread plays, without
  needing a `sfizz_client_t` or allocating.
- Messages to follow the voices: `/voice/slots` has a bit for each voice which is
  not free, `/voice&/region` is the number of its region, and `/voice&/state` is
  `playing`, `released` or `choked`. The `/voice&` messages now also reach the
  voices above the polyphony, which fade out. `/region&/polyphony` is the limit
  of a region. `/retiring/count` is the number of replaced instruments which
  still play out.
- Opt-in, real-time safe logging and tracing: clients can subscribe to log/trace
  OSC paths (`sfizz_subscribe`, e.g. `/trace/voice/started`, `/trace/voice/released`,
  or OSC `/*` and `//*` wildcards), and text log messages can be buffered and pumped
  from the control thread (`sfizz_set_log_buffering_enabled`, `sfizz_pump_log`).
  Text log messages are tagged with the component that emitted them when it is
  known (`"ss"`: text, source, the source being empty if untagged; and
  `sfizz_log_record_t::source`, NULL if untagged), e.g. `filepool`.
  See the `SFIZZ_PATH_LOG_*`/`SFIZZ_PATH_TRACE_*` macros.
- Engine events for subscribed clients: `/event/loaded` after an SFZ file or
  string is loaded, and `/event/keyswitch` when a note changes the current
  `sw_last` keyswitch (`SFIZZ_PATH_EVENT_*` macros). These cover the broadcast
  use case of #503.
- Instruments can load and stream from files that the host gives, where sfizz
  cannot open them by path, such as Android assets and documents, or a web page:
  `sfizz_load_file_from_source` and `sfizz_load_string_from_source`, with a source
  made of functions of the host (`sfizz_create_file_source`) or of files in memory
  (`sfizz_create_memory_file_source`). Each load has its own source.
- `/num_missing_files` and `/missing_file&` via `sfizz_query_instrument`, for the
  paths of the included files and samples that a load did not find.
- CI: build timeouts.
- `*-portable` CMake presets, which build `sfizz_render`, `sfizz_ui`,
  `sfizz_unrandomize`, `sfizz_importer` and `sfizz_preprocessor` so that they run
  without installing anything else. The CI builds them for Linux (glibc 2.28 or
  later), macOS and Windows, and publishes them in the releases and in a
  nightly prerelease.
- WebAssembly builds with Emscripten, with threads: `wasm` and `wasm-test` CMake
  presets, and a CI job which runs smoke tests under Node (partly based on work in
  the geraintluff fork, #1425).
- `SFIZZ_THREADS` CMake option: when `OFF`, the library starts no threads and
  loads every sample in full. The `wasm-nothreads` and `wasm-nothreads-test`
  presets use it, for web pages which cannot be cross-origin isolated.
- C++20 Support (#1235 by @KKQ-KKQ)
- `hint_min_samplerate` (`<control>`): when the host runs below this rate, sample
  playback is oversampled by the next power of 2 (at most 8x) and decimated, so
  pitching samples up no longer aliases. Nothing changes for files without it
  (#1013, based on #566 by @PythonBlue).
- Save the loaded instrument to an SFZ file (`sfizz_save_file`), with the regions as they are now. Three layouts:
  flat regions, one `<group>` per loaded group (the default), or the loaded
  `<global>`/`<master>`/`<group>` headers. The text is also available as a
  string (`sfizz_export_string`) for hosts that
  store it themselves. Based on work by Jesse Chappell, in the essej fork.
- `egN_curveX`: a segment of a flex envelope can follow a curve from a `<curve>`
  header. `egN_shapeX` wins if both are set (#1376, from the KKQ-KKQ fork).
- Raw audio files, without a header, whose name gives the format:
  `<name>_CCCCBBRR.audio` (#1380, from the KKQ-KKQ fork).
- `/minimum_note_duration` option: a note released earlier than this lasts until
  then, so that very short notes can be heard. 0 by default (#1378, from the
  sfizz-kqmod fork of @KKQ-KKQ).
- `hint_release_voices_yield` (`<control>`): at the engine polyphony, the voices
  started by a note-off make room first, then the released notes, before any
  held note. A voice started by a note-off never takes a held note, and does
  not start when there is nothing else to take. On by default: set it to 0 for
  the previous behaviour, where the `hint_stealing` algorithm alone picks the
  voice (based on work in the txhiago/sfizz fork).
- `/note_off_releases_oldest` option, and `hint_note_off_releases_oldest`
  (`<control>`) to set it for a file: when a key is struck again before its
  note-off, as a MIDI file or a sequencer can do, the note-off only releases the
  oldest held note of the key, instead of silencing the new one too. Off by
  default (#1456 by @patwave).
- OSC messages to change the values of a region while it plays, such as its
  volume, its filter cutoffs or its envelope times. They only change what the
  region already has: a value for a CC, a filter, an EQ or an envelope that the
  file doesn't give it is ignored. Adding these, and changing its keys,
  keyswitches, trigger, pedal CCs or group, needs the file to be loaded again.
- Keyboard mapping (KBM) files, which go with the Scala tunings:
  `sfizz_load_kbm_file`, `sfizz_load_kbm_string` and `sfizz_should_reload_kbm`.
  The keys that the mapping leaves out don't play (#1344).
- The effects of the MDA family in `<effect>` headers, with types such as
  `com.mda.Ambience` or `com.mda.Leslie`. `param_offset` gives the first of the
  CCs which control their parameters (#1419).
- `ampeg_attack_shape`, `ampeg_decay_shape` and `ampeg_release_shape`, and the same
  for `pitcheg` and `fileg`, for the curves of the envelope segments. The `hold`
  and `sustain` shapes are read too, but these segments stay flat (#1422).
- `off_shape`: the release curve of a voice choked with `off_mode=fast` or
  `off_mode=time`, which doesn't follow `ampeg_release_shape` (#1510).
- `sync_beats` and `sync_offset`: while the host plays, a region waits for the
  next multiple of this number of beats to start (#1411).
- `eqN_keytrack` and `eqN_keycenter` (#1413).
- `delay_curveccN` and `offset_curveccN`, for the curves of `delay_onccN` and
  `offset_onccN` (#1521).
- `fileg_depthccN` and `pitcheg_depthccN`, the other names of
  `fileg_depth_onccN` and `pitcheg_depth_onccN` (#1451).
- The `apf_1p` filter type, which was disabled as it was not stable (#1414).
- The note names `B#`, `E#`, `Cb` and `Fb`. A note name which cannot be read now
  gives a warning in the log (#1437).
- `hint_transpose_keyswitches` (`<control>`): set it to 1 for `note_offset` and
  `octave_offset` to move the keyswitches too, as before (#1336).
- `sfizz_render`: `--channel-sfz` and `--percussion-sfz` play some MIDI channels
  with other SFZ files (#1335), and `--float` writes a 32-bit float WAV file
  (#1431). The program changes of the MIDI file now reach the synth.
- `sfizz_unrandomize`, a program which removes the random opcodes from an SFZ file,
  so that it plays the same each time. It can also keep a single region of each
  round robin (#1402, #1406, #1499).
- `sfizz_jack` has `--num_outputs` for the number of stereo outputs (#1283 by
  @lucianoiam).

### Changed

- Each synth has its own random values, from a new seed, instead of the same ones
  in each run. The length of a `*noise` or of a sample-and-hold LFO no longer
  changes the random values that come after it.
- An option set by message, such as `/sustain_cancels_release`, now lasts after
  the next load, like the ones set by function. A value out of range moves to the
  closest bound instead of the default.
- The messages `/num_regions` and `/num_samples` reply with the type `i`, like the
  other counts, instead of `h`.
- A region whose sample is missing or unreadable keeps its number, instead of
  shifting the ones after it: `/regionN` is now always the Nth `<region>` of the
  file, starting at 0. It never plays, `/regionN/enabled` replies false for it,
  `/num_regions` counts it and `sfizz_save_file()` writes it back.
- The modulations need less memory, especially with large blocks: the regions
  now share their buffers.
- Loading a file, or reloading the current one, no longer cuts the notes that
  play: they finish on the previous instrument, which also lets its effects
  ring out, while new notes play on the new one. Note-offs, pedals and CCs
  still reach the old notes, but release triggers only start on the new
  instrument. Up to 4 previous instruments can play out at once, and a load
  past that stops the oldest one. OSC `/retiring/instruments` (0 to 8,
  0 cuts the notes as before), `/retiring/silence_level` (dB),
  `/retiring/silence_time` and `/retiring/max_tail` (seconds) set how they
  play out. The old notes keep the CC values they were playing with, whatever
  the new file sets, until the host sends these CCs.
- Replacing a file by another one sets all the CCs to the defaults of the new
  file: its `set_ccN` values, and the usual defaults for the others. The CCs
  that the host sent and the `set_ccN` of the previous file no longer carry
  over, so a host which restores CCs has to send them after the load. Reloading
  the same path keeps the CCs that the host sent since it replaced another
  file, or since the last controller reset (CC 121), and sets the others to
  the defaults of the file, which may have changed. The first load of a synth
  also keeps the CCs already sent.
- Reloading the same path keeps the keyswitch that the player chose, instead of
  going back to `sw_default`, unless no region uses it anymore. The regions with
  `sw_previous` still know the last note, and the `seq_position` round robins
  carry on for the regions triggered by notes. After any load, `sw_down` and
  `sw_up` follow the keys which are already down.
- `sfizz_load_file()` and `sfizz_load_string()` (and the C++ equivalents)
  can run on the control thread while the audio thread renders. The file is
  parsed and its samples preloaded aside, and the synth switches to the new
  instrument at the next real-time call; the getters show it as soon as the
  load returns. The `set_ccN` values and the hints of the file take effect
  at the switch. The replaced instruments are freed by the next load. The
  buffer pool is now sized for the largest oversampling factor.
- The Scala and keyboard mapping loads (`sfizz_load_scala_file()`,
  `sfizz_load_scala_string()`, `sfizz_load_kbm_file()`, `sfizz_load_kbm_string()`
  and the C++ equivalents) can run on the control thread while the audio thread
  renders. The new notes use the tuning from the next real-time call, and the
  notes that play keep their pitch. Setting the root key or the tuning frequency
  no longer allocates memory.
- `sfizz_set_num_voices()` and `sfizz_set_preload_size()` (and the C++
  equivalents) can run on the control thread while the audio thread renders, and
  no longer stop the notes that play. The change applies at the next real-time
  call. After lowering the number of voices, the playing notes can exceed it
  until they end.
- `sfizz_set_sample_rate()` and `sfizz_set_samples_per_block()` (and the C++
  equivalents) can run while another thread loads a file or changes the number
  of voices or the preload size, and don't wait for it. The audio thread must
  still be stopped. The instruments that they stop are now freed by the next load.
- `sfizz_ui` and `sfizz_jack` keep playing while they load a file or change the
  number of voices or the preload size, instead of going silent.
- Same-note retriggers in a self-choke group (`group=N off_by=N`) now choke
  the playing voice: banks that use self-choke groups to keep retriggers from
  accumulating (e.g. drum libraries) no longer stack tails.
  The previous behavior, which exempts a same-note retrigger while the
  region's CC switch conditions hold (Cakewalk/RGC, sfizz behavior since
  863a08c4), stays available per file with the new `<control>` opcode
  `hint_self_choke=cakewalk`; `hint_self_choke=aria` is the default and is
  not written back on export.
- Default levels: the library's default master volume is now 0 dB instead of
  -7.35 dB, the pan stage no longer adds make-up gain at center (a centered
  region is -3 dB, a hard-panned one is unity), `width` mixes the channels
  linearly, and CC11 is no longer connected to amplitude by default. CC11 also
  starts at 0 instead of 127 when neither the file nor the host sets it (#1514).
  Hosts can restore the previous pan, width and CC11 behaviour for existing
  projects with `sfizz_set_option` and `/legacy_levels`.
- CC7 and CC10 only control the volume and the pan of the files which don't
  mention them. Any opcode ending in `cc7` or `cc10`, such as
  `set_cc7` or `label_cc7`, makes it an ordinary controller, which starts at 0
  without a `set_ccN`. The `/legacy_levels` option restores the previous behaviour,
  where only the regions using them mattered and they started at 100 and 0.5.
- Support the `pan_law=mma|balance` region opcode.
- New `width_law=linear|power` region opcode (sfizz extension) to choose the
  width mixing law per region. The linear width is no longer clamped, so
  `width` beyond +/-100 widens the stereo image.
- Refactor the messaging system
  Trading off complexity when parsing/replying to the messages for complexity
  in some templated and overloaded code blocks.
- Truncate MIDI values when denormalizing (by @essej).
- Improved note-on performance (#1232 by @KKQ-KKQ)
- Each block only goes through the voices in use, and only resets the MIDI events
  which it received (#1397, #1394, from the oscairn fork).
- NEON versions of the functions which mix and scale the audio, for ARM (#1400,
  from the oscairn fork).
- LFOs are computed with SIMD, and skipped while their depth is 0. Their phase no
  longer drifts over time (#1399, from the txhiago fork).
- The header of a sample file is read once per load, instead of once for each
  region which uses it (#1393, from the oscairn fork).
- The decoder which matches the extension of a sample file is tried first (#1379,
  from the KKQ-KKQ fork).
- The vendored tuning library has its own namespace, so that sfizz can be linked
  in the same program as Surge (#1424, from the michiel-dewilde fork).
- Updated abseil-cpp to 20260817.0.
- Usual little CI improvements.
- A `trigger=release` region starts one voice for each attack voice of the note
  which still plays, as when several regions are layered, instead of a single
  one. The release samples of such instruments get louder (#1519).
- The same goes for `rt_dead=on` regions, which still start a single voice once the note
  does not sound any more. Each release voice takes the velocity of its attack voice.
- `note_polyphony` and `note_selfmask` come from the first region of each polyphony
  group in the file, and apply to the whole group. The regions without `group` are all
  in the same one, so set a `group` to limit only some of them (#1529).
- `off_by` also chokes the voices started by a note-off, such as release
  samples (#1518).
- `note_offset` and `octave_offset` no longer move the keyswitches (#1336).
- The default `ampeg_release` is 0.03 s instead of 0.001 s, and `ampeg_release=0`
  stops the note at once instead of fading it out over 50 ms (#1436).
- The decays and releases without a shape fall by 90 dB over their time instead of
  78 dB, so they sound shorter (#1429).
- The response of the filters changes:
  - The resonance of the 2, 4 and 6-pole filters is damped as the cutoff rises, and
    is at least 0.5 dB (#1495).
  - `resonance` is 1 dB by default instead of 0. It is the slope of the `lsh` and
    `hsh` shelves, and the bandwidth of `peq` in octaves (#1501).
  - `lpf_1p` and `hpf_1p` have a new response, with a cutoff of at most 0.39 times
    the sample rate (#1496).
  - The cutoffs and the EQ frequencies are limited relative to the sample rate,
    instead of to 20 kHz (#1432, #1495, #1501).
- The amplitude envelope, the crossfades and the pan apply after the filters and
  EQs, so that a sudden change of gain no longer makes a resonant filter ring
  (#1362).
- A MIDI CC keeps its value until the time of its event, then moves to the new one
  in about 3 ms. It used to move from the start of the block (#1363).
- The alternate CC, CC137, starts at 1 instead of 0 (#1415).
- `_smoothccN`, `_stepccN` and `_curveccN` do nothing without the `_onccN` of the
  same CC. `amplitude_smoothccN` alone used to silence the region (#1342).
- The velocity crossfades limit the velocity range of their region, so that it no
  longer uses voices which cannot be heard (#1339).
- The `$` variables of `#define` can hold any part of the file, such as a whole
  opcode with its `=`, and their names can have any character but spaces (#1352).
- Faster rendering, in particular of the sample playback, and of the filters and
  EQs when nothing modulates them (#1361, #1364, #1366, #1408).
- The delays, and the offsets modulated by CCs, are rounded to the closest sample
  instead of the previous one (#1521).
- The development is now on the `main` branch, which replaces `develop` and
  `master`. Use a tag for the releases (#1507).
- sfizz needs a C++17 compiler, CMake 3.19 and, on Apple systems, macOS 10.15 or
  iOS 13. CMake downloads the dependencies with CPM, or finds them on the system,
  and there are no Git submodules anymore. `generic.mk`, `dpf.mk` and `rack.mk` now
  call CMake. See `BUILDING.md` (#1332).

### Removed

- The C++ API, `sfizz.hpp`. Use the C API, `sfizz.h`, in C++ too: it has the
  same features, and does not depend on the compiler and the standard library
  that built sfizz.
- The deprecated functions of the C API:
  - `sfizz_send_aftertouch`: use `sfizz_send_channel_aftertouch`.
  - `sfizz_send_tempo`: use `sfizz_send_bpm_tempo`, which takes beats per
    minute instead of seconds per beat (`60 / seconds_per_beat`).
  - `sfizz_set_oversampling_factor`, `sfizz_get_oversampling_factor` and the
    type `sfizz_oversampling_factor_t`: they have done nothing since 1.0.
  - `sfizz_enable_logging`, `sfizz_disable_logging` and
    `sfizz_set_logging_prefix`: they did nothing. Subscribe a client to the
    `/log/*` paths with `sfizz_subscribe` instead.
  - `sfizz_set_broadcast_callback`: the engine never sent broadcast messages.
    Subscribe a client to the `/event/*` paths with `sfizz_subscribe` instead.
- `sfizz_export_midnam` (#1417): build the document from the labels, which
  `sfizz_query_instrument` gives. The LV2 plugin of sfizz-plugins has an example.
- These functions of the C API, which had few or no known callers:
  - `sfizz_get_num_bytes`: send the message `/mem/buffers` instead.
  - `sfizz_add_external_definitions` and `sfizz_clear_external_definitions`:
    write `#define` lines before the text given to `sfizz_load_string`.
  - `sfizz_get_num_buffers`, a debugging count.
  - `sfizz_get_callback_breakdown` and the type `sfizz_callback_breakdown_t`:
    time the calls to `sfizz_render_block` instead.
  - `sfizz_get_client_data`: the host gave this pointer to
    `sfizz_create_client`.
  - `sfizz_add_ref`: a synth has one owner, which calls `sfizz_free`.
- The functions of the engine settings, replaced by `sfizz_set_option` and
  `sfizz_get_option` with a path:

  | Removed | Path |
  | --- | --- |
  | `sfizz_set_sample_quality`, `sfizz_get_sample_quality` | `/sample_quality`, or `/freewheeling_sample_quality` for `SFIZZ_PROCESS_FREEWHEELING` |
  | `sfizz_set_oscillator_quality`, `sfizz_get_oscillator_quality` | `/oscillator_quality`, or `/freewheeling_oscillator_quality` |
  | `sfizz_set_tuning_frequency`, `sfizz_get_tuning_frequency` | `/tuning_frequency` |
  | `sfizz_set_scala_root_key`, `sfizz_get_scala_root_key` | `/scala_root_key` |
  | `sfizz_load_stretch_tuning_by_ratio` | `/stretch_tuning` |
  | `sfizz_set_sustain_cancels_release` | `/sustain_cancels_release` |
  | `sfizz_set_legacy_levels`, `sfizz_get_legacy_levels` | `/legacy_levels` |
  | `sfizz_set_minimum_note_duration`, `sfizz_get_minimum_note_duration` | `/minimum_note_duration` |
  | `sfizz_set_volume`, `sfizz_get_volume` | `/volume` |
  | `sfizz_get_num_voices` | `/num_voices` |
  | `sfizz_get_preload_size` | `/preload_size` |

  The type `sfizz_process_mode_t` goes with them.
- The functions of the instrument information, replaced by
  `sfizz_query_instrument` with a path: `sfizz_get_num_regions`
  (`/num_regions`), `sfizz_get_num_preloaded_samples` (`/num_samples`),
  `sfizz_get_num_groups` (`/num_groups`), `sfizz_get_num_masters`
  (`/num_masters`), `sfizz_get_num_curves` (`/num_curves`),
  `sfizz_get_unknown_opcodes` (`/num_unknown_opcodes`, `/unknown_opcode&`),
  `sfizz_get_num_key_labels`, `sfizz_get_key_label_number` and
  `sfizz_get_key_label_text` (`/key&/label`), `sfizz_get_num_cc_labels`,
  `sfizz_get_cc_label_number` and `sfizz_get_cc_label_text` (`/cc&/label`). The
  macro `SFIZZ_OUT_OF_BOUNDS_LABEL_INDEX` goes with them.
- `sfizz_free_memory`: the synth now owns all the texts which it returns.
- The unused file `Oversampler` class and the JACK client's `--oversampling`
  flag and `set_oversampling` command.
- The timings of the engine: the `--log` option of `sfizz_render`, which wrote
  them to a CSV file, and `scripts/performance_report.py`, which plotted them.
  Use a profiler instead.

### Fixed

- A region with several of `sw_last`, `sw_down` and `sw_up` only followed the one that
  changed last. It now plays when all of them allow it (#1522).
- With several LFOs or flex envelopes in a region, a CC on the depth of one of them
  could change the depth of the others (#1513).
- The `trigger=release` regions that a sustain or sostenuto pedal held back now start as
  they do at a note-off: in the order of the file, and choking other notes with
  `off_by`. All the layers play with `note_polyphony`, and they also play if both pedals
  have the same CC (#1529).
- A pedal no longer releases a note whose key is still held, such as one played again
  while the pedal was down. Its `trigger=release` regions play at the note-off.
- A flex envelope whose `egN_sustain` is not one of its points now outputs nothing
  (#1527).
- Choking a note by another one with `off_by` started its `trigger=release` regions,
  as if its key was released. They now only start at its note-off (#1518).
- Notes with `ampeg_dynamic=1` and an `ampeg_delay` never stopped (#1338), and an
  `ampeg_hold` started again all the time (#1358).
- Some notes never stopped after their note-off, and very short loops could crash
  (#1252 by @KKQ-KKQ).
- `loccN` and `hiccN` did not work with the extended CCs that the notes set, such as
  CC131 for the velocity and CC133 for the key (#1337). `lohdccN` and `hihdccN`
  now accept the whole range of CC128, CC136, CC140 and CC141 (#1358).
- A very high pitch, for instance with an envelope, could crash (#1334).
- A region whose `offset` is past the end of its sample is now silent, instead of
  playing its loop (#1345).
- A voice which could not start could crash (#1321 by @geraintluff).
- The `_sv` filters were not stable at high cutoffs (#1414).
- On Windows, samples whose path is longer than 260 characters, has characters out
  of the system code page or differs by its case were not found (#1346).
- AIFF files had a sample rate of 0 in optimized GCC builds (#1459).
- `sfizz_render` wrote silence as -1 instead of 0 in 16-bit files (#1410).
- `sfizz_jack` looped forever at the end of its standard input (#1274 by @acli,
  #1284 by @KKQ-KKQ).
- The priority of the background threads on Android (#1280 by @chucknology).
- After a key was struck again before its note-off, the regions with
  `trigger=first`, `trigger=legato` or a condition on CC134 played as if a note
  was still held.
- The note-off of a choked note postponed its end, by up to
  `/minimum_note_duration` (#1503).
- A CC that moves by one step of a `_stepccN` opcode could crash, with a division by
  zero.
- A `/voice&` message with an index above 2147483647 no longer reads out of
  bounds.
- Loading a file or string again with a relative path looked for its samples and
  includes from the directory of the previous one, and dropped the regions whose
  samples were not there (#1478)
- SFZ files starting with a UTF-8 byte order mark lost their first directive or
  header (sfztools/sfizz-plugins#160)
- The modulations by CC132 used the velocity of the note-on instead of the note-off.
  This seems to be close to the spec but there's no agreement among different
  engines about what to do with this extended CC.
- Filters and EQs ran at 48 kHz in files loaded after setting another sample rate,
  so their frequencies were off: 8% too low at 44.1 kHz, twice too high at 96 kHz
- Tweak SynthMessaging (#1241)
- Fix a ModMatrix bug (#1242)
- Fixed a bug that causes invalid effect output (#1243 by @KKQ-KKQ)
- Support `lotimer/hitimer` on `trigger=release` regions (#1264)
- Changing the CC conditions or triggers of a region, or its pedal, pitch bend,
  aftertouch, program or tempo conditions, with an OSC message now applies from
  the current state of the controllers.
- `lobpm` and `hibpm` compared their bounds with a wrong tempo (30 instead of
  120), and only when the file was loaded: they now follow the tempo of the host
- A tempo, time signature, time position or playback state sent with a delay
  outside of the block crashed
- A sample file replaced on the disk by one with another number of channels
  crashed when it streamed, until the instrument was loaded again. Only what is
  already loaded plays now.
- `trigger=release` regions which span 16 keys or more lost a note if the
  sostenuto pedal held all of their keys
- Regions dropped at load time for a missing sample were left dangling in the
  keyswitch lists and region sets (use-after-free on the next note)
- Data races between synth instances running on different threads: each
  synth now has its own random generators, the SIMD dispatch table, sinc interpolator
  tables and silence wavetable are initialized only once, and the file pool's
  stop flags and shared thread pool are accessed safely.
- ARM and AArch64: the floating-point control register is restored after a
  render, so flush-to-zero no longer leaks into the host thread (from the
  oscairn fork)
- Freewheeling renders (e.g. `sfizz_render`) could play only the preloaded part
  of a sample when the background loading thread was not scheduled in time,
  such as when many renders run in parallel.
- Notes were lost when many of them asked for the same file at once, as the
  loading queue was full (#1388, from the i-gsard-i fork). When freewheeling, the
  files which do not fit in the queue load on the rendering thread (#1396, after a
  look at the novel2430 and oscairn forks).
- A voice could read frames of its sample which were not loaded yet (#1389, from
  the oscairn fork)
- A note that a `delay` starts in a later block skipped the first frame of its
  sample (#1387, from an idea in the txhiago fork)
- Interpolation reads across loop boundaries: taps past the loop end come from
  the loop start, and after a wrap taps before the loop start come from the
  loop end (#1091)
- `loop_crossfade` defaults to 0, as in other players, and `loop_crossfade=0`
  disables the loop crossfade instead of clamping to 1 ms
- Two synths with the same patch could round their modulations differently,
  since a target's sources were summed in hash map order (from the oscairn fork)
- `memcpy` and `memset` were called with null pointers on a buffer's first
  allocation, a copy of an empty buffer, and an OSC message size query
  (undefined behaviour, reported by UBSan; from the oscairn and txhiago forks)
- Integer WavPack samples were widened to 32 bits with a left shift of
  negative values (undefined behaviour; from the oscairn fork)
- AIFF files whose markers have no name lost their loop points, or crashed when
  embedded in an SFZ file
- AIFF and headerless `.audio` samples embedded in an SFZ file could not be
  read, and embedded WavPack samples got a random format and length
- The file pool started its background threads before the members they use
  were constructed (from the oscairn fork)
- Outside x86, the windowed-sinc table lookups read 4-byte aligned float
  pairs through 64-bit pointers (from the oscairn fork)
- Regions whose sample file holds no frames are dropped at load time instead
  of playing a sample whose end frame wrapped to 4294967295, and embedded
  sample data that cannot be read no longer dereferences missing file
  information (found from the Android port of @atsushieno)
- The `strings` effect output NaN when `strings_number` was not a multiple of
  8, or of 4 on processors without AVX
- WAV and AIFF files with a wrong chunk size could be read in an endless loop
  where `long` has 32 bits (Windows, WebAssembly), or have their audio data
  taken for chunks
- The modulations by CC136 (bipolar random) lost their negative half. Its value no
  longer goes through a curve, like the one of the pitch bend.
- `sfizz_get_key_label_text` and `sfizz_get_cc_label_text` returned a pointer to
  freed memory
- Every OSC message allocated memory on the audio thread
- Many MIDI events in a block could allocate memory on the audio thread (#1390, from
  an idea in the geraintluff fork)
- `/cc/slots` did not have the CCs that the effects follow through `param_offset`
- The loop points and wavetable information after 2 GB in a sample file were
  lost where `long` has 32 bits (Windows, WebAssembly)
- On Windows, an SFZ file whose path is not in the system code page could throw
  when it was loaded
- A tempo, time signature, time position or playback state sent with a delay
  applied from the start of the block, and could move the position. It now
  applies at its delay, also for the notes with `sync_beats`.

## [1.2.3] - 2024-01-15

### Added

- Support for curvecc opcodes on v1 EGs (@PythonBlue)
- Support for `lotimer/hitimer` (@essej)

### Changed

- Allow polyphonic aftertouch (cc 130) to respect the note number, which improves e.g. the choking logic (@essej)

### Fixed

- Adjusted the gain compensation on pan stages (@cvde)
- Ensure that voices are cleaned up before being force-reused (@iv-m)
- Fixed a bug in the wavpack wrapper for multichannel files (@KKQ-KKQ)
- Fixed a bug in the way the tuning root was computed (@KKQ-KKQ)
- Fixed a bug where samples would be loaded in RAM twice when using `hint_ram_based=1`
- Fixed a bug where quasi-simultaneous notes would not properly choke each other
- Don't send a note off even if a note was choked by a CC event.

## [1.2.2] - 2023-08-25

### Added

- WavPack support (#1129 by @lucianoiam)

### Changed

- The project has been split into 2 repositories to separate
  the library from the UI/plugins. (#1162)
- Unclamp the cutoff and add OSC queries for the cutoff modifiers (#1100 by @PythonBlue)
- SIMDe update (#1161 #1163)
- Update cpuid, dr_libs and stb_vorbis libraries (#1164)
- Various CMake and CI changes/fixes, also because the repository split
  Minimum CMake version required is now 3.15 for Windows, 3.13 for other systems
- Configurable amount of Control Change messages via CMake' `MIDI_CC_COUNT` variable,
  Config.h is now a generated file
- Update Abseil to 20230125.3 (#1169)

### Fixed

- Crash fix for reloading SFZ: needed to copy preloadCallCount in FilePool
  copy constructors (#1170 by @essej)
- Temporary fixes to build benchmarks and tests (see #1148)
- Fixed FlexEGs shape (#1176 #1177)
- Fixed build on Windows
- Fixed modulation matrix when CC modulations are per voice (#1173 #1179 by @PythonBlue)
- Fixed and reenabled tests
- Modifications to support universal x86_64/ARM builds on macOS (#1183 by @essej)

### Removed

- VCPKG and MinGW CI builds

## [1.2.1] - 2023-04-15

### Globally

#### Added

- macOS installer (#93 #1087)
- This file from Release-Notes.md in wiki.

#### Changed

- Updated bundled dependencies and added more options to use those
  preinstalled in system (#1104 #1117 #1143 #1145 #1149)
- CI: Various updates and fixes for GitHub Actions; removed Travis and Appveyor

### Library

#### Added

- Add LFO frequency as an EG target (#1103)
- New `image_controls` opcode to add a background image on UI' Controls tab (#1156)

#### Fixed

- Disabled temporarily the embedded sample test
- Parse 0-valued note ons as note offs (#1072 #1073)
- Correct a bug with dynamic updates on offed EGs (#2 #1088)
- jack: Wait for CLI thread to finish on quit (#1097)
- Fix libsndfile build and add CI (#1112 #1090)
- Last keyswitches don't change the midi state (#1113 #1074)
- Add section suffix to man pages (#1124)

### UI

#### Added

- HiDPI: Added a Zoom menu in Settings to apply an user' zoom ratio preference
  (#1123 #1153)

#### Changed

- Colored logo button on mouse hover (#1151)
- Centered, full-size background images container (#1152)
- XP style tooltips (#1156)
- Window size has been changed to be compatible with ARIA banks
  (775x335 for image backgrounds) (#1140 #1156)
- The CC knobs rotator and title label have a white color
  on a semi-transparent background in the controls tab (#1156)
- The info tab becomes a dark and semi-transparent overlay dialog above the
  Home tab; both will display the same background image when available (#1156)

### Plugins

#### Added

- Handle LV2 scaleFactor supportedOption (#1153)

#### Fixed

- Added suffix "-multi" to LV2 and VST3. (#1084)
- Fix LV2 manifest when using PSA (#1114)
- Fix 2 bugs in LV2 and VST3 for loads and stores (#1115 #1098)

## [1.2.0] - 2022-02-15

### Major improvements

- The sfizz engine now handles multiple stereo outputs,
  through the `output` opcode. The VST3 and LV2 plugins both have
  a 16-out version (as 8 stereo outs) (#1002)
- The `emscripten` branch allows to run sfizz through WASM
  for your web-oriented needs. An example with WebMidi
  is available at https://sfztools.github.io/sfizz-webaudio/
  (requires a Chromium-based browser),
  with source code at https://github.com/sfztools/sfizz-webaudio.
- sfizz can now parse embedded samples in base64 data (#1041)

### Library

#### Added

- Added `sfizz_send_program_change` and its C++ counterpart.
- Added `sfizz_set_sustain_cancels_release` and its C++ counterpart.
- Support extended CCs 140 and 141 for "keydelta" (#1003)
- Added better support for files that are fully loaded in memory
  and not simply preloaded (#1031)
- Added support for `loprog/hiprog` (#1058)

#### Changed

- The internal midi state is not reset when loading/reloading.
  This means in particular that controls changed on an instrument
  will be kept if you edit the underlying SFZ file (#1002)
- Updated dependent libraries (#1018)
- Negative values for lokey will not disable the region anymore (#1019)
- Choke groups now act through CC switches (#1024)
- `sw_last` is now properly affected by `octave_offset` and `note_offset` (#1039)
- sfizz is now clamping flex EG levels (#1037)

#### Fixed

- Corrected a bug when reloading some files (#1028)
- Corrected mistakes in the shelving filters (#1027)
- Properly read exponential notation in floats (#1036)
- Corrected a bug where long-tailed effects would be cut off (#1050)
- Corrected a bug in the band rejection filters (#1052).
  The `apf_1p` filter still misbehaves and is disabled for now.

#### Deprecated

- `sfizz_enable_logging` and `sfizz_disable_logging`
  (and their C++ counterparts) are deprecated,
  replaced by `sfizz_get_callback_breakdown` which needs to be called
  at the end of a callback by the host (#1034).
  All file writing is handled by the host for logging.

### UI

#### Added

- Added support in the plugin GUI/parameters for the "sustain cancels release"
  behavior of LinuxSampler.

#### Changed

- Updated the GUI option panel for the plugins (#1022)
  and some hints on the tab buttons (#1057)

#### Fixed

- Numpad input is now properly handled (#1053)

### Plugins

#### Added

- In the LV2 plugin, plugin-side automation is now enabled by default
  (which means all SFZ control changes are naturally bound
  to incoming MIDI control changes and not controlled by a plugin parameter).
  You can disable this at build time and show the relevant parameters
  using `SFIZZ_LV2_PSA`. Too many hosts expect their plugins to respond
  to midi messages for things like pedal and volume. (#1054)
- The LV2 plugin now has a string output parameter
  with the CC used by the instrument (#1060)

#### Fixed

- Corrected a crash in some VST3 hosts (#1035)

## [1.1.1] - 2021-11-08 [YANKED]

### Fixed

- Roll back VSTGUI to 4.10.2 to avoid corruption of the UI in some scenarios

## [1.1.0] - 2021-10-23

### Library

#### Added

- Added support for `hint_sustain_cancels_release`, which when activated
  reproduces a LinuxSampler behavior by sustaining already released notes (#898).
  A GUI option should come later.
- Added support for `amp_veltrack_oncc`, `pitch_veltrack_oncc`,
  and `fil_veltrack_oncc` (#938)
- Dynamic EGs are supported for flex EGs (#933 #932 #930)
- Support `_curvecc` for extended CCs (#993)
- Support `lorand` and `hirand` on CC-triggered regions (#997)
- The engine now parses `oscillator=auto` and only enables oscillators
  on short samples with wavetable tags in the WAV metadata (#954)
- Added a polyphony option to `sfizz_render` (#992)
- Added a text interface to `sfizz_jack` (#973)

#### Changed

- Filter resonance can now be negative (#919)
- The JACK and PureData clients can use custom importers (#926)
- Polyphony groups can have negative indices (#934)
- Parse `lokey=-1` as `hikey=-1` (#941)
- Since the default build of the LV2 plugin is not statically linked against
  libsndfile, the distribution license is changed to the ISC license (#943)

#### Fixed

- Fixed a bug which could prevent parameters to be automated in Ardour (#893)
- Fixed a bug where high definition CC,
  crossfade or aftertouch events could be ignored (#855 #896)
- Resetting all controllers will now reset them to their default,
  instead of 0 (#905)
- Fix `off_by` behavior with long-releasing notes (#972)
- Improved the preloading for monolithic wave files (#935)
- The DecentSampler importer now better translates the loop modes (#981)
- CC-triggered voices can be cut off by polyphony groups (#917)
- Allow building on MacOS 10.9 (#990)
- Corrected a bug where octave and note offset
  were not reset upon loading a new file (#994)
- Corrected a bug where CC-triggered voices could generate note-offs
  when cut by a polyphony group (#998)
- Added man pages for `sfizz_render` and `sfizz_jack`, plus jack client fix (#999)
- Various build system improvements for different platforms
  (#957 #958 #964 #967 #968 #989 #978 #942 #921 #920 #902 #849 #850 #856 #1001)

### UI

#### Added

- Added a GUI volume meter (#859)
- It is now possible to enter values for CCs on the plugin GUI
  by double clicking on the CC knob (#945).
  A high-resolution input option is also available on a right click.

#### Fixed

- Respect the editor set for sfz files on MacOS (#925)

### Plugins

#### Added

- Added a Puredata plugin (#869 #873 #874)
- Implement support for VST3 keyswitch and midi note names (#877 #876)

#### Fixed

- Corrected a bug for the LV2 plugin when used in the Ardour DAW (#924)
- Even when plugin-side automation is disabled (through `SFIZZ_LV2_PSA`),
  sustain and sostenuto CC events will still go through to the plugin to improve
  the user experience on hosts that do not support automatic mapping of control
  ports to midi events through the LV2 `midi:binding` extension (#963).
- Fixed a bug that could hang the background thread in the VST plugin
  (#984 #865 #864)
- The current keyswitch is properly saved and restored with the plugin state (#961)
- Improved the X11 runloop (#986)
- Corrected a bug which prevented VST3 or LV2 plugins
  to be loaded by the Ardour DAW (#995)

## [1.0.0] - 2021-04-16

- SFZ v1 is virtually supported except for a handful of opcodes.
  Please check https://sfztools.github.io/sfizz/development/status/
  for the up-to-date status of opcode support.
- It is now possible to build sfizz without relying on libsndfile,
  using a set of libraries. This is now the default build mode.
  Building with libsndfile can be enabled at configure time.
- The library and plugins can now load DecentSampler files,
  and could accomodate other formats.
- CCs, keyswitch range, key ranges and active keyswitch
  are now displayed in the editor for all plugins.
  There has been a lot of UI work to make it more practical to use.
- There is an OSC interface in the library, which allows to have introspection
  into the currently loaded file, the state of CCs/keyswitches,
  and also set some parameters for loaded regions.

### Library

#### Added

- Added documentation in the API calls to make clear
  that sample-accurate triggering of voice requires
  messages to be sent in order. The VST plugin in particular
  did not respect this and has been updated.
- There are new HD (float) versions of API calls for note and CC events.
- Added an info panel in the plugin UI
  (#793 #792 #791 #789 #788 #787 #782 #779 #773)
- Support DecentSampler and a generic importer for other formats (#725 #715 #680)
- Add high-definition versions of the API calls (#820)
- Support polyphonic aftertouch events, triggers and targets (#809 #764)
- Support monophonic aftertouch events, triggers and targets (#765 #630 )
- It is now possible to change some parameters of the regions
  after loading the file through the OSC interface (#761)
- Added modulation targets for amplitude, pan, width, position, pitch and volume (#760)
- Support CC modifiers for `end`, `loop_start` and `loop_end` (#752)
- Support CC modifiers for LFO targets (#753)
- Support SFZ v1 extended CCs (#747)
- Implement the sostenuto logic (#739)
- Added CC modulation for `depth` targets (#730)
- Implement v1 LFOs (#693)
- Support `count` and `loop_count` (#654)
- Support `delay_oncc` (#653)
- Support `sw_vel` (#650)
- Added windowed sinc interpolation for `sample_quality` from 3 to 10 (#609)
- Support `lfoN_beats` (#553)
- Add region and voice introspection to the OSC interface (#555)
- Add an alternative to libsndfile (#482 #534 #535 #536)
- Support disjoint keyswitch ranges, as well as `sw_lolast` and `sw_hilast` (#526)

#### Changed

- The ABI is broken, leading to a major version change.
- Thread-safety now has to be handled externally.
  The API has been updated to provide a concurrency spec.
- The current version of the internal oversampling factor was too unstable
  and has been disabled for the time being. The API and plugin parameters
  are staying for compatibility. A more robust implementation should come soon.
- A new `bpmTempo` method has been added to pass tempo as beats-per-minute
  rather than seconds per beat.
  The previous version is deprecated.
- `aftertouch` is renamed as `channel_aftertouch` (for C)
  and `channelAftertouch` (for C++) throughout the API
  to be more consistent with `polyAftertouch`.
- The C++ standard is set to 14 if you build the UI on LV2,
  or if you build the VST version. This will likely increase to 17 shortly
  due to the dependency on VSTGUI. The ui-less LV2 plugin and the library
  remain C++11 compatible.
  Note that windows builds already use C++17 on all targets. (#795)
- The library uses an Hermite interpolation by default (#828 #829)
- Corrected a bug where regions with long release envelopes
  would not stop on sample ending (#811)
- Update abseil and ghc::filesystem (#780), the tunings library from Surge
  (#785), catch2 (#711)
- Improve the choking logic to match the spec and other implementations (#778)
- Refactored opcode reading and storing (#748 #727 #721 #722 #720 #700 #559)
- Filter/EQ parameters are clamped even with modulation (#701 #699)
- Delay envelope start by the voice delay (#655 #432)
- Allow parsing of some badly formed files files (#600)
- Match ARIA's LFOs (#613)
- Improve the Hermite interpolation (#597)
- Enable fast-math on MSVC (#567)

#### Fixed

- Fix an error where sample indices could wrap for massive pitch modulations
  (#825 #751)
- Small files with only zeroes are considered as `*silence` (#831)
- Corrected a regression where sfizz would stop loading the SFZ file
  if some sample files cannot be loaded (#806)
- Fix the parser to support sharp (#) symbols in file names (#746)
- Improved the ADSR transitions from decay to sustain, and from release to 0 (#734 #373)
- Reset the smoothers if the playhead moved (#731 #710 #382)
- Corrected a bug where the first sample was ignored on playback (#732 #394)
- If the sustain level is low enough the envelope is set to free-run (#723, #676)
- Fix loop crossfades when the loop starts early in the sample (#718)
- Fix random generators to match ARIA's behavior (#719)
- Fix corruption appearing in some sample libraries (#717 #695)
- Smoothers are now linear (#713 #714 #703)
- Fix a bug where the sample rate was not propagated properly to the flex EGs (#683)
- Fix `note_polyphony` choking (#634 #529)
- Respect the `end` opcode (#618)
- Fix allocations that may happen on the RT thread (#621)
- Fix the polyphony manager when the engine polyphony is changed
  after a file is loaded (#619)
- Avoid reloading invalid files (#614)
- Update AtomicQueue to correct a bug (#583)
- Fix crashes when building with libsndfile (#542 #543)
- Properly pad and align the wav files upon reading (#538)
- Handle gracefully having a different `sw_default` in a region (#531)

### UI

#### Added

- UI improvements and tweaks, adding themability in particular (#826 #824 #822
  #821 #819 #818 #816 #812 #799 #743 #691 #674 #673 #672 #670 #662 #661 #656)
- Show the current keyswitch on the editor and the virtual keybnoard (#665 #657)
- Added a button to reset the scala file to default (#660)
- The plugins now display an image through the `image` opcode (#770)

#### Changed

- Improve font handling (#669 #622)
- Improve file handling in the UI (#645 #659 #658)
  and enable the use of a "default user directory" or environment variable.
  This also allows the plugin to "find" missing sfz files
  in a different environment (#644 #581 #572 #532)
- Update VST to 3.7.2 (#798)

### Plugins

#### Added

- Added the option to build a VST2 version of sfizz
  if you have the SDK available (#708)

#### Changed

- Order VST events (#810 #803)

#### Fixed

- Fix corruptions and crashes that happened in the LV2 plugin (#794 #668 #557)
- The internal controllers of sfizz are now presented as parameters
  in the LV2 plugin. Experimental midi binding is also active on them. By default
  the "direct" midi input is disabled and you need to map to the parameters.
  A compile-time option is available to re-enable the midi input. (#776)
- Fix crashes in the VST plugin (#709 #702 #681 #625)
- Enable checking if file changed even when the transport is not running (#712 #689)
- The Mac builds are now signed (#550 #552)

#### Removed

- Remove automation from un-automatable parameters in the VST plugin (#814)

## [0.5.1] - 2020-10-25 [YANKED]

### Fixed

- Corrected race conditions that appeared with the new thread and file pools
  (#507 #508 #514 #521)
- Take the internal oversampling factor into account for loop points,
  and solve an issue where loop points specified in sfz files
  were not taken into account (#506)
- Fix an implementation error for the internal hash function
  when applied on a single byte (#512)
- Knobs are linear in the AU plugin (#517)
- Fix a crash in VSTGUI (#520)
- Fix the resource path in the LV2 plugin under windows (#524)
- Add MacOS make install rules (#525)

## [0.5.0] - 2020-10-15

### Major improvements

#### Added

- Added basic support for Flex EGs (#388) as modulation sources (targets to come)
- Added basic support for LFOs (#338)  as modulation sources (targets to come)
- EGs and LFOs can now target EQs and filters (#424)
- A new GUI has been added and is common to the LV2 and VST plugin
  (#397 #404 #419 #489 #492 #495 #496 #497)
  still mostly work in progress, more to come!
- Provided build systems to use sfizz with the VCV-Rack SDK
  and the DISTRHO Plugin Framework

### Library

#### Added

- Added API support for setting the playback state,
  time position and signature (#354)
- The API documentation on the sfizz's website has been streamlined alot !
- Added support for `sustain_lo` (#327)
- Audio files are now read incrementally, improving the availability under load (#294)
- Added support for effect types `reverb`, `disto`, `gate` and `comp`
- Added support for `off_time` and complete support for `off_mode`.
  The voice stealing logic was improved to take into account `polyphony`,
  `note_polyphony` and `group_polyphony` properly (#349 #352 #393 #413 #414 #467).
  Note that this support is also available for the engine polyphony.
  In this case, some additional voice will take over for the release duration (#477).
- Support for `offset_cc` (#385)
- `sfizz_render` now supports a `--quality` switch,
  which acts like the `sample_quality` opcode (#408)
- `pitch_keycenter=sample` is now taken into account (#362)
- Support `oscillator_detunecc` (#434)
- Support basic FM synthesis for oscillator regions (#436)
- Support `hint_ram_loading` for loading the whole samples in RAM (#353)
- Support for `loop_crossfade` (#464)
- Improve the filter shortcut path (#336)

#### Changed

- The voice stealing is now configurable using `hint_stealing`,
  with possible values as `first`, `oldest` (default), and `envelope_and_age`.
  The latter is the more CPU-consuming version which requires to follow
  the envelope of each voice to kill low-volume ones preferably.
  Note that the voice stealing continue to kill all voices
  started on the same event by default (i.e. all layers of the same note). (#344 #384 #353)
- `sfizz` now internally uses a modulation matrix to link
  all modulation sources (CC, LFOs, and EGs) and targets (#335 #351 #386)
- The wavetable quality has been improved (#347)
- Loading probable wavetable files, or wav files containing wavetable metadata
  now sets `oscillator=on` on the region (#431)
- The default `sample_quality` was put back to 1 for live playing and 2 for freewheeling (#405)
- Improve the file loading logic to keep files in memory
  for a short while in case they get reused (#425)
- Improved the release logic in many cases (#324 #414 #413)
- Set the level of the `*noise` generator to match ARIA's (#429)

#### Fixed

- CC 7, 10 and 11 are now linked by default to pan, volume and expression (#475)
- All phase-related opcodes in sfizz now use the 0->1 convention,
  as does ARIA/Sforzando, instead of the 0->360 convention (#499)
- Fix an unwanted copy in the realtime thread (#334)
- Fix the default `ampeg_attack` and `ampeg_release` to avoid clicks (#437)
- Corrected a race condition in freewheeling mode (#500)
- Fixed a potential non-realtime operation in the realtime thread (#498)
- Fix a bug when using a larger internal oversampling for regions
  with an `offset` value (#469)
- Fix an issue when loops occured more than once in a block (#462)
- Increase the range of the clamping on amplitude (#468) and pitch (#474)
- Fix CC modulations with their source depth set to 0 (#475)
- Fix an overshoot for crazily large cutoff values (#478); cutoffs are now clamped
- Fix the MIDNAM output for the case where extended CCs are used (#420)
- Fixed a bug where release voices where not ignored on self-mask search (#348)
- Fixed `amp_veltrack` behavior (#371)
- Fix the ADSRH envelope release rate (#376)
- Fixed an error for files where the loop spans the entire file (#378)
- Fixed `sustain_cc` behavior (#377)
- Match the default volumes with ARIA (#381)
- Properly set the `loop_mode` for release regions (#379)
- Regions with `end=0` are now properly disabled (#380)
- Fix `fil_random` to be bipolar (#452)
- The `sequence` order now properly starts at 1 (#451)
- Fix an issue on Flush to Zero on some ARM platforms (#455)
- Fix `pitch_veltrack` (#461)
- Opcode values now properly stop at the `<` character (#439)
- Fix various build errors and issues on all platforms
  (#345 #401 #400 #399 #417 #447 #449 #443 #453 #456 #459 #471 #484 #487 #488 #491)
- Existing and known CC values are now correctly taken into account for modulations (#421)
- Fix various performance regressions and improved performance
  especially on ARM builds (#410 #412 #415 #426)

### UI

#### Added

- The file dialog initial directory is now the root of the current loaded file (#428)

### Plugins

#### Added

- A new output port for active voices has been added in the LV2 plugin (#321)

#### Fixed

- Support for `atom:Blank` atoms in the LV2 plugin (#363)

## [0.4.0] - 2020-07-24

### Major improvements

#### Added

- Added support for polynomial resamples and `sample_quality` opcodes (#238 #267).
  The engine now defaults to a value of `2` for this opcode,
  which is more intensive than the original linear interpolation resampler
  but provides a better quality. Added support for better resampling algorithms
  also in the wavetables via `oscillator_quality` (#287).
- Support `_curvecc` and `_stepcc` opcodes (#166 #155 #77)
  as well as `_smoothcc` opcodes (#181 #48 #22 #153 #297 #285)
- Added support and API for Scala tuning files in the engine and the plugins
  (#253 #268 #282)

### Library

#### Added

- Added API calls to set `$variable` define values prior to loading an SFZ file
  (#168 #119 #130)
- Added API calls to get key labels and cc labels
  defined by `label_key` and `label_cc` (#174)
- Added an API call to load an sfz file as an `std::string` or `const char*` (#217)
- Added API calls for Scala files and tunings (#253)
- Added high-definition floating point CC API calls (#244)
- Added API calls to change the default resampling quality (#267 #238)
- Added support for unison oscillators (#161)
- Support for the `polyphony` opcode at all levels (#171 #275),
  as well as `note_polyphony`. The `group=` polyphony is also more flexible
  and can be defined anywhere.
- Added support for `offset_cc` (#170 #159)
- Added support for `direction=reverse` (#185 #179)
- Added support to label the keys using a `label_key` opcode.
  This is not really standard yet, but it is now integrated in the LV2 plugin
  to advertise the names in the MIDNAM file and possibly change their labels
  in hosts that support it. (#174 #154)
- Added support for block comments `/* */` in the parser (#196 #195)
- Added a `sfizz_render` client in tree; you can build it with the make target
  `sfizz_render` if the `SFIZZ_RENDER` CMake variable is set to `ON`. (#200 #201 #206)
- Add support to integrate sfizz in DPF plugins (#216)
- Added support for the `set_hdcc` opcodes and overall added the ability
  to support floating-point CCs from the API (#233 #232 #244)
- Added support for FLAC loops (#242 #229)
- Add headers and group sources in the CMake project for integration with e.g. Qt (#312)
- Support flat notes parsed as string values (#291 #289)

#### Fixed

- Solved some issues with DSmolken's drumkits related to the ampeg envelope (#172)
- An exception problem was thrown if an sfz file was deleted (#182 #184)
- Improved the filter stability (#198 #199 #210)
- Handle `USE_LIBCPP` properly on configure (#203)
- Fix the handling of loop markers if sample `end=` is present (#202 #204)
- Handle note on with 0 velocity as note offs in the jack client (#208 #211)
- Solved an issue with super short files (#215)
- Fixed some parsing issues with `$variables` (#230)
- Process `$` expansions in `#include` (#247)
- Change the default build type to `RelWithDebInfo` (#249)
- Improve the note stealing algorithm (#214);
  note that this is still very much a work in progress since many heuristics
  are in play here. Feel free to report misbehavior
  regarding note stealing as we improve this regularly.
- Corrected a bug with SFZ v1 `velcurve` (#263)
- Properly support the `off_by=-1` opcode to correctly reset the value. (#235)
- Ignore garbage values following e.g. a key number in opcode values
  (as in `key=64Garbage` -> `key=64`) (#263)
- `ampeg_****_onccXX` modifiers now properly consider multiple CC modifiers
  (#300 #167)
- Trigger on CC does not require disabling the key triggering through e.g. `key=-1` (#315)
- Improved handling of `release_key` (#298); still not perfect, if the region
  spans multiple key and multiple notes happened with the pedal down,
  only a single voice will start.
- Corrected a parsing issue when `$variables` were part of an opcode name (#328)
- Various other plumbing changes

### Plugins

#### Added

- Added an AudioUnit target (#224)
- Support the `mapPath` feature of the LV2 specifications,
  for tentatively better portability in plugin states (#303)
- New instances of the sfizz LV2 plugin will now load a default
  `*sine` instrument (#283)

#### Fixed

- Properly bundle the `dylib` for macOS (#188)
- Corrected a stack smashing bug in the LV2 plugin (#226)
- Properly advertise the VST plugin parameters (#241)
- Corrected some errors with null-terminated atoms in the LV2 plugin (#269)
- Properly read the LV2 option list until the end (#323, by @atsushieno)

## [0.3.2] - 2020-04-03

### Added

- Added an experimental support for `make uninstall` (#118, #120)
- Add the autopan (#105), width, rectifier, gain, limiter (#131),
  and string resonator (#143) effects
- Curves are now registered within the synth but cannot be referenced yet (#96)
- Added a "panic button" API that kills voices (#122)
- Added support for more generators using wavetables (#61)
- Added support for the `oscillator` opcode, to create generators from files (#128)
- Added support for `note_polyphony`, `polyphony`, and `note_selfmask` (#142)
- Added support for `pitch_cc` and `tune_cc` modifiers (#142)

### Changed

- sfizz now builds down to gcc-4.9 with stricter C++11 compliance.
  The main release builds use C++17 mode on newer compilers (#111, #110)
- Upstream libraries updates (abseil, filesystem and atomic_queue) (#121)
- The logging API can be used to set a log filename (a6cbb48)
- Reworked the parser; the new one is more efficient,
  and can indicate error/warning ranges (#130)
- The VST plugin now reloads the file automatically, like the LV2 plugin (#139)
- The max number of CCs was increased to 512,
  to accomodate some libraries that use cc300 modifiers.
- The engine uses floating point values internally for midi events (#137);
  this prepares it for high-resolution midi down the line.
- The modifier support was overhauled;
  all regions can now have multiple CCs modifying the same target (#142).
- Improved performance of the amplitude stage gain of the rendering process (#145)
- The VST3 are now a submodule; more architecture targets have been added
  (#158, #147, patch proposed by @hexdump0815)

### Fixed

- Corrected a bug where the VST plugin got recreated needlessly in some hosts (#122)
- Corrected a potential overflow for CC names (930bfdf)
- Generators using wavetables are now correctly tuned (#126)
- The stereo panning stage of the process was corrected;
  width is now set to 100% by default as it should,
  and panning is properly applied (1faa7f, b55171, #133)
- Corrected errors in the performance report script related to display values
  (file names and histogram range)
- Fixes some realtime synchronization issues in the VST (#140)
- Corrected bugs and differences with Cakewalk/ARIA in the ADSR envelope (#136, #129)

## [0.3.1] - 2020-03-14

### Added

- Added a VST3 plug-in front-end to the library. It is still quite experimental
  and suffers from problems that stem from the VST3 SDK itself. (#99)
- Added effect buses and processing. There is a "lofi" effect available for now,
  as well as the same filters and EQs you can apply on the regions.
  More will come soon! (#84)
- Added a script to parse and render the timings.
  This can help tracking performance issues and regressions. (#89)

### Fixed

- Various fixups, performance improvements, and CI updates.

## [0.3.0] - 2020-02-29

### Added

- Added filter and EQ handling (the `filN_...` and `eqN_...` opcodes).
  There are also no limits to the amount of filters and EQs you can slap
  on each region beyond your CPU. Most if not all of the relevant filter types
  from the SFZ v2 spec are supported.
- Added a new command-line option for the JACK client
  to set the client's name (#75, #76).
- Added initial MIDNAM support (#79).
  The MIDNAM shows the named CCs in the SFZ file for now.
- Added fine timings within the callbacks for performance improvements
  and regression testing (#65).
- Added a crude `*noise` generator. This generator is a bit expensive
  for what it does but it's mostly useful to test the filters.

### Changed

- Reworked the parsing code for faster dispatching and better handling
  of complex opcodes with multiple parameters in their opcode name (#40).
- Reworked the panning and stereo image process.
  The new process uses tabulated functions and avoid expensive calls
  to compute sine and cosine functions (#47, #56).

### Fixed

- Corrected a bug with Ardour where saving a session with no file loaded
  would crash on reopening.
- Corrected a bug where voices triggered on key off would never end
  and fill up the polyphony (#63).
- Improved and completed CI on all platforms.

## [v0.2.0] - 2020-01-30

First version not depending on SFZero / JUCE,
becoming a library to be used in other projects, plus a LV2 plugin.

### Added

- Added an LV2 plugin version.
- Added support for pitch bends (#6)
  as well as pitch-bend activation for regions (`lobend` and `hibend` opcodes).
- Added dynamic updates for the current modifiers
  (panning, stereo image, volume and amplitude mainly) (#19, #28)
- Added timing for callbacks and file loading times.
- Added a windows build process for both the shared library and the LV2.
  `sfizz` now builds on all major platforms.

### Changed

- The parser now falls back to case-insensitive search if it doesn't find
  the sample file in its current path (#28),
  so that the behavior of SFZ libraries on case-sensitive filesystems
  will match Windows and macOS default case-insensitive filesystems.
- The file now reload automatically on file change,
  and you can force a reload if necessary (#17).

### Fixed

- Corrected a bug where memory would be read past the end of the file in memory,
  generating artifacts.
- Corrected a bug where the real-time queue handling background loading
  of the voices would fail spuriously.
- Corrected a bug where in the LV2 plugin the unknown opcode list was truncated (#18).
- The JACK client will warn you instead of crashing
  if you do not give it a file to load (#27).

## [v0.1.0] - 2019-05-30

- Initial release, based on SFZero and JUCE.


[1]: https://keepachangelog.com/en/1.0.0/
[2]: https://semver.org/spec/v2.0.0.html

[Unreleased]: https://github.com/sfztools/sfizz/compare/1.2.3...HEAD
[1.2.3]:  https://github.com/sfztools/sfizz/compare/1.2.2...1.2.3
[1.2.2]:  https://github.com/sfztools/sfizz/compare/1.2.1...1.2.2
[1.2.1]:  https://github.com/sfztools/sfizz/compare/1.2.0...1.2.1
[1.2.0]:  https://github.com/sfztools/sfizz/compare/1.1.1...1.2.0
[1.1.1]:  https://github.com/sfztools/sfizz/compare/1.1.0...1.1.1
[1.1.0]:  https://github.com/sfztools/sfizz/compare/1.0.0...1.1.0
[1.0.0]:  https://github.com/sfztools/sfizz/compare/0.5.1...1.0.0
[0.5.1]:  https://github.com/sfztools/sfizz/compare/0.5.0...0.5.1
[0.5.0]:  https://github.com/sfztools/sfizz/compare/0.4.0...0.5.0
[0.4.0]:  https://github.com/sfztools/sfizz/compare/0.3.2...0.4.0
[0.3.2]:  https://github.com/sfztools/sfizz/compare/0.3.1...0.3.2
[0.3.1]:  https://github.com/sfztools/sfizz/compare/0.3.0...0.3.1
[0.3.0]:  https://github.com/sfztools/sfizz/compare/v0.2.0...0.3.0
[v0.2.0]: https://github.com/sfztools/sfizz/commits/v0.2.0
[v0.1.0]: https://github.com/sfztools/sfizz-juce/releases/tag/v0.1.0-beta.2
