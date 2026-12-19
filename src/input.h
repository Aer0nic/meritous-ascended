// input.h
//
// Rebindable game controls (two keys per action), saved in meritous.cfg.
//
// This file is part of Meritous (modernised build) and is distributed
// under the GNU General Public License, version 3 or later.

#ifndef INPUT_H
#define INPUT_H

#include <stdio.h>
#include <SDL.h>

enum {
	ACT_UP,
	ACT_DOWN,
	ACT_LEFT,
	ACT_RIGHT,
	ACT_CHARGE,
	ACT_ACTIVATE,
	ACT_MAP,
	ACT_PAUSE,
	ACT_HELP,
	ACT_OPTIONS,
	ACT_COUNT
};

#define ACT_NONE (-1)
#define BIND_SLOTS 2

extern SDL_Keycode input_bind[ACT_COUNT][BIND_SLOTS];

void Input_Defaults();

/* Which action a key triggers in gameplay. Arrow keys and Enter fall back
   to movement / activate when they are not bound to anything else, so the
   menus can always be driven. */
int Input_ActionForKey(SDL_Keycode k);

/* Keys that can't be bound: Escape (menus / quit) and the graphics hotkeys. */
int Input_KeyReserved(SDL_Keycode k);

/* Binds k to (action, slot), removing it from any other action first. */
void Input_Bind(int action, int slot, SDL_Keycode k);

const char *Input_ActionName(int action);
/* Display name for a key, e.g. "ENTER", "SPACE", "W"; "---" when unbound. */
const char *Input_KeyLabel(SDL_Keycode k);
/* Label of the first key bound to an action (for "Press X to ..." texts). */
const char *Input_ActionKeyLabel(int action);

/* Config file hooks (called by GFX_LoadConfig / GFX_SaveConfig). */
int Input_ParseCfg(const char *key, const char *value);
void Input_WriteCfg(FILE *f);

#endif
