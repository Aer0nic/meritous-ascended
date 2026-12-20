//
//   gfx.c
//
//   Modern presentation layer for Meritous.
//
//   The game still draws into 8-bit surfaces exactly as it always did.
//   This module owns those surfaces and turns them into the final image:
//
//     * world layer  (W x 480, 8-bit)  + per-pixel material mask
//     * UI layer     (W x 480, 8-bit)  + coverage mask
//     * classic layer (640 x 480, 8-bit) for menus and cutscenes
//
//   Classic mode: palette lookup + crisp scaling (+ optional scanlines).
//   Enhanced mode: dynamic 2D lights with soft ray-traced shadows against
//   the tile map, bump mapping derived from the greyscale art, ambient
//   occlusion, sprite drop shadows, shockwave distortion, HDR bloom,
//   tone mapping, vignette and film grain.
//
//   This file is part of Meritous and is distributed under the GNU GPL v3
//   (see gpl.txt).
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define COMPAT_NO_IMG_OVERRIDE
#define COMPAT_NO_BLIT_OVERRIDE
#include <SDL.h>
#include <SDL_image.h>
#ifdef __ANDROID__
#include <SDL_opengles2.h>
#include <GLES3/gl3.h>
#else
#include <SDL_opengl.h>
#endif
#include "gfx.h"
#include "input.h"
#include "touch.h"
#include "theme.h"

#ifndef GL_PROGRAM_POINT_SIZE
#define GL_PROGRAM_POINT_SIZE 0x8642
#endif
#ifndef GL_HALF_FLOAT
#define GL_HALF_FLOAT 0x140B
#endif

/* from levelblit.c */
void draw_text(int x, int y, char *str, Uint8 tcol);
void DrawRect(int x, int y, int w, int h, unsigned char c);

typedef struct { GLuint tex, fbo; int w, h; } Target;

/* ------------------------------------------------------------------ */
/* public state                                                         */
/* ------------------------------------------------------------------ */

int SCREEN_W = 640;
int WORLD_W = 640, WORLD_H = SCREEN_H;
static float zoom_cur = 1.0f, zoom_tgt = 1.0f;
static int zoom_dir = 0;          /* held - / = key: -1 out, +1 in */
static int zoom_ok = 0;           /* zoom only during gameplay with GL */
SDL_Surface *screen = NULL;
GfxSettings gfx_cfg = { 1, 1, 0, 0, 1, 0, 8, 8, 0, 0, 0, .ap_style = 1, .ap_button = 1 };
int gfx_has_gl = 0;

/* ------------------------------------------------------------------ */
/* private state                                                        */
/* ------------------------------------------------------------------ */

static SDL_Window *win = NULL;
static SDL_GLContext glctx = NULL;
static SDL_Renderer *ren = NULL;
static SDL_Texture *rtex = NULL;
static int rtex_w = 0, rtex_h = 0;

static SDL_Surface *s_world = NULL, *s_ui = NULL, *s_classic = NULL;
static Uint8 *m_world = NULL, *m_ui = NULL;
/* 3D mode: sprites and effects are drawn here instead of into the world
   layer, so the floor stays clean; shown as a layer floating above it. */
static SDL_Surface *s_float = NULL;
static Uint8 *m_float = NULL;
static int float_used = 0;
static Uint8 *upload_buf = NULL;
static Uint32 *rgb_buf = NULL;
static SDL_Palette *grey_pal = NULL;

static int classic43 = 0;
static int cur_layer = LAYER_WORLD;
static int pending_w = 0;

static SDL_Color phys_pal[256];

static char toast_msg[128] = "";
static int toast_timer = 0;

/* world view / lighting description */
#define MAX_LIGHTS 256
static int view_sx = 0, view_sy = 0, view_lit = 0;
static float view_dim = 0.0f;
static int grid_tx0 = 0, grid_ty0 = 0, grid_w = 0, grid_h = 0;
static unsigned char grid_data[128 * 64];
static int grid_dirty = 0;
static int n_lights = 0;
static float light_pos[MAX_LIGHTS * 4];
static float light_col[MAX_LIGHTS * 4];
static float light_z[MAX_LIGHTS * 4];   /* height above the floor (3D) */
static unsigned char tile_grid[128 * 64], tile_flags[128 * 64], hgt_grid[128 * 64];
static int tile_grid_ok = 0;
static float ambient[3] = { 0.4f, 0.4f, 0.4f };
static float caster_x = 0, caster_y = 0;

static float shake_x = 0, shake_y = 0;
static int n_waves = 0;
static float wave_data[6 * 5];
static float hurt_amt = 0;
static float flash_col[4] = { 0, 0, 0, 0 };

#define MAX_PARTICLES 6000
static float part_buf[MAX_PARTICLES * 8];
static int n_part = 0;
static int part_screen_space = 0;

static Uint32 frame_counter = 0;

/* Automated test mode: MERITOUS_SCRIPT="frame:key:1;frame:key:0;frame:shot:name;..."
   injects key events and writes screenshots (BMP) without touching the
   desktop (the window stays hidden). MERITOUS_SHOT_DIR sets the folder. */
typedef struct { int frame; char what[32]; int arg; int rel; } ScriptEv;
static int game_frame0 = -1;
static int ScriptFrame(ScriptEv *e)
{
	if (!e->rel) return e->frame;
	if (game_frame0 < 0) return -1000000;
	return e->frame + game_frame0;
}
static ScriptEv script[256];
static int n_script = 0;
static int test_mode = 0;
static Target tg_capture;
static void ScriptParse(const char *s)
{
	while (s && *s && n_script < 256) {
		ScriptEv *e = &script[n_script];
		e->arg = 0;
		e->rel = 0;
		if (*s == 'g') { e->rel = 1; s++; }
		if (sscanf(s, "%d:%31[^:;]:%d", &e->frame, e->what, &e->arg) >= 2 ||
		    sscanf(s, "%d:%31[^:;]", &e->frame, e->what) == 2) {
			n_script++;
		}
		s = strchr(s, ';');
		if (s) s++;
	}
}

/* ------------------------------------------------------------------ */
/* OpenGL loader (no external dependency)                               */
/* ------------------------------------------------------------------ */

#ifndef APIENTRY
#define APIENTRY
#endif

#define GL_FUNCS(X) \
	X(void, GenTextures, (GLsizei n, GLuint *t)) \
	X(void, DeleteTextures, (GLsizei n, const GLuint *t)) \
	X(void, BindTexture, (GLenum target, GLuint t)) \
	X(void, TexImage2D, (GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *)) \
	X(void, TexSubImage2D, (GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, const void *)) \
	X(void, TexParameteri, (GLenum, GLenum, GLint)) \
	X(void, PixelStorei, (GLenum, GLint)) \
	X(void, ActiveTexture, (GLenum)) \
	X(void, Viewport, (GLint, GLint, GLsizei, GLsizei)) \
	X(void, ClearColor, (GLfloat, GLfloat, GLfloat, GLfloat)) \
	X(void, Clear, (GLbitfield)) \
	X(void, Enable, (GLenum)) \
	X(void, Disable, (GLenum)) \
	X(void, BlendFunc, (GLenum, GLenum)) \
	X(void, DrawArrays, (GLenum, GLint, GLsizei)) \
	X(GLenum, GetError, (void)) \
	X(const GLubyte *, GetString, (GLenum)) \
	X(GLuint, CreateShader, (GLenum)) \
	X(void, ShaderSource, (GLuint, GLsizei, const GLchar *const *, const GLint *)) \
	X(void, CompileShader, (GLuint)) \
	X(void, GetShaderiv, (GLuint, GLenum, GLint *)) \
	X(void, GetShaderInfoLog, (GLuint, GLsizei, GLsizei *, GLchar *)) \
	X(void, DeleteShader, (GLuint)) \
	X(GLuint, CreateProgram, (void)) \
	X(void, AttachShader, (GLuint, GLuint)) \
	X(void, LinkProgram, (GLuint)) \
	X(void, GetProgramiv, (GLuint, GLenum, GLint *)) \
	X(void, GetProgramInfoLog, (GLuint, GLsizei, GLsizei *, GLchar *)) \
	X(void, UseProgram, (GLuint)) \
	X(GLint, GetUniformLocation, (GLuint, const GLchar *)) \
	X(void, Uniform1i, (GLint, GLint)) \
	X(void, Uniform2i, (GLint, GLint, GLint)) \
	X(void, Uniform1f, (GLint, GLfloat)) \
	X(void, Uniform2f, (GLint, GLfloat, GLfloat)) \
	X(void, Uniform3f, (GLint, GLfloat, GLfloat, GLfloat)) \
	X(void, Uniform4f, (GLint, GLfloat, GLfloat, GLfloat, GLfloat)) \
	X(void, Uniform4fv, (GLint, GLsizei, const GLfloat *)) \
	X(void, GenVertexArrays, (GLsizei, GLuint *)) \
	X(void, BindVertexArray, (GLuint)) \
	X(void, GenBuffers, (GLsizei, GLuint *)) \
	X(void, BindBuffer, (GLenum, GLuint)) \
	X(void, BufferData, (GLenum, GLsizeiptr, const void *, GLenum)) \
	X(void, EnableVertexAttribArray, (GLuint)) \
	X(void, VertexAttribPointer, (GLuint, GLint, GLenum, GLboolean, GLsizei, const void *)) \
	X(void, GenFramebuffers, (GLsizei, GLuint *)) \
	X(void, DeleteFramebuffers, (GLsizei, const GLuint *)) \
	X(void, BindFramebuffer, (GLenum, GLuint)) \
	X(void, FramebufferTexture2D, (GLenum, GLenum, GLenum, GLuint, GLint)) \
	X(GLenum, CheckFramebufferStatus, (GLenum)) \
	X(void, ReadPixels, (GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *)) \
	X(void, DrawBuffers, (GLsizei, const GLenum *)) \
	X(void, VertexAttribDivisor, (GLuint, GLuint)) \
	X(void, DrawArraysInstanced, (GLenum, GLint, GLsizei, GLsizei)) \
	X(void, DepthFunc, (GLenum)) \
	X(void, DepthMask, (GLboolean)) \
	X(void, Uniform3fv, (GLint, GLsizei, const GLfloat *)) \
	X(void, Finish, (void))

#define X(ret, name, args) typedef ret (APIENTRY *PFNQ_##name) args; static PFNQ_##name q##name = NULL;
GL_FUNCS(X)
#undef X

