/* SPDX-License-Identifier: GPL-3.0-only */
/* Stride's poly synth, after the shape of Ableton's Drift (two oscillators, a noise source, one
 * filter with its own envelope, an amp envelope, an LFO, drift), written for the FM-1: float,
 * no libm, no allocation, mono per voice.
 *
 * One pool of SY_VOICES voices serves the three synth tracks; a track takes a free voice, else
 * steals its own oldest, else the oldest anywhere. Pitch, the oscillators' rates, the filter
 * envelope and its coefficients run at the control rate (every SY_CR samples); the oscillators,
 * the filter and the amp (interpolated) per sample. An idle voice costs nothing.
 *
 * Threading: everything here runs in the audio ISR (st_engine.c calls it between blocks). */
#pragma once
#include <stdint.h>
#include "../dsp/x0x_param.h"
#include "st_model.h"

#define SY_VOICES 8
#define SY_CR 16                        /* control-rate period, samples */
#define SY_BLOCK 256

/* the pots, SY_NP of them; a page of the UI is four */
enum {
    SP_WAVE1, SP_WAVE2, SP_O2PITCH, SP_O2FINE,      /* OSC */
    SP_MIX, SP_PW, SP_NOISE, SP_DRIFT,              /* MIX */
    SP_CUTOFF, SP_RESO, SP_FENV, SP_FTYPE,          /* FILTER */
    SP_FA, SP_FD, SP_FS, SP_FR,                     /* FILTER ENV */
    SP_AA, SP_AD, SP_AS, SP_AR,                     /* AMP ENV */
    SP_LRATE, SP_LPITCH, SP_LCUT, SP_LSHAPE,        /* LFO */
    SP_MODE, SP_GLIDE, SP_VELF, SP_KEYT,            /* VOICE */
    SP_DRIVE, SP_VOLUME, SP_OCT, SP_SPARE,          /* OUT */
};
enum { SW_SAW, SW_SQR, SW_TRI, SW_SINE, SW_NOISE };
enum { SF_LP12, SF_LP24, SF_BP, SF_HP };
enum { SL_SINE, SL_TRI, SL_SQR, SL_SH };
enum { SM_POLY, SM_MONO, SM_LEGATO };

const x0x_param_t *synth_param(int i);
void synth_patch_defaults(st_patch_t *p);

typedef struct {
    /* from the pots */
    int wave1, wave2, ftype, lshape, mode;
    float o2_ratio, o2_semi, o2_fine, mix1, mix2, pw, noise, drift;
    float cutoff, reso_k, fenv, velf, keyt;
    float fa, fd, fs, fr, aa, ad, as, ar;           /* per control period: coefficients; sustain levels */
    float lrate, lpitch, lcut, glide, drive, vol, oct;
    /* running */
    float lfo_ph, lfo_v, lfo_sh, last_note;
    uint32_t rng;
    uint8_t held[16], nheld;                         /* mono: the notes held, last on top */
} sy_track_t;

typedef struct {
    uint8_t on, track, note, gate;
    float vel, pitch, target;                        /* semitones (MIDI); glide toward target */
    float ph1, ph2, inc1, inc2, inc1t, inc2t;
    float amp, amp_t, amp_d;                         /* amp env: level now, target at the period's end, step */
    float aenv, fenv;                                /* the envelopes' own levels */
    int astage, fstage;                              /* 0 attack 1 decay/sustain 2 release 3 done */
    float s1a, s2a, s1b, s2b;                        /* SVF states (two stages for LP24) */
    float g, k, a1, a2, a3;
    float drift_v, drift_t, drift_seed;
    uint32_t age;
    int cr;                                          /* samples left in this control period */
} sy_voice_t;

typedef struct {
    sy_track_t trk[ST_SYNTHS];
    sy_voice_t v[SY_VOICES];
    uint32_t age;
    int max_voices;                                  /* the overload guard may lower it */
} synth_t;

void synth_init(synth_t *s);
void synth_set(synth_t *s, int track, int i, int value);   /* track 0..2 */
void synth_note_on(synth_t *s, int track, int note, int vel);
void synth_note_off(synth_t *s, int track, int note);
void synth_all_off(synth_t *s, int track);                  /* -1: every track */
/* each track's output, mono, into out[track][0..n-1] (overwritten); returns a mask of the tracks that sound */
uint32_t synth_render(synth_t *s, float out[ST_SYNTHS][SY_BLOCK], int n);
int synth_voices_on(const synth_t *s);
