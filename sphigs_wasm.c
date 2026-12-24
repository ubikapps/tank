/*
 * WebAssembly (WASM) platform backend for sphigs_core.c + tank.c.
 *
 * tank.c is compiled unmodified with -Dcontrols=tank_noop_controls and -Dmain=tank_main
 * so tank_init() runs the original C main() initialization without blocking the browser
 * event loop, and tank_key() drives tank.c's rotate_tank / rotate_turret / move_gun!
 */

#include <stdlib.h>
#include <stdio.h>
#include "sphigslocal.h"

#define WASM_EXPORT(name) __attribute__((export_name(name)))

/* Core state defined in sphigs_core.c */
extern int           g_sphigs_width;
extern int           g_sphigs_height;
extern int           g_sphigs_scene_dirty;
extern unsigned int *g_sphigs_pixels;
extern float        *g_sphigs_zbuf;
extern void          sphigs_render_scene(void);

/* Functions from tank.c (compiled with -Dmain=tank_main -Dcontrols=tank_controls_unused) */
extern int tank_main(void);
extern int rotate_tank(double angle);
extern int rotate_turret(double angle);
extern int move_gun(double angle);

/* Match tank.c constants */
#define WASM_TANK_STEP   2.0
#define WASM_TURRET_STEP 2.0
#define WASM_GUN_STEP    2.0
#define WASM_MAX_ANGLE   25.0
#define WASM_MIN_ANGLE   -2.0

static double g_tank_angle   = 0.0;
static double g_turret_angle = 0.0;
static double g_gun_angle    = 0.0;
static int    g_initialized  = 0;

/* Platform callbacks required by sphigs_core.c */
void sphigs_platform_begin(int width, int height) {
    if (g_sphigs_pixels) free(g_sphigs_pixels);
    if (g_sphigs_zbuf)   free(g_sphigs_zbuf);
    g_sphigs_pixels = (unsigned int *)calloc((size_t)width * (size_t)height, sizeof(unsigned int));
    g_sphigs_zbuf   = (float *)malloc((size_t)width * (size_t)height * sizeof(float));
}

void sphigs_platform_present(void) {
    /* Host JS / Kotlin-Wasm reads g_sphigs_pixels directly via tank_get_framebuffer() */
}

void SPH_end(void) {
    /* No-op in browser */
}

int SPH_waitEvent(int maximum_wait_time) {
    (void)maximum_wait_time;
    return KEYBOARD;
}

void SPH_getKeyboard(char *measure, int max_len) {
    if (measure && max_len > 0) {
        measure[0] = 'q';
        if (max_len > 1) measure[1] = '\0';
    }
}

/* -------------------------------------------------------------------------- */
/* Exported WASM API (callable from JS or Kotlin Multiplatform WASM)          */
/* -------------------------------------------------------------------------- */
WASM_EXPORT("tank_init")
void tank_init(void) {
    g_tank_angle   = 0.0;
    g_turret_angle = 0.0;
    g_gun_angle    = 0.0;
    tank_main();
    if (g_sphigs_scene_dirty) {
        sphigs_render_scene();
    }
    g_initialized = 1;
}

WASM_EXPORT("tank_reset")
void tank_reset(void) {
    if (!g_initialized) {
        tank_init();
        return;
    }
    g_tank_angle   = 0.0;
    g_turret_angle = 0.0;
    g_gun_angle    = 0.0;
    rotate_tank(0.0);
    rotate_turret(0.0);
    move_gun(0.0);
}

WASM_EXPORT("tank_key")
int tank_key(int key_code) {
    if (!g_initialized) return 0;

    if (key_code == ',') {
        g_tank_angle += WASM_TANK_STEP;
        rotate_tank(g_tank_angle);
        return 1;
    }
    if (key_code == '.') {
        g_tank_angle -= WASM_TANK_STEP;
        rotate_tank(g_tank_angle);
        return 1;
    }
    if (key_code == 'a' || key_code == 'A') {
        g_turret_angle += WASM_TURRET_STEP;
        rotate_turret(g_turret_angle);
        return 1;
    }
    if (key_code == 'd' || key_code == 'D') {
        g_turret_angle -= WASM_TURRET_STEP;
        rotate_turret(g_turret_angle);
        return 1;
    }
    if ((key_code == 'w' || key_code == 'W') && g_gun_angle < WASM_MAX_ANGLE) {
        g_gun_angle += WASM_GUN_STEP;
        move_gun(g_gun_angle);
        return 1;
    }
    if ((key_code == 's' || key_code == 'S') && g_gun_angle > WASM_MIN_ANGLE) {
        g_gun_angle -= WASM_GUN_STEP;
        move_gun(g_gun_angle);
        return 1;
    }
    return 0;
}

WASM_EXPORT("tank_set_color_rgb")
void tank_set_color_rgb(int index, int r, int g, int b) {
    static const char hex[] = "0123456789abcdef";
    char buf[8];
    if (r < 0) r = 0; if (r > 255) r = 255;
    if (g < 0) g = 0; if (g > 255) g = 255;
    if (b < 0) b = 0; if (b > 255) b = 255;
    buf[0] = '#';
    buf[1] = hex[(r >> 4) & 0xF]; buf[2] = hex[r & 0xF];
    buf[3] = hex[(g >> 4) & 0xF]; buf[4] = hex[g & 0xF];
    buf[5] = hex[(b >> 4) & 0xF]; buf[6] = hex[b & 0xF];
    buf[7] = '\0';
    SPH_loadCommonColor(index, buf);
    if (g_initialized) {
        sphigs_render_scene();
    }
}

WASM_EXPORT("tank_set_rendering_mode")
void tank_set_rendering_mode(int mode) {
    SPH_setRenderingMode(0, mode);
    if (g_initialized) {
        sphigs_render_scene();
    }
}

WASM_EXPORT("tank_get_width")
int tank_get_width(void) {
    return g_sphigs_width;
}

WASM_EXPORT("tank_get_height")
int tank_get_height(void) {
    return g_sphigs_height;
}

WASM_EXPORT("tank_get_framebuffer")
unsigned int *tank_get_framebuffer(void) {
    return g_sphigs_pixels;
}

WASM_EXPORT("tank_get_tank_angle")
double tank_get_tank_angle(void) {
    return g_tank_angle;
}

WASM_EXPORT("tank_get_turret_angle")
double tank_get_turret_angle(void) {
    return g_turret_angle;
}

WASM_EXPORT("tank_get_gun_angle")
double tank_get_gun_angle(void) {
    return g_gun_angle;
}