static int GL_Load()
{
	int ok = 1;
#define X(ret, name, args) \
	q##name = (PFNQ_##name)SDL_GL_GetProcAddress("gl" #name); \
	if (q##name == NULL) { fprintf(stderr, "meritous: missing GL function gl%s\n", #name); ok = 0; }
	GL_FUNCS(X)
#undef X
	return ok;
}

/* ------------------------------------------------------------------ */
/* shaders                                                              */
/* ------------------------------------------------------------------ */

static const char *vs_full =
	"#version 330 core\n"
	"out vec2 vUV;\n"
	"void main(){\n"
	"  vec2 p = vec2(float((gl_VertexID<<1)&2), float(gl_VertexID&2));\n"
	"  vUV = p;\n"
	"  gl_Position = vec4(p*2.0-1.0, 0.0, 1.0);\n"
	"}\n";

/* --- lightmap: soft ray-traced shadows against the tile grid --- */
static const char *fs_light =
	"#version 330 core\n"
	"out vec4 oCol;\n"
	"uniform sampler2D uWalls;\n"
	"uniform sampler2D uLights;\n"   /* row 0: x, y, radius, shadow; row 1: r, g, b, jitter */
	"uniform vec2 uGridOrigin;\n"
	"uniform ivec2 uGridSize;\n"
	"uniform vec2 uScroll;\n"
	"uniform float uScale;\n"
	"uniform int uNumLights;\n"
	"uniform float uFrame;\n"
	"uniform float uTime;\n"
	"uniform int uRT;\n"             /* ray tracing: more shadow rays */
	"uniform vec3 uSun;\n"           /* direction to the moon (xy), strength */
	"uniform vec3 uSunCol;\n"
	"uniform vec4 uWallGlow;\n"      /* rgb, strength: the walls give off light */
	"uniform int uWallFx;\n"
	"float wallAt(ivec2 c){\n"
	"  if (c.x < 0 || c.y < 0 || c.x >= uGridSize.x || c.y >= uGridSize.y) return 0.0;\n"
	"  return texelFetch(uWalls, c, 0).r;\n"
	"}\n"
	"float ign(vec2 p){ return fract(52.9829189*fract(dot(p, vec2(0.06711056,0.00583715)))); }\n"
	"float trace(vec2 a, vec2 b){\n"
	"  vec2 pa = a/32.0, pb = b/32.0;\n"
	"  ivec2 cell = ivec2(floor(pa));\n"
	"  ivec2 endc = ivec2(floor(pb));\n"
	"  if (cell == endc) return 1.0;\n"
	"  vec2 d = pb - pa;\n"
	"  ivec2 stp = ivec2(d.x >= 0.0 ? 1 : -1, d.y >= 0.0 ? 1 : -1);\n"
	"  vec2 inv = 1.0/max(abs(d), vec2(1e-6));\n"
	"  vec2 tMax = vec2(\n"
	"    (d.x >= 0.0 ? (float(cell.x)+1.0-pa.x) : (pa.x-float(cell.x))) * inv.x,\n"
	"    (d.y >= 0.0 ? (float(cell.y)+1.0-pa.y) : (pa.y-float(cell.y))) * inv.y);\n"
	"  float t = 0.0;\n"
	"  for (int i = 0; i < 40; i++) {\n"
	"    if (tMax.x < tMax.y) { cell.x += stp.x; t = tMax.x; tMax.x += inv.x; }\n"
	"    else { cell.y += stp.y; t = tMax.y; tMax.y += inv.y; }\n"
	"    if (cell == endc) {\n"
	"      if (wallAt(endc) > 0.5) {\n"
	"        float depth = (1.0 - t) * length(b - a);\n"
	"        return exp(-depth / 7.0);\n"
	"      }\n"
	"      return 1.0;\n"
	"    }\n"
	"    if (t >= 1.0) return 1.0;\n"
	"    if (wallAt(cell) > 0.5) return 0.0;\n"
	"  }\n"
	"  return 1.0;\n"
	"}\n"
	"void main(){\n"
	"  vec2 sp = gl_FragCoord.xy * uScale;\n"
	"  vec2 gp = uScroll + sp - uGridOrigin;\n"
	"  ivec2 myCell = ivec2(floor(gp/32.0));\n"
	"  float myWall = wallAt(myCell);\n"
	"  float n = ign(gl_FragCoord.xy + vec2(uFrame*5.588238, uFrame*3.1));\n"
	"  vec3 acc = vec3(0.0);\n"
	"  int nsh = uRT == 1 ? 4 : 2;\n"
	"  for (int i = 0; i < uNumLights; i++) {\n"
	"    vec4 P = texelFetch(uLights, ivec2(i, 0), 0);\n"
	"    vec4 C = texelFetch(uLights, ivec2(i, 1), 0);\n"
	"    vec2 lp = P.xy - uGridOrigin;\n"
	"    float r = P.z;\n"
	"    vec2 dv = gp - lp;\n"
	"    float d2 = dot(dv, dv);\n"
	"    if (d2 >= r*r) continue;\n"
	"    float att = 1.0 - d2/(r*r); att *= att;\n"
	"    float vis = 1.0;\n"
	"    if (P.w > 0.5) {\n"
	"      vis = 0.0;\n"
	"      for (int k = 0; k < nsh; k++) {\n"
	"        float ang = (n + float(k) / float(nsh)) * 6.2831853;\n"
	"        float rr = uRT == 1 ? sqrt(fract(n * 7.31 + float(k) * 0.618)) : 1.0;\n"
	"        vec2 j = vec2(cos(ang), sin(ang)) * C.a * rr;\n"
	"        vis += trace(lp + j, gp);\n"
	"      }\n"
	"      vis /= float(nsh);\n"
	"      if (myWall > 0.5) vis = mix(0.35, 0.8, vis);\n"
	"    }\n"
	"    acc += C.rgb * att * vis;\n"
	"  }\n"
	"  if (uSun.z > 0.0 && (myWall < 0.5 || myWall > 0.9)) {\n"
	"    float ang = n * 6.2831853;\n"
	"    vec2 j = vec2(cos(ang), sin(ang)) * 14.0;\n"
	"    float sv = trace(gp + uSun.xy * 260.0 + j, gp);\n"
	"    if (myWall > 0.5) sv = mix(0.5, 1.0, sv);\n"
	"    acc += uSunCol * uSun.z * sv;\n"
	"  }\n"
	"  float ao = 1.0;\n"
	"  float occ = 0.0, occ2 = 0.0;\n"
	"  for (int k = 0; k < 8; k++) {\n"
	"    float a = float(k)*0.785398 + n*0.7;\n"
	"    vec2 o = vec2(cos(a), sin(a));\n"
	"    occ += texture(uWalls, ((gp + o*13.0)/32.0) / vec2(uGridSize)).r;\n"
	"    occ2 += texture(uWalls, ((gp + o*30.0)/32.0) / vec2(uGridSize)).r;\n"
	"  }\n"
	"  occ /= 8.0; occ2 /= 8.0;\n"
	"  if (myWall < 0.5) ao = 1.0 - smoothstep(0.02, 0.55, occ) * 0.55;\n"
	"  if (uWallGlow.a > 0.0 && myWall < 0.5) {\n"
	"    vec2 wp = gp + uGridOrigin;\n"
	"    occ = 0.0; occ2 = 0.0;\n"
	"    for (int k = 0; k < 8; k++) {\n"
	"      float a = float(k)*0.785398 + n*0.7;\n"
	"      vec2 o = vec2(cos(a), sin(a));\n"
	"      occ += wallAt(ivec2(floor((gp + o*13.0)/32.0))) > 0.9 ? 1.0 : 0.0;\n"
	"      occ2 += wallAt(ivec2(floor((gp + o*30.0)/32.0))) > 0.9 ? 1.0 : 0.0;\n"
	"    }\n"
	"    occ /= 8.0; occ2 /= 8.0;\n"
	"    float pulse = uWallFx == 4 ? 0.6 + 0.4 * sin(dot(wp, vec2(0.021, 0.017)) - uTime * 2.6) : 0.85 + 0.15 * sin(uTime * 0.7 + wp.x * 0.01);\n"
	"    acc += uWallGlow.rgb * uWallGlow.a * (occ * 0.9 + occ2 * 0.5) * pulse;\n"
	"  }\n"
	"  oCol = vec4(acc, ao);\n"
	"}\n";

/* --- ray traced bounce light for the 2D renderer: rays from every point
       through the tile grid pick up the light falling on the walls they hit.
       Accumulated over frames (re-projected as the view scrolls). --- */
static const char *fs_gi2d =
	"#version 330 core\n"
	"out vec4 oCol;\n"
	"uniform sampler2D uWalls;\n"
	"uniform sampler2D uLight;\n"
	"uniform sampler2D uPrev;\n"
	"uniform vec2 uGridOrigin;\n"
	"uniform ivec2 uGridSize;\n"
	"uniform vec2 uScroll;\n"
	"uniform vec2 uScreen;\n"
	"uniform float uScale;\n"
	"uniform vec2 uShift;\n"
	"uniform int uReset;\n"
	"uniform float uFrame;\n"
	"float wallAt(ivec2 c){\n"
	"  if (c.x < 0 || c.y < 0 || c.x >= uGridSize.x || c.y >= uGridSize.y) return 1.0;\n"
	"  return texelFetch(uWalls, c, 0).r;\n"
	"}\n"
	"float ign(vec2 p){ return fract(52.9829189*fract(dot(p, vec2(0.06711056,0.00583715)))); }\n"
	"float hitT(vec2 a, vec2 b){\n"
	"  vec2 pa = a/32.0, pb = b/32.0;\n"
	"  ivec2 cell = ivec2(floor(pa));\n"
	"  vec2 d = pb - pa;\n"
	"  ivec2 stp = ivec2(d.x >= 0.0 ? 1 : -1, d.y >= 0.0 ? 1 : -1);\n"
	"  vec2 inv = 1.0/max(abs(d), vec2(1e-6));\n"
	"  vec2 tMax = vec2(\n"
	"    (d.x >= 0.0 ? (float(cell.x)+1.0-pa.x) : (pa.x-float(cell.x))) * inv.x,\n"
	"    (d.y >= 0.0 ? (float(cell.y)+1.0-pa.y) : (pa.y-float(cell.y))) * inv.y);\n"
	"  for (int i = 0; i < 24; i++) {\n"
	"    float t;\n"
	"    if (tMax.x < tMax.y) { cell.x += stp.x; t = tMax.x; tMax.x += inv.x; }\n"
	"    else { cell.y += stp.y; t = tMax.y; tMax.y += inv.y; }\n"
	"    if (t >= 1.0) return -1.0;\n"
	"    if (wallAt(cell) > 0.5) return t;\n"
	"  }\n"
	"  return -1.0;\n"
	"}\n"
	"void main(){\n"
	"  vec2 sp = gl_FragCoord.xy * uScale;\n"
	"  vec2 gp = uScroll + sp - uGridOrigin;\n"
	"  vec3 rad = vec3(0.0);\n"
	"  if (wallAt(ivec2(floor(gp/32.0))) < 0.5) {\n"
	"    float n = ign(gl_FragCoord.xy + vec2(uFrame*5.588238, uFrame*3.1));\n"
	"    for (int k = 0; k < 8; k++) {\n"
	"      float a = (float(k) + n) * 0.785398;\n"
	"      vec2 dir = vec2(cos(a), sin(a));\n"
	"      vec2 b = gp + dir * 300.0;\n"
	"      float t = hitT(gp, b);\n"
	"      if (t < 0.0) continue;\n"
	"      float dist = t * 300.0;\n"
	"      vec2 hp = gp + dir * max(dist - 3.0, 0.0) + uGridOrigin - uScroll;\n"
	"      vec2 uv = hp / uScreen;\n"
	"      if (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0) continue;\n"
	"      vec3 L = texture(uLight, uv).rgb;\n"
	"      rad += L * 0.55 / (1.0 + dist / 140.0);\n"
	"    }\n"
	"    rad /= 8.0;\n"
	"  }\n"
	"  vec2 puv = (sp + uShift) / uScreen;\n"
	"  if (uReset == 0 && puv.x >= 0.0 && puv.y >= 0.0 && puv.x <= 1.0 && puv.y <= 1.0)\n"
	"    rad = mix(texture(uPrev, puv).rgb, rad, 0.15);\n"
	"  oCol = vec4(rad, 1.0);\n"
	"}\n";

/* --- composite: albedo x light, bump, drop shadows, distortion --- */
static const char *fs_comp =
	"#version 330 core\n"
	"out vec4 oCol;\n"
	"uniform sampler2D uWorld;\n"
	"uniform sampler2D uPal;\n"
	"uniform sampler2D uLight;\n"
	"uniform vec2 uScreen;\n"
	"uniform int uLit;\n"
	"uniform vec2 uShake;\n"
	"uniform int uNumWaves;\n"
	"uniform vec4 uWave[6];\n"
	"uniform vec4 uWave2[6];\n"
	"uniform vec3 uAmbient;\n"
	"uniform float uDim;\n"
	"uniform vec2 uCaster;\n"
	"uniform int uNumBL;\n"
	"uniform vec4 uBLPos[8];\n"
	"uniform vec4 uBLCol[8];\n"
	"uniform float uBump;\n"
	"uniform vec2 uScroll;\n"
	"uniform float uTime;\n"
	"uniform int uFloorFx;\n"
	"uniform float uFloorK;\n"
	"uniform float uDesat;\n"
	"uniform sampler2D uWalls;\n"
	"uniform vec2 uGridOrigin;\n"
	"uniform ivec2 uGridSize;\n"
	"uniform sampler2D uGI;\n"
	"uniform float uGIk;\n"
	"uniform vec4 uGem;\n"
	"uniform float uEmisK;\n"
	"uniform sampler2D uFloat;\n"
	"uniform int uUseFloat;\n"
	"ivec2 cl(ivec2 p){ return clamp(p, ivec2(0), ivec2(uScreen) - 1); }\n"
	"float h21(vec2 p){ vec3 p3 = fract(vec3(p.xyx) * 0.1031); p3 += dot(p3, p3.yzx + 33.33); return fract((p3.x + p3.y) * p3.z); }\n"
	"float vnoise(vec2 p){ vec2 i = floor(p), f = fract(p); f = f*f*(3.0-2.0*f);\n"
	"  return mix(mix(h21(i), h21(i+vec2(1,0)), f.x), mix(h21(i+vec2(0,1)), h21(i+vec2(1,1)), f.x), f.y); }\n"
	"float wallW(vec2 wp){ ivec2 c = ivec2(floor((wp - uGridOrigin)/32.0));\n"
	"  if (c.x < 0 || c.y < 0 || c.x >= uGridSize.x || c.y >= uGridSize.y) return 0.0; return texelFetch(uWalls, c, 0).r; }\n"
	"vec3 floorFx(vec2 wp, vec3 alb, vec3 L){\n"
	"  float w = wallW(wp);\n"
	"  float lum = dot(alb, vec3(0.3, 0.59, 0.11));\n"
	"  if (uFloorFx == 1 && w < 0.5) {\n"
	"    float n1 = vnoise(wp*0.028), n2 = vnoise(wp*0.071 + 7.0);\n"
	"    float c = smoothstep(0.92, 0.99, 1.0 - abs(n1*2.0 - 1.0)) + 0.6*smoothstep(0.94, 0.995, 1.0 - abs(n2*2.0 - 1.0));\n"
	"    float pulse = 0.65 + 0.35*sin(uTime*1.4 + n1*9.0 + wp.x*0.01);\n"
	"    return vec3(1.0, 0.33, 0.05) * c * pulse * 1.4;\n"
	"  }\n"
	"  if (uFloorFx == 2 && w < 0.5) {\n"
	"    vec2 cell = floor(wp/3.0);\n"
	"    float h = h21(cell);\n"
	"    if (h > 0.965) {\n"
	"      float tw = pow(max(sin(uTime*2.5 + h*311.0), 0.0), 18.0);\n"
	"      return vec3(0.8, 0.9, 1.0) * tw * (dot(L, vec3(0.33)) + 0.25) * 2.2;\n"
	"    }\n"
	"    return vec3(0.0);\n"
	"  }\n"
	"  if (uFloorFx == 3 && w < 0.5) {\n"
	"    float nw = 0.0;\n"
	"    for (int k = 0; k < 4; k++) { float a = float(k)*1.5708; nw += wallW(wp + vec2(cos(a), sin(a))*12.0); }\n"
	"    nw = clamp(nw, 0.0, 1.0);\n"
	"    vec2 g = wp/5.0; vec2 cell = floor(g);\n"
	"    float h = h21(cell);\n"
	"    vec2 c = vec2(h21(cell+3.1), h21(cell+7.7))*0.6 + 0.2;\n"
	"    float d = length(fract(g) - c);\n"
	"    float spot = (h > 1.0 - 0.6*nw) ? smoothstep(0.38, 0.05, d) : 0.0;\n"
	"    float pulse = 0.6 + 0.4*sin(uTime*1.1 + h*40.0);\n"
	"    return mix(vec3(0.1, 1.0, 0.6), vec3(0.3, 0.7, 1.0), fract(h*13.0)) * spot * pulse * 1.3;\n"
	"  }\n"
	"  if (uFloorFx == 4 && w > 0.9 && lum > 0.015) {\n"
	"    float v = 1.0 - abs(vnoise(wp*0.055)*2.0 - 1.0);\n"
	"    float v2 = 1.0 - abs(vnoise(wp*0.13 + 3.0)*2.0 - 1.0);\n"
	"    float vein = smoothstep(0.86, 0.985, v) + 0.5*smoothstep(0.9, 0.99, v2);\n"
	"    float flow = 0.5 + 0.5*sin(dot(wp, vec2(0.045, 0.032)) - uTime*3.2);\n"
	"    return vec3(0.25, 0.7, 1.0) * vein * (0.35 + 1.8*flow*flow);\n"
	"  }\n"
	"  return vec3(0.0);\n"
	"}\n"
	"vec3 pal(float v){ return texelFetch(uPal, ivec2(int(v*255.0+0.5), 0), 0).rgb; }\n"
	"float hAt(ivec2 p){ return texelFetch(uWorld, cl(p), 0).r; }\n"
	"float isSprite(vec2 p){ return abs(texelFetch(uWorld, cl(ivec2(floor(p))), 0).g*255.0 - 1.0) < 0.5 ? 1.0 : 0.0; }\n"
	"void main(){\n"
	"  vec2 sp = gl_FragCoord.xy;\n"
	"  vec2 disp = vec2(0.0);\n"
	"  for (int i = 0; i < uNumWaves; i++) {\n"
	"    vec2 dv = sp - uWave[i].xy;\n"
	"    float d = length(dv);\n"
	"    float k = (d - uWave[i].z) / uWave2[i].x;\n"
	"    disp -= dv / max(d, 1.0) * exp(-k*k) * uWave[i].w;\n"
	"  }\n"
	"  vec2 s = sp + uShake + disp;\n"
	"  ivec2 ip = cl(ivec2(floor(s)));\n"
	"  vec2 wm = texelFetch(uWorld, ip, 0).rg;\n"
	"  if (uUseFloat == 1) { vec2 fv = texelFetch(uFloat, ip, 0).rg; if (fv.g > 0.002) wm = fv; }\n"
	"  vec3 alb = pow(pal(wm.r), vec3(2.2));\n"
	"  int mat = int(wm.g*255.0 + 0.5);\n"
	"  if (mat == 4) {\n"      /* psi crystal: original look, or the chosen colour */
	"    if (uGem.a < 0.5) mat = 2;\n"
	"    else {\n"
	"      float v = wm.r;\n"
	"      vec3 gc = pow(uGem.rgb, vec3(2.2)) * (0.35 + 1.6 * v) + vec3(1.0) * smoothstep(0.85, 1.0, v) * 0.6;\n"
	"      oCol = vec4(gc * (uLit == 1 ? 1.5 * uEmisK : 1.0) * (1.0 - uDim), 1.0);\n"
	"      return;\n"
	"    }\n"
	"  }\n"
	"  if (mat != 2) alb = mix(alb, vec3(dot(alb, vec3(0.3, 0.59, 0.11))), uDesat);\n"
	"  if (uLit == 0) { oCol = vec4(alb * (1.0 - uDim), 1.0); return; }\n"
	"  vec3 col;\n"
	"  if (mat == 2) {\n"
	"    col = alb * 1.2 * uEmisK;\n"
	"  } else {\n"
	"    vec4 L = texture(uLight, s / uScreen);\n"
	"    vec3 light;\n"
	"    if (mat == 0) {\n"
	"      float hl = hAt(ip+ivec2(-1,0)), hr = hAt(ip+ivec2(1,0));\n"
	"      float hu = hAt(ip+ivec2(0,-1)), hd = hAt(ip+ivec2(0,1));\n"
	"      vec3 N = normalize(vec3((hl-hr)*uBump, (hu-hd)*uBump, 1.0));\n"
	"      float num = 0.0, den = 0.0;\n"
	"      for (int i = 0; i < uNumBL; i++) {\n"
	"        vec3 ld = vec3(uBLPos[i].xy - s, uBLPos[i].w);\n"
	"        float r = uBLPos[i].z;\n"
	"        float att = max(1.0 - dot(ld.xy, ld.xy)/(r*r), 0.0); att *= att;\n"
	"        float w = att * dot(uBLCol[i].rgb, vec3(0.3333));\n"
	"        vec3 l = normalize(ld);\n"
	"        num += w * max(dot(N, l), 0.0);\n"
	"        den += w * l.z;\n"
	"      }\n"
	"      float bf = den > 1e-4 ? clamp(num/den, 0.2, 2.6) : 1.0;\n"
	"      light = uAmbient * L.a * mix(1.0, N.z, 0.5) + L.rgb * bf * mix(1.0, L.a, 0.5);\n"
	"      vec2 dir = s - uCaster; float dl = length(dir);\n"
	"      dir = dl > 0.5 ? dir/dl : vec2(0.0, 1.0);\n"
	"      float sh = isSprite(s - dir*2.0)*0.5 + isSprite(s - dir*4.0) + isSprite(s - dir*7.0)*0.7 + isSprite(s - dir*10.0)*0.4;\n"
	"      light *= 1.0 - 0.17 * sh;\n"
	"    } else {\n"
	"      light = max(uAmbient + L.rgb, vec3(0.8));\n"
	"    }\n"
	"    if (uGIk > 0.0) light += texture(uGI, s / uScreen).rgb * uGIk * (mat == 0 ? L.a : 1.0);\n"
	"    col = alb * light;\n"
	"    if (uFloorFx > 0 && mat == 0) col += floorFx(uScroll + s, alb, L.rgb) * uFloorK;\n"
	"  }\n"
	"  oCol = vec4(col * (1.0 - uDim), 1.0);\n"
	"}\n";

/* --- bloom: bright pass / downsample --- */
static const char *fs_bright =
	"#version 330 core\n"
	"out vec4 oCol;\n"
	"uniform sampler2D uSrc;\n"
	"uniform vec2 uSrcTexel;\n"
	"uniform vec2 uOutSize;\n"
	"uniform float uThreshold;\n"
	"void main(){\n"
	"  vec2 tc = gl_FragCoord.xy / uOutSize;\n"
	"  vec3 c = (texture(uSrc, tc + uSrcTexel*vec2(-0.75,-0.75)).rgb + texture(uSrc, tc + uSrcTexel*vec2(0.75,-0.75)).rgb\n"
	"          + texture(uSrc, tc + uSrcTexel*vec2(-0.75,0.75)).rgb + texture(uSrc, tc + uSrcTexel*vec2(0.75,0.75)).rgb) * 0.25;\n"
	"  if (uThreshold > 0.0) {\n"
	"    float br = max(c.r, max(c.g, c.b));\n"
	"    float knee = 0.3;\n"
	"    float rq = clamp(br - uThreshold + knee, 0.0, 2.0*knee);\n"
	"    rq = rq*rq / (4.0*knee + 1e-5);\n"
	"    c *= max(rq, br - uThreshold) / max(br, 1e-5);\n"
	"  }\n"
	"  oCol = vec4(c, 1.0);\n"
	"}\n";

static const char *fs_blur =
	"#version 330 core\n"
	"out vec4 oCol;\n"
	"uniform sampler2D uSrc;\n"
	"uniform vec2 uDir;\n"
	"uniform vec2 uOutSize;\n"
	"void main(){\n"
	"  vec2 tc = gl_FragCoord.xy / uOutSize;\n"
	"  vec3 c = texture(uSrc, tc).rgb * 0.2270270270;\n"
	"  c += texture(uSrc, tc + uDir*1.3846153846).rgb * 0.3162162162;\n"
	"  c += texture(uSrc, tc - uDir*1.3846153846).rgb * 0.3162162162;\n"
	"  c += texture(uSrc, tc + uDir*3.2307692308).rgb * 0.0702702703;\n"
	"  c += texture(uSrc, tc - uDir*3.2307692308).rgb * 0.0702702703;\n"
	"  oCol = vec4(c, 1.0);\n"
	"}\n";

/* --- particles (additive point sprites) --- */
static const char *vs_part =
	"#version 330 core\n"
	"layout(location=0) in vec4 aPos;\n"
	"layout(location=1) in vec4 aCol;\n"
	"uniform vec2 uScreen;\n"
	"uniform float uPS;\n"
	"out vec4 vCol;\n"
	"void main(){\n"
	"  gl_Position = vec4(aPos.x/uScreen.x*2.0-1.0, aPos.y/uScreen.y*2.0-1.0, 0.0, 1.0);\n"
	"  gl_PointSize = aPos.z * uPS;\n"
	"  vCol = aCol;\n"
	"}\n";

static const char *fs_part =
	"#version 330 core\n"
	"in vec4 vCol;\n"
	"out vec4 oCol;\n"
	"uniform float uGain;\n"
	"void main(){\n"
	"  vec2 c = gl_PointCoord*2.0 - 1.0;\n"
	"  float a = max(0.0, 1.0 - dot(c, c));\n"
	"  a = a*a;\n"
	"  oCol = vec4(pow(vCol.rgb, vec3(2.2)) * vCol.a * a * uGain, 0.0);\n"
	"}\n";

/* --- final: upscale, bloom, tone map, grade, UI overlay, CRT --- */
static const char *fs_final =
	"#version 330 core\n"
	"in vec2 vUV;\n"
	"out vec4 oCol;\n"
	"uniform sampler2D uScene;\n"
	"uniform sampler2D uBloomA;\n"
	"uniform sampler2D uBloomB;\n"
	"uniform sampler2D uUI;\n"
	"uniform sampler2D uPal;\n"
	"uniform vec2 uScreen;\n"
	"uniform vec2 uOut;\n"
	"uniform int uEnhanced;\n"
	"uniform int uUseUI;\n"
	"uniform int uCRT;\n"
	"uniform float uTime;\n"
	"uniform float uHurt;\n"
	"uniform vec4 uFlash;\n"
	"uniform float uBloomStr;\n"
	"uniform vec2 uSceneRes;\n"
	"uniform vec3 uTint;\n"
	"uniform vec4 uGrade;\n"     /* contrast, vignette, grain, haze */
	"uniform vec4 uView;\n"      /* zoom: visible part of the scene (offset, size) */
	"uniform sampler2D uMapTex;\n"
	"uniform int uUseMap;\n"
	"vec2 sharpTexelR(vec2 tc, vec2 res){\n"
	"  vec2 texel = tc * res;\n"
	"  vec2 scale = max(uOut / (res * uView.zw), vec2(1.0));\n"
	"  vec2 fl = floor(texel);\n"
	"  vec2 cd = (texel - fl) - 0.5;\n"
	"  vec2 rr = 0.5 - 0.5 / scale;\n"
	"  vec2 f = (cd - clamp(cd, -rr, rr)) * scale + 0.5;\n"
	"  return fl + f;\n"
	"}\n"
	"vec2 sharpTexel(vec2 tc){\n"
	"  vec2 texel = tc * uScreen;\n"
	"  vec2 scale = max(uOut / uScreen, vec2(1.0));\n"
	"  vec2 fl = floor(texel);\n"
	"  vec2 cd = (texel - fl) - 0.5;\n"
	"  vec2 rr = 0.5 - 0.5 / scale;\n"
	"  vec2 f = (cd - clamp(cd, -rr, rr)) * scale + 0.5;\n"
	"  return fl + f;\n"
	"}\n"
	"vec2 viewUV(vec2 tc){ return uView.xy + tc * uView.zw; }\n"
	"vec3 scene(vec2 tc){ return texture(uScene, sharpTexelR(viewUV(tc), uSceneRes) / uSceneRes).rgb; }\n"
	"vec4 uiTexel(ivec2 p){\n"
	"  p = clamp(p, ivec2(0), ivec2(uScreen) - 1);\n"
	"  vec2 v = texelFetch(uUI, p, 0).rg;\n"
	"  float a = v.g > 0.5 ? 1.0 : 0.0;\n"
	"  return vec4(texelFetch(uPal, ivec2(int(v.r*255.0+0.5), 0), 0).rgb * a, a);\n"
	"}\n"
	"vec4 ui(vec2 tc){\n"
	"  vec2 m = sharpTexel(tc) - 0.5;\n"
	"  ivec2 i0 = ivec2(floor(m));\n"
	"  vec2 w = m - floor(m);\n"
	"  return mix(mix(uiTexel(i0), uiTexel(i0+ivec2(1,0)), w.x),\n"
	"             mix(uiTexel(i0+ivec2(0,1)), uiTexel(i0+ivec2(1,1)), w.x), w.y);\n"
	"}\n"
	"float hash(vec2 p){ return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453); }\n"
	"vec3 softclip(vec3 c){\n"
	"  vec3 k = vec3(0.78);\n"
	"  vec3 over = max(c - k, 0.0);\n"
	"  return min(c, k) + (1.0 - k) * (1.0 - exp(-over / (1.0 - k)));\n"
	"}\n"
	"void main(){\n"
	"  vec2 tc = vec2(vUV.x, 1.0 - vUV.y);\n"
	"  vec3 col;\n"
	"  if (uEnhanced == 1) {\n"
	"    vec2 dir = tc - 0.5;\n"
	"    float ca = 0.0006 + uHurt * 0.006;\n"
	"    vec2 stc = tc;\n"
	"    if (uGrade.w > 0.0) stc += vec2(sin(tc.y*80.0 + uTime*3.7) + sin(tc.y*31.0 - uTime*2.1), cos(tc.x*61.0 + uTime*2.9)) * 0.0009 * uGrade.w;\n"
	"    col.r = scene(stc + dir*ca).r;\n"
	"    col.g = scene(stc).g;\n"
	"    col.b = scene(stc - dir*ca).b;\n"
	"    col += (texture(uBloomA, viewUV(tc)).rgb * 0.55 + texture(uBloomB, viewUV(tc)).rgb * 0.8) * uBloomStr;\n"
	"    col = softclip(col);\n"
	"    col = pow(col, vec3(1.0/2.2));\n"
	"    col = mix(vec3(dot(col, vec3(0.299, 0.587, 0.114))), col, 1.08);\n"
	"    col = col * 1.03 + vec3(0.004, 0.006, 0.012);\n"
	"    col = clamp((col - 0.5) * uGrade.x + 0.5, 0.0, 1.0) * uTint;\n"
	"    vec2 vd = dir * vec2(uScreen.x / uScreen.y, 1.0);\n"
	"    float vig = smoothstep(1.15, 0.25, length(vd) * 1.05);\n"
	"    col *= mix(1.0 - 0.38 * uGrade.y, 1.0, vig);\n"
	"    col = mix(col, vec3(dot(col, vec3(0.3,0.59,0.11))) * vec3(1.6, 0.35, 0.3), uHurt * 0.45 * (1.0 - vig*0.6));\n"
	"    col += (hash(tc * uOut + fract(uTime) * 91.7) - 0.5) * 0.022 * uGrade.z;\n"
	"  } else {\n"
	"    col = pow(clamp(scene(tc), 0.0, 1.0), vec3(1.0/2.2));\n"
	"  }\n"
	"  col = mix(col, uFlash.rgb, uFlash.a);\n"
	"  if (uUseMap == 1) { vec4 mp = texture(uMapTex, vUV); col = mix(col, mp.rgb, clamp(mp.a, 0.0, 1.0)); }\n"
	"  if (uUseUI == 1) {\n"
	"    vec4 u = ui(tc);\n"
	"    col = col * (1.0 - u.a) + u.rgb;\n"
	"  }\n"
	"  if (uCRT == 1) {\n"
	"    float y = tc.y * uScreen.y;\n"
	"    float scan = 0.5 + 0.5 * cos(6.2831853 * (y - 0.5));\n"
	"    col *= mix(1.0, 0.62 + 0.38 * scan, clamp(uOut.y / uScreen.y - 1.0, 0.0, 1.0));\n"
	"    float m = mod(gl_FragCoord.x, 3.0);\n"
	"    vec3 mask = m < 1.0 ? vec3(1.06, 0.96, 0.96) : (m < 2.0 ? vec3(0.96, 1.06, 0.96) : vec3(0.96, 0.96, 1.06));\n"
	"    col *= mask * 1.12;\n"
	"  }\n"
	"  oCol = vec4(clamp(col, 0.0, 1.0), 1.0);\n"
	"}\n";


static GLuint p_light, p_comp, p_bright, p_blur, p_part, p_final, p_touch, p_gi2d;
static GLuint t_font = 0;

/* --- on-screen touch controls, drawn over everything --- */
static const char *fs_touch =
	"#version 330 core\n"
	"in vec2 vUV;\n"
	"out vec4 oCol;\n"
	"uniform vec2 uRes;\n"
	"uniform int uN;\n"
	"uniform vec4 uW[8];\n"      /* x, y, r, kind */
	"uniform vec4 uS[8];\n"      /* alpha, pressed, knob dx, knob dy */
	"uniform vec4 uL[8];\n"      /* label: up to 4 character codes */
	"uniform sampler2D uFont;\n" /* 1024x8: 128 glyphs of 8x8 */
	"float ring(float d, float r, float w){ return 1.0 - smoothstep(w*0.5, w*0.5 + 1.5, abs(d - r)); }\n"
	"float disc(float d, float r){ return 1.0 - smoothstep(r - 1.5, r, d); }\n"
	"float glyphs(vec2 p, vec4 lab, float cell){\n"
	"  float n = 0.0;\n"
	"  for (int i = 0; i < 4; i++) if (lab[i] > 0.0) n += 1.0;\n"
	"  vec2 q = (p + vec2(n * cell * 0.5, cell * 0.5)) / cell;\n"
	"  if (q.x < 0.0 || q.y < 0.0 || q.x >= n || q.y >= 1.0) return 0.0;\n"
	"  int ci = int(floor(q.x));\n"
	"  float code = lab[ci];\n"
	"  vec2 f = fract(q) * 8.0;\n"
	"  return texelFetch(uFont, ivec2(int(code) * 8 + int(f.x), int(f.y)), 0).r;\n"
	"}\n"
	"void main(){\n"
	"  vec2 p = vec2(gl_FragCoord.x, uRes.y - gl_FragCoord.y);\n"
	"  vec4 acc = vec4(0.0);\n"
	"  for (int i = 0; i < uN; i++) {\n"
	"    vec2 c = uW[i].xy; float r = uW[i].z;\n"
	"    float a = uS[i].x; float pr = uS[i].y;\n"
	"    vec2 d = p - c; float dl = length(d);\n"
	"    if (dl > r * 1.1 + 4.0) continue;\n"
	"    vec3 tint = mix(vec3(0.70, 0.85, 1.0), vec3(1.0, 0.95, 0.7), pr);\n"
	"    float lw = max(2.0, r * 0.05);\n"
	"    float fill = disc(dl, r) * (0.10 + 0.18 * pr);\n"
	"    float edge = ring(dl, r - lw, lw) * 0.75;\n"
	"    float sym = 0.0;\n"
	"    if (uW[i].w < 0.5) {\n"
	"      float kd = length(d - uS[i].zw);\n"
	"      sym = max(disc(kd, r * 0.42) * 0.45, ring(kd, r * 0.42 - lw, lw) * 0.9);\n"
	"    } else {\n"
	"      sym = glyphs(d, uL[i], uS[i].z) * 0.95;\n"
	"    }\n"
	"    float al = clamp(max(max(fill, edge), sym) * a, 0.0, 1.0);\n"
	"    vec3 col = tint * (0.55 + 0.45 * max(edge, sym));\n"
	"    acc.rgb = acc.rgb * (1.0 - al) + col * al;\n"
	"    acc.a = acc.a + al * (1.0 - acc.a);\n"
	"  }\n"
	"  if (acc.a <= 0.002) discard;\n"
	"  oCol = acc;\n"
	"}\n";
static GLuint vao_empty, vao_part, vbo_part;
static GLuint t_world, t_ui, t_pal, t_walls, t_float;
static int t_float_w = 0, t_float_h = 0;
static int t_world_w = 0, t_world_h = 0, t_ui_w = 0, t_ui_h = 0;
static int t_walls_w = 0, t_walls_h = 0;
static Target tg_light, tg_scene, tg_b0, tg_b1, tg_c0, tg_c1, tg_gi2[2];
static int gi2_cur = 0, gi2_valid = 0;
static float gi2_prev_sx = 0, gi2_prev_sy = 0;

/* 1: OpenGL ES 3.0 context (Android, or MERITOUS_GLES=1 on the desktop).
   The shaders are written for GLSL 3.30; for ES the version line is
   swapped for "300 es" plus default precisions. */
static int gl_es = 0;
static GLenum tgt_ifmt = GL_RGBA16F, tgt_type = GL_FLOAT;

static GLuint CompileShader(GLenum type, const char *src, const char *name)
{
	GLuint s = qCreateShader(type);
	GLint ok = 0;
	const char *srcs[2];
	int nsrc = 1;
	static const char *v330 = "#version 330 core\n";
	srcs[0] = src;
	if (gl_es && !strncmp(src, v330, strlen(v330))) {
		srcs[0] = "#version 300 es\n"
			"precision highp float;\nprecision highp int;\nprecision highp sampler2D;\n";
		srcs[1] = src + strlen(v330);
		nsrc = 2;
	}
	qShaderSource(s, nsrc, srcs, NULL);
	qCompileShader(s);
	qGetShaderiv(s, GL_COMPILE_STATUS, &ok);
	if (!ok) {
		char log[4096];
		qGetShaderInfoLog(s, sizeof(log), NULL, log);
		fprintf(stderr, "meritous: shader '%s' failed to compile:\n%s\n", name, log);
		qDeleteShader(s);
		return 0;
	}
	return s;
}

static GLuint MakeProgram(const char *vs, const char *fs, const char *name)
{
	GLuint v, f, p;
	GLint ok = 0;
	v = CompileShader(GL_VERTEX_SHADER, vs, name);
	f = CompileShader(GL_FRAGMENT_SHADER, fs, name);
	if (!v || !f) return 0;
	p = qCreateProgram();
	qAttachShader(p, v);
	qAttachShader(p, f);
	qLinkProgram(p);
	qGetProgramiv(p, GL_LINK_STATUS, &ok);
	if (!ok) {
		char log[4096];
		qGetProgramInfoLog(p, sizeof(log), NULL, log);
		fprintf(stderr, "meritous: program '%s' failed to link:\n%s\n", name, log);
		return 0;
	}
	qDeleteShader(v);
	qDeleteShader(f);
	return p;
}

static void TexParams(GLint filter)
{
	qTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filter);
	qTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filter);
	qTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
	qTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
}

