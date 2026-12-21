# EDGECASE — Technical Kickoff & Phase 1 Specification

## 1. Project Identity & Vision
**Edgecase** is a competitive, up-to-6-player platform fighter built for PC with the crisp, explosive, low-latency feel of *Super Smash Bros. (64)*.

* **Theme & Aesthetic:** Pure, high-contrast digital/telemetry minimalism (signal waveforms, crisp vector/geometric clarity, clean competitive readability).
* **Core Gameplay Loop:** Percentage-based knockback physics, high hitstun combos, lethal single-occupant edge-guarding, and blast-zone ringouts.
* **North Star:** Zero-lag feel over the internet with up to 6 friends. Latency and determinism are first-class architectural requirements, not afterthoughts.

---

## 2. Tech Stack & Architecture
We are bypassing heavy general-purpose engines (Unity/Unreal) in favor of a lightweight, deterministic C++20 micro-engine.

* **Language & Build:** C++20, CMake
* **Shell / Presentation (`app/`):** SDL3 (windowing, input, audio), OpenGL (rendering), Dear ImGui (live hitbox viewer, frame-by-frame scrubber, rollback/latency simulator, physics tuning).
* **Simulation Core (`sim/`):** Zero-dependency, headless C++20 static library. **Must not** include SDL3, OpenGL, ImGui, or OS-specific headers.
* **Networking (`net/`):** Rollback netcode (GGPO-style ring buffer or `pond3r/ggpo`), constant 2-frame input delay baseline, Steam Networking Sockets (or lightweight UDP relay) for 6-player NAT traversal.

### Repository Layout
```text
edgecase/
├── CMakeLists.txt
├── sim/                    # Headless, 100% deterministic simulation (ZERO external deps)
│   ├── fixed.hpp           # Q16.16 fixed-point math & trig lookup tables
│   ├── rng.hpp             # Deterministic xorshift32 PRNG
│   ├── input.hpp           # Compact 6-player InputFrame bitmask
│   ├── state.hpp           # Flat POD GameState, FighterState, StageState
│   ├── physics.hpp/.cpp    # Movement, gravity, knockback, launch decay, collision
│   ├── combat.hpp/.cpp     # Hitbox/hurtbox checks, hitlag, hitstun, ledge rules
│   └── sim.hpp/.cpp        # step_frame(GameState&, const FrameInputs&) & checksum()
├── net/                    # Rollback manager, state ring buffer, transport
│   ├── rollback.hpp/.cpp   # Save/load POD snapshots, resimulate up to 8 frames
│   └── transport.hpp/.cpp  # Mock loopback (Phase 1) -> UDP / Steam Sockets (Phase 2)
├── app/                    # Dumb rendering, audio, and Dear ImGui dev tools
│   ├── main.cpp
│   ├── renderer.hpp/.cpp   # SDL3 + OpenGL minimalist box/stage renderer
│   └── debug_ui.hpp/.cpp   # Dear ImGui hitbox overlay, live tuning, netcode stress UI
└── tests/                  # Headless determinism & rollback soak tests
    └── test_rollback.cpp   # 6-player, 10,000-frame checksum verification harness
```

---

## 3. Non-Negotiable Determinism Rules (`sim/`)
Any violation of these rules will cause silent desyncs in 6-player rollback:

1. **No Floating-Point Math:** Never use `float` or `double` anywhere inside `sim/`. Use a custom `Fixed32` (`Q16.16` backed by `int32_t`, with `int64_t` intermediates for multiply/divide).
2. **Flat POD `GameState`:** The entire match state (all 6 fighters, projectiles, stage timers, RNG state, frame counter) must live in a single trivially copyable struct (`static_assert(std::is_trivially_copyable_v<GameState>)`). No pointers, no `std::vector`, no heap allocations per tick.
3. **Fixed 60 Hz Tick:** All velocities, accelerations, hitstun, and frame data are expressed in exact ticks ($1/60\text{ s}$).
4. **Deterministic Containers & Iteration:** Use fixed-size `std::array` only. Never iterate over hash maps (`std::unordered_map`).
5. **Per-Frame Checksum:** Compute a fast deterministic hash (e.g., `FNV-1a` over the raw `GameState` bytes) every frame to catch desyncs immediately during testing.

