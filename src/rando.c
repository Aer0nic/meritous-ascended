// rando.c
//
// Item randomizer game mode: enhancement tiles become item caches, and
// caches, chests and the PSI key pedestals hand out items from shuffled
// pools instead of fixed rewards.
//
// Adapted from Meritous Gaiden / Meritous-AP (itemstore.c, itemhandler.c),
// Copyright (C) 2022 FelicitusNeko (KewlioMZX),
// https://github.com/FelicitusNeko/meritous-ap
// The pool layout, key placement rules, cache pricing and crystal amounts
// follow that project's local randomizer. Differences: this game has 8
// artifacts (no Portable Compass), and the chest pool holds 16 items (the
// fewest chests a dungeon can generate) so no item is ever unreachable.
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL.h>

#include "levelblit.h"
#include "audio.h"
#include "save.h"
#include "rando.h"

extern int circuit_fillrate;
extern int circuit_recoverrate;
extern int explored;

int randomizer = 0;
char rando_msg[100] = "";

typedef enum {
	T_NOTHING,
	T_REFLECT_SHIELD,
	T_CIRCUIT_CHARGE,
	T_CIRCUIT_REFILL,
	T_ARTIFACT_0,                    /* + 0..7: this game's 8 artifacts */
	T_PSI_KEY_1 = T_ARTIFACT_0 + 8,
	T_PSI_KEY_2,
	T_PSI_KEY_3,
	T_CRYSTALS_500,
	T_CRYSTALS_1000,
	T_CRYSTALS_2000,
	T_MAX
} ItemType;

static const char *item_names[T_MAX] = {
	"Nothing",
	"Reflect shield upgrade",
	"Circuit charge upgrade",
	"Circuit refill upgrade",
	"Complete Map",
	"Shield boost",
	"Extra crystal efficiency",
	"Circuit booster",
	"Metabolism increase",
	"Dodge enhancer",
	"Ethereal Monocle",
	"Crystal gatherer",
	"Holy Sword 'Balmung'",
	"Mystic Halberd 'Amenonuhoko'",
	"Divine Bow 'Gandiva'",
	"Psi crystals",
	"Psi crystals",
	"Psi crystals",
};

#define STORE_SLOTS 24

typedef struct {
	int items[STORE_SLOTS];
	char collected[STORE_SLOTS];
	int length;
	int crystal_fallback;
} Store;

static Store stores[RS_MAX];

static const char *cache_names[3] = { "Alpha", "Beta", "Gamma" };

/* ------------------------------------------------------------------ */

static int MakeCrystals()
{
	int r = rand() % 32;
	if (r < 24) return T_CRYSTALS_500;
	if (r < 31) return T_CRYSTALS_1000;
	return T_CRYSTALS_2000;
}

static int EmptySlots(int s)
{
	int i, n = 0;
	for (i = 0; i < stores[s].length; i++)
		if (stores[s].items[i] == T_NOTHING) n++;
	return n;
}

/* position of the n-th empty slot of store s, or -1 */
static int EmptyPos(int s, int n)
{
	int i;
	for (i = 0; i < stores[s].length; i++) {
		if (stores[s].items[i] == T_NOTHING) {
			if (n-- == 0) return i;
		}
	}
	return -1;
}

static int NextIndex(int s)
{
	int i;
	for (i = 0; i < stores[s].length; i++)
		if (!stores[s].collected[i]) return i;
	return -1;
}

void Rando_Clear()
{
	randomizer = 0;
	memset(stores, 0, sizeof(stores));
}

