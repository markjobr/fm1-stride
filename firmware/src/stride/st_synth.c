/* SPDX-License-Identifier: GPL-3.0-only */
/* Stride's poly synth; see st_synth.h. */
#include "st_synth.h"
#include "../dsp/fastmath.h"

#define FS 44100.0f
#define INV_FS (1.0f / 44100.0f)

static const char *const WAVE_N[4] = {"SAW", "SQR", "TRI", "SINE"};
static const char *const FTYPE_N[4] = {"LP12", "LP24", "BP", "HP"};
static const char *const LSHAPE_N[4] = {"SINE", "TRI", "SQR", "S&H"};
static const char *const MODE_N[3] = {"POLY", "MONO", "LEGAT"};
static const char *const OCT_N[5] = {"-2", "-1", "0", "+1", "+2"};

static const x0x_param_t SY_P[SY_NP] = {
    [SP_WAVE1] = {"Wave 1", 3, SW_SAW, WAVE_N},     [SP_WAVE2] = {"Wave 2", 3, SW_SQR, WAVE_N},
    [SP_O2PITCH] = {"Pitch2", 48, 24, 0},           [SP_O2FINE] = {"Detune", 127, 70, 0},
    [SP_MIX] = {"Mix", 127, 40, 0},                 [SP_PW] = {"Width", 127, 0, 0},
    [SP_NOISE] = {"Noise", 127, 0, 0},              [SP_DRIFT] = {"Drift", 127, 30, 0},
    [SP_CUTOFF] = {"Cutoff", 127, 80, 0},           [SP_RESO] = {"Reso", 127, 30, 0},
    [SP_FENV] = {"EnvAmt", 127, 84, 0},             [SP_FTYPE] = {"Type", 3, SF_LP24, FTYPE_N},
    [SP_FA] = {"Attack", 127, 0, 0},                [SP_FD] = {"Decay", 127, 60, 0},
    [SP_FS] = {"Sustn", 127, 40, 0},                [SP_FR] = {"Releas", 127, 50, 0},
    [SP_AA] = {"Attack", 127, 0, 0},                [SP_AD] = {"Decay", 127, 70, 0},
    [SP_AS] = {"Sustn", 127, 100, 0},               [SP_AR] = {"Releas", 127, 52, 0},
    [SP_LRATE] = {"Rate", 127, 70, 0},              [SP_LPITCH] = {">Pitch", 127, 0, 0},
    [SP_LCUT] = {">Cut", 127, 0, 0},                [SP_LSHAPE] = {"Shape", 3, SL_SINE, LSHAPE_N},
    [SP_MODE] = {"Mode", 2, SM_POLY, MODE_N},       [SP_GLIDE] = {"Glide", 127, 0, 0},
    [SP_VELF] = {"Vel>F", 127, 40, 0},              [SP_KEYT] = {"KeyTrk", 127, 64, 0},
    [SP_DRIVE] = {"Drive", 127, 0, 0},              [SP_VOLUME] = {"Volume", 127, 96, 0},
    [SP_OCT] = {"Octave", 4, 2, OCT_N},             [SP_SPARE] = {"-", 127, 0, 0},
};

const x0x_param_t *synth_param(int i) { return i >= 0 && i < SY_NP ? &SY_P[i] : 0; }

void synth_patch_defaults(st_patch_t *p)
{
    int i;
    for (i = 0; i < SY_NP; i++)
        p->p[i] = SY_P[i].def;
}

/* an envelope time pot to its one-pole coefficient over a control period: 0.5 ms .. ~10 s */
static float env_coef(int pot)
{
    float t = 0.0005f * fm_exp2f((float)pot * (14.3f / 127.0f));
    return 1.0f - fm_expf(-(float)SY_CR / (t * FS));
}

static float note_hz(float note) { return 440.0f * fm_exp2f((note - 69.0f) * (1.0f / 12.0f)); }

