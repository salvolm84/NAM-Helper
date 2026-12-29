# NAM Helper

A standalone macOS app (JUCE 8) for making **calibrated** [Neural Amp Modeler](https://www.neuralampmodeler.com/) captures with a **MOTU UltraLite mk5**.
It measures the send and return levels TONE3000 asks for, plays the TONE3000 sweep through your gear and records the result in the format TONE3000 expects.
Every recording is saved with a file name built from the gear's settings.

## Features

### Calibrate
- **Live hardware gain** of IN1 / IN2, read (read-only) from CueMix 5 over its local WebSocket.
- **Absolute levels** from per-gain tables measured with a -10 dBV reference ([Source/Core/Calibration.cpp](Source/Core/Calibration.cpp)).
- **Return Level** (`output_level_dbu`) = full scale of IN1 at its current gain. It follows the gain knob live.
- **Send Level** (`input_level_dbu`) is measured in loopback: a 1 kHz tone on Line Out 8 goes into IN2.
  Send = FS(IN2 @ gain) + measured peak − tone peak. Lock it with **Use this value**.
- Copy buttons for the TONE3000 *Send Level (dBu)* and *Return Level (dBu)* fields.

### Reamp chain analysis (Calibrate → Reamp box analysis)
Uses the same loopback: Line Out 8 → reamp box → IN2.
- **Stepped sine:**
  - A frequency-by-frequency sine sweep (1/3–1/24 octave, 10 Hz–21 kHz, selectable level), plotted as a **Bode plot** (magnitude and phase) plus **THD** per frequency (harmonics up to the 10th).
  - Each frequency is measured over a whole number of cycles, so the readings are exact.
  - A chirp marker measures the loop latency and polarity.
  - An optional **direct reference** run (Line Out 8 → IN2, no box) removes the interface's own response and latency, giving exact box gain and phase.
  - Shows −3 dB points, flatness, THD at 1 kHz with H2/H3, and the worst THD.
- **WAV file:**
  - Plays any 48 kHz WAV (e.g. the NAM / TONE3000 sweep) through the chain and compares the recording with the source.
  - Linear response, **distortion + noise per frequency** (from coherence), the **residual over time** (low-end saturation shows exactly where the file gets loud and low), gain compression, and **ESR** with the linear response removed.
- Export CSV / save image.

### Capture
- Plays the TONE3000 sweep (unmodified) on Line Out 8 and records IN1 sample-synchronously.
- Saves a **48 kHz / 24-bit / mono WAV** with exactly the sweep's length, plus a **.json**.
  The JSON holds the calibration values, every gear control value and capture stats (peak, clipped samples, dropouts).
- Live level meter with the -8 dBFS guide, and a **live waveform** of the recording drawn over the sweep.
- A pre-flight checklist plus warnings after the capture for clipping, dropouts, or a gain change mid-capture.

### Gear library and file names
- Describe each piece of gear: brand, model and its controls.
  Controls can be **knobs** (range and step), **switches** (two named positions) or **multi-switches** (N positions).
- Each control gets a tag used in the file name, e.g. `Boss BD2 V5 T4 G3.wav`.
  An optional suffix can be added, and the calibration can be appended (`... IN+8.80 OUT+7.82.wav`).
- Profiles are saved to a library (`~/Library/Application Support/NAM Helper/Gear Library/*.namgear`), together with the last control values.

### UI
- Dark pro-audio look; **interface scale** 100–200 % (Settings, or ⌘+ / ⌘− / ⌘0).

## Requirements

- macOS 12+ on Apple Silicon.
- MOTU UltraLite mk5 at 48 kHz, with CueMix 5 running so the hardware gains can be read.
  The device serial is set in [Source/Core/MotuProtocol.h](Source/Core/MotuProtocol.h).
- The calibration tables apply to the specific unit they were measured on. Re-measure them for another interface.

## Install (release build)

Download `NAM-Helper-<version>-macOS-arm64.zip` from [Releases](https://github.com/salvolm84/NAM-Helper/releases), unzip it, and move **NAM Helper.app** to Applications.
The app is ad-hoc signed, not notarized, so the first launch needs right-click → **Open**.
Alternatively, run `xattr -dr com.apple.quarantine "/Applications/NAM Helper.app"`.

## Build from source

Requires CMake ≥ 3.22, Ninja (optional) and the Xcode Command Line Tools. JUCE is a git submodule pinned to 8.0.18-security.

```bash
git clone --recursive https://github.com/salvolm84/NAM-Helper.git
cd NAM-Helper
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
open "build/NAMHelper_artefacts/Release/NAM Helper.app"
./build/NAMHelperTests_artefacts/Release/NAMHelperTests      # unit tests
```

App icon: drawn in code ([Source/UI/AppIcon.h](Source/UI/AppIcon.h)). To regenerate `Resources/AppIcon.png` and `Resources/AppIcon.icns` (every size rendered natively, packed with `iconutil`), run:

```bash
cmake -S . -B build -DNAM_BUILD_TOOLS=ON && cmake --build build --target NAMHelperIconRenderer
Tools/make_icns.sh
```

Developer aid: `"NAM Helper.app/Contents/MacOS/NAM Helper" --snapshot=/tmp/ui.png [--tab=1] [--settings] [--editor] [--demo]` renders the UI to a PNG and quits.
Snapshot runs use a separate settings file.

## Workflow

1. **Calibrate**: patch Line Out 8 (or your reamp box output) into IN2. Press **Play tone**, wait until the reading is stable, then press **Use this value**.
2. Set the IN1 gain for your gear's output. The Return Level updates live.
3. **Capture**: pick or create the gear profile, set its knobs, load the sweep and press **Start capture**.
4. Enter the Send / Return values (also stored in the .json) into TONE3000 when you train.

## Licence

NAM Helper is released under the [GNU AGPL v3](LICENSE).

JUCE is dual-licensed (AGPLv3 / commercial); see [JUCE's licence](https://github.com/juce-framework/JUCE/blob/master/LICENSE.md).
This project uses JUCE under its AGPLv3 terms.
