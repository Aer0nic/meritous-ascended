//
//   gfxmap.inl
//
//   The enhanced automap (Tab) for enhanced graphics: a holographic map
//   drawn on the GPU at the output resolution. Neon room outlines coloured
//   by depth, glowing doorways, icons for checkpoints, chests, upgrades and
//   save points, a radar ping on the player, smooth panning and zoom (- / =
//   / mouse wheel), and an overview of the whole dungeon.
//
//   Included by gfx.c (uses its GL loader and helpers).
//
//   This file is part of Meritous and is distributed under the GNU GPL v3
//   (see gpl.txt).
//

static const char *fs_map =
	"#version 330 core\n"
	"in vec2 vUV;\n"
	"out vec4 oCol;\n"
	"uniform sampler2D uCls;\n"     /* 512x512 RGBA8: class, depth, flags */
	"uniform sampler2D uMask;\n"    /* 512x512 RG8, linear: known wall, explored floor */
	"uniform vec2 uScreen;\n"       /* UI layer size */
	"uniform vec4 uRect;\n"         /* map area (UI px) */
	"uniform vec4 uInset;\n"        /* overview panel (UI px), z = 0: none */
	"uniform vec3 uInsetMap;\n"     /* tiles in the overview: x0, y0, size */
	"uniform vec4 uPanel;\n"        /* backing panel behind overview + legend */
	"uniform vec2 uCenter;\n"       /* map centre (tiles) */
	"uniform float uScale;\n"       /* UI px per tile */
	"uniform vec3 uPlayer;\n"       /* tiles x, y; facing angle */
	"uniform vec4 uHL;\n"           /* highlighted room (tiles), z = 0: none */
	"uniform vec4 uCur;\n"          /* the player's room (tiles) */
	"uniform vec3 uLegend;\n"       /* legend icon column x, first row y, row height */
	"uniform float uTime;\n"
	"uniform float uOpen;\n"        /* 0..1 opening animation */
	"const float PI = 3.14159265;\n"
	"float h21(vec2 p){ vec3 p3 = fract(vec3(p.xyx) * 0.1031); p3 += dot(p3, p3.yzx + 33.33); return fract((p3.x + p3.y) * p3.z); }\n"
	"vec3 depthCol(float d){\n"
	"  vec3 a = vec3(0.15, 0.85, 1.0), b = vec3(0.55, 0.4, 1.0), c = vec3(1.0, 0.3, 0.55), e = vec3(1.0, 0.55, 0.2);\n"
	"  if (d < 0.33) return mix(a, b, d / 0.33);\n"
	"  if (d < 0.66) return mix(b, c, (d - 0.33) / 0.33);\n"
	"  return mix(c, e, (d - 0.66) / 0.34);\n"
	"}\n"
	/* icons, q in tile units from the tile centre, aa = tile units per pixel */
	"float ring(vec2 q, float r, float w, float aa){ return 1.0 - smoothstep(w - aa, w + aa, abs(length(q) - r)); }\n"
	"float disc(vec2 q, float r, float aa){ return 1.0 - smoothstep(r - aa, r + aa, length(q)); }\n"
	"float box(vec2 q, vec2 b, float aa){ vec2 d = abs(q) - b; float s = length(max(d, 0.0)) + min(max(d.x, d.y), 0.0); return 1.0 - smoothstep(-aa, aa, s); }\n"
	"float diamond(vec2 q, float r, float aa){ return 1.0 - smoothstep(r - aa, r + aa, abs(q.x) + abs(q.y)); }\n"
	"float star(vec2 q, float r, float aa){\n"
	"  float a = atan(q.y, q.x), l = length(q);\n"
	"  float k = r * (0.55 + 0.45 * pow(abs(cos(a * 2.5)), 3.0));\n"
	"  return 1.0 - smoothstep(k - aa, k + aa, l);\n"
	"}\n"
	"float tri(vec2 q, float r, float aa){\n"
	"  q.y = -q.y; float k = sqrt(3.0);\n"
	"  q.x = abs(q.x) - r; q.y = q.y + r / k;\n"
	"  if (q.x + k*q.y > 0.0) q = vec2(q.x - k*q.y, -k*q.x - q.y) / 2.0;\n"
	"  q.x -= clamp(q.x, -2.0*r, 0.0);\n"
	"  float s = -length(q) * sign(q.y);\n"
	"  return 1.0 - smoothstep(-aa, aa, s);\n"
	"}\n"
	"vec4 icon(int cls, vec2 q, float aa, float t){\n"
	"  float pulse = 0.5 + 0.5 * sin(t * 3.0);\n"
	"  if (cls == 5) {\n"              /* checkpoint: pulsing ring */
	"    float m = ring(q, 0.3, 0.07, aa) + disc(q, 0.1, aa) * 0.8;\n"
	"    return vec4(vec3(0.3, 1.0, 0.95) * (1.2 + pulse * 0.8), m);\n"
	"  }\n"
	"  if (cls == 6) return vec4(vec3(1.0, 0.78, 0.25) * 1.6, box(q, vec2(0.26, 0.2), aa));\n"
	"  if (cls == 7) return vec4(vec3(0.7, 0.55, 0.25), box(q, vec2(0.26, 0.2), aa) - box(q, vec2(0.18, 0.12), aa));\n"
	"  if (cls == 8) return vec4(vec3(0.35, 0.7, 1.0) * 1.7, diamond(q, 0.32, aa));\n"
	"  if (cls == 9) return vec4(vec3(1.0, 0.4, 0.95) * 1.7, diamond(q, 0.32, aa));\n"
	"  if (cls == 10) return vec4(vec3(0.45, 1.0, 0.45) * 1.7, diamond(q, 0.32, aa));\n"
	"  if (cls == 11) return vec4(vec3(1.0) * (1.4 + pulse * 0.5), star(q, 0.4, aa));\n"
	"  if (cls == 12) {\n"
	"    float a = t * 1.2; vec2 r = vec2(cos(a)*q.x - sin(a)*q.y, sin(a)*q.x + cos(a)*q.y);\n"
	"    return vec4(vec3(0.75, 0.45, 1.0) * (1.4 + pulse), tri(r, 0.3, aa));\n"
	"  }\n"
	"  if (cls == 13) return vec4(vec3(1.0, 0.85, 0.4) * 1.6, tri(q, 0.3, aa));\n"
	"  if (cls == 14) return vec4(vec3(1.0, 0.35, 0.9) * (1.2 + pulse * 0.6), disc(q, 0.22, aa));\n"
	"  return vec4(0.0);\n"
	"}\n"
	"vec3 background(vec2 p, vec2 t){\n"
	"  vec3 c = vec3(0.006, 0.014, 0.03);\n"
	"  vec2 g = abs(fract(t / 8.0 + 0.5) - 0.5) * 8.0;\n"        /* faint 8-tile grid */
	"  float gl = 1.0 - smoothstep(0.0, 1.2 / uScale, min(g.x, g.y));\n"
	"  c += vec3(0.02, 0.06, 0.1) * gl * 0.6;\n"
	"  c += vec3(0.0, 0.02, 0.04) * (h21(floor(p * 0.5)) * 0.5);\n"
	"  return c;\n"
	"}\n"
	"vec3 mapAt(vec2 t, vec2 p, float aa, bool detail){\n"
	"  vec3 col = background(p, t);\n"
	"  if (t.x < 0.0 || t.y < 0.0 || t.x >= 512.0 || t.y >= 512.0) return col;\n"
	"  ivec2 ti = ivec2(floor(t));\n"
	"  vec4 c = texelFetch(uCls, ti, 0);\n"
	"  int cls = int(c.r * 255.0 + 0.5);\n"
	"  int flags = int(c.b * 255.0 + 0.5);\n"
	"  vec2 m = texture(uMask, t / 512.0).rg;\n"
	"  vec3 dc = depthCol(c.g);\n"
	"  bool inCur = t.x >= uCur.x && t.y >= uCur.y && t.x < uCur.x + uCur.z && t.y < uCur.y + uCur.w;\n"
	/* explored floor: tinted by depth, boss / artifact rooms marked */
	"  float fl = smoothstep(0.3, 0.7, m.g);\n"
	"  vec3 floorc = dc * 0.2 + 0.01;\n"
	"  if ((flags & 4) != 0) floorc = mix(floorc, vec3(0.35, 0.03, 0.05), 0.7 + 0.3 * sin(uTime * 2.0));\n"
	"  if ((flags & 8) != 0) floorc = mix(floorc, vec3(0.3, 0.22, 0.04), 0.7);\n"
	"  if (inCur) floorc *= 1.8;\n"
	"  col = mix(col, floorc, fl);\n"
	"  if (detail && uScale > 5.0) {\n"
	"    vec2 f = abs(fract(t) - 0.5);\n"
	"    float gl = 1.0 - smoothstep(0.5 - aa * 1.2, 0.5, max(f.x, f.y));\n"
	"    col += dc * 0.05 * gl * fl;\n"
	"  }\n"
	/* known walls: neon outline on the contour, soft glow, dim fill */
	"  float v = m.r;\n"
	"  float fw = max(fwidth(v), 1e-4);\n"
	"  float line = 1.0 - smoothstep(0.6, 1.6, abs(v - 0.5) / fw);\n"
	"  float glow = exp(-abs(v - 0.5) * 7.0) * smoothstep(0.02, 0.2, v);\n"
	"  vec3 wc = dc * (inCur ? 2.6 : 1.7) + 0.08;\n"
	"  col += wc * line * 0.9 + dc * glow * 0.12;\n"
	"  col = mix(col, dc * 0.05 + 0.01, smoothstep(0.55, 0.9, v) * 0.85);\n"
	"  if ((flags & 1) == 0) return col;\n"            /* unexplored: outline only */
	/* doorways */
	"  vec2 q = fract(t) - 0.5;\n"
	"  if (cls == 3) col += vec3(0.6, 0.95, 1.0) * box(q, vec2(0.42, 0.42), aa) * 0.55;\n"
	"  if (cls == 4) col += vec3(1.0, 0.5, 0.15) * (box(q, vec2(0.42, 0.42), aa) * 0.5 + box(q, vec2(0.12, 0.3), aa) * 0.8);\n"
	"  if (detail && cls >= 5) {\n"
	"    vec4 ic = icon(cls, q, aa, uTime);\n"
	"    float halo = exp(-length(q) * 5.0) * 0.35 * step(0.0, ic.a);\n"
	"    col = mix(col, ic.rgb, clamp(ic.a, 0.0, 1.0)) + ic.rgb * halo * 0.3;\n"
	"  }\n"
	"  return col;\n"
	"}\n"
	"vec3 player(vec2 p, vec2 pp, float scale, float big){\n"
	"  vec2 d = p - pp;\n"
	"  float l = length(d);\n"
	"  vec3 col = vec3(0.0);\n"
	"  float ping = fract(uTime * 0.7);\n"
	"  col += vec3(0.5, 1.0, 1.0) * (1.0 - smoothstep(0.0, 1.2, abs(l - ping * 26.0 * big))) * (1.0 - ping) * 0.9;\n"
	"  col += vec3(0.6, 1.0, 1.0) * exp(-l * 0.35 / big) * 0.6;\n"
	"  col += vec3(1.0) * (1.0 - smoothstep(2.0 * big, 2.0 * big + 1.0, l)) * 1.5;\n"
	"  {\n"   /* facing chevron */
	"    float a = uPlayer.z; vec2 f = vec2(cos(a), sin(a));\n"
	"    vec2 r = vec2(dot(d, f), dot(d, vec2(-f.y, f.x)));\n"
	"    float ch = 1.0 - smoothstep(0.5, 1.5, abs(r.x - 6.0 * big + abs(r.y) * 0.9) ) ;\n"
	"    ch *= step(abs(r.y), 3.5 * big) * step(0.0, r.x);\n"
	"    col += vec3(0.8, 1.0, 1.0) * ch;\n"
	"  }\n"
	"  return col;\n"
	"}\n"
	"float frame(vec2 p, vec4 r){\n"
	"  vec2 d = min(p - r.xy, r.xy + r.zw - p);\n"
	"  float e = min(d.x, d.y);\n"
	"  float line = 1.0 - smoothstep(0.0, 1.0, abs(e - 1.0));\n"
	"  vec2 cd = min(p - r.xy, r.xy + r.zw - p);\n"
	"  float corner = step(max(cd.x, cd.y), 14.0) * (1.0 - smoothstep(1.0, 2.5, e));\n"
	"  return line * 0.5 + corner;\n"
	"}\n"
	"void main(){\n"
	"  vec2 p = vec2(vUV.x, 1.0 - vUV.y) * uScreen;\n"
	"  bool inMap = p.x >= uRect.x && p.y >= uRect.y && p.x < uRect.x + uRect.z && p.y < uRect.y + uRect.w;\n"
	"  bool inInset = uInset.z > 0.0 && p.x >= uInset.x && p.y >= uInset.y && p.x < uInset.x + uInset.z && p.y < uInset.y + uInset.w;\n"
	"  if (!inMap) { oCol = vec4(0.0); return; }\n"
	"  vec2 rc = uRect.xy + uRect.zw * 0.5;\n"
	"  vec3 col;\n"
	"  float scale = uScale * mix(0.6, 1.0, uOpen);\n"
	"  if (!inInset) {\n"
	"    vec2 t = uCenter + (p - rc) / scale;\n"
	"    float aa = fwidth(t.x) * 0.75;\n"
	"    col = mapAt(t, p, aa, true);\n"
	"    if (uHL.z > 0.0 && t.x >= uHL.x && t.y >= uHL.y && t.x < uHL.x + uHL.z && t.y < uHL.y + uHL.w)\n"
	"      col += vec3(0.5, 1.0, 0.95) * (0.18 + 0.18 * sin(uTime * 8.0));\n"
	"    col += player(p, rc + (uPlayer.xy - uCenter) * scale, scale, 1.4);\n"
	"    if (uPanel.z > 0.0 && p.x >= uPanel.x && p.y >= uPanel.y && p.x < uPanel.x + uPanel.z && p.y < uPanel.y + uPanel.w)\n"
	"      col = col * 0.18 + vec3(0.004, 0.01, 0.02) + vec3(0.25, 0.55, 0.8) * frame(p, uPanel) * 0.6;\n"
	"    {\n"    /* cursor crosshair when panned away from the player */
	"      vec2 d = abs(p - rc);\n"
	"      float far = smoothstep(2.0, 6.0, length(uPlayer.xy - uCenter));\n"
	"      float cr = (1.0 - smoothstep(0.4, 1.2, min(d.x, d.y))) * step(max(d.x, d.y), 9.0) * step(3.0, max(d.x, d.y));\n"
	"      col += vec3(0.7, 0.9, 1.0) * cr * far * 0.8;\n"
	"    }\n"
	"  } else {\n"
	/* overview of the whole dungeon */
	"    vec2 t = uInsetMap.xy + (p - uInset.xy) / uInset.zw * uInsetMap.z;\n"
	"    float aa = fwidth(t.x);\n"
	"    col = mapAt(t, p, aa, false) * 1.3 + vec3(0.0, 0.01, 0.02);\n"
	"    vec2 half_ = uRect.zw * 0.5 / scale;\n"
	"    vec2 a = uCenter - half_, b = uCenter + half_;\n"
	"    vec2 dd = min(t - a, b - t);\n"
	"    float inside = step(0.0, min(dd.x, dd.y));\n"
	"    float edge = inside * (1.0 - smoothstep(0.0, aa * 1.5, min(dd.x, dd.y)));\n"
	"    col += vec3(0.6, 0.9, 1.0) * edge * 0.8 + vec3(0.03, 0.06, 0.09) * inside;\n"
	"    vec2 pp = uInset.xy + (uPlayer.xy - uInsetMap.xy) / uInsetMap.z * uInset.zw;\n"
	"    col += vec3(1.0, 1.0, 1.0) * (1.0 - smoothstep(1.5, 2.5, length(p - pp))) * (0.6 + 0.4 * sin(uTime * 6.0));\n"
	"    col += vec3(0.4, 0.8, 1.0) * frame(p, uInset);\n"
	"  }\n"
	/* darker strip behind the key help at the bottom */
	"  col *= mix(1.0, 0.22, smoothstep(uRect.y + uRect.w - 24.0, uRect.y + uRect.w - 18.0, p.y));\n"
	/* legend icons */
	"  if (uLegend.z > 0.0) {\n"
	"    vec2 lp = p - vec2(uLegend.x, uLegend.y);\n"
	"    int row = int(floor(lp.y / uLegend.z + 0.5));\n"
	"    vec2 q = vec2(lp.x, lp.y - float(row) * uLegend.z) / 10.0;\n"
	"    if (row >= 0 && row < 7 && abs(q.x) < 0.6 && abs(q.y) < 0.6) {\n"
	"      int ids[7] = int[7](5, 6, 8, 11, 12, 14, 3);\n"
	"      int k = ids[row];\n"
	"      vec4 ic = k == 3 ? vec4(vec3(0.6, 0.95, 1.0) * 0.8, box(q, vec2(0.4, 0.4), 0.1)) : icon(k, q, 0.1, uTime);\n"
	"      col = mix(col, ic.rgb, clamp(ic.a, 0.0, 1.0));\n"
	"    }\n"
	"  }\n"
	/* holographic finish: scanlines, sweep, flicker, frame */
	"  col *= 0.92 + 0.08 * sin(p.y * 2.0 * PI / 3.0);\n"
	"  float sweep = fract(uTime * 0.12);\n"
	"  col += vec3(0.1, 0.25, 0.35) * exp(-abs((p.y - uRect.y) / uRect.w - sweep) * 60.0) * 0.25;\n"
	"  vec2 vd = (p - rc) / (uRect.zw * 0.5);\n"
	"  col *= 1.0 - 0.35 * smoothstep(0.6, 1.4, length(vd));\n"
	"  col += vec3(0.3, 0.7, 1.0) * frame(p, uRect + vec4(2.0, 2.0, -4.0, -4.0)) * 0.7;\n"
	"  col *= 0.97 + 0.03 * h21(vec2(floor(uTime * 24.0), 1.0));\n"
	"  col = col / (1.0 + col * 0.25);\n"       /* soft clip */
	"  oCol = vec4(col, uOpen);\n"
	"}\n";

