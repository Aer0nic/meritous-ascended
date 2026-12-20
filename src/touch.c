//
//   touch.c
//
//   On-screen touch controls (a floating stick and buttons) and game
//   controller support. Everything is turned into key events with an SDL
//   event filter, so the menus and the game read them like a keyboard.
//
//   Copyright 2007, 2008 Lancer-X/ASCEAI (original game)
//   This file is part of Meritous and is distributed under the GNU GPL v3
//   (see gpl.txt).
//

#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <math.h>
#include <SDL.h>
#include "touch.h"
#include "input.h"
#include "gfx.h"

int touch_visible = 0;
int touch_gameplay = 0;
Uint32 touch_menu_event = 0;
int ui_big = 0;
int touch_auto_button = 0;

/* events we push carry this window id so the filter lets them through */
#define SYNTH_WINDOW 0x7A0C4u

/* sources that can hold a key down */
#define SRC_STICK   0x01
#define SRC_BUTTON  0x02
#define SRC_PAD     0x04
#define SRC_AXIS    0x08
#define SRC_TRIGGER 0x10

/* ------------------------------------------------------------------ */
/* layout, in units of the window height (x runs 0..aspect)             */
/* ------------------------------------------------------------------ */

enum { B_CHARGE, B_USE, B_MAP, B_PAUSE, B_HELP, B_AUTO, N_BUTTONS };
#define ACT_AUTO (-1)      /* the AUTO button: F10, the autoplay toggle */
#define BUTTON_SHOWN(i) ((i) != B_AUTO || touch_auto_button)

typedef struct { int act; float x, y, r; const char *label; } Button;

static float aspect = 2.0f;
static Button buttons[N_BUTTONS];

#define STICK_R    0.15f
#define STICK_RX   0.24f
#define STICK_RY   0.70f

static void Layout()
{
	float a = aspect;
	Button b[N_BUTTONS] = {
		{ ACT_CHARGE,   a - 0.21f, 0.70f, 0.13f,  "PSI" },
		{ ACT_ACTIVATE, a - 0.47f, 0.82f, 0.085f, "USE" },
		/* below the HUD bar that runs along the top of the screen */
		{ ACT_MAP,      a - 0.08f, 0.19f, 0.065f, "MAP" },
		{ ACT_PAUSE,    a - 0.08f, 0.37f, 0.065f, "II"  },
		{ ACT_HELP,     a - 0.24f, 0.19f, 0.065f, "?"   },
		{ ACT_AUTO,     a - 0.24f, 0.37f, 0.065f, "AUTO" },
	};
	memcpy(buttons, b, sizeof(b));
}

/* ------------------------------------------------------------------ */
/* state                                                                */
/* ------------------------------------------------------------------ */

static SDL_mutex *lock = NULL;

#define MAX_FINGERS 10
typedef struct { SDL_FingerID id; int used; int target; int item; float x, y; Uint32 t0; } Finger;  /* target: 0 stick, 1+n button n, -2 menu item, -3 free (pinch) */
#define T_MENU (-2)
#define T_FREE (-3)
/* pinch zoom: two free fingers; a stick finger that is joined by another
   one within PINCH_MS turns into a pinch too */
#define PINCH_MS 300
static float pinch_d = 0;

/* menu items: registered while a frame is drawn, live from the next present */
#define MAX_ITEMS 32
typedef struct { int id, x, y, w, h; } Item;
static Item items_pending[MAX_ITEMS], items[MAX_ITEMS];
static int n_pending = 0, n_items = 0;
static int view_x = 0, view_y = 0, view_w = 1, view_h = 1, view_sw = 640, view_sh = 480;
static int draw_w = 1, draw_h = 1;

/* window-normalised point -> game pixels; returns the item under it or -1 */
static int FillWidgets(TouchWidget *w, int dh);
static int ItemAt(float nx, float ny, int *gx, int *gy)
{
	int i;
	float px = nx * draw_w, py = ny * draw_h;
	*gx = (int)((px - view_x) * view_sw / view_w);
	*gy = (int)((py - view_y) * view_sh / view_h);
	for (i = n_items - 1; i >= 0; i--) {
		if (*gx >= items[i].x && *gx < items[i].x + items[i].w &&
		    *gy >= items[i].y && *gy < items[i].y + items[i].h) return items[i].id;
	}
	return -1;
}
static Finger fingers[MAX_FINGERS];

