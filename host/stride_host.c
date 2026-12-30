/* SPDX-License-Identifier: GPL-3.0-only */
/* Stride on the host (after X0X's x0x_host.c): the whole app — UI, project, engine, synth, the 909 and
 * the 808 — run against a simulated FM-1 driven by a script. Audio goes to a WAV, the screen to PNGs,
 * the lights to stdout. The device-only parts (HAL, USB, OTA, flash driver) are replaced by plat.h
 * implemented here.
 *
 *   stride_host SCRIPT [OUTDIR]
 *
 * Script, one command per line (# comments):
 *   wait MS                       run the device for MS milliseconds
 *   press BTN | release BTN | tap BTN   (FX SEL ENV LFO EDIT GLO HOME SAVE ARP SEQ PLAY REC OCT- OCT+)
 *   key K down|up | tapkey K | holdkey K MS   (K: 0..26, or w0..w15 white keys, b0..b10 black keys)
 *   turn ENC N                    (SELECT ALGO PRESET K1 K2 K3 K4), N detents, signed
 *   master N                      MASTER pot 0..4096
 *   midi B0 B1 B2                 incoming MIDI message (hex)
 *   wav FILE | wavstop            record the output
 *   shot FILE.png                 save the screen
 *   leds                          print the lit buttons and keys
 *   state                         print the transport and the tracks
 *   expect WHAT VALUE             check (playing, rec, view, steps, track, slot, play.T, steps.T.S, notes.T.S,
 *                                 peak, voices): exit 1 on mismatch; VALUE "<N" / ">N" is a bound
 *   reboot                        re-run boot from the simulated flash (persistence)
 *   wipe                          clear the simulated flash */
#define X0X_HOST 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <math.h>
#include <time.h>
#ifndef X0X_WEB
#define __attribute__(x)
#endif

/* ------------------------------------------------------------ screen --- */
static uint16_t fb[240 * 240];          /* RGB565, byte-swapped as the panel takes it (gfx.c) */
static void lcd_sync(void) {}
static void lcd_fill(uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint16_t c)
{
    uint32_t i, j;
    uint16_t sc = (uint16_t)(((c >> 8) & 0xFFu) | ((c & 0xFFu) << 8));
    for (j = y; j < y + h && j < 240u; j++)
        for (i = x; i < x + w && i < 240u; i++)
            fb[j * 240u + i] = sc;
}
static uint32_t blits;
static void lcd_blit(uint32_t x, uint32_t y, uint32_t w, uint32_t h, const uint16_t *px)
{
    uint32_t i, j;
    blits++;
    for (j = 0; j < h; j++)
        for (i = 0; i < w; i++)
            if (x + i < 240u && y + j < 240u)
                fb[(y + j) * 240u + x + i] = px[j * w + i];
}
#include "../firmware/src/libc.c"
#include "../firmware/src/gfx.c"

/* ---------------------------------------------------------- platform --- */
#include "../firmware/src/app/plat.h"

static uint32_t now_ms, held_btn, held_keys, master = 2600;
static int32_t enc_acc[NE];
static uint32_t lit_btn, lit_keys, dim_keys;

uint32_t plat_ms(void) { return now_ms; }
uint32_t plat_buttons(void) { return held_btn; }
uint32_t plat_keys(void) { return held_keys; }
static uint32_t key_dn[NKEYS], key_len[NKEYS];
static void set_keys(uint32_t keys)
{
    uint32_t ch = keys ^ held_keys;
    for (int k = 0; k < NKEYS; k++)
        if (ch >> k & 1u) {
            if (keys >> k & 1u)
                key_dn[k] = now_ms;
            else
                key_len[k] = now_ms - key_dn[k];
        }
    held_keys = keys;
}
uint32_t plat_key_tap_ms(int k)
{
    if (k < 0 || k >= NKEYS)
        return 0xFFFFu;
    return held_keys >> k & 1u ? now_ms - key_dn[k] : key_len[k];
}
int32_t plat_enc(int role)
{
    int32_t v = enc_acc[role];
    enc_acc[role] = 0;
    return v;
}
uint32_t plat_master(void) { return master; }
int plat_battery(void) { return 3; }
void plat_leds(uint32_t b, uint32_t k)
{
    lit_btn = b;
    lit_keys = k;
}
void plat_glow(int on) { (void)on; }
void plat_play_red(int red) { (void)red; }
void plat_keys_dim(uint32_t k) { dim_keys = k; }
uint32_t plat_lock(void) { return 0; }
void plat_unlock(uint32_t f) { (void)f; }

