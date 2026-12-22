# Polish Pass 4.3 — Full-Stereo Spatial SFX, Procedural Robot Announcer & Adaptive Electro-Synth Music Design

**Date:** 2026-12-22  
**Branch (planned):** `feat/polish-4-3-stereo-audio-voice-music`  
**Scope:** Strictly `app/`-only (`sim/` and `net/` untouched; zero new third-party dependencies; zero external audio assets; zero third-party brand terms).

---

## 1. Intent & Why

Pass 4.3 completes the Phase 4 Polish roadmap before Playtest Night launch by transforming Edgecase's placeholder mono beeps into a cohesive, modern cyber-arena soundscape:

- **Wide-Stereo Spatial SFX:** Every impact, shield block, shatter, jump, double-jump, landing, grab, dodge, tech, ledge latch, projectile, and KO should carry physical weight and stereo position across the stage instead of flat centered mono tones.
- **Synthy Robot Announcer:** Match milestones (`"FIGHT!"`, `"KO!"`, `"FINAL TWO!"`, `"LAST STOCK!"`, `"GAME!"`) should be delivered by a crisp, procedural cyber-robot announcer voice that integrates directly with the stereo mixer and smoothly ducks background music.
- **Adaptive Procedural Electro-Synth Music:** A programmatic, hypnotic electro-synth & synthwave music engine inspired by *deadmau5* (*haxpigmeow*) and *Hotline Miami* (M|O|O|N *Hydrogen*/*Paris*, Jasper Byrne) — built on **strict music theory, rhythmic restraint, and breathing room**. Clean centered sub-bass, kick-sidechained groove, warm analog-filtered rolling basslines, spacious wide-stereo ping-pong chord plucks, and sparse, memorable call-and-response motifs that sit comfortably in the background without ever becoming a chaotic or fatiguing wall of sound — with `5` distinct stage tracks, evolving multi-bar phrasing, and live adaptive intensity modes (including a clean bar-synced beat drop and tasteful `+6%` tempo lift during Final 2 / last-stock climax moments).
- **Accessible Persistent Audio Controls:** Players can toggle Music, Announcer, and Master Mute independently and tune Master, SFX, Music, and Announcer volumes from either the Online Match menu or the Studio/Client menu, persisted across launches.

---

## 2. Goals, Non-Goals & Anti-Goals

### Goals
1. Upgrade `FeelAudio` (`app/audio.{hpp,cpp}`) from 48 kHz mono (`channels = 1`) to **48 kHz interleaved stereo (`channels = 2`)** with `32` spatial stereo SFX voices, equal-power world-X panning, stereo width/detune, per-voice SVF filtering, and expanded combat/movement cue coverage (`12` cues including frame-1 `ShieldBlock`, `DoubleJump`, `Land`, `Grab`, `Roll` dodge, and neutral floor `Tech`).
2. Add a real-time procedural **Formant-Vocoder Robot Announcer** (`app/voice_synth.{hpp,cpp}`) synthesizing `"FIGHT!"`, `"KO!"`, `"FINAL TWO!"`, `"LAST STOCK!"`, and `"GAME!"` with smooth music ducking, priority queuing, and subtle cyber-arena stereo chorus.
3. Add a **Data-Driven Adaptive Electro-Synth Music Engine** (`app/music_synth.{hpp,cpp}`, `app/music_io.{hpp,cpp}`) grounded in strict diatonic music theory and *Hotline Miami* / *deadmau5* rhythmic restraint: every song is defined by one serializable `MusicTrackDef` (BPM, Key/Scale, 4-bar diatonic chord progression, 16-step scale-degree patterns across 7 lanes, per-layer Mute & Level, and Synth Tone macros) inside a `MusicBank`, autoloaded from `data/music/*.json`. Because `Mellow`, `Normal`, `Tension`, `Climax`, and `Victory` are procedural rule transforms over that single song definition, any edit automatically mirrors across every adaptive mode!
4. Add a non-musician-friendly **Studio `"Music"` Tab & Bottom 16-Step Timeline Editor** (`app/music_editor_ui.{hpp,cpp}`, compiled strictly behind `#if EDGECASE_ENABLE_STUDIO`) with scale-locked note editing (impossible to hit an out-of-key note), live playhead sync, per-layer Mute/Level controls, live Mode Audition pills (`Auto`, `Mellow`, `Normal`, `Tension`, `Climax`, `Victory`) + `"Trigger Beat Drop"` button, and `Save Track JSON` / `Reset Default` to `data/music/`.
5. Add a pure, headless `MatchAudioDirector` state machine driving announcer callouts and music intensity/track selection from live confirmed session state (with clean Studio audition override when editing music) and instant `"FIGHT!"` launch on Versus/Online match start.
6. Persist `AudioSettings` in `<config_dir>/edgecase_audio.json` (via `UserConfigPaths::audio_json` and atomic temp+rename save) and expose Music On/Off, Announcer On/Off, Mute All, and Master/SFX/Music/Voice volume sliders plus a live Track/Intensity readout in BOTH `##OnlineDispCard` and `##SessionDisplayCard`.
7. Maintain headless testability across all audio modules (`edgecase_app_core`) with strict finite `[-1.0f, +1.0f]` bounds, stereo separation verification, adaptive transition tests, `MusicTrackDef` JSON round-trip/sanitization tests, and audio config round-trip tests.

### Non-Goals
- No changes to `sim/` or `net/` (no pre-match countdown input freeze, no changes to `FighterState`, `SimRules`, or rollback determinism; smoke checksum `0x982B3902D5DF46CE` stays bit-exact; music edits never alter `checksum_rules` or online matchmaking parity).
- No external audio files (`.wav`, `.ogg`, `.mp3`, soundfonts) or third-party DSP libraries (no FMOD, Wwise, miniaudio, SoLoud, etc.).
- No per-character custom voice lines, chromatic piano-roll MIDI DAW, or exposing the Music Editor UI in `EDGECASE_BUILD_STUDIO=OFF` Player Client builds.

### Anti-Goals (Failure Conditions)
- **Audio clicks, pops, NaN/Inf, or clipping** under simultaneous 6-player combat + announcer + climax music + rapid stage/mode switches.
- **Heap allocations inside the SDL3 real-time audio callback** (`mix_stereo_frames` / `sdl_audio_callback`).
- **Overwhelming, chaotic, or fatiguing music** (never fire all layers densely at once, never use dissonant/random notes outside the active key/chord, never run harsh piercing high-Q treble or loud metallic hats that make players immediately reach for Music Off).
- **Announcer spam or garbled overlap** (e.g., `"FIGHT!"` firing in Training Lab, `"KO!"` colliding with `"GAME!"` on the final KO, or `"FINAL TWO!"` firing in a 2-player match).
- **Any third-party brand terms** in UI strings, track titles, code, comments, or tests.

---

## 3. Constraints

- **Platform & Build:** C++20, MSVC `/W4 /permissive- /utf-8` and GCC/Clang `-Wall -Wextra -Wpedantic` with **0 project warnings** across all 4 CMake configurations (`Debug STUDIO=ON`, `Release STUDIO=ON`, `Release STUDIO=OFF`, `Release APP=OFF`).
- **Headless Test Link Boundary:** `edgecase_app_helpers_tests` links `edgecase_app_core` (no Dear ImGui). All audio settings defaults, persistence helpers, `FeelAudio`, `VoiceSynth`, `MusicTrackDef`/`MusicBank`/`MusicSynth`, `app/music_io`, and `MatchAudioDirector` MUST live in `edgecase_app_core` without including `<imgui.h>`. The Studio Music Editor UI (`app/music_editor_ui.{hpp,cpp}`) lives in `EDGECASE_APP_SOURCES` strictly behind `if(EDGECASE_BUILD_STUDIO)` alongside `app/anim_editor_ui.cpp`.
- **Smoke Test Safety:** When `--smoke-test-frames > 0`, `FeelAudio::init()` is NOT called (no audio device opened), `edgecase_audio.json` and `data/music/*.json` are NOT loaded/written, and `audio.on_state_step(...)` remains safe when uninitialized.
- **Backward Compatibility for Existing Tests:** Default-constructed `FeelAudio{}` has `settings_.music_enabled = true`, but its live music playback gate (`music_playing_`) starts `false` until `set_music_playing(true)` or `update_music_context(...)` is called by `app/main.cpp`. This guarantees isolated SFX unit tests that never start music still observe exact silence (`0.0f`) on no-op state diffs while live gameplay starts music automatically on frame 1.

---

## 4. Approaches Considered

1. **Approach A (Selected) — Modular Real-Time Stereo DSP Engine:**
   Three focused, zero-allocation `edgecase_app_core` modules (`app/audio`, `app/voice_synth`, `app/music_synth`) feeding one 48 kHz stereo SDL3 stream, plus dedicated `edgecase_audio.json` persistence. Delivers true full-spectrum stereo sound (PolyBLEP oscillators, TPT SVF filters, kick sidechain pumping, tempo-synced ping-pong stereo delay, formant-vocoder robot voice), seamless live beat drops and tempo shifts, zero startup latency, and clean independent unit tests.
2. **Approach B — Lightweight 4-Channel Chiptune Engine in `app/audio.cpp`:**
   Classic 8-bit pulse/triangle/noise sequencer and simple pitch-chirp announcer in a single file. Rejected because it sounds thin/retro rather than rich modern full-spectrum stereo electro-synth with deep sub-bass and raspy resonant mids, and crowds `app/audio.cpp`.
3. **Approach C — Pre-Rendered In-Memory PCM Stems at Startup:**
   Offline synthesis of static stereo buffers for SFX, voice lines, and music stems at launch. Rejected because it consumes tens of MB of RAM, adds launch delay, and makes dynamic tempo ramps, live filter sweeps, and bar-synced risers/drops rigid.

---

## 5. Detailed Design

### 5.1 Audio Settings & Persistence (`app/audio.hpp`, `app/audio_config.{hpp,cpp}`, `app/user_paths.{hpp,cpp}`)

Add `AudioSettings` in `app/audio.hpp`:
```cpp
struct AudioSettings {
    bool master_muted{false};
    float master_volume{0.72f};
    float sfx_volume{0.85f};
    bool music_enabled{true};
    float music_volume{0.36f};
    bool announcer_enabled{true};
    float announcer_volume{0.90f};

    [[nodiscard]] static constexpr AudioSettings defaults() noexcept { return AudioSettings{}; }
};
```
- `sanitize_audio_settings(AudioSettings& cfg) noexcept` clamps all float volumes to `[0.0f, 1.0f]` (replacing NaN/Inf with their defaults).
- Extend `UserConfigPaths` in `app/user_paths.{hpp,cpp}` with `std::string audio_json{};` mapped to `<base>/edgecase_audio.json`.
- Add `save_audio_config_file(const std::string& path, const AudioSettings& cfg)` and `load_audio_config_file(const std::string& path, AudioSettings& out_cfg)` in `app/audio_config.{hpp,cpp}` using `nlohmann/json` (`"version": 1`) and the same atomic `.tmp` + `rename` write pattern used by `app/online_config.cpp`.
- In `app/main.cpp` (when `smoke_test_frames == 0`):
  - Migrate legacy `"edgecase_audio.json"` if missing, load `user_paths.audio_json` into `ui.audio_settings`, apply to `audio.set_settings(ui.audio_settings)`, and save via a `ControlsSaveDebouncer` (0.25s debounce when sliders move, flushed immediately on exit).

### 5.2 Module 1 — 48 kHz Full-Stereo Spatial SFX & Master Mixer (`app/audio.{hpp,cpp}`)

#### SDL3 Stereo Stream & Mixer Interface
- `FeelAudio::kSampleRate = 48000`, `FeelAudio::kChannels = 2`, `FeelAudio::kMaxVoices = 32`.
- `init()` opens `SDL_AudioSpec{ SDL_AUDIO_F32, 2, 48000 }`.
- `sdl_audio_callback` renders chunks of up to `512` stereo frames (`1024` floats) via `mix_stereo_frames(float* out_interleaved, std::size_t frame_count) noexcept` and pushes `frames * 2 * sizeof(float)` bytes to `SDL_PutAudioStreamData`.
- Keep backward-compatible `mix_samples(float* out_mono, std::size_t frame_count) noexcept` (mixes stereo frames in stack chunks of `256` frames and writes `0.5f * (L + R)` per frame) plus `set_muted` / `is_muted` / `set_volume` / `volume` forwarding to `settings_.master_muted` and `settings_.master_volume`.

#### Spatial Panning & Upgraded `SoundCue` Roster
Expand `SoundCue` to 12 cues:
`Hit`, `ShieldBlock`, `ShieldBreak`, `Jump`, `DoubleJump`, `Land`, `LedgeGrab`, `Grab`, `Projectile`, `KO`, `Dodge`, `Tech`.

- `trigger_cue(SoundCue cue, float intensity = 1.0f, float pan = 0.0f)`:
  - `pan` clamped to `[-0.85f, +0.85f]` (never 100% hard-panned to one ear so headphones feel natural).
  - Equal-power pan law: `angle = (pan + 1.0f) * (pi * 0.25f)`, `pan_l = cos(angle)`, `pan_r = sin(angle)`.
  - World-X mapping in `on_state_step(prev, curr)`:
    - Obtain `stage = sim::get_stage_def(static_cast<sim::StageId>(curr.stage.stage_id))`.
    - `half_span = std::max(12.0f, 0.5f * (to_f(stage.floor_x_max) - to_f(stage.floor_x_min)))`.
    - `pan = std::clamp(world_x / half_span, -0.82f, 0.82f)` (clamped cleanly for off-stage KOs so left blast zone pans strongly left and right blast zone pans strongly right).
- **Rich Multi-Layer Per-Voice Synthesis (`SfxVoice`):**
  - Dual oscillators (`osc_a`, `osc_b` with selectable waveform: Sine / Triangle / PolyBLEP Saw / Square + pitch sweep `start_freq -> end_freq` + harmonic/detune ratio `osc_b_ratio` + stereo width offset `stereo_spread` that nudges `osc_b` toward opposite stereo side).
  - Per-voice 2-pole TPT SVF filter (`LP` / `BP` / `HP`) with cutoff sweep `filter_start_hz -> filter_end_hz` and resonance `q`, applied to the mixed oscillator + noise source.
  - Fast click-free attack (`1.5–4 ms`) + shaped exponential decay + optional sub-punch layer (`sub_freq_start -> sub_freq_end`) for `Hit`, `ShieldBreak`, and `KO`.
- **State-Diff Detection Upgrades in `on_state_step(prev, curr)`:**
  - `KO`: `(pf.active != 0 && cf.active == 0) || (pf.active != 0 && cf.stocks < pf.stocks) || (cf.action_state == Respawn && pf.action_state != Respawn)`. Pan computed from `pf.pos.x + pf.vel.x + pf.knockback_vel.x` (matching `app/vfx.cpp`) so blast-zone KOs boom from the edge where the fighter died, and trigger a brief `ko_duck_` impulse on the music bus!
  - `Hit`: `cf.action_state == Hitlag && (pf.action_state != Hitlag || cf.hitlag_frames > pf.hitlag_frames)` OR `(cf.damage > pf.damage && cf.action_state == Hitstun && pf.action_state != Hitlag)` (safety catch for 0-hitlag hits, deduplicated per fighter/frame). Intensity scales from `kb_speed` and `dmg_delta` so light jabs snap cleanly while heavy smash-scale launchers drop a deep stereo sub-thump + metallic crack!
  - `ShieldBlock`: Matches Pass 4.2's fixed detection: `cf.action_state == Shield && ((pf.action_state != Shield && cf.shieldstun_frames > 0) || (pf.action_state == Shield && cf.shieldstun_frames > pf.shieldstun_frames))`.
  - `ShieldBreak`: `cf.action_state == ShieldBreak && pf.action_state != ShieldBreak`.
  - `Jump` vs `DoubleJump`: Ground jump (`pf.grounded != 0 && cf.grounded == 0 && cf.action_state == Jump`) fires `SoundCue::Jump`; midair jump (`pf.grounded == 0 && cf.grounded == 0 && cf.jumps_remaining < pf.jumps_remaining`) fires `SoundCue::DoubleJump` (and fallback `cf.action_state == Jump && pf.action_state != Jump` fires `SoundCue::Jump` so existing synthetic tests passing `base` with `curr.fighters[0].action_state = Jump` still fire `Jump`!).
  - `Land`: `pf.grounded == 0 && cf.grounded != 0 && cf.action_state != Hitstun && cf.action_state != Respawn` (subtle grounded footstep thud, skipped if `Tech` fires on the same frame).
  - `LedgeGrab`: `cf.action_state == LedgeHang && pf.action_state != LedgeHang`.
  - `Grab`: `cf.action_state == GrabHold && pf.action_state != GrabHold`.
  - `Dodge`: Transition into `AirDodge`, `SpotDodge`, OR `Roll` (suppressed if `Tech` fires on that `Hitstun -> Roll` transition!).
  - `Tech`: Ground roll tech (`pf == Hitstun && cf == Roll && cf.invuln_frames > 0`), neutral floor tech (`pf == Hitstun && cf == Landing && ((cf.tech_window & 0x40u) != 0 || cf.invuln_frames > 0)`), OR L-cancel (`cf == Landing && pf != Landing && (cf.tech_window & 0x80u) != 0`).
  - `Projectile`: `curr.projectiles[p].active != 0 && prev.projectiles[p].active == 0`, panned by `curr.projectiles[p].pos.x`.

#### Master Stereo Bus Mixing
Per stereo frame `(L, R)`:
1. Sum active `SfxVoice` stereo outputs scaled by `settings_.sfx_volume`.
2. Advance `VoiceSynth` stereo output scaled by `settings_.announcer_volume` (when `settings_.announcer_enabled`), yielding current `voice_duck` (`0.0f` idle -> `0.50f` speaking, smoothed attack 15 ms / release 240 ms).
3. Advance `MusicSynth` stereo output (when `settings_.music_enabled && music_playing_`) scaled by `settings_.music_volume * (1.0f - max(voice_duck, ko_duck))`, where `ko_duck` is a smooth 40% duck triggered by `SoundCue::KO` decaying over ~450 ms.
4. Combine `L = (sfx_l + voice_l + music_l) * master_gain_smooth`, `R = (sfx_r + voice_r + music_r) * master_gain_smooth`.
   - **Builder-check call (Mute vs. Slider Smoothing):** Setting `master_muted = true` snaps the output immediately to exact `0.0f` (matching the existing `test_feel_audio_state_diff_triggers_and_dsp_bounds` contract verbatim without modifying that test), while unmuting smoothly ramps back up over `8 ms` and all continuous volume sliders (`master_volume`, `sfx_volume`, `music_volume`, `announcer_volume`) slew smoothly over `10 ms` to eliminate zipper noise during drags.
5. Soft-saturate each channel via `std::tanh(x) * 0.95f` and clamp finite `[-1.0f, 1.0f]`.

---

### 5.3 Module 2 — Procedural Synthy Robot Announcer (`app/voice_synth.{hpp,cpp}`)

#### Callouts & Priority
```cpp
enum class AnnouncerCue : uint8_t {
    Fight = 0,      // "FIGHT!"
    KO = 1,         // "K.O.!"
    FinalTwo = 2,   // "FINAL TWO!" (3-6P drops to 2 survivors)
    LastStock = 3,  // "LAST STOCK!" (2 survivors both on final stock)
    Game = 4,       // "GAME!"
};
```
- **Priority Queue:** Single active utterance + 1-slot pending queue. Priority order: `Game (4) > KO (3) > Fight (3) > LastStock (2) > FinalTwo (1)`. Higher-priority cue interrupts or takes pending slot; identical cue while already playing/queued is deduplicated.

#### DSP Architecture (Zero Allocations, Real-Time Safe)
- **Glottal Cyber-Buzz Carrier:**
  - Dual slightly detuned PolyBLEP sawtooth + narrow pulse (`22%` duty) oscillators at `f0` (baritone robot range `95–155 Hz`, contour-animated per phoneme) mixed with subtle ring-modulation sheen (`14%` mix at `36 Hz`) to impart an unmistakable synthetic robot character while keeping vowel formants clear.
- **3-Band Parallel Formant Resonator Bank (F1, F2, F3):**
  - Three 2-pole resonant bandpass TPT SVF filters in parallel (`F1` 260–820 Hz, `F2` 850–2450 Hz, `F3` 2200–3200 Hz) with tuned gains (`1.0`, `0.78`, `0.42`) and per-sample exponential parameter smoothing (`~6 ms` time constant) so diphthongs like `/aɪ/` (`"FIGHT"`, `"FINAL"`) and `/eɪ/ /oʊ/` (`"K.O."`, `"GAME"`) glide naturally without clicks.
- **Consonant Exciter:**
  - Dedicated filtered white noise path (HP/BP SVF) for crisp unvoiced fricatives/plosives (`F` ~3800 Hz, `T`/`K` brief 22 ms pre-burst silence + 3200 Hz transient pop, `S` ~5600 Hz, `G` voiced 180 Hz burst + 2200 Hz release).
- **Cyber Stinger Accent (Optional Layer on `Fight` and `Game`):**
  - Subtle stereo power-chord synth accent behind `"FIGHT!"` (rising octave fifth) and `"GAME!"` (decisive descending cyber fifth) at `-10 dB` under the voice so callouts feel arcade-big without masking speech intelligibility.
- **Stereo Arena Sheen:**
  - Fixed-size stereo micro-delay buffer (`1024` samples per channel, ~21 ms max) providing subtle stereo widening (`L: dry + 6.5 ms tap @ 0.22`, `R: dry + 10.5 ms tap @ 0.22`) plus light robotic comb resonance (`4.2 ms` feedback `0.16`).

---

### 5.4 Module 3 — Adaptive Electro-Synth Music Engine (`app/music_synth.{hpp,cpp}`)

#### Musical Philosophy — *Hotline Miami* + *deadmau5* Restraint & Strict Music Theory
Every track is composed to **groove hypnotically and sit comfortably in the background** rather than overwhelm combat:
- **Strict Diatonic Harmony:** Every note in every bassline, chord pluck, arp, and lead melody is strictly drawn from the active track's Natural Minor / Dorian scale and current bar's chord (`root`, `minor/major 3rd`, `5th`, `7th`, `9th`). Zero random notes, zero unintended semitone clashes.
- **Err on the Side of Simplicity (Space & Call-and-Response):** Never saturate all 16 steps across all channels simultaneously. Basslines lock into clean, repeating 1–2 bar rhythmic pockets; chord plucks hit sparsely (`1–3` syncopated stabs per bar) and let the stereo ping-pong delay fill the space; melodies use simple, memorable 4–6 note motifs with generous rests (2 bars playing, 2 bars breathing).
- **Warm Non-Fatiguing Mix Balance:** Default `music_volume = 0.36f` sits smoothly below SFX (`0.85f`) and Announcer (`0.90f`). Resonant filters stay warm and analog (`400–2200 Hz` sweet spot, moderate Q `<= 2.6`) with silky low-level hats and a gentle warm roll-off above `8 kHz` so long sessions stay effortless on the ears while preserving full wide-stereo depth (tight mono sub-bass `< 120 Hz` + wide ping-pong stereo mids/highs).

#### Data-Driven Track Model (`MusicTrackDef` & `MusicBank`)
Every song is represented by ONE editable, fixed-size `MusicTrackDef` struct (zero heap allocations inside `MusicSynth`; all 5 tracks live in `MusicBank` inside `edgecase_app_core`):
```cpp
enum class MusicScale : uint8_t {
    NaturalMinor = 0, // semitones: {0, 2, 3, 5, 7, 8, 10}
    Dorian = 1,       // semitones: {0, 2, 3, 5, 7, 9, 10}
};

enum class MusicLayer : uint8_t {
    Kick = 0,
    Snare = 1,
    Hats = 2,
    Bass = 3,    // Sub + Analog Mid-Bass pair
    Plucks = 4,  // Wide Stereo Chord Plucks + Ping-Pong Delay
    Arp = 5,     // Sparse Chord-Tone Stereo Arp
    Lead = 6,    // Climax Call-and-Response Lead
    Count = 7,
};

inline constexpr std::size_t kMusicSteps = 16u;
inline constexpr std::size_t kMusicChordBars = 4u;
inline constexpr int8_t kMusicRest = -1; // scale degree -1 = rest; 0..14 = 2 octaves in key

[[nodiscard]] constexpr std::array<int8_t, kMusicSteps> make_rest_steps() noexcept {
    return {
        kMusicRest, kMusicRest, kMusicRest, kMusicRest,
        kMusicRest, kMusicRest, kMusicRest, kMusicRest,
        kMusicRest, kMusicRest, kMusicRest, kMusicRest,
        kMusicRest, kMusicRest, kMusicRest, kMusicRest,
    };
}

struct MusicTrackDef {
    char name[32]{};                         // Display title (e.g., "Hexgrid Overdrive")
    float bpm{122.0f};                       // Clamped [85.0f, 155.0f]
    uint8_t root_midi{50u};                  // 48=C3..59=B3 (bass drops 1-2 octaves automatically)
    MusicScale scale{MusicScale::NaturalMinor};

    // 4-bar diatonic chord progression: scale degrees 0..6 (0=i, 2=III, 3=iv, 4=v, 5=VI, 6=VII)
    std::array<uint8_t, kMusicChordBars> chord_roots{0u, 5u, 2u, 6u};

    // 16-step rhythm lanes: 0 = rest, 1 = normal hit, 2 = accented hit
    std::array<uint8_t, kMusicSteps> kick_steps{};
    std::array<uint8_t, kMusicSteps> snare_steps{};
    std::array<uint8_t, kMusicSteps> hat_steps{};

    // 16-step melodic lanes: kMusicRest (-1) or scale degree 0..14 (always 100% diatonic!)
    // Default-initialized to all kMusicRest so blank/partial structs stay silent until edited.
    // - bass_steps[s] >= 0: scale-degree offset from current bar's chord root (0=root, 4=5th, 7=octave)
    // - pluck_steps[s] >= 0: triggers 3-note diatonic chord stab over current bar's chord,
    //   voiced with inversion/register shift = degree (0=root triad, 2=1st inv, 4=2nd inv, 7=upper oct)
    // - arp_steps[s] >= 0 and lead_steps[s] >= 0: track scale degrees 0..14
    std::array<int8_t, kMusicSteps> bass_steps{make_rest_steps()};
    std::array<int8_t, kMusicSteps> pluck_steps{make_rest_steps()};
    std::array<int8_t, kMusicSteps> arp_steps{make_rest_steps()};
    std::array<int8_t, kMusicSteps> lead_steps{make_rest_steps()};

    // Per-layer user mixer controls (mirrored across every adaptive mode!)
    std::array<uint8_t, static_cast<std::size_t>(MusicLayer::Count)> layer_muted{}; // 0=on, 1=muted
    std::array<float, static_cast<std::size_t>(MusicLayer::Count)> layer_gain{
        0.90f, 0.78f, 0.45f, 0.85f, 0.62f, 0.42f, 0.65f};

    // Macro synth tone controls (simple non-musician knobs, mirrored across modes!)
    float bass_warmth_hz{820.0f};  // Base analog mid-bass LP cutoff [280, 2200]
    float bass_grit_q{1.55f};      // Mid-bass filter resonance [0.7, 2.6]
    float pluck_echo_mix{0.34f};   // Dotted-8th stereo ping-pong delay wet mix [0.0, 0.65]
};

struct MusicBank {
    std::array<MusicTrackDef, static_cast<std::size_t>(MusicTrackId::Count)> tracks{};
    [[nodiscard]] static MusicBank defaults() noexcept;
};
```
- **Why One Timeline Mirrors Every Mode Automatically:**
  The adaptive engine does NOT store separate disconnected songs per mode — it applies deterministic **mode transforms** on top of the active `MusicTrackDef`:
  - `Mellow`: `bpm * 1.00`, master LP `~950 Hz`, gates `Hats`/`Arp`/`Lead` OFF, softens `Kick`/`Snare` (`0.45x` / `0.0x`), keeps `Bass` + `Plucks` warm & loungey.
  - `Normal`: `bpm * 1.00`, master LP `~9500 Hz`, plays `Kick` + `Snare` + `Bass` + `Plucks` (plus subtle `Hats` in Section B bars 8–15 for progression), keeps `Arp` and `Lead` resting for space.
  - `Tension`: `bpm * 1.025`, boosts `bass_warmth_hz * 1.28` and `bass_grit_q + 0.35`, opens `Hats` + `Arp` cleanly!
  - `Climax`: Triggers half-bar riser -> **Beat Drop**, `bpm * 1.06`, boosts `bass_warmth_hz * 1.55`, adds double-time hat sparkle on off-beats, and activates the **`Lead`** lane (automatically phrasing in call-and-response: plays bars 0–1 & 4–5, rests/breathes bars 2–3 & 6–7!).
  - `Victory`: `bpm * 0.96`, master LP `~2200 Hz`, drops `Kick`/`Snare`/`Hats`/`Arp`/`Lead`, sustains warm `Plucks` + soft `Sub` pulse!
  - **User Mutes & Levels Always Win:** If the user mutes `Hats` or turns `Arp` down to `0.15` in the editor, it stays muted/quiet in `Tension` and `Climax` too!
- **Persistence (`app/music_io.{hpp,cpp}`):**
  - `sanitize_music_track_def(MusicTrackDef& def) noexcept` clamps BPM, root MIDI, scale, chord roots, step values, gains, and filter knobs (replacing NaN/Inf safely).
  - `save_music_track_file(dir, MusicTrackId, const MusicTrackDef&, std::string* out_path)` writes atomic `.tmp` + rename JSON to `data/music/<track_slug>.json` (`forge_pulse.json`, `neon_drift.json`, `hexgrid_overdrive.json`, `citadel_surge.json`, `circuit_bit.json`).
  - **Builder-check call (Overlay Loader):** `load_music_track_file(path, MusicTrackDef& out_def)` overlays present JSON fields onto a working copy of the caller's pre-populated `out_def`, validates & sanitizes the copy, and commits to `out_def` on success (leaving `out_def` unchanged and returning `false` on corrupt/non-object JSON). That way `autoload_music_bank(dir, MusicBank& bank)` preserves factory presets for any omitted fields across schema updates.
  - `FeelAudio::set_music_track_def(MusicTrackId id, const MusicTrackDef& def)`, `FeelAudio::set_music_bank(const MusicBank& bank)`, `FeelAudio::trigger_music_beat_drop()`, and `FeelAudio::restart_music_bar()` update the live `MusicSynth` under `mutex_` with zero heap allocations so edits take effect immediately on the next 16th-step! (`trigger_music_beat_drop()` unconditionally enters the 8-step half-bar riser into `Climax` even if already in `Climax`; `restart_music_bar()` resets the sequencer to `Bar 0, Step 0` with a brief click-free micro-fade.)

#### Track Family & Stage Mapping
```cpp
enum class MusicTrackId : uint8_t {
    ForgePulse = 0,       // StageId::Arena (122 BPM, D minor — driving synthwave pulse)
    NeonDrift = 1,        // StageId::Dreamscape (114 BPM, F# minor — Hotline Miami / Miami chill shimmer)
    HexgridOverdrive = 2, // StageId::FinalGrid (126 BPM, C minor — haxpigmeow / Hydrogen hypnotic bass groove)
    CitadelSurge = 3,     // StageId::Spire (120 BPM, A minor — monumental synthwave octave stride)
    CircuitBit = 4,       // StageId::Custom1..4 (118 BPM, E minor — clean minimal electro-chiptune pulse)
    Count = 5,
};

enum class MusicIntensity : uint8_t {
    Mellow = 0,   // Training Lab, Paused, Preview, Online Modal (warm low-pass chill lounge groove)
    Normal = 1,   // Active Versus / Online match (clean 4-element pocket: kick, snare, bass, sparse plucks)
    Tension = 2,  // High damage (>= 90%) or comeback stock (opens bass warmth + silky stereo hats & sparse chord arp)
    Climax = 3,   // Final 2 / Last Stock showdown (clean riser -> beat drop + +6% tempo + simple call-and-response lead)
    Victory = 4,  // Match Results screen (drums pull back to warm echoing synthwave chord pad + soft pulse)
};
```
- Pure helper `music_track_for_stage(sim::StageId stage)` maps `Arena -> ForgePulse`, `Dreamscape -> NeonDrift`, `FinalGrid -> HexgridOverdrive`, `Spire -> CitadelSurge`, `Custom1..4 -> CircuitBit` (with `stage_variant = 0..3` rotating subtle pattern accents across custom slots).
- Pure helpers `music_track_name(MusicTrackId)` and `music_intensity_name(MusicIntensity)` return clean display strings for the settings UI readout.

#### Full-Spectrum Stereo Synth Rack (Zero Allocations, Sparse Layering)
1. **Kick Drum (Mono Center):** Warm analog punch (`135 Hz -> 44 Hz`, 55 ms) + soft 3 ms click. Drives `sidechain_env_` (`1.0` on hit, decays over `~175 ms`) which pumps bass and chord plucks gently for that clean *deadmau5* / *Hotline Miami* pocket.
2. **Retro-Electro Snare & Soft Stereo Clap:** Tuned `185 Hz` body + warm bandpass noise snap panned softly `±0.20` stereo (hits cleanly on beats 2 & 4).
3. **Silky Stereo Hi-Hats (`±0.52`):** Gentle, low-gain HP-filtered crisp closed/open hats alternating lightly L/R — adds forward momentum in `Tension`/`Climax` without piercing treble fatigue.
4. **Fat Warm Sub-Bass (Centered Mono `< 120 Hz`):** Pure sine + subtle `-14 dB` warm triangle overtone locked strictly to chord roots, lightly sidechained (`-28%` on kick) for a round, velvety low end.
5. **Hypnotic Analog Mid-Bass (`±0.38` Subtle Stereo Width):** Dual slightly detuned PolyBLEP saw + warm pulse (`±6 cents`) -> soft analog saturation -> **warm resonant 2-pole TPT SVF** (`380–1650 Hz`, moderate resonance `Q = 1.2..2.4`) playing clean, locked-in root/fifth/octave synthwave & electro grooves (smooth *haxpigmeow*/*Hydrogen* grit, never screechy).
6. **Spacious Wide-Stereo Chord Plucks (`±0.65` + Tempo-Synced Ping-Pong Delay):** 3-note diatonic minor/add9 chord stabs (warm PolyBLEP saw + smooth `220 ms` LP filter pluck) routed through a fixed-size **dotted-8th (`3/16` step) stereo ping-pong delay** (`L -> R -> L`, fixed circular array of `24000` samples/ch = 500 ms max @ 48 kHz, LP-damped feedback `0.34`, zero heap allocations) — gives effortless wide-stereo depth from just 1–3 sparse hits per bar!
7. **Sparse Chord-Tone Stereo Arp (`±0.68` Gentle Auto-Pan):** Soft `30%`-duty pulse/triangle playing spacious chord-tone patterns with rests (`8th`/syncopated `16th` accents, low background gain) — enters in `Tension` & `Climax` for subtle *Hotline Miami* neon shimmer.
8. **Climax Call-and-Response Lead (`±0.54` Warm Stereo Unison):** Clean, warm dual-detuned synthwave lead with gentle `28 ms` portamento and soft `5 Hz` vibrato playing a **simple, singable quarter/eighth-note melody** (2 bars phrase, 2 bars space) exclusively after the `Climax` beat drop!
9. **Master Music Filter & Crossfade Envelope:**
   - Warm stereo 2-pole LP filter on the music sub-bus: `~950 Hz` in `Mellow` (instant *Hotline Miami* lounge/menu vibe), `~2200 Hz` in `Victory`, warm `~9500 Hz` ceiling in `Normal`/`Tension`/`Climax` (smoothed over `~180 ms` so pausing or opening menus feels silky smooth!).
   - Smooth 80 ms fade-out/in when switching stages/tracks so stage swaps never pop and delay buffers clear cleanly during silence.

