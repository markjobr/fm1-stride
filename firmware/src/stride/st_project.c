/* SPDX-License-Identifier: GPL-3.0-only */
/* Stride's project: defaults, presets, scales, and saving to flash. Part of the unity build
 * (stride.c), after plat.h; st_ui.c follows it.
 *
 * Flash objects (plat.h OBJ_*): the settings, the sound, the panel calibration (Felucca's, kept),
 * and one object per clip, so a save writes only what changed and a power cut costs at most the
 * clip being written (storage.c keeps the copy before it). Saves run from the main loop when the
 * transport is stopped: an erase holds the interrupts off, and the audio with them. */
#include "st_model.h"
#include "st_engine.h"
#include "st_synth.h"
#include "../dsp/drum909.h"
#include "../dsp/drum808.h"

st_project_t proj X0X_POOL;

#define D(x) (1u << (x))
const uint16_t st_scale_mask[ST_NSCALES] = {
    D(0) | D(2) | D(4) | D(5) | D(7) | D(9) | D(11),          /* major */
    D(0) | D(2) | D(3) | D(5) | D(7) | D(8) | D(10),          /* minor */
    D(0) | D(2) | D(3) | D(5) | D(7) | D(9) | D(10),          /* dorian */
    D(0) | D(1) | D(3) | D(5) | D(7) | D(8) | D(10),          /* phrygian */
    D(0) | D(2) | D(4) | D(6) | D(7) | D(9) | D(11),          /* lydian */
    D(0) | D(2) | D(4) | D(5) | D(7) | D(9) | D(10),          /* mixolydian */
    D(0) | D(1) | D(3) | D(5) | D(6) | D(8) | D(10),          /* locrian */
    D(0) | D(2) | D(3) | D(5) | D(7) | D(8) | D(11),          /* harmonic minor */
    D(0) | D(2) | D(3) | D(5) | D(7) | D(9) | D(11),          /* melodic minor */
    D(0) | D(2) | D(4) | D(7) | D(9),                         /* major pentatonic */
    D(0) | D(3) | D(5) | D(7) | D(10),                        /* minor pentatonic */
    D(0) | D(3) | D(5) | D(6) | D(7) | D(10),                 /* blues */
    0xFFFu,                                                   /* chromatic */
};
#undef D
const char *const st_scale_name[ST_NSCALES] = {"MAJOR", "MINOR", "DORIAN", "PHRYGIAN", "LYDIAN", "MIXOLYD",
                                               "LOCRIAN", "HARM MIN", "MEL MIN", "MAJ PENT", "MIN PENT", "BLUES",
                                               "CHROMATIC"};
const char *const st_note_name[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};