#define MQ 256
static uint32_t min_q[MQ], mi_w, mi_r;
static uint32_t midi_out_count, clock_out_count, note_ons;
int plat_midi_in(uint32_t *pkt)
{
    if (mi_r == mi_w)
        return 0;
    *pkt = min_q[mi_r++ % MQ];
    return 1;
}
int plat_midi_out_room(void) { return 64; }
void plat_midi_out_main(uint32_t pkt) { plat_midi_out(pkt); }
void plat_midi_out(uint32_t pkt)
{
    midi_out_count++;
    if ((((pkt >> 8) & 0xF0) == 0x90) && ((pkt >> 24) & 0x7F))
        note_ons++;
    if (((pkt >> 8) & 0xFF) == 0xF8)
        clock_out_count++;
}

/* flash: one buffer per object and the one before (storage.c's A/B copies), kept across a reboot */
static uint8_t store[OBJ_NOBJ][PLAT_STORE_MAX], store_prev[OBJ_NOBJ][PLAT_STORE_MAX];
static int store_len[OBJ_NOBJ], store_prev_len[OBJ_NOBJ];
static uint32_t store_writes;
static void store_wipe(void)
{
    int i;
    for (i = 0; i < OBJ_NOBJ; i++)
        store_len[i] = store_prev_len[i] = -1;
}
int plat_store_load(uint32_t obj, void *dst, uint32_t max)
{
    int n = obj < OBJ_NOBJ ? store_len[obj] : -1;
    if (n < 0)
        return -1;
    if ((uint32_t)n > max)
        n = (int)max;
    memcpy(dst, store[obj], (size_t)n);
    return n;
}
int plat_store_save(uint32_t obj, const void *src, uint32_t len)
{
    if (obj >= OBJ_NOBJ || len > PLAT_STORE_MAX)
        return -1;
    memcpy(store_prev[obj], store[obj], PLAT_STORE_MAX);
    store_prev_len[obj] = store_len[obj];
    memcpy(store[obj], src, len);
    store_len[obj] = (int)len;
    store_writes++;
    return 0;
}
int plat_store_load_prev(uint32_t obj, void *dst, uint32_t max)
{
    int n = obj < OBJ_NOBJ ? store_prev_len[obj] : -1;
    if (n < 0)
        return -1;
    if ((uint32_t)n > max)
        n = (int)max;
    memcpy(dst, store_prev[obj], (size_t)n);
    return n;
}

static uint32_t cpu_pct;
static int cpu2_on = 1;
int plat_cpu2_set(int on) { cpu2_on = on; return 0; }
int plat_cpu2_on(void) { return cpu2_on; }
int plat_cpu2_run(void (*fn)(uint32_t), uint32_t arg)
{
    if (!cpu2_on)
        return 0;
    fn(arg);
    return 1;
}
int plat_cpu2_wait(void) { return 0; }
int plat_cpu2_gave_up(void) { return 0; }
uint32_t plat_cpu2_bad(void) { return 0; }
int plat_cpu2_barred(void) { return 0; }
int plat_vdc14_mv(void) { return 1600; }
int plat_sysvdd_mv(void) { return 1380; }
int plat_last_crash(uint32_t v[5]) { (void)v; return 0; }
uint32_t plat_cpu_pct(void) { return cpu_pct; }
uint32_t plat_xruns(void) { return 0; }
void plat_perf_init(void) {}
uint32_t plat_cycles(void) { return 0; }
uint32_t plat_cycles_hz(void) { return 1000000000u; }
int plat_cycles_cpu(void) { return 0; }
uint32_t plat_ticks24(void) { return 0; }
uint32_t plat_irq_stack_used(void) { return 0; }
uint32_t plat_irq_stack_size(void) { return 0; }
uint32_t plat_cpu_peak_pct(void) { return cpu_pct; }
int plat_stalls(uint32_t s[3]) { (void)s; return -1; }
void plat_stalls_enable(int on) { (void)on; }

