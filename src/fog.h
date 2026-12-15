#ifndef FOG_H
#define FOG_H

#include <stdint.h>

/*
 * fog.c — Patchy nebula fog for the Void.
 *
 * Volumetric-feeling fog faked from a handful of spherical PATCHES plus a thin
 * global haze. Each frame we sample the patches at the camera position to get a
 * single density d in [0,1] that drives two things at once:
 *   1. the t3d distance-fog far range (denser fog = world geometry fades closer)
 *   2. a translucent fullscreen tint over the 2D star backdrop — RDP distance
 *      fog is per-pixel-depth and can't touch the screen-space carpet, so the
 *      backdrop is dimmed separately by an overlay quad.
 *
 * One big, dense patch is centered on the Pioneer: from mid-range it buries the
 * beacon in murk; only as you push inside does distance drop below the fog
 * far-plane and the silhouette "comes in". That patch also warms the fog colour
 * slightly, so the gas itself glows faintly toward the beacon.
 *
 * Frame usage (inside scene_void_draw, only when alive):
 *   fog_update(camX,camY,camZ);   // compute density/colour for this position
 *   ... draw 2D backdrop ...
 *   fog_draw_overlay();           // dim the backdrop by the fog
 *   ... restore standard 3D mode ...
 *   fog_begin_3d();               // arm distance fog for world geometry
 *   ... draw ghosts / Pioneer / debris / beacon ...
 *   fog_end_3d();                 // disable before near dust + cockpit
 */

/* Seed the scattered patches; patch 0 is pinned to the Pioneer position. */
void fog_init(uint32_t seed, float pioneerX, float pioneerY, float pioneerZ);

/* Sample the fog at the camera position; stores density/range/colour/alpha for
 * the draw calls below. Pure computation — issues no RDP/RSP commands. */
void fog_update(float camX, float camY, float camZ);

/* Translucent fullscreen quad tinting the 2D backdrop by the current density. */
void fog_draw_overlay(void);

/* Enable t3d distance fog (colour + range) for the world geometry that follows. */
void fog_begin_3d(void);

/* Disable distance fog so the near dust layer and the cockpit stay crisp. */
void fog_end_3d(void);

#endif
