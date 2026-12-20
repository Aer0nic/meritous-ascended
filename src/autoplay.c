//
//   autoplay.c
//
//   This file is part of Meritous Ascended (GPL v3 or later, see gpl.txt).
//
//   The autoplay bot. It drives the same keys the player does, once per
//   frame, and only knows what a player could know: the rooms it has
//   visited, the doors out of them, what is on screen, and the compass.
//
//   Three layers:
//    * strategy (every ~20 frames): scores every objective it knows about -
//      unexplored doors, monster rooms, chests, affordable upgrades,
//      crystals, the crystal device, the next quest step - by the goal and
//      the tactics, divided by how far away it is (room graph Dijkstra),
//      and picks one. Long trips use the checkpoint teleporters.
//    * navigation: the first door on the route, a tile BFS inside the room
//      to reach it, straight lines where nothing is in the way.
//    * tactics (every frame): simulates the 9 possible moves half a second
//      ahead against every bullet and beam, and takes the safest one that
//      still makes progress; keeps the psi circuit charged and releases it
//      when it will kill, or to clear bullets when a hit can't be dodged.
//

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <SDL.h>

#include "levelblit.h"
#include "mapgen.h"
#include "demon.h"
#include "boss.h"
#include "rando.h"
#include "gfx.h"
#include "autoplay.h"
#include "touch.h"

/* ---- the game's state (levelblit.c, boss.c) ---- */
extern int key_held[];
extern int game_paused, map_enabled, voluntary_exit;
extern int circuit_release, circuit_fillrate, circuit_recoverrate;
extern int explored, player_walk_speed, opening_door_i, scroll_home;
extern int show_ending, training, player_lives;
extern int boss_x, boss_y, boss_new_life, boss_hp;
extern int percent_required[4];
int UpgradePrice(int t);
void TeleportPlayerToRoom(int c_room);

const char *ap_goal_names[AP_GOAL_COUNT] = {
	"Finish the game", "Explore every room", "Buy every upgrade", "Defeat every enemy", "Find every artifact"
};
const char *ap_goal_help[AP_GOAL_COUNT] = {
	"Artifacts, bosses, the seal, home",
	"Visit all 3000 rooms",
	"Max shield, charge and refill",
	"Clear every monster in the Dome",
	"Clear the artifact rooms, open chests"
};
const char *ap_style_names[AP_STYLE_COUNT] = { "Aggressive", "Balanced", "Exploratory" };
const char *ap_style_help[AP_STYLE_COUNT][2] = {
	{ "Seek and destroy: hunts monsters,", "upgrades the circuit first" },
	{ "Explores, upgrades and fights evenly,", "keeps itself upgraded" },
	{ "Rushes through rooms to treasures", "and the goal, fights only if needed" },
};

/* how much each style cares about each kind of objective */
typedef struct {
	float explore, kill, chest, upgrade, gems, device, quest, artroom;
	float scale;            /* pixels of travel that halve a value          */
	float room_enemy_cost;  /* extra route cost per monster in a room       */
	float upw[3];           /* upgrade weights: shield, charge, refill      */
	float ready;            /* how strong it wants to be before a boss      */
} Style;

static const Style styles[AP_STYLE_COUNT] = {
	/* aggressive  */ { 3, 9, 4, 8, 3, 6, 10, 9, 2400, 0,  { 0.8f, 1.25f, 1.0f }, 0.75f },
	/* balanced    */ { 6, 6, 6, 9, 4, 6, 10, 6, 1800, 20, { 1.0f, 1.0f, 1.0f },  1.0f },
	/* exploratory */ { 10, 1.5f, 8, 6, 1.5f, 4, 12, 4, 1300, 60, { 1.3f, 0.85f, 0.9f }, 0.85f },
};

/* ------------------------------------------------------------------ */
/* state                                                                */
/* ------------------------------------------------------------------ */

static int ap_on = 0;
static unsigned int frame = 0;
static char intent[96] = "";
static char toast_goal[96] = "";

#define MAXSPEC 14
typedef struct { short x, y; unsigned char t; } Spec;
static Spec spec[3000][MAXSPEC];
static unsigned char nspec[3000];
static unsigned char scanned[3000];
static signed char scanned_type[3000];   /* room type when scanned (chests appear on clearing) */

/* chosen target: a room and a point in it */
static int tgt_room = -1, tgt_x = 0, tgt_y = 0, tgt_kind = 0;
static float tgt_util = 0;
static int tele_dest = -1;          /* teleport there from the next checkpoint */
static int last_plan = -1000;
static unsigned int replan_at = 0;    /* replan at this frame (0: no)    */

/* stuck detection */
static int last_px = -1, last_py = -1, still = 0, wander = 0, wander_dir = 0;
#define MAXBLOCK 16
static struct { int room; struct RoomConnection *c; unsigned int until; } blocked[MAXBLOCK];

/* targets that led nowhere are left alone for a while */
#define MAXBAD 32
static struct { int room, kind, x, y; unsigned int until; } bad[MAXBAD];
static float tgt_best = 1e18f;           /* closest it has been to the target */
static unsigned int tgt_better = 0;      /* when that last improved          */

static int IsBad(int room, int kind, int x, int y)
{
	int i;
	for (i = 0; i < MAXBAD; i++)
		if (bad[i].until > frame && bad[i].room == room && bad[i].kind == kind &&
		    abs(bad[i].x - x) < 32 && abs(bad[i].y - y) < 32) return 1;
	return 0;
}

static void MarkBad(int room, int kind, int x, int y)
{
	int i, oldest = 0;
	for (i = 0; i < MAXBAD; i++) if (bad[i].until < bad[oldest].until) oldest = i;
	bad[oldest].room = room; bad[oldest].kind = kind; bad[oldest].x = x; bad[oldest].y = y;
	bad[oldest].until = frame + 30 * 120;
}

/* resting outside a room of monsters while the circuit recovers */
static int rest_from = -1;
static unsigned int rest_start = 0;
static int rest_x = -1, rest_y = -1;

/* when the crystal device was last used */
static unsigned int dev_time = 0;

/* last upgrade bought (boss readiness patience) */
static unsigned int last_progress = 0;
static int last_levels = -1;

enum { K_NONE, K_EXPLORE, K_KILL, K_CHEST, K_UPGRADE, K_GEMS, K_DEVICE, K_PEDESTAL, K_BOSS, K_POWER, K_HOME, K_ARTROOM, K_CHECKPOINT };

static const char *kind_text[] = {
	"Idle", "Exploring", "Hunting monsters", "Opening a chest", "Buying an upgrade",
	"Collecting crystals", "Using the crystal device", "Taking the artifact", "Going to fight",
	"Taking the cursed seal", "Returning home", "Raiding an artifact room", "Teleporting"
};

void Autoplay_Reset()
{
	memset(nspec, 0, sizeof(nspec));
	memset(scanned, 0, sizeof(scanned));
	memset(blocked, 0, sizeof(blocked));
	memset(bad, 0, sizeof(bad));
	tgt_room = -1;
	tele_dest = -1;
	last_plan = -1000;
	still = wander = 0;
	last_levels = -1;
	last_progress = frame;
	toast_goal[0] = 0;
	dev_time = 0;
	rest_from = -1;
}

int Autoplay_On() { return ap_on; }

void Autoplay_Set(int on)
{
	ap_on = on ? 1 : 0;
	gfx_cfg.autoplay = ap_on;
	Autoplay_Reset();
	if (!ap_on) {
		int i;
		for (i = 0; i < 5; i++) key_held[i] = 0;
	}
}

/* ------------------------------------------------------------------ */
/* knowledge                                                            */
/* ------------------------------------------------------------------ */

static int Cx(int r) { return rooms[r].x * 32 + rooms[r].w * 16; }
static int Cy(int r) { return rooms[r].y * 32 + rooms[r].h * 16; }
static float Dist(float x0, float y0, float x1, float y1) { return sqrtf((x1 - x0) * (x1 - x0) + (y1 - y0) * (y1 - y0)); }