static int stick_on = 0;
static float stick_ox = STICK_RX, stick_oy = STICK_RY, stick_kx = 0, stick_ky = 0;
static int button_down[N_BUTTONS];

#define MAX_HELD 16
typedef struct { SDL_Keycode k; int src; } Held;
static Held held[MAX_HELD];

/* events decided under the lock, pushed after it is released */
#define MAX_PENDING 32
typedef struct { SDL_Keycode k; int down; } Pending;

typedef struct { Pending ev[MAX_PENDING]; int n; } Queue;

static void Push(Queue *q, SDL_Keycode k, int down)
{
	if (q->n < MAX_PENDING) {
		q->ev[q->n].k = k;
		q->ev[q->n].down = down;
		q->n++;
	}
}

static void Flush(Queue *q)
{
	int i;
	for (i = 0; i < q->n; i++) {
		SDL_Event e;
		memset(&e, 0, sizeof(e));
		e.type = q->ev[i].down ? SDL_KEYDOWN : SDL_KEYUP;
		e.key.windowID = SYNTH_WINDOW;
		e.key.state = q->ev[i].down ? SDL_PRESSED : SDL_RELEASED;
		e.key.keysym.sym = q->ev[i].k;
		e.key.keysym.scancode = SDL_GetScancodeFromKey(q->ev[i].k);
		e.key.timestamp = SDL_GetTicks();
		SDL_PushEvent(&e);
	}
	q->n = 0;
}

/* Reference-counted key hold: the key goes down when the first source
   holds it and up when the last one lets go. */
static void Hold(Queue *q, SDL_Keycode k, int src, int on)
{
	int i, slot = -1, free_slot = -1;
	if (k == SDLK_UNKNOWN) return;
	for (i = 0; i < MAX_HELD; i++) {
		if (held[i].src && held[i].k == k) slot = i;
		if (!held[i].src && free_slot < 0) free_slot = i;
	}
	if (on) {
		if (slot >= 0) {
			held[slot].src |= src;
		} else if (free_slot >= 0) {
			held[free_slot].k = k;
			held[free_slot].src = src;
			Push(q, k, 1);
		}
	} else if (slot >= 0 && (held[slot].src & src)) {
		held[slot].src &= ~src;
		if (!held[slot].src) Push(q, k, 0);
	}
}

static void ReleaseAll(Queue *q)
{
	int i;
	for (i = 0; i < MAX_HELD; i++) {
		if (held[i].src) {
			held[i].src = 0;
			Push(q, held[i].k, 0);
		}
	}
	memset(fingers, 0, sizeof(fingers));
	memset(button_down, 0, sizeof(button_down));
	stick_on = 0;
	stick_kx = stick_ky = 0;
}

static SDL_Keycode KeyFor(int act)
{
	if (act == ACT_AUTO) return SDLK_F10;
	switch (act) {
		case ACT_UP: return SDLK_UP;
		case ACT_DOWN: return SDLK_DOWN;
		case ACT_LEFT: return SDLK_LEFT;
		case ACT_RIGHT: return SDLK_RIGHT;
		case ACT_ACTIVATE: return SDLK_RETURN;
	}
	if (input_bind[act][0] != SDLK_UNKNOWN) return input_bind[act][0];
	if (input_bind[act][1] != SDLK_UNKNOWN) return input_bind[act][1];
	switch (act) {
		case ACT_CHARGE: return SDLK_SPACE;
		case ACT_MAP: return SDLK_TAB;
		case ACT_PAUSE: return SDLK_p;
		case ACT_HELP: return SDLK_h;
	}
	return SDLK_UNKNOWN;
}

/* ------------------------------------------------------------------ */
/* touch                                                                */
/* ------------------------------------------------------------------ */