---

## 4. Smash 64 Physics & Ruleset Baseline
Use *Smash 64* as the mechanical reference because its ruleset is lean and high-impact:

* **Knockback Formula:**
  $$KB = \left(\left(\left(\left(\frac{p}{10} + \frac{p \cdot d}{20}\right) \cdot w \cdot 1.4\right) + 18\right) \cdot s + b\right) \cdot r$$
  Where $p$ is post-hit percentage, $d$ is move damage, $w$ is target weight factor (heavier fighters have a *lower* $w$), $s$ is knockback scaling (divided by 100), $b$ is base knockback, and $r$ is situational ratio (e.g., `0.67` for crouch cancel).
* **Hitstun:** $\text{Hitstun Frames} = \lfloor 0.533 \times KB \rfloor$, driving the signature combo-heavy feel.
* **Launch Velocity Decay:** Linear per-frame decay of launch velocity (baseline $\approx 0.051\text{ units/frame}$, tunable in fixed-point).
* **Lean Action Set:** No air-dodging, no side-specials, no charging smash attacks.
* **Ledge Rules:** Single-occupant edgehogging (no ledge trumping). Hanging on a ledge permits 4 options: **Climb**, **Attack**, **Roll**, or **Drop**.

---

## 5. Phase 1: Headless Core & Rollback Harness
**Recommended Antigravity Config:** **Standalone Neon High** (skip Orchestrator for Phase 1 to prevent subtle determinism bugs across handoffs).

### Milestones
- [ ] **1.1 Math & State Foundation:** Implement `Fixed32` (`Q16.16`), `xorshift32`, `InputFrame` (compact bitmask for 6 players), and the trivially copyable `GameState` struct.
- [ ] **1.2 Minimal Fighter FSM & Stage:** Implement a 1-stage, 1-archetype fighter with states: `Idle`, `Run`, `Jump`, `Fall`, `Attack`, `Hitlag`, `Hitstun`, `LedgeHang`, `Respawn`. Include AABB stage/platform collision, blast zones, and basic hitbox/hurtbox intersection.
- [ ] **1.3 Rollback Ring Buffer:** Implement snapshot save/load (ring buffer of 16 frames) and resimulation loop supporting up to 8 frames of rollback.
- [ ] **1.4 6-Player Soak Test (Exit Gate):** Build `tests/test_rollback.cpp` simulating 6 independent `GameState` instances with injected artificial latency (80ms ping, 15ms jitter, forced 6-frame rollbacks).

**Phase 1 Exit Criteria:** All 6 simulated clients complete **10,000 frames** with **0 checksum mismatches** and average single-frame resimulation time well under `1.0 ms`.

---

## 6. Phase 2: Renderer, Dev Tools & Feel (Next)
**Recommended Antigravity Config:** **Orchestrator — Neon Medium (Planner) + Hydrogen/Helium Medium (Executor)**.

- Wire up SDL3 + OpenGL to render fighters, stage geometry, and blast zones from `GameState`.
- Add Dear ImGui overlay: live hitbox/hurtbox toggle, frame-step/rewind scrubber, live knockback/gravity sliders, and network latency simulator.
- Tune movement, short-hop/full-hop, ledge snapboxes, and hitlag until 2–6 player local play feels snappy.

---

## 7. Antigravity Kickoff Prompt
Copy and paste this into a fresh **Standalone Neon High** session once `edgecase_kickoff.md` is in your repo:

> Read `edgecase_kickoff.md` carefully. We are starting **Phase 1 (Milestones 1.1 through 1.4)**.
>
> Initialize the CMake project structure (`sim/`, `net/`, `tests/`) and implement Milestone 1.1 (`Fixed32` Q16.16 math, deterministic PRNG, compact 6-player `InputFrame`, and the trivially copyable POD `GameState` with `FNV-1a` checksumming). Enforce all determinism rules strictly—zero floats and zero heap allocations in `sim/`. Include unit tests verifying `Fixed32` arithmetic and `GameState` POD/checksum invariants, then build and run the tests.