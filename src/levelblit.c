//
//   levelblit.c
//
//   Copyright 2007, 2008 Lancer-X/ASCEAI
//
//   This file is part of Meritous.
//
//   Meritous is free software: you can redistribute it and/or modify
//   it under the terms of the GNU General Public License as published by
//   the Free Software Foundation, either version 3 of the License, or
//   (at your option) any later version.
//
//   Meritous is distributed in the hope that it will be useful,
//   but WITHOUT ANY WARRANTY; without even the implied warranty of
//   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//   GNU General Public License for more details.
//
//   You should have received a copy of the GNU General Public License
//   along with Meritous.  If not, see <http://www.gnu.org/licenses/>.
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <time.h>
#include <stdint.h>
#include <SDL.h>
#include <SDL_image.h>
#include <assert.h>

#include "mapgen.h"
#include "autoplay.h"
#include "demon.h"
#include "gamemap.h"
#include "tiles.h"
#include "save.h"
#include "help.h"
#include "audio.h"
#include "boss.h"
#include "ending.h"
#include "gfx.h"
#include "fx.h"
#include "input.h"
#include "rando.h"
#include "touch.h"
#include "platform.h"
#include "models.h"
#include "anim.h"
#include "theme.h"

#define PLAYERW 16
#define PLAYERH 24

#define MERITOUS_VERSION "v 1.4"
int RECORDING = 0;
int PLAYBACK = 0;

int expired_ms = 0;
int frame_len = 33;
int WriteBitmaps = 0;
int WB_StartRange = 0;
int WB_EndRange = 1000000;
int training = 0;
int game_paused = 0;
int show_ending = 0;
int voluntary_exit = 0;
int menu_tap = -1, menu_tap_x = 0, menu_tap_y = 0;   /* last tapped menu item (touch) */
int tele_select = 0;
int enter_room_x = 0, enter_room_y = 0;

int agate_knife_loc = -1;

FILE *record_file;
char record_filename[256];

void DrawLevel(int off_x, int off_y, int hide_not_visited, int fog_of_war);
void DrawPlayer(int x, int y, int pl_dir, int pl_frm);
void DrawPlayerGame(int x, int y, int pl_dir, int pl_frm);
void LoadLevel();
void ActivateRoom(int room);
void ActivateEnemies(int room);

void DrawCircuit();
void ReleaseCircuit();
void DrawCircle(int x, int y, int r, unsigned char c);

void DrawArtifacts();

void HandleEvents();

void text_init();
void draw_text(int x, int y, char *str, Uint8 tcol);
void draw_text_s(int x, int y, const char *str, Uint8 tcol, int s);
unsigned char font_data[128][8][8];

void DrawShield();
static void DrawPsiPull();
int PsiPullRadius();          /* demon.c */
void PsiPullRelease(int charge);

int key_held[10] = {0};
int game_running = 1;

int player_x;
int player_y;
int player_dying;
int magic_circuit;
int circuit_range;
int release_range;
int release_x;
int release_y;
int release_str;

int shield_hp;
int shield_recover;
int player_gems;
int checkpoints_found;
int circuit_size;
int first_game;
int player_hp;
int player_lives = 5;
int player_lives_part = 0;

int player_room;
int player_dir;
int player_wlk;
int player_walk_speed;
int wlk_wait;
int circuit_release;
int scroll_home;
int enter_pressed;

int opening_door_x, opening_door_y, opening_door_i = 0, opening_door_n;

int checkpoint_x;
int checkpoint_y;

int explored = 0;
//#define DEBUG_STATS 1

int artifacts[12];
SDL_Surface *artifact_spr = NULL;

int player_shield;
int circuit_fillrate;
int circuit_recoverrate;

int scroll_x, scroll_y;

int map_enabled;

int prv_player_room;

int specialmessage;
int specialmessagetimer;

int timer_ps = 0;
int timer_v[10];

float RandomDir()
{
	return (float)(rand()%256)*M_PI*2.0/256.0;
}

int UpgradePrice(int t);

void PlayerDefaultStats()
{
	int i;
	
	player_dying = 0;
	magic_circuit = 0;
	circuit_range = 100;
	release_range = 100;
	shield_hp = 0;
	shield_recover = 0;
	player_gems = 0;
	checkpoints_found = 0;
	circuit_size = 1000;
	first_game = 1;
	player_hp = 3;
	
	explored = 0;
	
	voluntary_exit = 0;
	player_room = 0;
	player_dir = 0;
	player_wlk = 0;
	player_walk_speed = 5;
	player_lives = 5;
	player_lives_part = 0;
	wlk_wait = 8;
	circuit_release = 0;
	scroll_home = 0;
	enter_pressed = 0;
	show_ending = 0;
	
	game_paused = 0;
	
	player_shield = 0;
	circuit_fillrate = 2;
	circuit_recoverrate = 3;
	
	prv_player_room = -1;

	specialmessage = 0;
	specialmessagetimer = 0;
	
	opening_door_i = 0;

	map_enabled = 0;
	
	for (i = 0; i < 12; i++) {
		artifacts[i] = 0;
	}
	
	#ifdef DEBUG_STATS
	
	player_shield = 24;
	circuit_fillrate = 24;
	circuit_recoverrate = 24;
	
	for (i = 0; i < 12; i++) {
		artifacts[i] = 1;
	}
	
	#endif
}


void ScrollTo(int x, int y);
#define K_UP 0
#define K_DN 1
#define K_LT 2
#define K_RT 3
#define K_SP 4

void SetGreyscalePalette();
void SetTonedPalette(float pct);
void SetTitlePalette(int curve_start, int curve_end);
void SetTitlePalette2(int t);
int TouchTile(int ix, int iy);
void SpecialTile(int x, int y);
void DrawRect(int x, int y, int w, int h, unsigned char c);

void DrawCircleEx(int x, int y, int r, int r2, unsigned char c);

void ThinLine(SDL_Surface *scr, int x1, int y1, int x2, int y2, Uint8 col);
void LockDoors(int r);

void VideoUpdate()
{
	static int bmp = 0;
	char bmp_name[256];
	
	GFX_Present();
	if (WriteBitmaps) {
		if ((bmp >= WB_StartRange)&&(bmp < WB_EndRange)) {
			sprintf(bmp_name, "v/bmp%d.bmp", bmp);
			SDL_SaveBMP(screen, bmp_name);
		}
		bmp++;
	}
}

void EndCycle(int n)
{
	static int last_ticks;
	int tick_delta;
	tick_delta = SDL_GetTicks() - last_ticks;
	
	if (n == 0) n = frame_len;

	if (tick_delta < n && !getenv("MERITOUS_FAST")) {
		SDL_Delay(n-tick_delta);
	}
	
	if (!game_paused) expired_ms += n;
		
	last_ticks = SDL_GetTicks();
}

void WritePlayerData()
{
	int i;

	FWInt(expired_ms);
	FWInt(checkpoint_x);
	FWInt(checkpoint_y);
	FWInt(scroll_x);
	FWInt(scroll_y);
	FWInt(magic_circuit);
	FWInt(checkpoint_x);
	FWInt(checkpoint_y);
	FWInt(player_walk_speed);
	FWInt(wlk_wait);
	FWInt(circuit_fillrate);
	FWInt(circuit_recoverrate);
	FWInt(explored);
	FWInt(player_shield);
	FWInt(shield_recover);
	FWInt(shield_hp);
	FWInt(player_gems);
	FWInt(checkpoints_found);
	FWInt(player_hp);
	FWInt(player_lives);
	FWInt(player_lives_part);
	FWInt(current_boss);
	FWInt(training);
	FWInt(agate_knife_loc);

	for (i = 0; i < 12; i++) {
		FWChar(artifacts[i]);
	}
	Rando_Write();
}

void ReadPlayerData()
{
	int i;

	expired_ms = FRInt();
	player_x = FRInt();
	player_y = FRInt();
	scroll_x = FRInt();
	scroll_y = FRInt();
	magic_circuit = FRInt();
	checkpoint_x = FRInt();
	checkpoint_y = FRInt();
	player_walk_speed = FRInt();
	wlk_wait = FRInt();
	circuit_fillrate = FRInt();
	circuit_recoverrate = FRInt();
	explored = FRInt();
	player_shield = FRInt();
	shield_recover = FRInt();
	shield_hp = FRInt();
	player_gems = FRInt();
	checkpoints_found = FRInt();
	player_hp = FRInt();
	player_lives = FRInt();
	player_lives_part = FRInt();
	current_boss = FRInt();
	training = FRInt();

	agate_knife_loc = FRInt();

	for (i = 0; i < 12; i++) {
		artifacts[i] = FRChar();
	}
	Rando_Read();
}

int min(int x, int y)
{
	if (x<y) return x;
	return y;
}

void ClearInput();

void DummyEventPoll()
{
	SDL_Event e;
	while (SDL_PollEvent(&e)) {
		GFX_HandleEvent(&e);
		if (e.type == SDL_QUIT) {
			GFX_Shutdown();
			SDL_Quit();
			exit(0);
		}
	}
}

/* Options screen, reachable from the title menu. Draws over the title
   image on the classic 640x480 surface. */
/* Rebind the game controls: 9 actions x 2 keys. */
void ControlsScreen(SDL_Surface *bg)
{
	int sel = 0, col = 0, done = 0, t = 0, waiting = 0, i;
	int n_rows = ACT_COUNT + 2;          /* actions, "Reset to defaults", "Back" */
	int bx = 120, by = 92, bw = 400;
	/* double size text and tall rows on phones */
	int ts = ui_big ? 2 : 1, row = ui_big ? 30 : 16;
	int kx0 = ui_big ? 300 : 196, kdx = ui_big ? 150 : 104;
	int bh = ui_big ? 440 : 310;
	char note[80] = "";
	SDL_Event ev;

	if (ui_big) { bx = 20; by = 54; bw = 600; }

	while (!done) {
		while (SDL_PollEvent(&ev)) {
			if (ev.type == SDL_QUIT) { done = 1; break; }
			if (touch_menu_event && ev.type == touch_menu_event && !waiting) {
				/* ids: row, or 100 + row * 2 + slot for a key cell */
				int id = ev.user.code;
				if (id >= 100) {
					sel = (id - 100) / 2;
					col = (id - 100) % 2;
					waiting = 1;
					sprintf(note, "Press a key for %s  (Back cancels)", Input_ActionName(sel));
				} else if (id == ACT_COUNT) {
					sel = id;
					Input_Defaults();
					GFX_SaveConfig();
					sprintf(note, "Controls reset to defaults");
				} else if (id == ACT_COUNT + 1) {
					done = 1;
				} else {
					sel = id;
				}
				continue;
			}
			if (waiting) {
				/* capturing a key: take it before the graphics hotkeys do */
				if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
					SDL_Keycode k = ev.key.keysym.sym;
					if (k == SDLK_ESCAPE) {
						note[0] = 0;
					} else if (Input_KeyReserved(k)) {
						sprintf(note, "%s is reserved", Input_KeyLabel(k));
					} else {
						Input_Bind(sel, col, k);
						GFX_SaveConfig();
						note[0] = 0;
					}
					waiting = 0;
				}
				continue;
			}
			if (GFX_HandleEvent(&ev)) continue;
			if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
				switch (ev.key.keysym.sym) {
					case SDLK_UP: sel = (sel + n_rows - 1) % n_rows; note[0] = 0; break;
					case SDLK_DOWN: sel = (sel + 1) % n_rows; note[0] = 0; break;
					case SDLK_LEFT: col = 0; break;
					case SDLK_RIGHT: col = 1; break;
					case SDLK_BACKSPACE: case SDLK_DELETE:
						if (sel < ACT_COUNT) { Input_Bind(sel, col, 0); GFX_SaveConfig(); }
						break;
					case SDLK_RETURN: case SDLK_KP_ENTER: case SDLK_SPACE:
						if (sel < ACT_COUNT) {
							waiting = 1;
							sprintf(note, "Press a key for %s  (Esc cancels)", Input_ActionName(sel));
						} else if (sel == ACT_COUNT) {
							Input_Defaults();
							GFX_SaveConfig();
							sprintf(note, "Controls reset to defaults");
						} else {
							done = 1;
						}
						break;
					case SDLK_ESCAPE: done = 1; break;
					default: break;
				}
			}
		}

		SDL_BlitSurface(bg, NULL, screen, NULL);
		for (i = 0; i < 12; i++) {
			DrawRect(bx - 20 + i, by - 30 + i, bw + 40 - i*2, bh - i*2, 12 + i * 3);
		}
		draw_text_s(bx + (bw - 8*8*ts)/2, by - 16 - (ts - 1) * 6, "CONTROLS", 255, ts);
		draw_text(bx + kx0, by + 2 + (ts - 1) * 4, "Key 1", 120);
		draw_text(bx + kx0 + kdx, by + 2 + (ts - 1) * 4, "Key 2", 120);
		for (i = 0; i < n_rows; i++) {
			int y = by + 18 + (ts - 1) * 6 + i * row + (i >= ACT_COUNT ? 6 : 0);
			int hl = (i == sel);
			if (ui_big) {
				if (hl) DrawRect(bx - 6, y - 7, bw + 12, row - 2, 40);
				Touch_MenuItem(i, bx - 8, y - 7, bw + 16, row);
				if (i < ACT_COUNT) {
					Touch_MenuItem(100 + i * 2, bx + kx0 - 8, y - 7, kdx, row);
					Touch_MenuItem(101 + i * 2, bx + kx0 + kdx - 8, y - 7, bw - kx0 - kdx + 16, row);
				}
			}
			if (i < ACT_COUNT) {
				int c;
				draw_text_s(bx + 12 + 12 * ts, y, Input_ActionName(i), hl ? 255 : 170, ts);
				for (c = 0; c < BIND_SLOTS; c++) {
					char kb[40];
					int on = hl && c == col;
					if (on && waiting) sprintf(kb, "[ ... ]");
					else if (on) sprintf(kb, "[%s]", Input_KeyLabel(input_bind[i][c]));
					else sprintf(kb, " %s", Input_KeyLabel(input_bind[i][c]));
					draw_text_s(bx + kx0 + c * kdx, y, kb, on ? (waiting ? 205 + sin((float)t / 3.0)*50 : 255) : (hl ? 200 : 140), ts);
				}
			} else {
				draw_text_s(bx + 12 + 12 * ts, y, i == ACT_COUNT ? "Reset to defaults" : "Back", hl ? 255 : 170, ts);
			}
			if (hl) draw_text_s(bx + 8, y, ">", 205 + sin((float)t / 5.0)*40, ts);
		}
		{
			int fy = by + 18 + (ts - 1) * 6 + n_rows * row + 12;
			if (note[0]) {
				draw_text(bx + (bw - strlen(note)*8)/2, fy, note, 230);
			} else if (ui_big) {
				draw_text(bx + (bw - 50*8)/2, fy, "Tap a key slot, then press a keyboard/gamepad key", 140);
			} else {
				draw_text(bx + (bw - 41*8)/2, fy, "Enter: change   Backspace: clear   Esc: back", 120);
			}
			if (!ui_big) {
				draw_text(bx + (bw - 44*8)/2, fy + 16, "Arrows and Enter always work in menus; Esc", 100);
				draw_text(bx + (bw - 32*8)/2, fy + 26, "opens the quit prompt in game.", 100);
			}
		}

		FX_TitleUpdate();
		FX_SubmitTitle();
		VideoUpdate();
		EndCycle(20);
		t++;
	}
	ClearInput();
}

/* Mouse in a menu: hovering a row selects it, a left click activates it.
   Rows are row_h tall from y0, x in [x0, x1). Returns 1 on a click. */
static int MenuMouse(SDL_Event *ev, int x0, int x1, int y0, int row_h, int n, int *sel, int *mx)
{
	int ux, uy, r;
	if (ev->type == SDL_MOUSEMOTION) GFX_MouseToUI(ev->motion.x, ev->motion.y, &ux, &uy);
	else if (ev->type == SDL_MOUSEBUTTONDOWN && ev->button.button == SDL_BUTTON_LEFT) GFX_MouseToUI(ev->button.x, ev->button.y, &ux, &uy);
	else return 0;
	if (ux < x0 || ux >= x1 || uy < y0) return 0;
	r = (uy - y0) / row_h;
	if (r < 0 || r >= n) return 0;
	*sel = r;
	if (mx) *mx = ux;
	return ev->type == SDL_MOUSEBUTTONDOWN;
}

