//
//   models.c
//
//   Procedural 3D models (see models.h). Every model is a small hierarchy
//   of primitives, posed every frame. Colours are grey levels looked up in
//   the room palette, like the original sprites, so models take on each
//   area's tint.
//
//   The designs follow the sprites and the lore: Merit is a PSI user who
//   warped into the Dome, a hooded figure with a staff riding a psi disc.
//   The monsters are shadow creatures made of PSI (they crystallise when
//   destroyed): glossy black goo with glowing eyes, crawlers, crystal-cored
//   orbs, spinning gears and ring-shaped watchers.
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
#include "theme.h"
#include "models.h"

/* levelblit.c: where the compass points (angles in radians) */
int CompassTargets(int *has1, float *d1, int *has2, float *d2);

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ------------------------------------------------------------------ */
/* 3x4 affine transforms                                                */
/* ------------------------------------------------------------------ */

typedef struct { float m[12]; } X;

static X XI()
{
	X r = { { 1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0 } };
	return r;
}

static X XMul(X a, X b)
{
	X r;
	int i, j;
	for (i = 0; i < 3; i++) {
		for (j = 0; j < 4; j++) {
			r.m[i * 4 + j] = a.m[i * 4 + 0] * b.m[0 * 4 + j] + a.m[i * 4 + 1] * b.m[1 * 4 + j] + a.m[i * 4 + 2] * b.m[2 * 4 + j];
		}
		r.m[i * 4 + 3] += a.m[i * 4 + 3];
	}
	return r;
}

static X XT(float x, float y, float z) { X r = XI(); r.m[3] = x; r.m[7] = y; r.m[11] = z; return r; }
static X XS(float x, float y, float z) { X r = XI(); r.m[0] = x; r.m[5] = y; r.m[10] = z; return r; }
static X XS1(float s) { return XS(s, s, s); }


static X XRz(float a)
{
	X r = XI();
	float c = cosf(a), s = sinf(a);
	r.m[0] = c; r.m[1] = -s; r.m[4] = s; r.m[5] = c;
	return r;
}

static X XRy(float a)
{
	X r = XI();
	float c = cosf(a), s = sinf(a);
	r.m[0] = c; r.m[2] = s; r.m[8] = -s; r.m[10] = c;
	return r;
}

static X XRx(float a)
{
	X r = XI();
	float c = cosf(a), s = sinf(a);
	r.m[5] = c; r.m[6] = -s; r.m[9] = s; r.m[10] = c;
	return r;
}


/* ------------------------------------------------------------------ */
/* materials and part helpers                                           */
/* ------------------------------------------------------------------ */

typedef struct { float pal, r, g, b, emis, gloss, rim; } Mat;

static Mat M(float pal, float gloss) { Mat m = { pal, 1, 1, 1, 0, gloss, 0 }; return m; }
static Mat MT(float pal, float r, float g, float b, float emis, float gloss) { Mat m = { pal, r, g, b, emis, gloss, 0 }; return m; }
static Mat MRim(Mat m, float rim) { m.rim = rim; return m; }

static void Part(int prim, X x, Mat m)
{
	GFX_PushPart(prim, x.m, m.pal, m.r, m.g, m.b, m.emis, m.gloss, m.rim);
}

/* cylinder of radius r from point a to point b (in the frame of base) */
static void Seg(X base, const float *a, const float *b, float r, Mat m)
{
	float d[3] = { b[0] - a[0], b[1] - a[1], b[2] - a[2] };
	float len = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
	float u[3], v[3], w[3];
	X x;
	if (len < 1e-4f) return;
	w[0] = d[0] / len; w[1] = d[1] / len; w[2] = d[2] / len;
	if (fabsf(w[2]) < 0.9f) { u[0] = -w[1]; u[1] = w[0]; u[2] = 0; }
	else { u[0] = 0; u[1] = -w[2]; u[2] = w[1]; }
	{
		float l = sqrtf(u[0] * u[0] + u[1] * u[1] + u[2] * u[2]);
		u[0] /= l; u[1] /= l; u[2] /= l;
	}
	v[0] = w[1] * u[2] - w[2] * u[1];
	v[1] = w[2] * u[0] - w[0] * u[2];
	v[2] = w[0] * u[1] - w[1] * u[0];
	/* columns: u*r, v*r, w*len/2; origin at the midpoint */
	x.m[0] = u[0] * r; x.m[1] = v[0] * r; x.m[2] = w[0] * len / 2; x.m[3] = (a[0] + b[0]) / 2;
	x.m[4] = u[1] * r; x.m[5] = v[1] * r; x.m[6] = w[1] * len / 2; x.m[7] = (a[1] + b[1]) / 2;
	x.m[8] = u[2] * r; x.m[9] = v[2] * r; x.m[10] = w[2] * len / 2; x.m[11] = (a[2] + b[2]) / 2;
	Part(PRIM_CYL, XMul(base, x), m);
	/* round joints */
	Part(PRIM_SPHERE, XMul(base, XMul(XT(b[0], b[1], b[2]), XS1(r))), m);
}

/* ------------------------------------------------------------------ */
/* animation state per creature                                         */
/* ------------------------------------------------------------------ */

static float mdl_time = 0;
static int mdl_tick = 0;

void MDL_Tick()
{
	mdl_tick++;
	mdl_time += 1.0f;
}

typedef struct {
	void *id;
	float x, y;          /* last position */
	float vx, vy;        /* smoothed velocity (pixels per tick) */
	float heading;       /* smoothed facing angle */
	float phase;         /* gait phase, advances with distance */
	float turn;          /* turning rate (for banking) */
	float accel;
	int tick, used;
	float seed;
} AState;

#define N_ASTATE 512
static AState astate[N_ASTATE];

static float AngDiff(float a, float b)
{
	float d = fmodf(a - b, 2 * (float)M_PI);
	if (d > M_PI) d -= 2 * (float)M_PI;
	if (d < -M_PI) d += 2 * (float)M_PI;
	return d;
}

static AState *State(void *id, float x, float y, float turn_rate)
{
	unsigned h = (unsigned)(((size_t)id >> 4) * 2654435761u) % N_ASTATE;
	int i, oldest = -1, oldest_t = 0x7fffffff;
	AState *s = NULL;
	for (i = 0; i < 16; i++) {
		AState *c = &astate[(h + i) % N_ASTATE];
		if (c->used && c->id == id) { s = c; break; }
		if (!c->used) { oldest = (h + i) % N_ASTATE; oldest_t = -1; break; }
		if (c->tick < oldest_t) { oldest_t = c->tick; oldest = (h + i) % N_ASTATE; }
	}
	if (!s || mdl_tick - s->tick > 60) {
		if (!s) s = &astate[oldest];
		memset(s, 0, sizeof(*s));
		s->id = id;
		s->used = 1;
		s->x = x; s->y = y;
		s->heading = (float)(((size_t)id >> 6) % 628) / 100.0f;
		s->seed = (float)(((size_t)id >> 5) % 997) / 997.0f;
		s->tick = mdl_tick;
		return s;
	}
	if (s->tick != mdl_tick) {
		int dt = mdl_tick - s->tick;
		float dx = (x - s->x) / dt, dy = (y - s->y) / dt;
		float sp, ovx = s->vx, ovy = s->vy;
		if (fabsf(dx) > 40 || fabsf(dy) > 40) { dx = 0; dy = 0; }   /* teleported */
		s->vx += (dx - s->vx) * 0.35f;
		s->vy += (dy - s->vy) * 0.35f;
		sp = sqrtf(s->vx * s->vx + s->vy * s->vy);
		s->accel = s->accel * 0.8f + 0.2f * (sp - sqrtf(ovx * ovx + ovy * ovy));
		s->phase += sqrtf(dx * dx + dy * dy) * dt;
		if (sp > 0.25f) {
			float want = atan2f(s->vy, s->vx);
			float d = AngDiff(want, s->heading);
			float step = d * turn_rate;
			s->heading += step;
			s->turn = s->turn * 0.8f + step * 0.2f;
		} else {
			s->turn *= 0.8f;
		}
		s->x = x; s->y = y;
		s->tick = mdl_tick;
	}
	return s;
}