static void EnsureTarget(Target *t, int w, int h)
{
	if (w < 1) w = 1;
	if (h < 1) h = 1;
	if (t->tex && t->w == w && t->h == h) return;
	if (!t->tex) {
		qGenTextures(1, &t->tex);
		qGenFramebuffers(1, &t->fbo);
	}
	qActiveTexture(GL_TEXTURE7);   /* scratch unit: never disturb bound inputs */
	qBindTexture(GL_TEXTURE_2D, t->tex);
	qTexImage2D(GL_TEXTURE_2D, 0, tgt_ifmt, w, h, 0, GL_RGBA, tgt_type, NULL);
	TexParams(GL_LINEAR);
	qBindFramebuffer(GL_FRAMEBUFFER, t->fbo);
	qFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t->tex, 0);
	if (qCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE && tgt_ifmt != GL_RGBA8) {
		/* no float render targets (some GLES drivers): 8-bit, less bloom headroom */
		fprintf(stderr, "meritous: float framebuffers unsupported, using RGBA8\n");
		tgt_ifmt = GL_RGBA8;
		tgt_type = GL_UNSIGNED_BYTE;
		qTexImage2D(GL_TEXTURE_2D, 0, tgt_ifmt, w, h, 0, GL_RGBA, tgt_type, NULL);
	}
	if (qCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
		fprintf(stderr, "meritous: incomplete framebuffer (%dx%d)\n", w, h);
	}
	qBindFramebuffer(GL_FRAMEBUFFER, 0);
	t->w = w;
	t->h = h;
}

