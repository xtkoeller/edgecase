# Polish Pass 4.3 — Full-Stereo Spatial SFX, Procedural Robot Announcer & Adaptive Electro-Synth Music Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Upgrade Edgecase's audio stack to a 48 kHz stereo spatial SFX engine, procedural formant-vocoder robot announcer, data-driven *Hotline Miami*/*deadmau5*-inspired adaptive electro-synth music engine with `data/music/*.json` persistence, persistent `edgecase_audio.json` settings in both menus, and a Studio-only `"Music"` tab + 16-step scale-locked timeline editor.

**Architecture:** Strictly `app/`-only (`sim/` and `net/` untouched). Three zero-allocation, headlessly testable DSP modules inside `edgecase_app_core` (`app/audio`, `app/voice_synth`, `app/music_synth`) feed one 48 kHz stereo SDL3 callback, driven by a pure `MatchAudioDirector` state machine reading `SessionController::latest_confirmed_state()`, with JSON persistence (`app/audio_config`, `app/music_io`) and an optional Studio Music Editor (`app/music_editor_ui`, compiled only when `EDGECASE_BUILD_STUDIO=ON`).

**Tech Stack:** C++20, SDL3 `release-3.2.30` AudioStream (`SDL_AUDIO_F32`, 2 ch, 48 kHz), Dear ImGui `v1.91.9b`, `nlohmann/json` `v3.12.0`, CMake / CTest.

