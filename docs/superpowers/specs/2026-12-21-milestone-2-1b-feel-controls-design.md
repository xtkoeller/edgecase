# Edgecase — Milestone 2.1b Short Design Specification: Movement Articulation, High-Refresh Interpolation & Rebindable Controls

**Date:** 2026-12-21
**Status:** Approved
**Phase:** Phase 2 — Feel Polish (Milestone 2.1b, preceding Milestone 2.2 Editors)

---

## 1. Intent & Scope
Follow up the playable Milestone 2.1 build with three targeted feel and usability upgrades requested after first playtesting:
1. **Knee & Elbow Articulation (`sim/anim.hpp`):** Make `Walk`, `Run`, `Idle`, `Jump`, and `Fall` bend knees and elbows naturally instead of holding straight limbs, while expanding keyframe capacity (`kMaxKeysPerKeyframe = 19`, `kMaxKeyframesPerClip = 6`) for Milestone 2.2's Animation Editor.
2. **High-Refresh Monitor Scaling (`app/`):** Let 120/144/240+ Hz displays render smoothly via `app/`-side `prev_state -> curr_state` interpolation (`alpha = sim_accum / (1/60)`) with automatic teleport snap guards and a UI toggle—keeping `sim/` locked at exact 60 Hz for cross-refresh-rate and cross-OS (Windows/Linux) determinism.
3. **Per-Player Rebindable Controls + JSON Save/Load (`app/`):** Give every player slot (`P1..P6`) editable keyboard and gamepad bindings (via interactive "Press key/button to bind..." capture UI) persisted automatically to `edgecase_controls.json` using header-only `nlohmann/json` (`v3.12.0` via CMake `FetchContent`, also setting up Milestone 2.2's data editors).

## 2. Approach & Trade-Offs
- **Selected:** Fixed 60 Hz `sim/` + `app/` render interpolation + `nlohmann/json` (`v3.12.0`) per-player control profiles.
- **Rejected:** Raising `sim/` tick rate above 60 Hz (breaks frame data & cross-refresh-rate rollback parity); writing a throwaway `.ini` parser right before Milestone 2.2 needs nested JSON for stages/characters/animations.

## 3. Constraints
- `sim/` remains strictly zero-dependency, zero-float, zero-heap-allocation (`HYGIENE_CLEAN`).
- `nlohmann_json` links ONLY into `edgecase_app_core` / `edgecase_app` / `edgecase_app_helpers_tests` (never `edgecase_sim` or `edgecase_net`).
- All code remains portable C++20 / SDL3 / OpenGL 3.3 Core across Windows and Linux (native builds + cross-platform determinism).
- `edgecase_controls.json` is git-ignored; corrupt or missing files fall back cleanly to defaults without crashing.
