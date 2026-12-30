/* SPDX-License-Identifier: GPL-3.0-only */
/* Stride's audio engine; see st_engine.h. The drum machines run on the second core while the
 * first plays the synth (X0X's split, engine.c), then everything is mixed in one order. */
#include "st_engine.h"
#include "st_synth.h"
#include "../app/plat.h"
#include "../dsp/drum909.h"
#include "../dsp/drum808.h"
#include "../dsp/fxbus.h"
#include "../dsp/master.h"
#include "../dsp/fastmath.h"

#define POOL X0X_POOL
#define FS 44100.0f

volatile st_eng_state_t es;

static drum909_t d909 POOL;
static drum808_t d808 POOL;
static synth_t syn POOL;
static fxbus_t fx POOL;
static master_t mst;
#define DLY_LEN 88200
static int16_t dly_buf[DLY_LEN] POOL;
static st_clip_t (*clip)[ST_SLOTS];

/* ------------------------------------------------------ command queue --- */
enum { C_SYN, C_DRUM, C_PADSRC, C_MIX, C_FX, C_MST, C_NOTE, C_ALLOFF, C_PLAY, C_LAUNCH, C_LNOW, C_SCENE, C_STOPALL,
       C_BPM, C_SWING, C_LQ, C_METRO, C_REC, C_MUTE, C_SOLO, C_CLOCK, C_MIDICH };
#define CQ 512u
static volatile uint32_t cq[CQ][4];
static volatile uint32_t cq_w, cq_r;
static void cq_put(uint32_t type, uint32_t a, uint32_t b, uint32_t c)
{
    uint32_t w = cq_w;
    if (w - cq_r >= CQ)
        return;                                         /* full: dropped (a knob turn, at worst) */
    cq[w % CQ][0] = type;
    cq[w % CQ][1] = a;
    cq[w % CQ][2] = b;
    cq[w % CQ][3] = c;
    __asm__ volatile("" ::: "memory");
    cq_w = w + 1;
}

void eng_synth_set(int s, int i, int v) { cq_put(C_SYN, (uint32_t)s, (uint32_t)i, (uint32_t)v); }
void eng_drum_set(int e, int vo, int i, int v) { cq_put(C_DRUM, (uint32_t)(e << 8 | vo), (uint32_t)i, (uint32_t)v); }
void eng_pad_src(int pad, int src) { cq_put(C_PADSRC, (uint32_t)pad, (uint32_t)src, 0); }
void eng_mix_set(int t, int i, int v) { cq_put(C_MIX, (uint32_t)t, (uint32_t)i, (uint32_t)v); }
void eng_fx_set(int i, int v) { cq_put(C_FX, (uint32_t)i, (uint32_t)v, 0); }
void eng_mst_set(int i, int v) { cq_put(C_MST, (uint32_t)i, (uint32_t)v, 0); }
void eng_note(int t, int note, int vel) { cq_put(C_NOTE, (uint32_t)t, (uint32_t)note, (uint32_t)vel); }
void eng_all_off(int t) { cq_put(C_ALLOFF, (uint32_t)t, 0, 0); }
void eng_play(int on) { cq_put(C_PLAY, (uint32_t)on, 0, 0); }
void eng_launch(int t, int slot) { cq_put(C_LAUNCH, (uint32_t)t, (uint32_t)slot, 0); }
void eng_launch_now(int t, int slot, uint32_t start) { cq_put(C_LNOW, (uint32_t)t, (uint32_t)slot, start); }
void eng_scene(int slot) { cq_put(C_SCENE, (uint32_t)slot, 0, 0); }
void eng_stop_all(void) { cq_put(C_STOPALL, 0, 0, 0); }
void eng_bpm(int b) { cq_put(C_BPM, (uint32_t)b, 0, 0); }
void eng_swing(int p) { cq_put(C_SWING, (uint32_t)p, 0, 0); }
void eng_launch_q(int q) { cq_put(C_LQ, (uint32_t)q, 0, 0); }
void eng_metro(int m) { cq_put(C_METRO, (uint32_t)m, 0, 0); }
void eng_rec(int on) { cq_put(C_REC, (uint32_t)on, 0, 0); }
void eng_mute(uint32_t m) { cq_put(C_MUTE, m, 0, 0); }
void eng_solo(uint32_t m) { cq_put(C_SOLO, m, 0, 0); }
void eng_clock_out(int on) { cq_put(C_CLOCK, (uint32_t)on, 0, 0); }
void eng_midi_ch(int ch) { cq_put(C_MIDICH, (uint32_t)ch, 0, 0); }

