//
//   anim.c
//
//   Extra sprite animation for enhanced graphics (2D, i.e. "3D models" off).
//
//   * Merit rides a psi disc (that is what the original "walk" frames show:
//     the figure and disc bob up and down). He now hovers all the time, not
//     only while moving, leans into the direction he travels, and his disc
//     glows.
//   * Monsters move the way their sprites and the lore suggest: shadow goo
//     squashes and hops, crawlers turn to face where they scuttle, comets
//     point along their path, gears and tri-arms spin, orbs and watchers
//     pulse and bob.
//
//   This file is part of Meritous and is distributed under the GNU GPL v3
//   (see gpl.txt).
//

#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <SDL.h>

#include "gfx.h"
#include "anim.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static int anim_tick = 0;

void ANIM_Tick()
{
	anim_tick++;
}

/* ------------------------------------------------------------------ */
/* per-creature motion tracking                                          */
/* ------------------------------------------------------------------ */

typedef struct {
	void *id;
	float x, y, vx, vy, heading, phase;
	int tick, used;
	float seed;
} Track;

#define N_TRACK 512
static Track tracks[N_TRACK];

static float AngDiff(float a, float b)
{
	float d = fmodf(a - b, 2 * (float)M_PI);
	if (d > M_PI) d -= 2 * (float)M_PI;
	if (d < -M_PI) d += 2 * (float)M_PI;
	return d;
}

static Track *TrackOf(void *id, float x, float y)
{
	unsigned h = (unsigned)(((size_t)id >> 4) * 2654435761u) % N_TRACK;
	int i, slot = h, oldest_t = 0x7fffffff;
	Track *t = NULL;
	for (i = 0; i < 16; i++) {
		Track *c = &tracks[(h + i) % N_TRACK];
		if (c->used && c->id == id) { t = c; break; }
		if (!c->used) { slot = (h + i) % N_TRACK; oldest_t = -1; break; }
		if (c->tick < oldest_t) { oldest_t = c->tick; slot = (h + i) % N_TRACK; }
	}
	if (!t || anim_tick - t->tick > 60) {
		if (!t) t = &tracks[slot];
		memset(t, 0, sizeof(*t));
		t->id = id; t->used = 1; t->x = x; t->y = y; t->tick = anim_tick;
		t->heading = (float)(((size_t)id >> 6) % 628) / 100.0f;
		t->seed = (float)(((size_t)id >> 5) % 997) / 997.0f * 100.0f;
		return t;
	}
	if (t->tick != anim_tick) {
		int dt = anim_tick - t->tick;
		float dx = (x - t->x) / dt, dy = (y - t->y) / dt;
		if (fabsf(dx) > 40 || fabsf(dy) > 40) dx = dy = 0;
		t->vx += (dx - t->vx) * 0.35f;
		t->vy += (dy - t->vy) * 0.35f;
		t->phase += sqrtf(dx * dx + dy * dy) * dt;
		if (t->vx * t->vx + t->vy * t->vy > 0.06f)
			t->heading += AngDiff(atan2f(t->vy, t->vx), t->heading) * 0.2f;
		t->x = x; t->y = y; t->tick = anim_tick;
	}
	return t;
}

/* ------------------------------------------------------------------ */
/* transformed sprite blit (nearest neighbour, colour key)               */
/* ------------------------------------------------------------------ */

