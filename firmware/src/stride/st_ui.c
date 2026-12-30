/* SPDX-License-Identifier: GPL-3.0-only */
/* Stride's user interface: Move's way of working on the FM-1's panel. Part of the unity build
 * (stride.c), after st_project.c; the host simulator includes it the same way.
 *
 *   SESSION  the 4 x 8 grid of clips. Black keys 1-4 pick the track, 5-8 mute tracks 1-4;
 *            white keys 1-8 launch the track's clips, 9-16 launch scenes 1-8.
 *   NOTE     the track's instrument: the keys play it (drums: the white keys are the 16 pads).
 *            SEQ turns the white keys into the clip's 16 steps (OCT-/OCT+ page through bars).
 *
 *   PLAY play/stop        REC record           HOME session/note    SEQ steps
 *   SEL  shift            SAVE capture         ENV  undo (+SEL redo)
 *   LFO  copy (hold)      GLO  delete (hold)   ARP  loop (hold)     FX   mute (+SEL solo)
 *   EDIT next page        SEL+GLO settings     ALGORITHM track      SELECT page
 *   PRESETS presets       KNOB 1-4 the page's four values; holding a step: pitch, velocity,
 *                         length, nudge */
#include "../dsp/fxbus.h"
#include "../dsp/master.h"

#define TOP 22                                  /* the header's height; the main area is below */
#define MAIN_H (240 - TOP)
#define PASS_H ((MAIN_H + 1) / 2)

enum { V_SESSION, V_NOTE };
static const int WHITE_K[16] = {0, 2, 4, 6, 7, 9, 11, 12, 14, 16, 18, 19, 21, 23, 24, 26};
static const int BLACK_K[11] = {1, 3, 5, 8, 10, 13, 15, 17, 20, 22, 25};
static int8_t key_white[NKEYS], key_black[NKEYS];   /* key -> white / black index, -1 */

static const uint16_t TRK_COL[ST_TRACKS] = {RGB(255, 112, 64), RGB(255, 204, 48), RGB(96, 224, 128), RGB(88, 168, 255)};
static const char *const TRK_NAME[ST_TRACKS] = {"DRUMS", "SYNTH 2", "SYNTH 3", "SYNTH 4"};
#define C_REC RGB(255, 60, 60)

static uint16_t dim_col(uint16_t c, int num, int den)
{
    uint32_t r = (c >> 11) * (uint32_t)num / (uint32_t)den, g = ((c >> 5) & 63u) * (uint32_t)num / (uint32_t)den,
             b = (c & 31u) * (uint32_t)num / (uint32_t)den;
    return (uint16_t)(r << 11 | g << 5 | b);
}

/* ---------------------------------------------------------- the state --- */
#define CAP_N 160
typedef struct {
    uint32_t t0;                                /* ticks (playing) or ms (stopped) */
    uint32_t len;
    uint8_t pitch, vel, track, ticks;
} cap_t;

static struct {
    uint8_t view, steps, settings, page[ST_TRACKS], set_page, sess_knob;
    uint32_t btn, keys;                         /* what was held at the last poll */
    uint32_t btn_used;                          /* buttons used as a modifier since pressed: no tap */
    uint32_t btn_dn_ms[NB];
    /* keys being played */
    uint8_t held_note[NKEYS], held_trk[NKEYS], held_on[NKEYS];
    uint32_t held_tick[NKEYS], held_ms[NKEYS];
    /* steps */
    int held_step;                              /* absolute step held, -1 */
    uint8_t step_edited, step_page;
    uint32_t step_dn_ms;
    int copy_src;                               /* copy: the source picked (step, slot or scene + 100), -1 */
    uint8_t chord[8], nchord;                   /* the last notes played together (a step tap adds them) */
    uint32_t chord_ms;
    /* recording */
    uint8_t rec, rec_trk, rec_slot;
    /* capture */
    cap_t cap[CAP_N];
    uint32_t cap_w, cap_from, cap_playing;
    /* the screen */
    char say[40];
    uint32_t say_until, say_warn;
    uint32_t last_draw, hash[3];
    uint8_t force;
    /* undo */
    uint32_t knob_ms;
    int knob_trk;
    /* tap tempo */
    uint32_t tap_ms[4];
    uint8_t taps, was_playing;
} u;

static int cur_track(void) { return proj.set.track; }
static int is_drum(int t) { return t == ST_DRUM_TRACK; }
static int held(int b) { return (int)(u.btn >> b & 1u); }
static int shift(void) { return held(B_SEL); }

void ui_say(const char *a, const char *b)
{
    uint32_t i = 0;
    for (; a && *a && i < sizeof u.say - 1; a++)
        u.say[i++] = *a;
    for (; b && *b && i < sizeof u.say - 1; b++)
        u.say[i++] = *b;
    u.say[i] = 0;
    u.say_until = plat_ms() + 1400u;
    u.say_warn = 0;
}
void ui_warn(const char *a, const char *b)
{
    ui_say(a, b);
    u.say_warn = 1;
    u.say_until = plat_ms() + 2000u;
}
void ui_redraw(void) { u.force = 1; }

static void say_num(const char *a, int v, const char *b)
{
    char n[12], t[40];
    uint32_t i = 0, k;
    fmt_int(n, v);
    for (; *a && i < 30u; a++)
        t[i++] = *a;
    for (k = 0; n[k] && i < 36u; k++)
        t[i++] = n[k];
    t[i] = 0;
    ui_say(t, b);
}

/* ------------------------------------------------------------- clips --- */
static st_clip_t *clip_at(int t, int s) { return &proj.clip[t][s]; }

static void clip_insert(st_clip_t *c, st_note_t n)  /* sorted; locked by the caller */
{
    int i;
    if (c->n >= ST_CLIP_NOTES)
        return;
    for (i = c->n; i > 0 && c->note[i - 1].t > n.t; i--)
        c->note[i] = c->note[i - 1];
    c->note[i] = n;
    c->n++;
}
static void clip_remove(st_clip_t *c, int i)
{
    for (; i + 1 < c->n; i++)
        c->note[i] = c->note[i + 1];
    c->n--;
}
static int clip_len(const st_clip_t *c) { return c->steps * ST_TPS; }

/* -------------------------------------------------------------- undo --- */
enum { UK_CLIP, UK_SYNTH, UK_KIT };
typedef struct {
    uint8_t kind, track, slot;
    uint32_t group;
    union {
        st_clip_t clip;
        st_kit_t kit;
        struct { st_patch_t p; uint8_t mix[MX_N]; uint8_t preset; } syn;
    } d;
} undo_t;
#define UNDO_N 8
static undo_t undo_s[UNDO_N] X0X_POOL, redo_s[UNDO_N] X0X_POOL;
static uint32_t undo_n, redo_n, undo_group;

static void undo_begin(void) { undo_group++; }
static void snap(undo_t *e, int kind, int t, int s)
{
    e->kind = (uint8_t)kind;
    e->track = (uint8_t)t;
    e->slot = (uint8_t)s;
    e->group = undo_group;
    if (kind == UK_CLIP) {
        e->d.clip = proj.clip[t][s];
        e->d.clip.flags = 0;
    } else if (kind == UK_KIT)
        e->d.kit = proj.snd.kit;
    else {
        int i;
        e->d.syn.p = proj.snd.patch[t - 1];
        for (i = 0; i < MX_N; i++)
            e->d.syn.mix[i] = proj.snd.mix[t][i];
        e->d.syn.preset = proj.snd.preset[t];
    }
}
static void push(undo_t *st, uint32_t *n, int kind, int t, int s)
{
    uint32_t i;
    for (i = 0; i < *n; i++)                    /* already kept in this group */
        if (st[i].group == undo_group && st[i].kind == kind && st[i].track == t && st[i].slot == s)
            return;
    if (*n == UNDO_N) {
        for (i = 0; i + 1 < UNDO_N; i++)
            st[i] = st[i + 1];
        (*n)--;
    }
    snap(&st[*n], kind, t, s);
    (*n)++;
}
static void undo_clip(int t, int s)
{
    push(undo_s, &undo_n, UK_CLIP, t, s);
    redo_n = 0;
}
static void undo_sound(int t)
{
    push(undo_s, &undo_n, is_drum(t) ? UK_KIT : UK_SYNTH, t, 0);
    redo_n = 0;
}

static void restore(const undo_t *e)
{
    int t = e->track, i, k;
    if (e->kind == UK_CLIP) {
        uint32_t f = plat_lock();
        proj.clip[t][e->slot] = e->d.clip;
        plat_unlock(f);
        mark_clip(t, e->slot);
    } else if (e->kind == UK_KIT) {
        int en, v;
        proj.snd.kit = e->d.kit;
        for (en = 0; en < DE_N; en++)
            for (v = 0; v < DK_VOICES; v++)
                for (k = 0; k < eng_drum_nparams(en, v); k++)
                    eng_drum_set(en, v, k, proj.snd.kit.pot[en][v][k]);
        for (k = 0; k < ST_PADS; k++)
            eng_pad_src(k, proj.snd.kit.pad_src[k]);
        mark_snd();
    } else {
        proj.snd.patch[t - 1] = e->d.syn.p;
        for (i = 0; i < SY_NP; i++)
            eng_synth_set(t - 1, i, proj.snd.patch[t - 1].p[i]);
        for (i = 0; i < MX_N; i++) {
            proj.snd.mix[t][i] = e->d.syn.mix[i];
            eng_mix_set(t, i, proj.snd.mix[t][i]);
        }
        proj.snd.preset[t] = e->d.syn.preset;
        mark_snd();
    }
}

/* the top group off one stack, each entry swapped for the state it replaces onto the other */
static int undo_pop(undo_t *from, uint32_t *nf, undo_t *to, uint32_t *nt)
{
    uint32_t g;
    if (!*nf)
        return 0;
    g = from[*nf - 1].group;
    undo_group++;
    while (*nf && from[*nf - 1].group == g) {
        undo_t *e = &from[*nf - 1];
        uint32_t i;
        if (*nt == UNDO_N) {
            for (i = 0; i + 1 < UNDO_N; i++)
                to[i] = to[i + 1];
            (*nt)--;
        }
        snap(&to[*nt], e->kind, e->track, e->slot);
        (*nt)++;
        restore(e);
        (*nf)--;
    }
    return 1;
}