/* ------------------------------------------------------- descriptors --- */
int eng_drum_nparams(int e, int v) { return e == DE_909 ? drum909_nparams(v) : drum808_nparams(v); }
const x0x_param_t *eng_drum_param(int e, int v, int i) { return e == DE_909 ? drum909_param(v, i) : drum808_param(v, i); }
int eng_fx_nparams(void) { int n = fxbus_nparams(); return n > ST_FX_NP ? ST_FX_NP : n; }
const x0x_param_t *eng_fx_param(int i) { return fxbus_param(i); }
int eng_mst_nparams(void) { int n = master_nparams(); return n > ST_MST_NP ? ST_MST_NP : n; }
const x0x_param_t *eng_mst_param(int i) { return master_param(i); }
void eng_mst_format(int i, char *buf) { master_format(&mst, i, buf); }
float eng_gr_db(void) { return mst.gr_view; }

static const uint8_t PAD_DEFAULT[ST_PADS] = {
    PAD_SRC(DE_909, DR_BD), PAD_SRC(DE_909, DR_SD), PAD_SRC(DE_909, DR_CP), PAD_SRC(DE_909, DR_CH),
    PAD_SRC(DE_909, DR_OH), PAD_SRC(DE_909, DR_RS), PAD_SRC(DE_909, DR_LT), PAD_SRC(DE_909, DR_HT),
    PAD_SRC(DE_808, D8_BD), PAD_SRC(DE_808, D8_SD), PAD_SRC(DE_808, D8_CP), PAD_SRC(DE_808, D8_CH),
    PAD_SRC(DE_808, D8_OH), PAD_SRC(DE_808, D8_CB), PAD_SRC(DE_808, D8_CY), PAD_SRC(DE_909, DR_RD),
};

void eng_sound_defaults(st_sound_t *s)
{
    int e, v, i, t;
    for (t = 0; t < ST_SYNTHS; t++)
        synth_patch_defaults(&s->patch[t]);
    for (e = 0; e < DE_N; e++)
        for (v = 0; v < DK_VOICES; v++)
            for (i = 0; i < DK_NP; i++) {
                const x0x_param_t *p = eng_drum_param(e, v, i);
                s->kit.pot[e][v][i] = p ? p->def : 0;
            }
    for (i = 0; i < ST_PADS; i++)
        s->kit.pad_src[i] = PAD_DEFAULT[i];
    for (t = 0; t < ST_TRACKS; t++) {
        s->mix[t][MX_LEVEL] = 100;
        s->mix[t][MX_PAN] = 64;
        s->mix[t][MX_REV] = t ? 16 : 0;
        s->mix[t][MX_DLY] = 0;
        s->preset[t] = 0;
        s->edited[t] = 0;
    }
    for (i = 0; i < ST_FX_NP; i++) {
        const x0x_param_t *p = i < eng_fx_nparams() ? eng_fx_param(i) : 0;
        s->fx[i] = p ? p->def : 0;
    }
    for (i = 0; i < ST_MST_NP; i++) {
        const x0x_param_t *p = i < eng_mst_nparams() ? eng_mst_param(i) : 0;
        s->mst[i] = p ? p->def : 0;
    }
}