/* Options -> Autoplay: on / off, the goal and the tactics */
static void AutoplayScreen(SDL_Surface *bg)
{
	int n = 5;      /* autoplay, goal, tactics, on-screen button, back */
	int sel = 0, done = 0, t = 0, i;
	int ts = ui_big ? 2 : 1;                 /* phones: double size, tappable */
	int bw = ui_big ? 600 : 360, row = ui_big ? 34 : 16;
	int bx = (640 - bw) / 2;
	int bh = 36 + n * row + 84 + (ui_big ? 10 : 0), by = ui_big ? (480 - bh) / 2 + 30 : 196;
	char buf[60];
	SDL_Event ev;

	while (!done) {
		int act = 0, left = 0;
		while (SDL_PollEvent(&ev)) {
			int mx = 0;
			if (GFX_HandleEvent(&ev)) continue;
			if (ev.type == SDL_QUIT) done = 1;
			if (touch_menu_event && ev.type == touch_menu_event) {
				/* a tap on a row: left half of the value steps back */
				int tx = (int)(intptr_t)ev.user.data1;
				if (ev.user.code >= 0 && ev.user.code < n) {
					sel = ev.user.code;
					act = 1;
					if ((sel == 1 || sel == 2) && tx < bx + bw / 2 + 60) left = 1;
				}
				continue;
			}
			if (!ui_big && MenuMouse(&ev, bx - 8, bx + bw + 8, by + 8 - 4, row, n, &sel, &mx)) {
				act = 1;
				if ((sel == 1 || sel == 2) && mx < bx + bw - 110) left = 1;
			}
			if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
				switch (ev.key.keysym.sym) {
					case SDLK_UP: case SDLK_w: sel = (sel + n - 1) % n; break;
					case SDLK_DOWN: case SDLK_s: sel = (sel + 1) % n; break;
					case SDLK_LEFT: case SDLK_a: if (sel < n - 1) { act = 1; left = 1; } break;
					case SDLK_RIGHT: case SDLK_d: if (sel < n - 1) act = 1; break;
					case SDLK_RETURN: case SDLK_SPACE: act = 1; break;
					case SDLK_ESCAPE: done = 1; break;
					default: break;
				}
			}
		}
		if (act) {
			if (sel == 0) Autoplay_Set(!Autoplay_On());
			else if (sel == 1) gfx_cfg.ap_goal = (gfx_cfg.ap_goal + (left ? AP_GOAL_COUNT - 1 : 1)) % AP_GOAL_COUNT;
			else if (sel == 2) gfx_cfg.ap_style = (gfx_cfg.ap_style + (left ? AP_STYLE_COUNT - 1 : 1)) % AP_STYLE_COUNT;
			else if (sel == 3) gfx_cfg.ap_button ^= 1;
			else done = 1;
			GFX_SaveConfig();
		}

		SDL_BlitSurface(bg, NULL, screen, NULL);
		for (i = 0; i < 12; i++)
			DrawRect(bx - 20 + i, by - 30 + i, bw + 40 - i*2, bh - i*2, 12 + i * 3);
		draw_text_s(bx + (bw - 8*8*ts)/2, by - 18 - (ts - 1) * 2, "AUTOPLAY", 255, ts);
		for (i = 0; i < n; i++) {
			int y = by + 8 + (ts - 1) * 8 + i * row;
			int col = i == sel ? 255 : 170;
			static const char *labels[] = { "Autoplay", "Goal", "Tactics", "AUTO button", "Back" };
			if (ui_big) {
				if (i == sel) DrawRect(bx - 6, y - 7, bw + 12, row - 2, 40);
				Touch_MenuItem(i, bx - 8, y - (row - 8 * ts) / 2, bw + 16, row);
			}
			draw_text_s(bx + 12 + 12 * ts, y, (char *)labels[i], col, ts);
			buf[0] = 0;
			if (i == 0) sprintf(buf, "%s", Autoplay_On() ? "<   On   >" : "<  Off   >");
			if (i == 1) sprintf(buf, "< %s >", ap_goal_names[gfx_cfg.ap_goal]);
			if (i == 2) sprintf(buf, "< %s >", ap_style_names[gfx_cfg.ap_style]);
			if (i == 3) sprintf(buf, "%s", gfx_cfg.ap_button ? "<   On   >" : "<  Off   >");
			if (buf[0]) draw_text_s(bx + bw - 16 - strlen(buf)*8*ts, y, buf, col, ts);
			if (i == sel) draw_text_s(bx + 8, y, ">", 205 + sin((float)t / 5.0)*40, ts);
		}
		{
			const char *h1 = "", *h2 = "";
			int hy = by + 8 + (ts - 1) * 8 + n * row + 12;
			if (sel == 3) { h1 = "An AUTO button beside the touch controls"; h2 = "turns autoplay on and off during play"; }
			else if (sel == 0 && ui_big) { h1 = "The bot plays for you. Tap AUTO or its"; h2 = "status line at the top to take over"; }
			else if (sel == 0) { h1 = "The bot plays for you. Press F10"; h2 = "at any time to take over or hand back"; }
			if (sel == 1) { h1 = ap_goal_help[gfx_cfg.ap_goal]; h2 = "then it goes on to finish the game"; }
			if (sel == 2) { h1 = ap_style_help[gfx_cfg.ap_style][0]; h2 = ap_style_help[gfx_cfg.ap_style][1]; }
			draw_text(bx + (bw - strlen(h1)*8)/2, hy, (char *)h1, 160);
			draw_text(bx + (bw - strlen(h2)*8)/2, hy + 12, (char *)h2, 160);
			draw_text(bx + (bw - 38*8)/2, hy + 32, "Every style buys upgrades, in its way", 110);
		}
		FX_TitleUpdate();
		FX_SubmitTitle();
		VideoUpdate();
		EndCycle(20);
		t++;
	}
	ClearInput();
}

/* Options -> Quality of life */
static void QoLScreen(SDL_Surface *bg)
{
	static const char *names[] = { "Psi Pull" };
	static const char *helps[][2] = {
		{ "Charging past 5.0 pulls in crystals,", "releasing blows the rest away" },
	};
	int nq = 1, n = nq + 1;
	int sel = 0, done = 0, t = 0, i;
	int ts = ui_big ? 2 : 1;                 /* phones: double size, tappable */
	int bw = ui_big ? 560 : 320, row = ui_big ? 34 : 16;
	int bx = (640 - bw) / 2;
	int bh = 36 + n * row + 68 + (ui_big ? 10 : 0), by = ui_big ? (480 - bh) / 2 + 30 : 200;
	char buf[40];
	SDL_Event ev;

	while (!done) {
		int act = 0;
		while (SDL_PollEvent(&ev)) {
			if (GFX_HandleEvent(&ev)) continue;
			if (ev.type == SDL_QUIT) done = 1;
			if (touch_menu_event && ev.type == touch_menu_event) {
				if (ev.user.code >= 0 && ev.user.code < n) { sel = ev.user.code; act = 1; }
				continue;
			}
			if (!ui_big && MenuMouse(&ev, bx - 8, bx + bw + 8, by + 8 - 4, row, n, &sel, NULL)) act = 1;
			if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
				switch (ev.key.keysym.sym) {
					case SDLK_UP: case SDLK_w: sel = (sel + n - 1) % n; break;
					case SDLK_DOWN: case SDLK_s: sel = (sel + 1) % n; break;
					case SDLK_LEFT: case SDLK_a: case SDLK_RIGHT: case SDLK_d:
						if (sel < nq) act = 1;
						break;
					case SDLK_RETURN: case SDLK_SPACE: act = 1; break;
					case SDLK_ESCAPE: done = 1; break;
					default: break;
				}
			}
		}
		if (act) {
			if (sel == 0) gfx_cfg.psi_pull ^= 1;
			else done = 1;
			GFX_SaveConfig();
		}

		SDL_BlitSurface(bg, NULL, screen, NULL);
		for (i = 0; i < 12; i++)
			DrawRect(bx - 20 + i, by - 30 + i, bw + 40 - i*2, bh - i*2, 12 + i * 3);
		draw_text_s(bx + (bw - 15*8*ts)/2, by - 18 - (ts - 1) * 2, "QUALITY OF LIFE", 255, ts);
		for (i = 0; i < n; i++) {
			int y = by + 8 + (ts - 1) * 8 + i * row;
			int col = i == sel ? 255 : 170;
			if (ui_big) {
				if (i == sel) DrawRect(bx - 6, y - 7, bw + 12, row - 2, 40);
				Touch_MenuItem(i, bx - 8, y - (row - 8 * ts) / 2, bw + 16, row);
			}
			draw_text_s(bx + 12 + 12 * ts, y, (char *)(i < nq ? names[i] : "Back"), col, ts);
			if (i == 0) {
				sprintf(buf, "%s", gfx_cfg.psi_pull ? "<   On   >" : "<  Off   >");
				draw_text_s(bx + bw - 24 - strlen(buf)*8*ts, y, buf, col, ts);
			}
			if (i == sel) draw_text_s(bx + 8, y, ">", 205 + sin((float)t / 5.0)*40, ts);
		}
		if (sel < nq) {
			int k, hy = by + 8 + (ts - 1) * 8 + n * row + 12;
			for (k = 0; k < 2; k++)
				draw_text(bx + (bw - strlen(helps[sel][k])*8)/2, hy + k * 12, (char *)helps[sel][k], 160);
			if (sel == 0) {
				const char *m = artifacts[7] ? "Inactive: you have Crystal gatherer" : "Off once you have Crystal gatherer";
				draw_text(bx + (bw - strlen(m)*8)/2, hy + 28, (char *)m, 110);
			}
		}
		FX_TitleUpdate();
		FX_SubmitTitle();
		VideoUpdate();
		EndCycle(20);
		t++;
	}
	ClearInput();
}

/* Options -> 3D models: the master switch and which parts are 3D */
static void ModelsScreen(SDL_Surface *bg)
{
	static const char *names[M3D_PARTS] = { "Walls", "Player", "Monsters", "Bosses", "Psi crystals", "Objects", "Compass overlay", "Psi shield" };
	static const char *helps[M3D_PARTS] = {
		"Off: flat walls, they still cast shadows",
		"Merit on the psi disc",
		"The psi shadow creatures",
		"The three guardians and the final foe",
		"Crystals dropped by monsters",
		"Chests, checkpoints, save points, compass...",
		"Rings and arrows when standing on a compass",
		"The reflect shield as a psionic barrier"
	};
	int n = M3D_PARTS + 2;      /* master, parts, back */
	int sel = 0, done = 0, t = 0, i;
	int ts = ui_big ? 2 : 1;                 /* phones: double size, tappable */
	int bw = ui_big ? 560 : 320, row = ui_big ? 32 : 16;
	int bx = (640 - bw) / 2;
	int bh = 36 + n * row + 52, by = ui_big ? (480 - bh) / 2 + 30 : 184 - 16;
	char buf[40];
	SDL_Event ev;

	while (!done) {
		int act = 0;
		while (SDL_PollEvent(&ev)) {
			if (GFX_HandleEvent(&ev)) continue;
			if (ev.type == SDL_QUIT) done = 1;
			if (touch_menu_event && ev.type == touch_menu_event) {
				if (ev.user.code >= 0 && ev.user.code < n) { sel = ev.user.code; act = 1; }
				continue;
			}
			if (!ui_big && MenuMouse(&ev, bx - 8, bx + bw + 8, by + 8 - 4, row, n, &sel, NULL)) act = 1;
			if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
				switch (ev.key.keysym.sym) {
					case SDLK_UP: case SDLK_w: sel = (sel + n - 1) % n; break;
					case SDLK_DOWN: case SDLK_s: sel = (sel + 1) % n; break;
					case SDLK_LEFT: case SDLK_a: case SDLK_RIGHT: case SDLK_d:
						if (sel < n - 1) act = 1;
						break;
					case SDLK_RETURN: case SDLK_SPACE: act = 1; break;
					case SDLK_ESCAPE: done = 1; break;
					default: break;
				}
			}
		}
		if (act) {
			if (sel == 0) gfx_cfg.models ^= 1;
			else if (sel <= M3D_PARTS) gfx_cfg.models_off ^= 1 << (sel - 1);
			else done = 1;
			GFX_SaveConfig();
		}

		SDL_BlitSurface(bg, NULL, screen, NULL);
		for (i = 0; i < 12; i++)
			DrawRect(bx - 20 + i, by - 30 + i, bw + 40 - i*2, bh - i*2, 12 + i * 3);
		draw_text_s(bx + (bw - 9*8*ts)/2, by - 18 - (ts - 1) * 2, "3D MODELS", 255, ts);
		for (i = 0; i < n; i++) {
			int y = by + 8 + (ts - 1) * 8 + i * row;
			int on = 0, grey = 0, col;
			const char *label;
			if (i == 0) { label = "3D models"; on = gfx_cfg.models; }
			else if (i <= M3D_PARTS) {
				label = names[i - 1];
				on = !(gfx_cfg.models_off & (1 << (i - 1)));
				grey = !gfx_cfg.models;
			} else label = "Back";
			col = grey ? (i == sel ? 150 : 95) : (i == sel ? 255 : 170);
			if (ui_big) {
				if (i == sel) DrawRect(bx - 6, y - 7, bw + 12, row - 2, 40);
				Touch_MenuItem(i, bx - 8, y - (row - 8 * ts) / 2, bw + 16, row);
			}
			draw_text_s(bx + 12 + 12 * ts + (i > 0 && i <= M3D_PARTS) * 16 * ts, y, (char *)label, col, ts);
			if (i <= M3D_PARTS) {
				sprintf(buf, "%s", on ? "<   On   >" : "<  Off   >");
				draw_text_s(bx + bw - 24 - strlen(buf)*8*ts, y, buf, col, ts);
			}
			if (i == sel) draw_text_s(bx + 8, y, ">", 205 + sin((float)t / 5.0)*40, ts);
		}
		{
			const char *h;
			int hy = by + 8 + (ts - 1) * 8 + n * row + 8;
			if (sel == 0) h = ui_big ? "Master switch" : "Master switch (also F8)";
			else if (sel <= M3D_PARTS) h = gfx_cfg.models ? helps[sel - 1] : "Turn on 3D models to see these";
			else h = "";
			draw_text(bx + (bw - strlen(h)*8)/2, hy, (char *)h, 160);
			draw_text(bx + (bw - 35*8)/2, hy + 14, "Parts left off are drawn as sprites", 110);
		}
		FX_TitleUpdate();
		FX_SubmitTitle();
		VideoUpdate();
		EndCycle(20);
		t++;
	}
	ClearInput();
}