static void BindTarget(Target *t)
{
	qBindFramebuffer(GL_FRAMEBUFFER, t->fbo);
	qViewport(0, 0, t->w, t->h);
}

static void BindTex(int unit, GLuint tex)
{
	qActiveTexture(GL_TEXTURE0 + unit);
	qBindTexture(GL_TEXTURE_2D, tex);
}

#define U(p, n) qGetUniformLocation(p, n)

static int GL_Setup()
{
	const char *ver;
	p_light = MakeProgram(vs_full, fs_light, "light");
	p_comp = MakeProgram(vs_full, fs_comp, "composite");
	p_bright = MakeProgram(vs_full, fs_bright, "bright");
	p_blur = MakeProgram(vs_full, fs_blur, "blur");
	p_part = MakeProgram(vs_part, fs_part, "particles");
	p_final = MakeProgram(vs_full, fs_final, "final");
	if (!p_light || !p_comp || !p_bright || !p_blur || !p_part || !p_final) return 0;

	qGenVertexArrays(1, &vao_empty);
	qGenVertexArrays(1, &vao_part);
	qGenBuffers(1, &vbo_part);
	qBindVertexArray(vao_part);
	qBindBuffer(GL_ARRAY_BUFFER, vbo_part);
	qBufferData(GL_ARRAY_BUFFER, sizeof(part_buf), NULL, GL_STREAM_DRAW);
	qEnableVertexAttribArray(0);
	qVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void *)0);
	qEnableVertexAttribArray(1);
	qVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, 8 * sizeof(float), (void *)(4 * sizeof(float)));
	qBindVertexArray(0);

	qGenTextures(1, &t_world);
	qGenTextures(1, &t_ui);
	qGenTextures(1, &t_pal);
	qGenTextures(1, &t_walls);
	qGenTextures(1, &t_float);
	p_gi2d = MakeProgram(vs_full, fs_gi2d, "gi2d");

	qBindTexture(GL_TEXTURE_2D, t_pal);
	qTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 256, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
	TexParams(GL_NEAREST);

	qPixelStorei(GL_UNPACK_ALIGNMENT, 1);
	if (!gl_es) qEnable(GL_PROGRAM_POINT_SIZE);   /* always on in GLES */
	if (gl_es) tgt_type = GL_HALF_FLOAT;
	p_touch = MakeProgram(vs_full, fs_touch, "touch");

	ver = (const char *)qGetString(GL_VERSION);
	fprintf(stderr, "meritous: OpenGL %s (%s)\n", ver ? ver : "?", (const char *)qGetString(GL_RENDERER));
	return 1;
}

/* ------------------------------------------------------------------ */
/* surfaces                                                             */
/* ------------------------------------------------------------------ */

static SDL_Surface *Make8(int w, int h)
{
	SDL_Surface *s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 8, SDL_PIXELFORMAT_INDEX8);
	SDL_SetSurfacePalette(s, grey_pal);
	SDL_FillRect(s, NULL, 0);
	return s;
}

/* World layer size for a zoom level: the screen size, or larger (in steps
   of 64 pixels, so smooth zooming rarely reallocates) when zoomed out. */
static void WorldSize(float z, int *ww, int *wh)
{
	if (!gfx_has_gl || z >= 0.999f) { *ww = SCREEN_W; *wh = SCREEN_H; return; }
	*ww = ((int)ceilf(SCREEN_W / z) + 63) / 64 * 64;
	*wh = ((int)ceilf(SCREEN_H / z) + 63) / 64 * 64;
	if (*ww < SCREEN_W) *ww = SCREEN_W;
	if (*wh < SCREEN_H) *wh = SCREEN_H;
	if (*ww > MAX_WORLD_W) *ww = MAX_WORLD_W;
	if (*wh > MAX_WORLD_H) *wh = MAX_WORLD_H;
}

static void AllocWorld(int ww, int wh)
{
	int was_world = (screen == s_world);
	int was_float = (s_float && screen == s_float);
	if (s_world) SDL_FreeSurface(s_world);
	if (s_float) SDL_FreeSurface(s_float);
	WORLD_W = ww;
	WORLD_H = wh;
	s_world = Make8(ww, wh);
	s_float = Make8(ww, wh);
	memset(m_world, 0, MAX_WORLD_W * MAX_WORLD_H);
	memset(m_float, 0, MAX_WORLD_W * MAX_WORLD_H);
	float_used = 0;
	if (was_world) screen = s_world;
	if (was_float) screen = s_float;
}

static void AllocLayers(int w)
{
	int was_world = (screen == s_world);
	int was_ui = (screen == s_ui);
	int was_float = (s_float && screen == s_float);
	if (s_world) SDL_FreeSurface(s_world);
	if (s_ui) SDL_FreeSurface(s_ui);
	if (s_float) SDL_FreeSurface(s_float);
	SCREEN_W = w;
	WorldSize(zoom_cur, &WORLD_W, &WORLD_H);
	s_world = Make8(WORLD_W, WORLD_H);
	s_ui = Make8(w, SCREEN_H);
	s_float = Make8(WORLD_W, WORLD_H);
	memset(m_world, 0, MAX_WORLD_W * MAX_WORLD_H);
	memset(m_ui, 0, MAX_SCREEN_W * SCREEN_H);
	memset(m_float, 0, MAX_WORLD_W * MAX_WORLD_H);
	if (was_world || screen == NULL) screen = s_world;
	if (was_ui) screen = s_ui;
	if (was_float) screen = s_float;
}

static void DrawableSize(int *w, int *h);

/* where the UI layer sits in the drawable, for mapping the mouse */
static int mv_x = 0, mv_y = 0, mv_w = 640, mv_h = 480, mv_uw = 640;
static void SetMouseView(int vx, int vy, int vw, int vh, int uw)
{
	mv_x = vx; mv_y = vy; mv_w = vw > 0 ? vw : 1; mv_h = vh > 0 ? vh : 1; mv_uw = uw;
}

void GFX_MouseToUI(int wx, int wy, int *ux, int *uy)
{
	int ww = 1, wh = 1, dw, dh;
	SDL_GetWindowSize(win, &ww, &wh);
	DrawableSize(&dw, &dh);
	if (ww < 1) ww = 1;
	if (wh < 1) wh = 1;
	*ux = (int)(((float)wx * dw / ww - mv_x) * mv_uw / mv_w);
	*uy = (int)(((float)wy * dh / wh - mv_y) * SCREEN_H / mv_h);
}

static void UIToMouse(int ux, int uy, int *wx, int *wy)
{
	int ww = 1, wh = 1, dw, dh;
	SDL_GetWindowSize(win, &ww, &wh);
	DrawableSize(&dw, &dh);
	*wx = (int)(((float)ux * mv_w / mv_uw + mv_x) * ww / dw + 0.5f);
	*wy = (int)(((float)uy * mv_h / SCREEN_H + mv_y) * wh / dh + 0.5f);
}

static void DrawableSize(int *w, int *h)
{
	if (gfx_has_gl) {
		SDL_GL_GetDrawableSize(win, w, h);
	} else if (ren) {
		SDL_GetRendererOutputSize(ren, w, h);
	} else {
		SDL_GetWindowSize(win, w, h);
	}
	if (*w < 1) *w = 1;
	if (*h < 1) *h = 1;
}

static int DesiredWidth()
{
	int dw, dh, w;
	if (!gfx_cfg.widescreen) return 640;
	DrawableSize(&dw, &dh);
	w = (int)floor((double)SCREEN_H * dw / dh / 8.0 + 0.5) * 8;
	if (w < MIN_SCREEN_W) w = MIN_SCREEN_W;
	if (w > MAX_SCREEN_W) w = MAX_SCREEN_W;
	return w;
}

/* ------------------------------------------------------------------ */
/* SDL 1.2 compatibility helpers                                        */
/* ------------------------------------------------------------------ */

int Compat_SetPalette(SDL_Surface *s, int flags, SDL_Color *colors, int first, int n)
{
	int i;
	int is_ours = (s == s_world || s == s_ui || s == s_classic || s == screen);
	if (flags & SDL_PHYSPAL) {
		if (is_ours) {
			for (i = 0; i < n && first + i < 256; i++) {
				phys_pal[first + i] = colors[i];
				phys_pal[first + i].a = 255;
			}
		}
	}
	if ((flags & SDL_LOGPAL) && !is_ours && s->format->palette) {
		SDL_SetPaletteColors(s->format->palette, colors, first, n);
		if (!(flags & SDL_PHYSPAL)) return 1;
	}
	if (!is_ours && (flags & SDL_PHYSPAL) && s->format->palette) {
		SDL_SetPaletteColors(s->format->palette, colors, first, n);
	}
	return 1;
}

SDL_Surface *Compat_IMG_Load(const char *file)
{
	SDL_Surface *s = IMG_Load(file), *g, *rgba;
	int x, y;
	Uint8 *src, *dst;
	if (s == NULL) {
		fprintf(stderr, "meritous: cannot load %s: %s\n", file, IMG_GetError());
		return NULL;
	}
	if (s->format->BitsPerPixel == 8 && s->format->palette != NULL) return s;

	rgba = SDL_ConvertSurfaceFormat(s, SDL_PIXELFORMAT_RGBA32, 0);
	SDL_FreeSurface(s);
	g = Make8(rgba->w, rgba->h);
	SDL_LockSurface(rgba);
	for (y = 0; y < rgba->h; y++) {
		src = (Uint8 *)rgba->pixels + y * rgba->pitch;
		dst = (Uint8 *)g->pixels + y * g->pitch;
		for (x = 0; x < rgba->w; x++) {
			dst[x] = (src[x*4] + src[x*4+1] + src[x*4+2]) / 3;
		}
	}
	SDL_UnlockSurface(rgba);
	SDL_FreeSurface(rgba);
	return g;
}

static Uint8 *MaskFor(SDL_Surface *s, Uint8 *val)
{
	if (s == s_world) { *val = (Uint8)cur_layer; return m_world; }
	if (s == s_float) { *val = (Uint8)cur_layer; float_used = 1; return m_float; }
	if (s == s_ui) { *val = 255; return m_ui; }
	return NULL;
}

int GFX_Blit(SDL_Surface *src, const SDL_Rect *srcrect, SDL_Surface *dst, SDL_Rect *dstrect)
{
	SDL_Rect sr, dr;
	Uint8 *mask, val;
	Uint32 key;
	int has_key, ret, x, y, sx0, sy0;

	if (src == NULL || dst == NULL) return -1;
	/* 3D mode: sprite / effect blits aimed at the world go to the float layer */
	if (dst == s_world && cur_layer != LAYER_WORLD && s_float && !classic43 && GFX_ModelsActive()) dst = s_float;

	if (srcrect) sr = *srcrect;
	else { sr.x = 0; sr.y = 0; sr.w = src->w; sr.h = src->h; }
	if (dstrect) { dr.x = dstrect->x; dr.y = dstrect->y; }
	else { dr.x = 0; dr.y = 0; }
	dr.w = sr.w; dr.h = sr.h;

	{
		int ox = dr.x, oy = dr.y;
		ret = SDL_UpperBlit(src, &sr, dst, &dr);
		if (dstrect) *dstrect = dr;
		if (ret < 0) return ret;

		mask = MaskFor(dst, &val);
		if (mask == NULL || dr.w <= 0 || dr.h <= 0) return ret;

		/* where in the source the clipped rectangle starts */
		sx0 = (srcrect ? srcrect->x : 0) + (dr.x - ox);
		sy0 = (srcrect ? srcrect->y : 0) + (dr.y - oy);
	}

	has_key = (SDL_GetColorKey(src, &key) == 0) && src->format->BitsPerPixel == 8;
	for (y = 0; y < dr.h; y++) {
		Uint8 *m = mask + (dr.y + y) * dst->pitch + dr.x;
		if (has_key) {
			Uint8 *sp = (Uint8 *)src->pixels + (sy0 + y) * src->pitch + sx0;
			if (sy0 + y < 0 || sy0 + y >= src->h) continue;
			for (x = 0; x < dr.w; x++) {
				if (sx0 + x >= 0 && sx0 + x < src->w && sp[x] != (Uint8)key) m[x] = val;
			}
		} else {
			memset(m, val, dr.w);
		}
	}
	return ret;
}

void GFX_MarkRect(int x, int y, int w, int h)
{
	Uint8 *mask, val;
	int j;
	mask = MaskFor(screen, &val);
	if (mask == NULL) return;
	if (x < 0) { w += x; x = 0; }
	if (y < 0) { h += y; y = 0; }
	if (x + w > screen->w) w = screen->w - x;
	if (y + h > screen->h) h = screen->h - y;
	if (w <= 0 || h <= 0) return;
	for (j = 0; j < h; j++) {
		memset(mask + (y + j) * screen->pitch + x, val, w);
	}
}

