// rando.h
//
// Item randomizer game mode.
//
// Adapted from Meritous Gaiden / Meritous-AP (itemstore.c, itemhandler.c),
// Copyright (C) 2022 FelicitusNeko (KewlioMZX),
// https://github.com/FelicitusNeko/meritous-ap
// The Archipelago multiworld client is not included; this is the local
// randomizer only.
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.

#ifndef RANDO_H
#define RANDO_H

/* item pools ("stores") */
enum {
	RS_ALPHA,      /* shield enhancement tile   -> Alpha cache */
	RS_BETA,       /* charge enhancement tile   -> Beta cache  */
	RS_GAMMA,      /* refill enhancement tile   -> Gamma cache */
	RS_CHESTS,     /* storage chests in artifact rooms        */
	RS_PEDESTALS,  /* the three PSI key pedestals             */
	RS_MAX
};

extern int randomizer;           /* 1 while playing a randomizer game */
extern char rando_msg[100];      /* text shown for specialmessage == RANDO_MSG */
#define RANDO_MSG 99

void Rando_Generate();           /* new randomizer game: shuffle the pools */
void Rando_Clear();              /* back to vanilla rules */

const char *Rando_CacheName(int store);
int  Rando_CacheIndex(int store);   /* next slot (0-based), -1 when empty */
int  Rando_CachePrice(int store);   /* crystals for the next item */
void Rando_BuyCache(int store);     /* caller has checked and paid the price */
int  Rando_ChestIndex();            /* next chest slot, -1 = extra (crystals) */
void Rando_OpenChest();
void Rando_CollectPedestal(int i);
int  Rando_PedestalTaken(int i);
int  Rando_PedestalsTaken();

void Rando_Write();                 /* appended to the save file */
void Rando_Read();

#endif
