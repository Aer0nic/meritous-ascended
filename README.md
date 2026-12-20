# Meritous Ascended

Meritous Ascended is a modernised edition of Lancer-X/ASCEAI's Meritous v1.2
(GPLv3), ported to SDL2 and given a modern presentation layer, plus a randomizer mode and rebindable controls.
The original game logic, balance and save files are unchanged.

## What's new

* **SDL2 port.** It builds and runs on current Linux, Windows (MSYS2) and macOS.
* **Proper widescreen.** The play field widens to match your display (16:9,
  16:10, up to about 21:9) instead of stretching. You see more of the dungeon,
  and the HUD stays anchored to the screen edges. Menus and cutscenes keep their
  original 4:3 layout and are pillarboxed. The window is resizable, and pixels
  are scaled sharply at any size.
* **Enhanced graphics** (optional, needs OpenGL 3.3):
  * dynamic 2D lights: your own light, the psi circuit, its release flash,
    glowing checkpoints, chests, upgrade pads, bullets and crystals
  * soft shadows ray-traced against the tile map; wall faces catch light
    from the side that faces it
  * bump mapping derived from the original greyscale art
  * ambient occlusion along walls and drop shadows under characters
  * HDR bloom, filmic tone mapping, vignette and subtle film grain
* **Themes** (Options → Theme or F6; enhanced graphics only). Each theme
  changes the lighting, ambient light and colour grade, and adds its own
  particles and floor effects:
  * **Default**: the game's own look.
  * **Darkness**: the rooms are almost black. Only glowing things give
    light: psi blasts, bullets, the circuit, crystals, faint auras around the
    monsters, dim light sources along the walls, and the motes drifting in
    the air.
  * **Ley Lines**: the Dome's walls channel psi, and here you can see it
    flowing through them as glowing veins. Electric sparks crackle in the air.
  * **Infernal**: lava cracks glow in the floor, embers rise from braziers
    along the walls, and the air shimmers with heat.
  * **Glacial**: cold moonlight casts long shadows, the floors are icy and
    glint, and snow falls.
  * **Bioluminescent**: a dark cave. Glowing fungus grows where the floor
    meets the walls, and luminous spores float in the air.
  * **Noir**: black and white with hard shadows. Only light sources keep
    their colour, and the monsters glow blood red.
* **Ray tracing** (Options → Ray tracing or F7; enhanced only). Lights cast
  more shadow rays, giving softer shadows. Light bounces off walls and floors
  (one-bounce global illumination with temporal accumulation). In 3D mode,
  glossy floors also show screen-space reflections.
* **3D models** (Options → 3D models or F8; enhanced only). The walls are
  extruded into real 3D blocks with masonry sides, drawn with a slight
  perspective. The player, every monster type, the bosses, crystals,
  chests, checkpoints, upgrade pads, save obelisks, pedestals and the compass
  become animated 3D models built from primitives. Everything is lit by the
  same lights, through a deferred renderer with shadows traced through a
  height field. Select 3D models in Options and press Enter (or click it)
  to choose which parts are 3D: walls, player, monsters, bosses, psi
  crystals, objects, the compass overlay and the psi shield. Parts turned
  off are drawn as animated sprites. Flat walls use their original tile
  art and still cast shadows. Saved as `models_3d_off` (a bit mask of the
  parts turned off).
  The models follow the lore:
  * Merit is a hooded psi user riding a glowing psi disc. He sways and banks
    into turns, his legs and arms swing as he moves, and his robe trails
    behind him. He breathes and looks around while idle, and raises his staff
    as the circuit charges, its crystal glowing brighter.
  * The monsters are shadow creatures made of psi:
    * goo blobs hop and squash
    * crawlers scuttle on a tripod gait
    * walkers stride on two legs, then float as ghosts
    * gears, tri-arm pyramids and clawed cores spin
    * spore clouds swirl
    * tadpoles wiggle their tails
    * ring watchers turn to track you
  * Dying monsters shrink and crystallise.
  * The compass is a brass gimbal on a plinth whose glowing needle points at
    your current goal. Standing on it shows the compass overlay as glowing
    3D rings and beaded arrows floating above the walls, so nothing hides
    it.
