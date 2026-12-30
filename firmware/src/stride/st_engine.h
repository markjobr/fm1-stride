/* SPDX-License-Identifier: GPL-3.0-only */
/* Stride's audio engine: the clip sequencer, the drum rack (X0X's 909 and 808), the poly synth,
 * the mixer, the send FX and the master. eng_render() runs in the audio ISR; everything else is
 * called from the main loop and reaches the ISR through a command queue. What the UI shows of
 * the ISR's state is in `es`, written by the ISR only. */
#pragma once
#include <stdint.h>
#include "st_model.h"
#include "../dsp/x0x_param.h"

/* the ISR's state, for the UI */
typedef struct {
    uint8_t playing, rec, count_in;
    uint32_t tick;                      /* ticks since PLAY */
    uint32_t sub;                       /* samples into this tick (the UI's timing between ticks) */
    uint32_t ms;                        /* plat_ms() when this was written */
    float spt;                          /* samples per tick */
    int8_t play[ST_TRACKS];             /* the slot playing on each track, -1 none */
    int8_t queue[ST_TRACKS];            /* launched, waiting for the quantum: slot, -1 stop, -2 nothing */
    uint32_t start[ST_TRACKS];          /* the tick its clip started at */
    uint16_t pos[ST_TRACKS];            /* where in its clip, ticks */
    uint16_t peak[ST_TRACKS];           /* meters, Q15, decaying at the UI */
    uint8_t hit[ST_PADS];               /* each pad's last hit, 255 = full (the UI lets it fall) */
    uint8_t voices;                     /* synth voices sounding */
    uint8_t mute, solo;                 /* bit = track */
} st_eng_state_t;
extern volatile st_eng_state_t es;

void eng_init(st_clip_t (*clips)[ST_SLOTS]);
void eng_render(int32_t *out_lr, uint32_t n);      /* ISR: n stereo frames, 24-bit in int32 */
void eng_volume(int32_t *out_lr, uint32_t n);      /* ISR, after eng_render (and the USB tap) */
void eng_load(uint32_t pct, uint32_t frames);      /* ISR: the last block's load */

/* sound: queued to the ISR (the project's st_sound_t is the caller's mirror) */
void eng_apply_sound(const st_sound_t *s);
void eng_synth_set(int synth, int i, int v);
void eng_drum_set(int engine, int voice, int i, int v);
void eng_pad_src(int pad, int src);
void eng_mix_set(int track, int i, int v);
void eng_fx_set(int i, int v);
void eng_mst_set(int i, int v);
void eng_sound_defaults(st_sound_t *s);            /* every engine's power-on pots */

/* parameter descriptors (the UI pages) */
int eng_drum_nparams(int engine, int voice);
const x0x_param_t *eng_drum_param(int engine, int voice, int i);
int eng_fx_nparams(void);
const x0x_param_t *eng_fx_param(int i);
int eng_mst_nparams(void);
const x0x_param_t *eng_mst_param(int i);
void eng_mst_format(int i, char *buf);
float eng_gr_db(void);

/* playing */
void eng_note(int track, int note, int vel);       /* live: vel 0 = off */
void eng_all_off(int track);                       /* -1: all */
void eng_play(int on);                             /* starts from the top; clips queued start with it */
void eng_launch(int track, int slot);              /* at the next quantum; slot -1 stops the track */
void eng_launch_now(int track, int slot, uint32_t start);   /* playing at once, as if started at `start` */
void eng_scene(int slot);
void eng_stop_all(void);
void eng_bpm(int bpm_x10);
void eng_swing(int pct);
void eng_launch_q(int q);
void eng_metro(int mode);
void eng_rec(int on);
void eng_mute(uint32_t mask);
void eng_solo(uint32_t mask);
void eng_clock_out(int on);                       /* bit 0: MIDI clock out, bit 1: the clips' notes out */
void eng_midi_ch(int ch);
void eng_out_loud(int on);

/* MIDI notes that came in (to record and show): 0 none; else track << 16 | note << 8 | vel (vel 0 = off) */
int eng_midi_take(uint32_t *ev);

/* the swing of a note starting at tick t of a clip: ticks late */
static inline int st_swing_ticks(int t, int swing)
{
    return ((t / ST_TPS) & 1) && (t % ST_TPS) < ST_TPS / 2 ? swing * (ST_TPS / 2) / 100 : 0;
}
#define VEL_SKIP 0x80u                  /* a note's vel bit 7: recorded just ahead of the playhead, skip it once */