void eng_apply_sound(const st_sound_t *s)
{
    int e, v, i, t;
    for (t = 0; t < ST_SYNTHS; t++)
        for (i = 0; i < SY_NP; i++)
            eng_synth_set(t, i, s->patch[t].p[i]);
    for (e = 0; e < DE_N; e++)
        for (v = 0; v < DK_VOICES; v++)
            for (i = 0; i < eng_drum_nparams(e, v); i++)
                eng_drum_set(e, v, i, s->kit.pot[e][v][i]);
    for (i = 0; i < ST_PADS; i++)
        eng_pad_src(i, s->kit.pad_src[i]);
    for (t = 0; t < ST_TRACKS; t++)
        for (i = 0; i < MX_N; i++)
            eng_mix_set(t, i, s->mix[t][i]);
    for (i = 0; i < eng_fx_nparams(); i++)
        eng_fx_set(i, s->fx[i]);
    for (i = 0; i < eng_mst_nparams(); i++)
        eng_mst_set(i, s->mst[i]);
}

/* ------------------------------------------------------------ mixer --- */
static uint8_t pad_src[ST_PADS];
static float mix_g[ST_TRACKS][4];                       /* targets: L, R, reverb, delay */
static float mix_c[ST_TRACKS][4];                       /* where each is now (gliding) */
static uint8_t mix_pot[ST_TRACKS][MX_N];
static uint32_t mute_m, solo_m;
static void mix_update(int t)
{
    float l, r, lv = (float)mix_pot[t][MX_LEVEL] / 100.0f, on;
    on = (solo_m ? (solo_m >> t & 1u) : !(mute_m >> t & 1u)) ? 1.0f : 0.0f;
    lv = lv * lv * on;
    x0x_pan_gains(mix_pot[t][MX_PAN], &l, &r);
    mix_g[t][0] = lv * l;
    mix_g[t][1] = lv * r;
    mix_g[t][2] = lv * (float)mix_pot[t][MX_REV] / 127.0f;
    mix_g[t][3] = lv * (float)mix_pot[t][MX_DLY] / 127.0f;
}
static void mix_all(void)
{
    int t;
    for (t = 0; t < ST_TRACKS; t++)
        mix_update(t);
}

/* ------------------------------------------------------- the sequencer --- */
#define NACT 24
typedef struct { uint8_t note, on; uint16_t left; } act_t;   /* a note the sequencer is holding */
static act_t act[ST_TRACKS][NACT];
static float spt = 229.6875f, acc;                     /* samples per tick; samples into this tick */
static uint32_t tick;
static int swing, launch_q = LQ_BAR, metro, rec, clock_out, midi_ch;
static uint8_t playing, start_req;
static int8_t play_slot[ST_TRACKS] = {-1, -1, -1, -1}, queue_slot[ST_TRACKS] = {-2, -2, -2, -2};
static uint32_t start_tick[ST_TRACKS];
static float click_ph, click_env, click_inc;

static void midi_out(uint32_t pkt)
{
    if (plat_midi_out_room() > 8)
        plat_midi_out(pkt);
}
static void midi_rt(uint8_t b) { midi_out(0x0Fu | (uint32_t)b << 8); }

static void sound_on(int t, int note, int vel)
{
    if (t == ST_DRUM_TRACK) {
        int pad = note - ST_PAD0, src;
        float v;
        if (pad < 0 || pad >= ST_PADS || vel <= 0)
            return;
        src = pad_src[pad];
        v = (float)vel / 127.0f;
        if (PAD_ENG(src) == DE_909)
            drum909_trigger(&d909, PAD_VOICE(src), v);
        else
            drum808_trigger(&d808, PAD_VOICE(src), v * (1.0f / 1.992f) + 0.5f * v * v);
        master_key(&mst, PAD_ENG(src), v);
        es.hit[pad] = (uint8_t)(vel * 2 + 1);
        return;
    }
    if (vel > 0)
        synth_note_on(&syn, t - 1, note, vel);
    else
        synth_note_off(&syn, t - 1, note);
}