void ANIM_BlitXform(SDL_Surface *src, const SDL_Rect *sr, SDL_Surface *dst, float cx, float cy,
                    float angle, float sx, float sy, float shear)
{
	Uint32 key;
	int has_key = SDL_GetColorKey(src, &key) == 0;
	float ca = cosf(angle), sa = sinf(angle);
	float hw = sr->w * 0.5f, hh = sr->h * 0.5f;
	float rad = sqrtf(hw * hw * sx * sx + hh * hh * sy * sy) + 2 + fabsf(shear) * hh;
	int x0 = (int)floorf(cx - rad), x1 = (int)ceilf(cx + rad);
	int y0 = (int)floorf(cy - rad), y1 = (int)ceilf(cy + rad);
	int x, y;
	if (x0 < 0) x0 = 0;
	if (y0 < 0) y0 = 0;
	if (x1 > dst->w) x1 = dst->w;
	if (y1 > dst->h) y1 = dst->h;
	for (y = y0; y < y1; y++) {
		Uint8 *drow = (Uint8 *)dst->pixels + y * dst->pitch;
		for (x = x0; x < x1; x++) {
			float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
			float u = (dx * ca + dy * sa) / sx;
			float v = (-dx * sa + dy * ca) / sy;
			int iu, iv;
			Uint8 p;
			u -= shear * v;
			iu = (int)floorf(u + hw);
			iv = (int)floorf(v + hh);
			if (iu < 0 || iv < 0 || iu >= sr->w || iv >= sr->h) continue;
			p = ((Uint8 *)src->pixels)[(sr->y + iv) * src->pitch + sr->x + iu];
			if (has_key && p == (Uint8)key) continue;
			drow[x] = p;
			GFX_MarkPixel(x, y);
		}
	}
}

/* ------------------------------------------------------------------ */
/* monsters                                                               */
/* ------------------------------------------------------------------ */

void ANIM_DrawEnemy(void *id, int type, int deaths, SDL_Surface *img, const SDL_Rect *sr,
                    SDL_Surface *dst, float cx, float cy, float wx, float wy)
{
	Track *tr = TrackOf(id, wx, wy);
	float t = anim_tick + tr->seed;
	float sp = sqrtf(tr->vx * tr->vx + tr->vy * tr->vy);
	float move = sp > 0.5f ? 1.0f : sp / 0.5f;
	float ang = 0, sx = 1, sy = 1, shear = 0, dy = 0, dx = 0;
	switch (type) {
	case 0: case 9: {
		/* shadow goo: hop and squash while moving, wobble at rest */
		float hop = fabsf(sinf(tr->phase * 0.18f)) * move;
		float w = 0.13f * sinf(t * 0.12f) * (1 - move) + 0.2f * (hop - 0.5f) * move;
		sx = 1 - w; sy = 1 + w;
		dy = -hop * 3.0f;
		shear = sinf(t * 0.09f) * 0.08f + tr->vx * 0.05f;
		break;
	}
	case 1:
		/* crawler: faces where it scuttles (head is at the bottom of the sprite) */
		ang = tr->heading - (float)M_PI / 2;
		dx = sinf(t * 0.9f) * 0.7f * move;
		break;
	case 2:
		sx = sy = 1 + 0.06f * sinf(t * 0.11f);
		dy = sinf(t * 0.07f) * 1.5f;
		break;
	case 3:
		if (deaths == 0) {
			dy = -fabsf(sinf(tr->phase * 0.3f)) * 2.5f * move;
			ang = sinf(tr->phase * 0.3f) * 0.12f * move + sinf(t * 0.05f) * 0.04f;
			sy = 1 + 0.04f * sinf(tr->phase * 0.6f) * move;
		} else {
			dy = sinf(t * 0.08f) * 2.0f;
			ang = sinf(t * 0.05f) * 0.1f;
			shear = sinf(t * 0.1f) * 0.1f;
		}
		break;
	case 4: ang = t * 0.045f; dy = sinf(t * 0.06f) * 1.2f; break;
	case 5: ang = t * 0.02f; sx = sy = 1 + 0.06f * sinf(t * 0.09f); break;
	case 6:
		/* comet: head leads (the sprite's head is at the lower left) */
		ang = tr->heading - 2.356f + sinf(t * 0.3f) * 0.12f;
		break;
	case 7: ang = t * 0.13f; break;
	case 8: ang = sinf(t * 0.03f) * 0.3f; dy = sinf(t * 0.06f) * 1.5f; sx = sy = 1 + 0.03f * sinf(t * 0.1f); break;
	case 10: ang = t * 0.035f; break;
	default: break;
	}
	ANIM_BlitXform(img, sr, dst, cx + dx, cy + dy, ang, sx, sy, shear);
}