static void ScanRoom(int r)
{
	int x, y, n = 0;
	for (y = rooms[r].y; y < rooms[r].y + rooms[r].h; y++) {
		for (x = rooms[r].x; x < rooms[r].x + rooms[r].w; x++) {
			unsigned char t = Get(x, y);
			if (GetRoom(x, y) != r) continue;
			if (t == 25 || t == 26 || (t >= 28 && t <= 30) || t == 32 || t == 42) {
				if (n < MAXSPEC) { spec[r][n].x = x; spec[r][n].y = y; spec[r][n].t = t; n++; }
			}
		}
	}
	nspec[r] = n;
	scanned[r] = 1;
	scanned_type[r] = rooms[r].room_type;
}

static int Level(int t) { return t == 0 ? player_shield : (t == 1 ? circuit_fillrate : circuit_recoverrate); }

/* the upgrade at a station of type t is worth buying now */
static int WantUpgrade(int t)
{
	const Style *st = &styles[gfx_cfg.ap_style];
	float mine, best = 1e9f;
	int k;
	if (randomizer) return UpgradePrice(t) <= player_gems;
	if (Level(t) >= 24) return 0;
	if (UpgradePrice(t) > player_gems) return 0;
	/* keep the levels in the style's proportions (within 2 levels) */
	mine = Level(t) / st->upw[t];
	for (k = 0; k < 3; k++) if (Level(k) < 24 && Level(k) / st->upw[k] < best) best = Level(k) / st->upw[k];
	return mine <= best + 2.0f;
}

static int Upgraded()
{
	return player_shield >= 24 && circuit_fillrate >= 24 && circuit_recoverrate >= 24;
}

/* strong enough for boss b (3 = the final one)? */
static int BossReady(int b)
{
	static const int sh[4] = { 4, 7, 10, 12 }, fr[4] = { 8, 12, 16, 20 };
	float k = styles[gfx_cfg.ap_style].ready;
	if (training) k *= 0.6f;
	if (player_shield >= sh[b] * k && circuit_fillrate + circuit_recoverrate >= fr[b] * k) return 1;
	/* not getting any stronger for 3 minutes: go anyway */
	return frame - last_progress > 30 * 180;
}

static int KillsNeeded()
{
	int n = current_boss + artifacts[8] + artifacts[9] + artifacts[10];
	if (randomizer) {
		n = Rando_PedestalsTaken();
		if (n < current_boss) n = current_boss;
	}
	if (n > 3) n = 3;
	return total_enemies * percent_required[n] / 100 - killed_enemies;
}

/* The next step of the story: a room and what to do there. *blocked is set
   if it can't be done yet (more monsters to slay, or not strong enough). */
static int QuestStep(int *kind, int *blocked_kills, int *blocked_weak)
{
	int i;
	*blocked_kills = *blocked_weak = 0;
	if (artifacts[11]) { *kind = K_HOME; if (!BossReady(3)) *blocked_weak = 1; return 0; }
	if (current_boss >= 3) {
		*kind = K_POWER;
		if (!CanGetArtifact()) *blocked_kills = 1;
		return place_of_power;
	}
	/* a key in hand: its boss (nearest first is decided by the planner) */
	for (i = 0; i < 3; i++) {
		if (rooms[i * 1000 + 999].room_type == 2 && artifacts[8 + i]) {
			*kind = K_BOSS;
			if (!BossReady(current_boss)) *blocked_weak = 1;
			return i * 1000 + 999;
		}
	}
	for (i = 0; i < 3; i++) {
		if (rooms[i * 1000 + 499].room_type == 5) {
			*kind = K_PEDESTAL;
			if (!CanGetArtifact()) *blocked_kills = 1;
			return i * 1000 + 499;
		}
	}
	*kind = K_NONE;
	return -1;
}

static int GoalDone()
{
	int i;
	switch (gfx_cfg.ap_goal) {
		case AP_GOAL_EXPLORE: return explored >= 3000;
		case AP_GOAL_UPGRADES: return Upgraded();
		case AP_GOAL_ENEMIES: return killed_enemies >= total_enemies;
		case AP_GOAL_ARTIFACTS:
			for (i = 0; i < 8; i++) if (!artifacts[i]) return 0;
			for (i = 0; i < 3000; i++) if (rooms[i].room_type == 3) return 0;
			return 1;
		default: return 0;
	}
}

/* ------------------------------------------------------------------ */
/* the room graph                                                       */
/* ------------------------------------------------------------------ */

static float rdist[3000];
static struct RoomConnection *rvia[3000];   /* door taken into this room  */
static short rprev[3000];

static int EdgeBlocked(int r, struct RoomConnection *c)
{
	int i;
	for (i = 0; i < MAXBLOCK; i++)
		if (blocked[i].c == c && blocked[i].room == r && blocked[i].until > frame) return 1;
	return 0;
}

static void Block(int r, struct RoomConnection *c)
{
	int i, oldest = 0;
	for (i = 0; i < MAXBLOCK; i++) if (blocked[i].until < blocked[oldest].until) oldest = i;
	blocked[oldest].room = r;
	blocked[oldest].c = c;
	blocked[oldest].until = frame + 30 * 20;
}

/* may the route go through door c of room r into c->c? (target: the room
   the bot is heading for, which may be a boss / artifact room) */
static int Passable(int r, struct RoomConnection *c, int target)
{
	unsigned char t = Get(c->x, c->y);
	int n = c->c;
	if (n < 0 || n >= 3000) return 0;
	if (t >= 21 && t <= 24) return 0;                   /* locked in a fight */
	if (t >= 38 && t <= 41 && !artifacts[8 + rooms[n].room_param]) return 0;
	if (EdgeBlocked(r, c)) return 0;
	if (rooms[n].room_type == 2 && n != target) return 0;   /* boss rooms lock you in */
	/* so do artifact rooms: one is only ever a destination */
	if (rooms[n].room_type == 3 && n != target && rooms[n].visited) return 0;
	if (artifacts[11] && !rooms[n].visited) return 0;       /* sealed off by the curse */
	return 1;
}

/* heap for Dijkstra */
static int heap[3000 * 4], hn;
static void HPush(int r)
{
	int i = hn++;
	heap[i] = r;
	while (i > 0) {
		int p = (i - 1) / 2;
		if (rdist[heap[p]] <= rdist[heap[i]]) break;
		{ int s = heap[p]; heap[p] = heap[i]; heap[i] = s; }
		i = p;
	}
}
static int HPop()
{
	int top = heap[0], i = 0;
	heap[0] = heap[--hn];
	for (;;) {
		int l = i * 2 + 1, rr = l + 1, m = i;
		if (l < hn && rdist[heap[l]] < rdist[heap[m]]) m = l;
		if (rr < hn && rdist[heap[rr]] < rdist[heap[m]]) m = rr;
		if (m == i) break;
		{ int s = heap[m]; heap[m] = heap[i]; heap[i] = s; }
		i = m;
	}
	return top;
}

/* Route costs from (sx, sy) in room s over the rooms a player knows:
   visited rooms, and the unvisited rooms right behind their doors. */
static void Dijkstra(int s, float sx, float sy, int target, float *out, struct RoomConnection **via, short *prev)
{
	int i;
	static unsigned char done[3000];
	const Style *st = &styles[gfx_cfg.ap_style];
	for (i = 0; i < 3000; i++) { out[i] = 1e18f; if (via) via[i] = NULL; if (prev) prev[i] = -1; done[i] = 0; }
	hn = 0;
	out[s] = 0;
	HPush(s);
	while (hn > 0) {
		int r = HPop();
		struct RoomConnection *c;
		float ax, ay;
		if (done[r]) continue;
		done[r] = 1;
		if (!rooms[r].visited && r != s) continue;      /* frontier: no further */
		ax = r == s ? sx : Cx(r);
		ay = r == s ? sy : Cy(r);
		for (c = rooms[r].con; c != NULL; c = c->n) {
			int n = c->c;
			float fx, fy, nx, ny, cost;
			if (!Passable(r, c, target) || done[n]) continue;
			fx = (c->x + (c->x - c->x2)) * 32 + 16;
			fy = (c->y + (c->y - c->y2)) * 32 + 16;
			nx = (c->x2 + (c->x2 - c->x)) * 32 + 16;
			ny = (c->y2 + (c->y2 - c->y)) * 32 + 16;
			cost = out[r] + Dist(ax, ay, fx, fy) + 64 + Dist(nx, ny, Cx(n), Cy(n));
			cost += rooms[n].enemies * st->room_enemy_cost;
			if (cost < out[n]) {
				out[n] = cost;
				if (via) via[n] = c;
				if (prev) prev[n] = r;
				if (hn < 3000 * 4) HPush(n);
			}
		}
	}
}

