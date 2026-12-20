//
//   autoplay.h
//
//   This file is part of Meritous Ascended (GPL v3 or later, see gpl.txt).
//
//   The autoplay bot: plays the game toward a goal in a chosen style.
//

#ifndef AUTOPLAY_H
#define AUTOPLAY_H

enum { AP_GOAL_FINISH, AP_GOAL_EXPLORE, AP_GOAL_UPGRADES, AP_GOAL_ENEMIES, AP_GOAL_ARTIFACTS, AP_GOAL_COUNT };
enum { AP_AGGRESSIVE, AP_BALANCED, AP_EXPLORATORY, AP_STYLE_COUNT };

extern const char *ap_goal_names[AP_GOAL_COUNT];
extern const char *ap_goal_help[AP_GOAL_COUNT];
extern const char *ap_style_names[AP_STYLE_COUNT];
extern const char *ap_style_help[AP_STYLE_COUNT][2];

/* once per gameplay frame, after the input is read: drives the keys */
void Autoplay_Frame();
/* F10 / the options menu */
void Autoplay_Set(int on);
int  Autoplay_On();
/* forget plans and maps (new game, loaded game) */
void Autoplay_Reset();
/* status line above the bottom bar */
void Autoplay_DrawHUD();

/* ---- what the bot can see (demon.c) ---- */
typedef struct {
	float x, y, vx, vy;
	int laser;              /* 1: a beam from (x, y) to (ex, ey)         */
	float ex, ey;
	int on_in, off_in;      /* beam: frames until it fires / stops       */
	int invuln;             /* not cleared by a circuit release          */
	float dir, turn;        /* beam: direction, turn per frame (>10: homes in) */
	int dmg;                /* beam: shield layers it costs              */
} APBullet;
typedef struct { int x, y, str, fire_in; } APEnemy;   /* fire_in: frames to its next shot */

int AP_GetBullets(APBullet *out, int max);
int AP_GetEnemies(APEnemy *out, int max, int room);
int AP_GetGems(int *xy, int max, int room);
int AP_GemCount(int room);

#endif
