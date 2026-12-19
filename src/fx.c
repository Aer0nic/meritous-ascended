//
//   fx.c
//
//   Game-side visual effects for Meritous: particles, light sources,
//   screen shake, shockwaves and damage feedback.
//
//   Most effects are triggered by watching the game state change from
//   one tick to the next, so the original game logic needs only a few
//   hooks. Effects use their own random number generator so they never
//   disturb the game's rand() sequence.
//
//   This file is part of Meritous and is distributed under the GNU GPL v3
//   (see gpl.txt).
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <SDL.h>

#include "gfx.h"
#include "fx.h"
#include "levelblit.h"
#include "mapgen.h"
#include "tiles.h"
#include "boss.h"
#include "audio.h"
#include "gamemap.h"
#include "theme.h"
#include "models.h"
#include "anim.h"

/* game state we watch */
extern int circuit_release, release_x, release_y, release_range, release_str;
extern int map_enabled;
extern int boss_x, boss_y;
extern int killed_enemies;
int FX_CollectBullets(float *out, int max);
int FX_CollectGems(float *out, int max);
void GetPlayerSpritePixels(Uint8 *out);
extern int scroll_home;

/* ------------------------------------------------------------------ */
/* rng                                                                  */
/* ------------------------------------------------------------------ */

static Uint32 rng_state = 0x9E3779B9u;

static Uint32 rnd()
{
	rng_state ^= rng_state << 13;
	rng_state ^= rng_state >> 17;
	rng_state ^= rng_state << 5;
	return rng_state;
}

static float frand()
{
	return (rnd() & 0xFFFFFF) / (float)0x1000000;
}

static float frange(float a, float b)
{
	return a + (b - a) * frand();
}

/* ------------------------------------------------------------------ */
/* particles                                                            */
/* ------------------------------------------------------------------ */

#define MAXP 5000

enum { PF_SCREEN = 1, PF_MOTE = 2, PF_HOMING = 4, PF_WEATHER = 8, PF_FLICKER = 16 };

typedef struct {
	float x, y, vx, vy;
	float life, maxlife;
	float size0, size1;
	float r, g, b, a;
	float drag, grav;
	int flags;
} Particle;

static Particle parts[MAXP];
static int n_parts = 0;
static int last_px = 0, last_py = 0;

static Particle *NewParticle()
{
	if (n_parts >= MAXP) {
		/* recycle a random old one rather than dropping the effect */
		return &parts[rnd() % MAXP];
	}
	memset(&parts[n_parts], 0, sizeof(Particle));
	return &parts[n_parts++];
}

static void Spawn(float x, float y, float vx, float vy, float life, float s0, float s1,
	float r, float g, float b, float a, float drag, float grav, int flags)
{
	Particle *p = NewParticle();
	p->x = x; p->y = y; p->vx = vx; p->vy = vy;
	p->life = p->maxlife = life;
	p->size0 = s0; p->size1 = s1;
	p->r = r; p->g = g; p->b = b; p->a = a;
	p->drag = drag; p->grav = grav;
	p->flags = flags;
}

static void Burst(float x, float y, int n, float spd0, float spd1, float life0, float life1,
	float s0, float s1, float r, float g, float b, float a, float drag)
{
	int i;
	float ang, spd;
	for (i = 0; i < n; i++) {
		ang = frand() * 6.2831853f;
		spd = frange(spd0, spd1);
		Spawn(x, y, cosf(ang) * spd, sinf(ang) * spd, frange(life0, life1),
			s0 * frange(0.7f, 1.3f), s1, r, g, b, a, drag, 0, 0);
	}
}

static void PalCol(int idx, float *r, float *g, float *b)
{
	GFX_PalRGB(idx, r, g, b);
}

/* ------------------------------------------------------------------ */
/* camera effects                                                       */
/* ------------------------------------------------------------------ */

static float trauma = 0;
static float hurt = 0;
static float flash = 0;
static float flash_rgb[3] = { 1, 1, 1 };

typedef struct { float x, y, r, maxr, speed, strength, width; int on; } Wave;
#define MAXWAVES 6
static Wave waves[MAXWAVES];

typedef struct { float x, y, radius, r, g, b; int life, maxlife; } FlashLight;
#define MAXFLASH 12
static FlashLight flashes[MAXFLASH];

void FX_Shake(float amount)
{
	if (!gfx_cfg.effects) return;
	trauma += amount;
	if (trauma > 1.0f) trauma = 1.0f;
}

void FX_Shockwave(float x, float y, float max_r, float speed, float strength)
{
	int i, best = 0;
	for (i = 0; i < MAXWAVES; i++) {
		if (!waves[i].on) { best = i; break; }
		if (waves[i].r / waves[i].maxr > waves[best].r / waves[best].maxr) best = i;
	}
	waves[best].on = 1;
	waves[best].x = x;
	waves[best].y = y;
	waves[best].r = 0;
	waves[best].maxr = max_r;
	waves[best].speed = speed;
	waves[best].strength = strength;
	waves[best].width = 10.0f + max_r * 0.06f;
}

void FX_FlashLight(float x, float y, float radius, float r, float g, float b, int life)
{
	int i, best = 0;
	for (i = 0; i < MAXFLASH; i++) {
		if (flashes[i].life <= 0) { best = i; break; }
		if (flashes[i].life < flashes[best].life) best = i;
	}
	flashes[best].x = x;
	flashes[best].y = y;
	flashes[best].radius = radius;
	flashes[best].r = r;
	flashes[best].g = g;
	flashes[best].b = b;
	flashes[best].life = flashes[best].maxlife = life;
}

/* ------------------------------------------------------------------ */
/* event effects                                                        */
/* ------------------------------------------------------------------ */