void synth_set(synth_t *s, int track, int i, int v)
{
    sy_track_t *t;
    float x = (float)v * (1.0f / 127.0f);
    if (track < 0 || track >= ST_SYNTHS || i < 0 || i >= SY_NP)
        return;
    t = &s->trk[track];
    switch (i) {
    case SP_WAVE1: t->wave1 = v & 3; break;
    case SP_WAVE2: t->wave2 = v & 3; break;
    case SP_O2PITCH: t->o2_semi = (float)(v - 24), t->o2_ratio = t->o2_semi + t->o2_fine; break;
    case SP_O2FINE: t->o2_fine = (float)(v - 64) * (0.5f / 64.0f), t->o2_ratio = t->o2_semi + t->o2_fine; break;
    case SP_MIX: t->mix2 = x, t->mix1 = 1.0f - x; break;
    case SP_PW: t->pw = 0.5f + 0.45f * x; break;
    case SP_NOISE: t->noise = 0.6f * x * x; break;
    case SP_DRIFT: t->drift = 0.25f * x; break;
    case SP_CUTOFF: t->cutoff = 16.0f + x * 120.0f; break;                    /* as a MIDI note: ~21 Hz .. ~21 kHz */
    case SP_RESO: t->reso_k = 2.0f - 1.94f * fm_sqrtf(x); break;
    case SP_FENV: t->fenv = (float)(v - 64) * (72.0f / 63.0f); break;
    case SP_FTYPE: t->ftype = v & 3; break;
    case SP_FA: t->fa = env_coef(v); break;
    case SP_FD: t->fd = env_coef(v); break;
    case SP_FS: t->fs = x; break;
    case SP_FR: t->fr = env_coef(v); break;
    case SP_AA: t->aa = env_coef(v); break;
    case SP_AD: t->ad = env_coef(v); break;
    case SP_AS: t->as = x * x; break;
    case SP_AR: t->ar = env_coef(v); break;
    case SP_LRATE: t->lrate = 0.05f * fm_exp2f(x * 9.2f) * (float)SY_CR * INV_FS; break;   /* turns per period */
    case SP_LPITCH: t->lpitch = 12.0f * x * x; break;
    case SP_LCUT: t->lcut = 48.0f * x; break;
    case SP_LSHAPE: t->lshape = v & 3; break;
    case SP_MODE: t->mode = v > 2 ? 2 : v; break;
    case SP_GLIDE: t->glide = v ? 1.0f - fm_expf(-(float)SY_CR / ((0.002f + 2.0f * x * x) * FS)) : 1.0f; break;
    case SP_VELF: t->velf = 48.0f * x; break;
    case SP_KEYT: t->keyt = x; break;
    case SP_DRIVE: t->drive = x; break;
    case SP_VOLUME: t->vol = 1.4f * x * x; break;
    case SP_OCT: t->oct = 12.0f * (float)(v - 2); break;
    default: break;
    }
}

void synth_init(synth_t *s)
{
    int t, i;
    for (i = 0; i < SY_VOICES; i++)
        s->v[i].on = 0;
    for (t = 0; t < ST_SYNTHS; t++) {
        st_patch_t p;
        s->trk[t].rng = 0x9E3779B9u * (uint32_t)(t + 1);
        s->trk[t].nheld = 0;
        s->trk[t].last_note = 60.0f;
        s->trk[t].o2_ratio = s->trk[t].o2_semi = s->trk[t].o2_fine = 0.0f;
        synth_patch_defaults(&p);
        for (i = 0; i < SY_NP; i++)
            synth_set(s, t, i, p.p[i]);
    }
    s->age = 0;
    s->max_voices = SY_VOICES;
}

static inline uint32_t rnd(uint32_t *r)
{
    uint32_t x = *r;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *r = x;
}
static inline float rndf(uint32_t *r) { return (float)(int32_t)rnd(r) * (1.0f / 2147483648.0f); }   /* -1..1 */

static void voice_start(synth_t *s, sy_voice_t *v, int track, int note, int vel, int retrig)
{
    sy_track_t *t = &s->trk[track];
    v->track = (uint8_t)track;
    v->note = (uint8_t)note;
    v->gate = 1;
    v->vel = (float)vel * (1.0f / 127.0f);
    v->target = (float)note;
    if (!v->on) {
        v->pitch = t->glide < 1.0f ? t->last_note : (float)note;
        v->ph1 = 0.0f;
        v->ph2 = 0.37f;
        v->amp = v->aenv = v->fenv = 0.0f;
        v->s1a = v->s2a = v->s1b = v->s2b = 0.0f;
        v->drift_v = rndf(&t->rng) * 0.5f;
        v->drift_t = rndf(&t->rng);
    }
    if (retrig || !v->on) {
        v->astage = v->fstage = 0;
    }
    v->on = 1;
    v->age = ++s->age;
    t->last_note = (float)note;
}

