# Edgecase

A deterministic, 2–6 player PC platform fighter built in C++20 with fixed-point physics, UDP rollback netcode, persistent online lobbies, and native Windows + Linux builds.

## Highlights

- **Deterministic Simulation (`sim/`):** Zero-dependency fixed-point (`Q16.16`) engine running at 60 Hz with full state serialization for rock-solid rollback.
- **Online Multiplayer (`net/` + `edgecase_server`):** Built-in UDP rollback netcode, single-port (`7777/udp`) lobby/relay server, accounts, pairwise 2–6P ELO, leaderboard, and match history.
- **12-Slot Roster & Signature Specials:** 6 built-in fighters (`Vanguard`, `Striker`, `Blitz`, `Zephyr`, `Titan`, `Quake`) plus 6 customizable slots (`Custom 1–6`), with unique specials including chargeable punches, terrain-hugging seismic waves, ability copy, and projectile reflection.
- **8 Multi-Tone Stages:** Diverse layouts with sloped terrain, foot-slope alignment, and toggleable stage hazards.
- **Stylized Presentation & Audio:** Custom OpenGL 3.3 renderer, impact VFX, toggleable controller rumble, procedural stereo audio, announcer voice synth, and adaptive music.
- **Clean Player Shipping + Auto-Updates:** Player releases ship with studio tools stripped (`EDGECASE_BUILD_STUDIO=OFF`) and built-in SHA-256 verified **Update & Restart**.

## Download & Play

Grab the latest Windows `.zip` or native Linux `.AppImage` from [Releases](https://github.com/xtkoeller/edgecase/releases/latest).

See [docs/releasing-and-packaging.md](docs/releasing-and-packaging.md) for install, auto-update, and release packaging details, and [docs/hosting-server.md](docs/hosting-server.md) for hosting `edgecase_server`.

## Building from Source

Requires CMake 3.20+ and a C++20 compiler (MSVC on Windows, GCC/Clang on Linux).

```bash
# Full desktop build (with Content Studio)
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure

# Player-only client (no Studio UI)
cmake -S . -B build_player -DCMAKE_BUILD_TYPE=Release -DEDGECASE_BUILD_STUDIO=OFF
cmake --build build_player --config Release --target edgecase_app

# Headless online lobby & relay server (no SDL3 / OpenGL / ImGui required)
cmake -S . -B build_server -DCMAKE_BUILD_TYPE=Release -DEDGECASE_BUILD_APP=OFF
cmake --build build_server --config Release --target edgecase_server
```