/* ----------------------------------------------------------- presets --- */
/* a synth preset: its name and every pot (st_synth.h SP_* order) */
typedef struct {
    const char *name;
    uint8_t p[SY_NP];
} st_preset_t;
/*  W1 W2 P2 Fn  Mx PW Nz Dr  Cut Res Env Typ  FA FD FS FR  AA AD AS AR  LR LP LC LS  Md Gl VF KT  Dv Vo Oc - */
static const st_preset_t SYNTH_PRESETS[] = {
    {"Warm Pad", {0, 0, 24, 72, 64, 0, 0, 60, 70, 20, 72, 1, 90, 100, 80, 95, 92, 100, 110, 100, 40, 0, 10, 0, 0, 0, 30, 64, 0, 92, 2, 0}},
    {"Sub Bass", {3, 1, 12, 64, 30, 0, 0, 10, 50, 10, 80, 1, 0, 50, 20, 40, 0, 70, 110, 30, 70, 0, 0, 0, 1, 0, 30, 40, 20, 104, 1, 0}},
    {"Acid Line", {0, 0, 24, 64, 0, 0, 0, 0, 45, 100, 105, 1, 0, 58, 0, 40, 0, 70, 90, 30, 70, 0, 0, 0, 2, 40, 70, 64, 60, 92, 1, 0}},
    {"Pluck", {0, 1, 36, 64, 30, 0, 0, 20, 50, 40, 110, 0, 0, 55, 0, 50, 0, 62, 0, 55, 70, 0, 0, 0, 0, 0, 60, 64, 0, 100, 2, 0}},
    {"Brass", {0, 0, 24, 74, 50, 0, 0, 40, 60, 15, 92, 1, 52, 72, 60, 60, 30, 80, 100, 50, 70, 0, 0, 0, 0, 0, 40, 64, 10, 92, 2, 0}},
    {"Soft Keys", {2, 3, 36, 64, 40, 0, 0, 20, 75, 10, 80, 0, 0, 70, 30, 60, 0, 84, 40, 64, 70, 0, 0, 0, 0, 0, 50, 64, 0, 104, 2, 0}},
    {"Lead", {1, 0, 24, 76, 50, 30, 0, 20, 82, 35, 80, 1, 0, 64, 60, 50, 0, 70, 115, 50, 82, 18, 0, 0, 2, 30, 30, 64, 20, 90, 2, 0}},
    {"Strings", {0, 0, 24, 78, 64, 0, 0, 80, 88, 5, 64, 0, 0, 70, 100, 80, 85, 90, 115, 92, 60, 6, 0, 0, 0, 0, 20, 64, 0, 88, 2, 0}},
    {"Glass Bell", {3, 3, 43, 64, 45, 0, 0, 10, 120, 0, 64, 0, 0, 70, 100, 80, 0, 96, 0, 90, 70, 0, 0, 0, 0, 0, 0, 64, 0, 100, 2, 0}},
    {"Chord Stab", {0, 1, 31, 64, 50, 0, 0, 30, 64, 50, 98, 1, 0, 62, 10, 50, 0, 70, 0, 52, 70, 0, 0, 0, 0, 0, 50, 64, 15, 92, 2, 0}},
    {"Wobble", {0, 1, 12, 64, 50, 0, 0, 10, 40, 70, 64, 1, 0, 60, 60, 50, 0, 70, 115, 40, 70, 0, 80, 1, 1, 0, 0, 64, 50, 92, 1, 0}},
    {"Noise Sweep", {0, 0, 24, 64, 0, 0, 100, 0, 50, 90, 110, 2, 100, 110, 30, 100, 90, 90, 100, 100, 40, 0, 20, 0, 0, 0, 0, 0, 0, 96, 2, 0}},
    {"Hoover", {0, 0, 12, 90, 64, 0, 0, 100, 95, 20, 70, 1, 0, 70, 80, 60, 10, 70, 110, 60, 60, 10, 0, 0, 1, 70, 20, 64, 30, 88, 2, 0}},
    {"Organ", {3, 3, 36, 64, 50, 0, 0, 10, 110, 0, 64, 0, 0, 64, 100, 30, 0, 64, 127, 20, 85, 3, 0, 0, 0, 0, 0, 64, 10, 96, 2, 0}},
    {"Square Bass", {1, 1, 12, 66, 40, 20, 0, 10, 58, 40, 90, 1, 0, 56, 30, 40, 0, 64, 100, 34, 70, 0, 0, 0, 1, 10, 40, 50, 30, 96, 1, 0}},
    {"Init", {0, 1, 24, 70, 40, 0, 0, 30, 80, 30, 84, 1, 0, 60, 40, 50, 0, 70, 100, 52, 70, 0, 0, 0, 0, 0, 40, 64, 0, 96, 2, 0}},
};
#define N_SYNTH_PRESETS ((int)(sizeof SYNTH_PRESETS / sizeof SYNTH_PRESETS[0]))
static const char *const KIT_NAMES[] = {"Rack 909/808", "Punchy", "Lo-Fi", "Deep 808", "Tight"};
#define N_KITS ((int)(sizeof KIT_NAMES / sizeof KIT_NAMES[0]))

int st_npresets(int track) { return track == ST_DRUM_TRACK ? N_KITS : N_SYNTH_PRESETS; }
const char *st_preset_name(int track, int i)
{
    if (track == ST_DRUM_TRACK)
        return i >= 0 && i < N_KITS ? KIT_NAMES[i] : "Kit";
    return i >= 0 && i < N_SYNTH_PRESETS ? SYNTH_PRESETS[i].name : "Synth";
}

