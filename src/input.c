// input.c
//
// Rebindable game controls (two keys per action), saved in meritous.cfg.
//
// This file is part of Meritous (modernised build) and is distributed
// under the GNU General Public License, version 3 or later.

#include <string.h>
#include <ctype.h>
#include "input.h"
#include "touch.h"

SDL_Keycode input_bind[ACT_COUNT][BIND_SLOTS];

static const char *act_names[ACT_COUNT] = {
	"Move up", "Move down", "Move left", "Move right",
	"Charge circuit", "Activate / talk", "Map", "Pause", "Help", "Options"
};

static const char *act_cfg[ACT_COUNT] = {
	"key_up", "key_down", "key_left", "key_right",
	"key_charge", "key_activate", "key_map", "key_pause", "key_help", "key_options"
};

void Input_Defaults()
{
	static const SDL_Keycode def[ACT_COUNT][BIND_SLOTS] = {
		{ SDLK_UP, SDLK_w },
		{ SDLK_DOWN, SDLK_s },
		{ SDLK_LEFT, SDLK_a },
		{ SDLK_RIGHT, SDLK_d },
		{ SDLK_SPACE, 0 },
		{ SDLK_RETURN, SDLK_KP_ENTER },
		{ SDLK_TAB, 0 },
		{ SDLK_p, 0 },
		{ SDLK_h, 0 },
		{ SDLK_o, 0 },
	};
	memcpy(input_bind, def, sizeof(input_bind));
}

int Input_KeyReserved(SDL_Keycode k)
{
	switch (k) {
		case SDLK_ESCAPE:
		case SDLK_F2: case SDLK_F3: case SDLK_F4: case SDLK_F5: case SDLK_F11:
		case SDLK_F6: case SDLK_F7: case SDLK_F8: case SDLK_F10:
		case SDLK_MINUS: case SDLK_EQUALS: case SDLK_PLUS: case SDLK_KP_MINUS: case SDLK_KP_PLUS:
			return 1;
		default:
			return 0;
	}
}

static int BoundAction(SDL_Keycode k)
{
	int a, s;
	if (k == 0) return ACT_NONE;
	for (a = 0; a < ACT_COUNT; a++)
		for (s = 0; s < BIND_SLOTS; s++)
			if (input_bind[a][s] == k) return a;
	return ACT_NONE;
}

int Input_ActionForKey(SDL_Keycode k)
{
	int a = BoundAction(k);
	if (a != ACT_NONE) return a;
	switch (k) {
		case SDLK_UP: return ACT_UP;
		case SDLK_DOWN: return ACT_DOWN;
		case SDLK_LEFT: return ACT_LEFT;
		case SDLK_RIGHT: return ACT_RIGHT;
		case SDLK_RETURN: case SDLK_KP_ENTER: return ACT_ACTIVATE;
		default: return ACT_NONE;
	}
}

void Input_Bind(int action, int slot, SDL_Keycode k)
{
	int a, s;
	if (action < 0 || action >= ACT_COUNT || slot < 0 || slot >= BIND_SLOTS) return;
	if (k != 0) {
		for (a = 0; a < ACT_COUNT; a++)
			for (s = 0; s < BIND_SLOTS; s++)
				if (input_bind[a][s] == k) input_bind[a][s] = 0;
	}
	input_bind[action][slot] = k;
}

const char *Input_ActionName(int action)
{
	if (action < 0 || action >= ACT_COUNT) return "";
	return act_names[action];
}

const char *Input_KeyLabel(SDL_Keycode k)
{
	static char buf[4][32];
	static int n = 0;
	const char *name;
	char *out;
	int i;

	if (k == 0) return "---";
	if (k == SDLK_RETURN) return "ENTER";
	if (k == SDLK_KP_ENTER) return "KP ENTER";
	name = SDL_GetKeyName(k);
	if (!name || !name[0]) return "?";
	out = buf[n];
	n = (n + 1) % 4;
	for (i = 0; name[i] && i < 31; i++) out[i] = toupper((unsigned char)name[i]);
	out[i] = 0;
	return out;
}

const char *Input_ActionKeyLabel(int action)
{
	int s;
	const char *t;
	if (action < 0 || action >= ACT_COUNT) return "?";
	if ((t = Touch_ActionLabel(action)) != NULL) return t;   /* on-screen button name */
	for (s = 0; s < BIND_SLOTS; s++)
		if (input_bind[action][s]) return Input_KeyLabel(input_bind[action][s]);
	return "---";
}

/* value is "Name" or "Name1, Name2" using SDL key names; "none" = unbound */
int Input_ParseCfg(const char *key, const char *value)
{
	int a, s = 0;
	char tmp[128], *p, *tok;

	for (a = 0; a < ACT_COUNT; a++)
		if (!strcmp(key, act_cfg[a])) break;
	if (a == ACT_COUNT) return 0;

	strncpy(tmp, value, sizeof(tmp) - 1);
	tmp[sizeof(tmp) - 1] = 0;
	for (s = 0; s < BIND_SLOTS; s++) input_bind[a][s] = 0;

	s = 0;
	p = tmp;
	while (s < BIND_SLOTS && (tok = strtok(p, ",")) != NULL) {
		SDL_Keycode k;
		char *e;
		p = NULL;
		while (*tok == ' ') tok++;
		e = tok + strlen(tok);
		while (e > tok && (e[-1] == ' ' || e[-1] == '\n' || e[-1] == '\r')) *--e = 0;
		if (!strcmp(tok, "none") || !tok[0]) { s++; continue; }
		k = SDL_GetKeyFromName(tok);
		if (k != SDLK_UNKNOWN && !Input_KeyReserved(k)) input_bind[a][s] = k;
		s++;
	}
	return 1;
}

void Input_WriteCfg(FILE *f)
{
	int a, s;
	for (a = 0; a < ACT_COUNT; a++) {
		fprintf(f, "%s = ", act_cfg[a]);
		for (s = 0; s < BIND_SLOTS; s++) {
			fprintf(f, "%s%s", s ? ", " : "", input_bind[a][s] ? SDL_GetKeyName(input_bind[a][s]) : "none");
		}
		fprintf(f, "\n");
	}
}