void FX_EnemyDeath(int x, int y, int size, int final_death)
{
	float r, g, b;
	if (size < 8) size = 8;
	PalCol(255, &r, &g, &b);
	if (final_death) {
		Burst(x, y, 26 + size, 1.5f, 3.0f + size * 0.08f, 14, 30, 3.0f, 0.5f, r, g, b, 0.9f, 0.90f);
		PalCol(180, &r, &g, &b);
		Burst(x, y, 14, 0.5f, 1.5f, 20, 40, 5.0f, 1.0f, r, g, b, 0.35f, 0.94f);
		FX_Shockwave(x, y, 30.0f + size * 1.5f, 3.5f, 3.0f);
		FX_FlashLight(x, y, 90.0f + size * 2.0f, 1.2f, 1.1f, 1.0f, 10);
		FX_Shake(0.10f + size * 0.002f);
	} else {
		Burst(x, y, 12 + size / 3, 1.0f, 3.5f, 8, 16, 2.5f, 0.5f, r, g, b, 0.8f, 0.88f);
		FX_FlashLight(x, y, 60.0f + size, 0.8f, 0.8f, 0.9f, 6);
	}
}

void FX_BulletPop(float x, float y, int type)
{
	float r, g, b;
	int n = (type == 1 || type == 4) ? 10 : 5;
	PalCol(230, &r, &g, &b);
	Burst(x, y, n, 0.6f, 2.2f, 6, 14, 2.0f, 0.3f, r, g, b, 0.8f, 0.86f);
}

void FX_Sparkle(int x, int y, int n)
{
	int i;
	float r, g, b;
	PalCol(255, &r, &g, &b);
	for (i = 0; i < n; i++) {
		float ang = frand() * 6.2831853f, d = frange(4, 22);
		Spawn(x + cosf(ang) * d, y + sinf(ang) * d, frange(-0.4f, 0.4f), frange(-1.8f, -0.4f),
			frange(20, 45), frange(2.0f, 3.5f), 0.2f, r, g, b, 0.9f, 0.96f, -0.01f, 0);
	}
	FX_FlashLight(x, y, 120, 0.9f, 0.9f, 0.8f, 14);
}

void FX_BossHit(int x, int y)
{
	float r, g, b;
	PalCol(255, &r, &g, &b);
	Burst(x, y, 30, 2.0f, 5.0f, 10, 25, 3.0f, 0.5f, r, g, b, 0.9f, 0.90f);
	FX_Shockwave(x, y, 80, 6, 4);
	FX_Shake(0.3f);
}

static void PlayerHurt()
{
	float px = player_x + PLAYERW / 2, py = player_y + PLAYERH / 2;
	if (!gfx_cfg.effects) return;
	hurt = 1.0f;
	FX_Shake(0.45f);
	Burst(px, py, 30, 1.0f, 4.0f, 10, 24, 3.0f, 0.5f, 1.0f, 0.35f, 0.3f, 0.9f, 0.88f);
	FX_FlashLight(px, py, 160, 1.4f, 0.25f, 0.2f, 12);
}

static void CircuitRelease()
{
	float r, g, b;
	int i, n;
	float x = release_x + PLAYERW / 2, y = release_y + PLAYERH / 2;
	float range = release_range > 20 ? release_range : 20;
	float str = (float)release_str / (circuit_size > 0 ? circuit_size : 1000);
	if (str > 1) str = 1;

	FX_Shockwave(x, y, range * 1.25f, range * 1.25f / 12.0f, 3.0f + 7.0f * str);
	FX_Shake(0.12f + 0.45f * str);
	FX_FlashLight(x, y, range * 1.8f + 80, 1.6f + 1.4f * str, 1.8f + 1.4f * str, 2.2f + 1.0f * str, 14);
	flash = 0.12f + 0.25f * str;
	flash_rgb[0] = 0.75f; flash_rgb[1] = 0.9f; flash_rgb[2] = 1.0f;

	n = 40 + (int)(80 * str);
	PalCol(255, &r, &g, &b);
	for (i = 0; i < n; i++) {
		float ang = (float)i / n * 6.2831853f + frand() * 0.1f;
		float spd = range * 1.2f / 12.0f * frange(0.85f, 1.1f);
		Spawn(x, y, cosf(ang) * spd, sinf(ang) * spd, frange(10, 14), frange(2.5f, 4.0f), 1.0f,
			0.55f + 0.45f * r, 0.75f + 0.25f * g, 1.0f, 0.9f, 0.97f, 0, 0);
	}
}

/* ------------------------------------------------------------------ */
/* checkpoint teleport: dissolve -> swirl -> smear -> reassemble        */
/* ------------------------------------------------------------------ */

#define TP_D 32     /* dissolve + swirl at the origin   */
#define TP_S 12     /* smear to the destination         */
#define TP_R 18     /* reassemble at the destination    */
#define TP_TOTAL (TP_D + TP_S + TP_R)

typedef struct {
	float hx, hy;          /* pixel position inside the 16x24 sprite */
	float r, g, b;
	float a0, rad, lift;   /* swirl orbit */
	float delay, stag, wob, delay2;
} TPix;

static TPix tpix[16 * 24];
static int n_tpix = 0;
static int tp_active = 0, tp_t = 0;
static float tp_ox, tp_oy, tp_dx, tp_dy;   /* sprite top-left, origin / dest */

static float Smooth(float x)
{
	if (x <= 0) return 0;
	if (x >= 1) return 1;
	return x * x * (3 - 2 * x);
}

static float Clamp01(float x)
{
	return x < 0 ? 0 : (x > 1 ? 1 : x);
}

int FX_TeleportActive()
{
	return tp_active;
}

