#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Build the Stride host simulator (the whole app on this machine) into build/host/stride_host.
# Same sources as the firmware, -ffp-contract=off like the device (no fused multiply-add).
set -e
cd "$(dirname "$0")/.."
CC="${CC:-cc}"
mkdir -p build/gen build/host
[ -f build/gen/felucca_font.h ] || python3 tools/gen_font.py build/gen/felucca_font.h >/dev/null
[ -f build/gen/x0x_drum_samples.h ] || python3 tools/gen_drum_samples.py build/gen/x0x_drum_samples.h >/dev/null
U="firmware/src/dsp/drum909.c firmware/src/dsp/drum808.c firmware/src/dsp/fxbus.c firmware/src/dsp/master.c
   firmware/src/stride/st_synth.c firmware/src/stride/st_engine.c"
# shellcheck disable=SC2086
$CC -O2 -g -ffp-contract=off -std=gnu99 -D_DEFAULT_SOURCE -Wall -Wextra -Wno-unused-function -Wno-unused-parameter \
    -DX0X_HOST ${STRIDE_HOST_DEFS:-} -Ifirmware/src -Ifirmware/src/dsp -Ibuild/gen -o ${STRIDE_HOST_OUT:-build/host/stride_host} \
    host/stride_host.c $U -lm
echo "host: build/host/stride_host"