void OptionsScreen(SDL_Surface *bg)
{
	int sel = 0, done = 0, t = 0;
	int n_items = 0;
	char buf[80];
	/* option numbers (ids): 0 music, 1 sound, 2 graphics, 3 effects,
	   4 widescreen, 5 fullscreen, 6 scanlines, 7 vsync, 8 controls, 9 back,
	   10 theme, 11 ray tracing, 12 3D models, 13 crystal colour, 14 QoL,
	   15 autoplay */
	char *labels[16] = {"Music volume", "Sound volume", "Graphics", "Effects", "Widescreen", "Fullscreen", "Scanlines", "V-Sync", "Controls...", "Back",
		"Theme", "Ray tracing", "3D models", "Crystal colour", "Quality of life...", "Autoplay..."};
	char *help[16] = {
		"Left / right to adjust",
		"Left / right to adjust",
		"Enhanced: dynamic lights, soft shadows, bloom",
		"Particles, screen shake and shockwaves",
		"Show more of the dungeon on wide displays",
		"Also: F11 or Alt+Enter at any time",
		"CRT style scanline filter",
		"Sync to the display refresh rate",
		"Change the keyboard controls",
		"",
		"",
		"Ray traced bounce light and reflections",
		"Enter: choose which things are 3D",
		"Make psi crystals easier to spot",
		"Gameplay helpers such as Psi Pull",
		"Let the bot play (F10 toggles it)"
	};
	static const int order[16] = { 0, 1, 2, 10, 11, 12, 13, 14, 15, 3, 4, 5, 6, 7, 8, 9 };
	int ids[16];          /* rows shown -> option number above */
	SDL_Event ev;
	int i, val;
	/* layout: normal, or double size text with tall rows on phones */
	int ts = ui_big ? 2 : 1;
	int row = ui_big ? 30 : 16;
	int bw = ui_big ? 600 : 320;
	int bx, by, bh;
	int bar_x = 0, bar_w = 12 * 8 * ts;

	for (i = 0; i < 16; i++) {
#ifdef __ANDROID__
		if (order[i] == 5) continue;      /* always full screen on a phone */
#endif
		ids[n_items++] = order[i];
	}
	if (ui_big && n_items > 11) row = (480 - 100) / n_items;   /* every option fits */
	if (ui_big) {
		help[0] = help[1] = "Tap the bar or use left / right";
		help[12] = "Tap: choose which things are 3D";
		help[15] = "Let the bot play (or use the AUTO button)";
	}
	bh = 36 + n_items * row + (ui_big ? 34 : 52);
	bx = (640 - bw) / 2;
	by = (480 - bh) / 2 + 30;
	if (!ui_big) { bx = 160; by = 476 - bh + 30 - 6; if (by > 184) by = 184; }
	bar_x = bx + bw - 24 - bar_w;

	while (!done) {
		int activate = 0, left = 0, right = 0, set_vol = -1;
		while (SDL_PollEvent(&ev)) {
			if (GFX_HandleEvent(&ev)) continue;
			if (ev.type == SDL_QUIT) { done = 1; }
			if (touch_menu_event && ev.type == touch_menu_event) {
				int tx = (int)(intptr_t)ev.user.data1;
				if (ev.user.code >= 0 && ev.user.code < n_items) {
					sel = ev.user.code;
					if (ids[sel] <= 1) {
						/* volume: tap on the bar sets it directly */
						if (tx >= bar_x - 8 * ts) {
							/* "[##########]": the k-th cell means volume k, "[" means 0 */
							set_vol = tx < bar_x ? 0 : (tx - bar_x) / (8 * ts);
							if (set_vol > 10) set_vol = 10;
						}
					} else if (ids[sel] == 10 || ids[sel] == 13) {
						/* a choice: the left half of the value goes back */
						if (tx >= bar_x - 8 * ts && tx < bar_x + bar_w / 2) left = 1; else right = 1;
					} else {
						activate = 1;
					}
				}
				continue;
			}
			if (!ui_big) {
				int mx = 0;
				if (MenuMouse(&ev, bx - 8, bx + bw + 8, by + 8 - 4, row, n_items, &sel, &mx)) {
					if (ids[sel] <= 1 && mx >= bar_x - 8) {
						set_vol = mx < bar_x ? 0 : (mx - bar_x) / 8;
						if (set_vol > 10) set_vol = 10;
					} else if (ids[sel] == 10 || ids[sel] == 13) {
						/* click the left half of a choice to go back */
						if (mx < bar_x + bar_w / 2) left = 1; else right = 1;
					} else activate = 1;
				}
			}
			if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
				switch (ev.key.keysym.sym) {
					case SDLK_UP: case SDLK_w: sel = (sel + n_items - 1) % n_items; break;
					case SDLK_DOWN: case SDLK_s: sel = (sel + 1) % n_items; break;
					case SDLK_LEFT: case SDLK_a: left = 1; break;
					case SDLK_RIGHT: case SDLK_d: right = 1; break;
					case SDLK_RETURN: case SDLK_SPACE: activate = 1; break;
					case SDLK_ESCAPE: done = 1; break;
					default: break;
				}
			}
		}
		if (activate || left || right || set_vol >= 0) {
			int *vol = NULL;
			switch (ids[sel]) {
				case 0: vol = &gfx_cfg.music_volume; break;
				case 1: vol = &gfx_cfg.sound_volume; break;
				case 2:
					if (gfx_has_gl) gfx_cfg.enhanced ^= 1;
					break;
				case 3: gfx_cfg.effects ^= 1; break;
				case 4: gfx_cfg.widescreen ^= 1; GFX_ApplySettings(); break;
				case 5: gfx_cfg.fullscreen ^= 1; GFX_ApplySettings(); break;
				case 6: gfx_cfg.crt ^= 1; break;
				case 7: gfx_cfg.vsync ^= 1; GFX_ApplySettings(); break;
				case 8:
					if (activate) { ClearInput(); ControlsScreen(bg); }
					break;
				case 9: if (activate) done = 1; break;
				case 10:
					if (!gfx_cfg.enhanced) break;
					if (left) gfx_cfg.theme = (gfx_cfg.theme + THEME_COUNT - 1) % THEME_COUNT;
					else gfx_cfg.theme = (gfx_cfg.theme + 1) % THEME_COUNT;
					break;
				case 11: if (gfx_cfg.enhanced) gfx_cfg.raytrace ^= 1; break;
				case 12:
					if (!gfx_cfg.enhanced) break;
					if (activate) { ClearInput(); ModelsScreen(bg); }
					else gfx_cfg.models ^= 1;
					break;
				case 14:
					if (activate) { ClearInput(); QoLScreen(bg); }
					break;
				case 15:
					if (activate) { ClearInput(); AutoplayScreen(bg); }
					break;
				case 13:
					if (left) gfx_cfg.gem_col = (gfx_cfg.gem_col + GEM_COLOURS - 1) % GEM_COLOURS;
					else gfx_cfg.gem_col = (gfx_cfg.gem_col + 1) % GEM_COLOURS;
					break;
			}
			if (vol) {
				if (set_vol >= 0) *vol = set_vol;
				else if (left) { if (*vol > 0) (*vol)--; }
				else if (right) { if (*vol < 10) (*vol)++; }
				else *vol = (*vol + 1) % 11;
				AudioApplyVolume();
				if (ids[sel] == 1) SND_Pos("dat/a/crystal.wav", 128, 0);
			}
			GFX_SaveConfig();
		}

		SDL_BlitSurface(bg, NULL, screen, NULL);
		for (i = 0; i < 12; i++) {
			DrawRect(bx - 20 + i, by - 30 + i, bw + 40 - i*2, bh - i*2, 12 + i * 3);
		}
		draw_text_s(bx + (bw - 7*8*ts)/2, by - 18 - (ts - 1) * 2, "OPTIONS", 255, ts);
		for (i = 0; i < n_items; i++) {
			int id = ids[i];
			int y = by + 8 + (ts - 1) * 8 + i * row;
			val = -1;
			switch (id) {
				case 0: val = gfx_cfg.music_volume; break;
				case 1: val = gfx_cfg.sound_volume; break;
				case 2: val = gfx_cfg.enhanced; break;
				case 3: val = gfx_cfg.effects; break;
				case 4: val = gfx_cfg.widescreen; break;
				case 5: val = gfx_cfg.fullscreen; break;
				case 6: val = gfx_cfg.crt; break;
				case 7: val = gfx_cfg.vsync; break;
				case 10: val = gfx_cfg.theme; break;
				case 11: val = gfx_cfg.raytrace; break;
				case 12: val = gfx_cfg.models; break;
				case 13: val = gfx_cfg.gem_col; break;
			}
			if (ui_big && i == sel) DrawRect(bx - 6, y - 7, bw + 12, row - 2, 40);
			if (ui_big) Touch_MenuItem(i, bx - 8, y - (row - 8 * ts) / 2, bw + 16, row);
			{
				int off = id >= 10 && id <= 12 && !gfx_cfg.enhanced;
				draw_text_s(bx + 12 + 12 * ts, y, labels[id], off ? (i == sel ? 140 : 90) : (i == sel ? 255 : 170), ts);
				if (off) {
					sprintf(buf, "(Enhanced only)");
					draw_text_s(bx + bw - 24 - strlen(buf)*8*ts, y, buf, i == sel ? 140 : 90, ts);
					val = -1;
				}
			}
			if (val >= 0) {
				if (id <= 1) {
					int k;
					buf[0] = '[';
					for (k = 0; k < 10; k++) buf[1 + k] = (k < val) ? '#' : '-';
					buf[11] = ']';
					buf[12] = 0;
				}
				else if (id == 2) sprintf(buf, "%s", val ? "< Enhanced >" : "< Classic  >");
				else if (id == 10) sprintf(buf, "< %s >", themes[val].name);
				else if (id == 13) sprintf(buf, "< %s >", gem_col_names[val]);
				else if (id == 12) {
					int k, c = 0;
					for (k = 0; k < M3D_PARTS; k++) c += !(gfx_cfg.models_off & (1 << k));
					if (!val) sprintf(buf, "Off ...");
					else if (c == M3D_PARTS) sprintf(buf, "All ...");
					else sprintf(buf, "%d of %d ...", c, M3D_PARTS);
				}
				else sprintf(buf, "%s", val ? "<   On   >" : "<  Off   >");
				if (id == 2 && !gfx_has_gl) sprintf(buf, "Classic (no GL)");
				draw_text_s(bx + bw - 24 - strlen(buf)*8*ts, y, buf, i == sel ? 255 : 170, ts);
			}
			if (i == sel) {
				draw_text_s(bx + 8, y, ">", 205 + sin((float)t / 5.0)*40, ts);
			}
		}
		{
			int hy = by + 8 + (ts - 1) * 8 + n_items * row + 6 - (ts - 1) * 4;
			const char *h = help[ids[sel]];
			if (ids[sel] >= 10 && ids[sel] <= 12 && !gfx_cfg.enhanced) h = "Turn on Enhanced graphics first";
			else if (ids[sel] == 10) h = themes[gfx_cfg.theme].desc;
			draw_text(bx + (bw - strlen(h)*8)/2, hy, (char *)h, 160);
		}
		if (!ui_big) draw_text(bx + (320 - 35*8)/2, by + bh - 44, "F2 gfx F3 fx F6 theme F7 rays F8 3D", 110);

		FX_TitleUpdate();
		FX_SubmitTitle();
		VideoUpdate();
		EndCycle(20);
		t++;
	}
	ClearInput();
}

int DungeonPlay(char *fname);
int rando_new_game = 0;   /* set by the title screen for "New Game (Randomizer)" */

Uint8 Uint8_Bound(int c)
{
	if (c<0) return 0;
	if (c>255) return 255;
	return c;
}

int dist(int x1, int y1, int x2, int y2)
{
	int dx, dy;
	dx = x2 - x1;
	dy = y2 - y1;

	return sqrt((dx*dx)+(dy*dy));
}

/* The options menu opened during play (ACT_OPTIONS, O by default): the game
   is frozen behind it, dimmed. */
void InGameOptions()
{
	SDL_Surface *bg = GFX_SnapshotWorld43();
	int was_paused = game_paused;
	if (!bg) return;
	if (map_enabled) { map_enabled = 0; tele_select = 0; was_paused = 0; }
	game_paused = 1;
	ClearInput();
	GFX_Classic43(1);
	OptionsScreen(bg);
	SDL_FreeSurface(bg);
	GFX_Classic43(0);
	GFX_SetLayer(LAYER_WORLD);
	ClearInput();
	game_paused = was_paused;
}

void ClearInput()
{
	key_held[K_SP] = 0;
	key_held[K_UP] = 0;
	key_held[K_DN] = 0;
	key_held[K_LT] = 0;
	key_held[K_RT] = 0;
}

int main(int argc, char **argv)
{
	int on_title = 1;
	int executable_running = 1;
	SDL_Surface *title, *title_pr, *asceai;
	SDL_Surface *wm_icon;
	Uint8 *src_p, *col_p;
	Uint8 wm_mask[128];
	int i;
	int light = 0;
	int x, y;
	static int pulse[640 * 480];
	int precalc_sine[400];
	int tick = 10000000;
	int option = 0;
	int can_continue = 0;
	int maxoptions;
	
	int last_key = 0;
	
	int fullscreen = 0;
	int ticker_tick = 0;
	unsigned int stime = 0;
	
	FILE *wm_mask_file;

	Platform_Init();

	if (argc > 1) {
		for (i = 1; i < argc; i++) {
			if (!strcasecmp(argv[i], "fullscreen")) {
				fullscreen = 1;
			}
/*			if (!strcasecmp(argv[i], "record")) {
				RECORDING = 1;
				strcpy(record_filename, argv[i+1]);
			}
			if (!strcasecmp(argv[i], "play")) {
				PLAYBACK = 1;
				strcpy(record_filename, argv[i+1]);
			}
			if (!strcasecmp(argv[i], "framedelay")) {
				frame_len = atoi(argv[i+1]);
			}
			if (!strcasecmp(argv[i], "bmpwrite")) {
				WriteBitmaps = 1;
			}
			if (!strcasecmp(argv[i], "bmpstart")) {
				WB_StartRange = atoi(argv[i+1]);
			}
			if (!strcasecmp(argv[i], "bmpend")) {
				WB_EndRange = atoi(argv[i+1]);
			} */
		}
	}

	if ((RECORDING) && (PLAYBACK)) {
		exit(1);
	}
	srand(time(NULL));
	/* test hook: the same dungeon every run */
	if (getenv("MERITOUS_SEED")) srand(atoi(getenv("MERITOUS_SEED")));
	if (RECORDING) {
		record_file = fopen(record_filename, "wb");
		stime = time(NULL);
		
		fputc(stime & 0x000000FF, record_file);
		fputc((stime & 0x0000FF00) >> 8, record_file);
		fputc((stime & 0x00FF0000) >> 16, record_file);
		fputc((stime & 0xFF000000) >> 24, record_file);
		
		srand(stime);
	}
	if (PLAYBACK) {
		record_file = fopen(record_filename, "rb");
		stime = fgetc(record_file);
		stime |= fgetc(record_file) << 8;
		stime |= fgetc(record_file) << 16;
		stime |= fgetc(record_file) << 24;
		
		srand(stime);
	}
	
	GFX_Init(fullscreen);
	GFX_Classic43(1);
	(void)wm_icon; (void)wm_mask; (void)wm_mask_file;

	asceai = IMG_Load("dat/i/asceai.png");
	InitAudio();
	
	text_init();
	for (i = 0; i < 400; i++) {
		precalc_sine[i] = sin((float)i / 400 * M_PI * 2)*24+24;
	}
	
		
	for (i = 0; i < 640 * 480; i++) {
		x = i % 640;
		y = i / 640;

		pulse[i] = dist(x, y, 640 / 2, 480 / 2);
	}
	SetGreyscalePalette();
	
	// asceai logo
	SDL_BlitSurface(asceai, NULL, screen, NULL);
	
	for (i = 0; i < 75; i++) {
		SetTitlePalette(i * 5 - 375, i * 5 - 120);
		VideoUpdate();
		DummyEventPoll();
		EndCycle(20);
	}
	SDL_Delay(500);
	for (i = 0; i < 50; i++) {
		SetTitlePalette(i * 5, 255 - (i * 5));
		VideoUpdate();
		DummyEventPoll();
		EndCycle(20);
	}
	SDL_Delay(500);
	for (i = 0; i < 50; i++) {
		SetTitlePalette(255, (i * 5)+5);
		VideoUpdate();
		DummyEventPoll();
		EndCycle(20);
	}
	
	while (executable_running) {
		ticker_tick = 0;
		GFX_Classic43(1);
		TitleScreenMusic();
		
		if (IsSaveFile()) {
			can_continue = 1;
		} else {
			can_continue = 0;
		}
		
		maxoptions = 4 + can_continue;
	
		title = IMG_Load("dat/i/title.png");
		title_pr = IMG_Load("dat/i/title.png");
		
		while (on_title) {
			SetTitlePalette2(ticker_tick);
			col_p = (Uint8 *)title_pr->pixels;
			src_p = (Uint8 *)title->pixels;
			if ((tick % 10) == 0) {
				for (i = 0; i < 640*480; i++) {
					*(col_p++) = Uint8_Bound(*(src_p++)+precalc_sine[(pulse[i]+tick)%400]);
				}
			}
			SDL_BlitSurface(title_pr, NULL, screen, NULL);
			
			draw_text(17, 156, MERITOUS_VERSION, 225 + sin((float)ticker_tick / 15)*30);
			{
				/* "Ascended": the name of this modernised edition */
				static const char *sub = "A S C E N D E D";
				int sx = 600 - 15 * 16, sy = 158, gk;
				float pulse_k = sin((float)ticker_tick / 20.0f);
				for (gk = 2; gk >= 1; gk--) {
					int c = (int)(120 + pulse_k * 20) - gk * 30;
					draw_text_s(sx - gk, sy, sub, c, 2);
					draw_text_s(sx + gk, sy, sub, c, 2);
					draw_text_s(sx, sy - gk, sub, c, 2);
					draw_text_s(sx, sy + gk, sub, c, 2);
				}
				draw_text_s(sx, sy, sub, 235 + pulse_k * 20, 2);
			}
			{
				/* menu: double size and tappable on phones */
				static const char *tnames[5] = {"Continue", "New Game", "New Game (Wuss mode)", "New Game (Randomizer)", "Options"};
				int ts = ui_big ? 2 : 1;
				int rowh = ui_big ? 28 : 10;
				int ty0 = ui_big ? 282 : 310;
				int tx = ui_big ? (640 - 21*16)/2 : (640 - 14*8)/2;
				int k;
				for (k = 0; k < maxoptions; k++) {
					draw_text_s(tx, ty0 + k * rowh, tnames[k + 1 - can_continue], 255, ts);
					if (ui_big) Touch_MenuItem(k, tx - 48, ty0 + k * rowh - 6, 21*16 + 96, rowh);
				}
				if (ticker_tick >= 30) {
					int ay = ty0 + option * rowh;
					draw_text_s(tx - 17*ts, ay, "-", 205 + sin((float)ticker_tick / 5.0)*24, ts);
					draw_text_s(tx - 20*ts, ay, " >", 205 + sin((float)ticker_tick / 5.0)*24, ts);
					draw_text_s(tx - 19*ts, ay, " >", 190 + sin((float)ticker_tick / 5.0)*24, ts);
					draw_text_s(tx - 21*ts, ay, " >", 190 + sin((float)ticker_tick / 5.0)*24, ts);
					draw_text_s(tx - 18*ts, ay, " >", 165 + sin((float)ticker_tick / 5.0)*24, ts);
					draw_text_s(tx - 22*ts, ay, " >", 165 + sin((float)ticker_tick / 5.0)*24, ts);
				}
			}
	
			if (ticker_tick % 2 == 0) FX_TitleUpdate();
			FX_SubmitTitle();
			VideoUpdate();
			
			if (ticker_tick++ > 30) {
				int tap_go = 0;
				HandleEvents();
				if (menu_tap >= 0) {
					/* tapped a menu entry: pick it */
					if (menu_tap < maxoptions) { option = menu_tap; tap_go = 1; }
					menu_tap = -1;
				}
		
				if (key_held[K_UP]) {
					if (last_key != 1)
						if (option > 0) option--;
					last_key = 1;
				} else {
					if (key_held[K_DN]) {
						if (last_key != 2)
							if (option < maxoptions-1) option++;
						last_key = 2;
					} else {
						last_key = 0;
						if (key_held[K_SP] || enter_pressed || tap_go) {
							if (option == maxoptions - 1) {
								/* Options */
								ClearInput();
								OptionsScreen(title_pr);
								ClearInput();
								last_key = 3;
							} else {
								on_title = 0;
							}
						}
					}
				}
				
				if (voluntary_exit) {
					executable_running = 0;
					on_title = 0;
					GFX_Shutdown();
					Platform_Quit();
				}
			}
			
			EndCycle(10);
	
			light = 0;
			tick -= 2;
		}
		
		ClearInput();
		
		if (executable_running == 1) {
			SDL_FreeSurface(title);
			SDL_FreeSurface(title_pr);
			if ((option == 0) && can_continue) {
				DungeonPlay(SaveFileName());
			} else {
				if (option == (0 + can_continue)) {
					training = 0;
					rando_new_game = 0;
					DungeonPlay("");
				} else if (option == (1 + can_continue)) {
					training = 1;
					rando_new_game = 0;
					DungeonPlay("");
				} else {
					training = 0;
					rando_new_game = 1;
					DungeonPlay("");
				}
			}
			touch_gameplay = 0;
			// clean up
			ClearInput();
			DestroyDungeon();
			DestroyThings();
			on_title = 1;
			game_load = 0;
			
			game_running = 1;
		}
	}

//	if (argc >= 2) DungeonPlay(argv[1]);
//	else DungeonPlay("");

	GFX_Shutdown();
	SDL_Quit();
	return 0;
}

void DrawMeter(int x, int y, int n)
{
	static SDL_Surface *meter = NULL;
	SDL_Rect drawfrom, drawto;
	if (meter == NULL) {
		meter = IMG_Load("dat/i/meter.png");
		SDL_SetColorKey(meter, SDL_SRCCOLORKEY | SDL_RLEACCEL, 0);
	}
	
	drawfrom.x = 0;
	drawfrom.y = 6;
	drawfrom.w = 150;
	drawfrom.h = 6;
	
	drawto.x = x;
	drawto.y = y;
	
	SDL_BlitSurface(meter, &drawfrom, screen, &drawto);
	
	drawfrom.w = n*6;
	drawfrom.y = 0;
	
	SDL_BlitSurface(meter, &drawfrom, screen, &drawto);
}

