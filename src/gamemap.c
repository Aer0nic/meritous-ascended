//
//   gamemap.c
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
#include <SDL.h>
#include <SDL_image.h>

#include "levelblit.h"
#include "mapgen.h"
#include "tiles.h"
#include "save.h"

SDL_Surface *automap = NULL;
void RecordRoom(int room_id);
int full_rend = 0;
void FullRender();
int c_scroll_x=0, c_scroll_y=0;
SDL_Surface *overview = NULL;

void InitAutomap()
{
	int i;
	if (automap != NULL) SDL_FreeSurface(automap);
	if (overview != NULL) SDL_FreeSurface(overview);
	
	automap = IMG_Load("dat/i/automap.png"); //520x520
	overview = IMG_Load("dat/i/overview.png"); //200x200
	
	//SDL_SetColorKey(automap, SDL_SRCCOLORKEY | SDL_RLEACCEL, 255);
	
	full_rend = 0;
	if (game_load) {
		if (artifacts[0]) {
			FullRender();
		} else {
			for (i = 0; i < 3000; i++) {
				if (rooms[i].visited) {
					RecordRoom(i);
				}
			}
			RecordRoom(player_room);
		}
	}
}

void FullRender()
{
	int x, y, i;
	Uint8 *pix;

	for (y = 0; y < map.h; y++) {
		for (x = 0; x < map.w; x++) {
			if (TileData[Get(x, y)].Is_Solid) {
				if (Get(x, y) != 17) {
					pix = automap->pixels;
					pix += automap->w * (y + 4);
					pix += x + 4;
					*pix = 128;
				}
			}
		}
	}
	
	for (i = 0; i < 3000; i++) {
		if (rooms[i].visited) {
			RecordRoom(i);
		}
	}
	RecordRoom(player_room);

	full_rend = 1;
}

void DisplayRoom(int room_id, Uint8 room_bg)
{
	int x, y;
	int rx, ry;
	SDL_Rect fill;
	Uint8 *pix;

	for (y = 0; y < rooms[room_id].h; y++) {
		for (x = 0; x < rooms[room_id].w; x++) {
			rx = x + rooms[room_id].x;
			ry = y + rooms[room_id].y;
			
			pix = automap->pixels;
			pix += automap->w * (ry + 4);
			pix += rx + 4;

			*pix = automap_cols[TileData[Get(rx, ry)].Type];
			if (*pix == 192) *pix = room_bg;
		}
	}
	
	fill.x = rooms[room_id].x * 200 / 512;
	fill.y = rooms[room_id].y * 200 / 512;
	fill.w = rooms[room_id].w * 200 / 512;
	fill.h = rooms[room_id].h * 200 / 512;
	
	SDL_FillRect(overview, &fill, 200);
}

void RecordRoom(int room_id)
{
	static int last_player_room = -1;
	if (last_player_room != -1) {
		if (rooms[last_player_room].checkpoint) DisplayRoom(last_player_room, 150 - (rooms[last_player_room].s_dist/5*12));
		else DisplayRoom(last_player_room, 192 - (rooms[last_player_room].s_dist/5*12));
	}
	last_player_room = room_id;
	DisplayRoom(room_id, 0);
}

/* ------------------------------------------------------------------ */
/* Enhanced map (enhanced graphics): drawn on the GPU by gfxmap.inl.    */
/* ------------------------------------------------------------------ */

extern int player_dir;

/* tile -> map class (see the icons in gfxmap.inl) */
static int MapClass(int tile)
{
	switch (tile) {
		case 25: return 5;            /* checkpoint */
		case 26: return 6;            /* chest */
		case 27: return 7;            /* open chest */
		case 28: return 8;            /* reflect shield upgrade / cache */
		case 29: return 9;            /* circuit charge */
		case 30: return 10;           /* circuit refill */
		case 31: return 11;           /* save point */
		case 32: return 12;           /* crystal device */
		case 53: return 13;           /* compass */
		case 42: return 14;           /* pedestal */
	}
	if (tile >= 13 && tile <= 16) return 3;     /* doorway */
	if (tile >= 38 && tile <= 41) return 4;     /* locked door */
	if (tile == 17) return 0;
	if (TileData[tile].Is_Solid) return 2;
	return 1;
}

