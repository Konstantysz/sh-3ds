# SH-3DS Development Plan

The C++ code is the source of truth. This file gives only the goals and their order.

## Done

- **v0.1.0 Replay pipeline:** screen detection, FSM and detectors on recorded video.
- **v0.2.0 Live camera:** MJPEG stream from a phone, GUI, recording.

## v0.3.0 Proof of concept: X/Y starter (current)

**Goal:** the bot hunts a shiny Fennekin in Pokemon X or Y on a real 3DS and tracks the statistics.

Implemented and tested on recordings:

- Shiny check on the bottom screen with a confirmed verdict
- Input over Luma3DS InputRedirection, including touch
- Watchdog recovery with a retry limit
- Statistics that continue after a restart

**Open:** the hardware trial in [hardware_trial.md](hardware_trial.md).

**Success criteria:** 50 cycles in sequence without help, and each encounter is counted.

## Backlog

Plan these only after v0.3.0 works on hardware.

- Hunts for other Pokemon in X/Y (each needs a profile in `HuntProfiles.cpp`)
- Alert on the phone
- Pokemon Black (DS). Luma3DS InputRedirection does not work in DS mode, so it needs a different input path. The
  emulator hunt is in the separate repository `pyshiny-hunter`.
- Nintendo Switch. The bot must act as a controller, so it needs a new `InputAdapter`.