int FX_TeleportBegin(int dest_x, int dest_y)
{
	Uint8 pix[16 * 24];
	int x, y;
	if (!gfx_cfg.effects || tp_active) return 0;

	GetPlayerSpritePixels(pix);
	n_tpix = 0;
	for (y = 0; y < 24; y++) {
		for (x = 0; x < 16; x++) {
			TPix *t;
			Uint8 v = pix[y * 16 + x];
			if (v == 0) continue;
			t = &tpix[n_tpix++];
			t->hx = x + 0.5f;
			t->hy = y + 0.5f;
			GFX_PalRGB(v, &t->r, &t->g, &t->b);
			/* luminous: lift towards white, then push past 1 for the bloom */
			t->r = (t->r * 0.6f + 0.4f) * 1.5f;
			t->g = (t->g * 0.6f + 0.4f) * 1.5f;
			t->b = (t->b * 0.6f + 0.45f) * 1.6f;
			t->a0 = atan2f(y - 12.0f, x - 8.0f) + frange(-0.4f, 0.4f);
			t->rad = frange(9, 30);
			t->lift = frange(4, 16);
			t->delay = y / 24.0f * 10.0f + frange(0, 3);      /* peel off top to bottom */
			t->stag = frange(0, 0.4f);
			t->wob = frange(-14, 14);
			t->delay2 = (23 - y) / 24.0f * 0.35f + frange(0, 0.1f);  /* rebuild bottom up */
		}
	}
	if (n_tpix == 0) return 0;

	tp_ox = player_x;
	tp_oy = player_y;
	tp_dx = dest_x;
	tp_dy = dest_y;
	tp_t = 0;
	tp_active = 1;
	SND_Pos("dat/a/teleport.wav", 110, 0);
	FX_FlashLight(tp_ox + 8, tp_oy + 12, 110, 0.6f, 0.8f, 1.2f, 10);
	return 1;
}

/* where pixel i is at time t (world coordinates) */
static void TeleportPos(TPix *p, float t, float *x, float *y)
{
	float cx = tp_ox + 8, cy = tp_oy + 12;
	float ex = tp_dx + 8, ey = tp_dy + 12;

	if (t < TP_D) {
		float tt = t - p->delay;
		float e = Smooth(tt / 7.0f);
		float gather = Smooth((t - (TP_D - 9)) / 9.0f);
		float ang, r, sx, sy;
		if (tt < 0) tt = 0;
		ang = p->a0 + tt * 0.16f + tt * tt * 0.007f;
		r = p->rad * (1 - gather) + 3.0f * gather;
		sx = cx + cosf(ang) * r;
		sy = cy + sinf(ang) * r * 0.55f - p->lift * e * (1 - gather);
		*x = tp_ox + p->hx + (sx - tp_ox - p->hx) * e;
		*y = tp_oy + p->hy + (sy - tp_oy - p->hy) * e;
	} else if (t < TP_D + TP_S) {
		float k = (t - TP_D) / TP_S;
		float pp = Smooth(Clamp01(k * 1.4f - p->stag));
		float dx = ex - cx, dy = ey - cy;
		float len = sqrtf(dx * dx + dy * dy) + 0.001f;
		float px = -dy / len, py = dx / len;
		float w = sinf(pp * 3.14159f) * p->wob;
		float j = 3.0f * (1 - sinf(pp * 3.14159f));
		*x = cx + dx * pp + px * w + cosf(p->a0 + t * 0.5f) * j;
		*y = cy + dy * pp + py * w + sinf(p->a0 + t * 0.5f) * j * 0.55f;
	} else {
		float k = (t - TP_D - TP_S) / TP_R;
		float u = Smooth(Clamp01(k * 1.45f - p->delay2));
		float ang = p->a0 + t * 0.35f;
		float r = 3.0f + 13.0f * sinf(u * 3.14159f);
		float sx = ex + cosf(ang) * r, sy = ey + sinf(ang) * r * 0.55f;
		float hx = tp_dx + p->hx, hy = tp_dy + p->hy;
		*x = sx + (hx - sx) * u * u;
		*y = sy + (hy - sy) * u * u;
	}
}

int FX_TeleportCamera(int *cx, int *cy)
{
	float k;
	if (!tp_active || tp_t >= TP_D + TP_S) return 0;
	k = tp_t < TP_D ? 0 : Smooth((float)(tp_t - TP_D) / TP_S);
	*cx = (int)(tp_ox + 8 + (tp_dx - tp_ox) * k);
	*cy = (int)(tp_oy + 12 + (tp_dy - tp_oy) * k);
	return 1;
}

/* the swarm's centre, for the player light */
static void TeleportFocus(float *x, float *y)
{
	int cx, cy;
	if (FX_TeleportCamera(&cx, &cy)) { *x = cx; *y = cy; }
	else { *x = tp_dx + 8; *y = tp_dy + 12; }
}

static void TeleportUpdate()
{
	int i;
	if (!tp_active) return;
	tp_t++;

	/* swirl sparkles and smear trail */
	for (i = 0; i < n_tpix; i++) {
		TPix *p = &tpix[i];
		float x, y;
		if (tp_t < TP_D) {
			if (tp_t > p->delay && (rnd() % 40) == 0) {
				TeleportPos(p, (float)tp_t, &x, &y);
				Spawn(x, y, frange(-0.3f, 0.3f), frange(-0.8f, -0.2f), frange(8, 16), 2.0f, 0.3f,
					p->r * 0.7f, p->g * 0.7f, p->b * 0.7f, 0.6f, 0.95f, 0, 0);
			}
		} else if (tp_t < TP_D + TP_S) {
			if ((i % 2) == (tp_t % 2)) {
				TeleportPos(p, (float)tp_t, &x, &y);
				Spawn(x, y, 0, 0, frange(6, 11), 3.0f, 0.5f, p->r * 0.6f, p->g * 0.6f, p->b * 0.7f, 0.55f, 1.0f, 0, 0);
			}
		}
	}

	if (tp_t == TP_D) {
		FX_FlashLight(tp_ox + 8, tp_oy + 12, 140, 0.8f, 1.0f, 1.4f, 8);
		FX_Shockwave(tp_ox + 8, tp_oy + 12, 50, 5, 3);
	}

	if (tp_t == TP_D + TP_S) {
		/* arrival: the player really moves now */
		player_x = (int)tp_dx;
		player_y = (int)tp_dy;
		c_scroll_x = player_x;
		c_scroll_y = player_y;
		scroll_home = 0;
		last_px = player_x;
		last_py = player_y;
	}

	if (tp_t >= TP_TOTAL) {
		float r, g, b;
		float x = tp_dx + 8, y = tp_dy + 12;
		tp_active = 0;
		GFX_PalRGB(255, &r, &g, &b);
		Burst(x, y, 30, 1.0f, 3.0f, 10, 22, 2.5f, 0.4f, r * 0.6f + 0.4f, g * 0.6f + 0.4f, 1.0f, 0.9f, 0.9f);
		FX_Shockwave(x, y, 60, 5, 3.5f);
		FX_FlashLight(x, y, 170, 1.0f, 1.2f, 1.6f, 12);
		FX_Shake(0.12f);
		SND_Pos("dat/a/crystal.wav", 60, 0);
	}
}