static int fm_x0 = 0, fm_y0 = 0, fm_x1 = 511, fm_y1 = 511;   /* explored bounds */

static void BuildFancyMap()
{
	static Uint8 cls[512 * 512 * 4], mask[512 * 512 * 2];
	int x, y, max_d = 1, i;
	for (i = 0; i < 3000; i++) if (rooms[i].s_dist > max_d) max_d = rooms[i].s_dist;
	fm_x0 = fm_y0 = 512;
	fm_x1 = fm_y1 = -1;
	for (i = 0; i < 3000; i++) {
		if (!rooms[i].visited && i != player_room && !artifacts[0]) continue;
		if (rooms[i].w <= 0) continue;
		if (rooms[i].x < fm_x0) fm_x0 = rooms[i].x;
		if (rooms[i].y < fm_y0) fm_y0 = rooms[i].y;
		if (rooms[i].x + rooms[i].w > fm_x1) fm_x1 = rooms[i].x + rooms[i].w;
		if (rooms[i].y + rooms[i].h > fm_y1) fm_y1 = rooms[i].y + rooms[i].h;
	}
	if (fm_x1 < 0) { fm_x0 = fm_y0 = 0; fm_x1 = fm_y1 = 511; }
	for (y = 0; y < 512; y++) {
		for (x = 0; x < 512; x++) {
			Uint8 *c = cls + (y * 512 + x) * 4, *m = mask + (y * 512 + x) * 2;
			int r = (x < map.w && y < map.h) ? GetRoom(x, y) : -1;
			int tile = (x < map.w && y < map.h) ? Get(x, y) : 17;
			int vis = r >= 0 && (rooms[r].visited || r == player_room);
			int known = vis || (artifacts[0] && tile != 17);
			int k = MapClass(tile);
			int wall = known && TileData[tile].Is_Solid && !TileData[tile].Is_Passage && tile != 17;
			c[0] = vis ? k : 0;
			c[1] = r >= 0 ? rooms[r].s_dist * 255 / max_d : 0;
			c[2] = (vis ? 1 : 0) | (r == player_room ? 2 : 0) |
				(r >= 0 && rooms[r].room_type == 2 ? 4 : 0) |
				(r >= 0 && rooms[r].room_type == 3 && vis ? 8 : 0);
			c[3] = 255;
			m[0] = wall ? 255 : 0;
			m[1] = (vis && (!TileData[tile].Is_Solid || TileData[tile].Is_Passage)) ? 255 : 0;
		}
	}
	GFX_MapUpload(cls, mask);
}