static void note_out(int t, int note, int vel)          /* MIDI OUT NOTES: the sequenced notes */
{
    if (clock_out & 2)
        midi_out((vel ? 0x09u : 0x08u) | (uint32_t)((vel ? 0x90 : 0x80) | ((midi_ch + t) & 15)) << 8 |
                 (uint32_t)note << 16 | (uint32_t)vel << 24);
}

static void act_off(int t, int i)
{
    act[t][i].on = 0;
    sound_on(t, act[t][i].note, 0);
    note_out(t, act[t][i].note, 0);
}

static void act_release(int t)
{
    int i;
    for (i = 0; i < NACT; i++)
        if (act[t][i].on)
            act_off(t, i);
}

static void act_add(int t, int note, int len)
{
    int i, best = 0;
    for (i = 0; i < NACT; i++)
        if (act[t][i].on && act[t][i].note == note)     /* the same note again: it starts over */
            act_off(t, i);
    for (i = 0; i < NACT; i++) {
        if (!act[t][i].on) {
            best = i;
            break;
        }
        if (act[t][i].left < act[t][best].left)
            best = i;
    }
    if (act[t][best].on)
        act_off(t, best);
    act[t][best].on = 1;
    act[t][best].note = (uint8_t)note;
    act[t][best].left = (uint16_t)(len < 1 ? 1 : len);
}

static uint32_t quantum(void) { return launch_q == LQ_BAR ? ST_TPB * 4u : launch_q == LQ_BEAT ? ST_TPB : 1u; }

static void launch_apply(int t)
{
    int s = queue_slot[t];
    queue_slot[t] = -2;
    act_release(t);
    if (s >= 0 && clip[t][s].steps) {
        play_slot[t] = (int8_t)s;
        start_tick[t] = tick;
    } else
        play_slot[t] = -1;
}

static void click(int accent)
{
    click_env = accent ? 0.5f : 0.3f;
    click_inc = (accent ? 1600.0f : 1100.0f) / FS;
    click_ph = 0.0f;
}

/* one tick: launches, note-offs, then the notes that start here */
static void tick_run(void)
{
    int t, i;
    uint32_t q = quantum();
    for (t = 0; t < ST_TRACKS; t++)
        if (queue_slot[t] != -2 && tick % q == 0u)
            launch_apply(t);
    for (t = 0; t < ST_TRACKS; t++)
        for (i = 0; i < NACT; i++)
            if (act[t][i].on && !--act[t][i].left)
                act_off(t, i);
    for (t = 0; t < ST_TRACKS; t++) {
        st_clip_t *c;
        uint32_t len, pos;
        int s = play_slot[t];
        if (s < 0)
            continue;
        c = &clip[t][s];
        if (!c->steps) {                                /* deleted under it */
            play_slot[t] = -1;
            act_release(t);
            continue;
        }
        pos = tick - start_tick[t];
        len = (uint32_t)c->steps * ST_TPS;
        if ((c->flags & CLF_GROW) && rec && pos >= len && c->steps <= ST_STEPS_MAX - 16) {
            c->steps = (uint8_t)(c->steps + 16);        /* recording a new clip: one more bar */
            len = (uint32_t)c->steps * ST_TPS;
        }
        pos %= len;
        es.pos[t] = (uint16_t)pos;
        for (i = 0; i < c->n; i++) {
            st_note_t *n = &c->note[i];
            uint32_t at = n->t + (uint32_t)st_swing_ticks(n->t, swing);
            if (at >= len)
                at -= len;
            if (at != pos)
                continue;
            if (n->vel & VEL_SKIP) {                    /* just recorded (it sounded live): once over */
                n->vel &= (uint8_t)~VEL_SKIP;
                continue;
            }
            act_add(t, n->pitch, n->len);
            sound_on(t, n->pitch, n->vel);
            note_out(t, n->pitch, n->vel);
        }
    }
    if ((clock_out & 1) && tick % (ST_TPB / 24u) == 0u)
        midi_rt(0xF8);
    if ((metro == MET_ON || (metro == MET_REC && rec)) && tick % ST_TPB == 0u)
        click(tick % (ST_TPB * 4u) == 0u);
}