static void StickDirs(Queue *q)
{
	float m = sqrtf(stick_kx * stick_kx + stick_ky * stick_ky);
	int up = 0, dn = 0, lt = 0, rt = 0;
	if (stick_on && m > STICK_R * 0.28f) {
		/* eight 45 degree sectors */
		rt = stick_kx >  0.38f * m;
		lt = stick_kx < -0.38f * m;
		dn = stick_ky >  0.38f * m;
		up = stick_ky < -0.38f * m;
	}
	Hold(q, KeyFor(ACT_UP), SRC_STICK, up);
	Hold(q, KeyFor(ACT_DOWN), SRC_STICK, dn);
	Hold(q, KeyFor(ACT_LEFT), SRC_STICK, lt);
	Hold(q, KeyFor(ACT_RIGHT), SRC_STICK, rt);
}

static void StickMove(float x, float y)
{
	float dx = x - stick_ox, dy = y - stick_oy;
	float m = sqrtf(dx * dx + dy * dy);
	if (m > STICK_R) {
		dx *= STICK_R / m;
		dy *= STICK_R / m;
	}
	stick_kx = dx;
	stick_ky = dy;
}

static int HitButton(float x, float y)
{
	int i, best = -1;
	float bd = 1e9f;
	for (i = 0; i < N_BUTTONS; i++) {
		float dx = x - buttons[i].x, dy = y - buttons[i].y;
		if (!BUTTON_SHOWN(i)) continue;
		float d = sqrtf(dx * dx + dy * dy);
		if (d < buttons[i].r * 1.35f && d < bd) {
			bd = d;
			best = i;
		}
	}
	return best;
}

static void ButtonUpdate(Queue *q, int b)
{
	int i, on = 0;
	for (i = 0; i < MAX_FINGERS; i++) {
		if (fingers[i].used && fingers[i].target == 1 + b) on = 1;
	}
	button_down[b] = on;
	Hold(q, KeyFor(buttons[b].act), SRC_BUTTON, on);
}

static void StickRelease(Queue *q)
{
	stick_on = 0;
	stick_kx = stick_ky = 0;
	stick_ox = STICK_RX;
	stick_oy = STICK_RY;
	StickDirs(q);
}

/* the two free fingers, or -1 */
static int PinchPair(int *a, int *b)
{
	int i, n = 0;
	for (i = 0; i < MAX_FINGERS; i++) {
		if (fingers[i].used && fingers[i].target == T_FREE) {
			if (n == 0) *a = i; else if (n == 1) *b = i;
			n++;
		}
	}
	return n == 2;
}

static float PinchDist(int a, int b)
{
	float dx = fingers[a].x - fingers[b].x, dy = fingers[a].y - fingers[b].y;
	return sqrtf(dx * dx + dy * dy);
}

