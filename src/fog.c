#include <libdragon.h>
#include <math.h>
#include <t3d/t3d.h>
#include "fog.h"
#include "rng.h"

/* See fog.h for the model. Index 0 is the Pioneer's fog bank; 1..N are cold
 * patches scattered through the void so you fly through banks of haze. */
#define N_SCATTER  6
#define N_PATCH    (1 + N_SCATTER)

#define BASE_DENSITY   0.10f   /* thin haze everywhere — always some depth cue   */
#define D_MAX          0.92f   /* never fully opaque; the void is never a wall   */

#define FAR_CLEAR   16000.0f   /* fog far range at zero density (≈ the far clip) */
#define FAR_DENSE    3200.0f   /* fog far range at full density (vanish close)   */
#define NEAR_RANGE    600.0f   /* fog start; geometry nearer than this stays clear */
#define OVERLAY_MAX    0.70f   /* max 2D backdrop tint alpha in the thickest fog */

/* The Pioneer bank: large and dense, with a linear falloff that keeps it thick
 * across most of its radius (so the beacon stays buried until you are close). */
#define PIONEER_FOG_RADIUS  6000.0f
#define PIONEER_FOG_PEAK    0.85f

/* Murk colours. COLD = the void's own blue-violet; WARM = a faint amber the fog
 * takes on near the Pioneer (its light bleeding into the gas). */
static const uint8_t COLD[3] = { 30, 34, 60 };
static const uint8_t WARM[3] = { 70, 56, 48 };
#define WARM_STRENGTH  0.6f

static float cx_[N_PATCH], cy_[N_PATCH], cz_[N_PATCH], cr_[N_PATCH], cpk_[N_PATCH];

/* Per-frame results, written by fog_update and consumed by the draw calls. */
static float   curFar   = FAR_CLEAR;
static float   overlayA = 0.0f;
static uint8_t fogR = 30, fogG = 34, fogB = 60;
static bool    ready = false;

static float frand(Rng *r, float lo, float hi) { return lo + rng_unit(r) * (hi - lo); }

void fog_init(uint32_t seed, float px, float py, float pz) {
    Rng r;
    rng_seed(&r, seed);

    /* Patch 0 — the Pioneer's fog bank. */
    cx_[0] = px; cy_[0] = py; cz_[0] = pz;
    cr_[0] = PIONEER_FOG_RADIUS;
    cpk_[0] = PIONEER_FOG_PEAK;

    /* Patches 1..N — cold haze banks scattered across the void volume. */
    for (int i = 1; i < N_PATCH; i++) {
        cx_[i]  = frand(&r, -13000.0f, 13000.0f);
        cy_[i]  = frand(&r,  -5000.0f,  5000.0f);
        cz_[i]  = frand(&r, -27000.0f,  1000.0f);
        cr_[i]  = frand(&r,   2500.0f,  5000.0f);
        cpk_[i] = frand(&r,      0.40f,    0.70f);
    }
    ready = true;
}

void fog_update(float camX, float camY, float camZ) {
    if (!ready) return;

    float d    = BASE_DENSITY;
    float pion = 0.0f;          /* how deep in the Pioneer bank, for colour warmth */

    for (int i = 0; i < N_PATCH; i++) {
        float dx = camX - cx_[i], dy = camY - cy_[i], dz = camZ - cz_[i];
        float dist = sqrtf(dx*dx + dy*dy + dz*dz);
        if (dist >= cr_[i]) continue;
        float f = 1.0f - dist / cr_[i];     /* linear: thick across most of the bank */
        d += cpk_[i] * f;
        if (i == 0) pion = f;
    }
    if (d > D_MAX) d = D_MAX;

    /* density → distance-fog far range, and → 2D backdrop tint alpha */
    curFar   = FAR_CLEAR + (FAR_DENSE - FAR_CLEAR) * d;
    overlayA = d * OVERLAY_MAX;

    /* colour: cold base, warmed toward amber by Pioneer proximity */
    float w = pion * WARM_STRENGTH;
    fogR = (uint8_t)(COLD[0] + (WARM[0] - COLD[0]) * w);
    fogG = (uint8_t)(COLD[1] + (WARM[1] - COLD[1]) * w);
    fogB = (uint8_t)(COLD[2] + (WARM[2] - COLD[2]) * w);
}

void fog_draw_overlay(void) {
    if (!ready || overlayA < 0.02f) return;

    /* A single translucent screen quad over the (already drawn) backdrop. */
    rdpq_set_mode_standard();
    rdpq_mode_combiner(RDPQ_COMBINER_SHADE);
    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);   /* src-over alpha blend */

    float r = fogR / 255.0f, g = fogG / 255.0f, b = fogB / 255.0f, a = overlayA;
    rdpq_trifmt_t fmt = { .pos_offset = 0, .shade_offset = 2,
                          .tex_offset = -1, .z_offset = -1 };
    float v0[6] = {   0.0f,   0.0f, r, g, b, a };
    float v1[6] = { 320.0f,   0.0f, r, g, b, a };
    float v2[6] = { 320.0f, 240.0f, r, g, b, a };
    float v3[6] = {   0.0f, 240.0f, r, g, b, a };
    rdpq_triangle(&fmt, v0, v1, v2);
    rdpq_triangle(&fmt, v0, v2, v3);

    rdpq_mode_blender(0);   /* disable so later layers aren't blended */
}

void fog_begin_3d(void) {
    if (!ready) return;
    rdpq_set_fog_color(RGBA32(fogR, fogG, fogB, 0xFF));
    rdpq_mode_fog(RDPQ_FOG_STANDARD);
    t3d_fog_set_range(NEAR_RANGE, curFar);
    t3d_fog_set_enabled(true);
}

void fog_end_3d(void) {
    if (!ready) return;
    t3d_fog_set_enabled(false);
    rdpq_mode_fog(0);       /* drop the fog blender so the cockpit stays crisp */
}