void GFX_MarkPixel(int x, int y)
{
	Uint8 *mask, val;
	mask = MaskFor(screen, &val);
	if (mask == NULL) return;
	if (x < 0 || y < 0 || x >= screen->w || y >= screen->h) return;
	mask[y * screen->pitch + x] = val;
}

/* ------------------------------------------------------------------ */
/* layers / palette                                                     */
/* ------------------------------------------------------------------ */

void GFX_SetPalette(const SDL_Color *pal)
{
	int i;
	for (i = 0; i < 256; i++) {
		phys_pal[i] = pal[i];
		phys_pal[i].a = 255;
	}
}

void GFX_PalRGB(int idx, float *r, float *g, float *b)
{
	if (idx < 0) idx = 0;
	if (idx > 255) idx = 255;
	*r = phys_pal[idx].r / 255.0f;
	*g = phys_pal[idx].g / 255.0f;
	*b = phys_pal[idx].b / 255.0f;
}

static SDL_Surface *WorldTarget(int layer)
{
	if (layer == LAYER_UI) return s_ui;
	if (layer != LAYER_WORLD && GFX_ModelsActive()) return s_float;
	return s_world;
}

void GFX_SetLayer(int layer)
{
	cur_layer = layer;
	if (classic43) return;
	screen = WorldTarget(layer);
}

int GFX_GetLayer()
{
	return cur_layer;
}

SDL_Surface *GFX_SnapshotWorld43()
{
	SDL_Surface *s = Make8(640, SCREEN_H);
	int x, y, ox;
	if (!s) return NULL;
	SDL_FillRect(s, NULL, 0);
	if (!s_world) return s;
	ox = (s_world->w - 640) / 2;
	SDL_LockSurface(s_world);
	for (y = 0; y < SCREEN_H && y < s_world->h; y++) {
		Uint8 *src = (Uint8 *)s_world->pixels + (y + (s_world->h - SCREEN_H) / 2) * s_world->pitch;
		Uint8 *dst = (Uint8 *)s->pixels + y * s->pitch;
		for (x = 0; x < 640; x++) {
			int sx = x + ox;
			dst[x] = (sx >= 0 && sx < s_world->w) ? src[sx] * 2 / 5 : 0;
		}
	}
	SDL_UnlockSurface(s_world);
	return s;
}

void GFX_Classic43(int on)
{
	classic43 = on;
	if (on) screen = s_classic;
	else screen = WorldTarget(cur_layer);
}

int GFX_IsClassic43()
{
	return classic43;
}

int GFX_UIX()
{
	if (classic43) return 0;
	return (SCREEN_W - 640) / 2;
}

void GFX_SetWorldView(int sx, int sy, int lit, float dim)
{
	if (game_frame0 < 0 && lit) game_frame0 = frame_counter;
	view_sx = sx;
	view_sy = sy;
	view_lit = lit;
	view_dim = dim;
}

void GFX_SetWallGrid(int tx0, int ty0, int w, int h, const unsigned char *walls)
{
	if (w * h > (int)sizeof(grid_data)) return;
	grid_tx0 = tx0;
	grid_ty0 = ty0;
	grid_w = w;
	grid_h = h;
	memcpy(grid_data, walls, w * h);
	grid_dirty = 1;
	tile_grid_ok = 0;
}

void GFX_SetTileGrid(const unsigned char *tiles, const unsigned char *flags, const unsigned char *heights)
{
	int n = grid_w * grid_h;
	if (n <= 0 || n > (int)sizeof(tile_grid)) return;
	memcpy(tile_grid, tiles, n);
	memcpy(tile_flags, flags, n);
	memcpy(hgt_grid, heights, n);
	tile_grid_ok = 1;
}

int GFX_ThemeActive()
{
	if (!gfx_has_gl || !gfx_cfg.enhanced) return 0;
	if (gfx_cfg.theme < 0 || gfx_cfg.theme >= THEME_COUNT) return 0;
	return gfx_cfg.theme;
}

int GFX_RaytraceActive()
{
	return gfx_has_gl && gfx_cfg.enhanced && gfx_cfg.raytrace;
}

int GFX_ModelsActive()
{
	return gfx_has_gl && gfx_cfg.enhanced && gfx_cfg.models;
}

int GFX_Model3D(int part)
{
	return GFX_ModelsActive() && !classic43 && !(gfx_cfg.models_off & part);
}

/* the extra sprite animation; with 3D on it is used by the parts left as
   sprites (callers check GFX_Model3D first) */
int GFX_AnimActive()
{
	return gfx_has_gl && gfx_cfg.enhanced;
}

void GFX_ClearLights()
{
	n_lights = 0;
}

void GFX_AddLight(float wx, float wy, float radius, float r, float g, float b, int shadow)
{
	if (n_lights >= MAX_LIGHTS) return;
	light_pos[n_lights*4+0] = wx;
	light_pos[n_lights*4+1] = wy;
	light_pos[n_lights*4+2] = radius;
	light_pos[n_lights*4+3] = shadow ? 1.0f : 0.0f;
	light_col[n_lights*4+0] = r;
	light_col[n_lights*4+1] = g;
	light_col[n_lights*4+2] = b;
	light_col[n_lights*4+3] = shadow > 1 ? (float)shadow : 6.0f;
	light_z[n_lights*4+0] = 20.0f;
	light_z[n_lights*4+1] = light_z[n_lights*4+2] = light_z[n_lights*4+3] = 0;
	n_lights++;
}

void GFX_AddLightZ(float wx, float wy, float wz, float radius, float r, float g, float b, int shadow)
{
	if (n_lights >= MAX_LIGHTS) return;
	GFX_AddLight(wx, wy, radius, r, g, b, shadow);
	light_z[(n_lights - 1) * 4] = wz;
}

int GFX_NumLights()
{
	return n_lights;
}

void GFX_SetAmbient(float amount, float r, float g, float b)
{
	ambient[0] = amount * r;
	ambient[1] = amount * g;
	ambient[2] = amount * b;
}

void GFX_SetShadowCaster(float wx, float wy)
{
	caster_x = wx;
	caster_y = wy;
}

void GFX_SetShake(float dx, float dy)
{
	shake_x = dx;
	shake_y = dy;
}

void GFX_SetShockwaves(int n, const float *data)
{
	if (n > 6) n = 6;
	n_waves = n;
	memcpy(wave_data, data, n * 5 * sizeof(float));
}

void GFX_SetHurt(float amount)
{
	hurt_amt = amount;
}

void GFX_SetFlash(float r, float g, float b, float amount)
{
	flash_col[0] = r;
	flash_col[1] = g;
	flash_col[2] = b;
	flash_col[3] = amount;
}

void GFX_BeginParticles(int screen_space)
{
	n_part = 0;
	part_screen_space = screen_space;
}

void GFX_PushParticle(float x, float y, float size, float r, float g, float b, float a)
{
	float *p;
	if (n_part >= MAX_PARTICLES) return;
	p = part_buf + n_part * 8;
	p[0] = x; p[1] = y; p[2] = size; p[3] = 0;
	p[4] = r; p[5] = g; p[6] = b; p[7] = a;
	n_part++;
}

void GFX_Toast(const char *msg)
{
	strncpy(toast_msg, msg, sizeof(toast_msg) - 1);
	toast_msg[sizeof(toast_msg) - 1] = 0;
	toast_timer = 75;
}

/* ------------------------------------------------------------------ */
/* configuration                                                        */
/* ------------------------------------------------------------------ */

#define CFG_FILE (getenv("MERITOUS_CFG") ? getenv("MERITOUS_CFG") : "meritous.cfg")

void GFX_LoadConfig()
{
	FILE *f;
	char line[256], key[64], *eq, *v, *e;
	int val;
	Input_Defaults();
	f = fopen(CFG_FILE, "r");
	if (!f) return;
	while (fgets(line, sizeof(line), f)) {
		eq = strchr(line, '=');
		if (!eq) continue;
		*eq = 0;
		v = eq + 1;
		while (*v == ' ' || *v == '\t') v++;
		e = v + strlen(v);
		while (e > v && (e[-1] == '\n' || e[-1] == '\r' || e[-1] == ' ')) *--e = 0;
		if (sscanf(line, " %63s", key) != 1) continue;
		if (Input_ParseCfg(key, v)) continue;
		val = atoi(v);
		if (!strcmp(key, "enhanced_graphics")) gfx_cfg.enhanced = val;
		else if (!strcmp(key, "effects")) gfx_cfg.effects = val;
		else if (!strcmp(key, "scanlines")) gfx_cfg.crt = val;
		else if (!strcmp(key, "fullscreen")) gfx_cfg.fullscreen = val;
		else if (!strcmp(key, "widescreen")) gfx_cfg.widescreen = val;
		else if (!strcmp(key, "vsync")) gfx_cfg.vsync = val;
		else if (!strcmp(key, "music_volume")) gfx_cfg.music_volume = val;
		else if (!strcmp(key, "sound_volume")) gfx_cfg.sound_volume = val;
		else if (!strcmp(key, "theme")) gfx_cfg.theme = val;
		else if (!strcmp(key, "raytracing")) gfx_cfg.raytrace = val;
		else if (!strcmp(key, "models_3d")) gfx_cfg.models = val;
		else if (!strcmp(key, "zoom")) gfx_cfg.zoom = val;
		/* old key (before the shield part): only knows the first 7 parts */
		else if (!strcmp(key, "models_3d_parts")) gfx_cfg.models_off = ~val & 127;
		else if (!strcmp(key, "models_3d_off")) gfx_cfg.models_off = val & M3D_ALL;
		else if (!strcmp(key, "psi_pull")) gfx_cfg.psi_pull = val ? 1 : 0;
		else if (!strcmp(key, "autoplay_goal")) gfx_cfg.ap_goal = (val >= 0 && val < 5) ? val : 0;
		else if (!strcmp(key, "autoplay_tactics")) gfx_cfg.ap_style = (val >= 0 && val < 3) ? val : 1;
		else if (!strcmp(key, "autoplay_button")) gfx_cfg.ap_button = val ? 1 : 0;
		else if (!strcmp(key, "crystal_colour")) gfx_cfg.gem_col = (val >= 0 && val < GEM_COLOURS) ? val : 0;
	}
	if (gfx_cfg.theme < 0 || gfx_cfg.theme >= THEME_COUNT) gfx_cfg.theme = 0;
	if (gfx_cfg.music_volume < 0) gfx_cfg.music_volume = 0;
	if (gfx_cfg.music_volume > 10) gfx_cfg.music_volume = 10;
	if (gfx_cfg.sound_volume < 0) gfx_cfg.sound_volume = 0;
	if (gfx_cfg.sound_volume > 10) gfx_cfg.sound_volume = 10;
	fclose(f);
}

void GFX_SaveConfig()
{
	FILE *f = fopen(CFG_FILE, "w");
	if (!f) return;
	fprintf(f, "enhanced_graphics = %d\n", gfx_cfg.enhanced);
	fprintf(f, "effects = %d\n", gfx_cfg.effects);
	fprintf(f, "scanlines = %d\n", gfx_cfg.crt);
	fprintf(f, "fullscreen = %d\n", gfx_cfg.fullscreen);
	fprintf(f, "widescreen = %d\n", gfx_cfg.widescreen);
	fprintf(f, "vsync = %d\n", gfx_cfg.vsync);
	fprintf(f, "music_volume = %d\n", gfx_cfg.music_volume);
	fprintf(f, "sound_volume = %d\n", gfx_cfg.sound_volume);
	fprintf(f, "theme = %d\n", gfx_cfg.theme);
	fprintf(f, "raytracing = %d\n", gfx_cfg.raytrace);
	fprintf(f, "models_3d = %d\n", gfx_cfg.models);
	fprintf(f, "zoom = %d\n", gfx_cfg.zoom > 0 ? gfx_cfg.zoom : 100);
	fprintf(f, "crystal_colour = %d\n", gfx_cfg.gem_col);
	fprintf(f, "models_3d_off = %d\n", gfx_cfg.models_off & M3D_ALL);
	fprintf(f, "psi_pull = %d\n", gfx_cfg.psi_pull);
	fprintf(f, "autoplay_goal = %d\n", gfx_cfg.ap_goal);
	fprintf(f, "autoplay_tactics = %d\n", gfx_cfg.ap_style);
	fprintf(f, "autoplay_button = %d\n", gfx_cfg.ap_button);
	Input_WriteCfg(f);
	fclose(f);
}

void GFX_ApplySettings()
{
	if (!gfx_has_gl) gfx_cfg.enhanced = 0;
#ifdef __ANDROID__
	gfx_cfg.fullscreen = 1;   /* a phone app is always full screen */
#endif
	SDL_SetWindowFullscreen(win, gfx_cfg.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
	if (gfx_has_gl) {
		if (gfx_cfg.vsync) {
			if (SDL_GL_SetSwapInterval(-1) != 0) SDL_GL_SetSwapInterval(1);
		} else {
			SDL_GL_SetSwapInterval(0);
		}
	}
	pending_w = DesiredWidth();
}

/* ------------------------------------------------------------------ */
/* init                                                                 */
/* ------------------------------------------------------------------ */

static void SetIcon()
{
	SDL_Surface *icon = IMG_Load("dat/i/icon.png");
	FILE *mf;
	Uint8 mask[128];
	SDL_Surface *rgba;
	int x, y;
	if (!icon) return;
	rgba = SDL_ConvertSurfaceFormat(icon, SDL_PIXELFORMAT_RGBA32, 0);
	SDL_FreeSurface(icon);
	if (!rgba) return;
	mf = fopen("dat/d/icon_bitmask.dat", "rb");
	if (mf && fread(mask, 1, 128, mf) == 128) {
		for (y = 0; y < 32 && y < rgba->h; y++) {
			for (x = 0; x < 32 && x < rgba->w; x++) {
				Uint8 *p = (Uint8 *)rgba->pixels + y * rgba->pitch + x * 4;
				p[3] = (mask[y * 4 + x / 8] & (0x80 >> (x % 8))) ? 255 : 0;
			}
		}
	}
	if (mf) fclose(mf);
	SDL_SetWindowIcon(win, rgba);
	SDL_FreeSurface(rgba);
}

void GFX_Init(int force_fullscreen)
{
	SDL_DisplayMode dm;
	SDL_Color grey[256];
	int i, scale, ww, wh;
	Uint32 wflags;

	if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_TIMER | SDL_INIT_GAMECONTROLLER) < 0) {
		fprintf(stderr, "meritous: SDL_Init failed: %s\n", SDL_GetError());
		exit(1);
	}
	IMG_Init(IMG_INIT_PNG);
	Touch_Init();

	GFX_LoadConfig();
	if (force_fullscreen) gfx_cfg.fullscreen = 1;
	if (gfx_cfg.zoom > 0) {
		zoom_tgt = gfx_cfg.zoom / 100.0f;
		if (zoom_tgt < ZOOM_MIN) zoom_tgt = ZOOM_MIN;
		if (zoom_tgt > ZOOM_MAX) zoom_tgt = ZOOM_MAX;
		zoom_cur = zoom_tgt;
	}

	grey_pal = SDL_AllocPalette(256);
	for (i = 0; i < 256; i++) {
		grey[i].r = grey[i].g = grey[i].b = i;
		grey[i].a = 255;
		phys_pal[i] = grey[i];
	}
	SDL_SetPaletteColors(grey_pal, grey, 0, 256);

	m_world = calloc(MAX_WORLD_W * MAX_WORLD_H, 1);
	m_ui = calloc(MAX_SCREEN_W * SCREEN_H, 1);
	m_float = calloc(MAX_WORLD_W * MAX_WORLD_H, 1);
	upload_buf = malloc(MAX_WORLD_W * MAX_WORLD_H * 2);
	rgb_buf = malloc(MAX_WORLD_W * MAX_WORLD_H * 4);

	/* window: biggest integer scale of 480 lines that fits the desktop */
	if (SDL_GetDesktopDisplayMode(0, &dm) != 0) {
		dm.w = 1280;
		dm.h = 720;
	}
	scale = (dm.h - 120) / 480;
	if (scale < 1) scale = 1;
	wh = 480 * scale;
	ww = gfx_cfg.widescreen ? wh * 16 / 9 : 640 * scale;
	if (ww > dm.w - 40) { ww = dm.w - 40; }

	wflags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
	if (gfx_cfg.fullscreen) wflags |= SDL_WINDOW_FULLSCREEN_DESKTOP;