static GLuint p_map = 0, t_map_cls = 0, t_map_mask = 0;
static int map_ok = -1;         /* -1 not tried, 0 failed, 1 ready */
static Target tg_map;
static GfxMapView map_view;
static int map_shown = 0;       /* GFX_MapShow called this frame */
static float map_zoom_cur = 1.0f, map_open_t = 0.0f;

static int Map_Setup()
{
	p_map = MakeProgram(vs_full, fs_map, "map");
	if (!p_map) return 0;
	qGenTextures(1, &t_map_cls);
	qGenTextures(1, &t_map_mask);
	qActiveTexture(GL_TEXTURE7);
	qBindTexture(GL_TEXTURE_2D, t_map_cls);
	qTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 512, 512, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
	TexParams(GL_NEAREST);
	qBindTexture(GL_TEXTURE_2D, t_map_mask);
	qTexImage2D(GL_TEXTURE_2D, 0, GL_RG8, 512, 512, 0, GL_RG, GL_UNSIGNED_BYTE, NULL);
	TexParams(GL_LINEAR);
	return 1;
}

int GFX_MapAvailable()
{
	return gfx_has_gl && gfx_cfg.enhanced;
}

void GFX_MapUpload(const Uint8 *cls_rgba, const Uint8 *mask_rg)
{
	if (!GFX_MapAvailable()) return;
	if (map_ok < 0) map_ok = Map_Setup();
	if (!map_ok) return;
	qActiveTexture(GL_TEXTURE7);
	qBindTexture(GL_TEXTURE_2D, t_map_cls);
	qTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 512, 512, GL_RGBA, GL_UNSIGNED_BYTE, cls_rgba);
	qBindTexture(GL_TEXTURE_2D, t_map_mask);
	qTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 512, 512, GL_RG, GL_UNSIGNED_BYTE, mask_rg);
}