static void TouchEvent(Queue *q, SDL_Event *e)
{
	float x = e->tfinger.x * aspect, y = e->tfinger.y;
	int i, f = -1, gx, gy;

	for (i = 0; i < MAX_FINGERS; i++) {
		if (fingers[i].used && fingers[i].id == e->tfinger.fingerId) f = i;
	}

	if (e->type == SDL_FINGERDOWN) {
		int b;
		touch_visible = 1;
		if (f < 0) {
			for (i = 0; i < MAX_FINGERS; i++) if (!fingers[i].used) { f = i; break; }
			if (f < 0) return;
		}
		fingers[f].used = 1;
		fingers[f].id = e->tfinger.fingerId;
		fingers[f].x = x;
		fingers[f].y = y;
		fingers[f].t0 = SDL_GetTicks();
		b = HitButton(x, y);
		if (b >= 0) {
			fingers[f].target = 1 + b;
			ButtonUpdate(q, b);
		} else if (n_items > 0 && (fingers[f].item = ItemAt(e->tfinger.x, e->tfinger.y, &gx, &gy)) >= 0) {
			fingers[f].target = T_MENU;
		} else if (x < aspect * 0.5f && !stick_on) {
			/* floating stick: it appears where the thumb lands */
			fingers[f].target = 0;
			stick_on = 1;
			stick_ox = x;
			stick_oy = y;
			if (stick_ox < STICK_R) stick_ox = STICK_R;
			if (stick_oy > 1.0f - STICK_R) stick_oy = 1.0f - STICK_R;
			if (stick_oy < STICK_R) stick_oy = STICK_R;
			StickMove(x, y);
			StickDirs(q);
		} else {
			/* free finger: the second one makes a pinch. A stick placed
			   just before counts as the first finger of the pinch. */
			int a = 0, c = 0;
			fingers[f].target = T_FREE;
			for (i = 0; i < MAX_FINGERS; i++) {
				if (i != f && fingers[i].used && fingers[i].target == 0 &&
				    SDL_GetTicks() - fingers[i].t0 < PINCH_MS) {
					fingers[i].target = T_FREE;
					StickRelease(q);
				}
			}
			pinch_d = PinchPair(&a, &c) ? PinchDist(a, c) : 0;
		}
		return;
	}
	if (f < 0) return;
	if (e->type == SDL_FINGERMOTION) {
		fingers[f].x = x;
		fingers[f].y = y;
		if (fingers[f].target == 0) {
			StickMove(x, y);
			StickDirs(q);
		} else if (fingers[f].target == T_FREE) {
			int a = 0, c = 0;
			if (PinchPair(&a, &c)) {
				float d = PinchDist(a, c);
				if (pinch_d > 0.02f && d > 0.02f) GFX_PinchZoom(d / pinch_d);
				pinch_d = d;
			}
		}
		return;
	}
	/* SDL_FINGERUP */
	fingers[f].used = 0;
	if (fingers[f].target == T_MENU) {
		/* a tap: down and up on the same item */
		if (ItemAt(e->tfinger.x, e->tfinger.y, &gx, &gy) == fingers[f].item && touch_menu_event) {
			SDL_Event u;
			memset(&u, 0, sizeof(u));
			u.type = touch_menu_event;
			u.user.code = fingers[f].item;
			u.user.data1 = (void *)(intptr_t)gx;
			u.user.data2 = (void *)(intptr_t)gy;
			SDL_PushEvent(&u);
		}
	} else if (fingers[f].target == 0) {
		StickRelease(q);
	} else if (fingers[f].target == T_FREE) {
		pinch_d = 0;
	} else {
		ButtonUpdate(q, fingers[f].target - 1);
	}
}

/* ------------------------------------------------------------------ */
/* game controllers                                                     */
/* ------------------------------------------------------------------ */

static int axis_x = 0, axis_y = 0;

static void PadButton(Queue *q, int button, int on)
{
	SDL_Keycode k = SDLK_UNKNOWN;
	switch (button) {
		case SDL_CONTROLLER_BUTTON_DPAD_UP: k = KeyFor(ACT_UP); break;
		case SDL_CONTROLLER_BUTTON_DPAD_DOWN: k = KeyFor(ACT_DOWN); break;
		case SDL_CONTROLLER_BUTTON_DPAD_LEFT: k = KeyFor(ACT_LEFT); break;
		case SDL_CONTROLLER_BUTTON_DPAD_RIGHT: k = KeyFor(ACT_RIGHT); break;
		case SDL_CONTROLLER_BUTTON_A: k = KeyFor(ACT_ACTIVATE); break;
		case SDL_CONTROLLER_BUTTON_X:
		case SDL_CONTROLLER_BUTTON_RIGHTSHOULDER: k = KeyFor(ACT_CHARGE); break;
		case SDL_CONTROLLER_BUTTON_Y: k = KeyFor(ACT_MAP); break;
		case SDL_CONTROLLER_BUTTON_START: k = KeyFor(ACT_PAUSE); break;
		case SDL_CONTROLLER_BUTTON_LEFTSHOULDER: k = KeyFor(ACT_HELP); break;
		case SDL_CONTROLLER_BUTTON_B:
		case SDL_CONTROLLER_BUTTON_BACK: k = SDLK_ESCAPE; break;
	}
	Hold(q, k, SRC_PAD, on);
}

