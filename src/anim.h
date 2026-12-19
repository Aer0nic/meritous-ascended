//
//   anim.h
//
//   Extra 2D sprite animation for enhanced graphics (see anim.c).
//
//   This file is part of Meritous and is distributed under the GNU GPL v3
//   (see gpl.txt).
//

#ifndef ANIM_H
#define ANIM_H

#include <SDL.h>

void ANIM_Tick();   /* once per unpaused game tick */

/* Draws src rect sr centred at (cx, cy) on dst, rotated / scaled / sheared.
   Marks the pixels for the current layer. */
void ANIM_BlitXform(SDL_Surface *src, const SDL_Rect *sr, SDL_Surface *dst, float cx, float cy,
                    float angle, float sx, float sy, float shear);

/* cx, cy: screen centre; wx, wy: world position (for motion tracking) */
void ANIM_DrawEnemy(void *id, int type, int deaths, SDL_Surface *img, const SDL_Rect *sr,
                    SDL_Surface *dst, float cx, float cy, float wx, float wy);

/* sheet: the original player.png; x, y: screen top-left; wx, wy: world */
void ANIM_DrawPlayer(SDL_Surface *sheet, SDL_Surface *dst, int x, int y, int dir, int frm, float wx, float wy);

#endif