void GFX_MapShow(const GfxMapView *v)
{
	map_view = *v;
	map_shown = 1;
}

float GFX_MapZoom() { return map_zoom_cur; }

void GFX_MapResetZoom() { map_zoom_tgt = map_zoom_cur = 1.0f; }

/* Renders the map at the output resolution into tg_map; returns 1 if the
   final pass should draw it. */
static int Map_Render(int vw, int vh, float t)
{
	const GfxMapView *v = &map_view;
	if (!map_shown || classic43 || !GFX_MapAvailable() || map_ok != 1) {
		map_open_t = 0;
		return 0;
	}
	map_open_t += (1.0f - map_open_t) * 0.25f;
	if (map_open_t > 0.995f) map_open_t = 1.0f;
	EnsureTarget(&tg_map, vw, vh);
	BindTarget(&tg_map);
	qUseProgram(p_map);
	BindTex(0, t_map_cls);
	BindTex(1, t_map_mask);
	qUniform1i(U(p_map, "uCls"), 0);
	qUniform1i(U(p_map, "uMask"), 1);
	qUniform2f(U(p_map, "uScreen"), (float)SCREEN_W, (float)SCREEN_H);
	qUniform4f(U(p_map, "uRect"), (float)v->rect[0], (float)v->rect[1], (float)v->rect[2], (float)v->rect[3]);
	qUniform4f(U(p_map, "uInset"), (float)v->inset[0], (float)v->inset[1], (float)v->inset[2], (float)v->inset[3]);
	qUniform3f(U(p_map, "uInsetMap"), v->inset_map[0], v->inset_map[1], v->inset_map[2] > 0 ? v->inset_map[2] : 512.0f);
	qUniform4f(U(p_map, "uPanel"), (float)v->panel[0], (float)v->panel[1], (float)v->panel[2], (float)v->panel[3]);
	qUniform2f(U(p_map, "uCenter"), v->cx, v->cy);
	qUniform1f(U(p_map, "uScale"), v->scale);
	qUniform3f(U(p_map, "uPlayer"), v->px, v->py, v->pangle);
	qUniform4f(U(p_map, "uHL"), (float)v->hl_room[0], (float)v->hl_room[1], (float)v->hl_room[2], (float)v->hl_room[3]);
	qUniform4f(U(p_map, "uCur"), (float)v->cur_room[0], (float)v->cur_room[1], (float)v->cur_room[2], (float)v->cur_room[3]);
	qUniform3f(U(p_map, "uLegend"), (float)v->legend[0], (float)v->legend[1], (float)v->legend[2]);
	qUniform1f(U(p_map, "uTime"), t);
	qUniform1f(U(p_map, "uOpen"), map_open_t);
	qDrawArrays(GL_TRIANGLES, 0, 3);
	return 1;
}

/* end of frame: zoom input goes to the map while it's on screen */
static void Map_EndFrame()
{
	map_open = map_shown && GFX_MapAvailable() && !classic43;
	map_shown = 0;
	map_zoom_cur += (map_zoom_tgt - map_zoom_cur) * 0.2f;
	if (fabsf(map_zoom_tgt - map_zoom_cur) < 0.002f) map_zoom_cur = map_zoom_tgt;
}