/* -------------------------------------------------------------- app --- */
#include "../firmware/src/stride/stride.h"
#include "../firmware/src/stride/st_project.c"
#include "../firmware/src/stride/st_ui.c"

#ifndef X0X_WEB
/* ---------------------------------------------------------- outputs --- */
static void png_write(const char *path)
{
    /* RGB PNG with stored (uncompressed) deflate blocks: no zlib needed */
    static uint8_t raw[240 * (1 + 240 * 3)];
    FILE *f = fopen(path, "wb");
    uint32_t crc_t[256], i, j, k, n = 0, a = 1, b = 0, pos, len = sizeof raw;
    uint8_t hdr[8] = {137, 80, 78, 71, 13, 10, 26, 10};
    if (!f) {
        fprintf(stderr, "cannot write %s\n", path);
        return;
    }
    for (i = 0; i < 256; i++) {
        uint32_t c = i;
        for (k = 0; k < 8; k++)
            c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
        crc_t[i] = c;
    }
    for (j = 0; j < 240; j++) {
        raw[n++] = 0;
        for (i = 0; i < 240; i++) {
            uint16_t p = fb[j * 240 + i];
            p = (uint16_t)((p >> 8) | (p << 8));
            raw[n++] = (uint8_t)(((p >> 11) & 31) * 255 / 31);
            raw[n++] = (uint8_t)(((p >> 5) & 63) * 255 / 63);
            raw[n++] = (uint8_t)((p & 31) * 255 / 31);
        }
    }
    for (i = 0; i < len; i++) {
        a = (a + raw[i]) % 65521;
        b = (b + a) % 65521;
    }
#define PUT32(v) do { uint8_t q_[4] = {(uint8_t)((v) >> 24), (uint8_t)((v) >> 16), (uint8_t)((v) >> 8), (uint8_t)(v)}; fwrite(q_, 1, 4, f); } while (0)
    fwrite(hdr, 1, 8, f);
    {
        uint8_t ih[17] = {'I', 'H', 'D', 'R', 0, 0, 0, 240, 0, 0, 0, 240, 8, 2, 0, 0, 0};
        uint32_t c = 0xFFFFFFFFu;
        PUT32(13u);
        fwrite(ih, 1, 17, f);
        for (i = 0; i < 17; i++)
            c = crc_t[(c ^ ih[i]) & 255] ^ (c >> 8);
        PUT32(~c);
    }
    {
        uint32_t nblk = (len + 65534) / 65535, zlen = 2 + len + nblk * 5 + 4, c = 0xFFFFFFFFu;
        uint8_t *z = malloc(zlen + 4), *q = z;
        memcpy(q, "IDAT", 4);
        q += 4;
        *q++ = 0x78;
        *q++ = 0x01;
        for (pos = 0; pos < len;) {
            uint32_t m = len - pos > 65535 ? 65535 : len - pos;
            *q++ = pos + m >= len ? 1 : 0;
            *q++ = (uint8_t)m;
            *q++ = (uint8_t)(m >> 8);
            *q++ = (uint8_t)~m;
            *q++ = (uint8_t)(~m >> 8);
            memcpy(q, raw + pos, m);
            q += m;
            pos += m;
        }
        *q++ = (uint8_t)(b >> 8);
        *q++ = (uint8_t)b;
        *q++ = (uint8_t)(a >> 8);
        *q++ = (uint8_t)a;
        PUT32(zlen);
        fwrite(z, 1, zlen + 4, f);
        for (i = 0; i < zlen + 4; i++)
            c = crc_t[(c ^ z[i]) & 255] ^ (c >> 8);
        PUT32(~c);
        free(z);
    }
    {
        uint8_t ie[4] = {'I', 'E', 'N', 'D'};
        uint32_t c = 0xFFFFFFFFu;
        PUT32(0u);
        fwrite(ie, 1, 4, f);
        for (i = 0; i < 4; i++)
            c = crc_t[(c ^ ie[i]) & 255] ^ (c >> 8);
        PUT32(~c);
    }
    fclose(f);
}