/* a pot of a drum voice by its name (the kits below change a few by meaning, not by position) */
static void kit_pot(st_kit_t *k, int e, int v, const char *name, int val)
{
    int i, n = eng_drum_nparams(e, v);
    for (i = 0; i < n && i < DK_NP; i++) {
        const x0x_param_t *p = eng_drum_param(e, v, i);
        if (p && str_eq(p->name, name)) {
            k->pot[e][v][i] = (uint8_t)(val > p->max ? p->max : val);
            return;
        }
    }
}

static void kit_build(st_kit_t *k, int which)
{
    st_sound_t def;
    eng_sound_defaults(&def);
    *k = def.kit;
    switch (which) {
    case 1:                                             /* Punchy: harder kick and snare, drive */
        kit_pot(k, DE_909, DR_BD, "Drive", 40);
        kit_pot(k, DE_909, DR_BD, "Attack", 50);
        kit_pot(k, DE_909, DR_SD, "Snappy", 90);
        kit_pot(k, DE_909, DR_SD, "Drive", 60);
        kit_pot(k, DE_909, DR_CP, "Drive", 50);
        break;
    case 2:                                             /* Lo-Fi: crushed */
        for (int v = 0; v < DR_NUM; v++) {
            kit_pot(k, DE_909, v, "Dist", 6);
            kit_pot(k, DE_909, v, "Drive", 50);
        }
        for (int v = 0; v < D8_NUM; v++) {
            kit_pot(k, DE_808, v, "Dist", 6);
            kit_pot(k, DE_808, v, "Drive", 40);
        }
        break;
    case 3:                                             /* Deep 808: the 808 kick first, long */
        kit_pot(k, DE_808, D8_BD, "Decay", 120);
        kit_pot(k, DE_808, D8_BD, "Tone", 20);
        kit_pot(k, DE_808, D8_BD, "Level", 100);
        k->pad_src[0] = PAD_SRC(DE_808, D8_BD);
        k->pad_src[1] = PAD_SRC(DE_808, D8_SD);
        k->pad_src[2] = PAD_SRC(DE_808, D8_CP);
        k->pad_src[3] = PAD_SRC(DE_808, D8_CH);
        k->pad_src[4] = PAD_SRC(DE_808, D8_OH);
        k->pad_src[8] = PAD_SRC(DE_909, DR_BD);
        k->pad_src[9] = PAD_SRC(DE_909, DR_SD);
        k->pad_src[10] = PAD_SRC(DE_909, DR_CP);
        k->pad_src[11] = PAD_SRC(DE_909, DR_CH);
        k->pad_src[12] = PAD_SRC(DE_909, DR_OH);
        break;
    case 4:                                             /* Tight: short decays */
        kit_pot(k, DE_909, DR_BD, "Decay", 50);
        kit_pot(k, DE_909, DR_SD, "Decay", 15);
        kit_pot(k, DE_909, DR_OH, "Decay", 70);
        kit_pot(k, DE_909, DR_CH, "Decay", 60);
        kit_pot(k, DE_808, D8_BD, "Decay", 50);
        kit_pot(k, DE_808, D8_OH, "Decay", 50);
        break;
    default: break;
    }
}

/* load preset i on track t into the project's sound and the engine */
void st_preset_load(int t, int i)
{
    st_sound_t *s = &proj.snd;
    int n = st_npresets(t), k;
    i = (i % n + n) % n;
    if (t == ST_DRUM_TRACK) {
        int e, v;
        kit_build(&s->kit, i);
        for (e = 0; e < DE_N; e++)
            for (v = 0; v < DK_VOICES; v++)
                for (k = 0; k < eng_drum_nparams(e, v); k++)
                    eng_drum_set(e, v, k, s->kit.pot[e][v][k]);
        for (k = 0; k < ST_PADS; k++)
            eng_pad_src(k, s->kit.pad_src[k]);
    } else {
        for (k = 0; k < SY_NP; k++) {
            s->patch[t - 1].p[k] = SYNTH_PRESETS[i].p[k];
            eng_synth_set(t - 1, k, s->patch[t - 1].p[k]);
        }
    }
    s->preset[t] = (uint8_t)i;
    s->edited[t] = 0;
}