/* the door to take out of the current room toward room t */
static struct RoomConnection *FirstHop(int t)
{
	int r = t, guard = 0;
	if (t < 0 || rdist[t] >= 1e17f || t == player_room) return NULL;
	while (rprev[r] != player_room && rprev[r] >= 0 && guard++ < 3000) r = rprev[r];
	if (rprev[r] != player_room) return NULL;
	return rvia[r];
}

/* ------------------------------------------------------------------ */
/* strategy                                                             */
/* ------------------------------------------------------------------ */

static float depth_ok = 20;
static int art_room = -1;

static void Consider(float value, int room, int x, int y, int kind, float cost, float scale,
                     float *best, int *br, int *bx, int *by, int *bk)
{
	float u;
	if (value <= 0 || cost >= 1e17f) return;
	/* too deep for its strength: worth much less (the story still calls) */
	if (kind == K_EXPLORE || kind == K_KILL || kind == K_ARTROOM || kind == K_CHEST) {
		float over = rooms[room].s_dist - depth_ok;
		if (over > -6) value *= 1.0f / (1.0f + expf((over - 2) / 2.5f)) + 0.02f;
	}
	if (IsBad(room, kind, x, y)) return;
	u = value / (1.0f + cost / scale);
	/* stick with the current plan unless something is clearly better */
	if (room == tgt_room && kind == tgt_kind) u *= 1.15f;
	if (getenv("MERITOUS_AP_PLANDBG") && u > *best * 0.7f)
		printf("   cand f=%u kind=%d room=%d v=%.2f cost=%.0f u=%.2f%s\n", frame, kind, room, value, cost, u, u > *best ? " *" : "");
	if (u > *best) { *best = u; *br = room; *bx = x; *by = y; *bk = kind; }
}

static void Plan()
{
	const Style *st = &styles[gfx_cfg.ap_style];
	int goal = gfx_cfg.ap_goal;
	float m_explore = 1, m_kill = 1, m_chest = 1, m_up = 1, m_gems = 1, m_quest = 1, m_art = 1;
	float best = 0;
	int br = -1, bx = 0, by = 0, bk = K_NONE;
	int qkind, qroom, qkills, qweak, r, i;
	float px = player_x + 8, py = player_y + 12;
	int gems_here = AP_GemCount(player_room);

	switch (goal) {
		case AP_GOAL_EXPLORE: m_explore = 4; m_quest = 0.3f; break;
		case AP_GOAL_UPGRADES: m_up = 3; m_gems = 3; m_kill = 1.6f; m_quest = 0.3f; break;
		case AP_GOAL_ENEMIES: m_kill = 4; m_explore = 1.6f; m_quest = 0.3f; break;
		case AP_GOAL_ARTIFACTS: m_chest = 3; m_art = 4; m_explore = 1.5f; m_quest = 0.4f; break;
		default: break;
	}

	qroom = QuestStep(&qkind, &qkills, &qweak);
	/* whatever the goal, staying upgraded keeps it alive: upgrades (and the
	   crystals that pay for them) never fall far behind the main drive */
	{
		float vmax = fmaxf(st->explore * m_explore, fmaxf(st->kill * m_kill, st->chest * m_chest));
		m_up = fmaxf(m_up, 0.75f * vmax / st->upgrade);
		m_gems = fmaxf(m_gems, 0.3f * vmax / st->gems);
	}
	/* how deep it dares to go: monsters get tougher with the distance
	   from the start (s_dist), the bot with its upgrades and artifacts */
	{
		float s = player_shield + circuit_fillrate + circuit_recoverrate, a = 0;
		for (i = 0; i < 8; i++) a += artifacts[i];
		depth_ok = (2 + s * 0.8f + a * 1.5f) * (gfx_cfg.ap_style == AP_AGGRESSIVE ? 1.15f : (gfx_cfg.ap_style == AP_EXPLORATORY ? 1.1f : 1.0f));
		if (gfx_cfg.ap_goal == AP_GOAL_EXPLORE) depth_ok += 2;
	}
	if (qkills) m_kill *= 3;            /* the artifact wants more monsters slain */
	if (qweak) { m_up *= 2; m_gems *= 2; m_kill *= 1.5f; }

	Dijkstra(player_room, px, py, qroom, rdist, rvia, rprev);

	if (getenv("MERITOUS_AP_ARTDBG") && frame % 5000 < 20) {
		int r2;
		for (r2 = 0; r2 < 3000; r2++) {
			struct RoomConnection *c;
			if (rooms[r2].room_type != 3) continue;
			printf("ART f=%u room=%d sd=%d vis=%d cost=%.0f nb:", frame, r2, rooms[r2].s_dist, rooms[r2].visited, rdist[r2]);
			for (c = rooms[r2].con; c; c = c->n) printf(" %d(v%d,%.0f,pass%d)", c->c, rooms[c->c].visited, rdist[c->c], 0);
			printf("\n");
		}
	}
	/* the compass also points at the nearest artifact room still locked */
	{
		int ar = -1;
		float ad = 1e18f;
		for (r = 0; r < 3000; r++) {
			float d;
			if (rooms[r].room_type != 3 || rooms[r].visited) continue;
			d = Dist(px, py, Cx(r), Cy(r));
			if (d < ad) { ad = d; ar = r; }
		}
		art_room = ar;
	}

	for (r = 0; r < 3000; r++) {
		float c = rdist[r];
		if (c >= 1e17f) continue;
		if (!rooms[r].visited) {
			/* behind a known door */
			float v = st->explore * m_explore;
			if (qroom >= 0 && !rooms[qroom].visited) {
				/* the compass shows where the quest is */
				float d = Dist(Cx(r), Cy(r), Cx(qroom), Cy(qroom));
				v += st->quest * m_quest * 0.7f * fmaxf(0, 1 - d / 5000.0f);
			}
			if (rooms[r].room_type == 3) v += st->artroom * m_art;
			if (rooms[r].room_type == 3 && getenv("MERITOUS_AP_ARTDBG") && frame % 2000 < 20)
				printf("ART f=%u room=%d sd=%d depth_ok=%.1f cost=%.0f v=%.2f best=%.2f\n", frame, r, rooms[r].s_dist, depth_ok, c, v, best);
			else if (art_room >= 0) {
				float d = Dist(Cx(r), Cy(r), Cx(art_room), Cy(art_room));
				v += st->artroom * m_art * 0.4f * fmaxf(0, 1 - d / 4000.0f) *
				     (rooms[art_room].s_dist <= depth_ok + 2 ? 1.0f : 0.2f);
			}
			Consider(v, r, Cx(r), Cy(r), rooms[r].room_type == 3 ? K_ARTROOM : K_EXPLORE, c, st->scale, &best, &br, &bx, &by, &bk);
			continue;
		}
		if (!scanned[r] || scanned_type[r] != rooms[r].room_type || r == player_room) ScanRoom(r);
		if (rooms[r].enemies > 0 && rooms[r].room_type != 2 && r != 0) {
			float v = st->kill * m_kill * fminf(rooms[r].enemies, 10) / 4.0f;
			Consider(v, r, Cx(r), Cy(r), K_KILL, c, st->scale, &best, &br, &bx, &by, &bk);
		}
		for (i = 0; i < nspec[r]; i++) {
			Spec *s = &spec[r][i];
			int sx = s->x * 32 + 16, sy = s->y * 32 + 16;
			float cc = r == player_room ? Dist(px, py, sx, sy) : c;
			if (s->t == 26) Consider(st->chest * m_chest, r, sx, sy, K_CHEST, cc, st->scale, &best, &br, &bx, &by, &bk);
			if (s->t >= 28 && s->t <= 30 && WantUpgrade(s->t - 28)) {
				/* crystals do nothing in the pocket (and are lost on death) */
				float rich = fminf((float)player_gems / (UpgradePrice(s->t - 28) + 1), 4);
				Consider(st->upgrade * m_up * (1.0f + rich), r, sx, sy, K_UPGRADE, cc, st->scale, &best, &br, &bx, &by, &bk);
			}
			if (s->t == 32 && (dev_time == 0 || frame - dev_time > 30 * 45)) {
				/* crystals it would bring here (not those already here) */
				int away = total_gems - AP_GemCount(r);
				if (away >= 30)
					Consider(st->device * m_gems * fminf(1 + away / 40.0f, 4), r, sx, sy, K_DEVICE, cc, st->scale, &best, &br, &bx, &by, &bk);
			}
		}
		if (r != player_room) {
			int g = AP_GemCount(r);
			if (g > 0) Consider(st->gems * m_gems * fminf(g, 15) / 10.0f, r, Cx(r), Cy(r), K_GEMS, c, st->scale, &best, &br, &bx, &by, &bk);
		}
	}
	/* crystals in this room: the nearest one */
	if (gems_here > 0) {
		static int xy[512];
		int n = AP_GetGems(xy, 256, player_room), k, nb = -1;
		float nd = 1e9f;
		for (k = 0; k < n; k++) {
			float d = Dist(px, py, xy[k * 2], xy[k * 2 + 1]);
			if (d < nd) { nd = d; nb = k; }
		}
		/* valued like a room of crystals elsewhere (no ping-pong), a bit more
		   since they are right here */
		if (nb >= 0) Consider(st->gems * m_gems * fminf(n, 15) / 10.0f * 1.3f, player_room, xy[nb * 2], xy[nb * 2 + 1], K_GEMS, nd, st->scale, &best, &br, &bx, &by, &bk);
	}
	/* the quest */
	if (qroom >= 0 && !qkills && !qweak && rdist[qroom] < 1e17f) {
		int qx = Cx(qroom), qy = Cy(qroom);
		if (qkind == K_PEDESTAL) {
			if (!scanned[qroom]) ScanRoom(qroom);
			for (i = 0; i < nspec[qroom]; i++) if (spec[qroom][i].t == 42) { qx = spec[qroom][i].x * 32 + 16; qy = spec[qroom][i].y * 32 + 16; }
		}
		if (qkind == K_HOME) { qx = Cx(0); qy = Cy(0); }
		Consider(st->quest * m_quest * 3, qroom, qx, qy, qkind, qroom == player_room ? Dist(px, py, qx, qy) : rdist[qroom], st->scale, &best, &br, &bx, &by, &bk);
	}

	if (getenv("MERITOUS_AP_PLANDBG")) printf("   plan f=%u br=%d bk=%d %d,%d old=%d %d %d,%d best=%.0f better=%u\n", frame, br, bk, bx, by, tgt_room, tgt_kind, tgt_x, tgt_y, tgt_best, tgt_better);
	if (br != tgt_room || bk != tgt_kind || abs(bx - tgt_x) > 32 || abs(by - tgt_y) > 32) {
		tgt_best = 1e18f;
		tgt_better = frame;
	}
	tgt_room = br; tgt_x = bx; tgt_y = by; tgt_kind = bk; tgt_util = best;
	if (br >= 0) {
		float d = br == player_room ? Dist(px, py, bx, by) : rdist[br] + 2000;
		if (d < tgt_best - 48) { tgt_best = d; tgt_better = frame; }
		else if (frame - tgt_better > 30 * 20 && boss_fight_mode == 0) {
			/* no closer in 20 seconds: give it up for now */
			MarkBad(br, bk, bx, by);
			tgt_best = 1e18f;
			tgt_better = frame;
			last_plan = -1000;
		}
	}

	/* far away: is a checkpoint teleport quicker? */
	tele_dest = -1;
	if (br >= 0 && br != player_room && rdist[br] > 2500 && !artifacts[11]) {
		static float back[3000];
		int near = -1, far = -1;
		Dijkstra(br, Cx(br), Cy(br), br, back, NULL, NULL);
		for (r = 0; r < 3000; r++) {
			if (!rooms[r].checkpoint || !rooms[r].visited) continue;
			if (rdist[r] < 1e17f && (near < 0 || rdist[r] < rdist[near])) near = r;
			if (back[r] < 1e17f && (far < 0 || back[r] < back[far])) far = r;
		}
		if (near >= 0 && far >= 0 && near != far && rdist[near] + back[far] + 400 < rdist[br]) {
			int cx = -1, cy = -1;
			if (!scanned[near]) ScanRoom(near);
			for (i = 0; i < nspec[near]; i++) if (spec[near][i].t == 25) { cx = spec[near][i].x * 32 + 16; cy = spec[near][i].y * 32 + 16; }
			if (cx >= 0 && !IsBad(near, K_CHECKPOINT, cx, cy)) {
				tele_dest = far;
				tgt_room = near;
				tgt_x = cx; tgt_y = cy;
				tgt_kind = K_CHECKPOINT;
			}
		}
	}
	if (tgt_kind == K_BOSS) snprintf(intent, sizeof(intent), "Going to fight %s", boss_names[current_boss]);
	else if (qkills && tgt_kind == K_KILL) snprintf(intent, sizeof(intent), "Hunting (%d more to unseal the artifact)", KillsNeeded());
	else if (qweak && (tgt_kind == K_KILL || tgt_kind == K_GEMS || tgt_kind == K_UPGRADE)) snprintf(intent, sizeof(intent), "%s (getting stronger first)", kind_text[tgt_kind]);
	else snprintf(intent, sizeof(intent), "%s", kind_text[tgt_kind]);
	last_plan = frame;
}