static float Speed(AState *s) { return sqrtf(s->vx * s->vx + s->vy * s->vy); }

static float Hash(float n) { return (float)fmod(sin(n * 12.9898) * 43758.5453, 1.0) * (n < 0 ? -1 : 1); }
static float H01(float n) { float h = Hash(n); return h < 0 ? -h : h; }

static float AuraRim()
{
	const Theme *th = Theme_Current();
	return th->aura_k > 0 ? 0.8f : 0.0f;
}

/* ------------------------------------------------------------------ */
/* Merit                                                                 */
/* ------------------------------------------------------------------ */

static int player_id;

void MDL_Player(float wx, float wy, int dir, float charge)
{
	static const float dir_ang[4] = { -1.5707963f, 1.5707963f, 0.0f, 3.1415926f };
	float gx = wx + 8, gy = wy + 20;
	AState *s = State(&player_id, gx, gy, 0.3f);
	float sp = Speed(s), t = mdl_time;
	float move = sp > 0.3f ? 1.0f : sp / 0.3f;
	float hover, pitch, roll, bob;
	float ph = s->phase * 0.35f;
	X root, body, hips, chest, head;
	Mat skin = M(1.0f, 0.25f), hair = M(0.72f, 0.35f), hair2 = M(0.88f, 0.35f);
	Mat robe = M(0.45f, 0.15f), robe2 = M(0.36f, 0.15f), dark = M(0.27f, 0.2f);
	Mat belt = M(0.96f, 0.5f), staff = M(0.65f, 0.4f);
	Mat disc = M(0.38f, 0.7f);
	Mat glow = MT(0.95f, 0.55f, 0.85f, 1.0f, 0.7f + charge * 1.5f, 0.3f);
	float legsw, armsw;

	if (sp < 0.15f) {
		/* standing still: face the way the sprite faces */
		float d = AngDiff(dir_ang[dir & 3], s->heading);
		s->heading += d * 0.2f;
	}

	/* hover: slow bob at rest, quicker and lower when gliding */
	bob = sinf(t * 0.11f) * (1.0f - move) * 1.1f + sinf(t * 0.23f) * move * 0.6f;
	hover = 3.0f + bob;
	/* lean into the motion (forward with speed and acceleration, bank on turns) */
	pitch = move * 0.16f + s->accel * 0.5f;
	if (pitch > 0.3f) pitch = 0.3f;
	if (pitch < -0.15f) pitch = -0.15f;
	roll = -s->turn * 2.2f;
	if (roll > 0.3f) roll = 0.3f;
	if (roll < -0.3f) roll = -0.3f;

	root = XMul(XT(gx, gy, 0), XMul(XRz(s->heading), XS1(1.3f)));
	body = XMul(root, XMul(XT(0, 0, hover), XMul(XRy(pitch), XRx(roll))));

	/* psi disc + glowing rim; the disc tilts a little more than the body */
	{
		X d = XMul(root, XMul(XT(0, 0, hover - 0.5f), XMul(XRy(pitch * 1.3f), XRx(roll * 1.3f))));
		Part(PRIM_CYL, XMul(d, XS(7.0f, 7.0f, 0.9f)), disc);
		Part(PRIM_TORUS, XMul(d, XS(7.0f, 7.0f, 1.6f)), MT(0.95f, 0.55f, 0.85f, 1.0f, 0.45f + charge * 1.2f, 0.3f));
		Part(PRIM_CONE, XMul(d, XMul(XT(0, 0, -2.0f), XMul(XRx((float)M_PI), XS(2.5f, 2.5f, 1.2f)))), MT(0.9f, 0.55f, 0.85f, 1.0f, 0.8f, 0.2f));
	}

	/* legs: weight shifts at rest; small strides while gliding */
	legsw = sinf(ph) * 0.45f * move;
	{
		int side;
		for (side = -1; side <= 1; side += 2) {
			float sw = legsw * side;
			float lift = move * (sinf(ph * side) > 0 ? sinf(ph * side) : 0) * 1.4f;
			float hip[3] = { 0, side * 1.9f, 8.5f };
			float knee[3] = { 1.0f + sw * 4.0f, side * 2.0f, 4.6f + lift * 0.5f };
			float foot[3] = { 0.4f + sw * 3.0f, side * 2.1f, 1.4f + lift };
			hips = body;
			Seg(hips, hip, knee, 1.25f, robe2);
			Seg(hips, knee, foot, 1.1f, robe2);
			Part(PRIM_BOX, XMul(hips, XMul(XT(foot[0] + 0.8f, foot[1], foot[2] - 0.5f), XS(1.9f, 1.1f, 0.7f))), dark);
		}
	}

	/* robe: trails behind with speed, sways */
	{
		float trail = -move * 0.22f - s->accel * 0.6f;
		X r = XMul(body, XMul(XT(0, 0, 9.0f), XMul(XRy(trail * 0.5f), XRx(sinf(t * 0.09f) * 0.04f + roll * 0.3f))));
		Part(PRIM_CONE, XMul(r, XMul(XT(0, 0, 2.5f), XS(5.0f, 4.6f, 6.5f))), robe);
		Part(PRIM_TORUS, XMul(r, XMul(XT(0, 0, 1.5f), XS(4.5f, 4.1f, 2.6f))), belt);
	}

	/* torso with breathing */
	chest = XMul(body, XT(0, 0, 13.5f));
	{
		float br = 1.0f + 0.035f * sinf(t * 0.07f) * (1.0f - move);
		Part(PRIM_SPHERE, XMul(chest, XS(3.6f, 3.6f, 4.0f * br)), robe);
		Part(PRIM_BOX, XMul(chest, XMul(XT(2.8f, 0, 0.6f), XS(0.8f, 1.6f, 2.4f))), belt);
	}

	/* arms: counter-swing; raised while charging the circuit */
	armsw = -legsw * 0.8f;
	{
		int side;
		for (side = -1; side <= 1; side += 2) {
			float a = armsw * side;
			float raise = charge * (side > 0 ? 1.2f : 0.7f);
			float sh[3] = { 0, side * 4.1f, 16.0f };
			float el[3] = { 1.0f + a * 3.0f + raise * 2.5f, side * 5.2f, 12.2f + raise * 3.5f };
			float hd[3] = { 3.2f + a * 2.5f + raise * 2.5f, side * 4.6f, 9.6f + raise * 6.0f };
			Seg(body, sh, el, 1.05f, robe);
			Seg(body, el, hd, 0.95f, robe);
			Part(PRIM_SPHERE, XMul(body, XMul(XT(hd[0], hd[1], hd[2]), XS1(1.1f))), skin);
			if (side > 0) {
				/* staff in the right hand, swaying behind the motion */
				float lag = -move * 0.25f + sinf(t * 0.08f) * 0.05f;
				X st = XMul(body, XMul(XT(hd[0], hd[1], hd[2]), XRy(lag)));
				float b0[3] = { 0, 0, -9.0f }, b1[3] = { 0, 0, 13.0f };
				Seg(st, b0, b1, 0.55f, staff);
				Part(PRIM_OCTA, XMul(st, XMul(XT(0, 0, 15.0f), XMul(XRz(t * 0.05f), XS(1.6f, 1.6f, 2.6f)))), glow);
			}
		}
	}

	/* head: white face, dark eyes, big spiky hair */
	{
		float look = sinf(t * 0.013f) * 0.35f * (1.0f - move);
		head = XMul(body, XMul(XT(0.3f, 0, 20.0f), XRz(look)));
		Part(PRIM_SPHERE, XMul(head, XS(3.4f, 3.3f, 3.6f)), skin);
		Part(PRIM_SPHERE, XMul(head, XMul(XT(3.0f, 1.25f, 0.2f), XS(0.45f, 0.55f, 0.9f))), M(0.08f, 0.6f));
		Part(PRIM_SPHERE, XMul(head, XMul(XT(3.0f, -1.25f, 0.2f), XS(0.45f, 0.55f, 0.9f))), M(0.08f, 0.6f));
		{
			float hl = -move * 0.25f;   /* hair streams back */
			X hh = XMul(head, XRy(hl * 0.3f));
			int i;
			Part(PRIM_SPHERE, XMul(hh, XMul(XT(-0.7f, 0, 1.6f), XS(4.0f, 4.3f, 3.5f))), hair);
			/* bangs */
			Part(PRIM_CONE, XMul(hh, XMul(XT(2.6f, 0.8f, 2.4f), XMul(XRy(2.2f), XS(1.6f, 1.8f, 2.0f)))), hair2);
			Part(PRIM_CONE, XMul(hh, XMul(XT(2.6f, -1.4f, 2.2f), XMul(XRy(2.3f), XS(1.4f, 1.6f, 1.8f)))), hair);
			/* spikes */
			for (i = 0; i < 7; i++) {
				float a = (float)M_PI * 0.55f + i * (float)M_PI * 0.9f / 6.0f;
				float sway = sinf(t * 0.1f + i) * 0.06f + hl;
				X sp1 = XMul(hh, XMul(XT(cosf(a) * 2.8f - 0.8f, sinf(a) * 3.2f, 1.8f + (i % 2) * 0.8f),
					XMul(XRz(a), XMul(XRy(1.25f + sway - (i % 2) * 0.35f), XS(1.3f, 1.3f, 2.6f)))));
				Part(PRIM_CONE, sp1, (i % 2) ? hair2 : hair);
			}
		}
	}
}