* **Smooth monsters** (enhanced): monsters really move in 5 pixel hops;
  they are now drawn gliding between them. Gameplay is unchanged.
* **Psionic barrier shield** (enhanced): the reflect shield is a shimmering
  energy barrier with a flowing lattice and dashed orbiting layers. With 3D
  models it is a 3D lattice dome around Merit, with an energy wave climbing
  it; it thins out and breaks up as it weakens, flickers while recovering,
  and each layer above 15 adds a ring orbiting it. Options -> 3D models ->
  Psi shield turns the 3D version off.
* **Quality of life** (Options -> Quality of life...):
  * **Psi Pull** (off by default; `psi_pull` in the config): while the
    circuit charges above 5.0, nearby psi crystals drift toward you. Every
    3.5 above that pulls harder and from further away (faint rings show
    the field). When you release the circuit, crystals still in the field
    are blown a short way off. It switches itself off once you have the
    Crystal gatherer artifact.
* **Autoplay** (Options -> Autoplay..., or F10 at any time during play):
  a bot plays the game for you, and you can take over or hand back
  whenever you like. It presses the same keys you would and only uses what
  a player can know: the rooms it has seen, the doors out of them, what is
  on screen and where the compass points. The status line at the bottom
  says what it is doing and why.
  * **Goal**: Finish the game (artifacts, bosses, the seal, home), Explore
    every room, Buy every upgrade, Defeat every enemy, or Find every
    artifact (clear the artifact rooms and open the chests). Once a goal
    is reached it carries on to finish the game.
  * **Tactics**: *Aggressive* hunts monsters (seek and destroy), pushes
    deeper sooner and spends on the circuit first; *Balanced* weighs
    exploring, upgrading and fighting evenly and keeps itself upgraded;
    *Exploratory* rushes through rooms to treasures and the next goal and
    fights when it has to, putting more into the shield. All of them buy
    upgrades, each in its own proportions.
  * How it plays: it plans with a map of the rooms it knows (shortest
    routes, checkpoint teleports for long trips) and scores every
    objective by its goal, its tactics and how far away it is. In a fight
    it looks half a second ahead at every bullet, beam and monster about
    to fire, and takes the safest move that still gets somewhere. It
    keeps the circuit charged, releases it when that kills (or to wipe
    out bullets it can't dodge), steps out of a room to recover when
    spent or hurt (monsters only shoot at you in their own room), uses the
    crystal device, collects the crystals and hearts, opens chests, and
    only goes as deep as its upgrades and artifacts allow. Before a boss
    it makes sure it is strong enough.
  * Goal, tactics and the AUTO touch button are saved (`autoplay_goal`,
    `autoplay_tactics`, `autoplay_button` in the config); autoplay itself
    always starts off.
* **Crystal colour** (Options): psi crystals can be recoloured to make
  them easier to spot: Gold, Emerald, Ruby, Amethyst, Cyan, White or a
  cycling Rainbow. In those colours they glow brightly and light the floor
  around them in that colour, including as 3D models. "Original" keeps the
  game's look. Needs OpenGL.
* **Zoom**: - and = (or the mouse wheel) zoom the game view smoothly
  from 0.6x out to 2.5x in. Zoomed out you see more of the dungeon; enemy
  activation still works by room, so gameplay is unchanged. The zoom level
  is remembered. Works with classic and enhanced graphics (needs OpenGL).
* **Holographic map** (Tab, enhanced graphics). The map is redrawn on the
  GPU:
  * neon room outlines, coloured by depth: teal near the start, through
    violet, to red and amber deep in the Dome
  * glowing doorways and orange locked doors
  * icons for checkpoints, chests, upgrades, save points, crystal devices
    and pedestals
  * boss rooms pulse red and artifact rooms are gold
  * your current room glows, and the player has a radar ping and facing
    marker
  * smooth panning and zoom (- / = / wheel)
  * an overview of everything you've explored, with the current view
    marked, and a legend
  * while choosing a teleport target, the destination room flashes
  Classic graphics keep the original map.
* **More sprite animation** (enhanced graphics, 2D). The player hovers on his
  disc, leans into side movement, and his shadow thins as he rises. Monsters
  move in ways that suit their sprites:
  * goo hops and squashes
  * crawlers face where they're going
  * orbs pulse
  * walkers bob
  * gears and tri-arm creatures spin
  * tadpoles swim nose first
* **New animations and effects:** particle bursts when enemies are hit and die,
  bullet impact sparks, crystal pickup sparkles, footstep dust, psi motes being
  drawn in while you charge, and a screen-distorting shockwave plus a light
  flash when you release the circuit. Taking damage triggers screen shake and a
  red pulse. A brief light swell plays as you enter a room, and dust drifts
  through your light. Using a checkpoint teleporter dissolves your character
  into glowing pixels that swirl, smear across the map to the destination and
  rebuild you there. With effects off (F3) it's the original instant jump.
* **Line of sight through doorways.** You can see enemies and their bullets
  in explored rooms when there's a clear line through an open doorway, so you
  see them coming before they reach you. Walls and unexplored rooms still hide
  them. The "?" markers from the enemy-sensing artifact still show for
  everything you can't see directly.
* **Randomizer mode** ("New Game (Randomizer)" on the title screen), adapted
  from the local item randomizer in
  [Meritous Gaiden / Meritous-AP](https://github.com/FelicitusNeko/meritous-ap)
  by FelicitusNeko (KewlioMZX), GPLv3. The three enhancement tiles become the
  Alpha, Beta and Gamma caches. Each purchase gets you the next item from a
  shuffled pool instead of a fixed stat upgrade: reflect shield, circuit charge
  or circuit refill upgrades, any of the 8 artifacts, a PSI key, or crystals.
  Storage chests and the three PSI key pedestals draw from the same pools, so
  a PSI key can turn up in a cache or chest, and a pedestal can hold anything.
  Keys are always placed in the first half of a pool, so the game stays
  finishable. Cache prices rise with every purchase from that cache. The
  cursed seal, the Agate Knife and the boss rewards work as in the original.
  The Archipelago multiworld client is not included. Randomizer games save
  and load like normal games, and older save files still load.
* **Rebindable controls**: Options, then Controls. Every action (move, charge,
  activate, map, pause, help) takes two keys. Arrow keys and Enter always
  work in menus, and Escape is fixed (quit prompt / back). In-game prompts
  show the key you've bound ("Press E to open the storage chest").
* **Options menu** on the title screen, or press O during play: music volume, sound volume, graphics
  (classic / enhanced), theme, ray tracing, 3D models, crystal colour, quality of life, effects, widescreen, fullscreen, scanlines, v-sync,
  controls. The mouse works in it too: point at a row and click. Settings
  are saved to `meritous.cfg`.

## Hotkeys (any time)

| Key               | Action                                   |
|-------------------|------------------------------------------|
| F2                | Toggle classic / enhanced graphics       |
| F3                | Toggle particles, shake and shockwaves   |
| F4                | Toggle scanline filter                   |
| F5                | Toggle widescreen / 4:3                  |
| F6                | Next theme (enhanced only)               |
| F7                | Toggle ray tracing (enhanced only)       |
| F8                | Toggle 3D models (enhanced only)         |
| F10               | Autoplay on / off (during play)          |
| - / = or wheel    | Zoom the game view out / in (smooth; on the map, zooms the map) |
| F11 or Alt+Enter  | Toggle fullscreen                        |

Default game controls: arrows or WASD to move, Space to charge, Enter to
activate, Tab for the map, P to pause, H for help, O for the options menu
(the game pauses behind it), Esc to quit. All except
Esc can be changed in Options → Controls.

## Building

You need a C compiler, `pkg-config`, SDL2, SDL2_image, SDL2_mixer and zlib.
OpenGL is loaded at run time, so there's nothing extra to link.

* Debian/Ubuntu: `sudo apt install build-essential pkg-config libsdl2-dev libsdl2-image-dev libsdl2-mixer-dev zlib1g-dev`
* Fedora: `sudo dnf install gcc make pkgconf SDL2-devel SDL2_image-devel SDL2_mixer-devel zlib-devel`
* Windows (MSYS2 MinGW64 shell): `pacman -S mingw-w64-x86_64-gcc mingw-w64-x86_64-pkgconf mingw-w64-x86_64-SDL2 mingw-w64-x86_64-SDL2_image mingw-w64-x86_64-SDL2_mixer mingw-w64-x86_64-zlib make`
* macOS (Homebrew): `brew install sdl2 sdl2_image sdl2_mixer pkg-config`

Then:

    make
    ./meritous            # run it from this folder (it loads dat/ relative to it)
    ./meritous fullscreen

If OpenGL 3.3 isn't available, the game falls back to a plain SDL renderer
with the classic look. `MERITOUS_NO_GL=1` forces that mode.

## Android

The `android/` folder builds an APK with the same game (randomizer, lighting,
everything) for phones and tablets.
The Android version has every option the PC version has (themes, ray tracing,
3D models, crystal colour, Quality of life, Autoplay), except Fullscreen: a
phone app is always full screen. Autoplay is turned on in Options →
Autoplay... (from the title menu or the pause box), or with the AUTO touch
button, which that menu can show or hide. A tap on AUTO or on the bot's status
line at the top of the screen hands control back.

To build:

    cd android
    ./fetch-deps.sh                      # SDL2, SDL2_image, SDL2_mixer + libxmp sources
    echo "sdk.dir=/path/to/Android/Sdk" > local.properties
    ./gradlew assembleDebug              # needs NDK 30 (see app/build.gradle)
    adb install -r app/build/outputs/apk/debug/app-debug.apk

* Rendering uses OpenGL ES 3.0 (the same shaders, compiled as GLSL ES), so the
  enhanced lights, shadows and bloom work on phones.
* Touch controls: a floating stick on the left half of the screen (it appears
  where your thumb lands), PSI (hold to charge the circuit, release to fire)
  and USE on the right, and MAP, pause (II), help (?) and AUTO (autoplay)
  buttons. Pinch with two fingers to zoom the view. The system
  Back gesture works as Escape (close the map, quit prompt).
* Menus are drawn with double size text and can be tapped directly: the
  title menu, Options (tap a volume bar to set it), Controls, the quit prompt
  and the pause box, which has Resume and Options buttons (Options opens the
  options menu without leaving the game). In-game prompts show the touch button names
  ("Press USE to ...") and use larger text.
* Game controllers work too (also on the desktop): stick/D-pad move, A uses,
  X / RB / RT charge, Y map, Start pause, LB help, B / Back escape. Using a
  keyboard or controller hides the touch controls; touching shows them again.
* The game data is packed into the APK and unpacked into the app's private
  storage on first launch; the save file and settings live there too.
* `MERITOUS_TOUCH=1` shows the touch layout on the desktop, and
  `MERITOUS_GLES=1` makes the desktop build use OpenGL ES 3.0, to test both.

## Source layout

* `src/gfx.c`, `src/gfx.h`: window, 8-bit layers, OpenGL pipeline and shaders,
  settings, plus the SDL_Renderer fallback
* `src/gfxmap.inl`: the holographic map renderer, included by `gfx.c`
* `src/gfx3d.inl`: the 3D renderer (G-buffer, height-field shadows, ray traced
  GI and reflections), included by `gfx.c`
* `src/theme.c`, `src/theme.h`: the theme table
* `src/models.c`, `src/models.h`: procedural animated 3D models
* `src/anim.c`, `src/anim.h`: extra 2D sprite animation
* `src/fx.c`, `src/fx.h`: particles, light gathering, theme weather, shake,
  shockwaves, teleport animation
* `src/rando.c`, `src/rando.h`: randomizer mode (adapted from Meritous Gaiden)
* `src/autoplay.c`, `src/autoplay.h`: the autoplay bot (its view of the
  monsters, bullets and crystals comes from `AP_*` functions in `demon.c`)
* `src/input.c`, `src/input.h`: key bindings
* `src/touch.c`, `src/touch.h`: touch controls, tappable menus, game controllers
* `src/platform.c`, `src/platform.h`: Android start-up (data unpacking, logcat)
* `android/`: Gradle / ndk-build project for the APK
* `src/compat.h`: SDL 1.2 → SDL2 shims used by the original code
* `original_backup/`: the untouched original source and Makefile

## Automated testing

`MERITOUS_SCRIPT` runs the game in a hidden window, injects key events and
saves screenshots, for checking rendering without touching the desktop:

    MERITOUS_CFG=/tmp/test.cfg MERITOUS_SAVE=/tmp/test.sav MERITOUS_SHOT_DIR=/tmp/shots \
    MERITOUS_SCRIPT="230:Return:1;232:Return:0;g30:shot;g40:space:1;g80:space:0;g84:shot;g100:quit" ./meritous

Entries are `frame:key:down(1)/up(0)`, `frame:shot` or `frame:quit`, and
`frame:click:X*1000+Y` or `frame:tap:X*1000+Y` (a mouse click or a finger tap
at a menu point; with `MERITOUS_TOUCH=1` the desktop shows the phone UI), and
`frame:pinch:D` (a two-finger pinch that ends D/1000 of the screen apart). A `g`
prefix counts frames from the start of gameplay. `MERITOUS_SAVE=/path` uses a
different save file, so tests never touch `SaveFile.sav`. Other test hooks:
`MERITOUS_TEST_ROOM=n` (start in a room with at least n enemies),
`MERITOUS_TEST_PEEK=n` (stand outside the doorway of such a room),
`MERITOUS_TEST_CHECKPOINTS=1` (start on a teleporter with another checkpoint
unlocked), `MERITOUS_TEST_CACHE=1` and `MERITOUS_TEST_GEMS=n` (stand on a cache
with crystals), `MERITOUS_DEBUG_RANDO=1` (print the randomizer pools and
rewards), `MERITOUS_TEST_SAVEKEY=1` (F9 saves to `MERITOUS_SAVE`),
`MERITOUS_TEST_EXPLORE=n` (mark the n nearest rooms explored, for the map),
`MERITOUS_TEST_COMPASS=1` (start next to a compass tile; `=2` on it),
`MERITOUS_TEST_SHIELD=n` (an n layer reflect shield),
`MERITOUS_TEST_CIRCUIT=n` (circuit fill rate n, so a bigger circuit),
`MERITOUS_TEST_CRYSTALS=n` (scatter n crystals around the player),
`MERITOUS_DEBUG_ZOOM=1` (log world layer resizes while zooming),
`MERITOUS_TEST_DIST=n` (with `MERITOUS_TEST_ROOM`, only rooms at least n
rooms from the start), `MERITOUS_GALLERY=n` (draw one of every monster type
next to the player; n picks their form), and `MERITOUS_PROFILE=1` (print the
average frame time every 120 frames).

Autoplay can be tested the same way: `MERITOUS_TEST_AUTOPLAY=goal,tactics`
starts a game with the bot on (goal 0-4 and tactics 0-2 in the order of
the menu), `MERITOUS_FAST=1` drops the frame delay (about 400 frames a
second), `MERITOUS_SEED=n` makes the dungeon the same every run, and
`MERITOUS_AP_LOG=n` prints the bot's progress every n frames, every hit it
takes and how it spent its time:

    MERITOUS_FAST=1 MERITOUS_SEED=5 MERITOUS_TEST_AUTOPLAY=0,1 MERITOUS_AP_LOG=5000 \
    MERITOUS_CFG=/tmp/ap.cfg MERITOUS_SAVE=/tmp/ap.sav \
    MERITOUS_SCRIPT="300:Return:1;302:Return:0;g60000:quit" ./meritous