static sy_voice_t *voice_pick(synth_t *s, int track)
{
    sy_voice_t *best = 0;
    int i, n = s->max_voices, on = 0;
    for (i = 0; i < SY_VOICES; i++)
        if (s->v[i].on)
            on++;
    for (i = 0; i < SY_VOICES; i++)
        if (!s->v[i].on && on < n)
            return &s->v[i];
    for (i = 0; i < SY_VOICES; i++) {                   /* released ones first, the oldest */
        sy_voice_t *v = &s->v[i];
        if (v->on && !v->gate && (!best || v->age < best->age))
            best = v;
    }
    if (best)
        return best;
    for (i = 0; i < SY_VOICES; i++) {                   /* then this track's oldest */
        sy_voice_t *v = &s->v[i];
        if (v->on && v->track == track && (!best || v->age < best->age))
            best = v;
    }
    if (best)
        return best;
    for (i = 0; i < SY_VOICES; i++) {
        sy_voice_t *v = &s->v[i];
        if (v->on && (!best || v->age < best->age))
            best = v;
    }
    return best;
}

static sy_voice_t *mono_voice(synth_t *s, int track)
{
    int i;
    for (i = 0; i < SY_VOICES; i++)
        if (s->v[i].on && s->v[i].track == track)
            return &s->v[i];
    return 0;
}

void synth_note_on(synth_t *s, int track, int note, int vel)
{
    sy_track_t *t;
    sy_voice_t *v;
    int i;
    if (track < 0 || track >= ST_SYNTHS || vel <= 0)
        return;
    t = &s->trk[track];
    note += (int)t->oct;
    note = note < 0 ? 0 : note > 127 ? 127 : note;
    if (t->mode == SM_POLY) {
        for (i = 0; i < SY_VOICES; i++) {               /* the same note again: that voice */
            v = &s->v[i];
            if (v->on && v->track == track && v->note == note) {
                voice_start(s, v, track, note, vel, 1);
                return;
            }
        }
        v = voice_pick(s, track);
        if (v) {
            if (v->on && v->track != track)
                v->on = 0;                              /* stolen from another track: start it fresh */
            voice_start(s, v, track, note, vel, 1);
        }
        return;
    }
    for (i = 0; i < t->nheld; i++)                      /* mono: on top of the held notes */
        if (t->held[i] == note)
            break;
    if (i < t->nheld) {
        for (; i + 1 < t->nheld; i++)
            t->held[i] = t->held[i + 1];
        t->nheld--;
    }
    if (t->nheld >= (uint8_t)sizeof t->held) {
        for (i = 0; i + 1 < t->nheld; i++)
            t->held[i] = t->held[i + 1];
        t->nheld--;
    }
    t->held[t->nheld++] = (uint8_t)note;
    v = mono_voice(s, track);
    if (!v) {
        v = voice_pick(s, track);
        if (!v)
            return;
        if (v->on && v->track != track)
            v->on = 0;
        voice_start(s, v, track, note, vel, 1);
        return;
    }
    voice_start(s, v, track, note, vel, !(t->mode == SM_LEGATO && v->gate));
}

void synth_note_off(synth_t *s, int track, int note)
{
    sy_track_t *t;
    int i;
    if (track < 0 || track >= ST_SYNTHS)
        return;
    t = &s->trk[track];
    note += (int)t->oct;
    note = note < 0 ? 0 : note > 127 ? 127 : note;
    if (t->mode == SM_POLY) {
        for (i = 0; i < SY_VOICES; i++) {
            sy_voice_t *v = &s->v[i];
            if (v->on && v->gate && v->track == track && v->note == note) {
                v->gate = 0;
                v->astage = v->fstage = 2;
            }
        }
        return;
    }
    for (i = 0; i < t->nheld; i++)
        if (t->held[i] == note)
            break;
    if (i == t->nheld)
        return;
    for (; i + 1 < t->nheld; i++)
        t->held[i] = t->held[i + 1];
    t->nheld--;
    {
        sy_voice_t *v = mono_voice(s, track);
        if (!v)
            return;
        if (t->nheld) {                                 /* back to the note still held: glide there */
            v->note = t->held[t->nheld - 1];
            v->target = (float)v->note;
            t->last_note = v->target;
        } else if (v->note == note) {
            v->gate = 0;
            v->astage = v->fstage = 2;
        }
    }
}

