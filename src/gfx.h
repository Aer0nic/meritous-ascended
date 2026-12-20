//
//   gfx.h
//
//   Modern presentation layer for Meritous: SDL2 window, widescreen,
//   OpenGL post-processing (dynamic lights, shadows, bloom, ...),
//   particles and camera effects.
//
//   This file is part of Meritous and is distributed under the GNU GPL v3
//   (see gpl.txt).
//

#ifndef GFX_H
#define GFX_H

#include <SDL.h>
#include "compat.h"

#define SCREEN_H 480
#define MIN_SCREEN_W 640
#define MAX_SCREEN_W 1104

/* Width of the gameplay screen in game pixels. 640 in 4:3, wider in
   widescreen. Always a multiple of 8. Only changes between frames. */
extern int SCREEN_W;
/* The world layer (map, sprites, lights) can be larger than the screen when
   the view is zoomed out, so world drawing uses WORLD_W x WORLD_H; the HUD
   and menus keep SCREEN_W x SCREEN_H. The camera is centred in the world
   layer. */
#define ZOOM_MIN 0.6f
#define ZOOM_MAX 2.5f
#define MAX_WORLD_W 1856
#define MAX_WORLD_H 832
extern int WORLD_W, WORLD_H;

/* Current 8-bit draw target (the world layer, the UI layer or the
   640x480 "classic" surface used by menus and cutscenes). */
extern SDL_Surface *screen;

/* What the pixels being drawn are. Used by the enhanced renderer. */
enum {
	LAYER_WORLD = 0,     /* floors and walls: lit, shadowed, bump mapped */
	LAYER_SPRITE = 1,    /* characters: lit, cast drop shadows            */
	LAYER_EMISSIVE = 2,  /* bullets, psi arcs, effects: glow, no lighting */
	LAYER_UI = 3,        /* HUD / text: drawn on top, unaffected          */
	LAYER_GEM = 4        /* psi crystals: glow in the chosen crystal colour */
};

typedef struct {
	int enhanced;    /* 0 = classic look, 1 = lighting, shadows, bloom    */
	int effects;     /* particles, screen shake, shockwaves               */
	int crt;         /* scanline filter                                    */
	int fullscreen;
	int widescreen;
	int vsync;
	int music_volume;   /* 0..10 */
	int sound_volume;   /* 0..10 */
	int theme;       /* lighting theme (theme.h), enhanced mode only      */
	int raytrace;    /* ray traced bounce light / soft shadows / reflections */
	int models;      /* 3D models instead of sprites (enhanced mode only)  */
	int zoom;        /* game view zoom in percent (- / = / mouse wheel)    */
	int gem_col;     /* psi crystal colour (GFX_GemColour), 0 = original   */
	int models_off;  /* M3D_* parts left as sprites while 3D models are on */
	int psi_pull;    /* QoL: charging the circuit pulls in nearby crystals */
	int autoplay;    /* the autoplay bot is playing (not saved)            */
	int ap_goal;     /* autoplay goal (AP_GOAL_*) and tactics (AP_*)       */
	int ap_style;
	int ap_button;   /* touch: an AUTO button toggles autoplay in play     */
} GfxSettings;

extern GfxSettings gfx_cfg;
extern int gfx_has_gl;   /* 0 if we fell back to the plain SDL renderer */

void GFX_Init(int force_fullscreen);
void GFX_Shutdown();
void GFX_LoadConfig();
void GFX_SaveConfig();
void GFX_ApplySettings();   /* after changing gfx_cfg */

void GFX_SetPalette(const SDL_Color *pal);
void GFX_PalRGB(int idx, float *r, float *g, float *b);

void GFX_SetLayer(int layer);
int  GFX_GetLayer();

/* 1: draw to the 640x480 classic surface (menus, cutscenes); shown
   pillarboxed. 0: back to the widescreen world + UI layers. */
void GFX_Classic43(int on);
/* A dimmed 640x480 copy of the centre of the last game frame, as a backdrop
   for menus opened during play. The caller frees it. */
SDL_Surface *GFX_SnapshotWorld43();
/* View zoom (- / = keys and the mouse wheel, handled in GFX_HandleEvent). */
void  GFX_ZoomBy(float f);
void  GFX_PinchZoom(float f);   /* touch pinch: only where zooming is allowed */
void  GFX_SetZoomEnabled(int on);   /* the game turns it on during play */
float GFX_Zoom();

/* Psi crystal colours (Options -> Crystal colour). */
#define GEM_COLOURS 8
extern const char *gem_col_names[GEM_COLOURS];
/* The current crystal colour; returns 0 for the original look. */
int GFX_GemColour(float *r, float *g, float *b);

