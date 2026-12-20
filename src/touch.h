//
//   touch.h
//
//   On-screen touch controls and game controller support. Both are
//   translated into ordinary key events, so every menu and the game
//   itself work with them unchanged.
//
//   This file is part of Meritous and is distributed under the GNU GPL v3
//   (see gpl.txt).
//

#ifndef TOUCH_H
#define TOUCH_H

#include <SDL.h>

enum {
	TW_STICK = 0,
	TW_BUTTON = 1
};

typedef struct {
	float x, y, r;        /* centre and radius, drawable pixels */
	int kind;
	float alpha;
	int pressed;
	float kx, ky;         /* stick knob offset, drawable pixels */
	char label[5];
} TouchWidget;

#define TOUCH_MAX_WIDGETS 8

/* 1 while the on-screen controls are shown (touch was used last). */
extern int touch_visible;
/* Set by the game loop: 1 while in normal gameplay (not paused, no map,
   no menus). The stick only auto-repeats outside gameplay. */
extern int touch_gameplay;

void Touch_Init();
/* Called once per frame from the main thread with the drawable size.
   Fills the widgets to draw and returns their number (0 when hidden). */
int  Touch_Frame(TouchWidget *w, int dw, int dh);
/* Label to show in "Press X to ..." texts while touch is in use, or NULL. */
/* Widget geometry only, without the per-frame work (screenshots). */
int  Touch_Widgets(TouchWidget *w, int dw, int dh);
const char *Touch_ActionLabel(int action);

/* --- tappable menus --------------------------------------------------
   While drawing a frame, a menu registers its items (in the coordinates of
   the surface being drawn). A tap that starts and ends on an item arrives
   as an SDL event of type touch_menu_event: user.code = item id,
   user.data1 / data2 = tap position (intptr_t) in the same coordinates. */
extern Uint32 touch_menu_event;
/* 1 on phones: menus and messages are drawn with double size text. */
extern int ui_big;
/* Set by the game loop: 0 hides the AUTO button, 1 shows it, 2 shows it lit
   (autoplay on). It sends F10, the autoplay toggle. */
extern int touch_auto_button;
void Touch_MenuItem(int id, int x, int y, int w, int h);
/* From the renderer, once per frame before Touch_Frame: where the game
   image (sw x sh game pixels) sits in the drawable. */
void Touch_SetView(int vx, int vy, int vw, int vh, int sw, int sh);

#endif
