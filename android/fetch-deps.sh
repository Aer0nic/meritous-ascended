#!/bin/sh
# Downloads the SDL2 libraries the Android build compiles from source.
set -e
cd "$(dirname "$0")"
mkdir -p deps
cd deps
get() { [ -d "$2" ] || { curl -sSL "$1" | tar xz; }; }
get https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-2.32.10.tar.gz SDL2-2.32.10
get https://github.com/libsdl-org/SDL_image/releases/download/release-2.8.12/SDL2_image-2.8.12.tar.gz SDL2_image-2.8.12
get https://github.com/libsdl-org/SDL_mixer/releases/download/release-2.8.2/SDL2_mixer-2.8.2.tar.gz SDL2_mixer-2.8.2
# tracker music (.mod/.s3m/.xm) needs libxmp, a git submodule of SDL_mixer
[ -d SDL2_mixer-2.8.2/external/libxmp/src ] || \
    git clone -q --depth 1 -b 4.6.3-SDL https://github.com/libsdl-org/libxmp.git SDL2_mixer-2.8.2/external/libxmp
echo "deps ready"