/* ------------------------------------------------------ note mapping --- */
static int scale_has(int note)
{
    return (int)(st_scale_mask[proj.set.scale] >> ((note - proj.set.root + 1200) % 12) & 1u);
}
static int key_note(int t, int k)               /* the note key k plays on track t, -1 none */
{
    int oct = proj.set.octave[t];
    if (is_drum(t))
        return key_white[k] >= 0 ? ST_PAD0 + key_white[k] : -1;
    if (proj.set.layout == LAY_INKEY) {
        int w = key_white[k], deg[12], nd = 0, i, base;
        uint16_t m = st_scale_mask[proj.set.scale];
        if (w < 0)
            return -1;
        for (i = 0; i < 12; i++)
            if (m >> i & 1u)
                deg[nd++] = i;
        base = 48 + proj.set.root + 12 * oct;
        return base + 12 * (w / nd) + deg[w % nd];
    }
    {
        int n = 53 + k + 12 * oct;
        return n < 0 ? -1 : n > 127 ? -1 : n;
    }
}
static int track_keys_are_notes(int t, int k)   /* in the play layer, does key k play a note? */
{
    return key_note(t, k) >= 0;
}

/* ------------------------------------------------------------ timing --- */
static uint32_t now_tick_frac(uint32_t *frac256)
{
    uint32_t t = es.tick, ms = plat_ms() - es.ms;
    float s = (float)es.sub + (float)(ms > 20u ? 20u : ms) * 44.1f, spt = es.spt > 1.0f ? es.spt : 229.0f;
    while (s >= spt) {
        s -= spt;
        t++;
    }
    if (frac256)
        *frac256 = (uint32_t)(s * 256.0f / spt);
    return t;
}
static uint32_t now_tick(void)
{
    uint32_t f, t = now_tick_frac(&f);
    return t + (f >= 128u);
}

/* --------------------------------------------------------- recording --- */
static void rec_stop(void)
{
    if (!u.rec)
        return;
    {
        st_clip_t *c = clip_at(u.rec_trk, u.rec_slot);
        uint32_t f = plat_lock();
        c->flags &= (uint8_t)~CLF_GROW;
        plat_unlock(f);
        mark_clip(u.rec_trk, u.rec_slot);
    }
    u.rec = 0;
    eng_rec(0);
}

static void rec_start(int t)
{
    int s = es.play[t] >= 0 ? es.play[t] : proj.set.slot[t];
    st_clip_t *c = clip_at(t, s);
    undo_begin();
    undo_clip(t, s);
    if (!c->steps) {
        uint32_t f = plat_lock();
        c->steps = 16;
        c->n = 0;
        c->flags = CLF_GROW;
        plat_unlock(f);
        mark_clip(t, s);
    }
    proj.set.slot[t] = (uint8_t)s;
    if (es.play[t] != s)
        eng_launch(t, s);                       /* starts the transport if it is stopped */
    else if (!es.playing)
        eng_play(1);
    u.rec = 1;
    u.rec_trk = (uint8_t)t;
    u.rec_slot = (uint8_t)s;
    eng_rec(1);
}

static int quant(int t)
{
    int q = proj.set.rec_q == RQ_16 ? ST_TPS : proj.set.rec_q == RQ_8 ? 2 * ST_TPS : 1;
    return (t + q / 2) / q * q;
}

/* a note played live, let go: into the clip being recorded (if it is playing) */
static void rec_note(int t, int pitch, int vel, uint32_t t0, uint32_t t1)
{
    st_clip_t *c;
    st_note_t n;
    int32_t local, len, cur, L;
    if (!u.rec || u.rec_trk != t || es.play[t] != u.rec_slot || !es.playing)
        return;
    c = clip_at(t, u.rec_slot);
    if (!c->steps || t0 < es.start[t])
        return;
    L = clip_len(c);
    local = (int32_t)(t0 - es.start[t]);
    if (c->flags & CLF_GROW) {
        if (local >= ST_STEPS_MAX * ST_TPS)
            return;
        L = ST_STEPS_MAX * ST_TPS;
    }
    local = quant(local % L) % L;
    len = (int32_t)(t1 - t0);
    len = len < 3 ? 3 : len > L ? L : len;
    cur = (int32_t)((now_tick() - es.start[t]) % (uint32_t)L);
    n.t = (uint16_t)local;
    n.len = (uint16_t)len;
    n.pitch = (uint8_t)pitch;
    n.vel = (uint8_t)vel;
    {
        int32_t ahead = (local - cur + L) % L;
        if (ahead > 0 && ahead < ST_TPS)
            n.vel |= VEL_SKIP;                  /* played early: it sounded already, not again this pass */
    }
    {
        uint32_t f = plat_lock();
        clip_insert(c, n);
        plat_unlock(f);
    }
    mark_clip(t, u.rec_slot);
}

/* ----------------------------------------------------------- capture --- */
static void cap_add(int t, int pitch, int vel, uint32_t t0, uint32_t len, int ticks)
{
    cap_t *e = &u.cap[u.cap_w % CAP_N];
    if ((uint32_t)ticks != u.cap_playing) {     /* the transport changed: another time base */
        u.cap_from = u.cap_w;
        u.cap_playing = (uint32_t)ticks;
    }
    if (!ticks && u.cap_w > u.cap_from) {       /* stopped: a pause of 4 s starts a new phrase */
        const cap_t *p = &u.cap[(u.cap_w - 1) % CAP_N];
        if (t0 > p->t0 + p->len + 4000u)
            u.cap_from = u.cap_w;
    }
    e->t0 = t0;
    e->len = len;
    e->pitch = (uint8_t)pitch;
    e->vel = (uint8_t)vel;
    e->track = (uint8_t)t;
    e->ticks = (uint8_t)ticks;
    u.cap_w++;
    if (u.cap_w - u.cap_from > CAP_N)
        u.cap_from = u.cap_w - CAP_N;
}

static int free_slot(int t, int from)
{
    int k;
    for (k = 0; k < ST_SLOTS; k++) {
        int s = (from + k) % ST_SLOTS;
        if (!proj.clip[t][s].steps)
            return s;
    }
    return -1;
}

static void capture(void)
{
    int t = cur_track(), s, bars, any = 0;
    uint32_t i, first = 0xFFFFFFFFu, last = 0, win0, bar = 4u * ST_TPB;
    float tpm = 1.0f;
    st_clip_t *c;
    for (i = u.cap_from; i < u.cap_w; i++) {
        const cap_t *e = &u.cap[i % CAP_N];
        if (e->track != t)
            continue;
        if (e->t0 < first)
            first = e->t0;
        if (e->t0 + e->len > last)
            last = e->t0 + e->len;
        any = 1;
    }
    if (!any) {
        ui_warn("PLAY SOMETHING FIRST", 0);
        return;
    }
    s = free_slot(t, proj.set.slot[t]);
    if (s < 0) {
        ui_warn("NO EMPTY CLIP SLOT", 0);
        return;
    }
    if (u.cap_playing) {                        /* playing: the bars just played, to the bar line */
        uint32_t now = now_tick(), end = (now + bar * 3u / 4u) / bar * bar;   /* (just past one: that one) */
        if (end <= first)
            end = (first / bar + 1u) * bar;
        bars = (int)((end - first / bar * bar + bar - 1u) / bar);
        bars = bars <= 1 ? 1 : bars <= 2 ? 2 : 4;
        win0 = end > (uint32_t)bars * bar ? end - (uint32_t)bars * bar : 0u;
        first = win0;
    } else {                                    /* stopped: from the first note, at this tempo */
        uint32_t span;
        tpm = (float)proj.set.bpm_x10 * (float)ST_TPB / 600000.0f;   /* ticks per ms */
        span = (uint32_t)((float)(last - first) * tpm);
        bars = (int)((span + bar - 1u) / bar);
        bars = bars <= 1 ? 1 : bars <= 2 ? 2 : 4;
        win0 = first;
    }
    undo_begin();
    undo_clip(t, s);
    c = clip_at(t, s);
    {
        uint32_t f = plat_lock();
        int L;
        c->n = 0;
        c->flags = 0;
        c->steps = (uint8_t)(bars * 16);
        L = clip_len(c);
        for (i = u.cap_from; i < u.cap_w; i++) {
            const cap_t *e = &u.cap[i % CAP_N];
            st_note_t n;
            int32_t at, len;
            if (e->track != t || e->t0 < win0)
                continue;
            at = u.cap_playing ? (int32_t)(e->t0 - win0) : (int32_t)((float)(e->t0 - win0) * tpm);
            len = u.cap_playing ? (int32_t)e->len : (int32_t)((float)e->len * tpm);
            if (at >= L)
                continue;
            at = quant(at) % L;
            n.t = (uint16_t)at;
            n.len = (uint16_t)(len < 3 ? 3 : len > L ? L : len);
            n.pitch = e->pitch;
            n.vel = e->vel;
            clip_insert(c, n);
        }
        plat_unlock(f);
    }
    mark_clip(t, s);
    proj.set.slot[t] = (uint8_t)s;
    mark_set();
    if (u.cap_playing && es.playing)
        eng_launch_now(t, s, first);            /* in time with what was played, from now */
    else
        eng_launch(t, s);
    u.cap_from = u.cap_w;
    say_num("CAPTURED ", bars, bars == 1 ? " BAR" : " BARS");
}

/* ------------------------------------------------------------- steps --- */
static int step_target_slot(int t) { return es.play[t] >= 0 ? es.play[t] : proj.set.slot[t]; }

static int note_in_step(const st_note_t *n, int step, int t)
{
    if ((int)n->t < step * ST_TPS || (int)n->t >= (step + 1) * ST_TPS)
        return 0;
    return !is_drum(t) || n->pitch == ST_PAD0 + proj.set.pad;
}
static int step_count(const st_clip_t *c, int step, int t)
{
    int i, k = 0;
    for (i = 0; i < c->n; i++)
        k += note_in_step(&c->note[i], step, t);
    return k;
}

static st_clip_t *clip_for_edit(int t, int *slot)   /* the clip the steps edit; made if need be */
{
    int s = step_target_slot(t);
    st_clip_t *c = clip_at(t, s);
    *slot = s;
    if (!c->steps) {
        uint32_t f = plat_lock();
        c->steps = 16;
        c->n = 0;
        c->flags = 0;
        plat_unlock(f);
        mark_clip(t, s);
        if (es.playing)
            eng_launch(t, s);
        else
            eng_launch_now(t, s, 0);            /* (stopped: ready to play, not started) */
    }
    return c;
}