/* ------------------------------------------------------------------ */
/* shadow creatures                                                      */
/* ------------------------------------------------------------------ */

static Mat Goo(float pal) { return MRim(M(pal, 0.85f), AuraRim()); }
static Mat Eye(float r, float g, float b, float e) { return MT(1.0f, r, g, b, e, 0.5f); }

static void Eyes(X head, float fx, float sy, float z, float r, float er, float eg, float eb, float blink)
{
	Part(PRIM_SPHERE, XMul(head, XMul(XT(fx, sy, z), XS(r * 0.8f, r, r * blink))), Eye(er, eg, eb, 1.8f));
	Part(PRIM_SPHERE, XMul(head, XMul(XT(fx, -sy, z), XS(r * 0.8f, r, r * blink))), Eye(er, eg, eb, 1.8f));
}

static float Blink(AState *s)
{
	float b = fmodf(mdl_time + s->seed * 400.0f, 150.0f);
	return b < 6.0f ? 0.15f : 1.0f;
}

/* mons1: amorphous goo that hops along, squashing and stretching */
static void Blob(AState *s, float k, int strong)
{
	float sp = Speed(s), t = mdl_time + s->seed * 100;
	float move = sp > 0.5f ? 1.0f : sp / 0.5f;
	float hop = fabsf(sinf(s->phase * 0.18f)) * move;
	float sq = 1.0f + 0.22f * (hop - 0.5f) * move + 0.05f * sinf(t * 0.13f) * (1 - move);
	X b = XMul(XT(0, 0, hop * 5.0f * k), XS(1.0f / sqrtf(sq), 1.0f / sqrtf(sq), sq));
	Mat goo = Goo(strong ? 0.06f : 0.11f);
	int i;
	X base = XMul(XT(s->x, s->y + 5 * k, 0), XRz(s->heading));
	X body = XMul(base, b);
	Part(PRIM_SPHERE, XMul(body, XMul(XT(0, 0, 8 * k), XS(10 * k, 9 * k, 8 * k))), goo);
	for (i = 0; i < 5; i++) {
		float a = i * 1.2566f + sinf(t * 0.05f + i) * 0.5f;
		float r = (4.5f + 1.5f * sinf(t * 0.11f + i * 2.0f)) * k;
		Part(PRIM_SPHERE, XMul(body, XMul(XT(cosf(a) * 6 * k, sinf(a) * 6 * k, (5 + 2 * sinf(t * 0.07f + i)) * k), XS1(r))), goo);
	}
	/* a pseudopod reaching forward when moving */
	Part(PRIM_SPHERE, XMul(body, XMul(XT((6 + 3 * move) * k, 0, 5 * k), XS(5 * k, 4 * k, 3.5f * k))), goo);
	if (strong) Eyes(body, 8.6f * k, 3.0f * k, 10.5f * k, 1.9f * k, 1.0f, 0.35f, 0.3f, Blink(s));
	else Eyes(body, 8.6f * k, 3.0f * k, 10.5f * k, 1.7f * k, 1.0f, 1.0f, 1.0f, Blink(s));
}