void synth_all_off(synth_t *s, int track)
{
    int i;
    for (i = 0; i < SY_VOICES; i++) {
        sy_voice_t *v = &s->v[i];
        if (v->on && (track < 0 || v->track == track)) {
            v->gate = 0;
            v->astage = v->fstage = 2;
        }
    }
    for (i = 0; i < ST_SYNTHS; i++)
        if (track < 0 || track == i)
            s->trk[i].nheld = 0;
}

int synth_voices_on(const synth_t *s)
{
    int i, n = 0;
    for (i = 0; i < SY_VOICES; i++)
        n += s->v[i].on;
    return n;
}

/* ------------------------------------------------------------- render --- */
static void lfo_tick(sy_track_t *t)
{
    float ph = t->lfo_ph + t->lrate;
    int wrap = ph >= 1.0f;
    if (wrap)
        ph -= 1.0f;
    t->lfo_ph = ph;
    switch (t->lshape) {
    case SL_SINE: t->lfo_v = fm_sin_turns(ph); break;
    case SL_TRI: t->lfo_v = ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph; break;
    case SL_SQR: t->lfo_v = ph < 0.5f ? 1.0f : -1.0f; break;
    default:
        if (wrap)
            t->lfo_sh = rndf(&t->rng);
        t->lfo_v = t->lfo_sh;
        break;
    }
}

/* one envelope over a control period: returns its level at the period's end */
static float env_step(float *lv, int *stage, float a, float d, float sus, float r, int gate)
{
    float x = *lv;
    switch (*stage) {
    case 0:
        x += (1.25f - x) * a;
        if (x >= 1.0f) {
            x = 1.0f;
            *stage = 1;
        }
        break;
    case 1:
        x += (sus - x) * d;
        break;
    case 2:
        x -= x * r;
        if (x < 1e-4f) {
            x = 0.0f;
            *stage = 3;
        }
        break;
    default:
        x = 0.0f;
        break;
    }
    (void)gate;
    *lv = x;
    return x;
}

static void voice_control(sy_track_t *t, sy_voice_t *v)
{
    float pitch, cut, fc, g;
    env_step(&v->fenv, &v->fstage, t->fa, t->fd, t->fs, t->fr, v->gate);
    v->amp_t = env_step(&v->aenv, &v->astage, t->aa, t->ad, t->as, t->ar, v->gate);
    v->amp_t *= (0.35f + 0.65f * v->vel) * t->vol;
    v->amp_d = (v->amp_t - v->amp) * (1.0f / (float)SY_CR);
    v->pitch += (v->target - v->pitch) * t->glide;
    v->drift_v += (v->drift_t - v->drift_v) * 0.004f;
    if (fm_fabsf(v->drift_v - v->drift_t) < 0.05f)
        v->drift_t = rndf(&t->rng);
    pitch = v->pitch + t->lpitch * t->lfo_v + t->drift * v->drift_v;
    v->inc1 = note_hz(pitch) * INV_FS;
    v->inc2 = note_hz(pitch + t->o2_ratio - 0.6f * t->drift * v->drift_v) * INV_FS;
    if (v->inc1 > 0.45f)
        v->inc1 = 0.45f;
    if (v->inc2 > 0.45f)
        v->inc2 = 0.45f;
    cut = t->cutoff + t->fenv * v->fenv + t->lcut * t->lfo_v + t->velf * (v->vel - 0.6f) + t->keyt * (v->pitch - 60.0f);
    fc = note_hz(cut > 136.0f ? 136.0f : cut < 0.0f ? 0.0f : cut);
    if (fc > 0.42f * FS)
        fc = 0.42f * FS;
    g = fm_tanf(3.14159265f * fc * INV_FS);
    v->g = g;
    v->k = t->reso_k;
    v->a1 = 1.0f / (1.0f + g * (g + v->k));
    v->a2 = g * v->a1;
    v->a3 = g * v->a2;
}

