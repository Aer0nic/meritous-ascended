#
#   Makefile
#
#   Copyright 2007, 2008 Lancer-X/ASCEAI
#
#   This file is part of Meritous.
#
#   Meritous is free software: you can redistribute it and/or modify
#   it under the terms of the GNU General Public License as published by
#   the Free Software Foundation, either version 3 of the License, or
#   (at your option) any later version.
#
#   Meritous is distributed in the hope that it will be useful,
#   but WITHOUT ANY WARRANTY; without even the implied warranty of
#   MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#   GNU General Public License for more details.
#
#   You should have received a copy of the GNU General Public License
#   along with Meritous.  If not, see <http://www.gnu.org/licenses/>.
#
#   Requires SDL2, SDL2_image, SDL2_mixer and zlib. OpenGL 3.3 is used
#   at run time when available (loaded dynamically, nothing to link).
#
PKG_CONFIG ?= pkg-config
SDL_CFLAGS := $(shell $(PKG_CONFIG) --cflags sdl2 SDL2_image SDL2_mixer)
SDL_LIBS   := $(shell $(PKG_CONFIG) --libs sdl2 SDL2_image SDL2_mixer)

CFLAGS  ?= -O2 -g
CFLAGS  += -Wall $(SDL_CFLAGS)
LDLIBS  += $(SDL_LIBS) -lz -lm

OBJS = 	src/levelblit.o \
		src/mapgen.o \
		src/demon.o \
		src/gamemap.o \
		src/tiles.o \
		src/save.o \
		src/help.o \
		src/audio.o \
		src/boss.o \
		src/ending.o \
		src/gfx.o \
		src/fx.o \
		src/input.o \
		src/rando.o \
		src/touch.o \
		src/platform.o \
		src/theme.o \
		src/models.o \
		src/anim.o \
		src/autoplay.o

HEADERS = $(wildcard src/*.h) $(wildcard src/*.inl)

default:	meritous

src/%.o:	src/%.c $(HEADERS)
		$(CC) -c -o $@ $< $(CFLAGS)

meritous:	$(OBJS)
		$(CC) -o $@ $(OBJS) $(LDLIBS)

clean:
		rm -f $(OBJS) meritous

.PHONY: default clean