static void step_toggle(int step)
{
    int t = cur_track(), s, i;
    st_clip_t *c = clip_for_edit(t, &s);
    uint32_t f;
    undo_begin();
    undo_clip(t, s);
    if (step >= c->steps) {                     /* a step past the loop: the loop grows to its bar */
        f = plat_lock();
        c->steps = (uint8_t)((step / 16 + 1) * 16);
        plat_unlock(f);
    }
    f = plat_lock();
    if (step_count(c, step, t)) {
        for (i = c->n - 1; i >= 0; i--)
            if (note_in_step(&c->note[i], step, t))
                clip_remove(c, i);
    } else {
        st_note_t n;
        n.t = (uint16_t)(step * ST_TPS);
        n.len = (uint16_t)(ST_TPS - 2);
        n.vel = proj.set.velocity;
        if (is_drum(t)) {
            n.pitch = (uint8_t)(ST_PAD0 + proj.set.pad);
            clip_insert(c, n);
        } else if (!u.nchord) {
            n.pitch = (uint8_t)(60 + proj.set.root + 12 * proj.set.octave[t]);
            clip_insert(c, n);
        } else
            for (i = 0; i < u.nchord; i++) {
                n.pitch = u.chord[i];
                clip_insert(c, n);
            }
    }
    plat_unlock(f);
    mark_clip(t, s);
}

static void step_edit(int step, int knob, int d)    /* a held step: pitch, velocity, length, nudge */
{
    int t = cur_track(), s = step_target_slot(t), i;
    st_clip_t *c = clip_at(t, s);
    uint32_t f;
    if (!c->steps || !step_count(c, step, t))
        return;
    if (!u.step_edited) {
        undo_begin();
        undo_clip(t, s);
    }
    u.step_edited = 1;
    f = plat_lock();
    for (i = 0; i < c->n; i++) {
        st_note_t *n = &c->note[i];
        int v;
        if (!note_in_step(n, step, t))
            continue;
        switch (knob) {
        case 0:
            if (!is_drum(t)) {
                v = n->pitch + d;
                n->pitch = (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v);
            }
            break;
        case 1:
            v = (n->vel & 0x7F) + d * 2;
            n->vel = (uint8_t)(v < 1 ? 1 : v > 127 ? 127 : v);
            break;
        case 2:
            v = n->len + d * (ST_TPS / 4);
            n->len = (uint16_t)(v < 3 ? 3 : v > clip_len(c) ? clip_len(c) : v);
            break;
        default:
            v = n->t - step * ST_TPS + d;
            v = v < 0 ? 0 : v > ST_TPS - 1 ? ST_TPS - 1 : v;
            n->t = (uint16_t)(step * ST_TPS + v);
            break;
        }
    }
    sort_clip(c);
    plat_unlock(f);
    mark_clip(t, s);
}

static void step_copy(int from, int to)
{
    int t = cur_track(), s = step_target_slot(t), i, n0;
    st_clip_t *c = clip_at(t, s);
    uint32_t f;
    if (!c->steps || from == to)
        return;
    undo_begin();
    undo_clip(t, s);
    f = plat_lock();
    for (i = c->n - 1; i >= 0; i--)
        if (note_in_step(&c->note[i], to, t))
            clip_remove(c, i);
    n0 = c->n;
    for (i = 0; i < n0; i++)
        if (note_in_step(&c->note[i], from, t)) {
            st_note_t n = c->note[i];
            n.t = (uint16_t)(n.t - from * ST_TPS + to * ST_TPS);
            clip_insert(c, n);
            if (i < n0 && c->note[i].t > n.t)   /* (inserted before: what was at i moved up) */
                i++, n0++;
        }
    if (to >= c->steps)
        c->steps = (uint8_t)((to / 16 + 1) * 16);
    plat_unlock(f);
    mark_clip(t, s);
    ui_say("STEP COPIED", 0);
}

static void step_clear(int step)
{
    int t = cur_track(), s = step_target_slot(t), i;
    st_clip_t *c = clip_at(t, s);
    uint32_t f;
    if (!c->steps)
        return;
    undo_begin();
    undo_clip(t, s);
    f = plat_lock();
    for (i = c->n - 1; i >= 0; i--)
        if (note_in_step(&c->note[i], step, t))
            clip_remove(c, i);
    plat_unlock(f);
    mark_clip(t, s);
}

static void loop_set(int steps)
{
    int t = cur_track(), s;
    st_clip_t *c = clip_for_edit(t, &s);
    uint32_t f;
    steps = steps < 1 ? 1 : steps > ST_STEPS_MAX ? ST_STEPS_MAX : steps;
    undo_begin();
    undo_clip(t, s);
    f = plat_lock();
    c->steps = (uint8_t)steps;
    plat_unlock(f);
    mark_clip(t, s);
    say_num("LOOP ", steps, steps == 1 ? " STEP" : " STEPS");
}

static void loop_double(int dir)            /* ARP + OCT+: the loop twice as long, its notes copied; OCT-: half */
{
    int t = cur_track(), s = step_target_slot(t), i, n0, L;
    st_clip_t *c = clip_at(t, s);
    uint32_t f;
    if (!c->steps)
        return;
    undo_begin();
    undo_clip(t, s);
    f = plat_lock();
    L = clip_len(c);
    if (dir > 0 && c->steps * 2 <= ST_STEPS_MAX) {
        for (i = c->n - 1; i >= 0; i--)             /* what lay past the loop gives way to the copy */
            if (c->note[i].t >= L)
                clip_remove(c, i);
        n0 = c->n;
        for (i = 0; i < n0 && c->n < ST_CLIP_NOTES; i++) {
            st_note_t n = c->note[i];
            n.t = (uint16_t)(n.t + L);
            c->note[c->n++] = n;            /* (all later than every note: still sorted) */
        }
        c->steps = (uint8_t)(c->steps * 2);
    } else if (dir < 0 && c->steps >= 2) {
        c->steps = (uint8_t)(c->steps / 2);
        for (i = c->n - 1; i >= 0; i--)
            if (c->note[i].t >= clip_len(c))
                clip_remove(c, i);
    }
    plat_unlock(f);
    mark_clip(t, s);
    say_num("LOOP ", c->steps, " STEPS");
}

/* ------------------------------------------------------------ session --- */
static void clip_copy(int t0, int s0, int t1, int s1)
{
    uint32_t f;
    if (!proj.clip[t0][s0].steps || (t0 == t1 && s0 == s1))
        return;
    if (is_drum(t0) != is_drum(t1)) {
        ui_warn("DRUMS ONLY TO DRUMS", 0);
        return;
    }
    undo_clip(t1, s1);
    f = plat_lock();
    proj.clip[t1][s1] = proj.clip[t0][s0];
    proj.clip[t1][s1].flags = 0;
    plat_unlock(f);
    mark_clip(t1, s1);
}
static void clip_delete(int t, int s)
{
    uint32_t f;
    if (!proj.clip[t][s].steps)
        return;
    undo_clip(t, s);
    if (u.rec && u.rec_trk == t && u.rec_slot == s)
        rec_stop();
    f = plat_lock();
    proj.clip[t][s].steps = 0;
    proj.clip[t][s].n = 0;
    proj.clip[t][s].flags = 0;
    plat_unlock(f);
    mark_clip(t, s);
}

static void track_select(int t)
{
    if (t < 0 || t >= ST_TRACKS || t == cur_track())
        return;
    proj.set.track = (uint8_t)t;
    mark_set();
    say_num("TRACK ", t + 1, 0);
}

static void mute_toggle(int t)
{
    eng_mute(es.mute ^ (1u << t));
    ui_say((es.mute >> t & 1u) ? "UNMUTED " : "MUTED ", TRK_NAME[t]);
}

/* ------------------------------------------------------------ params --- */
enum { PK_NONE, PK_SYN, PK_DRUM, PK_PADSRC, PK_MIX, PK_FX, PK_MST, PK_SET };
typedef struct { uint8_t kind, a, b; } pref_t;
enum { S_BPM, S_SWING, S_LAUNCHQ, S_METRO, S_ROOT, S_SCALE, S_LAYOUT, S_VEL, S_RECQ, S_MIDIOUT, S_MIDICH, S_THEME,
       S_N };
static const char *const LQ_NAMES[LQ_N] = {"NONE", "BEAT", "BAR"};
static const char *const RQ_NAMES[RQ_N] = {"OFF", "1/16", "1/8"};
static const char *const MET_NAMES[MET_N] = {"OFF", "REC", "ON"};
static const char *const LAY_NAMES[LAY_N] = {"PIANO", "IN KEY"};
static const char *const MIDIOUT_N[4] = {"OFF", "CLOCK", "NOTES", "BOTH"};
static const char *const PAD_SRC_N[DE_N][11] = {
    {"909 BD", "909 SD", "909 LT", "909 MT", "909 HT", "909 RS", "909 CP", "909 CH", "909 OH", "909 CR", "909 RD"},
    {"808 BD", "808 SD", "808 LT", "808 MT", "808 HT", "808 RS", "808 CP", "808 CB", "808 CY", "808 OH", "808 CH"},
};
static const x0x_param_t SET_P[S_N] = {
    [S_BPM] = {"Tempo", 127, 0, 0},       [S_SWING] = {"Swing", 100, 0, 0},
    [S_LAUNCHQ] = {"Launch", 2, 2, LQ_NAMES}, [S_METRO] = {"Click", 2, 1, MET_NAMES},
    [S_ROOT] = {"Root", 11, 0, st_note_name}, [S_SCALE] = {"Scale", ST_NSCALES - 1, 1, st_scale_name},
    [S_LAYOUT] = {"Keys", 1, 0, LAY_NAMES},   [S_VEL] = {"Veloc", 126, 99, 0},
    [S_RECQ] = {"RecQnt", 2, 1, RQ_NAMES},    [S_MIDIOUT] = {"MIDI Out", 3, 1, MIDIOUT_N},
    [S_MIDICH] = {"MIDI Ch", 12, 0, 0},   [S_THEME] = {"Theme", NPALETTES - 1, 0, 0},
};
static const x0x_param_t MIX_P[MX_N] = {{"Level", 127, 100, 0}, {"Pan", 127, 64, 0}, {"Reverb", 127, 0, 0},
                                         {"Delay", 127, 0, 0}};
static const x0x_param_t PADSRC_P = {"Sound", 21, 0, 0};