/* ------------------------------------------------------------------ */
/* movement                                                             */
/* ------------------------------------------------------------------ */

/* the player's 16x24 box at top-left (x, y) fits */
static int Fits(int x, int y)
{
	if (IsSolid(Get(x / 32, y / 32))) return 0;
	if (IsSolid(Get((x + 15) / 32, y / 32))) return 0;
	if (IsSolid(Get(x / 32, (y + 23) / 32))) return 0;
	if (IsSolid(Get((x + 15) / 32, (y + 23) / 32))) return 0;
	return 1;
}

static int LineClear(float x0, float y0, float x1, float y1)
{
	float d = Dist(x0, y0, x1, y1);
	int n = (int)(d / 6) + 1, i;
	for (i = 0; i <= n; i++) {
		float f = (float)i / n;
		if (!Fits((int)(x0 + (x1 - x0) * f), (int)(y0 + (y1 - y0) * f))) return 0;
	}
	return 1;
}

/* BFS over the current room's tiles */
#define RMAX 4096
static short bfs_d[RMAX], bfs_p[RMAX];
static int bfs_room = -1, bfs_x0, bfs_y0, bfs_w, bfs_h, bfs_sx, bfs_sy;

static void RoomBFS(int r, int sx, int sy)
{
	static int q[RMAX];
	int qh = 0, qt = 0, i;
	bfs_room = r;
	bfs_x0 = rooms[r].x; bfs_y0 = rooms[r].y; bfs_w = rooms[r].w; bfs_h = rooms[r].h;
	bfs_sx = sx; bfs_sy = sy;
	if (bfs_w * bfs_h > RMAX) { bfs_room = -1; return; }
	for (i = 0; i < bfs_w * bfs_h; i++) { bfs_d[i] = -1; bfs_p[i] = -1; }
	if (sx < bfs_x0 || sy < bfs_y0 || sx >= bfs_x0 + bfs_w || sy >= bfs_y0 + bfs_h) return;
	i = (sy - bfs_y0) * bfs_w + (sx - bfs_x0);
	bfs_d[i] = 0;
	q[qt++] = i;
	while (qh < qt) {
		int c = q[qh++], cx = c % bfs_w, cy = c / bfs_w, k;
		static const int dx[4] = { 1, -1, 0, 0 }, dy[4] = { 0, 0, 1, -1 };
		for (k = 0; k < 4; k++) {
			int nx = cx + dx[k], ny = cy + dy[k], ni;
			if (nx < 0 || ny < 0 || nx >= bfs_w || ny >= bfs_h) continue;
			ni = ny * bfs_w + nx;
			if (bfs_d[ni] >= 0) continue;
			if (IsSolid(Get(bfs_x0 + nx, bfs_y0 + ny))) continue;
			bfs_d[ni] = bfs_d[c] + 1;
			bfs_p[ni] = c;
			q[qt++] = ni;
		}
	}
}

