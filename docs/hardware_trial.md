# Hardware trial: X/Y starter hunt

## Prepare the game

1. Set the text speed to Fast.
2. Save the game directly to the right of the tile that starts the starter cutscene. One step left must start it.
3. Soft reset. Stop on the CONTINUE screen.

## Prepare the camera

1. Put the phone on a stand. Both 3DS screens must be upright and fully visible.
2. Start the video server in the IP Webcam app.
3. Open the summary screen of a normal Fennekin. Set the exposure so that the fur is clearly yellow.
4. Lock the exposure, the white balance and the focus.

## Prepare the 3DS

1. Connect the power supply.
2. Open the Rosalina menu (L + Down + Select). Go to Miscellaneous options and start InputRedirection.
3. Copy `config/hardware.example.yaml` to `config/hardware.yaml`. Write the 3DS address and the camera address in the copy.

## Trial 1: watch only

1. Set `dry_run: true`. Start `sh3ds.exe` and click **Start**.
2. Play one full cycle by hand, including the soft reset.
3. Make sure that **FSM State** follows the game.
4. Make sure that the summary screen gives **Not Shiny**, with `normal` near 0.10.

If `normal` is below 0.05, correct the exposure. Do not lower the thresholds.

## Trial 2: ten cycles with supervision

1. Set `dry_run: false`. Go to the CONTINUE screen and click **Start**.
2. Watch ten cycles. For each problem, write down the FSM state and the time from `logs/sh3ds.log`.
3. Make sure that **Encounters** shows 10.

These values are estimates from recordings. They are the first candidates for a correction in the hunt YAML:

- `game_start`: the length of the step to the left (`hold_ms: 400`)
- `cutscene_part_2`: the pause after X (`wait_after_ms: 1500`). It must be longer than the camera delay.
- `game_menu`: the touch position of the POKEMON entry

## Trial 3: unattended

1. Turn off sleep mode on the PC and on the phone.
2. Turn on the PC speakers. The alarm repeats until you click **Silence alarm**.

The bot stops and plays the alarm in these cases:

- It found a shiny.
- It cannot give a safe verdict. Look at the Pokemon yourself before you click **Start**.
- It forced five resets without a completed encounter.
- A state after the starter pick lasted too long. Look at the Pokemon yourself before you click **Start**.
- The camera gave no frame for 60 seconds.
- The camera image showed no 3DS screens for 60 seconds.
