/* SPDX-License-Identifier: GPL-3.0-only */
/* Stride: a Move-style groovebox for the M-VAVE FM-1. The data every part shares:
 * the project (tracks, clips, sounds, settings) and the constants that size it.
 *
 * Time: a clip counts in ticks, ST_TPS to a 16th-note step (96 to a beat). A clip is 1..64 steps
 * long (up to four bars) and holds up to ST_CLIP_NOTES notes, sorted by start. Track 1 is the
 * drum rack (a note's pitch is ST_PAD0 + pad), tracks 2-4 the poly synth.
 *
 * Threads: the audio ISR (st_engine.c) reads clips and plays them; the main loop (UI) edits them,
 * each edit inside plat_lock() / plat_unlock(), so the ISR never sees a clip half changed. Sounds
 * reach the ISR only through the engine's command queue. */
#pragma once
#include <stdint.h>

#define ST_TRACKS 4
#define ST_SLOTS 8                      /* clips per track: the session's scenes */
#define ST_TPS 24                       /* ticks per step */
#define ST_TPB (ST_TPS * 4)             /* ticks per beat */
#define ST_STEPS_MAX 64                 /* four bars */
#define ST_CLIP_NOTES 256
#define ST_PADS 16
#define ST_PAD0 36                      /* the drum rack's pad 1 (GM kick), as MIDI notes 36..51 */
#define ST_SYNTHS 3                     /* tracks 2-4 */
#define ST_DRUM_TRACK 0

typedef struct {
    uint16_t t;                         /* start, ticks from the clip's start */
    uint16_t len;                       /* ticks, >= 1 */
    uint8_t pitch, vel;                 /* MIDI note; velocity 1..127 */
} st_note_t;

enum { CLF_GROW = 1 };                  /* recording into a new clip: it grows a bar at a time */
typedef struct {
    uint16_t n;                         /* notes used */
    uint8_t steps;                      /* length in steps, 0: no clip in this slot */
    uint8_t flags;
    st_note_t note[ST_CLIP_NOTES];
} st_clip_t;

/* ------------------------------------------------------------ sounds --- */
/* the poly synth's pots (st_synth.h has their meaning and ranges) */
#define SY_NP 32
typedef struct {
    uint8_t p[SY_NP];
} st_patch_t;

/* the drum rack: 16 pads, each a voice of the 909 or the 808 engine; the engines' own pots */
enum { DE_909, DE_808, DE_N };
#define DK_VOICES 12                    /* 11 voices + the kit */
#define DK_NP 16
typedef struct {
    uint8_t pot[DE_N][DK_VOICES][DK_NP];
    uint8_t pad_src[ST_PADS];           /* engine << 4 | voice (DR_* / D8_*) */
} st_kit_t;
#define PAD_ENG(s) ((s) >> 4 & 1)
#define PAD_VOICE(s) ((s) & 15)
#define PAD_SRC(e, v) ((uint8_t)((e) << 4 | (v)))

/* a track's mixer channel */
enum { MX_LEVEL, MX_PAN, MX_REV, MX_DLY, MX_N };

#define ST_FX_NP 32                     /* fxbus pots (reverb, delay, drive, comp) */
#define ST_MST_NP 16                    /* master pots (compressor, DJ filter) */

typedef struct {
    uint32_t magic;
    uint16_t version, rsv;
    st_patch_t patch[ST_SYNTHS];
    uint8_t preset[ST_TRACKS];          /* the preset last loaded on each track (its name on the screen) */
    uint8_t edited[ST_TRACKS];          /* turned since: the name shows a * */
    st_kit_t kit;
    uint8_t mix[ST_TRACKS][MX_N];
    uint8_t fx[ST_FX_NP];
    uint8_t mst[ST_MST_NP];
} st_sound_t;
#define ST_SOUND_MAGIC 0x444E5353u      /* "SSND" */
#define ST_SOUND_VERSION 1

/* ---------------------------------------------------------- settings --- */
enum { LQ_NONE, LQ_BEAT, LQ_BAR, LQ_N };              /* clip launch quantisation */
enum { RQ_OFF, RQ_16, RQ_8, RQ_N };                   /* record quantisation */
enum { MET_OFF, MET_REC, MET_ON, MET_N };             /* metronome */
enum { LAY_CHROM, LAY_INKEY, LAY_N };                 /* melodic key layout */
typedef struct {
    uint32_t magic;
    uint16_t version, bpm_x10;
    uint8_t swing;                      /* 0..100 %: an odd 16th late by up to half a step */
    uint8_t scale, root, layout;
    uint8_t launch_q, rec_q, metro, theme;
    uint8_t clock_out, midi_ch;         /* MIDI clock out; MIDI channel of track 1 (the rest follow) */
    uint8_t one_core, velocity;         /* the keys' velocity (they have none of their own) */
    uint8_t track, view;                /* where the UI was */
    uint8_t slot[ST_TRACKS];            /* each track's selected slot */
    int8_t octave[ST_TRACKS];
    uint8_t pad;                        /* the drum rack's selected pad */
    uint8_t rsv[7];
} st_settings_t;
#define ST_SET_MAGIC 0x54455353u        /* "SSET" */
#define ST_SET_VERSION 1

typedef struct {
    st_settings_t set;
    st_sound_t snd;
    st_clip_t clip[ST_TRACKS][ST_SLOTS];
} st_project_t;

extern st_project_t proj;

/* the scales (st_project.c): semitone masks, bit k = degree k above the root is in */
#define ST_NSCALES 13
extern const uint16_t st_scale_mask[ST_NSCALES];
extern const char *const st_scale_name[ST_NSCALES];
extern const char *const st_note_name[12];