#### Musical Evolution & Adaptive Beat Drop
- **16-Bar Hypnotic Macro-Form (`A / A' / B / B'+Fill`):** Each track cycles a cohesive 4-bar chord progression across 4 gently evolving phrases (`Bar 0–3: Section A`, `Bar 4–7: Section A' (subtle bass variation)`, `Bar 8–11: Section B (chord lift / light pluck echo variation)`, `Bar 12–15: Section B' + clean Bar 15 turnaround where the kick drops out for the last 2 beats before returning smoothly to Bar 0`).
- **Tasteful Adaptive Tempo & Beat Drop (`-> Climax`):**
  - Tempo multiplier smoothly ramps: `Mellow/Normal/Victory = 1.00x`, `Tension = 1.025x`, `Climax = 1.06x` (slewed smoothly over ~0.65s — exciting lift without sounding rushed or frantic!).
  - When entering `Climax` from `Mellow`/`Normal`/`Tension`, the sequencer runs a clean **`8`-step (half-bar) breakdown riser** (kick mutes, warm bandpass sweep rises `350 Hz -> 3600 Hz`, soft snare pickup) -> **BEAT DROP** (clean sub-impact + `+6%` tempo + warm bass filter open + catchy call-and-response synthwave lead)!

---

### 5.5 Match Audio Director (`app/audio.hpp`, `app/audio.cpp`, `app/session_controller.{hpp,cpp}`, `app/main.cpp`)