static void TeleportSubmit()
{
	int i;
	float t = (float)tp_t;
	if (!tp_active) return;
	for (i = 0; i < n_tpix; i++) {
		TPix *p = &tpix[i];
		float x, y, s, a = 1.0f, fl;
		TeleportPos(p, t, &x, &y);
		fl = 0.85f + 0.15f * sinf(t * 0.9f + i * 1.7f);
		if (t < TP_D) {
			float e = Smooth((t - p->delay) / 7.0f);
			float gather = Smooth((t - (TP_D - 9)) / 9.0f);
			s = 1.6f + 1.2f * e - 0.8f * gather;
			fl *= 1.0f - 0.7f * gather;   /* hundreds of pixels stack up: keep it a glow, not a blob */
		} else if (t < TP_D + TP_S) {
			s = 2.4f;
			fl *= 0.75f;
		} else {
			float k = (t - TP_D - TP_S) / TP_R;
			float u = Clamp01(k * 1.45f - p->delay2);
			s = 2.6f - 1.0f * u;
			fl *= 0.4f + 0.6f * Smooth(u * 2.0f);   /* stacked at arrival: dim until they spread */
			if (tp_t >= TP_TOTAL - 3) a = (TP_TOTAL - t) / 3.0f;
		}
		GFX_PushParticle(x, y, s, p->r * fl, p->g * fl, p->b * fl, a);
	}
}

/* ------------------------------------------------------------------ */
/* per-tick update                                                      */
/* ------------------------------------------------------------------ */

static int last_dying = 0, last_release = 0, last_room = -1, last_gems = 0;
static int last_shield = 0;
static float step_acc = 0;
static float room_ramp = 1.0f;
static int tick = 0;

void FX_Reset()
{
	n_parts = 0;
	trauma = hurt = flash = 0;
	memset(waves, 0, sizeof(waves));
	memset(flashes, 0, sizeof(flashes));
	last_dying = player_dying;
	last_release = circuit_release;
	last_room = -1;
	last_gems = player_gems;
	last_shield = shield_hp;
	last_px = player_x;
	last_py = player_y;
	room_ramp = 1.0f;
	tp_active = 0;
}

static void UpdateParticles()
{
	int i;
	float px = player_x + PLAYERW / 2, py = player_y + PLAYERH / 2;
	for (i = 0; i < n_parts; i++) {
		Particle *p = &parts[i];
		p->life -= 1.0f;
		if (p->life <= 0) {
			parts[i] = parts[--n_parts];
			i--;
			continue;
		}
		if (p->flags & PF_HOMING) {
			float dx = px - p->x, dy = py - p->y;
			float d = sqrtf(dx * dx + dy * dy) + 0.001f;
			float k = 1.0f / (p->life + 1.0f);
			p->vx += (dx / d * 0.9f - p->vx) * 0.15f + dx * k * 0.1f;
			p->vy += (dy / d * 0.9f - p->vy) * 0.15f + dy * k * 0.1f;
			if (d < 10) p->life = 0;
		}
		p->vx *= p->drag;
		p->vy = p->vy * p->drag + p->grav;
		p->x += p->vx;
		p->y += p->vy;
	}
}

static int FloorDiv(int a, int b);
static int TileVisible(int tx, int ty);

