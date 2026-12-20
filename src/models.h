//
//   models.h
//
//   Procedural, animated 3D models for the 3D renderer (enhanced graphics
//   with "3D models" on). Built every frame from primitives (gfx.h
//   GFX_PushPart); animation follows each creature's movement.
//
//   This file is part of Meritous and is distributed under the GNU GPL v3
//   (see gpl.txt).
//

#ifndef MODELS_H
#define MODELS_H

void MDL_Tick();      /* once per unpaused game tick (animation clock) */

/* wx, wy: the player's sprite top-left in world pixels (player_x, player_y).
   dir: 0 up, 1 down, 2 right, 3 left. charge: 0..1 psi circuit charge. */
void MDL_Player(float wx, float wy, int dir, float charge);

/* x, y: creature centre (world pixels); size: sprite frame size. */
void MDL_Enemy(void *id, int type, float x, float y, int size, int deaths, int lives,
               int dying, float fade);

void MDL_Gem(void *id, float x, float y, int value);

/* Floor props for special tiles (chests, checkpoints, pads, pedestals). */
void MDL_Prop(int tile, int tx, int ty, int fogged);

/* Bosses: a dark body blob, and glowing faces / cores. */
void MDL_BossBlob(float x, float y, float r, float z);
/* The compass overlay (standing on a compass tile) as glowing 3D models
   floating above the walls: a ring around the player and beaded arrows
   toward the targets (angles in radians, as CompassTargets gives them). */
void MDL_Compass(float x, float y, int has1, float d1, int has2, float d2);
/* The reflect shield as a 3D psionic barrier around (x, y): a lattice dome
   that thins out and breaks up as hp drops, plus an orbiting ring for each
   layer above 15. */
void MDL_Shield(float x, float y, int hp, int maxhp, int recovering);
void MDL_BossCore(int boss, float x, float y, float r);

#endif