A small, pure, zero-UI state machine `MatchAudioDirector` inside `edgecase_app_core`:
```cpp
struct AudioDirectorContext {
    SessionMode mode{SessionMode::TrainingLab};
    bool paused{false};
    bool in_preview{false};
    bool modal_open{false};
    bool match_over{false};
    uint8_t starting_stocks{0u};

    // Studio Music Editor live audition override (only set when Studio Music tab is active)
    bool studio_music_override{false};
    MusicTrackId studio_track{MusicTrackId::ForgePulse};
    bool studio_override_intensity{false}; // false = "Auto (Live)", true = force studio_intensity
    MusicIntensity studio_intensity{MusicIntensity::Normal};
};
```
**Builder-check call (Online Rollback-Proof State Source):** Expose a read-only `[[nodiscard]] const sim::GameState& latest_confirmed_state() const noexcept` accessor on `SessionController` (returning `*online_peer_->confirmed_state(online_peer_->last_synced_state_frame())` during `OnlineMatch` when available, otherwise `current_state_`). Instant combat SFX (`audio.on_state_step`) continues reading live `session.state()` for zero-latency hit feedback, while `MatchAudioDirector::update(...)` reads `session.latest_confirmed_state()` so online announcer callouts (`KO`, `FinalTwo`, `LastStock`, `Game`) and music climax latches never misfire on speculative rolled-back frames.