void Rando_Generate()
{
	/* how many of each item go into the pools */
	int left_to_add[4] = { 25, 23, 22, 8 };   /* shield, charge, refill, artifacts */
	int keys_left = 3;
	int left_to_fill[RS_MAX];
	int total_fill = 0;
	int s, k;

	memset(stores, 0, sizeof(stores));
	stores[RS_ALPHA].length = 24;
	stores[RS_BETA].length = 24;
	stores[RS_GAMMA].length = 24;
	stores[RS_CHESTS].length = 16;
	stores[RS_CHESTS].crystal_fallback = 1;
	stores[RS_PEDESTALS].length = 3;
	for (s = 0; s < RS_MAX; s++) left_to_fill[s] = stores[s].length;

	/* PSI keys first: on a pedestal, or in the first half of a cache or
	   the chests, so the game never takes too long to finish */
	while (keys_left > 0) {
		int st = rand() % 13 / 3;           /* 0..4, pedestals are rarest */
		int off = (st == RS_PEDESTALS) ? 0 : rand() % (stores[st].length / 2);
		int pos = EmptyPos(st, off);
		if (pos < 0) continue;
		stores[st].items[pos] = T_PSI_KEY_1 + --keys_left;
		left_to_fill[st]--;
	}

	for (s = 0; s < RS_MAX; s++) total_fill += left_to_fill[s];

	/* everything else goes anywhere */
	for (k = 0; k < 4; k++) {
		while (left_to_add[k] > 0) {
			int item = (k < 3) ? (T_REFLECT_SHIELD + k) : (T_ARTIFACT_0 + left_to_add[k] - 1);
			int r = rand() % total_fill, st = 0, pos;
			while (r >= left_to_fill[st]) { r -= left_to_fill[st]; st++; }
			pos = EmptyPos(st, r);
			stores[st].items[pos] = item;
			total_fill--;
			left_to_fill[st]--;
			left_to_add[k]--;
		}
	}

	/* and the rest is crystals */
	for (s = 0; s < RS_MAX; s++) {
		while (EmptySlots(s) > 0) stores[s].items[EmptyPos(s, 0)] = MakeCrystals();
	}

	randomizer = 1;

	if (getenv("MERITOUS_DEBUG_RANDO")) {
		int counts[T_MAX] = {0}, i;
		for (s = 0; s < RS_MAX; s++) {
			printf("rando store %d:", s);
			for (i = 0; i < stores[s].length; i++) {
				printf(" %d", stores[s].items[i]);
				counts[stores[s].items[i]]++;
			}
			printf("\n");
		}
		printf("rando counts: shield %d charge %d refill %d artifacts", counts[1], counts[2], counts[3]);
		for (i = 0; i < 8; i++) printf(" %d", counts[T_ARTIFACT_0 + i]);
		printf(" keys %d %d %d crystals %d\n", counts[T_PSI_KEY_1], counts[T_PSI_KEY_2], counts[T_PSI_KEY_3],
			counts[T_CRYSTALS_500] + counts[T_CRYSTALS_1000] + counts[T_CRYSTALS_2000]);
	}
}

/* ------------------------------------------------------------------ */

static int AlreadyHave(int item)
{
	switch (item) {
		case T_REFLECT_SHIELD: return player_shield >= 25;
		case T_CIRCUIT_CHARGE: return circuit_fillrate >= 25;
		case T_CIRCUIT_REFILL: return circuit_recoverrate >= 25;
		case T_NOTHING: case T_CRYSTALS_500: case T_CRYSTALS_1000: case T_CRYSTALS_2000:
			return 0;
		default:
			return artifacts[item - T_ARTIFACT_0];
	}
}

static void GiveItem(int item, const char *source)
{
	int noise = 1;

	/* duplicates of maxed-out things turn into crystals */
	if (AlreadyHave(item)) item = MakeCrystals();

	switch (item) {
		case T_NOTHING:
			noise = 0;
			break;
		case T_REFLECT_SHIELD: player_shield++; break;
		case T_CIRCUIT_CHARGE: circuit_fillrate++; break;
		case T_CIRCUIT_REFILL: circuit_recoverrate++; break;
		case T_CRYSTALS_500:
		case T_CRYSTALS_1000:
		case T_CRYSTALS_2000: {
			int base = 500;
			if (item >= T_CRYSTALS_1000) base *= 2;
			if (item == T_CRYSTALS_2000) base *= 2;
			player_gems += rand() % ((1 << (explored / 200)) * base);
			break;
		}
		default:
			artifacts[item - T_ARTIFACT_0] = 1;
			noise = (item >= T_PSI_KEY_1) ? 3 : 2;
			break;
	}

	if (item >= T_PSI_KEY_1 && item <= T_PSI_KEY_3)
		snprintf(rando_msg, sizeof(rando_msg), "%s: %s answers your call", source, item_names[item]);
	else if (item >= T_ARTIFACT_0)
		snprintf(rando_msg, sizeof(rando_msg), "%s: %s%s", source, item < T_PSI_KEY_1 ? "Ancient artifact: " : "", item_names[item]);
	else
		snprintf(rando_msg, sizeof(rando_msg), "%s: %s", source, item_names[item]);
	specialmessage = RANDO_MSG;
	if (getenv("MERITOUS_DEBUG_RANDO")) printf("rando: %s\n", rando_msg);
	specialmessagetimer = (item >= T_ARTIFACT_0 && item <= T_PSI_KEY_3) ? 150 : 90;

	if (noise == 1) SND_Pos("dat/a/tone.wav", 128, 0);
	else if (noise == 2) SND_Pos("dat/a/crystal.wav", 128, 0);
	else if (noise == 3) SND_Pos("dat/a/crystal2.wav", 110, 0);
}