#ifdef __ANDROID__
	gl_es = 1;
	wflags |= SDL_WINDOW_FULLSCREEN;
	gfx_cfg.fullscreen = 1;
#else
	gl_es = getenv("MERITOUS_GLES") != NULL;
#endif
	if (gl_es) {
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
	} else {
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
#ifdef __APPLE__
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
#endif
	}
	SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

	if (getenv("MERITOUS_SCRIPT")) {
		test_mode = 1;
		ScriptParse(getenv("MERITOUS_SCRIPT"));
		if (getenv("MERITOUS_DEBUG_SCRIPT")) {
			int i;
			for (i = 0; i < n_script; i++) fprintf(stderr, "ev %d: %s%d %s %d\n", i, script[i].rel ? "g" : "", script[i].frame, script[i].what, script[i].arg);
		}
		wflags |= SDL_WINDOW_HIDDEN;
		wflags &= ~SDL_WINDOW_FULLSCREEN_DESKTOP;
		gfx_cfg.fullscreen = 0;
		ww = 1706; wh = 960;
	}
	if (!getenv("MERITOUS_NO_GL")) {
		win = SDL_CreateWindow("~ m e r i t o u s   a s c e n d e d ~", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
			ww, wh, wflags | SDL_WINDOW_OPENGL);
		if (win) {
			glctx = SDL_GL_CreateContext(win);
			if (glctx && GL_Load() && GL_Setup()) {
				gfx_has_gl = 1;
			} else {
				fprintf(stderr, "meritous: OpenGL %s unavailable (%s), using basic renderer\n", gl_es ? "ES 3.0" : "3.3", SDL_GetError());
				if (glctx) SDL_GL_DeleteContext(glctx);
				glctx = NULL;
				SDL_DestroyWindow(win);
				win = NULL;
			}
		}
	}
	if (!gfx_has_gl) {
		win = SDL_CreateWindow("~ m e r i t o u s   a s c e n d e d ~", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
			ww, wh, wflags);
		if (!win) {
			fprintf(stderr, "meritous: cannot create window: %s\n", SDL_GetError());
			exit(1);
		}
		SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "nearest");
		ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | (gfx_cfg.vsync ? SDL_RENDERER_PRESENTVSYNC : 0));
		if (!ren) ren = SDL_CreateRenderer(win, -1, 0);
		gfx_cfg.enhanced = 0;
	}
	SetIcon();

	s_classic = Make8(640, SCREEN_H);
	AllocLayers(DesiredWidth());
	screen = s_world;
	GFX_ApplySettings();
	if (pending_w != SCREEN_W) AllocLayers(pending_w);
	pending_w = 0;
}

void GFX_Shutdown()
{
	GFX_SaveConfig();
	if (glctx) SDL_GL_DeleteContext(glctx);
	if (ren) SDL_DestroyRenderer(ren);
	if (win) SDL_DestroyWindow(win);
}

/* ------------------------------------------------------------------ */
/* crystal colour                                                       */
/* ------------------------------------------------------------------ */

const char *gem_col_names[GEM_COLOURS] = {
	"Original", "Gold", "Emerald", "Ruby", "Amethyst", "Cyan", "White", "Rainbow"
};
static const float gem_rgb[GEM_COLOURS][3] = {
	{ 1, 1, 1 }, { 1.0f, 0.78f, 0.18f }, { 0.25f, 1.0f, 0.4f }, { 1.0f, 0.22f, 0.28f },
	{ 0.78f, 0.38f, 1.0f }, { 0.2f, 0.95f, 1.0f }, { 1, 1, 1 }, { 1, 1, 1 }
};

int GFX_GemColour(float *r, float *g, float *b)
{
	int c = gfx_cfg.gem_col;
	if (c <= 0 || c >= GEM_COLOURS || !gfx_has_gl) { *r = *g = *b = 1; return 0; }
	if (c == GEM_COLOURS - 1) {
		/* rainbow: cycling hue */
		float h = fmodf(SDL_GetTicks() / 1600.0f, 1.0f) * 6.0f;
		float x = 1.0f - fabsf(fmodf(h, 2.0f) - 1.0f);
		int k = (int)h;
		*r = (k == 0 || k == 5) ? 1 : (k == 1 || k == 4) ? x : 0;
		*g = (k == 1 || k == 2) ? 1 : (k == 0 || k == 3) ? x : 0;
		*b = (k == 3 || k == 4) ? 1 : (k == 2 || k == 5) ? x : 0;
		*r = 0.2f + 0.8f * *r; *g = 0.2f + 0.8f * *g; *b = 0.2f + 0.8f * *b;
		return 1;
	}
	*r = gem_rgb[c][0]; *g = gem_rgb[c][1]; *b = gem_rgb[c][2];
	return 1;
}

/* ------------------------------------------------------------------ */
/* zoom                                                                 */
/* ------------------------------------------------------------------ */

/* zoom input goes to the map while it's open (GFX_MapZoomBy), else the view */
static int map_open = 0;
static float map_zoom_tgt = 1.0f;

void GFX_ZoomBy(float f)
{
	if (map_open) {
		map_zoom_tgt *= f;
		if (map_zoom_tgt < 0.35f) map_zoom_tgt = 0.35f;
		if (map_zoom_tgt > 3.0f) map_zoom_tgt = 3.0f;
		return;
	}
	{
		float old = zoom_tgt;
		zoom_tgt *= f;
		if (zoom_tgt < ZOOM_MIN) zoom_tgt = ZOOM_MIN;
		if (zoom_tgt > ZOOM_MAX) zoom_tgt = ZOOM_MAX;
		/* stop at exactly 1x when passing through it */
		if ((old - 1.0f) * (zoom_tgt - 1.0f) < 0.0f) zoom_tgt = 1.0f;
	}
}

/* touch: a pinch zooms the view during play, or the map while it is open */
void GFX_PinchZoom(float f)
{
	if ((zoom_ok && !classic43) || map_open) GFX_ZoomBy(f);
}

void GFX_SetZoomEnabled(int on)
{
	zoom_ok = on && gfx_has_gl;
	if (!zoom_ok) zoom_dir = 0;
}

float GFX_Zoom() { return zoom_cur; }

/* once per frame, between frames: ease toward the target, resize the world */
static void ZoomStep()
{
	int ww, wh;
	if (!gfx_has_gl) { zoom_cur = zoom_tgt = 1.0f; return; }
	if (zoom_dir) GFX_ZoomBy(zoom_dir > 0 ? 1.025f : 1.0f / 1.025f);
	zoom_cur += (zoom_tgt - zoom_cur) * 0.18f;
	if (fabsf(zoom_tgt - zoom_cur) < 0.002f) zoom_cur = zoom_tgt;
	{
		int pct = (int)(zoom_tgt * 100 + 0.5f);
		static int saved_pct = -1;
		gfx_cfg.zoom = pct;
		if (saved_pct < 0) saved_pct = pct;
		/* save once the zoom settles */
		if (pct != saved_pct && zoom_cur == zoom_tgt && !zoom_dir) { saved_pct = pct; GFX_SaveConfig(); }
	}
	WorldSize(zoom_cur, &ww, &wh);
	if (ww != WORLD_W || wh != WORLD_H) {
		if (getenv("MERITOUS_DEBUG_ZOOM")) fprintf(stderr, "zoom %.2f -> world %dx%d\n", zoom_cur, ww, wh);
		AllocWorld(ww, wh);
	}
}

/* ------------------------------------------------------------------ */
/* events                                                               */
/* ------------------------------------------------------------------ */

int GFX_HandleEvent(SDL_Event *e)
{
	if (e->type == SDL_WINDOWEVENT) {
		if (e->window.event == SDL_WINDOWEVENT_SIZE_CHANGED || e->window.event == SDL_WINDOWEVENT_RESIZED) {
			pending_w = DesiredWidth();
		}
		return 0;
	}
	if (e->type == SDL_MOUSEWHEEL) {
		if (zoom_ok && !classic43 && e->wheel.y != 0) {
			int steps = e->wheel.y * (e->wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1 : 1);
			GFX_ZoomBy(powf(1.15f, (float)steps));
			return 1;
		}
		return 0;
	}
	if (e->type == SDL_KEYUP) {
		SDL_Keycode k = e->key.keysym.sym;
		if (k == SDLK_MINUS || k == SDLK_KP_MINUS || k == SDLK_EQUALS || k == SDLK_PLUS || k == SDLK_KP_PLUS) {
			zoom_dir = 0;
			return zoom_ok && !classic43;
		}
	}
	if (e->type == SDL_KEYDOWN && zoom_ok && !classic43) {
		SDL_Keycode k = e->key.keysym.sym;
		if (k == SDLK_MINUS || k == SDLK_KP_MINUS) { zoom_dir = -1; return 1; }
		if (k == SDLK_EQUALS || k == SDLK_PLUS || k == SDLK_KP_PLUS) { zoom_dir = 1; return 1; }
	}
	if (e->type == SDL_KEYDOWN) {
		SDL_Keycode k = e->key.keysym.sym;
		if (e->key.repeat) {
			if (k == SDLK_F2 || k == SDLK_F3 || k == SDLK_F4 || k == SDLK_F5 || k == SDLK_F6 || k == SDLK_F7 || k == SDLK_F8 || k == SDLK_F11) return 1;
			if (k == SDLK_RETURN && (e->key.keysym.mod & KMOD_ALT)) return 1;
			return 0;
		}
		if (k == SDLK_F11 || (k == SDLK_RETURN && (e->key.keysym.mod & KMOD_ALT))) {
			gfx_cfg.fullscreen ^= 1;
			GFX_ApplySettings();
			GFX_SaveConfig();
			return 1;
		}
		if (k == SDLK_F2) {
			if (!gfx_has_gl) {
				GFX_Toast("Enhanced graphics need OpenGL 3.3");
			} else {
				gfx_cfg.enhanced ^= 1;
				GFX_Toast(gfx_cfg.enhanced ? "Graphics: enhanced (lights & shadows)" : "Graphics: classic");
			}
			GFX_SaveConfig();
			return 1;
		}
		if (k == SDLK_F3) {
			gfx_cfg.effects ^= 1;
			GFX_Toast(gfx_cfg.effects ? "Effects: on" : "Effects: off");
			GFX_SaveConfig();
			return 1;
		}
		if (k == SDLK_F4) {
			gfx_cfg.crt ^= 1;
			GFX_Toast(gfx_cfg.crt ? "Scanlines: on" : "Scanlines: off");
			GFX_SaveConfig();
			return 1;
		}
		if (k == SDLK_F6 || k == SDLK_F7 || k == SDLK_F8) {
			char msg[96];
			if (!gfx_has_gl || !gfx_cfg.enhanced) {
				GFX_Toast("Themes, ray tracing and 3D need enhanced graphics (F2)");
				return 1;
			}
			if (k == SDLK_F6) {
				gfx_cfg.theme = (gfx_cfg.theme + 1) % THEME_COUNT;
				snprintf(msg, sizeof(msg), "Theme: %s", themes[gfx_cfg.theme].name);
			} else if (k == SDLK_F7) {
				gfx_cfg.raytrace ^= 1;
				snprintf(msg, sizeof(msg), "Ray tracing: %s", gfx_cfg.raytrace ? "on" : "off");
			} else {
				gfx_cfg.models ^= 1;
				snprintf(msg, sizeof(msg), "3D models: %s", gfx_cfg.models ? "on" : "off");
			}
			GFX_Toast(msg);
			GFX_SaveConfig();
			return 1;
		}
		if (k == SDLK_F5) {
			gfx_cfg.widescreen ^= 1;
			GFX_ApplySettings();
			GFX_Toast(gfx_cfg.widescreen ? "Widescreen: on" : "Widescreen: off (4:3)");
			GFX_SaveConfig();
			return 1;
		}
	}
	return 0;
}

/* ------------------------------------------------------------------ */
/* present                                                              */
/* ------------------------------------------------------------------ */

static void DrawToast()
{
	SDL_Surface *old_screen;
	int old_layer, w, x;
	if (toast_timer <= 0 || classic43) return;
	old_screen = screen;
	old_layer = cur_layer;
	GFX_SetLayer(LAYER_UI);
	w = strlen(toast_msg) * 8;
	x = (SCREEN_W - w) / 2;
	DrawRect(x - 8, 40, w + 16, 20, 0);
	DrawRect(x - 7, 41, w + 14, 18, 96);
	DrawRect(x - 6, 42, w + 12, 16, 32);
	draw_text(x, 46, toast_msg, toast_timer > 20 ? 255 : 128 + toast_timer * 6);
	toast_timer--;
	cur_layer = old_layer;
	screen = old_screen;
}

static void ViewportRect(int dw, int dh, int sw, int *vx, int *vy, int *vw, int *vh)
{
	double aspect = (double)sw / SCREEN_H;
	if ((double)dw / dh > aspect) {
		*vh = dh;
		*vw = (int)(dh * aspect + 0.5);
	} else {
		*vw = dw;
		*vh = (int)(dw / aspect + 0.5);
	}
	*vx = (dw - *vw) / 2;
	*vy = (dh - *vh) / 2;
}

static void UploadRG(GLuint tex, int *tw, int *th, int w, int h, SDL_Surface *s, const Uint8 *mask)
{
	int x, y;
	Uint8 *d = upload_buf;
	for (y = 0; y < h; y++) {
		const Uint8 *p = (const Uint8 *)s->pixels + y * s->pitch;
		const Uint8 *m = mask ? mask + y * s->pitch : NULL;
		for (x = 0; x < w; x++) {
			*d++ = p[x];
			*d++ = m ? m[x] : 0;
		}
	}
	qBindTexture(GL_TEXTURE_2D, tex);
	if (*tw != w || *th != h) {
		qTexImage2D(GL_TEXTURE_2D, 0, GL_RG8, w, h, 0, GL_RG, GL_UNSIGNED_BYTE, upload_buf);
		TexParams(GL_NEAREST);
		*tw = w;
		*th = h;
	} else {
		qTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RG, GL_UNSIGNED_BYTE, upload_buf);
	}
}

/* 128 glyphs of 8x8 from the game font, side by side, for button labels */
static void LoadFontTexture()
{
	FILE *f = fopen("dat/d/font.dat", "rb");
	static Uint8 img[8 * 1024];
	int c, x, y;
	if (!f) return;
	for (c = 0; c < 128; c++)
		for (y = 0; y < 8; y++)
			for (x = 0; x < 8; x++) {
				int v = fgetc(f);
				img[y * 1024 + c * 8 + x] = (Uint8)(v < 0 ? 0 : v);
			}
	fclose(f);
	qGenTextures(1, &t_font);
	qActiveTexture(GL_TEXTURE7);
	qBindTexture(GL_TEXTURE_2D, t_font);
	qTexImage2D(GL_TEXTURE_2D, 0, GL_R8, 1024, 8, 0, GL_RED, GL_UNSIGNED_BYTE, img);
	TexParams(GL_NEAREST);
}

/* Draws the touch controls into the bound framebuffer (size dw x dh). */
static void DrawTouchGL(TouchWidget *tw, int n, int dw, int dh)
{
	float w[8 * 4], st[8 * 4], lab[8 * 4];
	int i, j;
	if (n <= 0 || !p_touch) return;
	if (!t_font) LoadFontTexture();
	for (i = 0; i < n && i < 8; i++) {
		int k = (int)(tw[i].r * 0.45f / 8.0f);
		if (k < 1) k = 1;
		w[i * 4 + 0] = tw[i].x;
		w[i * 4 + 1] = tw[i].y;
		w[i * 4 + 2] = tw[i].r;
		w[i * 4 + 3] = (float)tw[i].kind;
		st[i * 4 + 0] = tw[i].alpha;
		st[i * 4 + 1] = (float)tw[i].pressed;
		st[i * 4 + 2] = tw[i].kind == TW_STICK ? tw[i].kx : (float)(k * 8);
		st[i * 4 + 3] = tw[i].ky;
		for (j = 0; j < 4; j++) lab[i * 4 + j] = (float)(unsigned char)tw[i].label[j];
		for (j = 0; j < 4; j++) if (!tw[i].label[j]) { for (; j < 4; j++) lab[i * 4 + j] = 0; }
	}
	qViewport(0, 0, dw, dh);
	qEnable(GL_BLEND);
	qBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
	qUseProgram(p_touch);
	BindTex(5, t_font);
	qUniform1i(U(p_touch, "uFont"), 5);
	qUniform2f(U(p_touch, "uRes"), (float)dw, (float)dh);
	qUniform1i(U(p_touch, "uN"), n < 8 ? n : 8);
	qUniform4fv(U(p_touch, "uW"), 8, w);
	qUniform4fv(U(p_touch, "uS"), 8, st);
	qUniform4fv(U(p_touch, "uL"), 8, lab);
	qDrawArrays(GL_TRIANGLES, 0, 3);
	qDisable(GL_BLEND);
}

