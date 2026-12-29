# Opcode coverage

Snapshot: 2026-12-17.

Coverage of the SFZ specification opcodes by the sfizz parser, derived from
the `case hash(...)` / `case_any_*()` handlers in `src/sfizz` (aliases from
`OpcodeCleanup.re` applied), compared against the opcode list published at
[sfzformat.com](https://sfzformat.com/opcodes/) (source: `sfzformat/sfzformat.github.io`,
`data/sfz/syntax.yml`). Regenerate with `python3 scripts/opcode_coverage.py --markdown devtools/opcode-coverage.md`.

- Spec opcodes (normalized): 782
- Covered: 373 (48%)
- Missing: 409

## SFZ v1: 125/127 covered

Missing: `sync_beats`, `sync_offset`

## SFZ v2: 117/288 covered

Missing: `amp_attack`, `amp_decay`, `amp_delay`, `amp_hold`, `amp_release`, `amp_sustain`, `bend_stepdown`, `bend_stepup`, `bypass_onccN`, `cutoff_curveccN`, `cutoff_onccN`, `cutoff_random`, `cutoff_smoothccN`, `cutoff_stepccN`, `delay_beats`, `delay_cutoff`, `delay_damphi`, `delay_damplo`, `delay_dry`, `delay_feedback`, `delay_filter`, `delay_input`, `delay_levelc`, `delay_levell`, `delay_levelr`, `delay_lfofreq`, `delay_moddepth`, `delay_mode`, `delay_panc`, `delay_panl`, `delay_panr`, `delay_resonance`, `delay_samples`, `delay_spread`, `delay_syncc_onccN`, `delay_syncl_onccN`, `delay_syncr_onccN`, `delay_time_tap`, `delay_timec`, `delay_timel`, `delay_timer`, `delay_wet`, `dsp_order`, `egN_bitred`, `egN_curveX`, `egN_cutoff`, `egN_decim`, `egN_depth_lfoX`, `egN_depthadd_lfoX`, `egN_driveshape`, `egN_eqXbw`, `egN_eqXfreq`, `egN_eqXgain`, `egN_freq_lfoX`, `egN_levelX`, `egN_loop`, `egN_loop_count`, `egN_noiselevel`, `egN_noisestep`, `egN_noisetone`, `egN_pan_curve`, `egN_points`, `egN_rectify`, `egN_resonance`, `egN_ringmod`, `egN_shapeX`, `egN_timeX`, `eqN_bw_onccX`, `eqN_freq_onccX`, `eqN_gain_onccX`, `fil_attack`, `fil_decay`, `fil_delay`, `fil_depth`, `fil_hold`, `fil_release`, `fil_sustain`, `gain_onccN`, `gate_onccN`, `internal`, `lfoN_bitred`, `lfoN_cutoff`, `lfoN_decim`, `lfoN_depth_lfoX`, `lfoN_depthadd_lfoX`, `lfoN_drive`, `lfoN_eqXbw`, `lfoN_eqXfreq`, `lfoN_eqXgain`, `lfoN_freq_lfoX`, `lfoN_noiselevel`, `lfoN_noisestep`, `lfoN_noisetone`, `lfoN_resonance`, `lfoN_smooth`, `lfoN_stepX`, `lfoN_wave`, `load_end`, `load_mode`, `load_start`, `loop_tune`, `loop_type`, `mdN`, `noise_filter`, `noise_level`, `noise_step`, `noise_stereo`, `noise_tone`, `oscillator_table_size`, `pan_curveccN`, `pan_keycenter`, `pan_keytrack`, `pan_onccN`, `pan_smoothccN`, `pan_stepccN`, `pan_veltrack`, `phase`, `phaser_depth`, `phaser_feedback`, `phaser_freq`, `phaser_phase_onccN`, `phaser_stages`, `phaser_waveform`, `phaser_wet`, `pitch_attack`, `pitch_curveccN`, `pitch_decay`, `pitch_delay`, `pitch_depth`, `pitch_hold`, `pitch_onccN`, `pitch_release`, `pitch_smoothccN`, `pitch_stepccN`, `pitch_sustain`, `resonance_curveccN`, `resonance_onccN`, `resonance_smoothccN`, `resonance_stepccN`, `reverse_hiccN`, `reverse_loccN`, `sample_fadeout`, `static_cyclic_level`, `static_cyclic_time`, `static_filter`, `static_level`, `static_random_level`, `static_random_maxtime`, `static_random_mintime`, `static_stereo`, `static_tone`, `stop_beats`, `stop_hiccN`, `stop_loccN`, `strings_wet_onccN`, `tdfir_dry`, `tdfir_gain`, `tdfir_impulse`, `tdfir_wet`, `type`, `vNNN`, `volume_curveccN`, `volume_onccN`, `volume_smoothccN`, `volume_stepccN`, `waveguide`, `width_curveccN`, `width_onccN`, `width_smoothccN`, `width_stepccN`

## ARIA: 89/154 covered

Missing: `*_mod`, `amp_veltrack_random`, `curve_index`, `cutoffN_random`, `delay_beats_curveccN`, `delay_beats_onccN`, `delay_beats_random`, `egN_sample_dyn_paramX`, `eqN_dynamic`, `eqN_mode`, `filN_mode`, `fil_mode`, `global_label`, `global_tune`, `group_label`, `group_tune`, `lfoN_freq_lfoX_onccY`, `lfoN_offset`, `lfoN_ratio`, `lfoN_sample_dyn_paramX`, `lfoN_scale`, `lfoN_waveX`, `lfoN_wave_onccX`, `loop_end_offset`, `looptune`, `looptype`, `master_label`, `master_tune`, `off_curve`, `off_shape`, `offset_mode`, `on_hihdccN`, `on_lohdccN`, `pan_ccN`, `pan_random`, `param_offset`, `polyphony_group`, `polyphony_stealing`, `position_curveccN`, `position_keycenter`, `position_keytrack`, `position_onccN`, `position_random`, `position_smoothccN`, `position_stepccN`, `position_veltrack`, `region_label`, `resonanceN_random`, `resonance_random`, `rt_decayN`, `rt_decayN_time`, `sample_dyn_paramN`, `stop_hihdccN`, `stop_lohdccN`, `sw_note_offset`, `sw_octave_offset`, `tune_ccN`, `tune_curveccN`, `tune_onccN`, `tune_smoothccN`, `tune_stepccN`, `varNN_*`, `varNN_mod`, `vendor_specific`
