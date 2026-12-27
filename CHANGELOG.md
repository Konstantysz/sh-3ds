# Changelog

## [Unreleased]

### Added

- `Luma3DSInputAdapter` and Start/Stop automation in the GUI
- Hunt statistics in `stats/<hunt_id>.yaml`: encounters, shinies, uncertain checks, forced resets, hunt time
- Alarm that repeats until the user silences it, and a screenshot, at each automatic stop
- Stop when the camera gives no frames (`camera_stall_timeout_s`)
- `camera.rotation_degrees`, which was documented but had no effect
- Log file (`log_file`, `log_level`), which was configured but had no effect
- Input for the `resetting` state: skips the intro and the title screen

### Changed

- The bot resets only after `shiny_check_frames` consecutive `NotShiny` verdicts. An uncertain check stops the bot; before, it caused a reset.
- `Orchestrator` is the only bot loop. The GUI supplies frames and shows the result.
- `wait_after_ms` is now the pause after the release. Before, a repeated press could reach the game as one long press.
- The keepalive repeats the last command each 50 ms. Before, it released all buttons.
- Hunt configs with unknown states, ROIs, methods or buttons, or without a shiny check, are rejected at startup
- Hardware configs with unknown keys or an unknown `console.type` are rejected at startup
- A stuck state after the starter pick stops the bot (`recovery.on_stuck.no_reset_states`); before, it forced a reset
- The bot stops when the camera image shows no 3DS screens (`camera_stall_timeout_s`)
- A dry run does not recover a stuck state
- Git no longer tracks `config/hardware.yaml`. Copy `config/hardware.example.yaml` to create it.
- A pre-commit hook checks the C++ method order and the `@param` comments
- CI builds the project and runs the unit tests on each pull request. `vcpkg.json` pins the package versions.

### Fixed

- Shiny detector read the top screen, but the sprite is on the bottom screen
- Touch packets used a wrong format, so the 3DS ignored them
- Watchdog retry limit restarted at each recovery
- Camera timeouts had no effect
- Double free of the replay source at exit
- Crash at exit after the camera connection was lost

### Removed

- `ConfigDrivenFSM`, `HistogramDetector`, the old split config loaders, and config fields without effect

## [0.2.1] - 2026-03-17

### Added

- Initial README with architecture overview, build instructions, configuration reference, and hunt profile documentation

## [0.2.0] - 2026-03-15

### Added

- `MjpegFrameSource` — live MJPEG stream via `cv::VideoCapture`; reconnect logic configurable via `CameraConfig`
- Background capture thread in `DebugLayer`; render loop no longer blocks on `Grab()`
- Live mode UI: `● LIVE` badge, grab FPS counter, frame count in Playback panel
- `--replay` CLI flag is now optional; omitting it activates live camera mode
- Camera factory dispatch in `BuildPipeline`: `mjpeg` → `MjpegFrameSource`, replay path → `FileFrameSource`/`VideoFrameSource`
- MJPEG config example documented in `config/hardware.yaml`
- `resetting` FSM state between `pokemon_summary` and `load_game` to fix premature `load_game → game_start` transition on soft reset
- `analyze_frames.py` tool for frame-level pipeline inspection
- Integration test `XYStarterFennekinLive` for real camera footage (skipped when frames absent)

### Fixed

- Mutex UB in `MjpegFrameSource::TryReconnect` — `lock_guard` + raw `mutex.unlock()`/`lock()` caused double-unlock (UB); replaced with `unique_lock` passed by reference
- `MjpegFrameSource::Open()` now calls `capture.release()` before reopening, making it safe to call without an intervening `Close()`
- `DebugLayer` destructor now joins capture thread before releasing `videoWriter`
- Capture thread now exits cleanly when frame source is permanently closed (exhausted reconnects)
- `TestHuntProfiles` fixture was missing `"resetting"` state — `CreateXYStarterSRSucceedsWithCompleteParams` was incorrectly throwing
- Unnecessary `cv::Mat::clone()` in `DebugLayer::ProcessFrame` replaced with refcounted shallow copy (O(1))

## [0.1.0] - 2026-03-09

### Added

- Project skeleton: CMake + vcpkg, .clang-format, .clang-tidy, .pre-commit-config
- Core types, config system (YAML), abstract pipeline interfaces, logging via Kappa
- `FileFrameSource` / `VideoFrameSource` — replay from PNG dir or video file
- `FramePreprocessor` — perspective warp, ROI extraction, dual-screen support
- `ScreenDetector` — automatic 3DS screen detection via contour + aspect-ratio classification
- `CXXStateTreeFSM` — state machine backed by CXXStateTree; detection methods: `color_histogram`, `dominant_color`, `template_match`, `intensity_event`, `always_true`
- `IntensityEventDetector` — causal Drop+Raise brightness cycle detector
- `ColorImprovement` — Gray World WB → CLAHE → gamma LUT
- `DominantColorDetector`, `HistogramDetector` — shiny detection backends
- `SoftResetStrategy`, `Orchestrator` — hunt loop with watchdog and dry-run mode
- Unified hunt config: single YAML per hunt (`config/hunts/<id>.yaml`)
- ImGui debug GUI (`SH3DSDebugApp`) with replay playback and dual-screen view
- 159 tests passing (unit + integration), including XY Starter Fennekin full-replay test

### Fixed

- `IntensityEventDetector` was advanced once per FSM candidate instead of once per frame
- `CLAHE` and gamma LUT were recreated on every frame; now cached between calls
- `ProcessDualScreen` extracted top ROIs that `ReextractRois` immediately overwrote

### Removed

- Console mode from the entry point (GUI-only; `Orchestrator` remains headless-capable)

### Known issues (deferred)

- ASAN disabled on Windows — MSVC ASAN runtime DLL not on PATH from Git Bash