void ProgressBarScreen(int part, float progress, char *message, float t_parts)
{
	GFX_Classic43(1);
	memset(screen->pixels, 0, screen->pitch*480);
	
	DrawRect(200, 217, 240, 50, 80);
	DrawRect(202, 219, 236, 46, 20);
	draw_text(232, 228, message, 255);
	DrawRect(232, 244, 176, 12, 128);
	DrawRect(234, 246, 172, 8, 0);
	
	if ((int)(172.0 * progress / t_parts + (172.0 / t_parts * part)) > 0) {
		DrawRect(234, 246, (int)(172.0 * progress / t_parts + (172.0 / t_parts * part)), 8, 200);
	}
	VideoUpdate();
	DummyEventPoll();
}

void LoadingScreen(int part, float progress)
{
	float t_parts;
	
	if (game_load) t_parts = 5.0;
	else t_parts = 3.0;
	
	ProgressBarScreen(part, progress, "Loading... please wait", t_parts);
	ClearInput();
}

void SavingScreen(int part, float progress)
{
	ProgressBarScreen(part, progress, "Saving... please wait", 4.0);
	ClearInput();
}

void Arc(SDL_Surface *s, int x, int y, int r, float dir)
{
	int bright;
	int i, c;
	float pdir, cdir, ndir;
	
	int l_x = x, l_y = y;
	int cx, cy, c1x, c1y, c2x, c2y;
	
	bright = rand()%128+63;
	i = 0;
	while (i < r) {
		i += rand()%5+25;
		pdir = dir + (float)(rand()%16)/16.0*2.0*(M_PI / 15.0);
		ndir = dir - (float)(rand()%16)/16.0*2.0*(M_PI / 15.0);
		cdir = dir + (float)(rand()%16)/16.0*2.0*(M_PI / 20.0) - (float)(rand()%16)/16.0*2.0*(M_PI / 20.0);

		bright += rand()%30;
		bright -= rand()%30;
		
		if (bright < 0) bright = 0;
		if (bright > 255) bright = 255;
		
		c1x = x + cos(pdir) * i;
		c1y = y + sin(pdir) * i;
		ThinLine(s, l_x, l_y, c1x, c1y, bright);
		c2x = x + cos(ndir) * i;
		c2y = y + sin(ndir) * i;
		ThinLine(s, l_x, l_y, c2x, c2y, bright);
		
		for (c = 0; c < 5; c++) {
			DrawRect(x + cos(dir - (M_PI / 10.0) + (float)(rand()%16)/16.0*2.0*(M_PI / 10.0)) * i, y + sin(dir - (M_PI / 10.0) +
					  (float)(rand()%16)/16.0*2.0*(M_PI / 10.0)) * i, 1, 1, rand()%128+63);
		}
		
		i += rand()%5+25;
		cx = x + cos(cdir) * i;
		cy = y + sin(cdir) * i;
		ThinLine(s, c1x, c1y, cx, cy, bright);
		ThinLine(s, c2x, c2y, cx, cy, bright);
		l_x = cx;
		l_y = cy;
	}
	
}