/* theme weather: embers, snow, spores, sparks, ash, glowing motes */
static void Weather(const Theme *th)
{
	int i, n = 0;
	for (i = 0; i < n_parts; i++) if (parts[i].flags & PF_WEATHER) n++;
	int tries = 0;
	while (n < th->n_motes && tries++ < th->n_motes * 4) {
		float x = scroll_x + frand() * WORLD_W;
		float y = scroll_y + 30 + frand() * (WORLD_H - 30);
		if (th->weather == WX_SNOW) y -= 60;
		else if (th->weather == WX_ASH) y -= 40;
		else if (th->weather == WX_EMBERS) y += 40;
		{
			/* only over explored floor */
			int tx = FloorDiv((int)x, 32), ty = FloorDiv((int)y, 32);
			unsigned char t = Get(tx, ty);
			if (!TileVisible(tx, ty) || (TileData[t].Is_Solid && !TileData[t].Is_Passage)) continue;
		}
		switch (th->weather) {
		case WX_MOTES:
			Spawn(x, y, frange(-0.12f, 0.12f), frange(-0.2f, 0.05f), frange(140, 300), frange(1.8f, 3.0f), frange(1.4f, 2.2f),
				th->mote_col[0], th->mote_col[1], th->mote_col[2], 0.55f, 0.996f, 0, PF_MOTE | PF_WEATHER | PF_FLICKER);
			break;
		case WX_EMBERS:
			Spawn(x, y, frange(-0.3f, 0.3f), frange(-0.9f, -0.3f), frange(60, 150), frange(1.6f, 2.8f), 0.6f,
				1.0f, frange(0.35f, 0.6f), 0.1f, 0.85f, 0.995f, -0.004f, PF_WEATHER | PF_FLICKER);
			break;
		case WX_SNOW:
			Spawn(x, y, frange(-0.4f, 0.1f), frange(0.35f, 0.8f), frange(120, 260), frange(1.6f, 3.0f), frange(1.4f, 2.6f),
				0.85f, 0.92f, 1.0f, 0.5f, 1.0f, 0, PF_WEATHER);
			break;
		case WX_SPORES:
			Spawn(x, y, frange(-0.15f, 0.15f), frange(-0.15f, 0.1f), frange(160, 320), frange(2.0f, 3.4f), frange(1.6f, 2.6f),
				0.3f, 1.0f, frange(0.6f, 0.9f), 0.6f, 0.997f, 0, PF_MOTE | PF_WEATHER | PF_FLICKER);
			break;
		case WX_SPARKS: {
			float a = frand() * 6.2831853f, sp = frange(0.6f, 1.6f);
			Spawn(x, y, cosf(a) * sp, sinf(a) * sp, frange(20, 50), frange(1.4f, 2.2f), 0.4f,
				0.4f, 0.85f, 1.0f, 0.8f, 0.97f, 0, PF_MOTE | PF_WEATHER);
			break;
		}
		case WX_ASH:
			Spawn(x, y, frange(-0.2f, 0.2f), frange(0.15f, 0.4f), frange(150, 300), frange(1.4f, 2.4f), 1.4f,
				0.8f, 0.8f, 0.8f, 0.3f, 1.0f, 0, PF_WEATHER);
			break;
		default:
			return;
		}
		n++;
	}
	/* drift: snow sways, spores and motes meander; gone over unexplored space */
	for (i = 0; i < n_parts; i++) {
		Particle *p = &parts[i];
		if (!(p->flags & PF_WEATHER)) continue;
		if ((tick + i) % 4 == 0) {
			int tx = FloorDiv((int)p->x, 32), ty = FloorDiv((int)p->y, 32);
			if (!TileVisible(tx, ty) && p->life > 8) p->life = 8;
		}
		if (th->weather == WX_SNOW || th->weather == WX_ASH) p->vx += sinf((p->y + i * 13) * 0.03f) * 0.01f;
		else if (th->weather != WX_SPARKS && th->weather != WX_EMBERS) {
			p->vx += sinf((p->y + i * 37) * 0.02f + tick * 0.01f) * 0.004f;
			p->vy += cosf((p->x + i * 17) * 0.02f) * 0.004f;
		} else if (th->weather == WX_EMBERS) p->vx += sinf(tick * 0.05f + i) * 0.02f;
	}
}

static void AmbientMotes()
{
	int i, motes = 0;
	const Theme *th = Theme_Current();
	if (!gfx_cfg.enhanced) return;
	if (th->weather != WX_DUST) { Weather(th); return; }
	for (i = 0; i < n_parts; i++) if (parts[i].flags & PF_MOTE) motes++;
	while (motes < 46) {
		float x = scroll_x + frand() * WORLD_W;
		float y = scroll_y + 30 + frand() * (WORLD_H - 45);
		Spawn(x, y, frange(-0.15f, 0.15f), frange(-0.25f, 0.05f), frange(90, 220),
			frange(1.2f, 2.4f), frange(1.0f, 2.0f), 1.0f, 0.95f, 0.85f, 0.25f, 0.995f, 0, PF_MOTE);
		motes++;
	}
}

void FX_Update()
{
	int i;
	float px = player_x + PLAYERW / 2, py = player_y + PLAYERH / 2;
	tick++;
	MDL_Tick();
	ANIM_Tick();

	if (player_room != last_room) {
		if (last_room != -1) room_ramp = 0.35f;
		last_room = player_room;
	}
	room_ramp += (1.0f - room_ramp) * 0.12f;

	if (player_dying > 0 && last_dying == 0) PlayerHurt();
	last_dying = player_dying;

	if (circuit_release > 0 && last_release == 0 && gfx_cfg.effects) CircuitRelease();
	last_release = circuit_release;

	if (player_gems > last_gems && gfx_cfg.effects) {
		float r, g, b;
		int n = player_gems - last_gems;
		if (n > 12) n = 12;
		PalCol(240, &r, &g, &b);
		{
			float gr, gg, gb;
			if (GFX_GemColour(&gr, &gg, &gb)) { r = gr; g = gg; b = gb; }
		}
		for (i = 0; i < n + 2; i++) {
			float ang = frand() * 6.2831853f;
			Spawn(px + cosf(ang) * 6, py + sinf(ang) * 6, cosf(ang) * frange(0.5f, 1.5f),
				sinf(ang) * frange(0.5f, 1.5f) - 1.0f, frange(12, 22), 2.5f, 0.3f, r, g, b, 0.9f, 0.9f, -0.02f, 0);
		}
	}
	last_gems = player_gems;

	if (shield_hp < last_shield && gfx_cfg.effects) {
		float r, g, b;
		PalCol(255, &r, &g, &b);
		for (i = 0; i < 10; i++) {
			float ang = frand() * 6.2831853f;
			Spawn(px + cosf(ang) * 30, py + sinf(ang) * 30, cosf(ang) * 1.5f, sinf(ang) * 1.5f,
				frange(6, 12), 2.5f, 0.3f, r, g, b, 0.9f, 0.85f, 0, 0);
		}
		FX_FlashLight(px, py, 90, 0.5f, 0.7f, 1.0f, 5);
	}
	last_shield = shield_hp;

	/* footstep dust */
	if (gfx_cfg.effects && !map_enabled) {
		int dx = player_x - last_px, dy = player_y - last_py;
		if (abs(dx) + abs(dy) < 40) {
			step_acc += sqrtf((float)(dx * dx + dy * dy));
			if (step_acc > 22) {
				float r, g, b;
				step_acc = 0;
				PalCol(170, &r, &g, &b);
				for (i = 0; i < 3; i++) {
					Spawn(px + frange(-4, 4), player_y + PLAYERH - 2, frange(-0.3f, 0.3f) - dx * 0.04f,
						frange(-0.5f, -0.1f), frange(10, 18), 2.5f, 4.5f, r, g, b, 0.18f, 0.92f, 0, 0);
				}
			}
		}
	}
	last_px = player_x;
	last_py = player_y;

	/* psi circuit: motes drawn in from the edge of its range */
	if (magic_circuit > 0 && gfx_cfg.effects && circuit_range > 0) {
		float frac = (float)magic_circuit / (circuit_size > 0 ? circuit_size : 1000);
		int n = 1 + (int)(frac * 4);
		for (i = 0; i < n; i++) {
			float ang = frand() * 6.2831853f;
			float d = circuit_range * frange(0.8f, 1.05f);
			Spawn(px + cosf(ang) * d, py + sinf(ang) * d, -sinf(ang) * 1.5f, cosf(ang) * 1.5f,
				frange(18, 30), frange(1.8f, 3.0f), 0.8f, 0.55f, 0.8f, 1.0f, 0.55f + frac * 0.4f, 1.0f, 0, PF_HOMING);
		}
	}

	TeleportUpdate();
	UpdateParticles();
	AmbientMotes();

	trauma -= 0.045f;
	if (trauma < 0) trauma = 0;
	hurt *= 0.88f;
	if (hurt < 0.01f) hurt = 0;
	flash *= 0.72f;
	if (flash < 0.005f) flash = 0;

	for (i = 0; i < MAXWAVES; i++) {
		if (!waves[i].on) continue;
		waves[i].r += waves[i].speed;
		if (waves[i].r >= waves[i].maxr) waves[i].on = 0;
	}
	for (i = 0; i < MAXFLASH; i++) {
		if (flashes[i].life > 0) flashes[i].life--;
	}
}