static FILE *wav;
static uint32_t wav_frames;
static void wav_open(const char *path)
{
    static const uint8_t h[44] = {0};
    wav = fopen(path, "wb");
    if (wav)
        fwrite(h, 1, 44, wav);
    wav_frames = 0;
}
static void wav_close(void)
{
    uint32_t bytes = wav_frames * 4, v;
    if (!wav)
        return;
    fseek(wav, 0, SEEK_SET);
    fwrite("RIFF", 1, 4, wav);
    v = 36 + bytes;
    fwrite(&v, 4, 1, wav);
    fwrite("WAVEfmt ", 1, 8, wav);
    v = 16;
    fwrite(&v, 4, 1, wav);
    {
        uint16_t fmt[2] = {1, 2};
        uint32_t r[2] = {44100, 44100 * 4};
        uint16_t al[2] = {4, 16};
        fwrite(fmt, 2, 2, wav);
        fwrite(r, 4, 2, wav);
        fwrite(al, 2, 2, wav);
    }
    fwrite("data", 1, 4, wav);
    fwrite(&bytes, 4, 1, wav);
    fclose(wav);
    wav = 0;
}
#endif

/* --------------------------------------------------------- the device --- */
static double audio_due_ms;
static uint32_t ui_due;
static float peak_out;
static double render_ns, render_budget_ns;

static double now_ns(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec * 1e9 + (double)ts.tv_nsec;
}

static void boot(void)
{
    eng_init(proj.clip);
    project_load();
    project_apply();
    lcd_fill(0, 0, 240, 240, C_BLACK);
    ui_init();
}

static void run_ms(uint32_t ms)
{
    static int32_t blk[512];
    uint32_t i;
    for (i = 0; i < ms; i++) {
        now_ms++;
        while (audio_due_ms <= (double)now_ms) {      /* 256-frame blocks */
            double t0 = now_ns(), dt;
            uint32_t k;
            eng_render(blk, 256);
            eng_volume(blk, 256);
#ifdef X0X_WEB
            web_audio(blk, 256);
#endif
            dt = now_ns() - t0;
            render_ns += dt;
            render_budget_ns += 256.0 * 1e9 / 44100.0;
            cpu_pct = (uint32_t)(100.0 * dt / (256.0 * 1e9 / 44100.0));
            eng_load(0, 256);                            /* (the host's timing is not the FM-1's) */
            for (k = 0; k < 256; k++) {
                float l = (float)blk[2 * k] / 8388608.0f, r = (float)blk[2 * k + 1] / 8388608.0f;
                if (fabsf(l) > peak_out)
                    peak_out = fabsf(l);
                if (fabsf(r) > peak_out)
                    peak_out = fabsf(r);
#ifndef X0X_WEB
                if (wav) {
                    int16_t s[2];
                    s[0] = (int16_t)(l * 32767.0f);
                    s[1] = (int16_t)(r * 32767.0f);
                    fwrite(s, 2, 2, wav);
                    wav_frames++;
                }
#endif
            }
            audio_due_ms += 256.0 * 1000.0 / 44100.0;
        }
        if (now_ms >= ui_due) {
            ui_due = now_ms + 16;
            ui_frame();
        } else
            ui_input_only();
    }
}

#ifndef X0X_WEB
/* ---------------------------------------------------------- script --- */
static const char *const BTN_N[NB] = {"FX", "SEL", "ENV", "LFO", "EDIT", "GLO", "HOME", "SAVE", "ARP", "SEQ",
                                      "PLAY", "REC", "OCT-", "OCT+"};