int DungeonPlay(char *fname)
{
	int ix,  iy;
	int off_x, off_y;
	int t = 0;
	int i, j;
	int lost_gems;
	int rg_x, rg_y, rg_v;
	int max_dist;
	int last_killed = 0;
	int n_arcs = 0;
	int can_move;
	int hud_r;
	
	float arcdir;
	
	char buf[50];
	
	expired_ms = 0;
	GFX_Classic43(1);
	GFX_BeginParticles(0);
	LoadingScreen(0, 0.0);
	if (fname[0] != 0) {
		LoadGame(fname);
	}

	RandomGenerateMap();
	InitEnemies();
	InitBossVars();

	PlayerDefaultStats();
	if (game_load) {
		first_game = 0;
		ReadPlayerData();   /* also restores the randomizer state */
		//Paint(rooms[0].x+1, rooms[0].y+1, rooms[0].w-2, rooms[0].h-2, "dat/d/fbossroom.loc");
	} else {
		player_x = map.w * 32 / 2 - PLAYERW/2;
		player_y = map.h * 32 / 2 - PLAYERH/2;
		if (rando_new_game) Rando_Generate();
		else Rando_Clear();
	}

	InitAutomap();

	if (game_load) CloseFile();

	/* test hook: stand just outside a doorway of an explored room with
	   at least n enemies, looking in */
	if (getenv("MERITOUS_TEST_PEEK")) {
		int want = atoi(getenv("MERITOUS_TEST_PEEK")), r, done = 0, i;
		for (r = 1; r < 3000 && !done; r++) {
			int rx = rooms[r].x, ry = rooms[r].y, rw = rooms[r].w, rh = rooms[r].h;
			if (rooms[r].room_type != 0 || rooms[r].enemies < want || rw < 8 || rh < 8) continue;
			/* doors on the bottom wall, then the top wall */
			for (i = 1; i < rw - 1 && !done; i++) {
				int side;
				for (side = 0; side < 1 && !done; side++) {   /* bottom wall: player below, looking up */
					int dx = rx + i, dy = side ? ry : ry + rh - 1, oy = side ? dy - 3 : dy + 3;
					if (TileData[Get(dx, dy)].Is_Passage && GetRoom(dx, oy) >= 0 && !TileData[Get(dx, oy)].Is_Solid
					    && rooms[GetRoom(dx, oy)].enemies == 0 && GetRoom(dx, oy) != r) {
						rooms[r].visited = 1;
						rooms[GetRoom(dx, oy)].visited = 1;
						ActivateEnemies(r);   /* as on a real first visit */
						player_x = dx * 32 + 8;
						player_y = oy * 32 + 4;
						checkpoint_x = player_x;
						checkpoint_y = player_y;
						done = 1;
					}
				}
			}
		}
	}
	/* test hooks: crystals, and stand on the first Alpha cache tile */
	if (getenv("MERITOUS_TEST_GEMS")) player_gems = atoi(getenv("MERITOUS_TEST_GEMS"));
	if (getenv("MERITOUS_TEST_CACHE")) {
		int tx, ty, found = 0;
		for (ty = 0; ty < map.h && !found; ty++) {
			for (tx = 0; tx < map.w && !found; tx++) {
				if (Get(tx, ty) == 28 && GetRoom(tx, ty) >= 0) {
					rooms[GetRoom(tx, ty)].visited = 1;
					player_x = tx * 32 + 8;
					player_y = ty * 32 + 4;
					checkpoint_x = player_x;
					checkpoint_y = player_y;
					found = 1;
				}
			}
		}
	}
	/* test hook: unlock the checkpoint rooms just after room 0 */
	if (getenv("MERITOUS_TEST_CHECKPOINTS")) {
		int r, n = 0;
		for (r = 1; r < 3000 && n < 2; r++) {
			if (rooms[r].checkpoint) {
				rooms[r].visited = 1;
				if (n == 0) {   /* stand on this room's teleport tile */
					player_x = rooms[r].x * 32 + (rooms[r].w / 2 * 32) + 8;
					player_y = rooms[r].y * 32 + (rooms[r].h / 2 * 32) + 4;
					checkpoint_x = player_x;
					checkpoint_y = player_y;
				}
				n++;
			}
		}
	}
	/* test hooks: MERITOUS_TEST_SHIELD=n gives an n layer reflect shield
	   (full); MERITOUS_TEST_CIRCUIT=n sets the circuit fill rate (and so its size) */
	if (getenv("MERITOUS_TEST_SHIELD")) {
		player_shield = atoi(getenv("MERITOUS_TEST_SHIELD"));
		shield_hp = player_shield;
	}
	if (getenv("MERITOUS_TEST_CIRCUIT")) circuit_fillrate = atoi(getenv("MERITOUS_TEST_CIRCUIT"));
	/* test hook: MERITOUS_TEST_COMPASS=1 starts next to a compass tile
	   (=2: on it) */
	if (getenv("MERITOUS_TEST_COMPASS")) {
		int x, y, on = atoi(getenv("MERITOUS_TEST_COMPASS")) == 2, found = 0;
		for (y = 0; y < map.h && !found; y++)
			for (x = 0; x < map.w && !found; x++)
				if (Get(x, y) == 53) {
					player_x = x * 32 + 8 + (on ? 0 : 64);
					player_y = y * 32 + 4;
					rooms[GetRoom(x, y)].visited = 1;
					found = 1;
				}
	}
	/* test hook: MERITOUS_TEST_EXPLORE=n marks the n nearest rooms explored */
	if (getenv("MERITOUS_TEST_EXPLORE")) {
		int n = atoi(getenv("MERITOUS_TEST_EXPLORE")), r, d;
		for (d = 0; d < 60 && n > 0; d++)
			for (r = 0; r < 3000 && n > 0; r++)
				if (rooms[r].s_dist == d && !rooms[r].visited) { rooms[r].visited = 1; explored++; n--; }
		InitAutomap();
	}
	/* test hook: MERITOUS_TEST_ROOM=n puts the player in a room with enemies */
	if (getenv("MERITOUS_TEST_ROOM")) {
		int want = atoi(getenv("MERITOUS_TEST_ROOM")), r;
		int mind = getenv("MERITOUS_TEST_DIST") ? atoi(getenv("MERITOUS_TEST_DIST")) : 0;
		checkpoint_x = player_x;
		checkpoint_y = player_y;
		for (r = 1; r < 3000; r++) {
			if (rooms[r].room_type == 0 && rooms[r].enemies >= want && rooms[r].s_dist >= mind && rooms[r].w >= 8 && rooms[r].h >= 8) {
				player_x = rooms[r].x * 32 + rooms[r].w * 16;
				player_y = rooms[r].y * 32 + rooms[r].h * 16;
				break;
			}
		}
	}

	/* test hook: MERITOUS_TEST_CRYSTALS=n scatters n crystals around the player */
	if (getenv("MERITOUS_TEST_CRYSTALS")) {
		int k, n = atoi(getenv("MERITOUS_TEST_CRYSTALS"));
		void SCreateGem(int x, int y, int r, int v);
		srand(7);
		for (k = 0; k < n; k++) {
			float a = k * 2.39996f, d = 40 + (k * 37) % 260;
			SCreateGem(player_x + 8 + cosf(a) * d, player_y + 12 + sinf(a) * d, GetRoom((player_x + 8) / 32, (player_y + 12) / 32), 5);
		}
	}

	/* the bot forgets the last game; MERITOUS_TEST_AUTOPLAY=goal,tactics
	   turns it on (test hook) */
	Autoplay_Reset();
	if (getenv("MERITOUS_TEST_AUTOPLAY")) {
		int g = 0, s = 1;
		sscanf(getenv("MERITOUS_TEST_AUTOPLAY"), "%d,%d", &g, &s);
		gfx_cfg.ap_goal = g; gfx_cfg.ap_style = s;
		Autoplay_Set(1);
	} else if (gfx_cfg.autoplay) Autoplay_Set(1);

	max_dist = 0;
	for (i = 0; i < 3000; i++) {
		if (rooms[i].s_dist > max_dist) {
			max_dist = rooms[i].s_dist;
		}
	}
	
	FX_Reset();
	GFX_Classic43(0);

	game_running = 1;
	while (game_running) {
		GFX_SetZoomEnabled(!voluntary_exit);
		/* menus / save screens may have switched to the 4:3 surface */
		GFX_Classic43(0);
		GFX_SetLayer(LAYER_WORLD);
		//sprintf(buf, "X: %d  Y: %d", (player_x + PLAYERW/2)/32*32 + PLAYERW/2, (player_y + PLAYERH/2)/32*32 + PLAYERH/2);
		//SDL_WM_SetCaption(buf, "MT");
		if (!game_paused) {
			if (player_dying > 30) {
				player_hp--;
				
				if (player_hp <= 0) {
					if (!training) player_lives--;
					lost_gems = player_gems / 3;
					player_gems -= lost_gems;
		
					lost_gems = lost_gems * 95 / 100;
					while (lost_gems > 0) {
						rg_x = rooms[player_room].x * 32 + 32 + rand()%(rooms[player_room].w*32-64);
						rg_y = rooms[player_room].y * 32 + 32 + rand()%(rooms[player_room].h*32-64);
						rg_v = rand() % (lost_gems / 4 + 2);
						CreateGem(rg_x, rg_y, player_room, rg_v);
						lost_gems -= rg_v;
					}
		
					player_dying = 0;
					shield_hp = 0;
					
					if ( (current_boss == 3) && (boss_fight_mode != 0) ) {
						player_x = enter_room_x;
						player_y = enter_room_y;
						prv_player_room = 1;
					} else {
						player_x = checkpoint_x;
						player_y = checkpoint_y;
					}
					scroll_home = 1;
					CircuitBullets(player_x, player_y, 100);
					player_hp = 3 + (player_shield == 30)*3;
				} else {
					player_dying = 0;
				}
			}
		}
		
		circuit_size = 250 + 50*(circuit_fillrate + circuit_recoverrate);
		
		if (magic_circuit > 0) {
			circuit_range = (sqrt(magic_circuit + 1) * 6 + min(magic_circuit / 2, 50))*1.66;
			if (artifacts[3]) circuit_range += circuit_range / 2.4;
		} else circuit_range = -1;
		player_room = GetRoom(player_x/32, player_y/32);

		if (player_room != prv_player_room) {
			SetTonedPalette((float)rooms[player_room].s_dist / (float)max_dist);
			prv_player_room = player_room;
			RecordRoom(player_room);
			
			enter_room_x = player_x;
			enter_room_y = player_y;
						
			if (rooms[player_room].room_type == 2) {
				// lock the doors
				LockDoors(player_room);
				// it's a boss room
				BossRoom(player_room);
			}
			if (((rooms[player_room].checkpoint)||(player_room==0))&&(!artifacts[11])) {
				checkpoint_x = rooms[player_room].x * 32 + (rooms[player_room].w / 2 * 32) + 8;
				checkpoint_y = rooms[player_room].y * 32 + (rooms[player_room].h / 2 * 32) + 4;
			}
			if (rooms[player_room].visited == 0) {
				rooms[player_room].visited = 1;
				explored++;
				
				if (explored == 3000) {
					agate_knife_loc = player_room;
				}
				
				ActivateRoom(player_room);
			}
		}
		
		if (last_killed != killed_enemies) {
			SetTonedPalette((float)rooms[player_room].s_dist / (float)max_dist);
			last_killed = killed_enemies;
		} else {
			if ((player_room == 0)&&(artifacts[11] == 1)) {
				SetTonedPalette(0);
			}
		}

		if (!map_enabled) {
			{
				int tcx, tcy;
				if (FX_TeleportCamera(&tcx, &tcy)) {
					scroll_x = tcx - WORLD_W/2;
					scroll_y = tcy - WORLD_H/2;
				} else {
					ScrollTo(player_x + PLAYERW/2 - WORLD_W/2, player_y + PLAYERH/2 - WORLD_H/2);
				}
			}
			DrawLevel(scroll_x, scroll_y, 1, 1);
			//DrawLevel(player_x + 8 - 320, player_y + 12 - 240);
	
			if (FX_TeleportActive()) {
				/* the player is a cloud of light right now (fx.c) */
			} else if (player_dying == 0) {
				GFX_SetLayer(LAYER_EMISSIVE);
				DrawPsiPull();
				DrawShield();
				
				if (magic_circuit > 0) {
					if (player_dying == 0) {
						if (circuit_release == 0) {
							arcdir = RandomDir();
							n_arcs = 1 + (circuit_size / 200 + 2) * magic_circuit / circuit_size;
							for (i = 0; i < n_arcs; i++) {
								Arc(screen, player_x - scroll_x + PLAYERW/2, player_y - scroll_y + PLAYERH/2, circuit_range, arcdir);
								arcdir += (float)(rand()%16) / 16.0 * (M_PI*2/(float)n_arcs);
							}
						}
					}
				}
			
				GFX_SetLayer(LAYER_SPRITE);
				DrawPlayerGame(WORLD_W/2 - 8, WORLD_H/2 - 12, player_dir, player_wlk / wlk_wait);
			} else {
				GFX_SetLayer(LAYER_SPRITE);
				if (t % 2 == 0) DrawPlayerGame(WORLD_W/2 - 8, WORLD_H/2 - 12, player_dir, player_wlk / wlk_wait);
	
				if (!game_paused)
					player_dying++;
			}
			t++;
			GFX_SetLayer(LAYER_SPRITE);
			if ((boss_fight_mode != 0)&&(boss_fight_mode < 23)&&(!game_paused)) {
				BossControl();
			}
			DrawEntities();
			GFX_SetLayer(LAYER_EMISSIVE);
			if (!game_paused) MoveEntities();
			
			if (boss_fight_mode == 2) {
				DrawBossHP(100);
			}
			
			if (rooms[player_room].room_type == 5) {
				DrawPowerObject();
			}
			if ( (rooms[player_room].room_type == 6) && (current_boss == 3) ) {
				DrawPowerObject();
			}
			if ((rooms[player_room].room_type == 4) && ((player_room % 1000) == 999)) {
				DrawPowerObject();
			}
			if (player_room == agate_knife_loc) {
				{
					static float agate_t = 0.0;
					static SDL_Surface *agate_knife = NULL;
					int xpos, ypos;
					int room_w, room_h;
					int room_x, room_y;
					
					room_x = rooms[player_room].x * 32 + 32;
					room_y = rooms[player_room].y * 32 + 32;
					room_w = rooms[player_room].w * 32 - 64;
					room_h = rooms[player_room].h * 32 - 64;
					
					SDL_Rect draw_to;
					if (agate_knife == NULL) {
						agate_knife = IMG_Load("dat/i/agate.png");
						SDL_SetColorKey(agate_knife, SDL_SRCCOLORKEY | SDL_RLEACCEL, 0);
					}
					xpos = (int)((sin(agate_t * 1.33)*0.5+0.5) * (float)room_w) + room_x;
					ypos = (int)((cos(agate_t * 0.7)*0.5+0.5) * (float)room_h) + room_y;
					
					if (dist(player_x, player_y, xpos, ypos) < 20) {
						agate_knife_loc = -1;
						specialmessage = 50;
						specialmessagetimer = 150;
						SND_Pos("dat/a/crystal2.wav", 128, 0);
						
						player_shield = 30;
						circuit_fillrate = 30;
						circuit_recoverrate = 30;
						player_hp = 6;
					}
					draw_to.x = xpos - 16 - scroll_x;
					draw_to.y = ypos - 16 - scroll_y;
					
					SDL_BlitSurface(agate_knife, NULL, screen, &draw_to);
										
					agate_t += 0.05;
				}
			}
			
			if (opening_door_i > 0) {
				DrawArtifactOverhead(opening_door_n);
				for (i = 0; i < 5; i++) {
					j = i * 50 - 250 + (opening_door_i * 5);
					if (j > 0) {
						DrawCircle(player_x - scroll_x, player_y - scroll_y, j, 255);
					}
				}
				
				if (!game_paused) {
					opening_door_i++;
					if (opening_door_i >= 100) {
						opening_door_i = 0;
						Put(opening_door_x, opening_door_y, Get(opening_door_x, opening_door_y) - 38 + 13, GetRoom(opening_door_x, opening_door_y));
					}
				}
			}
	
			if (circuit_release > 0) {
				DrawCircle(release_x - player_x + WORLD_W/2, release_y - player_y + WORLD_H/2, circuit_release * release_range / 20, sin((float)circuit_release / 20.0)*127+127);
				if (!game_paused) {
					CircuitBullets(release_x, release_y, circuit_release * release_range / 20);
					//HurtEnemies(release_x, release_y, circuit_release * release_range / 20, release_str);
					circuit_release+=2;
		
					if (circuit_release > 24) {
						circuit_release = 0;
						HurtEnemies(release_x, release_y, release_range, release_str);
						if (boss_fight_mode == 2) TryHurtBoss(release_x, release_y, release_range, release_str);
					}
				}
			}
	
			if (!game_paused) {
				if (shield_hp < player_shield) {
					shield_recover += player_shield * 3 / (3 - training - (player_shield == 30));
					if (artifacts[1]) shield_recover += player_shield * 3 / (3 - training - (player_shield == 30));
					if (shield_recover >= 50) {
						shield_hp++;
						shield_recover -= 50 - (player_shield == 30)*25;
					}
				}
			}
		}
		
		if (!game_paused) FX_Update();
		FX_SubmitWorld();
		GFX_SetLayer(LAYER_UI);

		hud_r = SCREEN_W - 640;
		DrawRect(0, 0, SCREEN_W, 29, 0);
		DrawRect(1, 1, SCREEN_W-2, 27, 32);
		DrawRect(2, 2, SCREEN_W-4, 25, 64);
		
		if (!tele_select) {
			sprintf(buf, "Psi Crystals: %d", player_gems);
			draw_text(3, 3, buf, 200);
			sprintf(buf, "Explored: %.1f%% (%d/%d rooms)", (float)explored/30.0, explored, 3000);
			draw_text(3, 11, buf, 200);
			sprintf(buf, "Cleared: %.1f%% (%d/%d monsters)", (float)killed_enemies/(float)total_enemies*100.0, killed_enemies, total_enemies);
			draw_text(3, 19, buf, 200);
			
			draw_text(hud_r + 316, 3, "Reflect shield", (player_gems >= UpgradePrice(0))&&(player_shield!=30) ? (231 + (t%13)*2) : 200);
			DrawMeter(hud_r + 434, 3, player_shield);
			
			draw_text(hud_r + 316, 11, "Circuit charge", (player_gems >= UpgradePrice(1))&&(circuit_fillrate!=30) ? (231 + (t%13)*2) : 200);
			DrawMeter(hud_r + 434, 11, circuit_fillrate);
			
			draw_text(hud_r + 316, 19, "Circuit refill", (player_gems >= UpgradePrice(2))&&(circuit_recoverrate!=30) ? (231 + (t%13)*2) : 200);
			DrawMeter(hud_r + 434, 19, circuit_recoverrate);
			
		} else {
			draw_text(hud_r/2 + 80, 11-6, "Use the movement keys to locate a checkpoint. Press ENTER to", 240);
			draw_text(hud_r/2 + 52, 11+6, "teleport to this checkpoint. Press ESCAPE or TAB once you are done.", 240);
		}
		
		if (!training) {
			buf[0] = 30;
		
			if (player_lives <= 99) {
				if (player_lives < 10) {
					sprintf(buf+1, " %d", player_lives);
				} else {
					sprintf(buf+1, "%d", player_lives);
				}
			} else {
				sprintf(buf+1, "**");
			}
			
			draw_text(hud_r + 615, 4, buf, 200);
			
			DrawRect(hud_r + 615, 13, 24, 4, 240);
			DrawRect(hud_r + 616, 14, 22, 2, 0);
			i = (player_lives_part * 22 / 88);
			if (i > 0) {
				DrawRect(hud_r + 616, 14, i, 2, 160 + (t % 40));
			}
		}
		
		if (player_shield != 30) {
			for (i = 0; i < player_hp; i++) {
				buf[i] = 3;
			}
			buf[player_hp]=0;
		} else {
			for (i = 0; i < (player_hp / 2); i++) {
				buf[i] = 3;
			}
			if ((player_hp % 2) == 1) {
				buf[(player_hp + 1) / 2 - 1] = 2;
			}
			buf[(player_hp+1)/2]=0;
		}
		
		draw_text(hud_r + 615, 18 - (5*training), buf, 200);

		DrawRect(0, 466, SCREEN_W, 14, 0);
		DrawRect(1, 467, SCREEN_W-2, 12, 32);
		DrawRect(2, 468, SCREEN_W-4, 10, 64);
		
		DrawCircuit();
		DrawArtifacts();
		Autoplay_DrawHUD();
		
		SpecialTile((player_x+PLAYERW/2)/32, (player_y+PLAYERH/2)/32);

		if (map_enabled) DisplayAutomap();
		
		if ((boss_fight_mode != 0)&&(boss_fight_mode == 23)&&(!game_paused)) {
			BossControl();
		}
		if ( (boss_dlg != 0) && (!game_paused)) {
			BossDialog();
		}
		
		if (game_paused && (!map_enabled) && (!voluntary_exit)) {
			if (ui_big) {
				/* phones: big box with Resume and Options buttons */
				int pw = 480, ph = 150, px = (SCREEN_W - pw) / 2, py = (480 - ph) / 2;
				int bw2 = 200, bh2 = 50, by2 = py + ph - bh2 - 20;
				int b1 = px + 26, b2 = px + pw - 26 - bw2;
				for (i = 0; i < 10; i++) {
					DrawRect(px - i, py - i, pw + 2*i, ph + 2*i, 64 - i*5);
				}
				draw_text_s((SCREEN_W - 6 * 24) / 2, py + 20, "Paused", 255, 3);
				DrawRect(b1, by2, bw2, bh2, 160);
				DrawRect(b1 + 3, by2 + 3, bw2 - 6, bh2 - 6, 40);
				draw_text_s(b1 + (bw2 - 6 * 16) / 2, by2 + 17, "Resume", 255, 2);
				DrawRect(b2, by2, bw2, bh2, 160);
				DrawRect(b2 + 3, by2 + 3, bw2 - 6, bh2 - 6, 40);
				draw_text_s(b2 + (bw2 - 7 * 16) / 2, by2 + 17, "Options", 255, 2);
				Touch_MenuItem(3, b1, by2, bw2, bh2);
				Touch_MenuItem(4, b2, by2, bw2, bh2);
			} else {
			for (i = 0; i < 10; i++) {
				DrawRect((SCREEN_W - 6 * 8) / 2 - i, (480 - 8) / 2 - i, 6*8 + 2*i, 8 + 2*i, 64 - i*5);
			}
			draw_text((SCREEN_W - 6 * 8) / 2, (480 - 8) / 2, "Paused", 255);
			}
			
			{
				int t_days;
				int t_hours;
				int t_minutes;
				int t_seconds;
				
				t_seconds = (expired_ms / 1000) % 60;
				t_minutes = ((expired_ms / 1000) / 60) % 60;
				t_hours = (((expired_ms / 1000) / 60) / 60) % 24;
				t_days = (((expired_ms / 1000) / 60) / 60) / 24;
				
				if (t_days > 0) {
					sprintf(buf, "%dd %dh %dm %ds", t_days, t_hours, t_minutes, t_seconds);
				} else {
					if (t_hours > 0) {
						sprintf(buf, "%dh %dm %ds", t_hours, t_minutes, t_seconds);
					} else {
						sprintf(buf, "%dm %ds", t_minutes, t_seconds);
					}
				}
				draw_text(SCREEN_W - 4 - strlen(buf)*8, 470, buf, 255);
			}
		}
		
		if (voluntary_exit && ui_big) {
			/* phones: big prompt with two buttons */
			int qw = 540, qh = 170, qx = (SCREEN_W - qw) / 2, qy = (480 - qh) / 2;
			int bw2 = 220, bh2 = 50, by2 = qy + qh - bh2 - 22;
			DrawRect(qx, qy, qw, qh, 128);
			DrawRect(qx + 8, qy + 8, qw - 16, qh - 16, 64);
			draw_text_s((SCREEN_W - 30 * 16) / 2, qy + 30, "Are you sure you want to quit?", 255, 2);
			DrawRect(qx + 30, by2, bw2, bh2, 160);
			DrawRect(qx + 33, by2 + 3, bw2 - 6, bh2 - 6, 40);
			draw_text_s(qx + 30 + (bw2 - 4 * 16) / 2, by2 + 17, "Quit", 255, 2);
			DrawRect(qx + qw - 30 - bw2, by2, bw2, bh2, 160);
			DrawRect(qx + qw - 27 - bw2, by2 + 3, bw2 - 6, bh2 - 6, 40);
			draw_text_s(qx + qw - 30 - bw2 + (bw2 - 12 * 16) / 2, by2 + 17, "Keep playing", 255, 2);
			Touch_MenuItem(1, qx + 30, by2, bw2, bh2);
			Touch_MenuItem(2, qx + qw - 30 - bw2, by2, bw2, bh2);
		} else if (voluntary_exit) {
			DrawRect(hud_r/2 + 152, 200, 336, 80, 128);
			DrawRect(hud_r/2 + 160, 208, 320, 64, 64);
			draw_text((SCREEN_W - 30 * 8) / 2, (480 - 8) / 2 - 4, "Are you sure you want to quit?", 255);
			draw_text((SCREEN_W - 23 * 8) / 2, (480 - 8) / 2 + 4, "Press enter to confirm.", 255);
		}
		
		VideoUpdate();
		
		MusicUpdate();
		
		EndCycle(0);
		
		can_move = 1;
		
		if ((player_dying != 0) && (player_hp <= 1)) can_move = 0;
		if (rooms[player_room].room_type == 5)
			if (CanGetArtifact())
				if (Get((player_x+PLAYERW/2)/32, (player_y+PLAYERH/2)/32)==42)
					if (rooms[player_room].enemies == 0)
						can_move = 0;
						
		if (rooms[player_room].room_type == 6)
			if (CanGetArtifact())
				if (PlayerDist(rooms[player_room].w * 16 + rooms[player_room].x * 32,
							rooms[player_room].h * 16 + rooms[player_room].y * 32) < 32)
					if (rooms[player_room].enemies == 0)
						if (current_boss == 3)
							can_move = 0;
					
		if (scroll_home != 0) can_move = 0;
		if (boss_fight_mode == 1) can_move = 0;
		if (boss_fight_mode >= 3) can_move = 0;
		if (opening_door_i != 0) can_move = 0;
		if (FX_TeleportActive()) can_move = 0;
		if (game_paused) can_move = 0;
		
		HandleEvents();
		if (menu_tap >= 0) {
			/* taps on the quit prompt / pause box (phones) */
			if (voluntary_exit && menu_tap == 1) enter_pressed = 1;
			else if (voluntary_exit && menu_tap == 2) { voluntary_exit = 0; game_paused = 0; }
			else if (menu_tap == 3 && game_paused && !map_enabled && !voluntary_exit) game_paused = 0;
			else if (menu_tap == 5 && Autoplay_On() && !game_paused && !voluntary_exit) {
				/* phones: a tap on the autoplay status line hands control back */
				Autoplay_Set(0);
				GFX_Toast("Autoplay: off");
			}
			else if (menu_tap == 4 && game_paused && !map_enabled && !voluntary_exit) {
				/* phones: options from the pause box; back to the pause box after */
				menu_tap = -1;
				InGameOptions();
			}
			menu_tap = -1;
		}
		Autoplay_Frame();
		if (map_enabled) {
			game_paused = 1;
		}
		touch_gameplay = !game_paused && !map_enabled && !voluntary_exit;
		touch_auto_button = (gfx_cfg.ap_button && touch_gameplay) ? (Autoplay_On() ? 2 : 1) : 0;
		
		if (can_move) {
			
			ix = player_x;
			iy = player_y;
			off_x = 0;
			off_y = 0;
			if (key_held[K_UP] && !key_held[K_DN]) {
				iy -= player_walk_speed * (artifacts[4]?1.4:1);
				player_dir = 0;
			}
			if (key_held[K_DN] && !key_held[K_UP]) {
				iy += player_walk_speed * (artifacts[4]?1.4:1);;
				player_dir = 1;
				off_y = 24;
			}
			if (key_held[K_LT] && !key_held[K_RT]) {
				ix -= player_walk_speed * (artifacts[4]?1.4:1);;
				if (!(key_held[K_UP] || key_held[K_DN])) {
					player_dir = 3;
				}
			}
			if (key_held[K_RT] && !key_held[K_LT]) {
				off_x = 16;
				ix += player_walk_speed * (artifacts[4]?1.4:1);;
				if (!(key_held[K_UP] || key_held[K_DN])) {
					player_dir = 2;
					
				}
			}
			if ((key_held[K_SP])&&(magic_circuit >= 0)) {
				magic_circuit += (circuit_fillrate * (3+training+(circuit_fillrate==30))/3);
			} else {
				if (magic_circuit < 0) {
					magic_circuit += (circuit_recoverrate * (3+training+(circuit_recoverrate==30))/3);
					if (magic_circuit > 0) magic_circuit = 0;
				} else {
					if (magic_circuit > 0) {
						ReleaseCircuit();
					}
				}
			}

			if (magic_circuit > circuit_size) magic_circuit = circuit_size;
			
			if ((ix!=player_x)||(iy!=player_y)) {
				// Are we changing to a new square?
				if (((player_x / 32)!=((ix+off_x) / 32)) || ((player_y / 32)!=((iy+off_y) / 32))) {
					//printf("%d\n", tile);
					if (TouchTile(ix, iy)) {
						player_wlk = (player_wlk + 1 + artifacts[4]*3) % (4*wlk_wait);
					} else {
						if (TouchTile(player_x, iy)) {
							player_wlk = (player_wlk + 1 + artifacts[4]*3) % (4*wlk_wait);
						} else {
							if (TouchTile(ix, player_y)) {
								player_wlk = (player_wlk + 1 + artifacts[4]*3) % (4*wlk_wait);
								if (off_x > 0) player_dir = 2;
								else player_dir = 3;
							}
						}
						
					}
				} else {
					player_x = ix;
					player_y = iy;
					
					player_wlk = (player_wlk + 1 + artifacts[4]*3) % (4*wlk_wait);
				}
			}
		}
		
		if ((t % (33 * 10))==(33 * 10 - 1)) {
			ActivateRand();
		}
		
		if (voluntary_exit && enter_pressed) {
			voluntary_exit = 0;
			game_running = 0;
			game_paused = 0;
		}
		
		if ((player_lives == 0) && (!training)) {
			break;
		}
		if (show_ending) {
			break;
		}
	}
	
	if (show_ending) {
		show_ending = 0;
		ShowEnding();
	}
	
	if ((player_lives == 0) && (!training)) {
		GFX_Classic43(1);
		SDL_FillRect(screen, NULL, 0);
		draw_text(252, 236, "G A M E   O V E R", 255);
		VideoUpdate();
		SDL_Delay(2000);
	}
	GFX_Classic43(1);
	
	return 0;
}

void UpRoom()
{
	int i, nd;
	
	nd = rooms[player_room].s_dist + 1;
	
	for (i = 0; i < 3000; i++) {
		if (rooms[i].s_dist == nd) {
			player_x = rooms[i].x * 32 + 64;
			player_y = rooms[i].y * 32 + 64;
		}
	}
}

void CancelVoluntaryExit()
{
	if (voluntary_exit) {
		voluntary_exit = 0;
		game_paused = 0;
	}
}