typedef struct { const char *name; pref_t p[4]; } page_t;
#define SYN(i) {PK_SYN, 0, (i)}
#define MIXP(i) {PK_MIX, 0, (i)}
static const page_t SYN_PAGES[] = {
    {"OSCILLATORS", {SYN(SP_WAVE1), SYN(SP_WAVE2), SYN(SP_O2PITCH), SYN(SP_O2FINE)}},
    {"MIXER", {SYN(SP_MIX), SYN(SP_PW), SYN(SP_NOISE), SYN(SP_DRIFT)}},
    {"FILTER", {SYN(SP_CUTOFF), SYN(SP_RESO), SYN(SP_FENV), SYN(SP_FTYPE)}},
    {"FILTER ENVELOPE", {SYN(SP_FA), SYN(SP_FD), SYN(SP_FS), SYN(SP_FR)}},
    {"AMP ENVELOPE", {SYN(SP_AA), SYN(SP_AD), SYN(SP_AS), SYN(SP_AR)}},
    {"LFO", {SYN(SP_LRATE), SYN(SP_LPITCH), SYN(SP_LCUT), SYN(SP_LSHAPE)}},
    {"VOICE", {SYN(SP_MODE), SYN(SP_GLIDE), SYN(SP_VELF), SYN(SP_KEYT)}},
    {"OUTPUT", {SYN(SP_DRIVE), SYN(SP_VOLUME), SYN(SP_OCT), {PK_NONE, 0, 0}}},
    {"TRACK MIX", {MIXP(MX_LEVEL), MIXP(MX_PAN), MIXP(MX_REV), MIXP(MX_DLY)}},
};
#define N_SYN_PAGES ((int)(sizeof SYN_PAGES / sizeof SYN_PAGES[0]))
#define DRM(i) {PK_DRUM, 0, (i)}
static const page_t DRUM_PAGES[] = {
    {"PAD 1/3", {DRM(0), DRM(1), DRM(2), DRM(3)}},
    {"PAD 2/3", {DRM(4), DRM(5), DRM(6), DRM(7)}},
    {"PAD 3/3", {DRM(8), DRM(9), DRM(10), DRM(11)}},
    {"PAD SOUND", {{PK_PADSRC, 0, 0}, {PK_DRUM, 1, 0}, {PK_DRUM, 1, 1}, {PK_DRUM, 2, 0}}},
    {"TRACK MIX", {MIXP(MX_LEVEL), MIXP(MX_PAN), MIXP(MX_REV), MIXP(MX_DLY)}},
};
#define N_DRUM_PAGES ((int)(sizeof DRUM_PAGES / sizeof DRUM_PAGES[0]))
#define SETP(i) {PK_SET, 0, (i)}
#define FXP(i) {PK_FX, 0, (i)}
#define MSTP(i) {PK_MST, 0, (i)}
static const page_t SET_PAGES[] = {
    {"TEMPO", {SETP(S_BPM), SETP(S_SWING), SETP(S_LAUNCHQ), SETP(S_METRO)}},
    {"KEYS AND SCALE", {SETP(S_ROOT), SETP(S_SCALE), SETP(S_LAYOUT), SETP(S_VEL)}},
    {"RECORD AND MIDI", {SETP(S_RECQ), SETP(S_MIDIOUT), SETP(S_MIDICH), SETP(S_THEME)}},
    {"REVERB", {FXP(FX_RV_DECAY), FXP(FX_RV_TONE), FXP(FX_RV_HPF), FXP(FX_RV_LEVEL)}},
    {"DELAY", {FXP(FX_DL_TIME), FXP(FX_DL_FDBK), FXP(FX_DL_TONE), FXP(FX_DL_LEVEL)}},
    {"MASTER", {FXP(FX_DRIVE), MSTP(MST_COMP1), MSTP(MST_DJF), MSTP(MST_PUMP)}},
};
#define N_SET_PAGES ((int)(sizeof SET_PAGES / sizeof SET_PAGES[0]))

static int pad_eng(void) { return PAD_ENG(proj.snd.kit.pad_src[proj.set.pad]); }
static int pad_voice(void) { return PAD_VOICE(proj.snd.kit.pad_src[proj.set.pad]); }

/* a page's reference made concrete for the current track and pad */
static pref_t pref_resolve(pref_t r)
{
    int t = cur_track();
    if (r.kind == PK_SYN)
        r.a = (uint8_t)(t - 1);
    else if (r.kind == PK_MIX)
        r.a = (uint8_t)t;
    else if (r.kind == PK_DRUM) {
        if (r.a == 0)                           /* the selected pad's voice */
            r.a = (uint8_t)(pad_eng() << 4 | pad_voice());
        else                                    /* a kit pot: 1 = the 909's, 2 = the 808's */
            r.a = (uint8_t)((r.a - 1) << 4 | (DK_VOICES - 1));
        if (r.b >= eng_drum_nparams(r.a >> 4, r.a & 15))
            r.kind = PK_NONE;
    }
    return r;
}

static const x0x_param_t *pref_desc(pref_t r)
{
    switch (r.kind) {
    case PK_SYN: return synth_param(r.b);
    case PK_DRUM: return eng_drum_param(r.a >> 4, r.a & 15, r.b);
    case PK_PADSRC: return &PADSRC_P;
    case PK_MIX: return &MIX_P[r.b];
    case PK_FX: return eng_fx_param(r.b);
    case PK_MST: return eng_mst_param(r.b);
    case PK_SET: return &SET_P[r.b];
    default: return 0;
    }
}

static int set_get(int i)
{
    switch (i) {
    case S_BPM: return proj.set.bpm_x10;
    case S_SWING: return proj.set.swing;
    case S_LAUNCHQ: return proj.set.launch_q;
    case S_METRO: return proj.set.metro;
    case S_ROOT: return proj.set.root;
    case S_SCALE: return proj.set.scale;
    case S_LAYOUT: return proj.set.layout;
    case S_VEL: return proj.set.velocity - 1;
    case S_RECQ: return proj.set.rec_q;
    case S_MIDIOUT: return proj.set.clock_out & 3;
    case S_MIDICH: return proj.set.midi_ch;
    case S_THEME: return proj.set.theme;
    default: return 0;
    }
}

static int pref_get(pref_t r)
{
    switch (r.kind) {
    case PK_SYN: return proj.snd.patch[r.a].p[r.b];
    case PK_DRUM: return proj.snd.kit.pot[r.a >> 4][r.a & 15][r.b];
    case PK_PADSRC: return pad_eng() * 11 + pad_voice();
    case PK_MIX: return proj.snd.mix[r.a][r.b];
    case PK_FX: return proj.snd.fx[r.b];
    case PK_MST: return proj.snd.mst[r.b];
    case PK_SET: return set_get(r.b);
    default: return 0;
    }
}

static void set_set(int i, int v)
{
    switch (i) {
    case S_BPM: proj.set.bpm_x10 = (uint16_t)v; eng_bpm(v); break;
    case S_SWING: proj.set.swing = (uint8_t)v; eng_swing(v); break;
    case S_LAUNCHQ: proj.set.launch_q = (uint8_t)v; eng_launch_q(v); break;
    case S_METRO: proj.set.metro = (uint8_t)v; eng_metro(v); break;
    case S_ROOT: proj.set.root = (uint8_t)v; break;
    case S_SCALE: proj.set.scale = (uint8_t)v; break;
    case S_LAYOUT: proj.set.layout = (uint8_t)v; break;
    case S_VEL: proj.set.velocity = (uint8_t)(v + 1); break;
    case S_RECQ: proj.set.rec_q = (uint8_t)v; break;
    case S_MIDIOUT: proj.set.clock_out = (uint8_t)v; eng_clock_out(v); break;
    case S_MIDICH: proj.set.midi_ch = (uint8_t)v; eng_midi_ch(v); break;
    case S_THEME: proj.set.theme = (uint8_t)v; palette_set((uint32_t)v); u.force = 1; break;
    default: break;
    }
    mark_set();
}

static void pref_turn(pref_t r, int d)
{
    const x0x_param_t *p = pref_desc(r);
    int v, max, t = cur_track();
    if (!p || !d)
        return;
    if (r.kind == PK_SET && r.b == S_BPM) {
        v = proj.set.bpm_x10 + d * (shift() ? 1 : 10);
        set_set(S_BPM, v < 200 ? 200 : v > 3000 ? 3000 : v);
        return;
    }
    max = r.kind == PK_SET && r.b == S_THEME ? (int)NPALETTES - 1 : p->max;
    if (max == 127 && (d > 1 || d < -1))
        d *= 2;                                 /* a fast turn goes further */
    v = pref_get(r) + d;
    v = v < 0 ? 0 : v > max ? max : v;
    if (v == pref_get(r))
        return;
    if (r.kind == PK_SYN || r.kind == PK_DRUM || r.kind == PK_PADSRC || r.kind == PK_MIX) {
        if (plat_ms() - u.knob_ms > 1500u || u.knob_trk != t) {
            undo_begin();
            undo_sound(t);
        }
        u.knob_ms = plat_ms();
        u.knob_trk = t;
        if (r.kind != PK_MIX)
            proj.snd.edited[t] = 1;
    }
    switch (r.kind) {
    case PK_SYN: proj.snd.patch[r.a].p[r.b] = (uint8_t)v; eng_synth_set(r.a, r.b, v); mark_snd(); break;
    case PK_DRUM: proj.snd.kit.pot[r.a >> 4][r.a & 15][r.b] = (uint8_t)v; eng_drum_set(r.a >> 4, r.a & 15, r.b, v); mark_snd(); break;
    case PK_PADSRC:
        proj.snd.kit.pad_src[proj.set.pad] = PAD_SRC(v / 11, v % 11);
        eng_pad_src(proj.set.pad, proj.snd.kit.pad_src[proj.set.pad]);
        eng_note(ST_DRUM_TRACK, ST_PAD0 + proj.set.pad, 100);
        mark_snd();
        break;
    case PK_MIX: proj.snd.mix[r.a][r.b] = (uint8_t)v; eng_mix_set(r.a, r.b, v); mark_snd(); break;
    case PK_FX: proj.snd.fx[r.b] = (uint8_t)v; eng_fx_set(r.b, v); mark_snd(); break;
    case PK_MST: proj.snd.mst[r.b] = (uint8_t)v; eng_mst_set(r.b, v); mark_snd(); break;
    case PK_SET: set_set(r.b, v); break;
    default: break;
    }
}