/* ------------------------------------------------------------------ */
/* submission to the renderer                                           */
/* ------------------------------------------------------------------ */

#define GRID_PAD 6

static int FloorDiv(int a, int b)
{
	return (a >= 0) ? a / b : -((-a + b - 1) / b);
}

static int TileVisible(int tx, int ty)
{
	int r = GetRoom(tx, ty);
	if (r < 0) return 0;
	return rooms[r].visited || r == player_room;
}

static void SubmitParticles()
{
	int i;
	float px = player_x + PLAYERW / 2, py = player_y + PLAYERH / 2;
	GFX_BeginParticles(0);
	for (i = 0; i < n_parts; i++) {
		Particle *p = &parts[i];
		float t, a, s;
		if (p->flags & PF_SCREEN) continue;
		t = p->life / p->maxlife;
		s = p->size1 + (p->size0 - p->size1) * t;
		a = p->a * (t < 0.3f ? t / 0.3f : 1.0f);
		if (p->flags & PF_FLICKER) a *= 0.7f + 0.3f * sinf(tick * 0.2f + i * 1.7f);
		if (p->flags & PF_WEATHER) {
			float fade = (1.0f - t) * 5.0f;
			if (fade < 1) a *= fade;
		} else if (p->flags & PF_MOTE) {
			float dx = p->x - px, dy = p->y - py;
			float att = 1.0f - (dx * dx + dy * dy) / (300.0f * 300.0f);
			float fade = (1.0f - t) * 6.0f;
			if (att <= 0) continue;
			if (fade > 1) fade = 1;
			a *= att * att * fade;
		}
		GFX_PushParticle(p->x, p->y, s, p->r, p->g, p->b, a);
	}
	TeleportSubmit();
}

/* monsters drawn this frame (for aura lights) */
#define MAX_NOTED 64
static float noted[MAX_NOTED * 4];
static int n_noted = 0;

void FX_NoteEnemy(int x, int y, int size, int type)
{
	if (n_noted >= MAX_NOTED) return;
	noted[n_noted * 4 + 0] = (float)x;
	noted[n_noted * 4 + 1] = (float)y;
	noted[n_noted * 4 + 2] = (float)size;
	noted[n_noted * 4 + 3] = (float)type;
	n_noted++;
}