/* where to steer (a pixel point for the box's top-left) to reach tile
   (tx, ty) in the current room; 0 if unreachable */
static int SteerTo(int tx, int ty, int *ox, int *oy)
{
	int gx = tx * 32 + 8, gy = ty * 32 + 4, i, first;
	if (LineClear(player_x, player_y, gx, gy)) { *ox = gx; *oy = gy; return 1; }
	if (bfs_room < 0) return 0;
	if (tx < bfs_x0 || ty < bfs_y0 || tx >= bfs_x0 + bfs_w || ty >= bfs_y0 + bfs_h) return 0;
	i = (ty - bfs_y0) * bfs_w + (tx - bfs_x0);
	if (bfs_d[i] < 0) return 0;
	/* walk back to the step after the start; take the furthest tile on the
	   path that can be reached in a straight line */
	first = i;
	{
		static int path[RMAX];
		int n = 0, k;
		while (i >= 0 && bfs_d[i] > 0 && n < RMAX) { path[n++] = i; i = bfs_p[i]; }
		first = n > 0 ? path[n - 1] : first;
		for (k = 0; k < n; k++) {
			int px = bfs_x0 + path[k] % bfs_w, py = bfs_y0 + path[k] / bfs_w;
			if (LineClear(player_x, player_y, px * 32 + 8, py * 32 + 4)) { first = path[k]; break; }
		}
	}
	*ox = (bfs_x0 + first % bfs_w) * 32 + 8;
	*oy = (bfs_y0 + first / bfs_w) * 32 + 4;
	return 1;
}

/* ------------------------------------------------------------------ */
/* danger                                                               */
/* ------------------------------------------------------------------ */

#define MAXB 1200
static APBullet bl[MAXB];
static int nbl;
static float dbg_danger = 0;

static float SegDist(float px, float py, float ax, float ay, float bx, float by)
{
	float vx = bx - ax, vy = by - ay, l2 = vx * vx + vy * vy, t;
	if (l2 < 1e-3f) return Dist(px, py, ax, ay);
	t = ((px - ax) * vx + (py - ay) * vy) / l2;
	t = t < 0 ? 0 : (t > 1 ? 1 : t);
	return Dist(px, py, ax + vx * t, ay + vy * t);
}

/* the beam's direction k frames from now, following the game's rules */
static float BeamDir(APBullet *b, int k, float *pxk, float *pyk)
{
	float d = b->dir;
	int j;
	for (j = 1; j <= k; j++) {
		if (b->turn > 10) {
			float pd = atan2f(pyk[j] - b->y, pxk[j] - b->x);
			if (d > pd) { d -= (d - pd) / (b->turn - 9); d -= (d - pd) / (b->turn - 9); }
			else d += (pd - d) / (b->turn - 9);
		} else d += b->turn;
	}
	return d;
}

/* distance from (px, py) to a beam from (x, y) along dir, up to a wall */
static float BeamDist(float px, float py, float x, float y, float dir)
{
	float cx = cosf(dir), cy = sinf(dir);
	float t = (px - x) * cx + (py - y) * cy, fx, fy, s;
	if (t < 0) return Dist(px, py, x, y);
	/* does the beam reach that far? */
	for (s = 0; s < t; s += 8) {
		if (IsSolid(Get((int)(x + cx * s) / 32, (int)(y + cy * s) / 32))) return 1e9f;
	}
	fx = x + cx * t; fy = y + cy * t;
	return Dist(px, py, fx, fy);
}

/* how bad moving in (mx, my) for the next ~half second would be */
#define HORIZON 14
static APEnemy *dz_en;
static int dz_ne;
static float Danger(int mx, int my, float *shield_hits)
{
	float spd = player_walk_speed * (artifacts[4] ? 1.4f : 1.0f);
	float hitr = 6 - 2 * artifacts[5];
	float pxk[HORIZON + 1], pyk[HORIZON + 1];
	float x = player_x, y = player_y, lethal = 0, sh = 0, near = 0;
	int k, i;
	for (k = 0; k <= HORIZON; k++) {
		pxk[k] = x + 8; pyk[k] = y + 12;
		if (Fits((int)(x + mx * spd), (int)y)) x += mx * spd;
		if (Fits((int)x, (int)(y + my * spd))) y += my * spd;
	}
	for (i = 0; i < nbl; i++) {
		APBullet *b = &bl[i];
		for (k = 1; k <= HORIZON; k++) {
			float w = k <= 6 ? 1.0f : 1.0f - (k - 6) * 0.06f, d;
			if (b->laser) {
				if (k < b->on_in || k > b->off_in) continue;
				d = BeamDist(pxk[k], pyk[k], b->x, b->y, BeamDir(b, k, pxk, pyk));
				if (shield_hp > 0 && d < 30) {
					/* a beam costs several layers; more than are left goes through */
					if (b->dmg > shield_hp) lethal += w * 1.5f;
					else sh += w * b->dmg;
					break;
				}
				if (d < hitr + 4) { lethal += w; break; }
				/* beams swing and track: keep well clear of one */
				if (d < 40) { float m = (40 - d) / 40; near += 2.0f * m * m * w; break; }
				continue;
			} else {
				d = Dist(pxk[k], pyk[k], b->x + b->vx * k, b->y + b->vy * k);
			}
			if (shield_hp > 0 && d < 32) { sh += w; break; }
			if (d < hitr + 6) { lethal += w; break; }
			/* keep a margin: the closer it passes, the worse */
			if (d < 44) { float m = (44 - d) / (44 - hitr - 6); near += 1.2f * m * m * w; break; }
		}
	}
	/* monsters fire from where they stand: a bullet born on top of the
	   player hits before anything can be done about it */
	for (i = 0; i < dz_ne; i++) {
		float pen = 0;
		int fi = dz_en[i].fire_in;
		for (k = 1; k <= 6; k++) {
			float d = Dist(pxk[k], pyk[k], dz_en[i].x, dz_en[i].y);
			if (d < 64) { float m = (64 - d) / 64; pen += m * m; }
			/* about to fire: a burst from point blank can't be dodged */
			if (k == fi + 1 && d < 90) pen += 3.0f * (90 - d) / 90;
		}
		near += (shield_hp > 0 ? 4.0f : 10.0f) * pen / 6;
	}
	*shield_hits = sh;
	if (shield_hp > 0 && sh >= shield_hp) lethal += (sh - shield_hp + 1);
	return lethal * 30 + sh * 1.5f + near;
}

/* ------------------------------------------------------------------ */
/* the frame                                                            */
/* ------------------------------------------------------------------ */

static float RangeFor(int p)
{
	float r;
	if (p <= 0) return 0;
	r = (sqrtf(p + 1) * 6 + (p / 2 < 50 ? p / 2 : 50)) * 1.66f;
	if (artifacts[3]) r += r / 2.4f;
	return r;
}

/* step out of the room through door c: where to steer */
static int ThroughDoor(struct RoomConnection *c, int ptx, int pty, int *wx, int *wy, int *push, int *pdx, int *pdy)
{
	int fx = c->x + (c->x - c->x2), fy = c->y + (c->y - c->y2);
	*pdx = c->x2 - c->x; *pdy = c->y2 - c->y;
	if (ptx == fx && pty == fy) {
		/* in front of the door: line up with it and walk in */
		*wx = fx * 32 + 8 + *pdx * 40;
		*wy = fy * 32 + 4 + *pdy * 40;
		if (*pdx == 0) *wx = fx * 32 + 8;
		if (*pdy == 0) *wy = fy * 32 + 4;
		*push = 1;
		return 1;
	}
	return SteerTo(fx, fy, wx, wy);
}


/* the room has its doors shut (artifact room or boss fight) */
static int LockedIn()
{
	struct RoomConnection *c;
	for (c = rooms[player_room].con; c != NULL; c = c->n) {
		unsigned char t = Get(c->x, c->y);
		if (t >= 21 && t <= 24) return 1;
	}
	return 0;
}

