//
//   theme.c
//
//   The lighting themes (see theme.h).
//
//   This file is part of Meritous and is distributed under the GNU GPL v3
//   (see gpl.txt).
//

#include <stddef.h>
#include "gfx.h"
#include "theme.h"

const Theme themes[THEME_COUNT] = {
	{
		"Default", "The game's normal look",
		0.46f, {1.0f, 1.0f, 1.0f},
		0.72f, 340.0f, {1.0f, 0.93f, 0.82f},
		1.0f, 1.0f,
		0.55f, 1.0f, 0.35f, 1.0f,
		0.0f, 0.0f, {0, 0, 0},
		0.0f, 0.0f, {0, 0, 0}, 0, 0.0f,
		0.0f, 0.0f, {0, 0, 0}, WX_DUST, 46,
		0.0f, {0, 0}, {0, 0, 0},
		FLOOR_NONE, 0.0f, 0.0f, {0, 0, 0}, 0.10f,
		0.0f, 1.0f, {1.0f, 1.0f, 1.0f}, 1.0f, 1.0f, 0.0f, 1.0f
	},
	{
		/* pitch black rooms: only what glows gives light */
		"Darkness", "Dark rooms; only glowing things light up",
		0.035f, {0.55f, 0.65f, 1.0f},
		0.42f, 165.0f, {1.0f, 0.82f, 0.6f},
		1.9f, 2.2f,
		0.85f, 1.5f, 0.9f, 1.25f,
		0.55f, 78.0f, {0.75f, 0.3f, 1.0f},
		0.30f, 92.0f, {1.0f, 0.62f, 0.32f}, 6, 0.25f,
		0.16f, 44.0f, {1.0f, 0.9f, 0.7f}, WX_MOTES, 64,
		0.0f, {0, 0}, {0, 0, 0},
		FLOOR_NONE, 0.0f, 0.0f, {0, 0, 0}, 0.28f,
		0.1f, 1.08f, {0.95f, 0.97f, 1.05f}, 1.35f, 1.3f, 0.0f, 1.5f
	},
	{
		/* the Dome's walls channel psi from the planet (see the help file):
		   here you can see it flowing through them */
		"Ley Lines", "Psi streams through the Dome's walls",
		0.16f, {0.55f, 0.65f, 1.0f},
		0.55f, 260.0f, {0.85f, 0.9f, 1.0f},
		1.4f, 1.6f,
		0.9f, 1.3f, 0.6f, 1.2f,
		0.35f, 64.0f, {0.4f, 0.8f, 1.0f},
		0.22f, 80.0f, {0.35f, 0.75f, 1.0f}, 5, 0.0f,
		0.06f, 30.0f, {0.5f, 0.85f, 1.0f}, WX_SPARKS, 50,
		0.0f, {0, 0}, {0, 0, 0},
		FLOOR_LEY, 1.0f, 1.0f, {0.3f, 0.75f, 1.0f}, 0.22f,
		0.0f, 1.05f, {0.92f, 0.98f, 1.1f}, 1.15f, 1.0f, 0.0f, 1.3f
	},
	{
		"Infernal", "Lava cracks, braziers and embers",
		0.12f, {1.0f, 0.45f, 0.25f},
		0.55f, 250.0f, {1.0f, 0.75f, 0.5f},
		1.3f, 1.5f,
		1.0f, 1.3f, 0.5f, 1.0f,
		0.40f, 70.0f, {1.0f, 0.25f, 0.05f},
		0.40f, 105.0f, {1.0f, 0.5f, 0.15f}, 7, 0.6f,
		0.10f, 34.0f, {1.0f, 0.5f, 0.15f}, WX_EMBERS, 70,
		0.0f, {0, 0}, {0, 0, 0},
		FLOOR_LAVA, 1.0f, 0.0f, {0, 0, 0}, 0.12f,
		0.05f, 1.1f, {1.12f, 0.95f, 0.82f}, 1.25f, 1.0f, 1.0f, 1.2f
	},
	{
		"Glacial", "Moonlight, long shadows, ice and snow",
		0.22f, {0.55f, 0.7f, 1.0f},
		0.55f, 300.0f, {0.85f, 0.92f, 1.0f},
		1.2f, 1.3f,
		0.8f, 1.1f, 0.5f, 0.9f,
		0.25f, 60.0f, {0.5f, 0.8f, 1.0f},
		0.12f, 80.0f, {0.6f, 0.85f, 1.0f}, 9, 0.0f,
		0.0f, 0.0f, {0, 0, 0}, WX_SNOW, 90,
		0.55f, {-0.55f, -0.83f}, {0.6f, 0.75f, 1.0f},
		FLOOR_FROST, 1.0f, 0.0f, {0, 0, 0}, 0.42f,
		0.25f, 1.1f, {0.88f, 0.96f, 1.12f}, 1.15f, 0.8f, 0.0f, 1.0f
	},
	{
		"Bioluminescent", "Glowing fungus and spores in the dark",
		0.05f, {0.3f, 0.6f, 0.65f},
		0.38f, 190.0f, {0.75f, 1.0f, 0.9f},
		1.6f, 1.8f,
		1.3f, 1.5f, 0.8f, 1.1f,
		0.45f, 70.0f, {0.2f, 1.0f, 0.5f},
		0.32f, 70.0f, {0.2f, 1.0f, 0.75f}, 4, 0.3f,
		0.22f, 40.0f, {0.35f, 1.0f, 0.8f}, WX_SPORES, 70,
		0.0f, {0, 0}, {0, 0, 0},
		FLOOR_FUNGUS, 1.0f, 0.35f, {0.15f, 1.0f, 0.7f}, 0.18f,
		0.1f, 1.05f, {0.9f, 1.05f, 1.02f}, 1.3f, 1.0f, 0.0f, 1.4f
	},
	{
		/* black and white; only light sources keep their colour */
		"Noir", "Black and white; only psi has colour",
		0.20f, {1.0f, 1.0f, 1.0f},
		0.95f, 310.0f, {1.0f, 1.0f, 1.0f},
		1.6f, 1.8f,
		1.2f, 1.2f, 0.4f, 0.8f,
		0.45f, 66.0f, {1.0f, 0.08f, 0.05f},
		0.0f, 0.0f, {0, 0, 0}, 0, 0.0f,
		0.0f, 0.0f, {0, 0, 0}, WX_ASH, 40,
		0.0f, {0, 0}, {0, 0, 0},
		FLOOR_NOIR, 1.0f, 0.0f, {0, 0, 0}, 0.2f,
		1.0f, 1.4f, {1.0f, 1.0f, 1.0f}, 1.5f, 2.4f, 0.0f, 1.6f
	},
};

const Theme *Theme_Current()
{
	return &themes[GFX_ThemeActive()];
}
