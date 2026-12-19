//
//   compat.h
//
//   SDL 1.2 -> SDL 2 compatibility shims for the Meritous code base.
//   Included (via gfx.h) by every game module after the SDL headers.
//
//   This file is part of Meritous and is distributed under the GNU GPL v3
//   (see gpl.txt).
//

#ifndef COMPAT_H
#define COMPAT_H

#include <SDL.h>
#include <SDL_image.h>

/* SDL 1.2 flag names */
#ifndef SDL_SRCCOLORKEY
#define SDL_SRCCOLORKEY SDL_TRUE
#endif
#undef SDL_RLEACCEL
#define SDL_RLEACCEL 0

#define SDL_LOGPAL  0x01
#define SDL_PHYSPAL 0x02

/* SDL_SetPalette: the logical palette lives on the surface, the physical
   palette is what the renderer uses to colour the 8-bit frame. */
int Compat_SetPalette(SDL_Surface *s, int flags, SDL_Color *colors, int first, int n);
#define SDL_SetPalette Compat_SetPalette

/* IMG_Load: always hands back an 8-bit surface (greyscale palette for
   images that are not already palettised), as the SDL 1.2 game expects. */
SDL_Surface *Compat_IMG_Load(const char *file);
#ifndef COMPAT_NO_IMG_OVERRIDE
#define IMG_Load Compat_IMG_Load
#endif

/* Blits go through the renderer so it can track which pixels are
   sprites / effects / UI for the enhanced lighting pipeline. */
int GFX_Blit(SDL_Surface *src, const SDL_Rect *srcrect, SDL_Surface *dst, SDL_Rect *dstrect);
#ifndef COMPAT_NO_BLIT_OVERRIDE
#undef SDL_BlitSurface
#define SDL_BlitSurface GFX_Blit
#endif

void VideoUpdate();
#define SDL_UpdateRect(s, x, y, w, h) VideoUpdate()

#endif
