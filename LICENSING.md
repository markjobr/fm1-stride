# Stride licensing

Stride is free software under the GNU General Public License, version 3 only (`GPL-3.0-only`, full text in
`LICENSE`). It is a fork of X0X, itself a fork of Felucca, and keeps their licence. If you distribute Stride, or
firmware derived from it, you must give your recipients its complete corresponding source under the same licence
(`tools/make_pages.py` puts it beside the package).

| What | Origin | Licence |
| --- | --- | --- |
| `firmware/src/stride/` (the clip sequencer, the synth, the engine, the UI, the project), `host/stride_host.c`, `web/emu/stride_web.c`, `tests/scenarios/*.st`, `docs/MANUAL.md` | Stride | GPL-3.0-only |
| Platform: `firmware/hal/`, `firmware/loader/`, `firmware/src/{libc,lcd,gfx,usb,storage,ota,midi_uart}.c`, `firmware/src/app/{panel,plat_fm1,main_fm1}.c`, `tools/` (build, package, install), `web/` (installer, emulator page) | [Felucca](https://github.com/hugelton/Felucca), Copyright (C) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments, as changed by [X0X](https://github.com/charlesvestal/fm1-x0x) (Charles Vestal) and Stride | GPL-3.0-only |
| 909 (`dsp/drum909*`, `dsp/fxbus*`) | X0X's port of [9W9](https://github.com/athousanddetails/schwung-9W9) (athousanddetails), after [ER-99](https://github.com/matthewcieplak/er-99) (Matthew Cieplak) | GPL-3.0 |
| 909 hi-hat, ride and crash samples (`assets/909/`) | ER-99 via 9W9 | GPL-3.0 |
| 808 (`dsp/drum808*`) | X0X's port of [8W8](https://github.com/athousanddetails/schwung-8W8) (athousanddetails); rim shot after sc808 | GPL-3.0 |
| Master (`dsp/master*`), `dsp/fastmath.h` | X0X | GPL-3.0-only |
| The second core (`firmware/hal/fm1_cpu1.*`) | X0X, after [Melodee](https://github.com/keremimo/melodee) and [Jangada](https://github.com/zednaked/jangada) | GPL-3.0-only |
| Speed-ups of the 909 and 808 | after [Optimist](https://github.com/w0ts/optimist) | GPL-3.0-only |
| `firmware/hal/fm1_flash_ok.h`, `tests/host/flash_ok_test.c`, `tests/ota_hs_test.c`, `tests/host/installer_hs_test.mjs` | [fm1-base](https://github.com/charlesvestal/fm1-base), felucca-bsp | MPL-2.0 (compatible with the GPL) |
| Fonts (`assets/fonts/`) | Barlow (Jeremy Tribby), Terminus (Dimitar Zhekov) | SIL OFL 1.1 (see the licence files beside them) |

The update loader and package format need three files of JieLi's AC79 SDK (Apache-2.0), which are not in this tree
(BUILDING.md). Ableton and Move are trademarks of Ableton AG; M-VAVE and FM-1 are trademarks of their owners.