**Spec:** [2026-12-22-polish-4-3-stereo-audio-voice-music-design.md](file:///d:/EDGECASE/docs/superpowers/specs/2026-12-22-polish-4-3-stereo-audio-voice-music-design.md)

## Global Constraints

- **Strictly `app/`-only:** Zero modifications to `sim/` or `net/`; GPU smoke checksum `0x982B3902D5DF46CE` stays bit-exact (`desyncs=0 gl_err=0`).
- **Zero new third-party deps & zero external audio files:** Only SDL3 audio, C++20 STL, and `nlohmann/json`.
- **Zero third-party brand terms:** `BRAND_SCAN_ZERO_HITS` across all UI strings, track titles, code, comments, and tests.
- **Real-time callback safety:** Zero heap allocations inside `mix_stereo_frames` / `sdl_audio_callback`; all samples strictly finite in `[-1.0f, 1.0f]`.
- **Headless test link boundary:** `edgecase_app_helpers_tests` links `edgecase_app_core` (no ImGui). All audio settings, DSP engines, `MatchAudioDirector`, JSON IO, and pure music-editor note/step helpers live in `edgecase_app_core` without including `<imgui.h>`.
- **Zero project warnings** across all 4 CMake configs (`Debug STUDIO=ON`, `Release STUDIO=ON`, `Release STUDIO=OFF`, `Release APP=OFF`).
- **Existing test compatibility:** `test_feel_audio_state_diff_triggers_and_dsp_bounds` stays green unmodified (`music_playing_` starts `false` until activated; `set_muted(true)` outputs immediate `0.0f`).

## Review Focus

1. **Extreme / hostile DSP parameters & saturation:** NaN/Inf/out-of-range BPM, resonance Q, echo mix, and simultaneous 32-voice SFX + announcer + Climax beat drop must sanitize cleanly and output strictly finite samples in `[-1.0f, 1.0f]` (pinned in Tasks 1 & 2).
2. **Mid-playback track swaps & live `MusicTrackDef` edits:** Switching `MusicTrackId` or mutating steps/BPM/mutes mid-loop must stay click-free, never index out of delay bounds, and mirror edits immediately across all 5 adaptive modes (pinned in Task 2).
3. **Partial / corrupt JSON configs:** Corrupt, truncated, or partial `edgecase_audio.json` and `data/music/*.json` must never crash; `load_music_track_file` must overlay present fields onto caller's pre-populated factory preset and leave `out_def` untouched on parse failure (pinned in Tasks 1 & 2).
4. **Online rollback & final-KO announcer races:** Speculative `alive_count <= 1 && !match_over` must suppress `"KO!"` without prematurely firing `"GAME!"`; confirmed `match_over` must fire `"GAME!"` once and enter `Victory`; 2P 1-stock matches must open in `Normal` and only hit `Climax` at `>= 70%` (pinned in Task 3).
5. **Studio vs. Player Client isolation (`STUDIO=OFF` & `APP=OFF`):** `app/music_editor_ui.cpp` must be excluded completely from `EDGECASE_BUILD_STUDIO=OFF` while Player Client still loads `data/music/*.json` and saves `edgecase_audio.json`; `EDGECASE_BUILD_APP=OFF` server build must stay green with zero SDL dependencies (pinned in Task 4 & final 4-config gate).

---

### Task 1: Stereo Spatial SFX Engine & Persistent `edgecase_audio.json` Config

**Files:**
- Create: `app/audio_config.hpp`, `app/audio_config.cpp`
- Modify: `app/audio.hpp`, `app/audio.cpp`, `app/user_paths.hpp`, `app/user_paths.cpp`, `CMakeLists.txt`
- Test: `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: `sim::GameState`, `sim::get_stage_def` (`sim/stage.hpp`), `UserConfigPaths` (`app/user_paths.hpp`), `nlohmann/json`
- Produces:
  - `AudioSettings` (`master_muted`, `master_volume{0.72f}`, `sfx_volume{0.85f}`, `music_enabled{true}`, `music_volume{0.36f}`, `announcer_enabled{true}`, `announcer_volume{0.90f}`, `AudioSettings::defaults()`) + `sanitize_audio_settings(AudioSettings&) noexcept` in `app/audio.hpp`
  - `UserConfigPaths::audio_json` (`edgecase_audio.json`) in `app/user_paths.{hpp,cpp}`
  - `save_audio_config_file(const std::string& path, const AudioSettings& cfg)` and `load_audio_config_file(const std::string& path, AudioSettings& out_cfg)` in `app/audio_config.{hpp,cpp}`
  - Upgraded `SoundCue` (`Hit`, `ShieldBlock`, `ShieldBreak`, `Jump`, `DoubleJump`, `Land`, `LedgeGrab`, `Grab`, `Projectile`, `KO`, `Dodge`, `Tech`)
  - `FeelAudio`: `kSampleRate = 48000`, `kChannels = 2`, `kMaxVoices = 32`, `set_settings(const AudioSettings&) noexcept`, `settings() const noexcept`, `trigger_cue(SoundCue cue, float intensity = 1.0f, float pan = 0.0f)`, `mix_stereo_frames(float* out_interleaved, std::size_t frame_count) noexcept`, backward-compatible `mix_samples(float* out_mono, std::size_t frame_count) noexcept`, `set_muted`, `is_muted`, `set_volume`, `volume`

- [ ] **Step 1: Write failing test `test_stereo_spatial_sfx_panning_expanded_cues_and_audio_config_roundtrip` in `tests/test_app_helpers.cpp`**
  Assert:
  1. `AudioSettings::defaults()` has `music_enabled == true`, `music_volume == 0.36f`, `announcer_enabled == true`, `master_muted == false`.
  2. `UserConfigPaths paths = build_user_config_paths(dir)` populates `paths.audio_json` containing `"edgecase_audio.json"`.
  3. `save_audio_config_file` / `load_audio_config_file` round-trip all 7 fields cleanly; NaN/Inf/out-of-range values clamp cleanly via `sanitize_audio_settings`; corrupt JSON returns `false` and restores defaults.
  4. Left-side fighter hit (`pos.x = -12`) produces `rms_L > rms_R * 1.4f` in `mix_stereo_frames`; right-side fighter hit (`pos.x = +12`) produces `rms_R > rms_L * 1.4f`.
  5. Expanded cues all trigger via `on_state_step` with non-zero finite `[-1.0f, 1.0f]` stereo output: frame-1 `ShieldBlock` (`pf != Shield && cf == Shield && cf.shieldstun_frames > 0`), `DoubleJump` (midair `jumps_remaining < pf.jumps_remaining`), `Land` (`pf.grounded == 0 && cf.grounded != 0`), `Grab` (`GrabHold` entry), `Roll` dodge, neutral floor `Tech` (`Hitstun -> Landing` with `tech_window & 0x40u`), and 32 simultaneous high-intensity cues stay strictly finite in `[-1.0f, 1.0f]`.
  6. Unmodified `test_feel_audio_state_diff_triggers_and_dsp_bounds` still compiles and passes.

- [ ] **Step 2: Run build/test to verify RED**
  Run: `cmake --build build --config Debug --target edgecase_app_helpers_tests`
  Expected: FAIL to compile (`app/audio_config.hpp`, `AudioSettings`, `mix_stereo_frames`, `DoubleJump`, `audio_json` missing).

- [ ] **Step 3: Implement `UserConfigPaths::audio_json`, `app/audio_config.{hpp,cpp}`, and stereo spatial `FeelAudio` in `app/audio.{hpp,cpp}` + `CMakeLists.txt`**
  - Add `audio_json` to `UserConfigPaths` and `build_user_config_paths`.
  - Implement atomic `.tmp` + `rename` JSON save/load in `app/audio_config.{hpp,cpp}` and add `app/audio_config.cpp` to `edgecase_app_core` in `CMakeLists.txt`.
  - Upgrade `FeelAudio` to 48 kHz 2-channel SDL3 audio stream (`spec.channels = 2`), `32` multi-layer stereo `SfxVoice`s (dual PolyBLEP/sine/tri oscillators + stereo spread + 2-pole TPT SVF cutoff sweep + sub-punch layer + equal-power pan law), upgraded 12-cue `on_state_step` with world-X panning and `ko_duck_` impulse, smooth 10 ms volume slider slewing + 8 ms unmute ramp + instant exact `0.0f` when `master_muted == true`, and backward-compatible `mix_samples`.

- [ ] **Step 4: Build and run `edgecase_app_helpers_tests` + full Debug CTest to verify GREEN**
  Run: `cmake --build build --config Debug --target edgecase_app_helpers_tests; ctest --test-dir build -C Debug --output-on-failure`
  Expected: `8/8` CTest PASS, 0 compiler warnings.

- [ ] **Step 5: Commit Task 1**
  `git add app/audio.hpp app/audio.cpp app/audio_config.hpp app/audio_config.cpp app/user_paths.hpp app/user_paths.cpp CMakeLists.txt tests/test_app_helpers.cpp && git commit -m "feat(audio): upgrade FeelAudio to 48kHz stereo spatial SFX with persistent audio config"`

---

### Task 2: Procedural Synthy Robot Announcer (`VoiceSynth`) & Data-Driven Adaptive Music Engine (`MusicSynth` + `MusicBank` + `music_io`)

**Files:**
- Create: `app/voice_synth.hpp`, `app/voice_synth.cpp`, `app/music_synth.hpp`, `app/music_synth.cpp`, `app/music_io.hpp`, `app/music_io.cpp`
- Modify: `app/audio.hpp`, `app/audio.cpp`, `CMakeLists.txt`
- Test: `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: `AudioSettings`, `FeelAudio` master stereo bus (`app/audio.hpp`), `sim::StageId` (`sim/stage.hpp`), `nlohmann/json`
- Produces:
  - `AnnouncerCue` (`Fight`, `KO`, `FinalTwo`, `LastStock`, `Game`) and `VoiceSynth` (`trigger(AnnouncerCue)`, `clear()`, `is_active() const`, `music_duck() const`, `render_frame(float& out_l, float& out_r) noexcept`) in `app/voice_synth.{hpp,cpp}`
  - `MusicTrackId` (`ForgePulse`, `NeonDrift`, `HexgridOverdrive`, `CitadelSurge`, `CircuitBit`, `Count`), `MusicIntensity` (`Mellow`, `Normal`, `Tension`, `Climax`, `Victory`), `MusicScale` (`NaturalMinor`, `Dorian`), `MusicLayer` (`Kick`, `Snare`, `Hats`, `Bass`, `Plucks`, `Arp`, `Lead`, `Count`), `MusicTrackDef` (melodic arrays default-filled to `kMusicRest = -1`), `MusicBank` (`MusicBank::defaults()`), `MusicPlaybackSnapshot` (`track`, `intensity`, `bar_index`, `step_index`, `in_riser`, `effective_bpm`), `MusicSynth` (`set_bank`, `set_track_def`, `track_def`, `set_track`, `set_intensity`, `trigger_beat_drop`, `restart_bar`, `snapshot`, `render_frame`) + pure playback helpers (`music_track_for_stage`, `music_track_name`, `music_intensity_name`, `music_track_slug`) in `app/music_synth.{hpp,cpp}`
  - `sanitize_music_track_def`, `save_music_track_file`, overlay `load_music_track_file`, `autoload_music_bank` in `app/music_io.{hpp,cpp}`
  - `FeelAudio` methods: `trigger_announcer(AnnouncerCue)`, `set_music_playing(bool)`, `set_music_track(MusicTrackId, uint8_t variant = 0u)`, `set_music_intensity(MusicIntensity)`, `set_music_bank(const MusicBank&)`, `set_music_track_def(MusicTrackId, const MusicTrackDef&)`, `music_bank() const`, `trigger_music_beat_drop()`, `restart_music_bar()`, `music_playback_snapshot() const`

- [ ] **Step 1: Write failing tests `test_robot_announcer_voice_synth_ducking_and_priority` and `test_adaptive_music_synth_stereo_modes_beat_drop_and_music_io` in `tests/test_app_helpers.cpp`**
  Assert:
  1. All 5 `AnnouncerCue`s render finite `[-1, 1]` stereo audio with RMS > 0.01f and real stereo width (`max(|L-R|) > 0.002f`), raise `music_duck() > 0.25f` while active, and settle back `< 0.05f` after finishing.
  2. `Game` preempts/supersedes active `KO`; duplicate cues do not double-queue.
  3. `MusicBank::defaults()` initializes all 5 tracks with valid BPMs, diatonic chord progressions, and `MusicTrackDef{}` default-initializes all 4 melodic arrays to `kMusicRest` (`-1`).
  4. All 5 `MusicTrackId`s render finite `[-1, 1]` stereo audio with stereo width (`max(|L-R|) > 0.01f`); `Mellow` attenuates high-frequency energy (mean `|x[n] - x[n-1]|`) relative to `Normal`.
  5. Entering `Climax` enters the 8-step riser (`in_riser == true`), completes into beat drop with `effective_bpm > base_bpm * 1.04f`, and calling `trigger_music_beat_drop()` while already in `Climax` restarts `in_riser == true`; `restart_music_bar()` resets `bar_index == 0 && step_index == 0`.
  6. Editing a `MusicTrackDef` (e.g., muting all layers or toggling `music_enabled = false`) reflects immediately across modes and silences music while SFX still renders; hostile NaN/extreme values sanitize cleanly and stay finite `[-1, 1]`; rapid mid-playback track swaps stay finite.
  7. `save_music_track_file` / overlay `load_music_track_file` / `autoload_music_bank` round-trip cleanly, preserve caller's omitted factory fields on partial JSON, and leave `out_def` untouched while returning `false` on corrupt JSON.

- [ ] **Step 2: Run build/test to verify RED**
  Run: `cmake --build build --config Debug --target edgecase_app_helpers_tests`
  Expected: FAIL to compile (`voice_synth.hpp`, `music_synth.hpp`, `music_io.hpp` missing).

- [ ] **Step 3: Implement `app/voice_synth.{hpp,cpp}`, `app/music_synth.{hpp,cpp}`, `app/music_io.{hpp,cpp}`, wire into `app/audio.{hpp,cpp}` and `CMakeLists.txt`**
  - Implement 3-band formant-vocoder `VoiceSynth` with glottal buzz + consonant bursts + subtle stereo Haas/comb sheen + cyber stinger on `Fight`/`Game`.
  - Implement strict-diatonic *Hotline Miami* / *deadmau5*-inspired `MusicBank::defaults()` (5 tracks: `Forge Pulse`, `Neon Drift`, `Hexgrid Overdrive`, `Citadel Surge`, `Circuit Bit`) and zero-alloc `MusicSynth` (PolyBLEP saw/pulse, warm TPT SVF, kick sidechain pump, mono sub, analog mid-bass, dotted-8th ping-pong stereo chord plucks, silky hats, sparse chord arp, call-and-response Climax lead, 16-bar `A/A'/B/B'+Fill`, smooth crossfade & mode transforms).
  - Implement `app/music_io.{hpp,cpp}` atomic save + overlay load + sanitization + `autoload_music_bank`.
  - Mix Voice + Music + SFX with smooth voice/KO ducking inside `FeelAudio::mix_stereo_frames` and add new `.cpp` files to `edgecase_app_core` in `CMakeLists.txt`.

- [ ] **Step 4: Build and run `edgecase_app_helpers_tests` + full Debug CTest to verify GREEN**
  Run: `cmake --build build --config Debug --target edgecase_app_helpers_tests; ctest --test-dir build -C Debug --output-on-failure`
  Expected: `8/8` CTest PASS, 0 compiler warnings.

- [ ] **Step 5: Commit Task 2**
  `git add app/voice_synth.hpp app/voice_synth.cpp app/music_synth.hpp app/music_synth.cpp app/music_io.hpp app/music_io.cpp app/audio.hpp app/audio.cpp CMakeLists.txt tests/test_app_helpers.cpp && git commit -m "feat(audio): add procedural robot announcer, data-driven adaptive music synth, and music JSON IO"`

---

### Task 3: `MatchAudioDirector`, `SessionController::latest_confirmed_state()`, Main Loop & Display/Audio UI Cards

**Files:**
- Modify: `app/session_controller.hpp`, `app/session_controller.cpp`, `app/audio.hpp`, `app/audio.cpp`, `app/debug_ui.hpp`, `app/debug_ui.cpp`, `app/main.cpp`
- Test: `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: `FeelAudio`, `AudioSettings`, `save_audio_config_file`/`load_audio_config_file`, `autoload_music_bank`, `SessionMode` (`app/session_controller.hpp`)
- Produces:
  - `SessionController::latest_confirmed_state() const noexcept` in `app/session_controller.{hpp,cpp}`
  - `AudioDirectorContext` and `MatchAudioDirector` (`reset()`, `update(const sim::GameState&, const AudioDirectorContext&, FeelAudio&)`, `last_announcer_fired() const`, `last_intensity() const`, `last_track() const`) in `app/audio.{hpp,cpp}`
  - `LabUiState::audio_settings`, `LabUiState::audio_settings_dirty`, `LabUiState::music_bank` in `app/debug_ui.hpp`
  - Shared `draw_audio_controls_block(FeelAudio&, LabUiState&)` in BOTH `##OnlineDispCard` and `##SessionDisplayCard` in `app/debug_ui.cpp`

- [ ] **Step 1: Write failing test `test_match_audio_director_announcer_latches_intensity_and_studio_override` in `tests/test_app_helpers.cpp`**
  Assert:
  1. `TrainingLab` stays `MusicIntensity::Mellow` with zero announcer calls on frame 1 or KOs.
  2. `LocalVersus` 2P 4-stock fires `Fight` once on frame 1 (`Normal`), mid-match KO fires `KO`, 1 fighter at 1 stock triggers `Tension` (not `Climax`), both at 1 stock fires `LastStock` + `Climax`, and confirmed `match_over = true` fires `Game` (and NOT `KO`) + `Victory`.
  3. 3P 3-stock match dropping from 3 -> 2 survivors fires `FinalTwo` (and enters `Climax` when `max_stocks <= 2`).
  4. 2P 1-stock match opens in `Normal` (no `LastStock` on frame 1) and enters `Climax` once damage `>= 70%`.
  5. Speculative/pre-confirm final KO (`starting_stocks > 0`, `alive_count <= 1`, `match_over == false`) suppresses `KO` AND does NOT fire `Game` prematurely; once `match_over` turns `true`, `Game` fires once.
  6. `F5` reset (`frame == 0` / rewind) resets all announcer latches cleanly; Studio audition override forces chosen track/intensity in non-Online modes and yields immediately on `modal_open = true` or `mode == OnlineMatch`.
  7. `SessionController::latest_confirmed_state()` returns valid `GameState` matching `state()` in local modes.

- [ ] **Step 2: Run build/test to verify RED**
  Run: `cmake --build build --config Debug --target edgecase_app_helpers_tests`
  Expected: FAIL to compile (`MatchAudioDirector`, `AudioDirectorContext`, `latest_confirmed_state` missing).

- [ ] **Step 3: Implement `latest_confirmed_state()`, `MatchAudioDirector`, shared Display & Audio controls in `app/debug_ui.{hpp,cpp}`, and lifecycle/config wiring in `app/main.cpp`**
  - Add `latest_confirmed_state()` to `SessionController`.
  - Implement `AudioDirectorContext` & `MatchAudioDirector` in `app/audio.{hpp,cpp}` (note: include `app/session_controller.hpp` or define `SessionMode` cleanly without circular includes — `app/session_controller.hpp` does NOT include `app/audio.hpp`, so `app/audio.hpp` can either include `app/session_controller.hpp` or define `enum class AudioSessionKind : uint8_t` / forward cleanly; including `app/session_controller.hpp` in `app/audio.hpp` is acyclic and exact!).
  - Replace `audio_muted`/`audio_volume` in `LabUiState` with `AudioSettings audio_settings`, `bool audio_settings_dirty`, and `MusicBank music_bank{MusicBank::defaults()}`.
  - Extract `draw_audio_controls_block(FeelAudio&, LabUiState&)` in `app/debug_ui.cpp` and render it in BOTH `##OnlineDispCard` and `##SessionDisplayCard` (`Mute All`, `Master`, `SFX Vol`, `Music` toggle + `Music Vol`, `Announcer` toggle + `Voice Vol`, live Track/Mode readout).
  - In `app/main.cpp`: migrate/load `edgecase_audio.json`, autoload `data/music` into `ui.music_bank` & `audio.set_music_bank(...)` (skipped when `smoke_test_frames > 0`), debounce-save `edgecase_audio.json` (`0.25s`) & flush on exit, and call `audio_director.update(session.latest_confirmed_state(), dctx, audio)` every frame (when `smoke_test_frames == 0`).

- [ ] **Step 4: Build `edgecase_app` + `edgecase_app_helpers_tests` and run full Debug CTest to verify GREEN**
  Run: `cmake --build build --config Debug --target edgecase_app edgecase_app_helpers_tests; ctest --test-dir build -C Debug --output-on-failure`
  Expected: `8/8` CTest PASS, 0 compiler warnings.

- [ ] **Step 5: Commit Task 3**
  `git add app/session_controller.hpp app/session_controller.cpp app/audio.hpp app/audio.cpp app/debug_ui.hpp app/debug_ui.cpp app/main.cpp tests/test_app_helpers.cpp && git commit -m "feat(audio): add MatchAudioDirector, confirmed-state tracking, and full audio controls UI"`

---

### Task 4: Studio `"Music"` Editor Tab & Bottom 16-Step Scale-Locked Timeline (`#if EDGECASE_ENABLE_STUDIO`)

**Files:**
- Create: `app/music_editor_ui.hpp`, `app/music_editor_ui.cpp`
- Modify: `app/music_synth.hpp`, `app/music_synth.cpp`, `app/debug_ui.hpp`, `app/debug_ui.cpp`, `app/main.cpp`, `CMakeLists.txt`
- Test: `tests/test_app_helpers.cpp`

**Interfaces:**
- Consumes: `MusicTrackDef`, `MusicBank`, `FeelAudio`, `save_music_track_file`, `AudioDirectorContext`, `ui::*` theme helpers (`app/ui_theme.hpp`)
- Produces:
  - Pure headless music-editor helpers in `app/music_synth.{hpp,cpp}`: `music_scale_degree_to_midi`, `music_note_label`, `music_chord_roman_label`, `cycle_drum_step`, `step_melodic_degree`, `is_layer_active_in_intensity`
  - `MusicEditorState` (`active`, `selected_track`, `override_intensity{true}`, `audition_intensity{MusicIntensity::Normal}`) in `app/music_editor_ui.hpp`
  - `draw_music_editor_studio_tab(FeelAudio&, LabUiState&)` and `draw_music_editor_bottom_timeline(FeelAudio&, LabUiState&, float disp_w, float disp_h, float right_drawer_w)` compiled strictly when `EDGECASE_BUILD_STUDIO=ON`

- [ ] **Step 1: Write failing test `test_music_editor_scale_degree_helpers_and_mode_layer_gating` in `tests/test_app_helpers.cpp`**
  Assert:
  1. `music_scale_degree_to_midi(50, NaturalMinor, 0..7)` yields exact D minor scale pitches (`50, 52, 53, 55, 57, 58, 60, 62`) and `Dorian` raises the 6th (`59` instead of `58`).
  2. `music_note_label(50)` returns `"D3"` and `music_note_label(60)` returns `"C4"`; `music_chord_roman_label` returns clean numerals (`"i"`, `"III"`, `"iv"`, `"v"`, `"VI"`, `"VII"`).
  3. `cycle_drum_step` cycles `0 -> 1 -> 2 -> 0`; `step_melodic_degree` clamps cleanly within `[kMusicRest, 14]`.
  4. `is_layer_active_in_intensity` matches the spec's mode transform rules (`Mellow` gates off `Snare`/`Hats`/`Arp`/`Lead`; `Normal` enables `Kick`/`Snare`/`Bass`/`Plucks`; `Tension` adds `Hats`/`Arp`; `Climax` enables all 7 including `Lead`; `Victory` keeps `Bass`+`Plucks`).

- [ ] **Step 2: Run build/test to verify RED**
  Run: `cmake --build build --config Debug --target edgecase_app_helpers_tests`
  Expected: FAIL to compile (`music_scale_degree_to_midi`, `is_layer_active_in_intensity`, etc. missing).

- [ ] **Step 3: Implement pure helpers in `app/music_synth.{hpp,cpp}`, create `app/music_editor_ui.{hpp,cpp}`, wire into `app/debug_ui.{hpp,cpp}`, `app/main.cpp`, and `CMakeLists.txt`**
  - Implement pure note/step/mode helpers in `app/music_synth.{hpp,cpp}`.
  - Create `app/music_editor_ui.{hpp,cpp}` and register `app/music_editor_ui.cpp` in `CMakeLists.txt` strictly inside `if(EDGECASE_BUILD_STUDIO)`.
  - Add `"Music"` tab to `##ContentStudioTabs` (`"Content Studio (Stage / Fighter / Moves / Anim / Music)"`), keep bottom 16-step timeline open across `F1` hide, hide bottom Fighter HUD cards when `ui.music_editor.active` is true (matching `ui.anim_editor.active`), clear `ui.music_editor.active` on tab switch / Content Studio collapse / timeline `Close` / `OnlineMatch`, and pass `ui.music_editor`'s override fields into `AudioDirectorContext` in `app/main.cpp`.

- [ ] **Step 4: Build & verify all 4 CMake configs + GPU smoke + hygiene + brand scan**
  Run Debug `STUDIO=ON` (`8/8` CTest), Release `STUDIO=ON` (`8/8` CTest + `--smoke-test-frames 60`), Release `STUDIO=OFF` (verify Player Client builds cleanly without `music_editor_ui.cpp`, then restore `STUDIO=ON`), Release `APP=OFF` (`online_tests`), `SIM_HYGIENE_CLEAN`, `BRAND_SCAN_ZERO_HITS`.

- [ ] **Step 5: Commit Task 4**
  `git add app/music_synth.hpp app/music_synth.cpp app/music_editor_ui.hpp app/music_editor_ui.cpp app/debug_ui.hpp app/debug_ui.cpp app/main.cpp CMakeLists.txt tests/test_app_helpers.cpp && git commit -m "feat(studio): add Studio Music tab and 16-step scale-locked timeline editor"`