/* mons2: six-legged crawler with a tripod gait */
static void Crawler(AState *s, float k)
{
	float t = mdl_time + s->seed * 100;
	float ph = s->phase * 0.32f;
	float sp = Speed(s);
	Mat shell = MRim(M(0.42f, 0.35f), AuraRim()), leg = M(0.33f, 0.3f);
	X base = XMul(XT(s->x, s->y + 4 * k, 0), XMul(XRz(s->heading), XS1(k)));
	float bob = sinf(ph * 2) * 0.5f * (sp > 0.2f);
	X body = XMul(base, XT(0, 0, bob));
	int i, side;
	if (sp < 0.2f) ph = t * 0.05f;   /* fidget */
	Part(PRIM_SPHERE, XMul(body, XMul(XT(-7, 0, 6.5f), XMul(XRy(sinf(t * 0.08f) * 0.1f), XS(7, 5.6f, 4.4f)))), shell);
	Part(PRIM_SPHERE, XMul(body, XMul(XT(0.5f, 0, 6.5f), XS(5, 4.6f, 3.6f))), shell);
	Part(PRIM_SPHERE, XMul(body, XMul(XT(6.5f, 0, 6.5f), XS(4, 4, 3.4f))), shell);
	Part(PRIM_SPHERE, XMul(body, XMul(XT(9.6f, 1.6f, 7.4f), XS1(0.9f))), M(0.05f, 0.9f));
	Part(PRIM_SPHERE, XMul(body, XMul(XT(9.6f, -1.6f, 7.4f), XS1(0.9f))), M(0.05f, 0.9f));
	for (side = -1; side <= 1; side += 2) {
		float a0[3] = { 9, side * 1.6f, 9 }, a1[3] = { 14, side * (4 + sinf(t * 0.2f + side) * 1.0f), 12 };
		Seg(body, a0, a1, 0.4f, leg);
	}
	for (i = 0; i < 3; i++) {
		for (side = -1; side <= 1; side += 2) {
			float lp = ph + ((i + (side > 0)) % 2) * (float)M_PI;
			float stride = sinf(lp) * 3.2f * (sp > 0.2f ? 1.0f : 0.3f);
			float lift = cosf(lp) > 0 ? cosf(lp) * 3.0f * (sp > 0.2f ? 1.0f : 0.3f) : 0;
			float lx = 4.0f - i * 4.0f;
			float hip[3] = { lx, side * 3.6f, 6.0f };
			float knee[3] = { lx + stride * 0.5f + (1 - i) * 1.5f, side * 9.5f, 10.0f + lift * 0.5f };
			float foot[3] = { lx + stride + (1 - i) * 3.0f, side * 13.0f, lift };
			Seg(body, hip, knee, 0.85f, leg);
			Seg(body, knee, foot, 0.65f, leg);
		}
	}
}

/* mons3: a crystal core inside spinning shadow rings */
static void Orb(AState *s, float k)
{
	float t = mdl_time + s->seed * 100;
	float z = (12 + 2 * sinf(t * 0.07f)) * k;
	X c = XMul(XT(s->x, s->y + 4 * k, z), XS1(k));
	Mat ring = Goo(0.1f);
	Part(PRIM_OCTA, XMul(c, XMul(XRz(t * 0.06f), XMul(XRx(0.3f), XS(5.5f, 5.5f, 7.5f)))), MT(0.95f, 0.85f, 0.95f, 1.0f, 0.9f, 0.9f));
	Part(PRIM_SPHERE, XMul(c, XS1(9.5f)), MRim(MT(0.05f, 1, 1, 1, 0, 0.95f), AuraRim()));
	Part(PRIM_TORUS, XMul(c, XMul(XRz(t * 0.04f), XMul(XRx(t * 0.05f), XS1(11.5f)))), ring);
	Part(PRIM_TORUS, XMul(c, XMul(XRy(t * 0.045f + 1), XS1(12.5f))), ring);
	/* the diamond shows through a window in the shell */
	Part(PRIM_OCTA, XMul(c, XMul(XT(6.5f, 0, 2), XMul(XRz(t * 0.06f), XS(3.5f, 3.5f, 4.5f)))), MT(0.95f, 0.85f, 0.95f, 1.0f, 1.1f, 0.9f));
}

/* mons4: two-legged shade; after its first death a legless floating ghost */
static void Walker(AState *s, float k, int deaths)
{
	float t = mdl_time + s->seed * 100;
	float sp = Speed(s);
	float move = sp > 0.4f ? 1.0f : sp / 0.4f;
	float ph = s->phase * 0.3f;
	Mat goo = Goo(0.07f);
	X base = XMul(XT(s->x, s->y + 5 * k, 0), XMul(XRz(s->heading), XS1(k)));
	if (deaths == 0) {
		float bob = fabsf(sinf(ph)) * 1.6f * move;
		float sway = sinf(ph) * 0.12f * move;
		X body = XMul(base, XMul(XT(0, 0, 6.5f + bob), XRx(sway)));
		int side;
		for (side = -1; side <= 1; side += 2) {
			float sw = sinf(ph + (side > 0 ? (float)M_PI : 0)) * 0.7f * move;
			X leg = XMul(base, XMul(XT(0, side * 6.0f, 7.5f + bob), XMul(XRy(sw), XRx(side * -0.35f))));
			float a[3] = { 0, 0, 0 }, b[3] = { 0, 0, -6.0f };
			Seg(leg, a, b, 2.1f, goo);
			Part(PRIM_SPHERE, XMul(leg, XMul(XT(1.2f, 0, -6.8f), XS(3.0f, 2.2f, 1.4f))), goo);
		}
		Part(PRIM_SPHERE, XMul(body, XMul(XT(0, 0, 8), XS(8.5f, 8.0f, 9.5f))), goo);
		Eyes(body, 7.0f, 2.8f, 11.0f, 1.7f, 1.0f, 1.0f, 1.0f, Blink(s));
	} else {
		float z = 9 + 2.5f * sinf(t * 0.08f);
		X body = XMul(base, XMul(XT(0, 0, z), XRx(sinf(t * 0.05f) * 0.1f)));
		Part(PRIM_SPHERE, XMul(body, XS(8.5f, 8.0f, 8.5f)), goo);
		Part(PRIM_CONE, XMul(body, XMul(XT(-2, 0, -6), XMul(XRy((float)M_PI + 0.4f + sinf(t * 0.1f) * 0.2f), XS(6, 6, 6)))), goo);
		Eyes(body, 7.0f, 2.8f, 2.5f, 1.6f, 0.8f, 0.9f, 1.0f, Blink(s));
	}
}

/* mons5: crystal pyramid with three curled arms, spinning */
static void TriArm(AState *s, float k)
{
	float t = mdl_time + s->seed * 100;
	float z = (9 + 1.5f * sinf(t * 0.06f)) * k;
	X c = XMul(XT(s->x, s->y + 4 * k, z), XMul(XRz(t * 0.045f), XS1(k)));
	Mat arm = Goo(0.08f), tip = M(0.62f, 0.8f);
	int a, i;
	Part(PRIM_PYR3, XMul(c, XMul(XT(0, 0, 2), XS(7, 7, 8))), MRim(M(0.6f, 0.9f), AuraRim()));
	Part(PRIM_OCTA, XMul(c, XMul(XT(0, 0, 3), XS1(2.4f))), MT(1.0f, 0.9f, 0.95f, 1.0f, 1.2f, 0.5f));
	for (a = 0; a < 3; a++) {
		float base_a = a * 2.0943951f;
		float flex = sinf(t * 0.08f + a) * 0.15f;
		for (i = 0; i < 4; i++) {
			float ang = base_a + i * (0.42f + flex);
			float r = 6.5f + i * 4.6f;
			X seg = XMul(c, XMul(XRz(ang), XMul(XT(r, 0, -i * 0.8f), XMul(XRz(1.2f), XS(3.0f, 1.5f, 1.5f)))));
			Part(PRIM_BOX, seg, arm);
		}
		{
			float ang = base_a + 4 * (0.42f + flex);
			X tp = XMul(c, XMul(XRz(ang), XMul(XT(6.5f + 4 * 4.6f, 0, -3.5f), XMul(XRz(t * 0.1f), XS(2.6f, 2.6f, 3.4f)))));
			Part(PRIM_OCTA, tp, tip);
		}
	}
}

