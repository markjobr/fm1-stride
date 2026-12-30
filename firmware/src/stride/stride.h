/* SPDX-License-Identifier: GPL-3.0-only */
/* Stride: the app's parts, for the unity build (stride.c) and the host simulator. */
#pragma once
#ifndef ST_VERSION
#define ST_VERSION "0.1"                /* tools/build.py --release sets it */
#endif
#include "st_model.h"
#include "st_engine.h"
#include "st_synth.h"

/* st_project.c */
void project_defaults(void);
int project_load(void);                 /* 0: a Stride project was in flash */
void project_apply(void);               /* the engine from the project */
int project_save_step(int force);       /* one object written if one is due: 1 */
int project_unsaved(void);
void project_save_settings(void);
int st_npresets(int track);
const char *st_preset_name(int track, int i);
void st_preset_load(int track, int i);

/* st_ui.c */
void ui_init(void);
void ui_frame(void);                    /* ~60 a second: input, the screen, the lights, saving */
void ui_input_only(void);               /* in between */
void ui_say(const char *a, const char *b);
void ui_warn(const char *a, const char *b);
void ui_redraw(void);