`MatchAudioDirector::update(const sim::GameState& state, const AudioDirectorContext& ctx, FeelAudio& audio)`:
- **Track Selection & Studio Audition Override (Builder-check call):** When `ctx.studio_music_override` is true AND `ctx.mode != SessionMode::OnlineMatch` AND `!ctx.modal_open`, selects `ctx.studio_track` (variant `0`) and — when `ctx.studio_override_intensity` is true — forces `ctx.studio_intensity` directly so the user can live-audition any track in `Mellow`/`Normal`/`Tension`/`Climax`/`Victory` from Training Lab! Opening the Online Modal (`ctx.modal_open`) or entering `OnlineMatch` always supersedes Studio override (dropping to `Mellow` in the lobby modal). Otherwise selects `music_track_for_stage(static_cast<sim::StageId>(state.stage.stage_id))` (with custom slot variant `0..3` for `Custom1..4`). Always activates `audio.set_music_playing(true)` during normal app execution.
- **New Match / Reset Detection:** Resets per-match announcer latches (`fight_announced_`, `final_two_announced_`, `last_stock_announced_`, `game_announced_`, `peak_alive_count_`, and per-slot last stocks/respawn tracking) whenever `mode` changes, `state.stage.stage_id` changes, `state.frame == 0`, or `state.frame < last_frame_` (F5 reset / rematch / rewind).
- **Announcer Triggers (LocalVersus & OnlineMatch ONLY, suppressed when `in_preview` or `modal_open`):**
  - `Fight`: Fires once when `!fight_announced_ && !ctx.match_over && state.frame >= 1 && state.frame <= 30`.
  - `Game`: Fires once when `ctx.match_over && !game_announced_` (overrides any same-frame `KO`).
  - `KO`: Fires when any fighter loses a stock / enters `Respawn` / becomes `Inactive` on a confirmed step where `!ctx.match_over` **AND** (if `starting_stocks > 0`) `alive_count >= 2` — suppressing `"KO!"` on any match-ending final KO so `"KO!"` can never collide with `"GAME!"`.
  - `FinalTwo`: In stock matches (`starting_stocks > 0`) that started with `>= 3` active fighters (`peak_alive_count_ >= 3`), fires once when `alive_count` drops to exactly `2` and `!ctx.match_over`.
  - `LastStock`: In stock matches (`starting_stocks > 0`) when `alive_count == 2`, ALL surviving fighters have `stocks == 1`, `starting_stocks >= 2` (so 1-stock matches don't yell `"LAST STOCK!"` on frame 1), `!last_stock_announced_`, and `!ctx.match_over` (takes precedence over `FinalTwo` if both trigger on the exact same frame).
- **Music Intensity Calculation (Builder-check call — distinct `Normal` / `Tension` / `Climax` bands):**
  - If `ctx.paused || ctx.in_preview || ctx.modal_open || ctx.mode == SessionMode::TrainingLab` -> `MusicIntensity::Mellow`.
  - Else if `ctx.match_over` -> `MusicIntensity::Victory`.
  - Else evaluate surviving fighters (`active != 0 && action_state != Inactive`): compute `alive_count`, `min_stocks`, `max_stocks`, `max_damage`, and `max_last_stock_damage` (highest damage among fighters currently at `stocks == 1`).
    - **Stock match (`starting_stocks > 0`):**
      - `Climax` (beat drop + `+6%` tempo + lead):
        1. **3–6P Final-Two showdown:** `peak_alive_count_ >= 3 && alive_count == 2 && max_stocks <= 2`, OR
        2. **Both survivors on final stock:** `alive_count == 2 && max_stocks == 1 && (starting_stocks >= 2 || max_damage >= 70.0f)` (so 2P 1-stock matches open cleanly in `Normal` during `"FIGHT!"` and drop into `Climax` once near-death damage hits!), OR
        3. **Near-death last stock comeback:** `alive_count >= 2 && min_stocks == 1 && max_last_stock_damage >= 100.0f`.
      - `Tension` (filter open + stereo arp + `+2.5%` tempo):
        - `max_damage >= 90.0f`, OR (`starting_stocks >= 2 && min_stocks == 1` — one fighter down to last stock while opponent has `2+` stocks), OR (`peak_alive_count_ >= 3 && alive_count == 2`).
      - Otherwise `Normal`.
    - **Infinite-stock Versus (`starting_stocks == 0`):**
      - `Climax`: `max_damage >= 145.0f`.
      - `Tension`: `max_damage >= 90.0f`.
      - Otherwise `Normal`.

---

### 5.6 UI Integration (`app/debug_ui.{hpp,cpp}`, `app/music_editor_ui.{hpp,cpp}`, `app/main.cpp`)

#### A. Player & Studio Display & Audio Controls (Both `STUDIO=ON` and `STUDIO=OFF`)
- Replace `bool audio_muted` + `float audio_volume` in `LabUiState` with `AudioSettings audio_settings{AudioSettings::defaults()}` and `bool audio_settings_dirty{false}`.
- In BOTH **`##OnlineDispCard`** and **`##SessionDisplayCard`** in `app/debug_ui.cpp` (extracting a shared internal helper `draw_audio_controls_block(FeelAudio& audio, LabUiState& ui)` so both cards stay 100% identical and clean!):
  - Row 1: `Mute All` checkbox + `Master` slider (`0.00..1.00`)
  - Row 2: `SFX Vol` slider (`0.00..1.00`)
  - Row 3: `Music` checkbox + `Music Vol` slider (`0.00..1.00`)
  - Row 4: `Announcer` checkbox + `Voice Vol` slider (`0.00..1.00`)
  - Row 5 (subtle monospace status strip): Active track name + adaptive intensity pill (e.g., `Track: Hexgrid Overdrive  [CLIMAX]`, or `Music Off` when disabled).
- Any widget edit immediately calls `audio.set_settings(ui.audio_settings)` and sets `ui.audio_settings_dirty = true` (saved with `0.25s` debounce in `app/main.cpp` via `edgecase_audio.json`, flushed on shutdown).

#### B. Studio Music Editor Tab & Bottom 16-Step Timeline (`#if EDGECASE_ENABLE_STUDIO`, `app/music_editor_ui.{hpp,cpp}`)
- Added as a 5th tab **`"Music"`** inside `Content Studio (Stage / Fighter / Moves / Anim / Music)` in `app/debug_ui.cpp` (compiled ONLY when `EDGECASE_BUILD_STUDIO=ON`, matching `app/anim_editor_ui.cpp`).
- **Right-Side Studio Drawer Inspector (`draw_music_editor_studio_tab`):**
  1. **TRACK & LIVE MODE AUDITION card:**
     - `Track` combo (`Forge Pulse (Arena)`, `Neon Drift (Dreamscape)`, `Hexgrid Overdrive (FinalGrid)`, `Citadel Surge (Spire)`, `Circuit Bit (Custom)`).
     - **Mode Audition Pills** (`Auto` | `Mellow` | `Normal` | `Tension` | `Climax` | `Victory`) — defaults to forced **`Normal`** when entering the Music tab (so edits to `Snare`/`Bass`/`Plucks` are immediately crisp and audible from Training Lab instead of muffled in `Mellow`!), while clicking any pill immediately auditions your edited track under that adaptive mode!
     - `"Test Beat Drop"` button (switches Mode Audition to forced `Climax` AND calls `audio.trigger_music_beat_drop()` to unconditionally run the 8-step riser -> beat drop even if already in `Climax`!) + `"Restart Song"` button (`audio.restart_music_bar()`, jumps cleanly to `Bar 1, Step 1`).
     - `"Save Track JSON"` (writes `data/music/<slug>.json`) and `"Reset Default"` (restores factory preset for that track).
  2. **TEMPO, KEY & 4-BAR CHORDS card:**
     - `BPM` slider (`85–155`), `Key` combo (`C..B`), `Scale` combo (`Natural Minor` / `Dorian`).
     - 4 compact chord-bar combos (`Bar 1`, `Bar 2`, `Bar 3`, `Bar 4`) choosing from strictly diatonic chords (`i`, `ii°/ii`, `III`, `iv`, `v`, `VI`, `VII`).
  3. **LAYER MIXER & SYNTH TONE card:**
     - One compact row per layer (`Kick`, `Snare`, `Hats`, `Bass`, `Plucks`, `Arp`, `Lead`): clickable `M` (Mute) pill + `Vol` slider (`0.0..1.0`) + live active indicator dot showing whether the current adaptive mode plays that layer!
     - 3 macro synth sliders: `Bass Warmth` (LP cutoff Hz), `Bass Grit` (resonance Q), `Pluck Echo` (ping-pong delay mix).
- **Bottom 16-Step Timeline Dock (`draw_music_editor_bottom_timeline`):**
  - Follows Animation Studio's exact lifecycle (`app/debug_ui.cpp:373, 506, 1534`): opens across the bottom of the viewport while `ui.music_editor.active` is true (hiding bottom Fighter HUD cards so they never overlap, staying docked if `F1` hides the right-side drawer so you can playtest while watching/tweaking the loop, and closing/clearing `studio_music_override` immediately upon switching to another Studio tab, collapsing Content Studio, clicking the timeline's `Close` button, or entering `OnlineMatch`).
  - Header bar: Track name, live `Bar X/4  Step YY/16`, active mode badge (`[NORMAL]`, `[CLIMAX]`, etc.), and one-line legend (`L-Click: Edit/Cycle  |  R-Click: Clear  |  Wheel: Pitch In-Key`).
  - **7-Lane × 16-Step Grid** styled with Edgecase's dark obsidian/amber palette:
    - Live glowing **amber playhead column** tracking `audio.music_playback_snapshot()` (`bar_index`, `step_index`, `intensity`, `bpm_effective`).
    - Drum lanes (`Kick`, `Snare`, `Hats`): L-click cycles `Off -> Hit -> Accent`; R-click clears.
    - Melodic lanes (`Bass`, `Pluck`, `Arp`, `Lead`): L-click adds/cycles clean chord/scale degrees (`Rest -> 1 -> 3 -> 5 -> 8 -> ...`); mouse wheel while hovering a cell steps smoothly up/down through **in-key scale degrees only** (displaying note name like `D`, `F`, `A`, `C` so you never hit a bad note!); R-click clears to Rest.
    - Lanes gated off by the currently auditioned mode (e.g., `Lead` during `Normal`) render slightly dimmed with a subtle tooltip (`Active in Climax`) while remaining fully editable!
  - Every edit calls `audio.set_music_track_def(selected_track, def)` immediately so you hear changes in real time while the loop plays!