void FX_SubmitWorld()
{
	static unsigned char grid[128 * 64], tiles[128 * 64], flags[128 * 64], hgts[128 * 64];
	const Theme *th = Theme_Current();
	int tx0, ty0, gw, gh, x, y, i, n;
	float px = player_x + PLAYERW / 2, py = player_y + PLAYERH / 2;
	float r, g, b;
	float bullets[64 * 3];

	if (tp_active) TeleportFocus(&px, &py);

	/* camera effects */
	if (gfx_cfg.effects && !game_paused) {
		float s = trauma * trauma * 11.0f;
		GFX_SetShake(frange(-s, s), frange(-s, s));
	} else if (!game_paused) {
		GFX_SetShake(0, 0);
	}
	{
		float wd[MAXWAVES * 5];
		n = 0;
		for (i = 0; i < MAXWAVES; i++) {
			float k;
			if (!waves[i].on) continue;
			k = 1.0f - waves[i].r / waves[i].maxr;
			wd[n*5+0] = waves[i].x;
			wd[n*5+1] = waves[i].y;
			wd[n*5+2] = waves[i].r;
			wd[n*5+3] = waves[i].strength * k * k;
			wd[n*5+4] = waves[i].width;
			n++;
		}
		GFX_SetShockwaves(n, wd);
	}
	GFX_SetHurt(hurt);
	GFX_SetFlash(flash_rgb[0], flash_rgb[1], flash_rgb[2], flash);

	GFX_SetWorldView(scroll_x, scroll_y, 1, map_enabled ? 0.55f : 0.0f);

	SubmitParticles();

	if (!gfx_cfg.enhanced) { n_noted = 0; return; }

	/* occlusion grid around the view (+ tiles and heights for the 3D walls) */
	tx0 = FloorDiv(scroll_x, 32) - GRID_PAD;
	ty0 = FloorDiv(scroll_y, 32) - GRID_PAD;
	gw = WORLD_W / 32 + 2 + GRID_PAD * 2;
	gh = WORLD_H / 32 + 2 + GRID_PAD * 2;
	if (gw > 128) gw = 128;
	if (gh > 64) gh = 64;
	for (y = 0; y < gh; y++) {
		for (x = 0; x < gw; x++) {
			int tx = tx0 + x, ty = ty0 + y;
			unsigned char t = Get(tx, ty);
			int block, vis = TileVisible(tx, ty);
			if (!vis) block = 1;
			else block = TileData[t].Is_Solid && !TileData[t].Is_Passage;
			/* 255 = wall, 200 = unexplored (both block light; shaders tell them apart) */
			grid[y * gw + x] = block ? (vis ? 255 : 200) : 0;
			tiles[y * gw + x] = vis ? t : 17;
			flags[y * gw + x] = (vis ? 0 : 2) | (GetRoom(tx, ty) != player_room ? 1 : 0);
			if (!vis) hgts[y * gw + x] = 30;
			else if (!block) hgts[y * gw + x] = 0;
			else hgts[y * gw + x] = (t >= 34 && t <= 37) ? 14 : 30;
		}
	}
	GFX_SetWallGrid(tx0, ty0, gw, gh, grid);
	GFX_SetTileGrid(tiles, flags, hgts);

	/* lights */
	GFX_ClearLights();
	{
		float flick = 0.96f + 0.04f * sinf(tick * 0.37f) * sinf(tick * 0.13f + 1.0f);
		float k = th->player_k * room_ramp * flick;
		GFX_AddLightZ(px, py - 4, 24, th->player_r + 60.0f * room_ramp * (th->player_r / 340.0f),
			th->player_col[0] * k, th->player_col[1] * k, th->player_col[2] * k, 7);
	}
	GFX_SetShadowCaster(px, py - 38);

	if (magic_circuit > 0 && circuit_range > 0) {
		float frac = (float)magic_circuit / (circuit_size > 0 ? circuit_size : 1000);
		float fl = 0.75f + 0.25f * frand();
		float k = (0.25f + 0.9f * frac) * fl * th->circuit_k;
		GFX_AddLightZ(px, py, 18, 60.0f + circuit_range * 1.35f, 0.45f * k, 0.7f * k, 1.0f * k, 4);
	}
	if (circuit_release > 0) {
		float k = (1.0f - circuit_release / 26.0f) * th->release_k;
		float rr = circuit_release * release_range / 20.0f;
		GFX_AddLightZ(release_x + PLAYERW / 2, release_y + PLAYERH / 2, 22, rr * 1.4f + 90,
			1.3f * k, 1.5f * k, 1.9f * k, 8);
	}
	for (i = 0; i < MAXFLASH; i++) {
		float k;
		if (flashes[i].life <= 0) continue;
		k = (float)flashes[i].life / flashes[i].maxlife * th->release_k;
		GFX_AddLight(flashes[i].x, flashes[i].y, flashes[i].radius,
			flashes[i].r * k, flashes[i].g * k, flashes[i].b * k, flashes[i].radius > 100 ? 6 : 0);
	}
	if (boss_fight_mode != 0 && player_room == current_boss_room) {
		PalCol(255, &r, &g, &b);
		GFX_AddLightZ(boss_x, boss_y, 26, 240, r * 0.8f, g * 0.8f, b * 0.8f, 10);
	}

	/* bullets glow (no shadows: there can be a lot of them) */
	n = FX_CollectBullets(bullets, 64);
	PalCol(235, &r, &g, &b);
	for (i = 0; i < n; i++) {
		float rad = 46;
		int type = (int)bullets[i*3+2];
		float k = 0.55f * th->bullet_k;
		if (type == 1 || type == 4) rad = 70;
		if (type == 2) rad = 40;
		GFX_AddLightZ(bullets[i*3], bullets[i*3+1], 12, rad * th->bullet_r, r * k, g * k, b * k, 0);
	}

	/* monster auras */
	if (th->aura_k > 0) {
		for (i = 0; i < n_noted; i++) {
			float k = th->aura_k * (0.85f + 0.15f * sinf(tick * 0.09f + i * 2.3f));
			float rad = th->aura_r * (noted[i * 4 + 2] / 32.0f) * 0.6f + th->aura_r * 0.4f;
			GFX_AddLightZ(noted[i * 4], noted[i * 4 + 1], 12, rad,
				th->aura_col[0] * k, th->aura_col[1] * k, th->aura_col[2] * k, 0);
		}
	}

	/* glowing special tiles: checkpoints, chests, upgrade pads, ... (and
	   their 3D props); dim lamps along the walls in some themes */
	{
		int models = GFX_Model3D(M3D_OBJECTS);
		int wall_lights = 0;
		for (y = 1; y < gh - 1; y++) {
			for (x = 1; x < gw - 1; x++) {
				int tx = tx0 + x, ty = ty0 + y;
				unsigned char t = tiles[y * gw + x];
				float rad = 0, k = 0;
				int onscreen = tx * 32 + 32 > scroll_x - 48 && tx * 32 < scroll_x + WORLD_W + 48 &&
					ty * 32 + 32 > scroll_y - 48 && ty * 32 < scroll_y + WORLD_H + 64;
				if (flags[y * gw + x] & 2) continue;
				if (models && onscreen) MDL_Prop(t, tx, ty, flags[y * gw + x] & 1);
				if (y < 2 || x < 2 || y >= gh - 2 || x >= gw - 2) continue;
				switch (t) {
					case 25: rad = 150; k = 0.9f; break;          /* checkpoint */
					case 26: rad = 90;  k = 0.45f; break;         /* chest */
					case 28: case 29: case 30: rad = 110; k = 0.6f; break;  /* upgrades */
					case 31: rad = 120; k = 0.7f; break;          /* save */
					case 32: rad = 120; k = 0.6f; break;          /* crystal device */
					case 42: rad = 140; k = 0.8f; break;          /* artifact pedestal */
					case 53: rad = 120; k = 0.6f; break;          /* compass */
					default: break;
				}
				if (rad > 0) {
					float pulse = 0.8f + 0.2f * sinf(tick * 0.08f + tx * 1.7f + ty * 0.9f);
					PalCol(255, &r, &g, &b);
					k *= pulse * th->tile_k;
					/* in 3D the light floats above the tile's model, not inside it */
					GFX_AddLightZ(tx * 32 + 16, ty * 32 + 16, models ? 34 : 14, rad, r * k, g * k, b * k, 6);
				}
				/* wall lamps: on floor tiles next to a wall, picked by a hash
				   so they stay put; the light sits against the wall face */
				if (th->wall_k > 0 && hgts[y * gw + x] == 0 && wall_lights < 40 && onscreen) {
					static const int dx[4] = { 0, 0, -1, 1 }, dy[4] = { -1, 1, 0, 0 };
					int d;
					unsigned hsh = (unsigned)(tx * 73856093u) ^ (unsigned)(ty * 19349663u);
					hsh ^= hsh >> 13; hsh *= 0x5bd1e995u; hsh ^= hsh >> 15;
					if ((int)(hsh % (unsigned)th->wall_every) != 0) continue;
					for (d = 0; d < 4; d++) {
						int nx = x + dx[(d + hsh) % 4], ny = y + dy[(d + hsh) % 4];
						if (hgts[ny * gw + nx] >= 30 && !(flags[ny * gw + nx] & 2)) {
							float lx = tx * 32 + 16 + dx[(d + hsh) % 4] * 11.0f;
							float ly = ty * 32 + 16 + dy[(d + hsh) % 4] * 11.0f;
							float fl = 1.0f - th->wall_flicker * 0.25f * (1.0f + sinf(tick * 0.31f + hsh % 100) * sinf(tick * 0.17f + (hsh >> 8) % 50));
							float kk = th->wall_k * fl * room_ramp;
							GFX_AddLightZ(lx, ly, 20, th->wall_r, th->wall_col[0] * kk, th->wall_col[1] * kk, th->wall_col[2] * kk, 3);
							wall_lights++;
							break;
						}
					}
				}
			}
		}
	}

	n = FX_CollectGems(bullets, 32);
	PalCol(245, &r, &g, &b);
	{
		float gr, gg, gb;
		if (GFX_GemColour(&gr, &gg, &gb)) { r = gr * 1.3f; g = gg * 1.3f; b = gb * 1.3f; }
	}
	for (i = 0; i < n; i++) {
		float k = 0.35f * th->gem_k;
		GFX_AddLightZ(bullets[i*3], bullets[i*3+1], 6, 26, r * k, g * k, b * k, 0);
	}

	/* floating motes light up the dark */
	if (th->mote_k > 0) {
		int nm = 0;
		for (i = 0; i < n_parts && nm < 40; i++) {
			Particle *p = &parts[i];
			float t, a;
			if (!(p->flags & PF_WEATHER)) continue;
			if (p->x < scroll_x - 40 || p->y < scroll_y - 40 || p->x > scroll_x + WORLD_W + 40 || p->y > scroll_y + WORLD_H + 40) continue;
			{
				/* only motes floating over explored floor give light */
				int gx = FloorDiv((int)p->x, 32) - tx0, gy = FloorDiv((int)p->y, 32) - ty0;
				if (gx < 0 || gy < 0 || gx >= gw || gy >= gh) continue;
				if ((flags[gy * gw + gx] & 2) || hgts[gy * gw + gx] != 0) continue;
			}
			t = p->life / p->maxlife;
			a = (t < 0.3f ? t / 0.3f : 1.0f) * ((1.0f - t) * 5.0f < 1 ? (1.0f - t) * 5.0f : 1.0f);
			if (p->flags & PF_FLICKER) a *= 0.7f + 0.3f * sinf(tick * 0.2f + i * 1.7f);
			GFX_AddLightZ(p->x, p->y, 14, th->mote_r, p->r * th->mote_k * a, p->g * th->mote_k * a, p->b * th->mote_k * a, 0);
			nm++;
		}
	}

	GFX_SetAmbient(th->amb, th->amb_col[0], th->amb_col[1], th->amb_col[2]);
	n_noted = 0;
}