/* mons6: a cloud of spores circling a core, with dark crosses */
static void Spores(AState *s, float k)
{
	float t = mdl_time + s->seed * 100;
	float br = 1.0f + 0.07f * sinf(t * 0.09f);
	X c = XMul(XT(s->x, s->y + 4 * k, 12 * k), XS1(k * br));
	int i;
	Part(PRIM_SPHERE, XMul(c, XS1(6.0f)), MRim(M(0.55f, 0.4f), AuraRim()));
	for (i = 0; i < 24; i++) {
		float ax = H01(i * 3.1f + 1) * 6.28f, ay = H01(i * 5.7f + 2) * 6.28f;
		float r = 7.0f + H01(i * 7.3f + 3) * 7.0f;
		float sp = 0.02f + H01(i * 1.9f) * 0.05f;
		X o = XMul(c, XMul(XRz(ax), XMul(XRx(ay), XMul(XRz(t * sp), XT(r, 0, 0)))));
		Part(PRIM_SPHERE, XMul(o, XS1(1.4f + H01(i * 2.3f) * 1.4f)), M(0.4f + H01(i) * 0.25f, 0.3f));
	}
	for (i = 0; i < 4; i++) {
		float a = i * 1.5708f + t * 0.025f;
		X o = XMul(c, XMul(XRz(a), XMul(XT(13, 0, sinf(t * 0.05f + i) * 3), XRz(t * 0.08f))));
		Part(PRIM_BOX, XMul(o, XMul(XRz(0.785f), XS(5, 0.6f, 0.6f))), M(0.05f, 0.5f));
		Part(PRIM_BOX, XMul(o, XMul(XRz(-0.785f), XS(5, 0.6f, 0.6f))), M(0.05f, 0.5f));
	}
}

/* mons7: comet-like head trailing a wriggling tail */
static void Tadpole(AState *s, float k, int deaths)
{
	float t = mdl_time + s->seed * 100;
	float sp = Speed(s);
	float wig = 0.5f + (sp > 1 ? 1.0f : sp);
	Mat goo = deaths ? MRim(M(0.4f, 0.5f), AuraRim()) : Goo(0.07f);
	X base = XMul(XT(s->x, s->y + 4 * k, 0), XMul(XRz(s->heading), XS1(k)));
	int i;
	Part(PRIM_SPHERE, XMul(base, XMul(XT(3, 0, 10), XS(7.5f, 7, 7))), goo);
	for (i = 1; i <= 7; i++) {
		float px = 3 - i * 3.4f;
		float py = sinf(t * 0.28f - i * 0.75f) * i * 0.85f * wig;
		float r = 6.2f - i * 0.72f;
		Part(PRIM_SPHERE, XMul(base, XMul(XT(px, py, 10 + i * 0.7f), XS1(r))), goo);
	}
	Eyes(base, 9.2f, 2.6f, 11.5f, 1.4f, deaths ? 0.6f : 1.0f, deaths ? 0.8f : 1.0f, 1.0f, Blink(s));
}

/* mons8: a flat spinning gear with a spiked halo and a glowing eye */
static void Gear(AState *s, float k)
{
	float t = mdl_time + s->seed * 100;
	float z = (11 + 1.2f * sinf(t * 0.05f)) * k;
	X c = XMul(XT(s->x, s->y + 4 * k, z), XMul(XRx(sinf(t * 0.03f) * 0.15f), XS1(k)));
	X g = XMul(c, XRz(t * 0.13f));
	Mat white = MRim(M(0.95f, 0.6f), AuraRim());
	int i;
	Part(PRIM_CYL, XMul(g, XS(8.5f, 8.5f, 1.8f)), white);
	for (i = 0; i < 9; i++) {
		X tooth = XMul(g, XMul(XRz(i * 0.6981f), XMul(XT(10, 0, 0), XS(2.2f, 1.7f, 1.8f))));
		Part(PRIM_BOX, tooth, white);
	}
	Part(PRIM_CYL, XMul(g, XS(4, 4, 2.4f)), M(0.1f, 0.8f));
	Part(PRIM_SPHERE, XMul(c, XMul(XT(0, 0, 2.2f), XS1(2.0f))), MT(1.0f, 1.0f, 0.95f, 0.9f, 1.4f, 0.5f));
	for (i = 0; i < 16; i++) {
		float a = i * 0.3927f - t * 0.03f;
		float r = 14.5f + (i % 2) * 2.5f;
		X sp = XMul(c, XMul(XRz(a), XMul(XT(r, 0, 0), XMul(XRy(1.5708f), XS(0.6f, 0.6f, 2.8f)))));
		Part(PRIM_CONE, sp, M(0.08f, 0.5f));
	}
}

/* mons9: rings around a core that changes form each time it is hit */
static void Watcher(AState *s, float k, int deaths)
{
	float t = mdl_time + s->seed * 100;
	float z = (12 + 2 * sinf(t * 0.06f)) * k;
	X c = XMul(XT(s->x, s->y + 4 * k, z), XS1(k));
	Mat ring = MRim(M(0.6f, 0.7f), AuraRim());
	int i;
	Part(PRIM_TORUS, XMul(c, XMul(XRx(0.5f + sinf(t * 0.03f) * 0.3f), XMul(XRz(t * 0.03f), XS1(12.5f)))), ring);
	Part(PRIM_TORUS, XMul(c, XMul(XRy(t * 0.05f), XS1(9.0f))), ring);
	switch (deaths) {
	case 0:
		for (i = 0; i < 6; i++) {
			float a = i * 1.047f + t * 0.04f;
			Part(PRIM_SPHERE, XMul(c, XMul(XT(cosf(a) * 2.5f, sinf(a) * 2.5f, sinf(t * 0.1f + i) * 1.5f), XS1(3.2f + sinf(t * 0.13f + i)))), Goo(0.12f));
		}
		break;
	case 1:
		Part(PRIM_SPHERE, XMul(c, XS1(5.0f)), M(0.5f, 0.6f));
		for (i = 0; i < 5; i++) {
			float a = i * 1.2566f + t * 0.02f;
			Part(PRIM_SPHERE, XMul(c, XMul(XT(cosf(a) * 4.2f, sinf(a) * 4.2f, 1.5f), XS1(1.3f))), M(0.2f, 0.6f));
		}
		break;
	case 2:
		Part(PRIM_CONE, XMul(c, XMul(XRz(t * 0.08f), XMul(XT(0, 0, 1), XS(5, 5, 8)))), M(0.75f, 0.9f));
		break;
	default:
		Part(PRIM_CYL, XMul(c, XS(4.5f, 4.5f, 1.2f)), M(0.9f, 0.6f));
		for (i = 0; i < 10; i++) {
			X b = XMul(c, XMul(XRz(i * 0.628f + t * 0.12f), XMul(XT(6.5f, 0, 0), XS(3.5f, 0.9f, 0.8f))));
			Part(PRIM_BOX, b, M(i % 2 ? 0.1f : 0.9f, 0.6f));
		}
		Part(PRIM_SPHERE, XMul(c, XS1(2.0f)), MT(1.0f, 1, 1, 1, 1.3f, 0.5f));
		break;
	}
}