---

### 5.7 What's Left to the Builder

- Exact formant frequency/bandwidth lookup tables (`F1/F2/F3`, phoneme durations in ms, and pitch contours) for the 5 announcer scripts (`Fight`, `KO`, `FinalTwo`, `LastStock`, `Game`), tuned for maximum robotic clarity and punch.
- Factory default `MusicTrackDef` compositions inside `MusicBank::defaults()` for the 5 stage tracks (`ForgePulse`, `NeonDrift`, `HexgridOverdrive`, `CitadelSurge`, `CircuitBit`), following strict diatonic music theory and *Hotline Miami* / *deadmau5* sparse-groove restraint.
- Internal per-cue DSP tuning constants (cutoff frequencies, Q values, oscillator ratios, envelope times) for the 12 stereo SFX cues.
- Exact helper function signatures inside `app/voice_synth.cpp`, `app/music_synth.cpp`, and `app/music_editor_ui.cpp` as long as public contracts, zero-allocation real-time safety, finite `[-1, 1]` bounds, and stereo separation invariants hold.

---

### 5.8 Verification Strategy

- **Unit Tests (`tests/test_app_helpers.cpp`, headless via `edgecase_app_helpers_tests`):**
  1. Existing `test_feel_audio_state_diff_triggers_and_dsp_bounds` stays GREEN unmodified (silence on identical states when music idle, exact 0.0f when muted, finite bounds across all cues).
  2. **Stereo Spatial SFX Test:** Left-side fighter hit/KO produces significantly higher Left-channel RMS than Right-channel RMS (`rms_L > rms_R * 1.4`); right-side produces `rms_R > rms_L * 1.4`; new cues (`DoubleJump`, `Land`, `Grab`, `Roll` dodge, neutral floor `Tech`, frame-1 `ShieldBlock`) all trigger cleanly with finite `[-1, 1]` output.
  3. **Robot Announcer Test:** All 5 `AnnouncerCue`s (`Fight`, `KO`, `FinalTwo`, `LastStock`, `Game`) render non-silent finite stereo audio with non-zero stereo width (`L != R`), smooth music ducking scalar `> 0.25` while speaking and returning to `~0.0` after completion, and priority override (`Game` preempts/supersedes `KO`).
  4. **Adaptive Data-Driven Music Engine Test:** All 5 `MusicTrackId`s produce non-silent finite stereo audio with real stereo width (`max(|L - R|) > 0.01f`), `Mellow` attenuates high-frequency energy compared to `Normal`, entering `Climax` raises tempo (`bpm_multiplier > 1.04`) and triggers the riser-to-drop transition, muting all layers or toggling `music_enabled = false` silences music cleanly while SFX still plays, and editing a `MusicTrackDef` (e.g., muting `Lead` or changing `bpm`) reflects across modes immediately.
  5. **Music Track JSON IO & Sanitization Test:** `save_music_track_file` / `load_music_track_file` / `autoload_music_bank` round-trip cleanly and sanitize out-of-range/NaN BPM, scale degrees, gains, and filter knobs.
  6. **MatchAudioDirector State-Machine Test:** Training Lab stays `Mellow` with zero announcer triggers; Versus start fires `Fight` once; mid-match KO fires `KO`; 3P->2P fires `FinalTwo`; 2P last-stock fires `LastStock` + `Climax`; 2P 1-stock opens in `Normal` and enters `Climax` at `>= 70%`; speculative/pre-confirm final KO (`alive_count <= 1 && !match_over`) suppresses `KO` without firing `Game` early; confirmed `match_over = true` fires `Game` (and NOT `KO`) + `Victory`; Studio audition override forces chosen track/intensity in non-Online modes and yields back on `modal_open` or `OnlineMatch`; F5 reset resets latches cleanly.
  7. **Audio Settings Persistence Test:** `edgecase_audio.json` round-trip save/load, NaN/out-of-range sanitization, and `UserConfigPaths::audio_json` path construction.
- **Full 4-Config CMake & Hygiene Gate:**
  - `Debug STUDIO=ON` (`8/8` CTest), `Release STUDIO=ON` (`8/8` CTest + GPU smoke `chk=0x982B3902D5DF46CE desyncs=0 gl_err=0`), `Release STUDIO=OFF` (verifies `app/music_editor_ui.cpp` excluded cleanly from Player Client!), `Release APP=OFF` (`online_tests`), `SIM_HYGIENE_CLEAN`, `BRAND_SCAN_ZERO_HITS`, 0 warnings.
