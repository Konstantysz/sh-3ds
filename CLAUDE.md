# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Build Commands

```bash
# Configure (first run downloads vcpkg deps — OpenCV takes 10-30 min)
cmake --preset ninja-debug

# Build
cmake --build --preset ninja-debug

# Run all tests
ctest --preset ninja-debug

# Run only the fast unit tests, or one test executable
ctest --preset ninja-debug -LE integration
./build/ninja-debug/tests/unit/Core/TestTypes

# Release build
cmake --preset ninja-release && cmake --build --preset ninja-release
```

Requires `VCPKG_ROOT` environment variable pointing to vcpkg installation.

## Coding Standards

**Naming:** PascalCase for classes, structs, functions, enums. camelCase for ALL variables including members — no trailing underscores. No `I` prefix on interfaces (`FrameSource`, not `IFrameSource`).

**Files:** Headers are `PascalCase.h`, sources are `PascalCase.cpp`, tests are `TestPascalCase.cpp`. Config files are `snake_case.yaml`.

**Style:** Allman braces, 4-space indent, 120-char line limit, right-aligned pointers (`Type *ptr`). Function definition order in `.cpp` must match declaration order in `.h`. Each function in a header has one `@param` for each parameter. The pre-commit hook `tools/check_cpp_style.py` checks both rules.

**C++20:** Use concepts, ranges, designated initializers, `std::span`. OpenCV headers use `.hpp` extension (`<opencv2/core.hpp>`).

**Include order** (enforced by .clang-format): local project headers → sh3ds headers → third-party (opencv, spdlog, yaml-cpp, CLI) → standard library. Each group separated by blank line.

**TDD:** Red → Green → Refactor. Write GTest first, watch it fail, then implement.

## Architecture

The C++ code is the single source of truth. If a document disagrees with the code, correct the document.

`Pipeline::Orchestrator` is the bot. It owns all components below and is the only place with hunt logic:

```
FrameSource → DebugLayer (GUI, render loop) → Orchestrator::ProcessFrame()
                                                 ScreenDetector + FramePreprocessor   camera frame → two warped screens + ROIs
                                                 GameStateFSM                         ROIs → game state
                                                 ShinyDetector                        sprite ROI → verdict
                                                 HuntStrategy                         state + verdict → decision
                                                 InputAdapter                         decision → 3DS (UDP 4950)
```

The render loop calls `Orchestrator`, so no pipeline code may sleep. Time-based work is in `Orchestrator::Poll()`.

**Abstract bases** (no `I` prefix) in `src/`:

- `FrameSource` — frame acquisition (`MjpegFrameSource` live; `FileFrameSource`, `VideoFrameSource` replay)
- `GameStateFSM` — game state tracking (`CXXStateTreeFSM`)
- `ShinyDetector` — shiny detection (`DominantColorDetector`)
- `HuntStrategy` — hunt decisions (`SoftResetStrategy`)
- `InputAdapter` — 3DS input injection (`Luma3DSInputAdapter`; `MockInputAdapter` for testing)

**Safety rule:** the bot resets a checked Pokemon only after `shiny_check_frames` consecutive `NotShiny` verdicts. Every other outcome stops the bot and calls the user. A stuck state in `recovery.on_stuck.no_reset_states` (the states that can hold the starter) also stops the bot. Never weaken this: a lost shiny cannot be recovered.

**Logging:** `Kappa::Logger` macros — `LOG_TRACE/DEBUG/INFO/WARN/ERROR/CRITICAL`.

**State graph:** states, transitions and time limits are C++ code in `FSM/HuntProfiles.cpp`. The YAML gives only the detection parameters and the input sequences for these states. A new game or hunt needs a new C++ profile.

**Config:** `config/hardware.yaml` (camera, 3DS address, logging) + `config/hunts/<id>.yaml` (ROIs, detection params, input sequences, shiny detector). Names that do not exist are rejected at startup.

**Runtime files** (git-ignored, relative to the working directory): `stats/<hunt_id>.yaml`, `screenshots/`, `logs/`.

## Key Constants

3DS screen resolutions are defined in `src/Core/Constants.h`:

- Top screen: 400x240 (5:3), bottom screen: 320x240 (4:3)
- Use `Core::kTopScreenWidth`, `Core::kBottomScreenAspectRatio`, etc. — never hardcode these values

Hardware constants:

- Luma3DS InputRedirection: UDP port 4950, 20-byte packets, active-low buttons, touch = `(1 << 24) | (y12 << 12) | x12`. The 3DS keeps the last packet forever. It does not work in DS mode.
- Soft reset combo: `L|R|SELECT|START = 0x030C`
- Button bitmask: A=0x001, B=0x002, SELECT=0x004, START=0x008, R=0x100, L=0x200

## Test Structure

Tests use the `sh3ds_add_test(name source module type)` helper in `tests/CMakeLists.txt`. Test names match `TestPascalCase` convention. Unit tests use synthetic `cv::Mat` frames with known HSV colors — no external image files.

Integration tests run the real hunt config on camera recordings in `video_replays/` (git-ignored) and are skipped without them. `TestSoftResetLoop` proves the safety rule. Run it after each change to the detector, the strategy or the hunt YAML.

## Release Versioning

Each milestone is a pre-release: v0.1.0 (replay pipeline), v0.2.0 (live camera), v0.3.0 (automation loop), v0.4.0 (production bot). Update `CHANGELOG.md` with each release.

## Agent skills

### Issue tracker

Issues live in GitHub Issues (`Konstantysz/sh-3ds`, `gh` CLI). See `docs/agents/issue-tracker.md`.

### Triage labels

The five default triage labels. See `docs/agents/triage-labels.md`.

### Domain docs

Single-context: `GLOSSARY.md` and `docs/adr/` at the repo root. See `docs/agents/domain.md`.