/* ---------------------------------------------------------- defaults --- */
static uint32_t st_dirty;                               /* bit 0 settings, 1 sound */
static uint32_t st_dirty_clips;                         /* bit track * ST_SLOTS + slot */
static uint32_t st_dirty_ms;                            /* the last change */
static void mark_set(void) { st_dirty |= 1u, st_dirty_ms = plat_ms(); }
static void mark_snd(void) { st_dirty |= 2u, st_dirty_ms = plat_ms(); }
static void mark_clip(int t, int s) { st_dirty_clips |= 1u << (t * ST_SLOTS + s), st_dirty_ms = plat_ms(); }

static void settings_defaults(st_settings_t *s)
{
    int t;
    memset(s, 0, sizeof *s);
    s->magic = ST_SET_MAGIC;
    s->version = ST_SET_VERSION;
    s->bpm_x10 = 1200;
    s->swing = 0;
    s->scale = 1;                                       /* minor */
    s->root = 0;                                        /* C */
    s->layout = LAY_CHROM;
    s->launch_q = LQ_BAR;
    s->rec_q = RQ_16;
    s->metro = MET_REC;
    s->theme = 0;
    s->clock_out = 1;
    s->midi_ch = 0;
    s->velocity = 100;
    s->track = 0;
    s->view = 0;
    for (t = 0; t < ST_TRACKS; t++) {
        s->slot[t] = 0;
        s->octave[t] = 0;
    }
    s->pad = 0;
}

/* a starter set, so the first PLAY makes a sound: a beat in scene 1, a bass and chords */
static void add_note(st_clip_t *c, int step, int pitch, int vel, int len_steps)
{
    if (c->n >= ST_CLIP_NOTES)
        return;
    c->note[c->n].t = (uint16_t)(step * ST_TPS);
    c->note[c->n].len = (uint16_t)(len_steps * ST_TPS - 2);
    c->note[c->n].pitch = (uint8_t)pitch;
    c->note[c->n].vel = (uint8_t)vel;
    c->n++;
}
static void sort_clip(st_clip_t *c);

static void demo_set(void)
{
    st_clip_t *c;
    int i;
    static const int8_t bass[16] = {36, -1, -1, 36, -1, -1, 48, -1, 39, -1, -1, 39, -1, 43, -1, 46};
    c = &proj.clip[0][0];                               /* drums: four on the floor, claps, hats */
    c->steps = 16;
    for (i = 0; i < 16; i++) {
        if (i % 4 == 0)
            add_note(c, i, ST_PAD0 + 0, 110, 1);
        if (i == 4 || i == 12)
            add_note(c, i, ST_PAD0 + 2, 100, 1);
        if (i % 4 == 2)
            add_note(c, i, ST_PAD0 + 4, 90, 1);
        else
            add_note(c, i, ST_PAD0 + 3, i % 2 ? 60 : 80, 1);
    }
    sort_clip(c);
    c = &proj.clip[1][0];                               /* bass */
    c->steps = 16;
    for (i = 0; i < 16; i++)
        if (bass[i] >= 0)
            add_note(c, i, bass[i] + 12, 100, 1);
    c = &proj.clip[2][0];                               /* chords: Cm Ab Eb Bb, two beats each */
    c->steps = 32;
    {
        static const uint8_t ch[4][3] = {{60, 63, 67}, {56, 60, 63}, {58, 63, 67}, {58, 62, 65}};
        int k, j;
        for (k = 0; k < 4; k++)
            for (j = 0; j < 3; j++)
                add_note(c, k * 8, ch[k][j], 90, 7);
    }
    sort_clip(c);
}