void HandleEvents()
{
	unsigned short db;
	static SDL_Event event;
	int pressed_tab = 0;
	
	if (PLAYBACK) {
		db = fgetc(record_file);
		db |= fgetc(record_file) << 8;
		
		key_held[K_UP] = (db & 0x0001)>0;
		key_held[K_DN] = (db & 0x0002)>0;
		key_held[K_LT] = (db & 0x0004)>0;
		key_held[K_RT] = (db & 0x0008)>0;
		key_held[K_SP] = (db & 0x0010)>0;
		enter_pressed  = (db & 0x0020)>0;
		map_enabled    = (db & 0x0040)>0;
		game_running   = (db & 0x0080)>0;
		game_paused    = (db & 0x0100)>0;
		voluntary_exit = (db & 0x0200)>0;
		pressed_tab    = (db & 0x0400)>0;
		tele_select    = (db & 0x0800)>0;

		return;
	}
	
	if (pressed_tab) {
		c_scroll_x = player_x;
		c_scroll_y = player_y;
	}
	
	enter_pressed = 0;
		while (SDL_PollEvent(&event)) {
			if (GFX_HandleEvent(&event)) continue;
			if (touch_menu_event && event.type == touch_menu_event) {
				menu_tap = event.user.code;
				menu_tap_x = (int)(intptr_t)event.user.data1;
				menu_tap_y = (int)(intptr_t)event.user.data2;
				continue;
			}
			if (event.type == SDL_KEYDOWN && event.key.repeat) continue;
			if (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_ESCAPE) {
				/* Escape is fixed: close the map, or ask to quit */
				if (map_enabled) {
					map_enabled = 0;
					game_paused = 0;
					tele_select = 0;
				} else {
					voluntary_exit ^= 1;
					game_paused = voluntary_exit;
				}
			} else if (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_F10) {
				/* autoplay on / off at any time */
				Autoplay_Set(!Autoplay_On());
				GFX_Toast(Autoplay_On() ? (ui_big ? "Autoplay: on (tap AUTO to take over)" : "Autoplay: on (F10 to take over)") : "Autoplay: off");
				CancelVoluntaryExit();
			} else if (event.type == SDL_KEYDOWN && event.key.keysym.sym == SDLK_F9 && getenv("MERITOUS_TEST_SAVEKEY") && getenv("MERITOUS_SAVE")) {
				/* test hook: save to the MERITOUS_SAVE file */
				DoSaveGame();
			} else if (event.type == SDL_KEYDOWN) {
				/* everything else goes through the key bindings (input.c) */
				switch (Input_ActionForKey(event.key.keysym.sym)) {
					case ACT_UP:
						key_held[K_UP] = 1;
						CancelVoluntaryExit();
						break;
					case ACT_DOWN:
						key_held[K_DN] = 1;
						CancelVoluntaryExit();
						break;
					case ACT_LEFT:
						key_held[K_LT] = 1;
						CancelVoluntaryExit();
						break;
					case ACT_RIGHT:
						key_held[K_RT] = 1;
						CancelVoluntaryExit();
						break;
					case ACT_CHARGE:
						key_held[K_SP] = 1;
						CancelVoluntaryExit();
						break;
					case ACT_ACTIVATE:
						enter_pressed = 1;
						break;
					case ACT_MAP:
						if (tele_select) {
							map_enabled = 0;
							game_paused = 0;
							tele_select = 0;
						} else {
							pressed_tab = 1;
							map_enabled ^= 1;
							game_paused = map_enabled;
							c_scroll_x = player_x;
							c_scroll_y = player_y;
						}
						CancelVoluntaryExit();
						break;
					case ACT_HELP:
						CancelVoluntaryExit();
						ShowHelp();
						break;
					case ACT_PAUSE:
						game_paused ^= 1;
						CancelVoluntaryExit();
						break;
					case ACT_OPTIONS:
						CancelVoluntaryExit();
						InGameOptions();
						break;
					default:
						break;
				}
			}
			if (event.type == SDL_KEYUP) {
				switch (Input_ActionForKey(event.key.keysym.sym)) {
					case ACT_UP: key_held[K_UP] = 0; break;
					case ACT_DOWN: key_held[K_DN] = 0; break;
					case ACT_LEFT: key_held[K_LT] = 0; break;
					case ACT_RIGHT: key_held[K_RT] = 0; break;
					case ACT_CHARGE: key_held[K_SP] = 0; break;
					default: break;
				}
			}
			if (event.type == SDL_QUIT) {
				voluntary_exit = 1;
			}
		}
		
	if (RECORDING) {
		db = 0;
		
		db |= 0x0001 * key_held[K_UP];
		db |= 0x0002 * key_held[K_DN];
		db |= 0x0004 * key_held[K_LT];
		db |= 0x0008 * key_held[K_RT];
		db |= 0x0010 * key_held[K_SP];
		db |= 0x0020 * enter_pressed;
		db |= 0x0040 * map_enabled;
		db |= 0x0080 * game_running;
		db |= 0x0100 * game_paused;
		db |= 0x0200 * voluntary_exit;
		db |= 0x0400 * pressed_tab;
		db |= 0x0800 * tele_select;
		
		fputc(db & 0x00FF, record_file);
		fputc((db & 0xFF00)>>8, record_file);
		return;
	}
	
}

void DrawLevel(int off_x, int off_y, int hide_not_visited, int fog_of_war)
{
	static SDL_Surface *tiles = NULL;
	static SDL_Surface *fog = NULL;
	Uint8 *pp;
	SDL_Rect tilerec, screenrec;
	int x, y, i;
	int resolve_x, resolve_y;
	
	GFX_SetLayer(LAYER_WORLD);
	DrawRect(0, 0, WORLD_W, WORLD_H, 255);
	
	if (tiles == NULL) {
		tiles = IMG_Load("dat/i/tileset.png");
		fog = IMG_Load("dat/i/tileset.png");
				
		pp = fog->pixels;
		
		for (i = 0; i < fog->w*fog->h; i++) {
			*pp = *pp / 2 + 128;
			pp++;
		}
	}
	for (y = 0; y < WORLD_H / 32 + 1; y++) {
		for (x = 0; x < WORLD_W / 32 + 1; x++) {
			resolve_x = x + (off_x/32);
			resolve_y = y + (off_y/32);
			
			if ((GetVisited(resolve_x, resolve_y) == 0)&&(player_room != GetRoom(resolve_x, resolve_y))&&(hide_not_visited)) {
				tilerec.x = 17 * 32;
			} else {
				tilerec.x = Get(resolve_x, resolve_y) * 32;
			}
			tilerec.y = 0;
			tilerec.w = 32;
			tilerec.h = 32;
			
			screenrec.x = x*32 - ( (off_x) %32);
			screenrec.y = y*32 - ( (off_y) %32);
			
			if ((player_room != GetRoom(resolve_x, resolve_y))&&(fog_of_war)) {
				SDL_BlitSurface(fog, &tilerec, screen, &screenrec);
			} else {
				SDL_BlitSurface(tiles, &tilerec, screen, &screenrec);
			}
		}
	}
}

static SDL_Surface *playersprite = NULL;

static void LoadPlayerSprite()
{
	if (playersprite == NULL) {
		playersprite = IMG_Load("dat/i/player.png");
		SDL_SetColorKey(playersprite, SDL_SRCCOLORKEY | SDL_RLEACCEL, 0);
	}
}

/* Copies the player's current 16x24 animation frame (0 = transparent).
   Used by the teleport effect in fx.c. */
void GetPlayerSpritePixels(Uint8 *out)
{
	int x, y;
	int frm = player_wlk / wlk_wait;
	LoadPlayerSprite();
	for (y = 0; y < 24; y++) {
		Uint8 *row = (Uint8 *)playersprite->pixels + (player_dir * 24 + y) * playersprite->pitch + frm * 16;
		for (x = 0; x < 16; x++) out[y * 16 + x] = row[x];
	}
}

/* The player during gameplay: a 3D model, the animated sprite (enhanced
   graphics) or the original sprite. */
void DrawPlayerGame(int x, int y, int pl_dir, int pl_frm)
{
	LoadPlayerSprite();
	if (GFX_Model3D(M3D_PLAYER)) {
		float charge = (magic_circuit > 0 && circuit_size > 0) ? (float)magic_circuit / circuit_size : 0.0f;
		MDL_Player(player_x, player_y, pl_dir, charge);
		return;
	}
	if (!GFX_IsClassic43() && GFX_AnimActive()) {
		ANIM_DrawPlayer(playersprite, screen, x, y, pl_dir, pl_frm, player_x, player_y);
		return;
	}
	DrawPlayer(x, y, pl_dir, pl_frm);
}

void DrawPlayer(int x, int y, int pl_dir, int pl_frm)
{
	SDL_Rect playerrec, screenrec;
	
	LoadPlayerSprite();
	
	playerrec.x = pl_frm * 16;
	playerrec.y = pl_dir * 24;
	playerrec.w = 16;
	playerrec.h = 24;
	
	screenrec.x = x;
	screenrec.y = y;
	
	SDL_BlitSurface(playersprite, &playerrec, screen, &screenrec);
}

void SetGreyscalePalette()
{
	SDL_Color grey[256];
	SDL_Color pal[256];
	int i;
	
	float ip;
	
	for (i = 0; i < 256; i++) {
		grey[i].r = grey[i].g = grey[i].b = i;
	}
	
	for (i = 0; i < 256; i++) {
		ip = (float)i / 255.0;
		pal[i].r = (cos(ip * M_PI / 2.0 + M_PI) + 1.0) * 255;
		pal[i].g = (sin(ip * M_PI / 2.0) * 255 + i) / 2;
		pal[i].b = sin(ip * M_PI / 2.0) * 255;
	}
	
	SDL_SetPalette(screen, SDL_LOGPAL, grey, 0, 256);
	SDL_SetPalette(screen, SDL_PHYSPAL, pal, 0, 256);
}

void SetTonedPalette(float dct)
{
	SDL_Color pal[256];
	float pct = 1.0 - dct;
	float rp_dct, rp_pct;
	float ip;
	int ec;
	int i;
	static int tk = 0;
	
	ec = rooms[player_room].enemies;
	
	if (ec < 50) {
		rp_dct = (float)ec / 50.0;
	} else {
		rp_dct = 1.0;
	}
	rp_pct = 1.0 - rp_dct;
	
	if ( (player_room == 0) && (current_boss == 3) && (boss_fight_mode >= 3) ) {
		if (boss_fight_mode == 23) {
			for (i = 0; i < 256; i++) {
				pal[i].r = i;
				pal[i].g = i;
				pal[i].b = i;
			}
		} else {
			tk++;
			pct = sin((float)tk / 20.0 * M_PI) * (0.5 - (float)(boss_fight_mode-3)*0.025) + (0.5 - (float)(boss_fight_mode-3)*0.025);
			
			if (magic_circuit < 0.1) pct = 1.0;

			for (i = 0; i < 256; i++) {
				ip = (float)i / 255.0;
				pal[i].r = 255 - (255 - (cos(ip * M_PI / 2.0 + M_PI) + 1.0) * 255)*pct;
				pal[i].g = 255 - (255 - i)*pct;
				pal[i].b = 255 - (255 - sin(ip * M_PI / 2.0) * 255) * pct;
			}
			
			
			pal[1].r = 0;
			pal[1].g = 0;
			pal[1].b = 0;
		}
	} else {
		if (artifacts[11]) {
			if (player_room == 0) {
				tk++;
				pct = sin((float)tk / 33.0 * M_PI) * 0.5 + 0.5;
				for (i = 0; i < 256; i++) {
					pal[i].r = i;
					pal[i].g = (i / 3)*pct;
					pal[i].b = (i * 2 / 3)*pct;
				}
			} else {
				for (i = 0; i < 256; i++) {
					ip = (float)i / 255.0;
					pal[i].r = i;
					pal[i].g = i * dct;
					pal[i].b = (cos(ip * M_PI / 2.0 + M_PI) + 1.0) * 255 * dct;
				}
			}
			
			if ( (current_boss == 3) && (player_shield == 30) && (player_room == 0)) {
				if (boss_lives <= 1) {
					tk++;
					for (i = 0; i < 256; i++) {
						pct = sin((float) (tk + i) / 24.0 * M_PI) * 0.5 + 0.5;
						
						pal[i].r = (i * 0.5 + 128)*pct;
						pal[i].g = i * 0.5 + 128;
						pal[i].b = (i * 0.5 + 128)*pct;
					}
				}
			}
		} else {
			for (i = 0; i < 256; i++) {
				ip = (float)i / 255.0;
				pal[i].r = (((cos(ip * M_PI / 2.0 + M_PI) + 1.0) * 255)*pct + i*dct)*rp_pct + (sin(ip * M_PI / 2.0) * 207 + 48)*rp_dct;
				pal[i].g = (i)*rp_pct + ((cos(ip * M_PI / 2.0 + M_PI) + 1.0) * 255)*rp_dct;
				pal[i].b = ((sin(ip * M_PI / 2.0) * 255 * pct)+((cos(ip * M_PI / 2.0 + M_PI) + 1.0) * 255 * dct))*rp_pct + ((cos(ip * M_PI / 2.0 + M_PI) + 1.0) * 255)*rp_dct;
			}
		}
	}
	
	SDL_SetPalette(screen, SDL_PHYSPAL, pal, 0, 256);
}

void SetTitlePalette(int curve_start, int curve_end)
{
	SDL_Color pal[256];
	int ec;
	int i;
	
	for (i = 0; i < 256; i++) {
		ec = (i - curve_start) * 255 / (curve_end-curve_start);
		if (ec < 0) ec = 0;
		if (ec > 255) ec = 255;
		
		pal[i].r = ec;
		pal[i].g = ec;
		pal[i].b = ec;
	}
	
	SDL_SetPalette(screen, SDL_PHYSPAL, pal, 0, 256);
}

void SetTitlePalette2(int t)
{
	SDL_Color pal[256];
	int i;
	
	float ip;
	float bright;
	float b_coeff;
	
	bright = 1 - ((float)t / 30.0);
	if (bright < 0.0) bright = 0.0;
	b_coeff = 1 - bright;
	
	for (i = 0; i < 256; i++) {
		ip = (float)i / 255.0;
		pal[i].r = (cos(ip * M_PI / 2.0 + M_PI) + 1.0) * 255 * b_coeff + 255*bright;
		pal[i].g = (sin(ip * M_PI / 2.0) * 255 + i) / 2 * b_coeff + 255*bright;
		pal[i].b = sin(ip * M_PI / 2.0) * 255 * b_coeff + 255*bright;
	}
	
	SDL_SetPalette(screen, SDL_PHYSPAL, pal, 0, 256);
}

int IsSolid(unsigned char tile)
{
	return TileData[tile].Is_Solid;
}

void ActivateBossDoor(int x, int y)
{
	static int bd_timer = 0;
	int bx = x, by = y;
	
	// find boss room
	if (rooms[GetRoom(x+1, y)].room_type == 2) {
		bx += 1;
	} else
		if (rooms[GetRoom(x-1, y)].room_type == 2) {
		bx -= 1;
	} else
		if (rooms[GetRoom(x, y+1)].room_type == 2) {
		by += 1;
	} else
		if (rooms[GetRoom(x, y-1)].room_type == 2) {
		by -= 1;
	} else
		return;
	
	if (artifacts[8 + rooms[GetRoom(bx, by)].room_param]) {
		opening_door_x = x;
		opening_door_y = y;
		opening_door_i = 1;
		opening_door_n = rooms[GetRoom(bx, by)].room_param;
		if ((SDL_GetTicks() - bd_timer) > 100) {
			SND_Pos("dat/a/crystal2.wav", 100, 0);
			bd_timer = SDL_GetTicks();
		}
	}
}

int TouchTile(int ix, int iy)
{
		int i;
		int off_x, off_y;
		int ret = 1;
		unsigned char tile;
		
		for (i = 0; i < 4; i++) {
			off_x = 15*(i%2);
			off_y = 23*(i/2);

			tile = Get((ix+off_x)/32, (iy+off_y)/32);
			switch (tile) {
				case 38:
				case 39:
				case 40:
				case 41:
					ActivateBossDoor((ix+off_x)/32, (iy+off_y)/32);
					ret = 0;
					break;
				case 13:
					player_x = (ix + off_x) / 32 * 32 + 8;
					player_y = (iy/32 + 2)*32 + 32;
					return 1;
					break;
				case 14:
					player_x = (ix + off_x) / 32 * 32 + 8;
					player_y = (iy/32 - 2)*32 + 8;
					return 1;
					break;
				case 15:
					player_x = (ix/32 + 2)*32 + 32;
					player_y = (iy + off_y) / 32 * 32 + 4;
					return 1;
					break;
				case 16:
					player_x = (ix/32 - 2)*32 + 16;
					player_y = (iy + off_y) / 32 * 32 + 4;
					return 1;
					break;
				default:
					if (TileData[tile].Is_Solid) ret = 0;
					//ret = 0;
					break;
			}
		}
		if (ret == 1) {
			player_x = ix;
			player_y = iy;
		}
		return ret;
}

void text_init()
{
	FILE *font_data_file;
	int chr, x, y;
	font_data_file = fopen("dat/d/font.dat", "rb");
	
	for (chr = 0; chr < 128; chr++) {
		for (y = 0; y < 8; y++) {
			for (x = 0; x < 8; x++) {
				font_data[chr][x][y] = fgetc(font_data_file);
			}
		}
	}

	fclose(font_data_file);
}

void draw_char(int cur_x, int cur_y, int c, Uint8 tcol)
{
	int px, py;
	Uint8 *pix;
	
	c &= 127;
	for (py = 0; py < 8; py++) {
		pix = (Uint8 *)screen->pixels;
		pix += (py+cur_y)*screen->pitch;
		pix += cur_x;
		
		if ((cur_x >= 0)&&(py+cur_y >= 0)&&(cur_x < screen->w-8)&&(py+cur_y < screen->h)) {
			for (px = 0; px < 8; px++) {
				if (font_data[c][px][py] == 255) {
					*pix = tcol;
					GFX_MarkPixel(cur_x + px, cur_y + py);
				}
				if ((font_data[c][px][py] < 255)&&(font_data[c][px][py] > 0)) {
					*pix = ((int)tcol * font_data[c][px][py] / 256) + ((int)*pix * (256-font_data[c][px][py]) / 256);
					GFX_MarkPixel(cur_x + px, cur_y + py);
				}
				pix++;
			}
		}
	}
}

void draw_text(int x, int y, char *str, Uint8 tcol)
{
	int c, cur_x, cur_y;
	
	cur_x = x;
	cur_y = y;

	while (*str != 0) {
		c = *(str++);
		if (c == '\n') {
			cur_x = x;
			cur_y+=10;
		} else {
			draw_char(cur_x, cur_y, c, tcol);
			cur_x+=8;
		}
	}
}

