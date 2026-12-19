//
//   platform.h
//
//   This file is part of Meritous and is distributed under the GNU GPL v3
//   (see gpl.txt).
//

#ifndef PLATFORM_H
#define PLATFORM_H

/* Call first thing in main(), before SDL_Init. */
void Platform_Init();
/* Leave the game for good (desktop: SDL_Quit + exit; Android: close the
   activity properly so the system does not restart it). */
void Platform_Quit();

#endif