/* mons10: fuzzy core with jointed claws that it loses as it is hit */
static void Clawed(AState *s, float k, int deaths)
{
	float t = mdl_time + s->seed * 100;
	int arms = 4 - deaths / 2, a, i;
	X c = XMul(XT(s->x, s->y + 4 * k, 10 * k), XMul(XRz(t * 0.035f), XS1(k)));
	Mat core = MRim(M(0.45f, 0.4f), AuraRim()), arm = M(0.06f, 0.6f);
	if (arms < 1) arms = 1;
	Part(PRIM_SPHERE, XMul(c, XS1(5.5f)), core);
	for (i = 0; i < 10; i++) {
		float ax = H01(i * 1.7f) * 6.28f, ay = H01(i * 2.9f) * 3.14f;
		float jit = 0.8f * sinf(t * 0.3f + i * 2.1f);
		X f = XMul(c, XMul(XRz(ax), XMul(XRy(ay), XT(5.5f + jit, 0, 0))));
		Part(PRIM_SPHERE, XMul(f, XS1(1.6f)), M(0.38f, 0.2f));
	}
	for (a = 0; a < arms; a++) {
		float ang = a * 6.2831853f / arms;
		float flex = sinf(t * 0.09f + a * 1.3f) * 0.35f;
		X b = XMul(c, XRz(ang));
		float p0[3] = { 5, 0, 0 }, p1[3] = { 13, 0, 1 }, p2[3];
		p2[0] = 13 + cosf(1.5708f + flex) * 7;
		p2[1] = sinf(1.5708f + flex) * 7;
		p2[2] = 0;
		Seg(b, p0, p1, 1.4f, arm);
		Seg(b, p1, p2, 1.2f, arm);
		Part(PRIM_TORUS, XMul(b, XMul(XT(p2[0], p2[1], p2[2]), XS1(2.2f))), M(0.9f, 0.6f));
	}
}

void MDL_Enemy(void *id, int type, float x, float y, int size, int deaths, int lives,
               int dying, float fade)
{
	float k = size / 32.0f;
	AState *s = State(id, x, y, type == 1 || type == 6 ? 0.25f : 0.12f);
	(void)lives;
	(void)fade;
	if (dying > 0) {
		/* shrinking / crystallising: handled by the caller's scale via k */
		k *= 1.0f - dying / 22.0f;
		if (k <= 0.05f) return;
	}
	switch (type) {
		case 0: Blob(s, k, 0); break;
		case 9: Blob(s, k * 1.1f, 1); break;
		case 1: Crawler(s, k); break;
		case 2: Orb(s, k); break;
		case 3: Walker(s, k, deaths); break;
		case 4: TriArm(s, k); break;
		case 5: Spores(s, k); break;
		case 6: Tadpole(s, k, deaths); break;
		case 7: Gear(s, k); break;
		case 8: Watcher(s, k, deaths); break;
		case 10: Clawed(s, k, deaths); break;
		default: Blob(s, k, 0); break;
	}
}

/* ------------------------------------------------------------------ */
/* psi crystals                                                          */
/* ------------------------------------------------------------------ */

void MDL_Gem(void *id, float x, float y, int value)
{
	float t = mdl_time + (float)(((size_t)id >> 4) % 100);
	float z = 5.0f + sinf(t * 0.1f) * 1.2f;
	X c = XMul(XT(x, y + 2, z), XRz(t * 0.08f));
	if (value == 31337) {
		/* heart */
		float p = 1.0f + 0.12f * sinf(t * 0.25f);
		Mat m = MT(1.0f, 1.0f, 0.45f, 0.55f, 1.2f, 0.6f);
		X h = XMul(c, XS1(p));
		Part(PRIM_SPHERE, XMul(h, XMul(XT(0, -2.0f, 2.0f), XS1(2.6f))), m);
		Part(PRIM_SPHERE, XMul(h, XMul(XT(0, 2.0f, 2.0f), XS1(2.6f))), m);
		Part(PRIM_CONE, XMul(h, XMul(XT(0, 0, -1.5f), XMul(XRx((float)M_PI), XS(4.2f, 4.2f, 3.2f)))), m);
	} else {
		float sc = value >= 5 ? 1.0f : (value > 1 ? 0.85f : 0.7f);
		float gr, gg, gb;
		if (GFX_GemColour(&gr, &gg, &gb))
			Part(PRIM_OCTA, XMul(c, XS(4.0f * sc, 4.0f * sc, 5.6f * sc)), MT(0.85f, gr, gg, gb, 0.55f, 0.95f));
		else
			Part(PRIM_OCTA, XMul(c, XS(3.0f * sc, 3.0f * sc, 4.3f * sc)), MT(0.92f, 0.9f, 0.97f, 1.0f, 0.75f, 0.95f));
	}
}

/* ------------------------------------------------------------------ */
/* props                                                                  */
/* ------------------------------------------------------------------ */