static void play_start(void)
{
    int t, any = 0;
    tick = 0;
    acc = 0.0f;
    playing = 1;
    for (t = 0; t < ST_TRACKS; t++) {
        if (queue_slot[t] >= 0)
            launch_apply(t);
        else if (play_slot[t] >= 0) {
            start_tick[t] = 0;                          /* (stopped clips keep their slot: they restart) */
            queue_slot[t] = -2;
        }
        any |= play_slot[t] >= 0;
    }
    (void)any;
    if (clock_out & 1)
        midi_rt(0xFA);
    tick_run();
}

static void play_stop(void)
{
    int t;
    playing = 0;
    for (t = 0; t < ST_TRACKS; t++) {
        act_release(t);
        queue_slot[t] = -2;
    }
    if (clock_out & 1)
        midi_rt(0xFC);
}

/* ------------------------------------------------------------ MIDI in --- */
#define MQ_IN 64u
static volatile uint32_t mi_q[MQ_IN], mi_w, mi_r;
int eng_midi_take(uint32_t *ev)
{
    if (mi_r == mi_w)
        return 0;
    *ev = mi_q[mi_r % MQ_IN];
    mi_r++;
    return 1;
}
static void midi_in(uint32_t pkt)
{
    uint32_t cin = pkt & 15u, st = pkt >> 8 & 0xFFu, d1 = pkt >> 16 & 0x7Fu, d2 = pkt >> 24 & 0x7Fu;
    int t;
    if (cin != 8u && cin != 9u)
        return;
    t = (int)((st & 15u) - (uint32_t)midi_ch) & 15;
    if (t >= ST_TRACKS)
        return;
    if (cin == 8u || (st & 0xF0u) == 0x80u)
        d2 = 0;
    sound_on(t, (int)d1, (int)d2);
    if (mi_w - mi_r < MQ_IN) {
        mi_q[mi_w % MQ_IN] = (uint32_t)t << 16 | d1 << 8 | d2;
        mi_w++;
    }
}