/* Text at s times the normal size (s = 1 is draw_text). Used for the
   larger, touch-friendly menus on phones. */
void draw_text_s(int x, int y, const char *str, Uint8 tcol, int s)
{
	int cx = x, px, py, sx, sy;
	if (s <= 1) { draw_text(x, y, (char *)str, tcol); return; }
	for (; *str; str++) {
		int c = *str & 127;
		if (*str == '\n') { cx = x; y += 10 * s; continue; }
		for (py = 0; py < 8; py++) {
			for (px = 0; px < 8; px++) {
				int v = font_data[c][px][py];
				if (!v) continue;
				for (sy = 0; sy < s; sy++) {
					int yy = y + py * s + sy;
					Uint8 *row;
					if (yy < 0 || yy >= screen->h) continue;
					row = (Uint8 *)screen->pixels + yy * screen->pitch;
					for (sx = 0; sx < s; sx++) {
						int xx = cx + px * s + sx;
						if (xx < 0 || xx >= screen->w) continue;
						if (v == 255) row[xx] = tcol;
						else row[xx] = ((int)tcol * v / 256) + ((int)row[xx] * (256 - v) / 256);
						GFX_MarkPixel(xx, yy);
					}
				}
			}
		}
		cx += 8 * s;
	}
}

void draw_text_ex(int x, int y, char *str, Uint8 tcol, SDL_Surface *srf)
{
	Uint8 *pix;
	int c, cur_x, cur_y, px, py;
	
	cur_x = x;
	cur_y = y;

	while (*str != 0) {
		c = *(str++);
		if (c == '\n') {
			cur_x = x;
			cur_y+=8;
		} else {
			for (py = 0; py < 8; py++) {
				pix = (Uint8 *)srf->pixels;
				pix += (py+cur_y)*srf->pitch;
				pix += cur_x;
				for (px = 0; px < 8; px++) {
					if (font_data[c][px][py]) {
						*pix = tcol;
					}
					pix++;
				}
			}
			cur_x+=8;
		}
	}
}

void LockDoors(int r)
{
	//printf("Locking room %d...", r);
	int x, y;
	int rx, ry;
	int rt;
	int rcount = 0;
	
	for (y = 0; y < rooms[r].h; y++) {
		for (x = 0; x < rooms[r].w; x++) {
			rx = x + rooms[r].x;
			ry = y + rooms[r].y;
			rt = Get(rx, ry);
			
			if ((rt >= 13) && (rt <= 16)) {
				rcount++;
				Put(rx, ry, rt - 13 + 21, r);
			}
		}
	}
	//printf("locked %d doors\n", rcount);
}

void ActivateRoom(int room)
{
	//printf("Activating room %d (type %d)\n", room, rooms[room].room_type);
	if (rooms[room].checkpoint) {
		checkpoints_found++;
	}
	if (rooms[room].room_type == 3) {
		// lock the doors!
		LockDoors(room);
	}
	ActivateEnemies(room);
}

void DrawRect(int x, int y, int w, int h, unsigned char c)
{
	SDL_Rect r;

	r.x = x;
	r.y = y;
	r.w = w;
	r.h = h;

	SDL_FillRect(screen, &r, c);
	GFX_MarkRect(x, y, w, h);
}

void DrawCircuit()
{
	int vd = 520;
	char buf[20];

	if (magic_circuit != 0) {
		DrawRect(110, 469, 8+abs(magic_circuit) * vd / circuit_size, 9, (magic_circuit > 0) ? 159 : 72);
		DrawRect(111, 470, 6+abs(magic_circuit) * vd / circuit_size, 7, (magic_circuit > 0) ? 183 : 80);
		DrawRect(112, 471, 4+abs(magic_circuit) * vd / circuit_size, 5, (magic_circuit > 0) ? 207 : 96);
		DrawRect(113, 472, 2+abs(magic_circuit) * vd / circuit_size, 3, (magic_circuit > 0) ? 231 : 112);
		DrawRect(114, 473, abs(magic_circuit) * vd / circuit_size, 1, (magic_circuit > 0) ? 255 : 128);
	}
	sprintf(buf, "%.1f", fabs((float)magic_circuit / 100.0));
	draw_text(115, 470, buf, 0);
	draw_text(3, 469, "Psi Circuit", 200);
}

void ReleaseCircuit()
{
	circuit_release = 1;
	release_range = circuit_range;
	release_x = player_x;
	release_y = player_y;
	release_str = magic_circuit;
	if (circuit_fillrate==30) {
		release_str *= 1.25;
	}
	
	SND_CircuitRelease(release_str);
	PsiPullRelease(magic_circuit);
	magic_circuit *= -1;
}

void DrawCircle(int x, int y, int r, unsigned char c)
{
	int circ_y;

	int len_x, outer_len_x, inner_len_x;

	int inner_r = r - 10;
	if (inner_r < 1) inner_r = 1;

	if (r < 1) return;
	// a^2 + b^2 = c^2
	for (circ_y = 0; circ_y < r; circ_y++) {
		if (circ_y < (r-10)) {
			outer_len_x = sqrt(r*r - circ_y*circ_y);
			inner_len_x = sqrt((r-10)*(r-10) - circ_y*circ_y);
			DrawRect(x - outer_len_x, y - circ_y, (outer_len_x - inner_len_x), 1, c);
			DrawRect(x + inner_len_x, y - circ_y, (outer_len_x - inner_len_x), 1, c);
			DrawRect(x - outer_len_x, y + circ_y, (outer_len_x - inner_len_x), 1, c);
			DrawRect(x + inner_len_x, y + circ_y, (outer_len_x - inner_len_x), 1, c);
		} else {
			len_x = sqrt(r*r - circ_y*circ_y);
		
			DrawRect(x - len_x, y - circ_y, len_x*2, 1, c);
			DrawRect(x - len_x, y + circ_y, len_x*2, 1, c);
		}
	}
}

void DrawCircleEx(int x, int y, int r, int r2, unsigned char c)
{
	int circ_y;

	int len_x, outer_len_x, inner_len_x;

	int inner_r = r2;
	int diffi = r-r2;
	if (inner_r < 1) inner_r = 1;



	if (r < 1) return;
	// a^2 + b^2 = c^2
	for (circ_y = 0; circ_y < r; circ_y++) {
		if (circ_y < (r-diffi)) {
			outer_len_x = sqrt(r*r - circ_y*circ_y);
			inner_len_x = sqrt((r-diffi)*(r-diffi) - circ_y*circ_y);
			DrawRect(x - outer_len_x, y - circ_y, (outer_len_x - inner_len_x), 1, c);
			DrawRect(x + inner_len_x, y - circ_y, (outer_len_x - inner_len_x), 1, c);
			DrawRect(x - outer_len_x, y + circ_y, (outer_len_x - inner_len_x), 1, c);
			DrawRect(x + inner_len_x, y + circ_y, (outer_len_x - inner_len_x), 1, c);
		} else {
			len_x = sqrt(r*r - circ_y*circ_y);
		
			DrawRect(x - len_x, y - circ_y, len_x*2, 1, c);
			DrawRect(x - len_x, y + circ_y, len_x*2, 1, c);
		}
	}
}

/* the psi pull field: faint rings drifting in toward the player */
static void DrawPsiPull()
{
	static int t = 0;
	int rad = PsiPullRadius(), k;
	t++;
	if (!rad) return;
	for (k = 0; k < 2; k++) {
		float f = 1.0f - fmodf(t / 60.0f + k * 0.5f, 1.0f);
		int r = (int)(rad * f);
		if (r < 30) continue;
		DrawCircleEx(WORLD_W/2, WORLD_H/2, r + 1, r, (Uint8)(120 + 90 * (1.0f - f)));
	}
	DrawCircleEx(WORLD_W/2, WORLD_H/2, rad + 1, rad, 150);
}

/* enhanced 2D shield: a shimmering psionic barrier with a bright rim, a
   lattice that flows around it, and dashed orbiting layers */
static void DrawShield2D(int t, int s_size, int belts, float hpk, int hurt)
{
	int cx = WORLD_W/2, cy = WORLD_H/2;
	int ro = 28 + s_size, ri = 28 - s_size, x, y, i;
	float tt = t * 0.08f;
	if (ri < 3) ri = 3;
	for (y = -ro; y <= ro; y++) {
		for (x = -ro; x <= ro; x++) {
			float d2 = (float)(x * x + y * y), d, a, u, rim, lat, v;
			if (d2 > ro * ro || d2 < ri * ri) continue;
			d = sqrtf(d2);
			a = atan2f((float)y, (float)x);
			u = (d - ri) / (float)(ro - ri + 1);          /* 0 inside .. 1 outside */
			rim = powf(fabsf(u * 2 - 1), 6.0f);           /* bright edges */
			/* hex-like lattice: two crossed spiral bands */
			lat = sinf(a * 9 + d * 0.35f - tt) * sinf(a * 9 - d * 0.35f + tt * 0.7f);
			lat = lat > 0.55f ? 1.0f : 0.0f;
			v = 0.18f + rim * 0.7f + lat * 0.45f;
			v *= 0.55f + 0.45f * hpk;
			if (hurt && ((x * 7 + y * 13 + t) % 5 == 0)) v *= 0.3f;   /* flicker while recovering */
			if (v < 0.22f) continue;
			if (v > 1) v = 1;
			DrawRect(cx + x, cy + y, 1, 1, (Uint8)(60 + v * 195));
		}
	}
	for (i = 0; i < belts; i++) {
		int bpos = 13 + (30 * (i+1) / (belts+1)), n = (int)(bpos * 6.2831853f);
		float dir = (i & 1) ? 1.0f : -1.0f;
		for (x = 0; x < n; x++) {
			float a = x * 6.2831853f / n;
			if (sinf(a * 6 + dir * tt * (1 + i * 0.1f)) < -0.2f) continue;
			DrawRect(cx + (int)(cosf(a) * bpos), cy + (int)(sinf(a) * bpos), 1, 1, (Uint8)(150 + ((i + t) % 6) * 17));
		}
	}
}

void DrawShield()
{
	static int t=0;
	int s_size;
	int belts = 0;
	int i, bpos;
	t++;
	
	if (player_shield == 0) return;
	if (shield_hp == 0) return;
	
	s_size = shield_hp;
	if (s_size > 15) {
		belts = s_size - 15;
		s_size = 15;
	}
	if (GFX_Model3D(M3D_SHIELD)) {
		MDL_Shield(player_x + PLAYERW/2, player_y + PLAYERH/2 + 8, shield_hp, player_shield,
			shield_hp < player_shield);
		return;
	}
	if (gfx_cfg.enhanced && !GFX_IsClassic43()) {
		DrawShield2D(t, s_size, belts, (float)shield_hp / player_shield, shield_hp < player_shield);
		return;
	}
	DrawCircleEx(WORLD_W/2, WORLD_H/2, 28+s_size, 28-s_size, 128 + (shield_hp*127/player_shield) - (50*(shield_hp<player_shield) + shield_recover) - 45 + ((t%4)*15));
	
	for (i = 0; i < belts; i++) {
		bpos = 13 + (30 * (i+1) / (belts+1));
		DrawCircleEx(WORLD_W/2, WORLD_H/2, bpos + 1, bpos - 1, ((i+t)%6*12));
	}
}

void ST_Teleport()
{
}

int UpgradePrice(int t)
{
	int price = 0;
	if (randomizer && t >= 0 && t <= 2) {
		price = Rando_CachePrice(t);
		return price < 0 ? 999999999 : price;
	}
	switch (t) {
		case 0:
			price = (100 - training*50) * player_shield + (5<<player_shield) * (5 - training*2);
			break;
		case 1:
			price = (80 - training*40) * circuit_fillrate + (5<<circuit_fillrate) * (4 - training*2);
			break;
		case 2:
			price = (80 - training*40) * circuit_recoverrate + (5<<circuit_recoverrate) * (4 - training*2);
			break;
		default:
			price = 123;
			break;
	}

	return price;
}

void RoomTreasure(int room, int typ)
{
	int treasure;
	int given_treasure = 0;
	
	if (typ == 0) {
		// Treasure
		treasure = rooms[room].room_param;
		artifacts[treasure] = 1;
		specialmessage = treasure + 1;
		specialmessagetimer = 30;
		SND_Pos("dat/a/crystal2.wav", 128, 0);
	}
	if (typ == 1) {
		// Reward
		while (!given_treasure) {
			treasure = rand() % 4;
			
			switch (treasure) {
				case 0:
					specialmessage = 20;
					player_gems += rand()%((1 << (rooms[room].s_dist / 7)) * 1500);
					given_treasure = 1;
					SND_Pos("dat/a/tone.wav", 128, 0);
					break;
				case 1:
					if (player_shield < 25) {
						specialmessage = 10;
						player_shield += 1;
						given_treasure = 1;
						SND_Pos("dat/a/tone.wav", 128, 0);
					}
					break;
				case 2:
					if (circuit_fillrate < 25) {
						specialmessage = 11;
						circuit_fillrate += 1;
						given_treasure = 1;
						SND_Pos("dat/a/tone.wav", 128, 0);
					}
					break;
				case 3:
					if (circuit_recoverrate < 25) {
						specialmessage = 12;
						circuit_recoverrate += 1;
						given_treasure = 1;
						SND_Pos("dat/a/tone.wav", 128, 0);
					}
					break;
				default:
					break;
			}
		}
		specialmessagetimer = 30;
	}
}

int GetNearestCheckpoint(int nx, int ny)
{
	int i;
	int nearest_checkpoint = -1;
	int nearest_dist = 10000000;
	int cp_x, cp_y, cp_dist;
	int room_chk[3000] = {0};
	int x, y, rx, ry;

	i = GetRoom(nx/32, ny/32);
	if (i != -1) {
		room_chk[i] = 1;
		if ((rooms[i].checkpoint != 0)&&(rooms[i].visited!=0)) {
			nearest_checkpoint = i;
		}
	}
	if (nearest_checkpoint == -1) {
				
		for (y = 0; y < 54;) {
			for (x = 0; x < 54;) {
				rx = nx/32 - 27 + x;
				ry = ny/32 - 27 + y;
				
				i = GetRoom(rx, ry);
				if (i != -1) {
					if (room_chk[i] == 0) {
						room_chk[i] = 1;
						if ((rooms[i].checkpoint != 0)&&(rooms[i].visited!=0)) {
							cp_x = rooms[i].x * 32 + rooms[i].w * 16;
							cp_y = rooms[i].y * 32 + rooms[i].h * 16;
							cp_dist = dist(cp_x, cp_y, nx, ny);
							if (cp_dist < nearest_dist) {
								nearest_dist = cp_dist;
								nearest_checkpoint = i;
							}
						}
					}
				}
				x += 2;
			}
			y += 2;
		}
		
	}
	
	return nearest_checkpoint;
}

/* Moves the player to a checkpoint. With effects on this plays the
   dissolve / swirl / smear animation (fx.c), which moves the player when
   the smear arrives; otherwise it is the original instant jump. */
static void TeleportPlayerTo(int dx, int dy)
{
	if (FX_TeleportBegin(dx, dy)) {
		map_enabled = 0;
		game_paused = 0;
		tele_select = 0;
		return;
	}
	player_x = dx;
	player_y = dy;
	c_scroll_x = player_x;
	c_scroll_y = player_y;
	scroll_home = 1;
}

void TeleportPlayerToRoom(int c_room)
{
	if (c_room == 0) {
		TeleportPlayerTo(8232, 8108);
	} else {
		TeleportPlayerTo(rooms[c_room].x * 32 + (rooms[c_room].w / 2 * 32) + 8,
		                 rooms[c_room].y * 32 + (rooms[c_room].h / 2 * 32) + 4);
	}
}


void TeleportPlayerToNextRoom()
{
	int c_room;
	c_room = (player_room + 1) % 3000;
	while (! ((rooms[c_room].checkpoint!=0)&&(rooms[c_room].visited!=0))) {
		c_room = (c_room + 1) % 3000;
	}
	
	TeleportPlayerToRoom(c_room);
}

void ActivateTile(unsigned char tile, int x, int y)
{
	int c_room;
	
	enter_pressed = 0;
	switch (tile) {
		case 25:
			if (artifacts[11]) break;
			if (FX_TeleportActive()) break;

			c_room = GetNearestCheckpoint(c_scroll_x, c_scroll_y);
			if (tele_select) {
				if (c_room != -1) {
					if (c_room == player_room) {
						TeleportPlayerToNextRoom();
					} else {
						TeleportPlayerToRoom(c_room);
					}
				}
			} else {
				map_enabled = 1;
				game_paused = 1;
				tele_select = 1;
				
				c_scroll_x = player_x;
				c_scroll_y = player_y;
			}
			
			break;
		case 26:
			if (randomizer) Rando_OpenChest();
			else RoomTreasure(GetRoom(x, y), (x+y)%2);
			Put(x, y, 27, GetRoom(x, y));
			break;
		case 28:
		case 29:
		case 30:
			if (randomizer) {
				int store = tile - 28;
				int price = Rando_CachePrice(store);
				if (price < 0) return;
				if (player_gems >= price) {
					player_gems -= price;
					Rando_BuyCache(store);
				}
				break;
			}
			if (tile == 29) goto upgrade_charge;
			if (tile == 30) goto upgrade_refill;
			if (player_shield >= 24) return;
			if (player_gems >= UpgradePrice(0)) {
				player_gems -= UpgradePrice(0);
				player_shield += 1;
				SND_Pos("dat/a/crystal.wav", 128, 0);
			}
			break;
		upgrade_charge:
			if (circuit_fillrate >= 24) return;
			if (player_gems >= UpgradePrice(1)) {
				player_gems -= UpgradePrice(1);
				circuit_fillrate += 1;
				SND_Pos("dat/a/crystal.wav", 128, 0);
			}
			break;
		upgrade_refill:
			if (circuit_recoverrate >= 24) return;
			if (player_gems >= UpgradePrice(2)) {
				player_gems -= UpgradePrice(2);
				circuit_recoverrate += 1;
				SND_Pos("dat/a/crystal.wav", 128, 0);
			}
			break;
		case 31:
			DoSaveGame();
			break;
		case 32:
			CrystalSummon();
			SND_Pos("dat/a/crystal.wav", 80, 0);
			break;
		default:
			break;
	}
}