void MDL_Prop(int tile, int tx, int ty, int fogged)
{
	float x = tx * 32 + 16, y = ty * 32 + 16, t = mdl_time + tx * 7 + ty * 3;
	float g = fogged ? 0.6f : 1.0f;
	X b = XT(x, y, 0);
	switch (tile) {
	case 26: case 27: {
		/* storage chest; lid open once looted */
		Mat wood = M(0.42f * g, 0.25f), band = M(0.85f * g, 0.7f);
		Part(PRIM_BOX, XMul(b, XMul(XT(0, 2, 5), XS(9, 6.5f, 5))), wood);
		Part(PRIM_BOX, XMul(b, XMul(XT(0, 2, 5), XS(9.3f, 1.0f, 5.2f))), band);
		if (tile == 26) {
			Part(PRIM_BOX, XMul(b, XMul(XT(0, 2, 11.5f), XS(9.4f, 6.9f, 1.8f))), wood);
			Part(PRIM_BOX, XMul(b, XMul(XT(0, 8.6f, 8.5f), XS(1.6f, 0.6f, 2.2f))), band);
		} else {
			X lid = XMul(b, XMul(XT(0, -4.5f, 10), XRx(-1.9f)));
			Part(PRIM_BOX, XMul(lid, XMul(XT(0, 6.9f, 1.8f), XS(9.4f, 6.9f, 1.8f))), wood);
			Part(PRIM_SPHERE, XMul(b, XMul(XT(0, 2, 9), XS(6, 4, 1.5f))), MT(0.95f, 1, 0.9f, 0.6f, 0.4f, 0.9f));
		}
		break;
	}
	case 25: {
		/* checkpoint: a ring of light turning above the pad */
		Mat glow = MT(1.0f * g, 0.7f, 0.9f, 1.0f, 1.0f, 0.4f);
		Part(PRIM_TORUS, XMul(b, XMul(XT(0, 0, 6 + sinf(t * 0.05f) * 1.5f), XMul(XRz(t * 0.03f), XS(10, 10, 4)))), glow);
		Part(PRIM_OCTA, XMul(b, XMul(XT(0, 0, 16 + sinf(t * 0.07f) * 2), XMul(XRz(t * 0.06f), XS(2.5f, 2.5f, 3.5f)))), glow);
		break;
	}
	case 28: case 29: case 30: {
		/* enhancement pads: a crystal for each skill */
		static const float col[3][3] = { {0.6f, 0.8f, 1.0f}, {1.0f, 0.75f, 0.5f}, {0.7f, 1.0f, 0.7f} };
		const float *c = col[tile - 28];
		Part(PRIM_OCTA, XMul(b, XMul(XT(0, 0, 12 + sinf(t * 0.08f) * 2), XMul(XRz(t * 0.05f), XS(3, 3, 5)))),
			MT(0.95f * g, c[0], c[1], c[2], 0.9f, 0.9f));
		break;
	}
	case 31: {
		/* save tile: a slowly turning obelisk */
		Part(PRIM_PYR3, XMul(b, XMul(XT(0, 0, 9), XMul(XRz(t * 0.02f), XS(4, 4, 9)))), M(0.8f * g, 0.9f));
		break;
	}
	case 42: {
		/* artifact pedestal */
		Part(PRIM_CYL, XMul(b, XMul(XT(0, 0, 4), XS(6, 6, 4))), M(0.55f * g, 0.5f));
		Part(PRIM_CYL, XMul(b, XMul(XT(0, 0, 8.6f), XS(7.5f, 7.5f, 0.8f))), M(0.7f * g, 0.6f));
		break;
	}
	case 53: {
		/* compass: a plinth with a spinning gimbal ring and a floating
		   needle that points at the current goal */
		float d1 = 0, d2 = 0, ang;
		int h1 = 0, h2 = 0;
		Mat stone = M(0.45f * g, 0.45f), brass = MT(0.75f * g, 1.0f, 0.8f, 0.45f, 0.0f, 0.95f);
		Mat glow = MT(1.0f, 0.45f, 0.95f, 1.0f, 0.8f, 0.6f);
		CompassTargets(&h1, &d1, &h2, &d2);
		ang = h1 ? d1 : (h2 ? d2 : t * 0.03f);
		Part(PRIM_CYL, XMul(b, XMul(XT(0, 0, 2), XS(9, 9, 2))), stone);
		Part(PRIM_CYL, XMul(b, XMul(XT(0, 0, 5), XS(4, 4, 3))), stone);
		Part(PRIM_TORUS, XMul(b, XMul(XT(0, 0, 14), XMul(XRz(t * 0.03f), XMul(XRx(0.5f + 0.3f * sinf(t * 0.04f)), XS(13, 13, 2.0f))))), brass);
		Part(PRIM_TORUS, XMul(b, XMul(XT(0, 0, 14), XMul(XRz(-t * 0.02f), XMul(XRy(1.2f), XS(11, 11, 1.6f))))), brass);
		{
			/* needle: bright tip toward the goal, dark tail */
			X n = XMul(b, XMul(XT(0, 0, 14 + 0.8f * sinf(t * 0.1f)), XRz(ang)));
			Part(PRIM_CONE, XMul(n, XMul(XT(1.5f, 0, 0), XMul(XRy(1.5708f), XS(2.4f, 1.2f, 11)))), glow);
			Part(PRIM_CONE, XMul(n, XMul(XT(-1.5f, 0, 0), XMul(XRy(-1.5708f), XS(2.0f, 1.0f, 7)))), M(0.2f * g, 0.6f));
			Part(PRIM_SPHERE, XMul(n, XS1(2.0f)), brass);
		}
		break;
	}
	default: break;
	}
}

/* ------------------------------------------------------------------ */
/* bosses                                                                 */
/* ------------------------------------------------------------------ */

/* a thin glowing ring of n tangent segments (the torus primitive scales its
   tube with its radius, so big thin rings are built from pieces) */
static void ThinRing(float x, float y, float z, float r, float th, int n, Mat m)
{
	int i;
	float seg = 6.2831853f * r / n * 0.6f;
	for (i = 0; i < n; i++) {
		float a = i * 6.2831853f / n;
		Part(PRIM_BOX, XMul(XT(x + cosf(a) * r, y + sinf(a) * r, z), XMul(XRz(a + 1.5708f), XS(seg, th, th))), m);
	}
}

void MDL_Compass(float x, float y, int has1, float d1, int has2, float d2)
{
	const float Z = 40.0f;        /* above the walls (30), so nothing hides it */
	float t = mdl_time;
	float pulse = 0.85f + 0.15f * sinf(t * 0.15f);
	Mat ring = MT(1.0f, 0.55f, 0.95f, 1.0f, 0.9f * pulse, 0.3f);
	Mat ring2 = MT(1.0f, 0.35f, 0.7f, 1.0f, 0.45f, 0.3f);
	int i, k;
	GFX_PartNoShadow(1);
	/* outer ring, a faint double, and the ring around the player */
	ThinRing(x, y, Z, 195, 1.6f, 120, ring);
	ThinRing(x, y, Z - 1, 189, 0.9f, 120, ring2);
	ThinRing(x, y, Z, 25, 1.4f, 24, ring);
	/* tick marks spinning slowly on the outer ring */
	for (i = 0; i < 12; i++) {
		float a = i * 0.5235988f + t * 0.004f;
		Part(PRIM_BOX, XMul(XT(x + cosf(a) * 201, y + sinf(a) * 201, Z), XMul(XRz(a), XS(5, 1.2f, 1.2f))), ring);
	}
	for (k = 0; k < 2; k++) {
		float d = k == 0 ? d1 : d2, c = cosf(d), s = sinf(d);
		Mat bead, head;
		if (k == 0 ? !has1 : !has2) continue;
		/* main goal: cyan white; nearest artifact room: gold */
		if (k == 0) { bead = MT(1.0f, 0.5f, 1.0f, 1.0f, 0.8f, 0.4f); head = MT(1.0f, 0.55f, 1.0f, 1.0f, 1.0f * pulse, 0.4f); }
		else { bead = MT(1.0f, 1.0f, 0.7f, 0.25f, 0.7f, 0.4f); head = MT(1.0f, 1.0f, 0.75f, 0.3f, 0.9f * pulse, 0.4f); }
		for (i = 0; i < 26; i++) {
			float r = 32 + i * 7.5f;
			/* a bright pulse travels outward along the arrow */
			float wave = 0.5f + 0.5f * sinf(t * 0.25f - i * 0.6f);
			float sz = 1.8f + 1.4f * wave;
			Mat m = bead;
			m.emis *= 0.6f + 0.8f * wave;
			if (r > 160) break;
			Part(PRIM_SPHERE, XMul(XT(x + c * r, y + s * r, Z), XS1(sz)), m);
		}
		/* arrow head ring and pointer at the rim */
		ThinRing(x + c * 170, y + s * 170, Z, 25, 1.6f, 28, head);
		Part(PRIM_CONE, XMul(XT(x + c * 172, y + s * 172, Z), XMul(XRz(d), XMul(XRy(1.5708f), XS(6, 6, 14)))), head);
	}
	GFX_PartNoShadow(0);
}