static void DisplayFancyAutomap()
{
	static Uint32 last_call = 0;
	static float vx = 0, vy = 0;
	GfxMapView v;
	Uint32 now = SDL_GetTicks();
	int justopened = (now - last_call > 250);
	float zoom = GFX_MapZoom();
	int step = (int)((32 + key_held[K_SP] * 64) / (zoom > 0.5f ? zoom : 0.5f));
	int nearest_checkpoint, i;
	static const char *legend[7] = { "Checkpoint", "Chest", "Upgrade", "Save point", "Crystal device", "Pedestal", "Doorway" };
	last_call = now;

	if (justopened) {
		BuildFancyMap();
		vx = c_scroll_x / 32.0f;
		vy = c_scroll_y / 32.0f;
	}
	if (key_held[K_UP]) c_scroll_y -= step;
	if (key_held[K_DN]) c_scroll_y += step;
	if (key_held[K_LT]) c_scroll_x -= step;
	if (key_held[K_RT]) c_scroll_x += step;
	if (c_scroll_x < 0) c_scroll_x = 0;
	if (c_scroll_y < 0) c_scroll_y = 0;
	if (c_scroll_x >= 512*32) c_scroll_x = 512*32 - 32;
	if (c_scroll_y >= 512*32) c_scroll_y = 512*32 - 32;
	/* glide toward the cursor */
	vx += (c_scroll_x / 32.0f - vx) * 0.3f;
	vy += (c_scroll_y / 32.0f - vy) * 0.3f;

	memset(&v, 0, sizeof(v));
	v.rect[0] = 0;
	v.rect[1] = 29;
	v.rect[2] = SCREEN_W;
	v.rect[3] = 466 - 29;
	v.scale = 11.0f * zoom;
	v.cx = vx + 0.5f;
	v.cy = vy + 0.5f;
	v.px = (player_x + PLAYERW / 2) / 32.0f;
	v.py = (player_y + PLAYERH / 2) / 32.0f;
	v.pangle = player_dir == 0 ? -1.5708f : player_dir == 1 ? 1.5708f : player_dir == 2 ? 0.0f : 3.14159f;
	v.inset[2] = v.inset[3] = 176;
	v.inset[0] = SCREEN_W - 176 - 12;
	v.inset[1] = 29 + 12;
	{
		/* the overview fits the explored area (at least 64 tiles) */
		float w = (float)(fm_x1 - fm_x0), h = (float)(fm_y1 - fm_y0);
		float sz = (w > h ? w : h) + 8;
		if (sz < 64) sz = 64;
		if (sz > 512) sz = 512;
		v.inset_map[0] = (fm_x0 + fm_x1) * 0.5f - sz * 0.5f;
		v.inset_map[1] = (fm_y0 + fm_y1) * 0.5f - sz * 0.5f;
		v.inset_map[2] = sz;
	}
	v.panel[0] = v.inset[0] - 8;
	v.panel[1] = v.inset[1] - 8;
	v.panel[2] = 176 + 16;
	v.panel[3] = 176 + 18 + 7 * 14 + 14;
	v.legend[0] = v.inset[0] + 10;
	v.legend[1] = v.inset[1] + 176 + 18;
	v.legend[2] = 14;
	if (player_room >= 0) {
		v.cur_room[0] = rooms[player_room].x;
		v.cur_room[1] = rooms[player_room].y;
		v.cur_room[2] = rooms[player_room].w;
		v.cur_room[3] = rooms[player_room].h;
	}
	nearest_checkpoint = GetNearestCheckpoint(c_scroll_x, c_scroll_y);
	if (tele_select && nearest_checkpoint >= 0) {
		v.hl_room[0] = rooms[nearest_checkpoint].x;
		v.hl_room[1] = rooms[nearest_checkpoint].y;
		v.hl_room[2] = rooms[nearest_checkpoint].w;
		v.hl_room[3] = rooms[nearest_checkpoint].h;
	}
	GFX_MapShow(&v);

	/* labels on the UI layer, over the map */
	for (i = 0; i < 7; i++) draw_text(v.legend[0] + 12, v.legend[1] + i * 14 - 3, (char *)legend[i], 190);
	draw_text(v.inset[0], v.inset[1] + 176 + 4, "DUNGEON", 150);
	{
		char buf[64];
		snprintf(buf, sizeof(buf), "%d%%", (int)(zoom * 100 + 0.5f));
		draw_text(v.inset[0] + 176 - (int)strlen(buf) * 8, v.inset[1] + 176 + 4, buf, 150);
	}
	if (!tele_select)
		draw_text(12, 466 - 14, "Arrows: pan   Space: faster   - / = or wheel: zoom   Tab: close", 150);
}