/* ------------------------------------------------------------- drain --- */
static void drain(void)
{
    uint32_t pkt, r = cq_r;
    while (plat_midi_in(&pkt))
        midi_in(pkt);
    while (r != cq_w) {
        volatile uint32_t *c = cq[r % CQ];
        uint32_t a = c[1], b = c[2], v = c[3];
        switch (c[0]) {
        case C_SYN: synth_set(&syn, (int)a, (int)b, (int)v); break;
        case C_DRUM:
            if ((a >> 8) == DE_909)
                drum909_set(&d909, (int)(a & 255u), (int)b, (int)v);
            else
                drum808_set(&d808, (int)(a & 255u), (int)b, (int)v);
            break;
        case C_PADSRC: if (a < ST_PADS) pad_src[a] = (uint8_t)b; break;
        case C_MIX:
            if (a < ST_TRACKS && b < MX_N) {
                mix_pot[a][b] = (uint8_t)v;
                mix_update((int)a);
            }
            break;
        case C_FX: fxbus_set(&fx, (int)a, (int)b); break;
        case C_MST: master_set(&mst, (int)a, (int)b); break;
        case C_NOTE: if (a < ST_TRACKS) sound_on((int)a, (int)b, (int)v); break;
        case C_ALLOFF:
            if ((int)a < 0 || a >= ST_TRACKS)
                synth_all_off(&syn, -1);
            else if (a > 0)
                synth_all_off(&syn, (int)a - 1);
            break;
        case C_PLAY:
            if (a && !playing)
                play_start();
            else if (!a && playing)
                play_stop();
            break;
        case C_LAUNCH:
            if (a < ST_TRACKS) {
                queue_slot[a] = (int8_t)(int32_t)b;
                if (!playing && (int32_t)b >= 0)
                    start_req = 1;
                else if (!playing) {
                    play_slot[a] = -1;
                    queue_slot[a] = -2;
                }
            }
            break;
        case C_LNOW:
            if (a < ST_TRACKS && (int32_t)b >= 0 && b < ST_SLOTS) {
                act_release((int)a);
                play_slot[a] = (int8_t)b;
                queue_slot[a] = -2;
                start_tick[a] = v;
            }
            break;
        case C_SCENE: {
            int t;
            for (t = 0; t < ST_TRACKS; t++)
                queue_slot[t] = (int8_t)(clip[t][a % ST_SLOTS].steps ? (int)(a % ST_SLOTS) : -1);
            if (!playing)
                start_req = 1;
            break;
        }
        case C_STOPALL: {
            int t;
            for (t = 0; t < ST_TRACKS; t++)
                queue_slot[t] = playing ? -1 : -2;
            if (!playing)
                for (t = 0; t < ST_TRACKS; t++)
                    play_slot[t] = -1;
            break;
        }
        case C_BPM: {
            float bpm = (float)a / 10.0f;
            bpm = bpm < 20.0f ? 20.0f : bpm > 300.0f ? 300.0f : bpm;
            spt = FS * 60.0f / (bpm * (float)ST_TPB);
            fxbus_set_bpm(&fx, bpm);
            break;
        }
        case C_SWING: swing = (int)(a > 100u ? 100u : a); break;
        case C_LQ: launch_q = (int)(a % LQ_N); break;
        case C_METRO: metro = (int)a; break;
        case C_REC: rec = (int)a; break;
        case C_MUTE: mute_m = a; mix_all(); break;
        case C_SOLO: solo_m = a; mix_all(); break;
        case C_CLOCK: clock_out = (int)a; break;
        case C_MIDICH: midi_ch = (int)(a & 15u); break;
        default: break;
        }
        r++;
    }
    cq_r = r;
    if (start_req) {
        start_req = 0;
        if (!playing)
            play_start();
    }
}

/* --------------------------------------------------------- rendering --- */
static float dry_l[256], dry_r[256], rev[256], dly[256];   /* (main RAM: the pool is full) */
static float d9l[256], d9r[256], d9rv[256], d9dl[256];
static float d8l[256], d8r[256], d8rv[256], d8dl[256];
static float sbuf[ST_SYNTHS][SY_BLOCK];
static float track_peak[ST_TRACKS];
static uint8_t d909_on, d808_on;

static void core2_job(uint32_t arg)                    /* the drum machines, into their own buffers */
{
    uint32_t n = arg & 0x1FFu, i;
    d909_on = (uint8_t)drum909_active(&d909);
    if (d909_on) {
        for (i = 0; i < n; i++)
            d9l[i] = d9r[i] = d9rv[i] = d9dl[i] = 0.0f;
        drum909_render_st(&d909, d9l, d9r, d9rv, d9dl, (int)n);
    } else {
        drum909_render(&d909, d9rv, d9rv, d9rv, (int)n);   /* writes nothing; advances its noise */
        drum909_pan_settle(&d909);
    }
    d808_on = (uint8_t)drum808_active(&d808);
    if (d808_on) {
        for (i = 0; i < n; i++)
            d8l[i] = d8r[i] = d8rv[i] = d8dl[i] = 0.0f;
        drum808_render_st(&d808, d8l, d8r, d8rv, d8dl, (int)n);
    } else
        drum808_pan_settle(&d808);
}