static void PadAxis(Queue *q, int axis, int v)
{
	if (axis == SDL_CONTROLLER_AXIS_LEFTX || axis == SDL_CONTROLLER_AXIS_LEFTY) {
		int *a = (axis == SDL_CONTROLLER_AXIS_LEFTX) ? &axis_x : &axis_y;
		int d = *a;
		/* hysteresis: engage at 16000, release below 11000 */
		if (v > 16000) d = 1;
		else if (v < -16000) d = -1;
		else if (v > -11000 && v < 11000) d = 0;
		*a = d;
		if (axis == SDL_CONTROLLER_AXIS_LEFTX) {
			Hold(q, KeyFor(ACT_LEFT), SRC_AXIS, d < 0);
			Hold(q, KeyFor(ACT_RIGHT), SRC_AXIS, d > 0);
		} else {
			Hold(q, KeyFor(ACT_UP), SRC_AXIS, d < 0);
			Hold(q, KeyFor(ACT_DOWN), SRC_AXIS, d > 0);
		}
	} else if (axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT || axis == SDL_CONTROLLER_AXIS_TRIGGERLEFT) {
		static int trig[2];
		int i = (axis == SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
		if (v > 14000) trig[i] = 1;
		else if (v < 8000) trig[i] = 0;
		Hold(q, KeyFor(ACT_CHARGE), SRC_TRIGGER, trig[0] || trig[1]);
	}
}

/* ------------------------------------------------------------------ */
/* the filter                                                           */
/* ------------------------------------------------------------------ */

static int SDLCALL Filter(void *data, SDL_Event *e)
{
	Queue q;
	int keep = 1;
	(void)data;

	if ((e->type == SDL_KEYDOWN || e->type == SDL_KEYUP) && e->key.windowID == SYNTH_WINDOW) {
		return 1;
	}
	if (touch_menu_event && e->type == touch_menu_event) return 1;
	q.n = 0;
	SDL_LockMutex(lock);
	switch (e->type) {
		case SDL_FINGERDOWN:
		case SDL_FINGERMOTION:
		case SDL_FINGERUP:
			TouchEvent(&q, e);
			break;
		case SDL_KEYDOWN:
		case SDL_KEYUP:
			if (e->key.keysym.sym == SDLK_AC_BACK) {
				/* Android back: Escape (close map / quit prompt / leave menus) */
				Push(&q, SDLK_ESCAPE, e->type == SDL_KEYDOWN);
				keep = 0;
			} else if (e->type == SDL_KEYDOWN && e->key.keysym.sym != SDLK_VOLUMEUP
			           && e->key.keysym.sym != SDLK_VOLUMEDOWN && e->key.keysym.sym != SDLK_AUDIOMUTE) {
				touch_visible = 0;
			}
			break;
		case SDL_CONTROLLERDEVICEADDED:
			SDL_GameControllerOpen(e->cdevice.which);
			break;
		case SDL_CONTROLLERBUTTONDOWN:
		case SDL_CONTROLLERBUTTONUP:
			if (e->type == SDL_CONTROLLERBUTTONDOWN) touch_visible = 0;
			PadButton(&q, e->cbutton.button, e->type == SDL_CONTROLLERBUTTONDOWN);
			break;
		case SDL_CONTROLLERAXISMOTION:
			PadAxis(&q, e->caxis.axis, e->caxis.value);
			break;
		case SDL_APP_WILLENTERBACKGROUND:
			/* let go of everything, and pause a running game */
			ReleaseAll(&q);
			if (touch_gameplay) {
				Push(&q, KeyFor(ACT_PAUSE), 1);
				Push(&q, KeyFor(ACT_PAUSE), 0);
			}
			break;
	}
	SDL_UnlockMutex(lock);
	Flush(&q);
	return keep;
}

/* ------------------------------------------------------------------ */
/* public                                                               */
/* ------------------------------------------------------------------ */

void Touch_Init()
{
	int i;
	lock = SDL_CreateMutex();
	Layout();
	touch_menu_event = SDL_RegisterEvents(1);
	if (touch_menu_event == (Uint32)-1) touch_menu_event = 0;
#ifdef __ANDROID__
	touch_visible = 1;
	ui_big = 1;
#endif
	if (getenv("MERITOUS_TOUCH")) { touch_visible = 1; ui_big = 1; }
	SDL_SetEventFilter(Filter, NULL);
	for (i = 0; i < SDL_NumJoysticks(); i++) {
		if (SDL_IsGameController(i)) SDL_GameControllerOpen(i);
	}
}

int Touch_Frame(TouchWidget *w, int dw, int dh)
{
	static Uint32 rep_start = 0, rep_next = 0;
	static SDL_Keycode rep_key[4];
	Queue q;
	int n = 0, i, nrep = 0;
	Uint32 now = SDL_GetTicks();

	q.n = 0;
	SDL_LockMutex(lock);
	draw_w = dw > 0 ? dw : 1;
	draw_h = dh > 0 ? dh : 1;
	memcpy(items, items_pending, sizeof(Item) * n_pending);
	n_items = n_pending;
	n_pending = 0;
	if (dh > 0 && fabsf((float)dw / dh - aspect) > 0.001f) {
		aspect = (float)dw / dh;
		Layout();
	}

	/* auto-repeat held directions in menus (they ignore key repeats) */
	if (!touch_gameplay) {
		for (i = 0; i < MAX_HELD; i++) {
			SDL_Keycode k = held[i].k;
			if (held[i].src && (k == SDLK_UP || k == SDLK_DOWN || k == SDLK_LEFT || k == SDLK_RIGHT)) {
				if (nrep < 4) rep_key[nrep++] = k;
			}
		}
	}
	if (nrep == 0) {
		rep_start = 0;
	} else if (rep_start == 0) {
		rep_start = now;
		rep_next = now + 380;
	} else if ((Sint32)(now - rep_next) >= 0) {
		rep_next = now + 120;
		for (i = 0; i < nrep; i++) {
			Push(&q, rep_key[i], 0);
			Push(&q, rep_key[i], 1);
		}
	}

	n = FillWidgets(w, dh);
	SDL_UnlockMutex(lock);
	Flush(&q);
	return n;
}

/* Widget geometry only (for screenshots at another size). */
int Touch_Widgets(TouchWidget *w, int dw, int dh)
{
	int n;
	(void)dw;
	SDL_LockMutex(lock);
	n = FillWidgets(w, dh);
	SDL_UnlockMutex(lock);
	return n;
}

static int FillWidgets(TouchWidget *w, int dh)
{
	int n = 0, i;
	float s;
	if (touch_visible && w) {
		s = (float)dh;
		w[n].kind = TW_STICK;
		w[n].x = stick_ox * s;
		w[n].y = stick_oy * s;
		w[n].r = STICK_R * s;
		w[n].kx = stick_kx * s;
		w[n].ky = stick_ky * s;
		w[n].pressed = stick_on;
		w[n].alpha = stick_on ? 0.9f : 0.5f;
		w[n].label[0] = 0;
		n++;
		for (i = 0; i < N_BUTTONS && n < TOUCH_MAX_WIDGETS; i++) {
			if (!BUTTON_SHOWN(i)) continue;
			w[n].kind = TW_BUTTON;
			w[n].x = buttons[i].x * s;
			w[n].y = buttons[i].y * s;
			w[n].r = buttons[i].r * s;
			w[n].kx = w[n].ky = 0;
			w[n].pressed = button_down[i];
			w[n].alpha = button_down[i] ? 0.95f : 0.55f;
			if (i == B_AUTO && touch_auto_button == 2) w[n].alpha = 0.95f;   /* lit while the bot plays */
			strncpy(w[n].label, buttons[i].label, sizeof(w[n].label) - 1);
			w[n].label[sizeof(w[n].label) - 1] = 0;
			n++;
		}
	}
	return n;
}

void Touch_MenuItem(int id, int x, int y, int w, int h)
{
	if (!lock) return;
	SDL_LockMutex(lock);
	if (n_pending < MAX_ITEMS) {
		Item *it = &items_pending[n_pending++];
		it->id = id; it->x = x; it->y = y; it->w = w; it->h = h;
	}
	SDL_UnlockMutex(lock);
}

void Touch_SetView(int vx, int vy, int vw, int vh, int sw, int sh)
{
	if (!lock) return;
	SDL_LockMutex(lock);
	view_x = vx; view_y = vy;
	view_w = vw > 0 ? vw : 1; view_h = vh > 0 ? vh : 1;
	view_sw = sw; view_sh = sh;
	SDL_UnlockMutex(lock);
}

const char *Touch_ActionLabel(int action)
{
	int i;
	if (!touch_visible) return NULL;
	for (i = 0; i < N_BUTTONS; i++) {
		if (buttons[i].act == action) return buttons[i].label;
	}
	return NULL;
}