void Autoplay_Frame()
{
	static APEnemy en[512];
	int ne, i, k, release = 0;
	int want_x = 0, want_y = 0, have_want = 0, act = 0;
	float px = player_x + 8, py = player_y + 12;
	int ptx = (int)px / 32, pty = (int)py / 32;
	int must_fight, fight = 0;
	int charge = magic_circuit;
	float best_d;
	int bmx = 0, bmy = 0, door_push = 0, pdx = 0, pdy = 0;

	if (!ap_on) return;
	if (game_paused || map_enabled || voluntary_exit || tele_select) return;
	frame++;
	{
		/* test log: what happened when it got hit */
		static int was = 0, lastmove = 0;
		static char lastint[96];
		static float lastdanger = 0;
		if (player_dying && !was && getenv("MERITOUS_AP_LOG")) {
			int nb2 = AP_GetBullets(bl, MAXB), j, shown = 0;
			printf("HIT sd=%d f=%u room=%d hp=%d shield=%d/%d charge=%d move=%d danger=%.1f intent=%s boss=%d\n", rooms[player_room].s_dist, frame, player_room, player_hp,
				shield_hp, player_shield, magic_circuit, lastmove, lastdanger, lastint, boss_fight_mode);
			for (j = 0; j < nb2 && shown < 6; j++) {
				float d = Dist(px, py, bl[j].x, bl[j].y);
				if (bl[j].laser) { printf("   laser %.0f,%.0f-%.0f,%.0f on=%d off=%d segd=%.0f\n", bl[j].x, bl[j].y, bl[j].ex, bl[j].ey, bl[j].on_in, bl[j].off_in, SegDist(px, py, bl[j].x, bl[j].y, bl[j].ex, bl[j].ey)); shown++; }
				else if (d < 60) { printf("   bullet d=%.0f v=%.1f,%.1f\n", d, bl[j].vx, bl[j].vy); shown++; }
			}
		}
		was = player_dying;
		{
			static int lhp = -1, llives = -1;
			if (getenv("MERITOUS_AP_LOG") && (player_hp != lhp || player_lives != llives))
				printf("HP f=%u hp=%d lives=%d dying=%d\n", frame, player_hp, player_lives, player_dying);
			lhp = player_hp; llives = player_lives;
		}
		lastmove = (key_held[K_RT] - key_held[K_LT]) * 10 + key_held[K_DN] - key_held[K_UP];
		strcpy(lastint, intent);
		lastdanger = dbg_danger;
	}
	for (i = 0; i < 5; i++) key_held[i] = 0;
	key_held[K_SP] = 1;                 /* keep the circuit charged */

	/* dialogue boxes: read on */
	if (boss_dlg > 0) { if (frame % 12 == 0) enter_pressed = 1; return; }
	/* (while hurt it keeps dodging: the next hit lands the moment that ends) */
	if (FX_TeleportActive() || opening_door_i || scroll_home) return;

	/* goal reached: carry on with the story */
	if (frame % 60 == 0 && gfx_cfg.ap_goal != AP_GOAL_FINISH && GoalDone()) {
		snprintf(toast_goal, sizeof(toast_goal), "Goal reached: %s", ap_goal_names[gfx_cfg.ap_goal]);
		GFX_Toast("Autoplay: goal reached! Now finishing the game");
		gfx_cfg.ap_goal = AP_GOAL_FINISH;
		last_plan = -1000;
	}
	{
		int lv = player_shield + circuit_fillrate + circuit_recoverrate;
		if (lv != last_levels) { last_levels = lv; last_progress = frame; }
	}

	if (frame == 1 && getenv("MERITOUS_AP_ROOMS")) {
		int r2;
		for (r2 = 0; r2 < 3000; r2++)
			if (rooms[r2].room_type >= 2) {
				struct RoomConnection *c;
				printf("R %d type=%d param=%d sd=%d enemies=%d\n", r2, rooms[r2].room_type, rooms[r2].room_param, rooms[r2].s_dist, rooms[r2].enemies);
				for (c = rooms[r2].con; c; c = c->n)
					printf("   door %d,%d tile=%d -> room %d at %d,%d tile=%d\n", c->x, c->y, Get(c->x, c->y), c->c, c->x2, c->y2, Get(c->x2, c->y2));
			}
	}
	ne = AP_GetEnemies(en, 511, player_room);
	dz_en = en; dz_ne = ne;
	if (boss_fight_mode == 2) {
		/* keep clear of the boss itself (counted only for danger) */
		en[ne].x = boss_x; en[ne].y = boss_y; en[ne].str = 1 << 30; en[ne].fire_in = 99;
		dz_ne = ne + 1;
	}
	nbl = AP_GetBullets(bl, MAXB);
	/* only what's close matters */
	for (i = 0, k = 0; i < nbl; i++) {
		if (bl[i].laser || Dist(px, py, bl[i].x, bl[i].y) < 280) bl[k++] = bl[i];
	}
	nbl = k;

	RoomBFS(player_room, ptx, pty);
	if ((int)frame - last_plan >= 20 || tgt_room < 0 || (replan_at && frame >= replan_at)) { Plan(); replan_at = 0; }

	/* walked out of a fight to recover: wait by the door until ready */
	{
		static int last_room = -1;
		if (last_room >= 0 && player_room != last_room && frame - rest_start < 90 && rest_from < 0 && rooms[last_room].enemies > 0) {
			/* wait off to the side: beams come straight through a doorway */
			int dx = player_x - last_px, dy = player_y - last_py, a, best = -1;
			float bs = 1e9f;
			rest_from = last_room;
			rest_x = player_x; rest_y = player_y;
			for (a = 0; a < 2; a++) {
				int sx = player_x + (abs(dx) > abs(dy) ? (dx > 0 ? 40 : -40) : (a ? 80 : -80));
				int sy = player_y + (abs(dx) > abs(dy) ? (a ? 80 : -80) : (dy > 0 ? 40 : -40));
				float s;
				if (!Fits(sx, sy) || !LineClear(player_x, player_y, sx, sy) || GetRoom((sx + 8) / 32, (sy + 12) / 32) != player_room) continue;
				s = Dist(sx, sy, Cx(player_room), Cy(player_room));
				if (s < bs) { bs = s; best = a; rest_x = sx; rest_y = sy; }
			}
			(void)best;
		}
		last_room = player_room;
	}
	if (rest_from >= 0) {
		int ready = magic_circuit >= circuit_size * (gfx_cfg.ap_style == AP_AGGRESSIVE ? 0.5f : 0.65f) &&
		            shield_hp * 10 >= player_shield * 6;
		if (ready || frame - rest_start > 30 * 25 || rooms[rest_from].enemies == 0 || ne > 0) rest_from = -1;
		else {
			snprintf(intent, sizeof(intent), "Recovering before going back in");
			have_want = 1;
			want_x = rest_x; want_y = rest_y;   /* wait there (still dodges) */
		}
	}

	/* ---- boss fight ---- */
	if (have_want) {
		/* resting */
	} else if (boss_fight_mode == 2) {
		float bd = Dist(player_x, player_y, boss_x, boss_y);
		float rng = RangeFor(circuit_size);
		float dx = px - boss_x, dy = py - boss_y, dl = sqrtf(dx * dx + dy * dy) + 0.01f;
		float keep = charge >= circuit_size * 0.9f ? rng * 0.45f : rng * 0.9f;
		want_x = (int)(boss_x + dx / dl * keep) - 8;
		want_y = (int)(boss_y + dy / dl * keep) - 12;
		have_want = 1;
		if (!boss_new_life && charge >= circuit_size * 0.95f && bd < circuit_range * 0.75f) release = 1;
		snprintf(intent, sizeof(intent), "Fighting %s", boss_names[current_boss]);
	} else {
		/* ---- monsters ---- */
		int killable = 0, potential = 0, nearest = -1;
		float nd = 1e9f, rng_full = RangeFor(circuit_size);
		for (i = 0; i < ne; i++) {
			float d = Dist(player_x, player_y, en[i].x, en[i].y);
			if (en[i].str > circuit_size * (circuit_fillrate == 30 ? 1.25f : 1.0f)) continue;
			if (d < rng_full * 0.8f) potential++;
			if (charge > 0 && en[i].str <= charge && d < circuit_range * 0.8f) killable++;
			if (d < nd) { nd = d; nearest = i; }
		}
		{
			int qk, qw, qkind, qr;
			qr = QuestStep(&qkind, &qk, &qw);
			/* the artifact / seal is only given in a room without monsters */
			must_fight = LockedIn() || gfx_cfg.ap_goal == AP_GOAL_ENEMIES || qk || (qr == player_room && qr >= 0);
		}
		fight = nearest >= 0 && (must_fight || gfx_cfg.ap_style != AP_EXPLORATORY || nd < 120);
		if (killable > 0 && circuit_release == 0 &&
		    (killable >= potential || charge >= circuit_size * 0.95f || killable >= 3 ||
		     gfx_cfg.ap_style == AP_EXPLORATORY))
			release = 1;

		/* spent, or the shield is down: step out of the room until the
		   circuit is back (monsters only shoot at a player in their room) */
		/* when to step out: Aggressive only when hurt, the others also when
		   spent with a crowd still in the room */
		int spent = charge < -30 && (gfx_cfg.ap_style == AP_EXPLORATORY ? ne >= 2 : ne >= 4);
		int hurt = (player_shield > 0 && shield_hp * 3 < player_shield && charge < circuit_size / 2) ||
		           (player_shield == 0 && charge < 0) || (player_hp == 1 && charge < circuit_size * 0.7f);
		if (gfx_cfg.ap_style == AP_AGGRESSIVE) spent = 0;
		if (fight && !release && !LockedIn() && rest_from < 0 && (spent || hurt)) {
			struct RoomConnection *c, *bc = NULL;
			int bd = 1 << 30;
			for (c = rooms[player_room].con; c != NULL; c = c->n) {
				int n = c->c, fx, fy, d;
				if (!Passable(player_room, c, -1) || !rooms[n].visited || rooms[n].enemies > 0) continue;
				fx = c->x + (c->x - c->x2) - bfs_x0; fy = c->y + (c->y - c->y2) - bfs_y0;
				if (bfs_room != player_room || fx < 0 || fy < 0 || fx >= bfs_w || fy >= bfs_h) continue;
				d = bfs_d[fy * bfs_w + fx];
				if (d >= 0 && d < bd) { bd = d; bc = c; }
			}
			/* worth it if the door is near (each tile is ~6 frames) */
			if (bc && bd <= 12 + (gfx_cfg.ap_style == AP_EXPLORATORY) * 6 - (gfx_cfg.ap_style == AP_AGGRESSIVE) * 6) {
				if (ThroughDoor(bc, ptx, pty, &want_x, &want_y, &door_push, &pdx, &pdy)) {
					have_want = 1;
					fight = 0;
					snprintf(intent, sizeof(intent), "Stepping out to recover");
					rest_start = frame;
				}
			}
		}
		if (have_want) {
			/* going out */
		} else if (fight && nearest >= 0) {
			APEnemy *e = &en[nearest];
			int p = charge > e->str ? charge : e->str;
			float rng = RangeFor(p);
			float dx = px - e->x, dy = py - e->y, dl = sqrtf(dx * dx + dy * dy) + 0.01f;
			float keep = fmaxf(rng * (gfx_cfg.ap_style == AP_AGGRESSIVE ? 0.5f : 0.6f), 48);
			/* recovering: stand off until the circuit is back */
			if (charge < 0 || charge < e->str) keep = gfx_cfg.ap_style == AP_AGGRESSIVE ? 200 : 260;
			want_x = (int)(e->x + dx / dl * keep) - 8;
			want_y = (int)(e->y + dy / dl * keep) - 12;
			if (!Fits(want_x, want_y) || !LineClear(player_x, player_y, want_x, want_y)) {
				/* that's in a wall: the best open spot on the ring around it */
				float bs = -1e9f;
				int a;
				for (a = 0; a < 16; a++) {
					float ang = a * (float)M_PI / 8, s;
					int cx = (int)(e->x + cosf(ang) * keep) - 8, cy = (int)(e->y + sinf(ang) * keep) - 12, j;
					if (!Fits(cx, cy) || !LineClear(player_x, player_y, cx, cy)) continue;
					s = -Dist(player_x, player_y, cx, cy) * 0.5f;
					for (j = 0; j < ne; j++) s += fminf(Dist(cx + 8, cy + 12, en[j].x, en[j].y), 200) * (j == nearest ? 0 : 0.3f);
					if (s > bs) { bs = s; want_x = cx; want_y = cy; }
				}
				if (bs < -1e8f) { want_x = Cx(player_room) - 8; want_y = Cy(player_room) - 12; }
			}
			have_want = 1;
			snprintf(intent, sizeof(intent), "Fighting (%d here)", ne);
		}
	}

	/* ---- objectives ---- */
	/* picked that crystal up: on to the next one now */
	if (!have_want && tgt_kind == K_GEMS && tgt_room == player_room && Dist(px, py, tgt_x, tgt_y) < 14) Plan();
	if (!have_want && tgt_room >= 0) {
		if (tgt_room == player_room) {
			int tx = tgt_x / 32, ty = tgt_y / 32;
			if (tx == ptx && ty == pty) {
				unsigned char t = Get(tx, ty);
				/* arrived */
				if (t == 26 || t == 32 || (t >= 28 && t <= 30 && WantUpgrade(t - 28))) act = 1;
				if (t == 25 && tele_dest >= 0 && tgt_kind == K_CHECKPOINT) {
					TeleportPlayerToRoom(tele_dest);
					tele_dest = -1;
					last_plan = -1000;
					return;
				}
				if ((t == 26 || t == 32 || (t >= 28 && t <= 30)) && !replan_at) replan_at = frame + 4;   /* replan soon */
				if (t == 32 && act) dev_time = frame;
			}
			if (Dist(px, py, tgt_x, tgt_y) < 48) {
				/* the last step: right onto the point (crystals need < 20) */
				want_x = tgt_x - 8; want_y = tgt_y - 12; have_want = 1;
			} else if (SteerTo(tx, ty, &want_x, &want_y)) have_want = 1;
			else { MarkBad(tgt_room, tgt_kind, tgt_x, tgt_y); tgt_room = -1; last_plan = -1000; }
		} else {
			struct RoomConnection *c = FirstHop(tgt_room);
			if (c) {
				int fx = c->x + (c->x - c->x2), fy = c->y + (c->y - c->y2);
				pdx = c->x2 - c->x; pdy = c->y2 - c->y;
				if (ptx == fx && pty == fy) {
					/* in front of the door: line up with it and walk in */
					want_x = fx * 32 + 8 + pdx * 40;
					want_y = fy * 32 + 4 + pdy * 40;
					if (pdx == 0) want_x = fx * 32 + 8;
					if (pdy == 0) want_y = fy * 32 + 4;
					have_want = 1;
					door_push = 1;
				} else if (SteerTo(fx, fy, &want_x, &want_y)) {
					have_want = 1;
				} else {
					Block(player_room, c);
					last_plan = -1000;
				}
				/* stuck at this door for long: try another way */
				if (still > 50) { Block(player_room, c); last_plan = -1000; still = 0; }
			} else {
				tgt_room = -1;
			}
		}
	}

	/* ---- choose the move: safety first, then progress ---- */
	{
		static const int mx[9] = { 0, 1, -1, 0, 0, 1, 1, -1, -1 }, my[9] = { 0, 0, 0, 1, -1, 1, -1, 1, -1 };
		float spd = player_walk_speed * (artifacts[4] ? 1.4f : 1.0f);
		float best = 1e9f, d0 = have_want ? Dist(player_x, player_y, want_x, want_y) : 0;
		best_d = 1e9f;
		for (i = 0; i < 9; i++) {
			float sh, dg = Danger(mx[i], my[i], &sh), prog = 0, sc;
			if (have_want) {
				float nx = player_x, ny = player_y, d1;
				d1 = d0;
				for (k = 0; k < 3; k++) {
					if (Fits((int)(nx + mx[i] * spd), (int)ny)) nx += mx[i] * spd;
					if (Fits((int)nx, (int)(ny + my[i] * spd))) ny += my[i] * spd;
					/* the closest it gets (no penalty for overshooting) */
					d1 = fminf(d1, Dist(nx, ny, want_x, want_y));
				}
				prog = (d1 - d0) / (3 * spd);           /* -1.4 .. 1.4 */
				if (d0 < spd * 0.8f) prog = (mx[i] || my[i]) ? 0.6f : -0.2f;
				if (door_push && (mx[i] == pdx && my[i] == pdy) && !pdx != !pdy) prog -= 1.0f;
			} else if (mx[i] || my[i]) prog = 0.1f;
			if (wander > 0 && i == wander_dir) prog -= 1.5f;
			sc = dg * 2.0f + prog;
			if (sc < best) { best = sc; bmx = mx[i]; bmy = my[i]; best_d = dg; }
		}
	}
	if (bmx > 0) key_held[K_RT] = 1;
	if (bmx < 0) key_held[K_LT] = 1;
	if (bmy > 0) key_held[K_DN] = 1;
	if (bmy < 0) key_held[K_UP] = 1;

	dbg_danger = best_d;
	if (getenv("MERITOUS_AP_GEMDBG") && tgt_kind == K_GEMS && tgt_room == player_room && !bmx && !bmy) {
		static int xy[1024];
		int n = AP_GetGems(xy, 512, player_room), j;
		printf("G f=%u pc=%.0f,%.0f tgt=%d,%d n=%d:", frame, px, py, tgt_x, tgt_y, n);
		for (j = 0; j < n && j < 6; j++) printf(" %d,%d(%.0f)", xy[j*2], xy[j*2+1], Dist(px, py, xy[j*2], xy[j*2+1]));
		printf(" type=%d\n", rooms[player_room].room_type);
	}
	{
		/* test stats: frames spent per objective, standing, fighting */
		static unsigned int tk[16], tstill, tfight, tdodge, trest, tsk[16], tsfight;
		tk[tgt_kind & 15]++;
		if (rest_from >= 0) trest++;
		if (player_x == last_px && player_y == last_py) {
			tstill++;
			if (rest_from < 0 && !fight) tsk[tgt_kind & 15]++;
			if (fight) tsfight++;
		}
		if (fight || boss_fight_mode == 2) tfight++;
		if (best_d > 4) tdodge++;
		if (getenv("MERITOUS_AP_LOG") && frame % (atoi(getenv("MERITOUS_AP_LOG")) * 4) == 0) {
			int q;
			printf("STAT");
			for (q = 0; q < 13; q++) printf(" %s=%u", kind_text[q], tk[q]);
			printf(" | still=%u fight=%u dodge=%u rest=%u stillfight=%u stillby:", tstill, tfight, tdodge, trest, tsfight);
			for (q = 0; q < 13; q++) printf(" %u", tsk[q]);
			printf("\n");
		}
	}
	if (getenv("MERITOUS_AP_TRACE")) {
		float nd = 1e9f; int j;
		for (j = 0; j < nbl; j++) { float d = Dist(px, py, bl[j].x, bl[j].y); if (d < nd) nd = d; }
		if (!getenv("MERITOUS_AP_TRACE_FROM") || frame >= (unsigned)atoi(getenv("MERITOUS_AP_TRACE_FROM")))
		printf("T f=%u p=%d,%d nbl=%d nearest=%.0f danger=%.1f move=%d,%d sh=%d dying=%d want=%d,%d hw=%d rest=%d fight=%d push=%d still=%d wander=%d ne=%d mc=%d/%d rs=%u %s\n", frame, player_x, player_y, nbl, nd,
			best_d, bmx, bmy, shield_hp, player_dying, want_x, want_y, have_want, rest_from, fight, door_push, still, wander, ne, magic_circuit, circuit_size, rest_start, intent);
	}
	/* a hit can't be dodged: the release wipes the bullets out */
	if (best_d >= 25 && charge >= 20 && circuit_release == 0) release = 1;
	if (best_d > 4 && charge > 0) snprintf(intent, sizeof(intent), "Dodging");
	if (release && charge > 0) key_held[K_SP] = 0;
	if (act) enter_pressed = 1;

	/* idle while it should be busy: that target can't be reached */
	{
		static int idle = 0;
		if (have_want && !fight && rest_from < 0 && boss_fight_mode == 0 && player_x == last_px && player_y == last_py && !act) idle++;
		else idle = 0;
		if (idle > 60) {
			idle = 0;
			if (tgt_room >= 0) MarkBad(tgt_room, tgt_kind, tgt_x, tgt_y);
			tgt_room = -1; last_plan = -1000;
		}
	}
	/* stuck? wiggle, then pick another way */
	if (have_want && (bmx || bmy) && player_x == last_px && player_y == last_py) still++;
	else if (player_x != last_px || player_y != last_py) still = 0;
	last_px = player_x; last_py = player_y;
	if (wander > 0) wander--;
	if (still > 25 && wander == 0) { wander = 12; wander_dir = 1 + rand() % 8; }
	if (still > 120) {
		still = 0;
		if (tgt_room >= 0) MarkBad(tgt_room, tgt_kind, tgt_x, tgt_y);
		tgt_room = -1; last_plan = -1000;
	}

	if (getenv("MERITOUS_AP_LOG") && frame % atoi(getenv("MERITOUS_AP_LOG")) == 0) {
		printf("ap sd=%d f=%u room=%d explored=%d killed=%d/%d gems=%d up=%d/%d/%d hp=%d lives=%d boss=%d art=%d%d%d%d%d%d%d%d keys=%d%d%d seal=%d tgt=%d kind=%d %s\n",
			rooms[player_room].s_dist, frame, player_room, explored, killed_enemies, total_enemies, player_gems,
			player_shield, circuit_fillrate, circuit_recoverrate, player_hp, player_lives, current_boss,
			artifacts[0], artifacts[1], artifacts[2], artifacts[3], artifacts[4], artifacts[5], artifacts[6], artifacts[7],
			artifacts[8], artifacts[9], artifacts[10], artifacts[11], tgt_room, tgt_kind, intent);
		if (getenv("MERITOUS_AP_DEBUG"))
			printf("   p=%d,%d tile=%d tgt=%d,%d (tile %d) want=%d,%d still=%d prices=%d/%d/%d tg=%d here=%d base=%d util=%.2f\n", player_x, player_y, Get(ptx, pty),
				tgt_x, tgt_y, Get(tgt_x / 32, tgt_y / 32), want_x, want_y, still, UpgradePrice(0), UpgradePrice(1), UpgradePrice(2), total_gems, AP_GemCount(player_room), (int)dev_time, tgt_util);
		fflush(stdout);
	}
}