static int Take(int s)
{
	int i = NextIndex(s);
	if (i < 0) return stores[s].crystal_fallback ? MakeCrystals() : T_NOTHING;
	stores[s].collected[i] = 1;
	return stores[s].items[i];
}

const char *Rando_CacheName(int store)
{
	if (store < 0 || store > RS_GAMMA) return "";
	return cache_names[store];
}

int Rando_CacheIndex(int store)
{
	return NextIndex(store);
}

int Rando_CachePrice(int store)
{
	int k = NextIndex(store);
	if (k < 0) return -1;
	/* Gaiden's local cache pricing (same curve as the vanilla charge upgrade) */
	return (80 - training * 40) * k + (5 << k) * (4 - training * 2);
}

void Rando_BuyCache(int store)
{
	char src[24];
	snprintf(src, sizeof(src), "%s cache", cache_names[store]);
	GiveItem(Take(store), src);
}

int Rando_ChestIndex()
{
	return NextIndex(RS_CHESTS);
}

void Rando_OpenChest()
{
	GiveItem(Take(RS_CHESTS), "Chest");
}

void Rando_CollectPedestal(int i)
{
	if (i < 0 || i >= 3 || stores[RS_PEDESTALS].collected[i]) return;
	stores[RS_PEDESTALS].collected[i] = 1;
	GiveItem(stores[RS_PEDESTALS].items[i], "Pedestal");
}

int Rando_PedestalTaken(int i)
{
	if (i < 0 || i >= 3) return 0;
	return stores[RS_PEDESTALS].collected[i];
}

int Rando_PedestalsTaken()
{
	return Rando_PedestalTaken(0) + Rando_PedestalTaken(1) + Rando_PedestalTaken(2);
}

/* ------------------------------------------------------------------ */
/* Save data: appended after the player data. Older saves simply end
   before the marker, and older builds stop reading before it.        */

#define RANDO_MAGIC 0x524E4431   /* "RND1" */

void Rando_Write()
{
	int s, i;
	FWInt(RANDO_MAGIC);
	FWInt(randomizer);
	if (!randomizer) return;
	for (s = 0; s < RS_MAX; s++) {
		FWInt(stores[s].length);
		FWInt(stores[s].crystal_fallback);
		for (i = 0; i < stores[s].length; i++) {
			FWInt(stores[s].items[i]);
			FWChar(stores[s].collected[i]);
		}
	}
}

void Rando_Read()
{
	int s, i;
	Rando_Clear();
	if (FRInt() != RANDO_MAGIC) return;
	if (!FRInt()) return;
	for (s = 0; s < RS_MAX; s++) {
		stores[s].length = FRInt();
		if (stores[s].length < 0 || stores[s].length > STORE_SLOTS) { Rando_Clear(); return; }
		stores[s].crystal_fallback = FRInt();
		for (i = 0; i < stores[s].length; i++) {
			stores[s].items[i] = FRInt();
			if (stores[s].items[i] < 0 || stores[s].items[i] >= T_MAX) stores[s].items[i] = T_CRYSTALS_500;
			stores[s].collected[i] = FRChar();
		}
	}
	randomizer = 1;
	if (getenv("MERITOUS_DEBUG_RANDO")) {
		printf("rando loaded:");
		for (s = 0; s < RS_MAX; s++) {
			printf(" [");
			for (i = 0; i < stores[s].length; i++) printf("%s%d%s", i ? " " : "", stores[s].items[i], stores[s].collected[i] ? "*" : "");
			printf("]");
		}
		printf("\n");
	}
}