static inline void glide4(int t, float *gl, float *gr, float *grv, float *gdl, uint32_t n)
{
    int k;
    for (k = 0; k < 4; k++) {
        float *g = k == 0 ? gl : k == 1 ? gr : k == 2 ? grv : gdl;
        float c = mix_c[t][k], tg = mix_g[t][k];
        *g = c;
        g[1] = c == tg ? 0.0f : (tg - c) * fm_minf(1.0f, (float)n / 441.0f) / (float)n;
        mix_c[t][k] = c + g[1] * (float)n;
        if (fm_fabsf(mix_c[t][k] - tg) < 1e-5f)
            mix_c[t][k] = tg;
    }
}

static void render_sub(float *out_l, float *out_r, uint32_t n)
{
    uint32_t i, smask;
    int on2 = plat_cpu2_run(core2_job, n), t;
    float g[4][2], peak;
    for (i = 0; i < n; i++)
        dry_l[i] = dry_r[i] = rev[i] = dly[i] = 0.0f;
    smask = synth_render(&syn, sbuf, (int)n);
    if (!on2 || plat_cpu2_wait())
        core2_job(n);                                   /* one core (or the second failed): here */
    if (d909_on || d808_on || mix_c[0][0] != mix_g[0][0]) {   /* track 1: the rack, both machines */
        glide4(0, g[0], g[1], g[2], g[3], n);
        peak = 0.0f;
        for (i = 0; i < n; i++) {
            float l = 0.0f, r = 0.0f, sr = 0.0f, sd = 0.0f, fi = (float)i, m;
            if (d909_on)
                l += d9l[i], r += d9r[i], sr += d9rv[i], sd += d9dl[i];
            if (d808_on)
                l += d8l[i], r += d8r[i], sr += d8rv[i], sd += d8dl[i];
            m = (l + r) * 0.5f;
            dry_l[i] += l * (g[0][0] + g[0][1] * fi);
            dry_r[i] += r * (g[1][0] + g[1][1] * fi);
            rev[i] += sr * (g[0][0] + g[0][1] * fi) + m * (g[2][0] + g[2][1] * fi);
            dly[i] += sd * (g[0][0] + g[0][1] * fi) + m * (g[3][0] + g[3][1] * fi);
            peak = fm_maxf(peak, fm_fabsf(m));
        }
        track_peak[0] = fm_maxf(track_peak[0], peak * mix_c[0][0]);
    }
    for (t = 1; t < ST_TRACKS; t++) {
        const float *b = sbuf[t - 1];
        if (!(smask >> (t - 1) & 1u))
            continue;
        glide4(t, g[0], g[1], g[2], g[3], n);
        peak = 0.0f;
        for (i = 0; i < n; i++) {
            float x = b[i], fi = (float)i;
            dry_l[i] += x * (g[0][0] + g[0][1] * fi);
            dry_r[i] += x * (g[1][0] + g[1][1] * fi);
            rev[i] += x * (g[2][0] + g[2][1] * fi);
            dly[i] += x * (g[3][0] + g[3][1] * fi);
            peak = fm_maxf(peak, fm_fabsf(x));
        }
        track_peak[t] = fm_maxf(track_peak[t], peak * mix_c[t][0]);
    }
    if (click_env > 1e-4f)                              /* the metronome, dry, centre */
        for (i = 0; i < n; i++) {
            float x = fm_sin_turns(click_ph) * click_env;
            click_ph += click_inc;
            if (click_ph >= 1.0f)
                click_ph -= 1.0f;
            click_env *= 0.9985f;
            dry_l[i] += x;
            dry_r[i] += x;
        }
    fxbus_process_st(&fx, dry_l, dry_r, rev, dly, out_l, out_r, (int)n);
}

static volatile float out_scale = 4194303.0f, out_lim = 2.0f;
void eng_out_loud(int on)
{
    out_scale = on ? 8388607.0f : 4194303.0f;
    out_lim = on ? 1.0f : 2.0f;
}
void eng_volume(int32_t *out_lr, uint32_t n) { (void)out_lr, (void)n; }