void project_defaults(void)
{
    int t, s;
    settings_defaults(&proj.set);
    memset(&proj.snd, 0, sizeof proj.snd);
    proj.snd.magic = ST_SOUND_MAGIC;
    proj.snd.version = ST_SOUND_VERSION;
    eng_sound_defaults(&proj.snd);
    for (t = 0; t < ST_TRACKS; t++)
        for (s = 0; s < ST_SLOTS; s++) {
            proj.clip[t][s].n = 0;
            proj.clip[t][s].steps = 0;
            proj.clip[t][s].flags = 0;
        }
    kit_build(&proj.snd.kit, 0);
    proj.snd.preset[0] = 0;
    for (t = 1; t < ST_TRACKS; t++) {
        static const uint8_t PR[3] = {14, 0, 6};        /* Square Bass, Warm Pad, Lead */
        int k;
        for (k = 0; k < SY_NP; k++)
            proj.snd.patch[t - 1].p[k] = SYNTH_PRESETS[PR[t - 1]].p[k];
        proj.snd.preset[t] = PR[t - 1];
    }
    proj.snd.mix[2][MX_REV] = 40;
    proj.snd.mix[3][MX_DLY] = 30;
    demo_set();
    st_dirty = 3u;
    st_dirty_clips = 0xFFFFFFFFu;
    st_dirty_ms = 0;
}

/* --------------------------------------------------------------- clips --- */
static void sort_clip(st_clip_t *c)                     /* insertion sort by start (a clip is nearly sorted) */
{
    int i, j;
    for (i = 1; i < c->n; i++) {
        st_note_t x = c->note[i];
        for (j = i; j > 0 && c->note[j - 1].t > x.t; j--)
            c->note[j] = c->note[j - 1];
        c->note[j] = x;
    }
}

/* ---------------------------------------------------------- the flash --- */
#define CLIP_MAGIC 0x50494C43u                          /* "CLIP" */
typedef struct {
    uint32_t magic;
    uint8_t track, slot, steps, flags;
    uint16_t n, rsv;
} clip_hdr_t;
static uint8_t st_io[sizeof(clip_hdr_t) + ST_CLIP_NOTES * 6u] __attribute__((aligned(4)));
_Static_assert(sizeof st_io <= PLAT_STORE_MAX, "a clip must fit one storage object");
_Static_assert(sizeof(st_sound_t) <= PLAT_STORE_MAX, "the sound must fit one storage object");

static int clip_save(int t, int s)
{
    const st_clip_t *c = &proj.clip[t][s];
    clip_hdr_t h;
    uint32_t i, n = c->steps ? c->n : 0u;
    h.magic = CLIP_MAGIC;
    h.track = (uint8_t)t;
    h.slot = (uint8_t)s;
    h.steps = c->steps;
    h.flags = 0;
    h.n = (uint16_t)n;
    h.rsv = 0;
    memcpy(st_io, &h, sizeof h);
    for (i = 0; i < n; i++) {
        uint8_t *p = st_io + sizeof h + i * 6u;
        p[0] = (uint8_t)c->note[i].t, p[1] = (uint8_t)(c->note[i].t >> 8);
        p[2] = (uint8_t)c->note[i].len, p[3] = (uint8_t)(c->note[i].len >> 8);
        p[4] = c->note[i].pitch, p[5] = (uint8_t)(c->note[i].vel & 0x7Fu);
    }
    return plat_store_save((uint32_t)(OBJ_CLIP0 + t * ST_SLOTS + s), st_io, (uint32_t)(sizeof h + n * 6u));
}