/* a glowing bar from a to b */
static void Bar(const float *a, const float *b, float th, Mat m)
{
	float dx = b[0] - a[0], dy = b[1] - a[1], dz = b[2] - a[2];
	float h = sqrtf(dx * dx + dy * dy), len = sqrtf(h * h + dz * dz);
	if (len < 0.01f) return;
	Part(PRIM_BOX, XMul(XT((a[0] + b[0]) * 0.5f, (a[1] + b[1]) * 0.5f, (a[2] + b[2]) * 0.5f),
		XMul(XRz(atan2f(dy, dx)), XMul(XRy(-atan2f(dz, h)), XS(len * 0.5f + th * 0.5f, th, th)))), m);
}

static float Hash1(int n)
{
	n = (n << 13) ^ n;
	return ((n * (n * n * 15731 + 789221) + 1376312589) & 0x7fffffff) / 2147483647.0f;
}

void MDL_Shield(float x, float y, int hp, int maxhp, int recovering)
{
	const int NA = 12, NL = 4;          /* lattice: around, up */
	float t = mdl_time;
	int s_size = hp > 15 ? 15 : hp, belts = hp > 15 ? hp - 15 : 0;
	float k = maxhp > 0 ? (float)hp / maxhp : 0;
	float R = 20 + s_size * 0.9f;       /* the barrier grows with its strength */
	float spin = t * 0.012f;
	float pts[5][14][3];
	int i, j;
	GFX_PartNoShadow(1);
	/* lattice points on a squashed dome; rows alternate (a hex-like mesh) */
	for (j = 0; j <= NL; j++) {
		float ph = j * (1.3f / NL);
		float rr = R * cosf(ph), z = 2 + (R + 14) * sinf(ph);
		for (i = 0; i < NA; i++) {
			float a = (i + (j & 1) * 0.5f) * 6.2831853f / NA + spin;
			pts[j][i][0] = x + cosf(a) * rr;
			pts[j][i][1] = y + sinf(a) * rr;
			pts[j][i][2] = z;
		}
	}
	for (j = 0; j <= NL; j++) {
		for (i = 0; i < NA; i++) {
			int id = j * 31 + i;
			/* an energy wave climbs the dome; weak shields show gaps */
			float wave = 0.5f + 0.5f * sinf(t * 0.18f - j * 1.1f + i * 0.45f);
			float e = (0.15f + 0.4f * wave * wave) * (0.5f + 0.5f * k);
			float th = 0.3f + 0.02f * s_size;
			Mat m;
			if (Hash1(id) > k + 0.35f) continue;
			if (recovering && Hash1(id * 7 + (int)(t * 0.5f)) < 0.25f) e *= 0.2f;
			m = MT(0.7f, 0.45f + 0.25f * wave, 0.7f, 1.0f, e, 0.4f);
			/* ring edge, and the two edges up to the next row */
			if (j < NL) Bar(pts[j][i], pts[j][(i + 1) % NA], th, m);
			if (j < NL) {
				Bar(pts[j][i], pts[j + 1][i], th * 0.8f, m);
				Bar(pts[j][i], pts[j + 1][(i + NA - (j & 1 ? 0 : 1)) % NA], th * 0.8f, m);
			}
			/* bright nodes where the lattice meets */
			if (j > 0 && wave > 0.7f) Part(PRIM_SPHERE, XMul(XT(pts[j][i][0], pts[j][i][1], pts[j][i][2]), XS1(th * 1.6f)),
				MT(1.0f, 0.9f, 0.95f, 1.0f, e * 2.0f, 0.4f));
		}
	}
	/* the base ring where the barrier meets the floor */
	{
		Mat base = MT(0.8f, 0.5f, 0.8f, 1.0f, 0.15f + 0.2f * k, 0.3f);
		int n = 28;
		for (i = 0; i < n; i++) {
			float a0 = i * 6.2831853f / n + spin, a1 = (i + 1) * 6.2831853f / n + spin;
			float p0[3] = { x + cosf(a0) * (R + 1), y + sinf(a0) * (R + 1), 0.6f };
			float p1[3] = { x + cosf(a1) * (R + 1), y + sinf(a1) * (R + 1), 0.6f };
			if (i % 4 == 3) continue;
			Bar(p0, p1, 0.5f, base);
		}
	}
	/* extra layers: tilted rings orbiting the barrier like a gyroscope */
	for (j = 0; j < belts; j++) {
		float rr = R + 3 + j * 1.7f;
		float tilt = 0.08f + 0.2f * Hash1(j * 13 + 5);
		float yaw = Hash1(j * 7 + 1) * 6.2831853f + t * 0.01f * (j & 1 ? 1 : -1);
		float rot = t * (0.03f + 0.01f * (j % 3)) * (j & 1 ? -1 : 1);
		float cz = 3 + (j % 5) * 1.5f;
		int n = 18;
		Mat m = MT(0.8f, j & 1 ? 0.75f : 0.45f, j & 1 ? 0.55f : 0.85f, 1.0f, 0.12f + 0.08f * sinf(t * 0.1f + j), 0.4f);
		float prev[3], first[3];
		for (i = 0; i <= n; i++) {
			float a = i * 6.2831853f / n + rot;
			/* circle in its own plane, tilted about x, then turned */
			float lx = cosf(a) * rr, ly = sinf(a) * rr * cosf(tilt), lz = sinf(a) * rr * sinf(tilt);
			float p[3] = { x + lx * cosf(yaw) - ly * sinf(yaw), y + lx * sinf(yaw) + ly * cosf(yaw), cz + lz * 0.5f };
			if (p[2] < 0.5f) p[2] = 0.5f;
			if (i == 0) memcpy(first, p, sizeof(p));
			else if (i % 3 != 0) Bar(prev, p, 0.25f, m);   /* dashed */
			memcpy(prev, p, sizeof(p));
		}
		(void)first;
	}
	GFX_PartNoShadow(0);
}

void MDL_BossBlob(float x, float y, float r, float z)
{
	Part(PRIM_SPHERE, XMul(XT(x, y + r * 0.3f, z + r * 0.45f), XS(r, r, r * 0.75f)), Goo(0.06f));
}

void MDL_BossCore(int boss, float x, float y, float r)
{
	float t = mdl_time;
	X c = XT(x, y + r * 0.3f, r * 0.9f);
	switch (boss) {
	case 0: case 1:
		Part(PRIM_SPHERE, XMul(c, XS1(r * 0.7f)), Goo(0.05f));
		Eyes(c, r * 0.55f, r * 0.25f, r * 0.15f, r * 0.14f, 1.0f, 0.4f, 0.3f, 1.0f);
		break;
	case 2:
		Part(PRIM_SPHERE, XMul(c, XS1(r * 0.6f)), M(0.6f, 0.9f));
		Part(PRIM_TORUS, XMul(c, XMul(XRz(t * 0.05f), XS1(r * 0.8f))), Goo(0.08f));
		break;
	default:
		Part(PRIM_OCTA, XMul(c, XMul(XRz(t * 0.04f), XS(r * 0.5f, r * 0.5f, r * 0.8f))), MT(1.0f, 1, 0.9f, 0.9f, 1.0f, 0.9f));
		break;
	}
}