static void pref_fmt(pref_t r, char *b)
{
    const x0x_param_t *p = pref_desc(r);
    int v = pref_get(r);
    b[0] = 0;
    if (!p)
        return;
    if (r.kind == PK_PADSRC) {
        str_cpy(b, PAD_SRC_N[v / 11][v % 11], 12);
        return;
    }
    if (r.kind == PK_SET) {
        switch (r.b) {
        case S_BPM: fmt_fix(b, v, 1); return;
        case S_SWING: fmt_int(b, v); str_cpy(b + str_len(b), "%", 2); return;
        case S_VEL: fmt_int(b, v + 1); return;
        case S_MIDICH: fmt_int(b, v + 1); str_cpy(b + str_len(b), "-", 2); fmt_int(b + str_len(b), v + 4); return;
        case S_THEME: str_cpy(b, PALETTES[v % NPALETTES].name, 8); return;
        default: break;
        }
    }
    if (r.kind == PK_MST && !p->names) {
        eng_mst_format(r.b, b);
        if (b[0])
            return;
    }
    if (p->names) {
        str_cpy(b, p->names[v > p->max ? p->max : v], 10);
        return;
    }
    if ((r.kind == PK_MIX && r.b == MX_PAN) || str_eq(p->name, "Pan")) {
        if (v == 64)
            str_cpy(b, "C", 2);
        else {
            b[0] = v < 64 ? 'L' : 'R';
            fmt_int(b + 1, v < 64 ? 64 - v : v - 64);
        }
        return;
    }
    if (r.kind == PK_SYN && (r.b == SP_O2PITCH || r.b == SP_O2FINE || r.b == SP_FENV)) {
        int c = r.b == SP_O2PITCH ? 24 : 64;
        if (v > c)
            b[0] = '+', fmt_int(b + 1, v - c);
        else
            fmt_int(b, v - c);
        return;
    }
    fmt_int(b, v);
}

static int note_pages(int t) { return is_drum(t) ? N_DRUM_PAGES : N_SYN_PAGES; }
static const page_t *page_of(int t, int i) { return is_drum(t) ? &DRUM_PAGES[i] : &SYN_PAGES[i]; }

/* the four references the knobs turn now */
static void knobs_now(pref_t r[4], const char **title)
{
    int k, t = cur_track();
    const page_t *pg;
    if (u.settings) {
        pg = &SET_PAGES[u.set_page % N_SET_PAGES];
    } else if (u.view == V_SESSION) {
        static const char *const SK[4] = {"VOLUME", "PAN", "REVERB SEND", "DELAY SEND"};
        for (k = 0; k < 4; k++) {
            r[k].kind = PK_MIX;
            r[k].a = (uint8_t)k;
            r[k].b = u.sess_knob;
        }
        *title = SK[u.sess_knob & 3];
        return;
    } else
        pg = page_of(t, u.page[t] % note_pages(t));
    for (k = 0; k < 4; k++)
        r[k] = pref_resolve(pg->p[k]);
    *title = pg->name;
}

/* --------------------------------------------------------- the keys --- */
static void play_key(int k, int down)
{
    int t, n;
    if (down) {
        t = cur_track();
        n = key_note(t, k);
        if (n < 0)
            return;
        u.held_on[k] = 1;
        u.held_note[k] = (uint8_t)n;
        u.held_trk[k] = (uint8_t)t;
        u.held_tick[k] = now_tick();
        u.held_ms[k] = plat_ms();
        eng_note(t, n, proj.set.velocity);
        if (is_drum(t) && proj.set.pad != n - ST_PAD0) {
            proj.set.pad = (uint8_t)(n - ST_PAD0);
            mark_set();
        }
        if (!is_drum(t)) {                      /* the chord a step tap will add */
            {
                int i, any = 0;
                for (i = 0; i < NKEYS; i++)
                    any |= i != k && u.held_on[i] && u.held_trk[i] == t;
                if (!any)
                    u.nchord = 0;
            }
            if (u.nchord < sizeof u.chord)
                u.chord[u.nchord++] = (uint8_t)n;
            u.chord_ms = plat_ms();
        }
        return;
    }
    if (!u.held_on[k])
        return;
    u.held_on[k] = 0;
    t = u.held_trk[k];
    n = u.held_note[k];
    eng_note(t, n, 0);
    {
        uint32_t t1 = now_tick();
        rec_note(t, n, proj.set.velocity, u.held_tick[k], t1);
        if (es.playing)
            cap_add(t, n, proj.set.velocity, u.held_tick[k], t1 - u.held_tick[k], 1);
        else
            cap_add(t, n, proj.set.velocity, u.held_ms[k], plat_ms() - u.held_ms[k], 0);
    }
}

static void session_key(int k, int down)
{
    int w = key_white[k], b = key_black[k], t = cur_track();
    if (!down)
        return;
    if (b >= 0 && b < 4) {
        if (held(B_FX)) {
            u.btn_used |= 1u << B_FX;
            if (shift())
                eng_solo(es.solo ^ (1u << b));
            else
                mute_toggle(b);
        } else
            track_select(b);
        return;
    }
    if (b >= 4 && b < 8) {
        mute_toggle(b - 4);
        return;
    }
    if (b == 8) {
        eng_stop_all();
        ui_say("STOP ALL CLIPS", 0);
        return;
    }
    if (b == 9) {
        eng_launch(t, -1);
        ui_say("STOP ", TRK_NAME[t]);
        return;
    }
    if (b == 10) {                              /* tap tempo */
        uint32_t now = plat_ms();
        if (u.taps && now - u.tap_ms[(u.taps - 1) % 4] > 2000u)
            u.taps = 0;
        u.tap_ms[u.taps % 4] = now;
        u.taps++;
        if (u.taps >= 2) {
            uint32_t m = u.taps < 4 ? u.taps : 4, first = u.tap_ms[(u.taps - m) % 4];
            uint32_t per = (now - first) / (m - 1);
            if (per > 150u && per < 2000u) {
                int bpm = (int)(600000u / per);
                set_set(S_BPM, bpm < 200 ? 200 : bpm > 3000 ? 3000 : bpm);
                say_num("TEMPO ", bpm / 10, 0);
            }
        }
        return;
    }
    if (w >= 0 && w < 8) {                      /* a clip of the selected track */
        int s = w;
        if (held(B_LFO)) {                      /* copy: source, then destination */
            u.btn_used |= 1u << B_LFO;
            if (u.copy_src < 0) {
                if (proj.clip[t][s].steps) {
                    u.copy_src = t * ST_SLOTS + s;
                    ui_say("COPY TO...", 0);
                }
            } else if (u.copy_src < 100) {
                undo_begin();
                clip_copy(u.copy_src / ST_SLOTS, u.copy_src % ST_SLOTS, t, s);
                u.copy_src = -1;
                ui_say("CLIP COPIED", 0);
            }
            return;
        }
        if (held(B_GLO)) {
            u.btn_used |= 1u << B_GLO;
            undo_begin();
            clip_delete(t, s);
            ui_say("CLIP DELETED", 0);
            return;
        }
        proj.set.slot[t] = (uint8_t)s;
        mark_set();
        if (!proj.clip[t][s].steps) {
            if (u.rec)
                rec_stop();
            ui_say("EMPTY SLOT: REC OR STEPS", 0);
            return;
        }
        if (es.play[t] == s && es.playing && es.queue[t] == -2)
            eng_launch(t, -1);                  /* the playing clip again: it stops */
        else
            eng_launch(t, s);
        return;
    }
    if (w >= 8) {                               /* a scene */
        int s = w - 8, k2;
        if (held(B_LFO)) {
            u.btn_used |= 1u << B_LFO;
            if (u.copy_src < 0)
                u.copy_src = 100 + s, ui_say("COPY SCENE TO...", 0);
            else if (u.copy_src >= 100) {
                undo_begin();
                for (k2 = 0; k2 < ST_TRACKS; k2++)
                    if (proj.clip[k2][u.copy_src - 100].steps)
                        clip_copy(k2, u.copy_src - 100, k2, s);
                u.copy_src = -1;
                ui_say("SCENE COPIED", 0);
            }
            return;
        }
        if (held(B_GLO)) {
            u.btn_used |= 1u << B_GLO;
            undo_begin();
            for (k2 = 0; k2 < ST_TRACKS; k2++)
                clip_delete(k2, s);
            ui_say("SCENE DELETED", 0);
            return;
        }
        for (k2 = 0; k2 < ST_TRACKS; k2++)
            proj.set.slot[k2] = (uint8_t)s;
        mark_set();
        eng_scene(s);
        say_num("SCENE ", s + 1, 0);
    }
}

static void steps_key(int k, int down)
{
    int w = key_white[k], b = key_black[k], step;
    if (b >= 0) {
        if (down && b < 4)
            track_select(b);
        return;
    }
    step = u.step_page * 16 + w;
    if (down) {
        if (shift() && is_drum(cur_track())) {  /* SEL + a step key: choose the pad */
            u.btn_used |= 1u << B_SEL;
            proj.set.pad = (uint8_t)w;
            mark_set();
            eng_note(ST_DRUM_TRACK, ST_PAD0 + w, proj.set.velocity);
            return;
        }
        if (held(B_ARP)) {
            u.btn_used |= 1u << B_ARP;
            loop_set(step + 1);
            return;
        }
        if (held(B_LFO)) {
            u.btn_used |= 1u << B_LFO;
            if (u.copy_src < 0) {
                u.copy_src = step;
                ui_say("COPY STEP TO...", 0);
            } else {
                step_copy(u.copy_src, step);
                u.copy_src = -1;
            }
            return;
        }
        if (held(B_GLO)) {
            u.btn_used |= 1u << B_GLO;
            step_clear(step);
            return;
        }
        if (u.held_step < 0) {
            u.held_step = step;
            u.step_edited = 0;
            u.step_dn_ms = plat_ms();
        }
        return;
    }
    if (u.held_step == step) {                  /* let go: a tap toggles, a hold that turned a knob edited */
        if (!u.step_edited)
            step_toggle(step);
        u.held_step = -1;
    }
}

static void keys_changed(uint32_t now, uint32_t was)
{
    uint32_t ch = now ^ was;
    int k;
    for (k = 0; k < NKEYS; k++) {
        int down;
        if (!(ch >> k & 1u))
            continue;
        down = (int)(now >> k & 1u);
        u.force = 1;
        if (!down && u.held_on[k]) {            /* a note let go wherever it started */
            play_key(k, 0);
            continue;
        }
        if (u.settings) {
            if (down && u.view == V_NOTE && !u.steps && track_keys_are_notes(cur_track(), k))
                play_key(k, 1);                 /* settings over the note view: the keys still play */
            continue;
        }
        if (u.view == V_SESSION)
            session_key(k, down);
        else if (u.steps)
            steps_key(k, down);
        else if (track_keys_are_notes(cur_track(), k))
            play_key(k, down);
        else if (down) {
            int b = key_black[k];
            if (b >= 0 && b < 4)
                track_select(b);
        }
    }
}