/* Where the compass points: the main goal (artifact, boss, place of power
   or home) and the nearest artifact room. Returns 1 if there is either. */
int CompassTargets(int *has1, float *d1, int *has2, float *d2)
{
	int nearest = 1000000;
	int n_room = -1;
	int i;
	int loc_x, loc_y;
	int cdist;
	int rplx, rply;
	int bosses_defeated = current_boss;
	float pdir_1 = 0;
	float pdir_2 = 0;
	int pdir_1t = 0, pdir_2t = 0;
	
	rplx = player_x + PLAYERW/2;
	rply = player_y + PLAYERH/2;
	// Find the nearest SIGNIFICANT LOCATION for the player
	
	// Look at the three artifacts
	// Unless the player is going for the place of power
	
	if (current_boss < 3 && randomizer) {
		/* keys can turn up anywhere: point at untaken pedestals (they hold
		   an item) and at the boss of any key the player is carrying */
		for (i = 0; i < 3; i++) {
			int boss_alive = (rooms[i * 1000 + 999].room_type == 2);
			if (!Rando_PedestalTaken(i) && CanGetArtifact()) {
				loc_x = rooms[i * 1000 + 499].x * 32 + rooms[i * 1000 + 499].w * 16;
				loc_y = rooms[i * 1000 + 499].y * 32 + rooms[i * 1000 + 499].h * 16;
				cdist = dist(rplx, rply, loc_x, loc_y);
				if (cdist < nearest) {
					nearest = cdist;
					n_room = i * 1000 + 499;
				}
			}
			if (artifacts[8+i] && boss_alive) {
				loc_x = rooms[i * 1000 + 999].x * 32 + rooms[i * 1000 + 999].w * 16;
				loc_y = rooms[i * 1000 + 999].y * 32 + rooms[i * 1000 + 999].h * 16;
				cdist = dist(rplx, rply, loc_x, loc_y);
				if (cdist < nearest) {
					nearest = cdist;
					n_room = i * 1000 + 999;
				}
			}
		}
	} else if (current_boss < 3) {
		for (i = 0; i < 3; i++) {
			// Has the player got this artifact already?
			if (artifacts[8+i] == 0) { // no
				// Has the player already destroyed the boss?
				if (rooms[i * 1000 + 999].room_type == 2) { // no
					// Can the player get the artifact?
					if (CanGetArtifact()) {
						// Point player to this artifact room, if it is the nearest
						loc_x = rooms[i * 1000 + 499].x * 32 + rooms[i * 1000 + 499].w * 16;
						loc_y = rooms[i * 1000 + 499].y * 32 + rooms[i * 1000 + 499].h * 16;
						cdist = dist(rplx, rply, loc_x, loc_y);
						if (cdist < nearest) {
							nearest = cdist;
							n_room = i * 1000 + 499;
						}
					}
				}
			} else { // has artifact
				// Has the player already destroyed the boss?
				if (rooms[i * 1000 + 999].room_type == 2) { // no
					// Point player to the boss room, if it is the nearest
					loc_x = rooms[i * 1000 + 999].x * 32 + rooms[i * 1000 + 999].w * 16;
					loc_y = rooms[i * 1000 + 999].y * 32 + rooms[i * 1000 + 999].h * 16;
					cdist = dist(rplx, rply, loc_x, loc_y);
					if (cdist < nearest) {
						nearest = cdist;
						n_room = i * 1000 + 999;
					}
				} else { // yes
					bosses_defeated++;
				}
			}
		}
	}
	// If, on the other hand, the player has destroyed all three bosses, point them towards the
	// PLACE OF POWER
	if (bosses_defeated == 3) {
		// If the player already has the seal, point them to home
		if (artifacts[11] == 1) {
			loc_x = rooms[0].x * 32 + rooms[0].w * 16;
			loc_y = rooms[0].y * 32 + rooms[0].h * 16;
			cdist = dist(rplx, rply, loc_x, loc_y);
			if (cdist < nearest) {
				nearest = cdist;
				n_room = 0;
			}
		} else {
			// Can the player touch the seal?
			if (CanGetArtifact()) {
				loc_x = rooms[place_of_power].x * 32 + rooms[place_of_power].w * 16;
				loc_y = rooms[place_of_power].y * 32 + rooms[place_of_power].h * 16;
				cdist = dist(rplx, rply, loc_x, loc_y);
				if (cdist < nearest) {
					nearest = cdist;
					n_room = place_of_power;
				}
			}
		}
	}
	
	// Did we find a room? If so, point to it
	
	if (n_room != -1) {
		loc_x = rooms[n_room].x * 32 + rooms[n_room].w * 16;
		loc_y = rooms[n_room].y * 32 + rooms[n_room].h * 16;
	
		pdir_1 = PlayerDir(loc_x, loc_y) + M_PI;
		pdir_1t = 1;
		
		n_room = -1;
	}
	
	nearest = 1000000;
	// Find the nearest uncleared artifact room
	for (i = 0; i < 3000; i++) {
		if (rooms[i].room_type == 3) {
			loc_x = rooms[i].x * 32 + rooms[i].w * 16;
			loc_y = rooms[i].y * 32 + rooms[i].h * 16;
			cdist = dist(rplx, rply, loc_x, loc_y);
			if (cdist < nearest) {
				nearest = cdist;
				n_room = i;
			}
		}
	}
	
	if (n_room != -1) {
		loc_x = rooms[n_room].x * 32 + rooms[n_room].w * 16;
		loc_y = rooms[n_room].y * 32 + rooms[n_room].h * 16;
	
		pdir_2 = PlayerDir(loc_x, loc_y) + M_PI;
		pdir_2t = 1;
		
		n_room = -1;
	}
	
	*has1 = pdir_1t; *d1 = pdir_1;
	*has2 = pdir_2t; *d2 = pdir_2;
	return pdir_1t || pdir_2t;
}

void CompassPoint()
{
	float pdir_1 = 0, pdir_2 = 0;
	int pdir_1t = 0, pdir_2t = 0, i;
	int rplx = player_x + PLAYERW/2, rply = player_y + PLAYERH/2;

	// Did we find at least one thing to point to? If not, abort
	if (!CompassTargets(&pdir_1t, &pdir_1, &pdir_2t, &pdir_2))
		return;
	if (GFX_Model3D(M3D_COMPASS)) {
		/* 3D: glowing models above the walls */
		MDL_Compass(rplx, rply, pdir_1t, pdir_1, pdir_2t, pdir_2);
		return;
	}
	
	DrawCircleEx(rplx - scroll_x, rply - scroll_y, 200, 190, 255);
	if (pdir_1t)
		DrawCircleEx(rplx - scroll_x + cos(pdir_1) * 170, rply - scroll_y + sin(pdir_1) * 170, 30, 20, 255);
	if (pdir_2t)
		DrawCircleEx(rplx - scroll_x + cos(pdir_2) * 170, rply - scroll_y + sin(pdir_2) * 170, 30, 20, 195);
		
	for (i = 0; i < 50; i++) {
		if (pdir_1t)
			DrawCircle(rplx - scroll_x + cos(pdir_1) * (25 + i * 4), rply - scroll_y + sin(pdir_1) * (25 + i * 4), 5, 255);
		if (pdir_2t)
			DrawCircle(rplx - scroll_x + cos(pdir_2) * (25 + i * 4), rply - scroll_y + sin(pdir_2) * (25 + i * 4), 5, 195);
	}
	DrawCircleEx(rplx - scroll_x, rply - scroll_y, 30, 20, 255);
	
	DrawCircleEx(rplx - scroll_x, rply - scroll_y, 197, 193, 128);
	if (pdir_1t)
		DrawCircleEx(rplx - scroll_x + cos(pdir_1) * 170, rply - scroll_y + sin(pdir_1) * 170, 27, 23, 128);
	if (pdir_2t)
		DrawCircleEx(rplx - scroll_x + cos(pdir_2) * 170, rply - scroll_y + sin(pdir_2) * 170, 27, 23, 78);
	
	for (i = 0; i < 50; i++) {
		if (pdir_1t)
			DrawCircle(rplx - scroll_x + cos(pdir_1) * (25 + i * 4), rply - scroll_y + sin(pdir_1) * (25 + i * 4), 3, 128);
		if (pdir_2t)
			DrawCircle(rplx - scroll_x + cos(pdir_2) * (25 + i * 4), rply - scroll_y + sin(pdir_2) * (25 + i * 4), 3, 78);
	}
	DrawCircleEx(rplx - scroll_x, rply - scroll_y, 27, 23, 128);
}

void SpecialTile(int x, int y)
{
	static int otext = 0;
	static int t = 0;
	unsigned char tile;
	char message[100] = "";
	const char *ak = Input_ActionKeyLabel(ACT_ACTIVATE);

	tile = Get(x, y);
	switch (tile) {
		case 25:
			if (artifacts[11]) {
				sprintf(message, "This is a checkpoint, but it doesn't seem to be working");
				break;
			}
			if (checkpoints_found <= 1) {
				sprintf(message, "This is a checkpoint. You will return here when you die.");
			} else {
				sprintf(message, "Press %s to teleport between checkpoints.", ak);
			}
			break;
		case 26:
			if (randomizer) {
				if (Rando_ChestIndex() >= 0)
					sprintf(message, "Press %s to open the storage chest [#%d]", ak, Rando_ChestIndex() + 1);
				else
					sprintf(message, "Press %s to open the storage chest [extra]", ak);
			} else {
				sprintf(message, "Press %s to open the storage chest", ak);
			}
			break;
		case 28:
		case 29:
		case 30:
			if (randomizer) {
				int store = tile - 28;
				if (Rando_CachePrice(store) < 0)
					sprintf(message, "The %s cache is empty", Rando_CacheName(store));
				else
					sprintf(message, "Press %s to loot %s cache [#%d] (%d crystals)", ak,
						Rando_CacheName(store), Rando_CacheIndex(store) + 1, Rando_CachePrice(store));
				break;
			}
			if (tile == 29) goto msg_charge;
			if (tile == 30) goto msg_refill;
			if (player_shield >= 25) {
				sprintf(message, "Your shield is already at full efficiency");
			} else {
				sprintf(message, "Press %s to upgrade shields (%d crystals)", ak, UpgradePrice(0));
			}
			break;
		msg_charge:
			if (circuit_fillrate >= 25) {
				sprintf(message, "Your circuit charge rate is already at its highest");
			} else {
				sprintf(message, "Press %s to upgrade circuit charge (%d crystals)", ak, UpgradePrice(1));
			}
			break;
		msg_refill:
			if (circuit_recoverrate >= 25) {
				sprintf(message, "Your circuit refill rate is already at its highest");
			} else {
				sprintf(message, "Press %s to upgrade circuit refill (%d crystals)", ak, UpgradePrice(2));
			}
			break;
		case 31:
			sprintf(message, "Press %s to record your progress", ak);
			break;
		case 32:
			if (total_gems == 0) {
				sprintf(message, "This is a crystal device. It isn't working at the moment.");
			} else {
				sprintf(message, "Press %s to activate the crystal device", ak);
			}
			break;
		case 42:
			if (rooms[player_room].room_type == 5) {
				if (CanGetArtifact(rooms[player_room].room_param)) {
					
				} else {
					sprintf(message, "The artifact is tainted with shadow. You must slay more of the shadow first.");
				}
			}
			break;
		case 53:
			{
				int ol = GFX_GetLayer();
				GFX_SetLayer(LAYER_EMISSIVE);
				CompassPoint();
				GFX_SetLayer(ol);
			}
			break;
		default:
			if (first_game) {
				if (otext < 60) {
					sprintf(message, "Press %s to read the help file", Input_ActionKeyLabel(ACT_HELP));
					otext++;
				}
			}
			break;
	}
	
	/* a randomizer reward outranks the prompt of the tile you're standing on */
	if (specialmessage == RANDO_MSG && specialmessagetimer > 0) message[0] = 0;

	if (message[0] == 0) {
		if (specialmessage != 0) {
			switch (specialmessage) {
				case 1: sprintf(message, "Ancient artifact: Complete Map"); break;
				case 2: sprintf(message, "Ancient artifact: Shield boost"); break;
				case 3: sprintf(message, "Ancient artifact: Extra crystal efficiency"); break;
				case 4: sprintf(message, "Ancient artifact: Circuit booster"); break;
				case 5: sprintf(message, "Ancient artifact: Metabolism increase"); break;
				case 6: sprintf(message, "Ancient artifact: Dodge enhancer"); break;
				case 7: sprintf(message, "Ancient artifact: Ethereal Monocle"); break;
				case 8: sprintf(message, "Ancient artifact: Crystal gatherer"); break;
				
				case 10: sprintf(message, "Enhancement: Shield upgrade"); break;
				case 11: sprintf(message, "Enhancement: Circuit charge upgrade"); break;
				case 12: sprintf(message, "Enhancement: Circuit refill upgrade"); break;
				
				case 20: sprintf(message, "Reward: Psi crystals"); break;
				
				case 30: sprintf(message, "Holy Sword 'Balmung' answers your call"); break;
				case 31: sprintf(message, "Mystic Halberd 'Amenonuhoko' answers your call"); break;
				case 32: sprintf(message, "Divine Bow 'Gandiva' answers your call"); break;
				case 33: sprintf(message, "You capture the cursed seal. Return to the entrance"); break;
				
				case 40: sprintf(message, "Balmung will remain here, where the ley lines are strong"); break;
				case 41: sprintf(message, "Amenonuhoko will remain here, where the ley lines are strong"); break;
				case 42: sprintf(message, "Gandiva will remain here, where the ley lines are strong"); break;
				
				case 50: sprintf(message, ". . . . . .   retrieved 'Agate Knife'"); break;
				
				case RANDO_MSG: snprintf(message, sizeof(message), "%s", rando_msg); break;
				
				default: sprintf(message, "ERROR: NO MESSAGE VALUE GIVEN"); break;
			}
			specialmessagetimer--;
			if (specialmessagetimer <= 0) {
				specialmessage = 0;
			}
		}
	}
	
	if (message[0] == 0) return;
	
	{
		/* double size on phones when it fits */
		int ms = (ui_big && (int)strlen(message) * 16 + 48 <= SCREEN_W) ? 2 : 1;
		int mw = strlen(message) * 8 * ms, ex = (ms - 1) * 8;
		DrawRect(SCREEN_W/2 - mw / 2 - 20, 100, mw+40, 48 + ex, 200);
		DrawRect(SCREEN_W/2 - mw / 2 - 15, 105, mw+30, 38 + ex, 32);
		DrawRect(SCREEN_W/2 - mw / 2 - 10, 110, mw+20, 28 + ex, 64);
		draw_text_s(SCREEN_W/2 - mw / 2, 120, message, t%16<8 ? 255 : 192, ms);
	}
	t++;
	if (enter_pressed) {
		ActivateTile(tile, x, y);
	}
}

void ScrollTo(int x, int y)
{
	static int scrollspeed_x = 1, scrollspeed_y = 1;
	if (scroll_home == 0) {
		scroll_x = x;
		scroll_y = y;
		return;
	}

	if (scroll_home == 1) {
		scrollspeed_x = (x - scroll_x)/20;
		scrollspeed_y = (y - scroll_y)/20;
		scroll_home = 2;
	}

	if (scroll_home == 2) {
		scroll_x += (x - scroll_x)/2;
		scroll_y += (y - scroll_y)/2;

		if ((abs(scroll_x-x)<2)&&(abs(scroll_y-y)<2)) {
			scroll_x = x;
			scroll_y = y;
			scroll_home = 0;
		}
	}
}

void DrawArtifacts()
{
	int i;
	SDL_Rect from, to;
	
	if (artifact_spr == NULL) {
		artifact_spr = IMG_Load("dat/i/artifacts.png");
		SDL_SetColorKey(artifact_spr, SDL_SRCCOLORKEY | SDL_RLEACCEL, 0);
	}
	
	for (i = 0; i < 12; i++) {
		if (artifacts[i]) {
			from.x = i * 32;
			from.y = 0;
			from.w = 32;
			from.h = 32;
			
			to.x = SCREEN_W - 32;
			to.y = 47 + i * 35;
			SDL_BlitSurface(artifact_spr, &from, screen, &to);
		}
	}
}

void Swap(int *a, int *b)
{
	int tmp = *a;
	*a = *b;
	*b = tmp;
}

void ThinLine(SDL_Surface *scr, int x1, int y1, int x2, int y2, Uint8 col)
{
	int dx, dy, dm;
	int i, j;
	
	dx = (x2 - x1);
	dy = (y2 - y1);
	
	dm = abs(dx) > abs(dy) ? dx : dy;
	
	if (dm == 0) return;
	
	if (dm < 0) {
		Swap(&x1, &x2);
		Swap(&y1, &y2);
		dx = (x2 - x1);
		dy = (y2 - y1);
		
		dm = dm * -1;
	}

	if (dm == dx) {
		if (dy == 0) {
			DrawRect(x1, y1, x2-x1+1, 1, col);
			return;
		}
		for (i = 0; i < dm; i++) {
			j = (dy * i / dm);
			DrawRect(i+x1, j+y1, 1, 1, col);
		}
	}
	if (dm == dy) {
		if (dx == 0) {
			DrawRect(x1, y1, 1, y2-y1+1, col);
			return;
		}
		for (i = 0; i < dm; i++) {
			j = (dx * i / dm);
			DrawRect(j+x1, i+y1, 1, 1, col);
		}
	}
}