/* ------------------------------------------------------------------ */
/* title screen                                                         */
/* ------------------------------------------------------------------ */

void FX_TitleUpdate()
{
	int i;
	if (!gfx_cfg.effects) return;
	for (i = 0; i < 2; i++) {
		Spawn(frand() * 640, 490, frange(-0.3f, 0.3f), frange(-1.6f, -0.5f), frange(150, 320),
			frange(1.5f, 3.5f), 0.5f, 0.75f, 0.85f, 1.0f, frange(0.2f, 0.5f), 0.999f, -0.002f, PF_SCREEN);
	}
	for (i = 0; i < n_parts; i++) {
		Particle *p = &parts[i];
		if (!(p->flags & PF_SCREEN)) continue;
		p->vx += sinf((p->y + i * 37) * 0.02f) * 0.01f;
	}
	UpdateParticles();
}

void FX_SubmitTitle()
{
	int i;
	GFX_BeginParticles(1);
	for (i = 0; i < n_parts; i++) {
		Particle *p = &parts[i];
		float t, s, a;
		if (!(p->flags & PF_SCREEN)) continue;
		t = p->life / p->maxlife;
		s = p->size1 + (p->size0 - p->size1) * t;
		a = p->a * (t < 0.3f ? t / 0.3f : 1.0f) * (t > 0.9f ? (1.0f - t) * 10.0f : 1.0f);
		GFX_PushParticle(p->x, p->y, s, p->r, p->g, p->b, a);
	}
}