/* ------------------------------------------------------------------ */
/* Merit                                                                  */
/* ------------------------------------------------------------------ */

static int player_track;

void ANIM_DrawPlayer(SDL_Surface *sheet, SDL_Surface *dst, int x, int y, int dir, int frm, float wx, float wy)
{
	static const int bob_seq[4] = { 0, 1, 2, 1 };
	static const int idle_seq[8] = { 0, 0, 1, 2, 2, 2, 1, 0 };
	Track *tr = TrackOf(&player_track, wx, wy);
	float sp = sqrtf(tr->vx * tr->vx + tr->vy * tr->vy);
	int moving = sp > 0.3f;
	int lift, lean = 0, row, col;
	Uint8 buf[26][16];
	Uint8 key = 0;
	int body_bottom = 20;
	(void)bob_seq;

	/* hover phase: frames follow movement as before; at rest the disc keeps
	   floating up and down slowly */
	if (!moving) frm = (idle_seq[(anim_tick / 7) % 8] == 1) ? 1 : (idle_seq[(anim_tick / 7) % 8] == 2 ? 2 : 0);
	lift = (frm == 2) ? 2 : (frm == 0 ? 0 : 1);
	if (moving && (dir == 2 || dir == 3)) lean = (dir == 2) ? 1 : -1;

	/* start from the rest frame and move the body + disc ourselves, so the
	   lean and the glow can be added */
	memset(buf, 0, sizeof(buf));
	for (row = 0; row < 24; row++) {
		Uint8 *p = (Uint8 *)sheet->pixels + (dir * 24 + row) * sheet->pitch;
		for (col = 0; col < 16; col++) {
			Uint8 v = p[col];
			if (v == key) continue;
			if (row >= body_bottom + 1) {
				/* ground shadow: thins out as the disc rises */
				if (lift == 2 && ((row + col) % 4 == 0)) continue;
				buf[row][col] = v;
			} else {
				int ny = row - lift;
				int nx = col;
				if (row < 10) nx += lean;             /* head and shoulders lead */
				else if (row < 14 && lean && (anim_tick / 4) % 2) nx += lean;
				if (ny >= 0 && nx >= 0 && nx < 16) buf[ny][nx] = v;
			}
		}
	}
	for (row = 0; row < 24; row++) {
		int sy = y + row;
		Uint8 *d;
		if (sy < 0 || sy >= dst->h) continue;
		d = (Uint8 *)dst->pixels + sy * dst->pitch;
		for (col = 0; col < 16; col++) {
			int sx = x + col;
			if (!buf[row][col] || sx < 0 || sx >= dst->w) continue;
			d[sx] = buf[row][col];
			GFX_MarkPixel(sx, sy);
		}
	}
	/* the disc glows: its rim goes on the emissive layer */
	{
		int ol = GFX_GetLayer();
		int disc_row = -1;
		for (row = 23; row >= 10; row--) {
			int n = 0;
			for (col = 0; col < 16; col++) if (buf[row][col] && buf[row][col] != 0x46) n++;
			if (n >= 10) { disc_row = row; break; }
		}
		if (disc_row >= 0) {
			Uint8 g = (Uint8)(200 + 40 * sinf(anim_tick * 0.15f));
			GFX_SetLayer(LAYER_EMISSIVE);
			for (col = 3; col < 13; col++) {
				int sx = x + col, sy = y + disc_row;
				if (!buf[disc_row][col] || sx < 0 || sy < 0 || sx >= screen->w || sy >= screen->h) continue;
				((Uint8 *)screen->pixels)[sy * screen->pitch + sx] = g;
				GFX_MarkPixel(sx, sy);
			}
			GFX_SetLayer(ol);
		}
	}
}