void DisplayAutomap()
{
	SDL_Rect from;
	SDL_Rect position;
	int x, y;
	int df_x, df_y;
	int rx, ry;
	int rw, rh;
	int tile;
	int nearest_checkpoint;
	unsigned char col;
	unsigned char xcol = 0;
	static int t = 0;
	int minimap_scroll_x, minimap_scroll_y;
	int ox = GFX_UIX();
	int mx = 437 + ox;

	if (GFX_MapAvailable() && !GFX_IsClassic43()) {
		DisplayFancyAutomap();
		return;
	}
	
	if (key_held[K_UP]) {
		c_scroll_y -= 32 + (key_held[K_SP]*64);
	}
	if (key_held[K_DN]) {
		c_scroll_y += 32 + (key_held[K_SP]*64);
	}
	if (key_held[K_LT]) {
		c_scroll_x -= 32 + (key_held[K_SP]*64);
	}
	if (key_held[K_RT]) {
		c_scroll_x += 32 + (key_held[K_SP]*64);
	}
	
	if (c_scroll_x < 0) c_scroll_x = 0;
	if (c_scroll_y < 0) c_scroll_y = 0;
	if (c_scroll_x >= 512*32) c_scroll_x = 512*32 - 32;
	if (c_scroll_y >= 512*32) c_scroll_y = 512*32 - 32;
	
	nearest_checkpoint = GetNearestCheckpoint(c_scroll_x, c_scroll_y);

	if (artifacts[0] && (!full_rend)) FullRender();

	minimap_scroll_x = c_scroll_x / 32 - 200 / 2;
	minimap_scroll_y = c_scroll_y / 32 - 229 / 2;
	if (minimap_scroll_x < 0) minimap_scroll_x = 0;
	if (minimap_scroll_y < 0) minimap_scroll_y = 0;
	
	if (minimap_scroll_x >= 512 - 200) minimap_scroll_x = 512 - 200 - 1;
	if (minimap_scroll_y >= 512 - 229) minimap_scroll_y = 512 - 229 - 1;
	
	position.x = mx;
	position.y = 235;
	position.w = 200;
	position.h = 229;
	
	from.x = minimap_scroll_x + 4;
	from.y = minimap_scroll_y + 4;
	from.w = 200;
	from.h = 229;

	SDL_FillRect(screen, &position, 255);
	SDL_BlitSurface(automap, &from, screen, &position);
	
	rx = c_scroll_x / 32 - 27 - minimap_scroll_x + mx;
	ry = c_scroll_y / 32 - 27 - minimap_scroll_y + 235;
	
	DrawRect(rx, ry, 55, 1, 50);
	DrawRect(rx, ry+54, 55, 1, 50);
	DrawRect(rx, ry, 1, 55, 50);
	DrawRect(rx+54, ry, 1, 55, 50);

	from.x = 0;
	from.y = 0;
	from.w = 200;
	from.h = 200;
	
	position.x = mx;
	position.y = 32;
	
	SDL_BlitSurface(overview, &from, screen, &position);
	
	rx = (c_scroll_x / 32 - 27) * 200 / 512  + mx;
	ry = (c_scroll_y / 32 - 27) * 200 / 512  + 32;
	rw = 54 * 200 / 512;
	rh = 54 * 200 / 512;
	
	if (rx < mx) {
		rw -= (mx - rx);
		rx = mx;
	}
	if (ry < 32) {
		rh -= (32 - ry);
		ry = 32;
	}
	if (rx+rw >= mx + 200 - 1) {
		rw -= ((rx+rw) - (mx + 200 - 1));
	}
	if (ry+rh >= 32 + 200 - 1) {
		rh -= ((ry+rh) - (32 + 200 - 1));
	}
	
	DrawRect(rx, ry, rw + 1, 1, 50);
	DrawRect(rx, ry + rh, rw + 1, 1, 50);
	DrawRect(rx, ry, 1, rh + 1, 50);
	DrawRect(rx + rw, ry, 1, rh + 1, 50);
	
	DrawRect(2 + ox, 31, 432, 432, 255);
	t++;
	for (y = 0; y < 54; y++) {
		for (x = 0; x < 54; x++) {
			xcol = 0;
			df_x = x * 8 + 2 + ox;
			df_y = y * 8 + 32;
			
			rx = c_scroll_x / 32 - 27 + x;
			ry = c_scroll_y / 32 - 27 + y;
			if ((rx >= 0)&&(ry >= 0)&&(rx < 512)&&(ry < 512)) {
				if (rooms[GetRoom(rx, ry)].visited) {
					tile = Get(rx, ry);
					if (tele_select && (nearest_checkpoint == GetRoom(rx, ry)) && ((t / 3) % 2)) {
						xcol = 255;
					}
					col = automap_cols[TileData[tile].Type];
					DrawRect(df_x, df_y, 8, 8, col ^ xcol);
					
					switch (tile) {
						case 25:
							DrawRect(df_x, df_y, 8, 8, 192 ^ xcol);
							draw_char(df_x, df_y, '*', 0 ^ xcol);
							break;
						case 26:
							DrawRect(df_x, df_y, 8, 8, 192 ^ xcol);
							draw_char(df_x, df_y, '+', 0 ^ xcol);
							break;
						case 28:
							DrawRect(df_x, df_y, 8, 8, 192 ^ xcol);
							draw_char(df_x, df_y, 'S', 0 ^ xcol);
							break;
						case 29:
							DrawRect(df_x, df_y, 8, 8, 192 ^ xcol);
							draw_char(df_x, df_y, 'C', 0 ^ xcol);
							break;
						case 30:
							DrawRect(df_x, df_y, 8, 8, 192 ^ xcol);
							draw_char(df_x, df_y, 'R', 0 ^ xcol);
							break;
						case 31:
							DrawRect(df_x, df_y, 8, 8, 192 ^ xcol);
							draw_char(df_x, df_y, 'S', 0 ^ xcol);
							break;
						case 32:
							DrawRect(df_x, df_y, 8, 8, 192 ^ xcol);
							draw_char(df_x, df_y, 29, 0 ^ xcol);
							break;
						case 53:
							DrawRect(df_x, df_y, 8, 8, 192 ^ xcol);
							draw_char(df_x, df_y, 28, 0 ^ xcol);
							break;
					}
					
					if (tile < 12) {
						DrawRect(df_x, df_y, 8, 8, 0 ^ xcol);
						draw_char(df_x, df_y, tile + 10, 255 ^ xcol);
					}
					
					if ((tile >= 45)&&(tile <= 52)) {
						DrawRect(df_x, df_y, 8, 8, 0 ^ xcol);
						draw_char(df_x, df_y, (tile - 45)%4 + 14, 255 ^ xcol);
					}
					
					if ((tile >= 13)&&(tile < 17)) {
						DrawRect(df_x, df_y, 8, 8, 0 ^ xcol);
						draw_char(df_x, df_y, tile - 13 + 22, 255 ^ xcol);
					}
					if ((tile >= 21)&&(tile < 25)) {
						DrawRect(df_x, df_y, 8, 8, 0 ^ xcol);
						draw_char(df_x, df_y, tile - 13 + 22, 255 ^ xcol);
					}
					if ((tile >= 38)&&(tile < 42)) {
						DrawRect(df_x, df_y, 8, 8, 0 ^ xcol);
						draw_char(df_x, df_y, tile - 13 + 22, 255 ^ xcol);
						draw_char(df_x, df_y, 26, 255 ^ xcol);
					}
					
					if (( (player_x / 32) == rx)&&( (player_y / 32) == ry)) {
						DrawRect(df_x, df_y, 8, 8, 0 ^ xcol);
						draw_char(df_x, df_y, 30, 255 ^ xcol);
					}
				}
			}
		}
	}
	
	
	// Now, to cover up the gaps!
	
	//DrawRect(0, 29, 640, 437, 230);
	
	// +-------1----+-----+
	// |            |     |
	// 3            4     5
	// |            +--6--+
	// |            |     |
	// |            |     |
	// +-------2----+-----+
	
	DrawRect(ox, 29, 640, 3, 230); 	// 1
	DrawRect(ox, 464, 640, 4, 230); 	// 2
	DrawRect(ox, 29, 2, 437, 230); 	// 3
	DrawRect(434 + ox, 29, 3, 437, 230); 	// 4
	DrawRect(637 + ox, 29, 3, 437, 230); 	// 5
	DrawRect(437 + ox, 232, 200, 3, 230); 	// 6
	
}