void Autoplay_DrawHUD()
{
	char buf[160];
	int w;
	if (!ap_on) return;
	if (ui_big) {
		/* phones: a box at the top centre; tapping it hands control back */
		char l2[96];
		int bw2, bx2, by2 = 34;
		snprintf(buf, sizeof(buf), "AUTOPLAY: %s", intent);
		snprintf(l2, sizeof(l2), "%s | %s  -  tap to take over", ap_style_names[gfx_cfg.ap_style],
			ap_goal_names[gfx_cfg.ap_goal]);
		w = strlen(buf) > strlen(l2) ? strlen(buf) : strlen(l2);
		bw2 = w * 8 + 20;
		bx2 = (SCREEN_W - bw2) / 2;
		DrawRect(bx2, by2, bw2, 30, 160);
		DrawRect(bx2 + 2, by2 + 2, bw2 - 4, 26, 40);
		draw_text(bx2 + (bw2 - strlen(buf) * 8) / 2, by2 + 5, buf, 255);
		draw_text(bx2 + (bw2 - strlen(l2) * 8) / 2, by2 + 17, l2, 170);
		Touch_MenuItem(5, bx2, by2, bw2, 30);
		if (toast_goal[0]) {
			w = strlen(toast_goal) * 8;
			DrawRect((SCREEN_W - w - 8) / 2, by2 + 32, w + 8, 12, 0);
			draw_text((SCREEN_W - w) / 2, by2 + 34, toast_goal, 200);
		}
		return;
	}
	snprintf(buf, sizeof(buf), "AUTOPLAY (F10)  %s | %s: %s", ap_style_names[gfx_cfg.ap_style],
		ap_goal_names[gfx_cfg.ap_goal], intent);
	w = strlen(buf) * 8;
	DrawRect(2, 452, w + 8, 12, 0);
	DrawRect(3, 453, w + 6, 10, 48);
	draw_text(6, 455, buf, 230);
	if (toast_goal[0]) {
		w = strlen(toast_goal) * 8;
		DrawRect(2, 439, w + 8, 12, 0);
		draw_text(6, 441, toast_goal, 200);
	}
}