static void clip_load(int t, int s)
{
    st_clip_t *c = &proj.clip[t][s];
    clip_hdr_t h;
    int len = plat_store_load((uint32_t)(OBJ_CLIP0 + t * ST_SLOTS + s), st_io, sizeof st_io), i;
    c->n = 0;
    c->steps = 0;
    c->flags = 0;
    if (len < (int)sizeof h)
        return;
    memcpy(&h, st_io, sizeof h);
    if (h.magic != CLIP_MAGIC || h.track != t || h.slot != s || h.steps > ST_STEPS_MAX || h.n > ST_CLIP_NOTES ||
        (int)(sizeof h + h.n * 6u) > len)
        return;
    c->steps = h.steps;
    for (i = 0; i < h.n; i++) {
        const uint8_t *p = st_io + sizeof h + (uint32_t)i * 6u;
        st_note_t *n = &c->note[c->n];
        n->t = (uint16_t)(p[0] | p[1] << 8);
        n->len = (uint16_t)(p[2] | p[3] << 8);
        n->pitch = p[4] & 0x7Fu;
        n->vel = p[5] & 0x7Fu;
        if (n->t < ST_STEPS_MAX * ST_TPS && n->len && n->vel)
            c->n++;
    }
    sort_clip(c);
}

int project_load(void)                                  /* 0: a Stride project was there */
{
    st_settings_t set;
    int t, s, got = 0;
    project_defaults();
    if (plat_store_load(OBJ_SET, &set, sizeof set) == (int)sizeof set && set.magic == ST_SET_MAGIC &&
        set.version == ST_SET_VERSION) {
        proj.set = set;
        got = 1;
    }
    if (got) {
        st_sound_t *snd = &proj.snd;
        static st_sound_t tmp X0X_POOL;
        if (plat_store_load(OBJ_SOUND, &tmp, sizeof tmp) == (int)sizeof tmp && tmp.magic == ST_SOUND_MAGIC &&
            tmp.version == ST_SOUND_VERSION)
            *snd = tmp;
        for (t = 0; t < ST_TRACKS; t++)
            for (s = 0; s < ST_SLOTS; s++)
                clip_load(t, s);
        st_dirty = 0;
        st_dirty_clips = 0;
    }
    if (proj.set.bpm_x10 < 200 || proj.set.bpm_x10 > 3000)
        proj.set.bpm_x10 = 1200;
    proj.set.track %= ST_TRACKS;
    for (t = 0; t < ST_TRACKS; t++) {
        proj.set.slot[t] %= ST_SLOTS;
        if (proj.set.octave[t] < -3 || proj.set.octave[t] > 3)
            proj.set.octave[t] = 0;
    }
    proj.set.pad %= ST_PADS;
    if (proj.set.velocity < 1 || proj.set.velocity > 127)
        proj.set.velocity = 100;
    proj.set.scale %= ST_NSCALES;
    proj.set.root %= 12;
    return got ? 0 : -1;
}

/* the engine from the project (boot, restore) */
void project_apply(void)
{
    eng_apply_sound(&proj.snd);
    eng_bpm(proj.set.bpm_x10);
    eng_swing(proj.set.swing);
    eng_launch_q(proj.set.launch_q);
    eng_metro(proj.set.metro);
    eng_clock_out(proj.set.clock_out);
    eng_midi_ch(proj.set.midi_ch);
}

/* one save, if one is due: the main loop calls this every frame. Returns 1 if it wrote */
static int st_hold_saves;
int project_save_step(int force)
{
    int k;
    if (st_hold_saves || (!st_dirty && !st_dirty_clips))
        return 0;
    if (!force && (es.playing || plat_ms() - st_dirty_ms < 1500u))
        return 0;
    if (st_dirty & 1u) {
        st_dirty &= ~1u;
        plat_store_save(OBJ_SET, &proj.set, sizeof proj.set);
        return 1;
    }
    if (st_dirty & 2u) {
        st_dirty &= ~2u;
        plat_store_save(OBJ_SOUND, &proj.snd, sizeof proj.snd);
        return 1;
    }
    for (k = 0; k < ST_TRACKS * ST_SLOTS; k++)
        if (st_dirty_clips >> k & 1u) {
            st_dirty_clips &= ~(1u << k);
            if (!(proj.clip[k / ST_SLOTS][k % ST_SLOTS].flags & CLF_GROW))
                clip_save(k / ST_SLOTS, k % ST_SLOTS);
            else
                st_dirty_clips |= 1u << k;              /* still recording: later */
            return 1;
        }
    return 0;
}
int project_unsaved(void) { return st_dirty || st_dirty_clips; }
void project_save_settings(void) { mark_set(); }
