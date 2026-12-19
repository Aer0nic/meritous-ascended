//
//   fx.h
//
//   Game-side visual effects: particles, light sources, screen shake,
//   shockwaves. Feeds the renderer in gfx.c.
//
//   This file is part of Meritous and is distributed under the GNU GPL v3
//   (see gpl.txt).
//

#ifndef FX_H
#define FX_H

void FX_Reset();
void FX_Update();          /* once per (unpaused) game tick */
void FX_SubmitWorld();     /* once per gameplay frame, before the UI is drawn */

void FX_TitleUpdate();
void FX_SubmitTitle();

void FX_Shake(float amount);
void FX_Shockwave(float x, float y, float max_r, float speed, float strength);
void FX_FlashLight(float x, float y, float radius, float r, float g, float b, int life);

void FX_EnemyDeath(int x, int y, int size, int final_death);
void FX_BulletPop(float x, float y, int type);
void FX_Sparkle(int x, int y, int n);
void FX_BossHit(int x, int y);
void FX_NoteEnemy(int x, int y, int size, int type);   /* a monster was drawn (auras) */

/* Checkpoint teleport animation. FX_TeleportBegin returns 0 (and does
   nothing) when effects are off; the caller then jumps instantly. */
int  FX_TeleportBegin(int dest_x, int dest_y);
int  FX_TeleportActive();
int  FX_TeleportCamera(int *cx, int *cy);

#endif
