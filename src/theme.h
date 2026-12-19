//
//   theme.h
//
//   Lighting themes for the enhanced renderer. A theme sets the mood of
//   the dungeon: how dark the rooms are, what gives off light (the player,
//   psi blasts, bullets, monsters, the walls, floating motes), particle
//   weather, floor effects and the colour grade. Themes only apply with
//   enhanced graphics on; theme 0 is the game's normal look.
//
//   This file is part of Meritous and is distributed under the GNU GPL v3
//   (see gpl.txt).
//

#ifndef THEME_H
#define THEME_H

enum {
	THEME_DEFAULT = 0,
	THEME_DARKNESS,
	THEME_LEYLINES,
	THEME_INFERNAL,
	THEME_GLACIAL,
	THEME_BIOLUME,
	THEME_NOIR,
	THEME_COUNT
};

/* ambient particle weather */
enum { WX_DUST = 0, WX_MOTES, WX_EMBERS, WX_SNOW, WX_SPORES, WX_SPARKS, WX_ASH };

/* procedural surface effect drawn by the shaders */
enum { FLOOR_NONE = 0, FLOOR_LAVA, FLOOR_FROST, FLOOR_FUNGUS, FLOOR_LEY, FLOOR_NOIR };

typedef struct {
	const char *name;
	const char *desc;

	float amb, amb_col[3];          /* ambient light                         */
	float player_k, player_r;       /* the player's own light                */
	float player_col[3];
	float circuit_k, release_k;     /* psi circuit while charging / blast    */
	float bullet_k, bullet_r;       /* enemy bullets: brightness, radius x   */
	float gem_k;                    /* loose psi crystals                    */
	float tile_k;                   /* checkpoints, chests, pads, ...        */

	float aura_k, aura_r;           /* light around monsters (0 = none)      */
	float aura_col[3];

	float wall_k, wall_r;           /* dim light sources along the walls     */
	float wall_col[3];
	int   wall_every;               /* about one per this many wall tiles    */
	float wall_flicker;

	float mote_k, mote_r;           /* floating motes give off light         */
	float mote_col[3];
	int   weather, n_motes;

	float sun_k, sun_dir[2];        /* directional light (moonlight) + shadows */
	float sun_col[3];

	int   floor_fx;                 /* FLOOR_*                               */
	float floor_fx_k;
	float wall_glow;                /* walls themselves glow (ley lines)     */
	float wall_glow_col[3];
	float floor_gloss;              /* floor reflectivity (ray tracing / 3D) */

	float desat;                    /* 0..1 surface desaturation             */
	float contrast;
	float tint[3];                  /* colour grade                          */
	float vignette, grain;
	float haze;                     /* heat shimmer                          */
	float emissive_k;               /* bullets / psi arcs brightness         */
} Theme;

extern const Theme themes[THEME_COUNT];

/* The theme in effect (THEME_DEFAULT unless enhanced graphics are on). */
const Theme *Theme_Current();

#endif
