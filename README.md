# Stride

Stride is a groovebox firmware for the M-VAVE FM-1. It is modelled on how Ableton Move works:

- **Tracks:** four tracks of clips, with eight scenes in a session grid.
- **Drums:** a 16-pad drum rack on track 1, using X0X's circuit-modelled 909 and 808.
- **Synth:** a poly synth, shaped after Drift, on tracks 2 to 4.
- **Steps:** step sequencing. Hold a step and turn the knobs to edit its pitch, velocity, length and nudge.
- **Recording:** recording, and Capture, which keeps what you just played.
- **Editing:** copy, delete, loop length and undo/redo.
- **Mixing:** reverb and delay sends, and a master compressor.

Stride is not made by or affiliated with Ableton.

**Saves:** Stride can't read other firmwares' projects. Installing it overwrites the project memory that M-VAVE's
firmware, X0X and other Felucca-based firmwares use, so back up first (M-Flasher saves a full backup by itself).

Stride is a fork of [X0X](https://github.com/charlesvestal/fm1-x0x) by Charles Vestal, which is a fork of
[Felucca](https://github.com/hugelton/Felucca) by Hügelton Instruments. From them it keeps:

- the hardware layer, dual-core audio, USB, flash storage and update loader;
- the 909, the 808, the effects bus and the master;
- the installer and the browser emulator.

The app on top is new: [`firmware/src/stride/`](firmware/src/stride/).

See [docs/MANUAL.md](docs/MANUAL.md) for how to play it.

> First beta. Stride is built and tested in the simulator and the browser emulator, not yet on an FM-1.

## Build

Linux x86-64 (or macOS with Docker); see [BUILDING.md](BUILDING.md) for the toolchain.

```
tools/get_toolchain.sh               # JieLi's clang for pi32v2, into ~/.jieli
./build.sh                           # build/stride.fwsc (identity FM-1_972)
./build.sh --release 0.1             # build/stride-0.1.fwsc (FM-1_9720100)
tests/run_tests.sh                   # DSP, storage, update path, the app's scenarios, the browser build
sh host/build_host.sh && build/host/stride_host tests/scenarios/tour.st build/scenarios
web/emu/build.sh                     # the browser emulator (Emscripten): build/emu
python3 tools/make_pages.py build/stride-0.1.fwsc 0.1 build/pages   # the site: emulator, installer, manual
```

## Install

Serve `build/pages` from `localhost`, open `install/` in Chrome or Edge, connect the FM-1 by USB and press
Install. Or run `python3 tools/fm1_install.py build/stride-0.1.fwsc` (needs `pip3 install mido python-rtmidi`).
Or use [M-Flasher](https://github.com/tidelands/m-flasher) with the same `.fwsc` (`m-flasher firmware stride-0.1.fwsc`);
`tools/mflasher_check.py` runs M-Flasher's package checks on a build.

Installing firmware is at your own risk. The installer's "Back to the stock firmware" restores M-VAVE's firmware.
If the FM-1 won't start but reaches the chip's update mode (USB 4C4A:8057), `tools/fm1_rescue.sh` puts stock back.

## Licence

GPL-3.0-only. See [LICENSING.md](LICENSING.md).