static inline float blep(float t, float dt, float idt)
{
    if (t < dt) {
        t *= idt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt) {
        t = (t - 1.0f) * idt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}

static inline float osc(int w, float ph, float dt, float idt, float pw)
{
    switch (w) {
    case SW_SAW: return 2.0f * ph - 1.0f - blep(ph, dt, idt);
    case SW_SQR: {
        float q = ph - pw + 1.0f, y = ph < pw ? 1.0f : -1.0f;
        if (q >= 1.0f)
            q -= 1.0f;
        return y + blep(ph, dt, idt) - blep(q, dt, idt);
    }
    case SW_TRI: return ph < 0.5f ? 4.0f * ph - 1.0f : 3.0f - 4.0f * ph;
    default: return fm_sin_turns(ph);
    }
}

/* n samples of voice v added into out */
static void voice_render(sy_track_t *t, sy_voice_t *v, float *out, int n)
{
    float ph1 = v->ph1, ph2 = v->ph2, i1 = v->inc1, i2 = v->inc2, ii1 = 1.0f / i1, ii2 = 1.0f / i2;
    float amp = v->amp, ad = v->amp_d, m1 = t->mix1, m2 = t->mix2, pw = t->pw, nz = t->noise;
    float s1 = v->s1a, s2 = v->s2a, s3 = v->s1b, s4 = v->s2b, k = v->k, a1 = v->a1, a2 = v->a2, a3 = v->a3;
    int w1 = t->wave1, w2 = t->wave2, ft = t->ftype, i;
    uint32_t r = t->rng;
    for (i = 0; i < n; i++) {
        float x = 0.0f, v1, v2, v3, y;
        if (m1 > 0.0f)
            x += m1 * osc(w1, ph1, i1, ii1, pw);
        if (m2 > 0.0f)
            x += m2 * osc(w2, ph2, i2, ii2, pw);
        if (nz > 0.0f)
            x += nz * rndf(&r);
        ph1 += i1;
        if (ph1 >= 1.0f)
            ph1 -= 1.0f;
        ph2 += i2;
        if (ph2 >= 1.0f)
            ph2 -= 1.0f;
        v3 = x - s2;                                    /* TPT state-variable filter */
        v1 = a1 * s1 + a2 * v3;
        v2 = s2 + a2 * s1 + a3 * v3;
        s1 = 2.0f * v1 - s1;
        s2 = 2.0f * v2 - s2;
        if (ft == SF_LP12)
            y = v2;
        else if (ft == SF_BP)
            y = v1;
        else if (ft == SF_HP)
            y = x - k * v1 - v2;
        else {
            v3 = v2 - s4;                               /* LP24: a second stage */
            v1 = a1 * s3 + a2 * v3;
            y = s4 + a2 * s3 + a3 * v3;
            s3 = 2.0f * v1 - s3;
            s4 = 2.0f * y - s4;
        }
        out[i] += y * amp;
        amp += ad;
    }
    t->rng = r;
    v->ph1 = ph1, v->ph2 = ph2, v->amp = amp;
    v->s1a = fm_flush(s1), v->s2a = fm_flush(s2), v->s1b = fm_flush(s3), v->s2b = fm_flush(s4);
}

static int sy_cr_left;                                 /* samples to the next control period */

uint32_t synth_render(synth_t *s, float out[ST_SYNTHS][SY_BLOCK], int n)
{
    uint32_t mask = 0;
    int done = 0, i, t;
    for (t = 0; t < ST_SYNTHS; t++)
        for (i = 0; i < n; i++)
            out[t][i] = 0.0f;
    while (done < n) {
        int k;
        if (sy_cr_left <= 0) {
            for (t = 0; t < ST_SYNTHS; t++)
                lfo_tick(&s->trk[t]);
            for (i = 0; i < SY_VOICES; i++) {
                sy_voice_t *v = &s->v[i];
                if (!v->on)
                    continue;
                if (v->astage == 3 && v->amp < 1e-4f) {
                    v->on = 0;
                    continue;
                }
                voice_control(&s->trk[v->track], v);
            }
            sy_cr_left = SY_CR;
        }
        k = n - done < sy_cr_left ? n - done : sy_cr_left;
        for (i = 0; i < SY_VOICES; i++) {
            sy_voice_t *v = &s->v[i];
            if (!v->on)
                continue;
            voice_render(&s->trk[v->track], v, out[v->track] + done, k);
            mask |= 1u << v->track;
        }
        sy_cr_left -= k;
        done += k;
    }
    for (t = 0; t < ST_SYNTHS; t++) {                   /* the track's drive: tanh with make-up */
        sy_track_t *tr = &s->trk[t];
        float d = tr->drive, g, mk;
        if (!(mask >> t & 1u) || d <= 0.0f)
            continue;
        g = 1.0f + 7.0f * d * d;
        mk = 1.0f / fm_tanhf(g * 0.5f) * 0.5f;
        for (i = 0; i < n; i++)
            out[t][i] = fm_tanhf(out[t][i] * g) * mk;
    }
    return mask;
}