static const char *const ENC_N[NE] = {"SELECT", "ALGO", "PRESET", "K1", "K2", "K3", "K4"};

static int find_name(const char *const *t, int n, const char *s)
{
    int i;
    for (i = 0; i < n; i++)
        if (!strcmp(t[i], s))
            return i;
    return -1;
}
static int key_of(const char *s)
{
    if (s[0] == 'w')
        return WHITE_K[atoi(s + 1) & 15];
    if (s[0] == 'b')
        return BLACK_K[atoi(s + 1) % 11];
    return atoi(s) % NKEYS;
}

static int cmp(const char *val, long have)
{
    if (val[0] == '<')
        return have < atol(val + 1);
    if (val[0] == '>')
        return have > atol(val + 1);
    return have == atol(val);
}

static long state_of(const char *w, int *ok)
{
    int t, s;
    *ok = 1;
    if (!strcmp(w, "playing"))
        return es.playing;
    if (!strcmp(w, "rec"))
        return u.rec;
    if (!strcmp(w, "view"))
        return u.view;
    if (!strcmp(w, "steps"))
        return u.steps;
    if (!strcmp(w, "settings"))
        return u.settings;
    if (!strcmp(w, "track"))
        return cur_track();
    if (!strcmp(w, "slot"))
        return proj.set.slot[cur_track()];
    if (!strcmp(w, "bpm"))
        return proj.set.bpm_x10;
    if (!strcmp(w, "voices"))
        return es.voices;
    if (!strcmp(w, "peak"))
        return (long)(peak_out * 1000.0f);
    if (!strcmp(w, "mute"))
        return es.mute;
    if (!strcmp(w, "noteons"))
        return note_ons;
    if (!strcmp(w, "preset"))
        return proj.snd.preset[cur_track()];
    if (sscanf(w, "play.%d", &t) == 1 && t >= 0 && t < ST_TRACKS)
        return es.play[t];
    if (sscanf(w, "steps.%d.%d", &t, &s) == 2 && t >= 0 && t < ST_TRACKS && s >= 0 && s < ST_SLOTS)
        return proj.clip[t][s].steps;
    if (sscanf(w, "notes.%d.%d", &t, &s) == 2 && t >= 0 && t < ST_TRACKS && s >= 0 && s < ST_SLOTS)
        return proj.clip[t][s].n;
    *ok = 0;
    return 0;
}

static void print_state(void)
{
    int t, s;
    printf("t=%u ms playing=%d rec=%d tick=%u view=%s%s track=%d voices=%d\n", now_ms, es.playing, u.rec, es.tick,
           u.view ? "NOTE" : "SESSION", u.steps ? "+STEPS" : "", cur_track() + 1, es.voices);
    for (t = 0; t < ST_TRACKS; t++) {
        printf("  T%d play=%d queue=%d pos=%u |", t + 1, es.play[t], es.queue[t], es.pos[t]);
        for (s = 0; s < ST_SLOTS; s++)
            printf(" %2d:%-3d", proj.clip[t][s].steps, proj.clip[t][s].n);
        printf("\n");
    }
}