/* Enhanced automap (gfxmap.inl), enhanced graphics only. */
typedef struct {
	float cx, cy;        /* map centre, tiles */
	float scale;         /* UI pixels per tile */
	float px, py;        /* player, tiles */
	float pangle;        /* player facing, radians (0 = right, y down) */
	int rect[4];         /* map area, UI pixels: x, y, w, h */
	int inset[4];        /* whole-dungeon overview panel (w 0: none) */
	float inset_map[3];  /* tiles shown in it: x0, y0, size */
	int panel[4];        /* dark backing panel for the overview and legend */
	int hl_room[4];      /* flashing room, tiles (teleport target; w 0: none) */
	int cur_room[4];     /* the player's room, tiles */
	int legend[3];       /* legend icon column: x, first row y, row height */
} GfxMapView;
int   GFX_MapAvailable();
void  GFX_MapUpload(const Uint8 *cls_rgba, const Uint8 *mask_rg);   /* 512x512 */
void  GFX_MapShow(const GfxMapView *v);    /* call every frame the map is open */
float GFX_MapZoom();                       /* eased map zoom (1 = 8 px per tile) */
void  GFX_MapResetZoom();
int  GFX_IsClassic43();

/* X offset that centres a 640-wide layout on the current screen. */
int  GFX_UIX();

/* Called by the primitive drawing routines after they touch pixels. */
void GFX_MarkRect(int x, int y, int w, int h);
void GFX_MarkPixel(int x, int y);

/* Per-frame description of the world view, for the lighting pass. */
void GFX_SetWorldView(int scroll_x, int scroll_y, int lit, float dim);
void GFX_SetWallGrid(int tx0, int ty0, int w, int h, const unsigned char *walls);
void GFX_ClearLights();
void GFX_AddLight(float wx, float wy, float radius, float r, float g, float b, int shadow);
/* same, at a height above the floor (used by the 3D renderer; default 20) */
void GFX_AddLightZ(float wx, float wy, float wz, float radius, float r, float g, float b, int shadow);
int  GFX_NumLights();
void GFX_SetAmbient(float amount, float r, float g, float b);
void GFX_SetShadowCaster(float wx, float wy);

/* Camera / post effects (world space positions). */
void GFX_SetShake(float dx, float dy);
void GFX_SetShockwaves(int n, const float *data); /* n * (x, y, radius, strength, width) */
void GFX_SetHurt(float amount);
void GFX_SetFlash(float r, float g, float b, float amount);

/* Particles: filled by fx.c each frame. Positions in world pixels
   (or screen pixels when screen_space is set). */
void GFX_BeginParticles(int screen_space);
void GFX_PushParticle(float x, float y, float size, float r, float g, float b, float a);

void GFX_Toast(const char *msg);

/* Enhanced-only features: these return 0 unless enhanced graphics (and
   OpenGL) are on, whatever the settings say. */
int  GFX_ThemeActive();         /* the theme in effect (0 = default)       */
int  GFX_RaytraceActive();
int  GFX_ModelsActive();        /* 3D models / walls replace the sprites   */
/* the parts of the 3D mode, each can be turned off in Options -> 3D models */
#define M3D_WALLS     1
#define M3D_PLAYER    2
#define M3D_MONSTERS  4
#define M3D_BOSSES    8
#define M3D_CRYSTALS 16
#define M3D_OBJECTS  32
#define M3D_COMPASS  64
#define M3D_SHIELD  128
#define M3D_PARTS     8
#define M3D_ALL     255
/* 3D on (and not in the classic 4:3 view) and this part shown as a model */
int  GFX_Model3D(int part);
/* window (mouse) coordinates -> UI layer coordinates (640x480 in menus) */
void GFX_MouseToUI(int wx, int wy, int *ux, int *uy);
int  GFX_AnimActive();          /* extra 2D sprite animation (no 3D)       */

/* Tile map around the view for the 3D walls: tile index per cell and
   flags (1 = fogged: outside the player's room, 2 = unexplored) and
   height in pixels (0 = floor). Same rectangle as the wall grid. */
void GFX_SetTileGrid(const unsigned char *tiles, const unsigned char *flags, const unsigned char *heights);

/* 3D model parts, pushed every frame by models.c (world pixels; z up). */
enum { PRIM_SPHERE = 0, PRIM_BOX, PRIM_CYL, PRIM_CONE, PRIM_TORUS, PRIM_OCTA, PRIM_PYR3, PRIM_COUNT };
/* m: 3x4 row-major affine transform (unit primitive -> world).
   palv: grey level looked up in the room palette (0..1); tint multiplies it.
   emis: self illumination; gloss: 0..1 specular; rim: aura rim glow. */
/* 1: parts pushed from now on cast no shadow (overlays such as the compass) */
void GFX_PartNoShadow(int on);
void GFX_PushPart(int prim, const float *m, float palv, float tr, float tg, float tb,
                  float emis, float gloss, float rim);


/* Window events (resize, fullscreen, F-keys). Returns 1 if consumed. */
int  GFX_HandleEvent(SDL_Event *e);

void GFX_Present();

#endif