static uint32_t load_hi, load_lo;
void eng_load(uint32_t pct, uint32_t frames)
{
    (void)frames;
    if (pct > 88u) {                                    /* too much: one voice fewer, at once */
        load_lo = 0;
        if (++load_hi >= 1u && syn.max_voices > 4) {
            syn.max_voices--;
            load_hi = 0;
        }
    } else if (pct < 60u) {
        load_hi = 0;
        if (++load_lo > 400u && syn.max_voices < SY_VOICES) {   /* ~5 s easy: one back */
            syn.max_voices++;
            load_lo = 0;
        }
    }
}

void eng_render(int32_t *out_lr, uint32_t n)
{
    static float out_l[256], out_r[256];
    uint32_t done = 0, i;
    int t;
    float vol = (float)plat_master() / 4096.0f;
    if (n > 256u)
        n = 256u;
    drain();
    while (done < n) {
        uint32_t k = n - done;
        if (playing) {
            float left = spt - acc;
            uint32_t to = (uint32_t)left + (left > (float)(uint32_t)left);
            if (to < 1u)
                to = 1u;
            if (to < k)
                k = to;
        }
        render_sub(out_l + done, out_r + done, k);
        done += k;
        if (playing) {
            acc += (float)k;
            if (acc >= spt) {
                acc -= spt;
                tick++;
                tick_run();
            }
        }
    }
    master_process_st(&mst, out_l, out_r, (int)n, vol);
    for (i = 0; i < n; i++) {
        float l = out_l[i], r = out_r[i];
        l = l > out_lim ? out_lim : l < -out_lim ? -out_lim : l;
        r = r > out_lim ? out_lim : r < -out_lim ? -out_lim : r;
        out_lr[2u * i] = (int32_t)(l * out_scale);
        out_lr[2u * i + 1u] = (int32_t)(r * out_scale);
    }
    es.playing = playing;
    es.rec = (uint8_t)rec;
    es.tick = tick;
    es.sub = (uint32_t)acc;
    es.ms = plat_ms();
    es.spt = spt;
    es.mute = (uint8_t)mute_m;
    es.solo = (uint8_t)solo_m;
    es.voices = (uint8_t)synth_voices_on(&syn);
    for (t = 0; t < ST_TRACKS; t++) {
        uint32_t q = (uint32_t)(fm_minf(track_peak[t], 1.0f) * 32767.0f);
        es.play[t] = play_slot[t];
        es.queue[t] = queue_slot[t];
        es.start[t] = start_tick[t];
        if (q > es.peak[t])
            es.peak[t] = (uint16_t)q;
        track_peak[t] = 0.0f;
    }
}

void eng_init(st_clip_t (*clips)[ST_SLOTS])
{
    int t, i;
    clip = clips;
    cq_r = cq_w;                                        /* (a restart: whatever was queued is gone) */
    playing = 0;
    start_req = 0;
    tick = 0;
    acc = 0.0f;
    rec = 0;
    mute_m = solo_m = 0;
    click_env = 0.0f;
    for (t = 0; t < ST_TRACKS; t++) {
        play_slot[t] = -1;
        queue_slot[t] = -2;
        start_tick[t] = 0;
        for (i = 0; i < NACT; i++)
            act[t][i].on = 0;
        for (i = 0; i < 4; i++)
            mix_c[t][i] = 0.0f;
    }
    drum909_init(&d909);
    drum808_init(&d808);
    synth_init(&syn);
    fxbus_init(&fx, dly_buf, DLY_LEN);
    fxbus_set_bpm(&fx, 120.0f);
    master_init(&mst);
    for (t = 0; t < ST_PADS; t++)
        pad_src[t] = PAD_DEFAULT[t];
    for (t = 0; t < ST_TRACKS; t++) {
        mix_pot[t][MX_LEVEL] = 100;
        mix_pot[t][MX_PAN] = 64;
        es.play[t] = -1;
        es.queue[t] = -2;
    }
    mix_all();
}