#include "gfx3d.inl"
#include "gfxmap.inl"

static void PresentGL_();

/* MERITOUS_PROFILE=1: print the average frame cost (CPU + GPU, glFinish) */
static void PresentGL()
{
	static int prof = -1, n = 0;
	static double acc = 0, worst = 0;
	Uint64 t0;
	if (prof < 0) prof = getenv("MERITOUS_PROFILE") != NULL;
	if (!prof) { PresentGL_(); return; }
	t0 = SDL_GetPerformanceCounter();
	PresentGL_();
	qFinish();
	{
		double ms = (SDL_GetPerformanceCounter() - t0) * 1000.0 / SDL_GetPerformanceFrequency();
		acc += ms;
		if (ms > worst) worst = ms;
		if (++n == 120) {
			fprintf(stderr, "profile: %.2f ms/frame avg, %.2f worst (3D %d, RT %d, theme %d, %dx%d)\n", acc / n, worst,
				GFX_ModelsActive(), GFX_RaytraceActive(), GFX_ThemeActive(), SCREEN_W, SCREEN_H);
			n = 0; acc = 0; worst = 0;
		}
	}
}

static void PresentGL_()
{
	int sw, sh = SCREEN_H, dw, dh, vx, vy, vw, vh;
	int uw = classic43 ? 640 : SCREEN_W;    /* output (UI) width */
	int use_map = 0;
	SDL_Surface *src;
	int lit, enhanced = gfx_cfg.enhanced;
	int use_ui = !classic43;
	float t = SDL_GetTicks() / 1000.0f;

	const Theme *th = Theme_Current();
	int use3d = 0, rt, use_float;

	src = classic43 ? s_classic : s_world;
	sw = src->w;
	sh = src->h;
	lit = enhanced && view_lit && !classic43;
	rt = lit && GFX_RaytraceActive();
	use_float = !classic43 && float_used;

	/* --- uploads (on the scratch unit) --- */
	qActiveTexture(GL_TEXTURE7);
	UploadRG(t_world, &t_world_w, &t_world_h, sw, sh, src, classic43 ? NULL : m_world);
	if (use_ui) UploadRG(t_ui, &t_ui_w, &t_ui_h, s_ui->w, s_ui->h, s_ui, m_ui);
	qBindTexture(GL_TEXTURE_2D, t_pal);
	qTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 256, 1, GL_RGBA, GL_UNSIGNED_BYTE, phys_pal);
	if (lit && grid_dirty && grid_w > 0) {
		qBindTexture(GL_TEXTURE_2D, t_walls);
		if (t_walls_w != grid_w || t_walls_h != grid_h) {
			qTexImage2D(GL_TEXTURE_2D, 0, GL_R8, grid_w, grid_h, 0, GL_RED, GL_UNSIGNED_BYTE, grid_data);
			TexParams(GL_LINEAR);
			t_walls_w = grid_w;
			t_walls_h = grid_h;
		} else {
			qTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, grid_w, grid_h, GL_RED, GL_UNSIGNED_BYTE, grid_data);
		}
		grid_dirty = 0;
	}

	if (use_float) {
		qActiveTexture(GL_TEXTURE7);
		UploadRG(t_float, &t_float_w, &t_float_h, sw, sh, s_float, m_float);
	}
	if (lit) Lights_Upload();
	qBindVertexArray(vao_empty);
	qDisable(GL_BLEND);
	if (lit && GFX_ModelsActive()) use3d = Present3D(sw, sh, t);

	if (!use3d) {
	EnsureTarget(&tg_scene, sw, sh);
	qBindVertexArray(vao_empty);
	qDisable(GL_BLEND);

	/* --- lightmap --- */
	if (lit) {
		EnsureTarget(&tg_light, sw / 2, sh / 2);
		BindTarget(&tg_light);
		qUseProgram(p_light);
		BindTex(0, t_walls);
		qUniform1i(U(p_light, "uWalls"), 0);
		qUniform2f(U(p_light, "uGridOrigin"), (float)(grid_tx0 * 32), (float)(grid_ty0 * 32));
		qUniform2i(U(p_light, "uGridSize"), grid_w, grid_h);
		qUniform2f(U(p_light, "uScroll"), (float)view_sx, (float)view_sy);
		qUniform1f(U(p_light, "uScale"), (float)sw / tg_light.w);
		qUniform1i(U(p_light, "uNumLights"), n_lights);
		BindTex(1, t_lights);
		qUniform1i(U(p_light, "uLights"), 1);
		qUniform1f(U(p_light, "uFrame"), (float)(frame_counter % 64));
		qUniform1f(U(p_light, "uTime"), t);
		qUniform1i(U(p_light, "uRT"), rt);
		qUniform3f(U(p_light, "uSun"), th->sun_dir[0], th->sun_dir[1], th->sun_k);
		qUniform3f(U(p_light, "uSunCol"), th->sun_col[0], th->sun_col[1], th->sun_col[2]);
		qUniform4f(U(p_light, "uWallGlow"), th->wall_glow_col[0], th->wall_glow_col[1], th->wall_glow_col[2], th->wall_glow);
		qUniform1i(U(p_light, "uWallFx"), th->floor_fx);
		qDrawArrays(GL_TRIANGLES, 0, 3);
	}

	/* --- ray traced bounce light --- */
	if (rt && p_gi2d) {
		Target *cur, *prev;
		float dsx = (float)view_sx - gi2_prev_sx, dsy = (float)view_sy - gi2_prev_sy;
		EnsureTarget(&tg_gi2[0], sw / 2, sh / 2);
		EnsureTarget(&tg_gi2[1], sw / 2, sh / 2);
		cur = &tg_gi2[gi2_cur];
		prev = &tg_gi2[gi2_cur ^ 1];
		BindTarget(cur);
		qUseProgram(p_gi2d);
		BindTex(0, t_walls);
		BindTex(1, tg_light.tex);
		BindTex(2, prev->tex);
		qUniform1i(U(p_gi2d, "uWalls"), 0);
		qUniform1i(U(p_gi2d, "uLight"), 1);
		qUniform1i(U(p_gi2d, "uPrev"), 2);
		qUniform2f(U(p_gi2d, "uGridOrigin"), (float)(grid_tx0 * 32), (float)(grid_ty0 * 32));
		qUniform2i(U(p_gi2d, "uGridSize"), grid_w, grid_h);
		qUniform2f(U(p_gi2d, "uScroll"), (float)view_sx, (float)view_sy);
		qUniform2f(U(p_gi2d, "uScreen"), (float)sw, (float)sh);
		qUniform1f(U(p_gi2d, "uScale"), (float)sw / cur->w);
		qUniform2f(U(p_gi2d, "uShift"), dsx, dsy);
		qUniform1i(U(p_gi2d, "uReset"), (!gi2_valid || fabsf(dsx) > 200 || fabsf(dsy) > 200) ? 1 : 0);
		qUniform1f(U(p_gi2d, "uFrame"), (float)(frame_counter % 256));
		qDrawArrays(GL_TRIANGLES, 0, 3);
		gi2_prev_sx = (float)view_sx;
		gi2_prev_sy = (float)view_sy;
		gi2_valid = 1;
	} else {
		gi2_valid = 0;
	}

	/* --- composite --- */
	BindTarget(&tg_scene);
	qUseProgram(p_comp);
	BindTex(0, t_world);
	BindTex(1, t_pal);
	BindTex(2, lit ? tg_light.tex : 0);
	qUniform1i(U(p_comp, "uWorld"), 0);
	qUniform1i(U(p_comp, "uPal"), 1);
	qUniform1i(U(p_comp, "uLight"), 2);
	qUniform2f(U(p_comp, "uScreen"), (float)sw, (float)sh);
	qUniform1i(U(p_comp, "uLit"), lit);
	qUniform1f(U(p_comp, "uDim"), classic43 ? 0.0f : view_dim);
	BindTex(3, t_walls);
	BindTex(4, (rt && gi2_valid) ? tg_gi2[gi2_cur].tex : 0);
	BindTex(5, t_float);
	qUniform1i(U(p_comp, "uWalls"), 3);
	qUniform1i(U(p_comp, "uGI"), 4);
	qUniform1i(U(p_comp, "uFloat"), 5);
	qUniform1i(U(p_comp, "uUseFloat"), use_float);
	qUniform2f(U(p_comp, "uGridOrigin"), (float)(grid_tx0 * 32), (float)(grid_ty0 * 32));
	qUniform2i(U(p_comp, "uGridSize"), grid_w, grid_h);
	qUniform2f(U(p_comp, "uScroll"), (float)view_sx, (float)view_sy);
	qUniform1f(U(p_comp, "uTime"), t);
	qUniform1i(U(p_comp, "uFloorFx"), lit ? th->floor_fx : 0);
	qUniform1f(U(p_comp, "uFloorK"), th->floor_fx_k);
	qUniform1f(U(p_comp, "uDesat"), lit ? th->desat : 0.0f);
	qUniform1f(U(p_comp, "uGIk"), (rt && gi2_valid) ? 1.2f : 0.0f);
	qUniform1f(U(p_comp, "uEmisK"), lit ? th->emissive_k : 1.0f);
	{
		float gr, gg, gb;
		int on = GFX_GemColour(&gr, &gg, &gb);
		qUniform4f(U(p_comp, "uGem"), gr, gg, gb, on ? 1.0f : 0.0f);
	}
	{
		float sx = 0, sy = 0;
		int nw = 0, i;
		float wv[24], wv2[24];
		if (gfx_cfg.effects && !classic43) {
			sx = shake_x;
			sy = shake_y;
			nw = n_waves;
			for (i = 0; i < nw; i++) {
				wv[i*4+0] = wave_data[i*5+0] - view_sx;
				wv[i*4+1] = wave_data[i*5+1] - view_sy;
				wv[i*4+2] = wave_data[i*5+2];
				wv[i*4+3] = wave_data[i*5+3];
				wv2[i*4+0] = wave_data[i*5+4];
				wv2[i*4+1] = wv2[i*4+2] = wv2[i*4+3] = 0;
			}
		}
		qUniform2f(U(p_comp, "uShake"), sx, sy);
		qUniform1i(U(p_comp, "uNumWaves"), nw);
		if (nw > 0) {
			qUniform4fv(U(p_comp, "uWave"), nw, wv);
			qUniform4fv(U(p_comp, "uWave2"), nw, wv2);
		}
	}
	if (lit) {
		float bl_pos[32], bl_col[32];
		int nb = 0, i;
		for (i = 0; i < n_lights && nb < 8; i++) {
			/* the brightest lights drive the bump mapping */
			if (light_pos[i*4+2] < 60) continue;
			bl_pos[nb*4+0] = light_pos[i*4+0] - view_sx;
			bl_pos[nb*4+1] = light_pos[i*4+1] - view_sy;
			bl_pos[nb*4+2] = light_pos[i*4+2];
			bl_pos[nb*4+3] = 40.0f;
			bl_col[nb*4+0] = light_col[i*4+0];
			bl_col[nb*4+1] = light_col[i*4+1];
			bl_col[nb*4+2] = light_col[i*4+2];
			bl_col[nb*4+3] = 0;
			nb++;
		}
		qUniform1i(U(p_comp, "uNumBL"), nb);
		if (nb > 0) {
			qUniform4fv(U(p_comp, "uBLPos"), nb, bl_pos);
			qUniform4fv(U(p_comp, "uBLCol"), nb, bl_col);
		}
		qUniform3f(U(p_comp, "uAmbient"), ambient[0], ambient[1], ambient[2]);
		qUniform2f(U(p_comp, "uCaster"), caster_x - view_sx, caster_y - view_sy);
		qUniform1f(U(p_comp, "uBump"), 3.0f);
	}
	qDrawArrays(GL_TRIANGLES, 0, 3);
	if (rt) gi2_cur ^= 1;
	} /* !use3d */
	BindTarget(&tg_scene);

	/* --- particles --- */
	if (gfx_cfg.effects && n_part > 0 && (part_screen_space ? classic43 : !classic43)) {
		int i;
		float ox = part_screen_space ? 0 : (float)view_sx + shake_x;
		float oy = part_screen_space ? 0 : (float)view_sy + shake_y + (use3d ? PROJ_K * Z_FLOAT * 0.7f : 0.0f);
		for (i = 0; i < n_part; i++) {
			part_buf[i*8+0] -= ox;
			part_buf[i*8+1] -= oy;
		}
		qEnable(GL_BLEND);
		qBlendFunc(GL_ONE, GL_ONE);
		qUseProgram(p_part);
		qUniform2f(U(p_part, "uScreen"), (float)sw, (float)sh);
		qUniform1f(U(p_part, "uGain"), enhanced ? 1.6f : 1.0f);
		qUniform1f(U(p_part, "uPS"), use3d ? (float)S3 : 1.0f);
		qBindVertexArray(vao_part);
		qBindBuffer(GL_ARRAY_BUFFER, vbo_part);
		qBufferData(GL_ARRAY_BUFFER, n_part * 8 * sizeof(float), part_buf, GL_STREAM_DRAW);
		qDrawArrays(GL_POINTS, 0, n_part);
		qBindVertexArray(vao_empty);
		qDisable(GL_BLEND);
		for (i = 0; i < n_part; i++) {
			part_buf[i*8+0] += ox;
			part_buf[i*8+1] += oy;
		}
	}

	/* --- bloom --- */
	if (enhanced) {
		EnsureTarget(&tg_b0, sw / 2, sh / 2);
		EnsureTarget(&tg_b1, sw / 2, sh / 2);
		EnsureTarget(&tg_c0, sw / 4, sh / 4);
		EnsureTarget(&tg_c1, sw / 4, sh / 4);

		qUseProgram(p_bright);
		qUniform1i(U(p_bright, "uSrc"), 0);
		BindTarget(&tg_b0);
		BindTex(0, tg_scene.tex);
		qUniform2f(U(p_bright, "uSrcTexel"), 1.0f / tg_scene.w, 1.0f / tg_scene.h);
		qUniform2f(U(p_bright, "uOutSize"), (float)tg_b0.w, (float)tg_b0.h);
		qUniform1f(U(p_bright, "uThreshold"), classic43 ? 0.85f : 0.9f);
		qDrawArrays(GL_TRIANGLES, 0, 3);

		qUseProgram(p_blur);
		qUniform1i(U(p_blur, "uSrc"), 0);
		qUniform2f(U(p_blur, "uOutSize"), (float)tg_b0.w, (float)tg_b0.h);
		BindTarget(&tg_b1);
		BindTex(0, tg_b0.tex);
		qUniform2f(U(p_blur, "uDir"), 1.0f / tg_b0.w, 0);
		qDrawArrays(GL_TRIANGLES, 0, 3);
		BindTarget(&tg_b0);
		BindTex(0, tg_b1.tex);
		qUniform2f(U(p_blur, "uDir"), 0, 1.0f / tg_b0.h);
		qDrawArrays(GL_TRIANGLES, 0, 3);

		qUseProgram(p_bright);
		BindTarget(&tg_c0);
		BindTex(0, tg_b0.tex);
		qUniform2f(U(p_bright, "uSrcTexel"), 1.0f / tg_b0.w, 1.0f / tg_b0.h);
		qUniform2f(U(p_bright, "uOutSize"), (float)tg_c0.w, (float)tg_c0.h);
		qUniform1f(U(p_bright, "uThreshold"), 0.0f);
		qDrawArrays(GL_TRIANGLES, 0, 3);

		qUseProgram(p_blur);
		qUniform2f(U(p_blur, "uOutSize"), (float)tg_c0.w, (float)tg_c0.h);
		{
			int pass;
			for (pass = 0; pass < 2; pass++) {
				BindTarget(&tg_c1);
				BindTex(0, tg_c0.tex);
				qUniform2f(U(p_blur, "uDir"), (1.0f + pass) / tg_c0.w, 0);
				qDrawArrays(GL_TRIANGLES, 0, 3);
				BindTarget(&tg_c0);
				BindTex(0, tg_c1.tex);
				qUniform2f(U(p_blur, "uDir"), 0, (1.0f + pass) / tg_c0.h);
				qDrawArrays(GL_TRIANGLES, 0, 3);
			}
		}
	}

	/* --- final --- */
	DrawableSize(&dw, &dh);
	ViewportRect(dw, dh, uw, &vx, &vy, &vw, &vh);
	use_map = Map_Render(vw, vh, t);
	qBindFramebuffer(GL_FRAMEBUFFER, 0);
	qViewport(0, 0, dw, dh);
	qClearColor(0, 0, 0, 1);
	qClear(GL_COLOR_BUFFER_BIT);
	ViewportRect(dw, dh, uw, &vx, &vy, &vw, &vh);
	qViewport(vx, vy, vw, vh);

	qUseProgram(p_final);
	BindTex(0, tg_scene.tex);
	BindTex(1, enhanced ? tg_b0.tex : 0);
	BindTex(2, enhanced ? tg_c0.tex : 0);
	BindTex(3, t_ui);
	BindTex(4, t_pal);
	qUniform1i(U(p_final, "uScene"), 0);
	qUniform1i(U(p_final, "uBloomA"), 1);
	qUniform1i(U(p_final, "uBloomB"), 2);
	qUniform1i(U(p_final, "uUI"), 3);
	qUniform1i(U(p_final, "uPal"), 4);
	BindTex(5, use_map ? tg_map.tex : 0);
	qUniform1i(U(p_final, "uMapTex"), 5);
	qUniform1i(U(p_final, "uUseMap"), use_map);
	qUniform2f(U(p_final, "uScreen"), (float)uw, (float)SCREEN_H);
	qUniform2f(U(p_final, "uOut"), (float)vw, (float)vh);
	{
		/* the visible part of the world layer: the screen size / zoom, centred */
		float z = classic43 ? 1.0f : zoom_cur;
		float vwid = classic43 ? 1.0f : (float)uw / z / sw;
		float vhei = classic43 ? 1.0f : (float)SCREEN_H / z / sh;
		qUniform4f(U(p_final, "uView"), (1.0f - vwid) * 0.5f, (1.0f - vhei) * 0.5f, vwid, vhei);
	}
	qUniform1i(U(p_final, "uEnhanced"), enhanced);
	qUniform1i(U(p_final, "uUseUI"), use_ui);
	qUniform1i(U(p_final, "uCRT"), gfx_cfg.crt);
	qUniform1f(U(p_final, "uTime"), t);
	qUniform1f(U(p_final, "uHurt"), (gfx_cfg.effects && !classic43) ? hurt_amt : 0.0f);
	qUniform4f(U(p_final, "uFlash"), flash_col[0], flash_col[1], flash_col[2],
		(gfx_cfg.effects && !classic43) ? flash_col[3] : 0.0f);
	qUniform1f(U(p_final, "uBloomStr"), classic43 ? 0.45f : 1.0f);
	qUniform2f(U(p_final, "uSceneRes"), (float)tg_scene.w, (float)tg_scene.h);
	if (lit) {
		qUniform3f(U(p_final, "uTint"), th->tint[0], th->tint[1], th->tint[2]);
		qUniform4f(U(p_final, "uGrade"), th->contrast, th->vignette, th->grain, gfx_cfg.effects ? th->haze : 0.0f);
	} else {
		qUniform3f(U(p_final, "uTint"), 1, 1, 1);
		qUniform4f(U(p_final, "uGrade"), 1, 1, 1, 0);
	}
	qDrawArrays(GL_TRIANGLES, 0, 3);

	{
		TouchWidget tw[TOUCH_MAX_WIDGETS];
		int ntw;
		Touch_SetView(vx, vy, vw, vh, uw, SCREEN_H);
		SetMouseView(vx, vy, vw, vh, uw);
		ntw = Touch_Frame(tw, dw, dh);
		DrawTouchGL(tw, ntw, dw, dh);
	}

	if (test_mode) {
		int i;
		for (i = 0; i < n_script; i++) {
			if (ScriptFrame(&script[i]) == (int)frame_counter && !strcmp(script[i].what, "shot")) {
				char path[512];
				const char *dir = getenv("MERITOUS_SHOT_DIR");
				int cw = uw * 2, ch = SCREEN_H * 2;
				SDL_Surface *cap;
				int y;
				Uint8 *tmp;
				/* capture in RGBA8 */
				if (!tg_capture.tex || tg_capture.w != cw || tg_capture.h != ch) {
					if (!tg_capture.tex) { qGenTextures(1, &tg_capture.tex); qGenFramebuffers(1, &tg_capture.fbo); }
					qActiveTexture(GL_TEXTURE7);
					qBindTexture(GL_TEXTURE_2D, tg_capture.tex);
					qTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, cw, ch, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
					TexParams(GL_NEAREST);
					qBindFramebuffer(GL_FRAMEBUFFER, tg_capture.fbo);
					qFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tg_capture.tex, 0);
					tg_capture.w = cw; tg_capture.h = ch;
				}
				qBindFramebuffer(GL_FRAMEBUFFER, tg_capture.fbo);
				qViewport(0, 0, cw, ch);
				qUseProgram(p_final);
				qUniform2f(U(p_final, "uOut"), (float)cw, (float)ch);
				qDrawArrays(GL_TRIANGLES, 0, 3);
				if (touch_visible) {
					TouchWidget tw[TOUCH_MAX_WIDGETS];
					DrawTouchGL(tw, Touch_Widgets(tw, cw, ch), cw, ch);
				}
				cap = SDL_CreateRGBSurfaceWithFormat(0, cw, ch, 32, SDL_PIXELFORMAT_RGBA32);
				tmp = malloc(cw * ch * 4);
				qReadPixels(0, 0, cw, ch, GL_RGBA, GL_UNSIGNED_BYTE, tmp);
				for (y = 0; y < ch; y++) memcpy((Uint8 *)cap->pixels + y * cap->pitch, tmp + (ch - 1 - y) * cw * 4, cw * 4);
				free(tmp);
				snprintf(path, sizeof(path), "%s/%s_%05d.bmp", dir ? dir : ".", "shot", (int)frame_counter);
				SDL_SaveBMP(cap, path);
				if (getenv("MERITOUS_DUMP_UI")) {
					snprintf(path, sizeof(path), "%s/ui_%05d.bmp", dir ? dir : ".", (int)frame_counter);
					SDL_SaveBMP(s_ui, path);
					fprintf(stderr, "dump: SCREEN_W=%d s_ui=%dx%d pitch=%d world=%d t_ui=%dx%d\n", SCREEN_W, s_ui->w, s_ui->h, s_ui->pitch, s_world->w, t_ui_w, t_ui_h);
				}
				SDL_FreeSurface(cap);
				qBindFramebuffer(GL_FRAMEBUFFER, 0);
			}
		}
	}

	SDL_GL_SwapWindow(win);
	if (float_used && s_float) {
		SDL_FillRect(s_float, NULL, 0);
		memset(m_float, 0, MAX_WORLD_W * MAX_WORLD_H);
		float_used = 0;
	}
	Inst_Clear();
	{
		GLenum err = qGetError();
		static int reported = 0;
		if (err != GL_NO_ERROR && reported < 5) {
			fprintf(stderr, "meritous: GL error 0x%x\n", err);
			reported++;
		}
	}
}

