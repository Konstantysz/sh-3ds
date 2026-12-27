# SH-3DS

A C++20 bot for shiny hunting on the Nintendo 3DS. A camera films the console and sends a MJPEG stream. The bot tracks the game state, checks the Pokémon colors, and sends inputs through Luma3DS InputRedirection over UDP.

The goal of the current proof of concept is one hunt: the Fennekin starter soft reset in Pokémon X/Y.

> **Status: not ready to run unattended.** No full cycle has passed on a real console yet. With InputRedirection on, the game shows a "Communication failed" dialog at each load. The bot reads this dialog and the loading flashes as game progress.

---

## Table of contents

- [How it works](#how-it-works)
- [Safety rule](#safety-rule)
- [Requirements](#requirements)
- [Building](#building)
- [Configuration](#configuration)
- [Running](#running)
- [Hunt profile](#hunt-profile)
- [Testing](#testing)
- [Project layout](#project-layout)

---

## How it works

```
FrameSource → DebugLayer (GUI, render loop) → Orchestrator::ProcessFrame()
                                                 ScreenDetector + FramePreprocessor   camera frame → two warped screens + ROIs
                                                 GameStateFSM                         ROIs → game state
                                                 ShinyDetector                        sprite ROI → verdict
                                                 HuntStrategy                         state + verdict → decision
                                                 InputAdapter                         decision → 3DS (UDP 4950)
```

`Orchestrator` is the bot. The GUI supplies frames and shows the result.

The state graph is C++ code in `src/FSM/HuntProfiles.cpp`. The YAML files give the detection parameters and the input sequences. A new game or hunt needs a new C++ profile.

`ScreenDetector` finds the screen corners. No manual calibration is necessary. Use **Detect screens again** after you move the camera.

---

## Safety rule

The bot resets a checked Pokémon only after `shiny_check_frames` consecutive `NotShiny` verdicts. In all other cases it stops and calls the user. It also stops, and does not reset, when the game is stuck after the starter pick. A lost shiny cannot be recovered.

---

## Requirements

- A C++20 compiler. The Ninja presets use `clang++`.
- CMake ≥ 3.25 and Ninja
- vcpkg with `VCPKG_ROOT` set. Its clone must contain the `builtin-baseline` commit of `vcpkg.json`. The first configure builds OpenCV and takes a long time.
- A 3DS with Luma3DS. InputRedirection does not work in DS mode.
- A camera that serves MJPEG over HTTP, for example a phone with IP Webcam

Get the submodules (`external/kappa-core`, `external/CXXStateTree`):

```bash
git submodule update --init --recursive
```

---

## Building

```bash
cmake --preset ninja-debug
cmake --build --preset ninja-debug

# Release
cmake --preset ninja-release && cmake --build --preset ninja-release
```

Other configure presets: `ninja-debug-asan`, `visual-studio`, `rpi-cross`.

---

## Configuration

The bot rejects unknown state, ROI and method names at startup.

### `config/hardware.yaml`

Copy `config/hardware.example.yaml` to `config/hardware.yaml`. Git ignores the copy, so your addresses stay on your computer.

```yaml
camera:
  type: "mjpeg"
  uri: "http://192.168.1.x:8080/video"
  reconnect_delay_ms: 2000
  max_reconnect_attempts: 5
  grab_timeout_ms: 5000
  rotation_degrees: 0          # 0 / 90 / 180 / 270 clockwise. Both screens must be upright.

console:
  type: "luma3ds"
  ip: "192.168.1.x"
  port: 4950
  keepalive_interval_ms: 50    # Repeats the last command, because UDP can lose packets

screen_calibration:
  target_width: 400
  target_height: 240

orchestrator:
  target_fps: 12.0             # Replay and recording speed
  camera_stall_timeout_s: 60   # Stop and call the user after this time without a frame
  dry_run: true                # true = watch only, send no input, save no statistics
  log_level: "info"
  log_file: "./logs/sh3ds.log"
  log_rotation_mb: 50
  log_max_files: 5
```

Lock the exposure and the white balance of the camera. The shiny detector compares colors. A watermark on the image can also disturb it.

### `config/hunts/<hunt_id>.yaml`

One file for each hunt. See [`xy_starter_sr_fennekin.yaml`](config/hunts/xy_starter_sr_fennekin.yaml).

| Key | Purpose |
|---|---|
| `hunt_id`, `hunt_name`, `target_pokemon` | Metadata |
| `screen_mode` | `single` or `dual` |
| `rois` | Named regions, normalized 0–1 |
| `debounce_frames` | Frames before a state transition |
| `fsm_states` | Detection method and parameters for each state |
| `shiny_detector` | Screen, ROI, color ranges and thresholds |
| `actions` | Input sequence for each state |
| `shiny_check_state`, `shiny_check_frames`, `shiny_check_delay_ms`, `shiny_check_timeout_ms` | Shiny check |
| `alert` | Alarm sound and screenshot |
| `recovery` | Forced soft reset when a state lasts too long |

---

## Running

Run from the repository root. Read [the hardware trial guide](docs/hardware_trial.md) first.

```bash
./build/ninja-release/src/Sh3DSApp/sh3ds.exe
```

The bot sends no input until you click **Start**.

| Flag | Default | Description |
|---|---|---|
| `--hardware` | `config/hardware.yaml` | Hardware config |
| `--hunt-config` | `config/hunts/xy_starter_sr_fennekin.yaml` | Hunt profile |
| `--replay` | *(none: live camera)* | Frame directory or video file |
| `--record` | *(none)* | Record the live stream to a video file |

The bot writes these files to the working directory: `stats/<hunt_id>.yaml`, `screenshots/`, `logs/`.

---

## Hunt profile

### X/Y starter soft reset: Fennekin

```
load_game → game_start → cutscene_part_1 → starter_pick
          → cutscene_part_2 → game_menu → party_menu
          → pokemon_summary → [shiny check] → resetting → load_game
```

Save the game directly to the right of the tile that starts the starter cutscene.

Most transitions use `intensity_event`, a brightness drop and rise between scenes. `load_game`, `game_menu` and `resetting` use `color_histogram`. In `pokemon_summary`, `DominantColorDetector` measures the yellow fur and the orange ears on the bottom screen. Ears without yellow fur mean shiny.

---

## Testing

```bash
ctest --preset ninja-debug                   # all tests
ctest --preset ninja-debug -LE integration   # unit tests only
```

Unit tests use synthetic frames. Integration tests use camera recordings in `video_replays/`, which is not in git. Without the recordings these tests are skipped.

`tools/analyze_frames.py` prints color statistics for each frame of a recording.

---

## Project layout

```
sh-3ds/
├── config/          # hardware.yaml and hunt profiles
├── docs/            # development plan, hardware trial guide
├── external/        # kappa-core, CXXStateTree (submodules)
├── src/
│   ├── Core/        # types, constants, config, statistics
│   ├── Capture/     # frame sources, preprocessor, screen detector
│   ├── FSM/         # state machine, hunt profiles
│   ├── Vision/      # shiny detector, intensity events, color correction
│   ├── Strategy/    # soft reset strategy
│   ├── Input/       # Luma3DS and mock input adapters
│   ├── Pipeline/    # Orchestrator
│   ├── App/         # ImGui GUI
│   └── Sh3DSApp/    # main()
├── tests/           # unit and integration
└── tools/           # Python analysis script
```