/* GLO + a pad in the play layer: that pad's notes out of the clip */
static void pad_clear(int pad)
{
    int t = ST_DRUM_TRACK, s = step_target_slot(t), i;
    st_clip_t *c = clip_at(t, s);
    uint32_t f;
    if (!c->steps)
        return;
    undo_begin();
    undo_clip(t, s);
    f = plat_lock();
    for (i = c->n - 1; i >= 0; i--)
        if (c->note[i].pitch == ST_PAD0 + pad)
            clip_remove(c, i);
    plat_unlock(f);
    mark_clip(t, s);
    ui_say("PAD CLEARED", 0);
}

/* ---------------------------------------------------------- buttons --- */
static void view_toggle(void)
{
    u.settings = 0;
    u.view = u.view == V_SESSION ? V_NOTE : V_SESSION;
    u.steps = 0;
    u.held_step = -1;
    proj.set.view = u.view;
    mark_set();
}

static void button_down(int b)
{
    int t = cur_track();
    u.force = 1;
    switch (b) {
    case B_PLAY:
        if (shift()) {
            u.btn_used |= 1u << B_SEL;
            eng_stop_all();
            ui_say("STOP ALL CLIPS", 0);
            break;
        }
        if (es.playing) {
            rec_stop();
            eng_play(0);
        } else
            eng_play(1);
        break;
    case B_REC:
        if (u.rec)
            rec_stop();
        else
            rec_start(t);
        break;
    case B_HOME:
        if (u.settings)
            u.settings = 0;
        else
            view_toggle();
        break;
    case B_SEQ:
        u.settings = 0;
        if (u.view != V_NOTE) {
            u.view = V_NOTE;
            u.steps = 1;
        } else
            u.steps = !u.steps;
        u.held_step = -1;
        u.copy_src = -1;
        {
            int s = step_target_slot(t), pages = (clip_at(t, s)->steps + 15) / 16;
            if (u.step_page >= pages && pages)
                u.step_page = 0;
        }
        break;
    case B_SAVE:
        if (shift()) {
            u.btn_used |= 1u << B_SEL;
            if (es.playing)
                ui_warn("STOP TO SAVE (IT SAVES ITSELF)", 0);
            else {
                while (project_save_step(1))
                    ;
                ui_say("SAVED", 0);
            }
        } else
            capture();
        break;
    case B_ENV:
        if (shift()) {
            u.btn_used |= 1u << B_SEL;
            ui_say(undo_pop(redo_s, &redo_n, undo_s, &undo_n) ? "REDO" : "NOTHING TO REDO", 0);
        } else
            ui_say(undo_pop(undo_s, &undo_n, redo_s, &redo_n) ? "UNDO" : "NOTHING TO UNDO", 0);
        break;
    case B_GLO:
        if (shift()) {
            u.btn_used |= 1u << B_SEL;
            u.btn_used |= 1u << B_GLO;
            u.settings = !u.settings;
        }
        break;
    case B_LFO:
    case B_ARP:
        u.copy_src = -1;
        break;
    case B_FX:
        break;                                  /* on release: a tap mutes */
    case B_EDIT:
        if (u.settings)
            u.set_page = (uint8_t)((u.set_page + 1) % N_SET_PAGES);
        else if (u.view == V_SESSION)
            u.sess_knob = (uint8_t)((u.sess_knob + 1) % 4);
        else
            u.page[t] = (uint8_t)((u.page[t] + 1) % note_pages(t));
        break;
    case B_OCTDN:
    case B_OCTUP: {
        int d = b == B_OCTUP ? 1 : -1;
        if (u.view != V_NOTE)
            break;
        if (held(B_ARP)) {
            u.btn_used |= 1u << B_ARP;
            loop_double(d);
            break;
        }
        if (u.steps) {
            int p = u.step_page + d;
            u.step_page = (uint8_t)(p < 0 ? 0 : p > 3 ? 3 : p);
            say_num("BAR ", u.step_page + 1, 0);
        } else if (!is_drum(t)) {
            int o = proj.set.octave[t] + d;
            proj.set.octave[t] = (int8_t)(o < -3 ? -3 : o > 3 ? 3 : o);
            mark_set();
            say_num("OCTAVE ", proj.set.octave[t], 0);
        }
        break;
    }
    default: break;
    }
}

static void button_up(int b, uint32_t held_ms)
{
    int t = cur_track();
    (void)held_ms;
    if (u.btn_used >> b & 1u) {
        u.btn_used &= ~(1u << b);
        if (b == B_LFO || b == B_ARP || b == B_GLO)
            u.copy_src = -1;
        return;
    }
    switch (b) {
    case B_FX:
        if (shift()) {
            u.btn_used |= 1u << B_SEL;
            eng_solo(es.solo ^ (1u << t));
            ui_say((es.solo >> t & 1u) ? "UNSOLO " : "SOLO ", TRK_NAME[t]);
        } else
            mute_toggle(t);
        break;
    case B_LFO:
    case B_GLO:
    case B_ARP:
        u.copy_src = -1;
        break;
    default: break;
    }
    u.force = 1;
}

/* the buttons that are modifiers: a key or button pressed while one is held uses it */
static void poll_input(void)
{
    uint32_t b = plat_buttons(), k = plat_keys(), ch = b ^ u.btn, i;
    for (i = 0; i < NB; i++) {
        if (!(ch >> i & 1u))
            continue;
        if (b >> i & 1u) {
            u.btn_dn_ms[i] = plat_ms();
            if (i != B_SEL && i != B_LFO && i != B_GLO && i != B_ARP && i != B_FX) {
                uint32_t m;
                for (m = 0; m < NB; m++)        /* a modifier held: it was used */
                    if ((u.btn >> m & 1u) && (m == B_SEL || m == B_LFO || m == B_GLO || m == B_ARP || m == B_FX))
                        u.btn_used |= (m == B_SEL) ? 0u : 1u << m;
            }
            u.btn |= 1u << i;
            button_down((int)i);
        } else {
            u.btn &= ~(1u << i);
            button_up((int)i, plat_ms() - u.btn_dn_ms[i]);
        }
    }
    if (k != u.keys) {
        uint32_t was = u.keys;
        u.keys = k;
        if (held(B_GLO) && u.view == V_NOTE && !u.steps && is_drum(cur_track())) {   /* GLO + pad: clear it */
            uint32_t dn = k & ~was, kk;
            for (kk = 0; kk < NKEYS; kk++)
                if ((dn >> kk & 1u) && key_white[kk] >= 0) {
                    u.btn_used |= 1u << B_GLO;
                    pad_clear(key_white[kk]);
                    was |= 1u << kk;            /* (taken: not played) */
                }
        }
        keys_changed(k, was);
    }
    {   /* the encoders */
        int d, kk, t = cur_track();
        if ((d = plat_enc(EN_ALGO)) != 0) {
            int nt = t + d;
            track_select(nt < 0 ? 0 : nt >= ST_TRACKS ? ST_TRACKS - 1 : nt);
            u.force = 1;
        }
        if ((d = plat_enc(EN_SELECT)) != 0) {
            if (u.settings) {
                int p = u.set_page + (d > 0 ? 1 : -1);
                u.set_page = (uint8_t)(p < 0 ? 0 : p >= N_SET_PAGES ? N_SET_PAGES - 1 : p);
            } else if (u.view == V_SESSION) {
                int p = u.sess_knob + (d > 0 ? 1 : -1);
                u.sess_knob = (uint8_t)(p < 0 ? 0 : p > 3 ? 3 : p);
            } else {
                int p = u.page[t] + (d > 0 ? 1 : -1), n = note_pages(t);
                u.page[t] = (uint8_t)(p < 0 ? 0 : p >= n ? n - 1 : p);
            }
            u.force = 1;
        }
        if ((d = plat_enc(EN_PRESET)) != 0) {
            undo_begin();
            undo_sound(t);
            st_preset_load(t, proj.snd.preset[t] + d);
            mark_snd();
            ui_say(st_preset_name(t, proj.snd.preset[t]), 0);
            if (is_drum(t))
                eng_note(t, ST_PAD0, proj.set.velocity);
            u.force = 1;
        }
        for (kk = 0; kk < 4; kk++) {
            if ((d = plat_enc(EN_K1 + kk)) == 0)
                continue;
            u.force = 1;
            if (u.view == V_NOTE && u.steps && u.held_step >= 0 && !u.settings) {
                step_edit(u.held_step, kk, d);
                continue;
            }
            {
                pref_t r[4];
                const char *title;
                knobs_now(r, &title);
                pref_turn(r[kk], d);
            }
        }
    }
    {   /* MIDI in: shown, recorded and captured like the keys */
        uint32_t ev;
        static uint32_t mstart[ST_TRACKS][128];
        while (eng_midi_take(&ev)) {
            int t = (int)(ev >> 16 & 3u), n = (int)(ev >> 8 & 127u), v = (int)(ev & 127u);
            if (v) {
                mstart[t][n] = es.playing ? now_tick() : plat_ms();
            } else {
                uint32_t t0 = mstart[t][n];
                if (es.playing) {
                    rec_note(t, n, 100, t0, now_tick());
                    cap_add(t, n, 100, t0, now_tick() - t0, 1);
                } else
                    cap_add(t, n, 100, t0, plat_ms() - t0, 0);
            }
            u.force = 1;
        }
    }
    if (u.was_playing && !es.playing && u.rec)
        rec_stop();                             /* the transport stopped under it */
    u.was_playing = es.playing;
}

/* ---------------------------------------------------------- drawing --- */
static void pass_begin(int y0, int h, uint16_t bg)
{
    cv_begin(240, (uint32_t)h, bg);
    cv_oy = -y0;
    cv_y0 = 0;
    cv_y1 = h;
}
static void text_c(int x, int y, int w, const felucca_font_t *f, const char *s, uint16_t c)
{
    cv_text(x + (w - text_w(f, s)) / 2, y, f, s, c);
}
static void text_r(int x, int y, const felucca_font_t *f, const char *s, uint16_t c)
{
    cv_text(x - text_w(f, s), y, f, s, c);
}
static void frame_rect(int x, int y, int w, int h, uint16_t c)
{
    cv_rect(x, y, w, 1, c);
    cv_rect(x, y + h - 1, w, 1, c);
    cv_rect(x, y, 1, h, c);
    cv_rect(x + w - 1, y, 1, h, c);
}
static int blink(uint32_t period) { return (plat_ms() / period) & 1u; }