static void FillCircle(float cx, float cy, float r, SDL_Color c)
{
	SDL_Vertex v[3 * 32];
	int i;
	for (i = 0; i < 32; i++) {
		float a0 = (float)i / 32 * 6.2831853f, a1 = (float)(i + 1) / 32 * 6.2831853f;
		v[i * 3 + 0].position.x = cx; v[i * 3 + 0].position.y = cy;
		v[i * 3 + 1].position.x = cx + cosf(a0) * r; v[i * 3 + 1].position.y = cy + sinf(a0) * r;
		v[i * 3 + 2].position.x = cx + cosf(a1) * r; v[i * 3 + 2].position.y = cy + sinf(a1) * r;
		v[i * 3 + 0].color = v[i * 3 + 1].color = v[i * 3 + 2].color = c;
		v[i * 3 + 0].tex_coord.x = v[i * 3 + 0].tex_coord.y = 0;
		v[i * 3 + 1].tex_coord = v[i * 3 + 2].tex_coord = v[i * 3 + 0].tex_coord;
	}
	SDL_RenderGeometry(ren, NULL, v, 3 * 32, NULL, 0);
}

/* Plain renderer: translucent discs (no labels). */
static void DrawTouchBasic(TouchWidget *tw, int n)
{
	int i;
	SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
	for (i = 0; i < n; i++) {
		SDL_Color c = { 180, 215, 255, (Uint8)(tw[i].alpha * (tw[i].pressed ? 110 : 60)) };
		FillCircle(tw[i].x, tw[i].y, tw[i].r, c);
		if (tw[i].kind == TW_STICK) {
			c.a = (Uint8)(tw[i].alpha * 150);
			FillCircle(tw[i].x + tw[i].kx, tw[i].y + tw[i].ky, tw[i].r * 0.42f, c);
		}
	}
}

static void PresentBasic()
{
	SDL_Surface *src = classic43 ? s_classic : s_world;
	int sw = src->w, x, y;
	Uint32 pal32[256];
	int i;

	for (i = 0; i < 256; i++) {
		pal32[i] = 0xFF000000u | (phys_pal[i].r << 16) | (phys_pal[i].g << 8) | phys_pal[i].b;
	}
	for (y = 0; y < SCREEN_H; y++) {
		Uint8 *p = (Uint8 *)src->pixels + y * src->pitch;
		Uint32 *d = rgb_buf + y * sw;
		for (x = 0; x < sw; x++) d[x] = pal32[p[x]];
		if (!classic43) {
			Uint8 *u = (Uint8 *)s_ui->pixels + y * s_ui->pitch;
			Uint8 *m = m_ui + y * s_ui->pitch;
			for (x = 0; x < sw; x++) if (m[x]) d[x] = pal32[u[x]];
		}
	}
	if (!rtex || rtex_w != sw || rtex_h != SCREEN_H) {
		if (rtex) SDL_DestroyTexture(rtex);
		rtex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, sw, SCREEN_H);
		rtex_w = sw;
		rtex_h = SCREEN_H;
	}
	SDL_UpdateTexture(rtex, NULL, rgb_buf, sw * 4);
	SDL_RenderSetLogicalSize(ren, sw, SCREEN_H);
	SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
	SDL_RenderClear(ren);
	SDL_RenderCopy(ren, rtex, NULL, NULL);
	{
		TouchWidget tw[TOUCH_MAX_WIDGETS];
		int ow, oh, n;
		int vx, vy, vw, vh;
		SDL_GetRendererOutputSize(ren, &ow, &oh);
		ViewportRect(ow, oh, sw, &vx, &vy, &vw, &vh);
		Touch_SetView(vx, vy, vw, vh, sw, SCREEN_H);
		SetMouseView(vx, vy, vw, vh, sw);
		n = Touch_Frame(tw, ow, oh);
		if (n > 0) {
			SDL_RenderSetLogicalSize(ren, 0, 0);
			SDL_RenderSetScale(ren, 1.0f, 1.0f);
			DrawTouchBasic(tw, n);
		}
	}
	SDL_RenderPresent(ren);
}

void GFX_Present()
{
	DrawToast();

	if (gfx_has_gl) PresentGL();
	else PresentBasic();
	if (gfx_has_gl) Map_EndFrame();

	frame_counter++;

	if (test_mode) {
		int i;
		for (i = 0; i < n_script; i++) {
			SDL_Event ev;
			if (ScriptFrame(&script[i]) != (int)frame_counter) continue;
			if (getenv("MERITOUS_DEBUG_SCRIPT")) fprintf(stderr, "script: frame %u %s %d\n", frame_counter, script[i].what, script[i].arg);
			if (!strcmp(script[i].what, "shot")) continue;
			if (!strcmp(script[i].what, "quit")) {
				exit(0);
			}
			memset(&ev, 0, sizeof(ev));
			if (!strcmp(script[i].what, "pinch")) {
				/* frame:pinch:P: two fingers around the right part of the
				   screen spread from 10% to P% apart, then lift */
				int k, j;
				for (k = 0; k < 5; k++) {
					float d = k == 0 ? 0.10f : k < 4 ? 0.10f + (script[i].arg / 1000.0f - 0.10f) * k / 3.0f : 0;
					for (j = 0; j < 2; j++) {
						memset(&ev, 0, sizeof(ev));
						ev.type = k == 0 ? SDL_FINGERDOWN : k < 4 ? SDL_FINGERMOTION : SDL_FINGERUP;
						ev.tfinger.fingerId = 80 + j;
						ev.tfinger.x = 0.75f + (j ? d : -d) * 0.5f;
						ev.tfinger.y = 0.55f;
						SDL_PushEvent(&ev);
					}
				}
				continue;
			}
			if (!strcmp(script[i].what, "tap")) {
				/* frame:tap:X*1000+Y: a finger tap at a UI point (touch menus) */
				int wx, wy, ww = 1, wh = 1, k;
				UIToMouse(script[i].arg / 1000, script[i].arg % 1000, &wx, &wy);
				SDL_GetWindowSize(win, &ww, &wh);
				for (k = 0; k < 2; k++) {
					memset(&ev, 0, sizeof(ev));
					ev.type = k ? SDL_FINGERUP : SDL_FINGERDOWN;
					ev.tfinger.fingerId = 77;
					ev.tfinger.x = (float)wx / ww;
					ev.tfinger.y = (float)wy / wh;
					SDL_PushEvent(&ev);
				}
				continue;
			}
			if (!strcmp(script[i].what, "click") || !strcmp(script[i].what, "hover")) {
				/* frame:click:X*1000+Y, in UI (640x480 menu) coordinates */
				int wx, wy, k = !strcmp(script[i].what, "click");
				UIToMouse(script[i].arg / 1000, script[i].arg % 1000, &wx, &wy);
				ev.type = SDL_MOUSEMOTION;
				ev.motion.x = wx; ev.motion.y = wy;
				ev.motion.windowID = SDL_GetWindowID(win);
				SDL_PushEvent(&ev);
				if (k) {
					memset(&ev, 0, sizeof(ev));
					ev.type = SDL_MOUSEBUTTONDOWN;
					ev.button.button = SDL_BUTTON_LEFT;
					ev.button.state = SDL_PRESSED;
					ev.button.x = wx; ev.button.y = wy;
					ev.button.windowID = SDL_GetWindowID(win);
					SDL_PushEvent(&ev);
				}
				continue;
			}
			ev.type = script[i].arg ? SDL_KEYDOWN : SDL_KEYUP;
			ev.key.state = script[i].arg ? SDL_PRESSED : SDL_RELEASED;
			ev.key.keysym.sym = SDL_GetKeyFromName(script[i].what);
			ev.key.keysym.scancode = SDL_GetScancodeFromKey(ev.key.keysym.sym);
			SDL_PushEvent(&ev);
		}
	}

	/* the UI layer is redrawn from scratch every frame */
	SDL_FillRect(s_ui, NULL, 0);
	memset(m_ui, 0, MAX_SCREEN_W * SCREEN_H);
	cur_layer = LAYER_WORLD;
	screen = classic43 ? s_classic : s_world;

	if (pending_w && pending_w != SCREEN_W) {
		AllocLayers(pending_w);
		screen = classic43 ? s_classic : s_world;
	}
	pending_w = 0;
	ZoomStep();
	screen = classic43 ? s_classic : s_world;
}