int main(int argc, char **argv)
{
    FILE *sc;
    char line[512], out[600];
    const char *dir = argc > 2 ? argv[2] : ".";
    int lineno = 0, fails = 0;
    if (argc < 2) {
        fprintf(stderr, "usage: stride_host SCRIPT [OUTDIR]\n");
        return 2;
    }
    sc = fopen(argv[1], "r");
    if (!sc) {
        perror(argv[1]);
        return 2;
    }
    store_wipe();
    boot();
    while (fgets(line, sizeof line, sc)) {
        char cmd[32] = {0}, a[256] = {0}, b[64] = {0}, c[64] = {0};
        lineno++;
        if (line[0] == '#' || sscanf(line, "%31s %255s %63s %63s", cmd, a, b, c) < 1)
            continue;
        if (!strcmp(cmd, "wait"))
            run_ms((uint32_t)atoi(a));
        else if (!strcmp(cmd, "press") || !strcmp(cmd, "release") || !strcmp(cmd, "tap")) {
            int i = find_name(BTN_N, NB, a);
            if (i < 0) {
                printf("line %d: no button %s\n", lineno, a);
                return 2;
            }
            if (cmd[0] != 'r')
                held_btn |= 1u << i;
            if (cmd[0] == 't')
                run_ms(40);
            if (cmd[0] != 'p')
                held_btn &= ~(1u << i);
            run_ms(cmd[0] == 't' ? 40 : 2);
        } else if (!strcmp(cmd, "key")) {
            int k = key_of(a);
            set_keys(!strcmp(b, "up") ? held_keys & ~(1u << k) : held_keys | 1u << k);
            run_ms(2);
        } else if (!strcmp(cmd, "tapkey") || !strcmp(cmd, "holdkey")) {
            int k = key_of(a);
            set_keys(held_keys | 1u << k);
            run_ms(cmd[0] == 'h' ? (uint32_t)atoi(b) : 60);
            set_keys(held_keys & ~(1u << k));
            run_ms(30);
        } else if (!strcmp(cmd, "turn")) {
            int i = find_name(ENC_N, NE, a);
            if (i < 0) {
                printf("line %d: no encoder %s\n", lineno, a);
                return 2;
            }
            enc_acc[i] += atoi(b);
            run_ms(20);
        } else if (!strcmp(cmd, "master"))
            master = (uint32_t)atoi(a);
        else if (!strcmp(cmd, "midi")) {
            uint32_t b0 = (uint32_t)strtoul(a, 0, 16), b1 = (uint32_t)strtoul(b, 0, 16), b2 = (uint32_t)strtoul(c, 0, 16);
            min_q[mi_w++ % MQ] = (b0 >> 4) | b0 << 8 | b1 << 16 | b2 << 24;
            run_ms(2);
        } else if (!strcmp(cmd, "wav")) {
            snprintf(out, sizeof out, "%s/%s", dir, a);
            wav_open(out);
        } else if (!strcmp(cmd, "wavstop"))
            wav_close();
        else if (!strcmp(cmd, "shot")) {
            u.force = 1;
            run_ms(40);
            snprintf(out, sizeof out, "%s/%s", dir, a);
            png_write(out);
        } else if (!strcmp(cmd, "leds")) {
            int i;
            printf("leds:");
            for (i = 0; i < NB; i++)
                if (lit_btn >> i & 1u)
                    printf(" %s", BTN_N[i]);
            printf(" | keys:");
            for (i = 0; i < NKEYS; i++)
                putchar(lit_keys >> i & 1u ? '#' : dim_keys >> i & 1u ? 'o' : '.');
            printf("\n");
        } else if (!strcmp(cmd, "state"))
            print_state();
        else if (!strcmp(cmd, "peakreset"))
            peak_out = 0.0f;
        else if (!strcmp(cmd, "expect")) {
            int ok;
            long have = state_of(a, &ok);
            if (!ok) {
                printf("line %d: nothing called %s\n", lineno, a);
                return 2;
            }
            if (!cmp(b, have)) {
                printf("line %d: FAIL expect %s %s, have %ld\n", lineno, a, b, have);
                fails++;
            }
        } else if (!strcmp(cmd, "reboot")) {
            memset(&u, 0, sizeof u);
            memset((void *)&es, 0, sizeof es);
            boot();
        } else if (!strcmp(cmd, "wipe"))
            store_wipe();
        else {
            printf("line %d: no command %s\n", lineno, cmd);
            return 2;
        }
    }
    wav_close();
    if (render_budget_ns > 0)
        printf("host render: %.1f%% of real time\n", 100.0 * render_ns / render_budget_ns);
    printf("%s: %s\n", argv[1], fails ? "FAILED" : "ok");
    return fails ? 1 : 0;
}
#endif