static void draw_header(void)
{
    int t = cur_track();
    char b[16];
    cv_rect(0, 0, 240, TOP, C_BLACK);
    if (u.settings)
        cv_text(6, 3, &FONT_B, "SETTINGS", C_HI);
    else if (u.view == V_SESSION)
        cv_text(6, 3, &FONT_B, "SESSION", C_HI);
    else {
        const char *pn = st_preset_name(t, proj.snd.preset[t]);
        int x;
        cv_rect(4, 4, 14, 14, TRK_COL[t]);
        b[0] = (char)('1' + t);
        b[1] = 0;
        text_c(4, 3, 14, &FONT_B, b, C_BLACK);
        x = cv_text(23, 3, &FONT_B, pn, C_WHITE);
        if (proj.snd.edited[t])
            cv_text(x + 1, 3, &FONT_B, "*", C_GRAY);
    }
    {   /* the transport, right */
        int x = 236;
        fmt_fix(b, proj.set.bpm_x10, 1);
        text_r(x, 4, &FONT_XS, b, C_GRAY);
        x -= text_w(&FONT_XS, b) + 6;
        if (es.playing) {
            uint32_t tk = es.tick;
            b[0] = (char)('1' + (tk / (4u * ST_TPB)) % 9u);
            b[1] = '.';
            b[2] = (char)('1' + (tk / ST_TPB) % 4u);
            b[3] = 0;
            text_r(x, 4, &FONT_XS, b, C_HI);
            x -= text_w(&FONT_XS, b) + 5;
            {
                int i;                          /* the play triangle */
                for (i = 0; i < 6; i++)
                    cv_rect(x - 9 + i, 6 + i, 1, 11 - 2 * i, u.rec ? C_REC : C_HI);
            }
        } else
            cv_rect(x - 9, 7, 8, 8, C_DIM);
        if (u.rec)
            cv_rect(x - 22, 7, 8, 8, C_REC);
    }
    cv_rect(0, TOP - 1, 240, 1, C_LINE);
}

static void draw_knobs(int y, const pref_t r[4], const char *title, int held_step)
{
    int k;
    for (k = 0; k < 4; k++) {
        int x = k * 60, v = 0, max = 127;
        char val[16], nm[12];
        const x0x_param_t *p = 0;
        val[0] = nm[0] = 0;
        if (held_step >= 0) {
            static const char *const SN[4] = {"PITCH", "VELOC", "LENGTH", "NUDGE"};
            int t = cur_track(), s = step_target_slot(t), i;
            const st_clip_t *c = clip_at(t, s);
            str_cpy(nm, SN[k], sizeof nm);
            for (i = 0; i < c->n; i++)
                if (note_in_step(&c->note[i], held_step, t)) {
                    const st_note_t *n = &c->note[i];
                    if (k == 0) {
                        if (is_drum(t))
                            str_cpy(val, "-", 2);
                        else {
                            str_cpy(val, st_note_name[n->pitch % 12], 4);
                            fmt_int(val + str_len(val), n->pitch / 12 - 1);
                        }
                        v = n->pitch, max = 127;
                    } else if (k == 1)
                        fmt_int(val, n->vel & 0x7F), v = n->vel & 0x7F;
                    else if (k == 2)
                        fmt_fix(val, n->len * 100 / ST_TPS, 2), v = n->len, max = clip_len(c);
                    else
                        fmt_int(val, n->t % ST_TPS), v = n->t % ST_TPS, max = ST_TPS - 1;
                    break;
                }
            if (!val[0])
                str_cpy(val, "-", 2);
        } else {
            p = pref_desc(r[k]);
            if (!p || r[k].kind == PK_NONE)
                continue;
            str_cpy(nm, p->name, sizeof nm);
            pref_fmt(r[k], val);
            v = pref_get(r[k]);
            max = p->max ? p->max : 1;
            if (r[k].kind == PK_SET && r[k].b == S_BPM)
                v -= 200, max = 2800;
            if (r[k].kind == PK_SET && r[k].b == S_THEME)
                max = NPALETTES - 1;
        }
        if (u.view == V_SESSION && !u.settings) {
            nm[0] = (char)('1' + k), nm[1] = 0;
        }
        text_c(x, y, 60, &FONT_XS, nm, C_GRAY);
        text_c(x, y + 17, 60, &FONT_B, val, held_step >= 0 ? C_WHITE : C_HI);
        cv_rect(x + 8, y + 38, 44, 4, C_LINE);
        if (max > 0) {
            int w = (int)((int32_t)44 * (v < 0 ? 0 : v) / max);
            uint16_t col = u.view == V_SESSION && !u.settings ? TRK_COL[k] : C_HI;
            cv_rect(x + 8, y + 38, w > 44 ? 44 : w, 4, col);
        }
    }
    (void)title;
}

static void draw_session(void)
{
    int t, s, x0 = 30, cw = 24, gap = 2, rh = 28, y0 = TOP + 6;
    for (t = 0; t < ST_TRACKS; t++) {
        int y = y0 + t * (rh + 4);
        char b[2] = {(char)('1' + t), 0};
        uint16_t tc = TRK_COL[t];
        int muted = (es.solo ? !(es.solo >> t & 1u) : (es.mute >> t & 1u));
        cv_rect(2, y, 24, rh, t == cur_track() ? tc : dim_col(tc, 1, 3));
        text_c(2, y + 6, 24, &FONT_B, b, t == cur_track() ? C_BLACK : C_WHITE);
        if (muted)
            cv_rect(4, y + rh - 5, 20, 3, C_BLACK);
        for (s = 0; s < ST_SLOTS; s++) {
            int x = x0 + s * (cw + gap);
            const st_clip_t *c = &proj.clip[t][s];
            int playing = es.play[t] == s && es.playing, queued = es.queue[t] == s;
            int stopping = es.play[t] == s && es.queue[t] == -1;
            if (!c->steps)
                frame_rect(x, y, cw, rh, C_LINE);
            else {
                uint16_t col = u.rec && u.rec_trk == t && u.rec_slot == s ? C_REC : tc;
                cv_rect(x, y, cw, rh, playing ? col : dim_col(col, 2, 5));
                if (playing) {
                    int L = c->steps * ST_TPS, p = L ? (int)es.pos[t] * (cw - 4) / L : 0;
                    cv_rect(x + 2, y + rh - 5, cw - 4, 3, dim_col(col, 1, 3));
                    cv_rect(x + 2, y + rh - 5, p, 3, C_WHITE);
                }
                if (muted)
                    cv_rect(x + 3, y + 3, cw - 6, 2, C_BLACK);
            }
            if ((queued || stopping) && blink(120))
                frame_rect(x - 1, y - 1, cw + 2, rh + 2, C_WHITE);
            if (t == cur_track() && s == proj.set.slot[t]) {
                frame_rect(x - 2, y - 2, cw + 4, rh + 4, C_WHITE);
            }
        }
    }
    {   /* the scene keys under the grid */
        int y = y0 + 4 * (rh + 4) + 2;
        for (s = 0; s < ST_SLOTS; s++) {
            char b[2] = {(char)('1' + s), 0};
            text_c(x0 + s * (cw + gap), y, cw, &FONT_T, b, C_DIM);
        }
    }
}

static void draw_clip(int y0, int h)
{
    int t = cur_track(), s = step_target_slot(t), i, page = u.steps ? u.step_page : -1;
    const st_clip_t *c = clip_at(t, s);
    int L = clip_len(c), from, to, lo = 127, hi = 0, rows;
    char b[24];
    uint16_t tc = TRK_COL[t];
    if (!c->steps) {
        text_c(0, y0 + h / 2 - 16, 240, &FONT_S, "EMPTY CLIP", C_DIM);
        text_c(0, y0 + h / 2 + 2, 240, &FONT_XS, u.steps ? "TAP A STEP TO ADD A NOTE" : "REC TO RECORD, SEQ FOR STEPS",
               C_DIM);
        return;
    }
    if (page < 0) {                             /* the whole clip */
        from = 0;
        to = L;
    } else {
        from = page * 16 * ST_TPS;
        to = from + 16 * ST_TPS;
    }
    if (is_drum(t)) {
        lo = ST_PAD0;
        hi = ST_PAD0 + ST_PADS - 1;
    } else {
        for (i = 0; i < c->n; i++) {
            if (c->note[i].pitch < lo)
                lo = c->note[i].pitch;
            if (c->note[i].pitch > hi)
                hi = c->note[i].pitch;
        }
        if (hi < lo)
            lo = hi = 60;
        while (hi - lo < 11)
            hi++, lo -= (hi - lo < 11);
    }
    rows = hi - lo + 1;
    {
        int stepw_x10 = 2400 * ST_TPS / (to - from), k;   /* pixels x10 per step */
        for (k = 0; k * ST_TPS < to - from; k++) {        /* step columns: beats brighter */
            int sx = k * stepw_x10 / 10, abs = from / ST_TPS + k;
            uint16_t col = abs >= c->steps ? C_BLACK : (abs / 4) % 2 ? RGB(18, 18, 22) : RGB(28, 28, 34);
            cv_rect(sx, y0, (k + 1) * stepw_x10 / 10 - sx, h, col);
            if (abs % 16 == 0)
                cv_rect(sx, y0, 1, h, C_LINE);
        }
        if (u.steps && u.held_step >= 0 && u.held_step / 16 == page) {
            int sx = (u.held_step % 16) * stepw_x10 / 10;
            cv_rect(sx, y0, stepw_x10 / 10, h, RGB(60, 60, 70));
        }
        if (is_drum(t)) {                       /* the selected pad's row */
            int ry = y0 + h - (proj.set.pad + 1) * h / rows;
            cv_rect(0, ry, 240, h / rows, RGB(40, 30, 26));
        }
        for (i = 0; i < c->n; i++) {
            const st_note_t *n = &c->note[i];
            int x, w, y, rh;
            if ((int)n->t < from || (int)n->t >= to)
                continue;
            x = ((int)n->t - from) * 240 / (to - from);
            w = (int)n->len * 240 / (to - from);
            if (w < 2)
                w = 2;
            if (x + w > 240)
                w = 240 - x;
            rh = h / rows;
            if (rh < 2)
                rh = 2;
            y = y0 + h - (n->pitch - lo + 1) * h / rows;
            cv_rect(x, y, w, rh > 3 ? rh - 1 : rh, is_drum(t) && n->pitch - ST_PAD0 != proj.set.pad ? dim_col(tc, 3, 5) : tc);
        }
        if (es.playing && es.play[t] == s) {    /* the playhead */
            int p = es.pos[t];
            if (p >= from && p < to)
                cv_rect((p - from) * 240 / (to - from), y0, 1, h, C_WHITE);
        }
    }
    {   /* the loop's bars, top right */
        int bars = (c->steps + 15) / 16, k;
        for (k = 0; k < bars; k++)
            cv_rect(240 - (bars - k) * 12, y0 + 2, 10, 4, k == page ? C_WHITE : C_DIM);
        if (page >= 0 && page >= bars)
            cv_rect(240 - 12, y0 + 2, 10, 4, C_REC);
    }
    if (!is_drum(t)) {                          /* the lowest note's name, bottom left */
        str_cpy(b, st_note_name[lo % 12], 4);
        fmt_int(b + str_len(b), lo / 12 - 1);
        cv_text(2, y0 + h - 13, &FONT_T, b, C_GRAY);
    }
}

static void draw_note(void)
{
    pref_t r[4];
    const char *title;
    int t = cur_track(), np = note_pages(t), k;
    char b[32];
    knobs_now(r, &title);
    draw_clip(TOP + 4, 104);
    draw_knobs(TOP + 114, r, title, u.steps ? u.held_step : -1);
    cv_rect(0, 200, 240, 1, C_LINE);
    {   /* the footer: page name and dots, then where the keys are */
        cv_text(6, 205, &FONT_XS, u.held_step >= 0 ? "STEP" : title, C_WHITE);
        if (u.held_step < 0)
            for (k = 0; k < np; k++)
                cv_rect(6 + k * 8, 224, 5, 5, k == u.page[t] ? C_HI : C_DIM);
        if (u.steps) {
            cv_rect(150, 204, 86, 17, TRK_COL[t]);
            str_cpy(b, "STEPS  BAR ", sizeof b);
            fmt_int(b + str_len(b), u.step_page + 1);
            text_c(150, 205, 86, &FONT_XS, b, C_BLACK);
        }
        if (is_drum(t)) {
            int src = proj.snd.kit.pad_src[proj.set.pad];
            str_cpy(b, "PAD ", sizeof b);
            fmt_int(b + 4, proj.set.pad + 1);
            str_cpy(b + str_len(b), "  ", 3);
            str_cpy(b + str_len(b), PAD_SRC_N[PAD_ENG(src)][PAD_VOICE(src)], 8);
        } else {
            int o = proj.set.octave[t];
            str_cpy(b, "OCT ", sizeof b);
            if (o > 0)
                str_cpy(b + 4, "+", 2);
            fmt_int(b + str_len(b), o);
            str_cpy(b + str_len(b), "  ", 3);
            str_cpy(b + str_len(b), st_note_name[proj.set.root], 3);
            str_cpy(b + str_len(b), " ", 2);
            str_cpy(b + str_len(b), st_scale_name[proj.set.scale], 10);
        }
        text_r(236, u.steps ? 224 : 214, &FONT_T, b, C_GRAY);
    }
}

static void draw_settings(void)
{
    pref_t r[4];
    const char *title;
    int k;
    knobs_now(r, &title);
    text_c(0, TOP + 20, 240, &FONT_M, title, C_HI);
    for (k = 0; k < N_SET_PAGES; k++)
        cv_rect(120 - N_SET_PAGES * 5 + k * 10, TOP + 52, 6, 6, k == u.set_page ? C_HI : C_DIM);
    draw_knobs(TOP + 80, r, title, -1);
    text_c(0, 196, 240, &FONT_T, "SELECT OR EDIT: PAGE    SEL+GLO: CLOSE", C_DIM);
    text_c(0, 212, 240, &FONT_T, "STRIDE " ST_VERSION, C_DIM);
}

static void draw_meters(int y)              /* the session's four knob values and the tracks' levels */
{
    pref_t r[4];
    const char *title;
    int k;
    knobs_now(r, &title);
    cv_rect(0, y - 4, 240, 1, C_LINE);
    cv_text(6, y, &FONT_XS, title, C_WHITE);
    draw_knobs(y + 16, r, title, -1);
    for (k = 0; k < ST_TRACKS; k++) {
        int w = es.peak[k] * 44 / 32767;
        cv_rect(k * 60 + 8, y + 61, w > 44 ? 44 : w, 3, TRK_COL[k]);
    }
}

static void draw_popup(void)
{
    int w, x, y = TOP + 70;
    if (!u.say[0] || (int32_t)(plat_ms() - u.say_until) > 0)
        return;
    w = text_w(&FONT_B, u.say) + 24;
    if (w > 236)
        w = 236;
    x = (240 - w) / 2;
    cv_rect(x, y, w, 30, u.say_warn ? RGB(110, 24, 20) : RGB(36, 36, 44));
    frame_rect(x, y, w, 30, u.say_warn ? C_REC : C_HI);
    text_c(x, y + 7, w, &FONT_B, u.say, C_WHITE);
}

static void draw_main(void)
{
    if (u.settings)
        draw_settings();
    else if (u.view == V_SESSION) {
        draw_session();
        draw_meters(172);
    } else
        draw_note();
    draw_popup();
}

static uint32_t cv_hash(void)
{
    uint32_t i, h = 2166136261u, n = cv_w * cv_h;
    for (i = 0; i < n; i++)
        h = (h ^ cv_px[i]) * 16777619u;
    return h;
}

static void draw(void)
{
    uint32_t h;
    pass_begin(0, TOP, C_BLACK);
    draw_header();
    h = cv_hash();
    if (h != u.hash[0] || u.force) {
        cv_blit(0, 0);
        u.hash[0] = h;
    }
    {
        int p;
        for (p = 0; p < 2; p++) {
            int y0 = TOP + p * PASS_H, hh = p ? MAIN_H - PASS_H : PASS_H;
            pass_begin(y0, hh, C_BLACK);
            draw_main();
            h = cv_hash();
            if (h != u.hash[1 + p] || u.force) {
                cv_blit(0, (uint32_t)y0);
                u.hash[1 + p] = h;
            }
        }
    }
    u.force = 0;
}

/* -------------------------------------------------------------- LEDs --- */
static void leds(void)
{
    uint32_t b = 0, k = 0, dim = 0;
    int t = cur_track(), i;
    if (es.playing)
        b |= 1u << B_PLAY;
    if (u.rec)
        b |= 1u << B_REC;
    if (u.view == V_SESSION && !u.settings)
        b |= 1u << B_HOME;
    if (u.steps && u.view == V_NOTE)
        b |= 1u << B_SEQ;
    if (u.settings)
        b |= 1u << B_GLO;
    if (es.mute >> t & 1u)
        b |= 1u << B_FX;
    b |= u.btn & ((1u << B_SEL) | (1u << B_LFO) | (1u << B_GLO) | (1u << B_ARP));
    if (u.view == V_SESSION) {
        for (i = 0; i < 4; i++) {
            if (i == t)
                k |= 1u << BLACK_K[i];
            else
                dim |= 1u << BLACK_K[i];
            if (!(es.mute >> i & 1u))
                k |= 1u << BLACK_K[4 + i];
        }
        for (i = 0; i < ST_SLOTS; i++) {
            const st_clip_t *c = &proj.clip[t][i];
            int playing = es.play[t] == i && es.playing, queued = es.queue[t] == i;
            if (c->steps) {
                if ((playing && blink(250)) || (queued && blink(80)) || (!playing && !queued))
                    k |= 1u << WHITE_K[i];
                else
                    dim |= 1u << WHITE_K[i];
            }
            {
                int s2, any = 0;
                for (s2 = 0; s2 < ST_TRACKS; s2++)
                    any |= proj.clip[s2][i].steps != 0;
                if (any)
                    dim |= 1u << WHITE_K[8 + i];
            }
        }
    } else if (u.steps) {
        int s = step_target_slot(t), ph = -1;
        const st_clip_t *c = clip_at(t, s);
        if (es.playing && es.play[t] == s)
            ph = es.pos[t] / ST_TPS;
        for (i = 0; i < 16; i++) {
            int step = u.step_page * 16 + i, on = c->steps && step_count(c, step, t) > 0;
            if (step == ph)
                on = !on;
            if (on)
                k |= 1u << WHITE_K[i];
            else if (step < c->steps)
                dim |= 1u << WHITE_K[i];
        }
        k |= 1u << BLACK_K[t];
    } else if (is_drum(t)) {
        for (i = 0; i < ST_PADS; i++) {
            if (i == proj.set.pad || es.hit[i] > 160)
                k |= 1u << WHITE_K[i];
            else
                dim |= 1u << WHITE_K[i];
        }
        k |= 1u << BLACK_K[t];
    } else {
        for (i = 0; i < NKEYS; i++) {
            int n = key_note(t, i);
            if (n < 0)
                continue;
            if ((n - proj.set.root + 1200) % 12 == 0)
                k |= 1u << i;
            else if (scale_has(n))
                dim |= 1u << i;
        }
        if (proj.set.layout == LAY_INKEY)
            k |= 1u << BLACK_K[t];
    }
    for (i = 0; i < NKEYS; i++)                 /* what is held lights */
        if (u.held_on[i])
            k |= 1u << i;
    plat_glow(1);
    plat_play_red(u.rec);
    plat_keys_dim(dim & ~k);
    plat_leds(b, k);
}

/* -------------------------------------------------------- the frames --- */
void ui_input_only(void) { poll_input(); }

void ui_frame(void)
{
    static uint32_t last_hit_ms;
    uint32_t now = plat_ms();
    poll_input();
    if (now - last_hit_ms >= 16u) {             /* meters and pad flashes fall */
        int i;
        last_hit_ms = now;
        for (i = 0; i < ST_PADS; i++)
            es.hit[i] = es.hit[i] > 24 ? (uint8_t)(es.hit[i] - 24) : 0;
        for (i = 0; i < ST_TRACKS; i++)
            es.peak[i] = (uint16_t)(es.peak[i] - es.peak[i] / 8);
    }
    if (now - u.last_draw >= 33u || u.force) {
        u.last_draw = now;
        draw();
    }
    leds();
    project_save_step(0);
}

void ui_init(void)
{
    int k, w = 0, b = 0;
    for (k = 0; k < NKEYS; k++) {
        key_white[k] = key_black[k] = -1;
        if (w < 16 && WHITE_K[w] == k)
            key_white[k] = (int8_t)w++;
        else if (b < 11 && BLACK_K[b] == k)
            key_black[k] = (int8_t)b++;
    }
    u.view = proj.set.view == V_NOTE ? V_NOTE : V_SESSION;
    u.held_step = -1;
    u.copy_src = -1;
    u.knob_trk = -1;
    u.btn = plat_buttons();
    u.keys = plat_keys();
    u.force = 1;
    palette_set(proj.set.theme);
    for (k = 0; k < 3; k++)
        u.hash[k] = 0;
    for (k = 0; k < ST_TRACKS; k++)
        if (proj.clip[k][proj.set.slot[k]].steps)
            eng_launch_now(k, proj.set.slot[k], 0);   /* the clips last chosen, ready for PLAY */
    draw();
}
