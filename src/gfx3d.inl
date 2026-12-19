//
//   gfx3d.inl  (included by gfx.c; not compiled on its own)
//
//   The 3D renderer used when "3D models" is on (enhanced graphics only).
//
//   Ground positions are exactly the 2D game's: a point on the floor (z = 0)
//   lands on the same screen pixel as in the sprite renderer. Height is
//   shown with a mild perspective camera above the screen centre plus an
//   oblique tilt (things rise up the screen as they get taller), so walls
//   show their front faces and lean outward toward the edges.
//
//     1. G-buffer: floor (the game's own floor art), extruded walls (tile art
//        on top, procedural masonry on the sides), the "float" layer (bullets,
//        psi arcs, reticles, bosses: drawn by the game, hovering above the
//        floor) and the instanced primitives that make up the 3D models.
//     2. Height field of the models seen from above (for their shadows).
//     3. Deferred lighting: every game light, with shadows traced in 3D
//        through the wall height grid and the model height field, ambient
//        occlusion, specular, aura rims, emissive parts and theme effects.
//     4. Ray tracing (optional): one-bounce global illumination with
//        temporal accumulation, plus screen-space traced reflections.
//
//   This file is part of Meritous and is distributed under the GNU GPL v3
//   (see gpl.txt).
//

#define Z_FLOAT 12.0f          /* height of the float layer                  */
#define PROJ_K 0.65f           /* oblique tilt: screen rise per unit height  */
#define PROJ_D 720.0f          /* camera height (perspective strength)       */
/* 3D render scale relative to the world layer: twice the game resolution,
   less when zoomed out (the layer is bigger), more when zoomed far in. */
static float S3 = 2.0f;
#define HF_PAD 64

#ifndef GL_RGBA32F
#define GL_RGBA32F 0x8814
#endif
#ifndef GL_DEPTH_COMPONENT24
#define GL_DEPTH_COMPONENT24 0x81A6
#endif
#ifndef GL_DEPTH_ATTACHMENT
#define GL_DEPTH_ATTACHMENT 0x8D00
#endif
#ifndef GL_COLOR_ATTACHMENT1
#define GL_COLOR_ATTACHMENT1 0x8CE1
#define GL_COLOR_ATTACHMENT2 0x8CE2
#endif

#define GLSL_PROJ \
	"uniform vec2 uScreen;\n" \
	"uniform vec2 uScroll;\n" \
	"uniform vec2 uProj;\n" \
	"vec4 proj(vec3 w){\n" \
	"  vec2 f = w.xy - uScroll;\n" \
	"  float W = 1.0 - w.z / uProj.y;\n" \
	"  vec2 c = uScreen * 0.5;\n" \
	"  return vec4((f.x - c.x) * 2.0 / uScreen.x, (f.y - uProj.x * w.z - c.y) * 2.0 / uScreen.y, (0.5 - w.z / 256.0) * W, W);\n" \
	"}\n"

#define GLSL_NOISE \
	"float h21(vec2 p){ vec3 p3 = fract(vec3(p.xyx) * 0.1031); p3 += dot(p3, p3.yzx + 33.33); return fract((p3.x + p3.y) * p3.z); }\n" \
	"float vnoise(vec2 p){ vec2 i = floor(p), f = fract(p); f = f*f*(3.0-2.0*f);\n" \
	"  return mix(mix(h21(i), h21(i+vec2(1,0)), f.x), mix(h21(i+vec2(0,1)), h21(i+vec2(1,1)), f.x), f.y); }\n" \
	"float ign(vec2 p){ return fract(52.9829189*fract(dot(p, vec2(0.06711056,0.00583715)))); }\n"

/* --- G-buffer: floor, walls, float layer --- */
static const char *vs_gwall =
	"#version 330 core\n"
	GLSL_PROJ
	"layout(location=0) in vec3 aPos;\n"
	"layout(location=1) in vec3 aNrm;\n"
	"layout(location=2) in vec4 aInfo;\n"
	"out vec3 vW; out vec3 vN; out vec4 vI;\n"
	"void main(){ vW = aPos; vN = aNrm; vI = aInfo; gl_Position = proj(aPos); }\n";

static const char *fs_gwall =
	"#version 330 core\n"
	GLSL_NOISE
	"in vec3 vW; in vec3 vN; in vec4 vI;\n"
	"layout(location=0) out vec4 g0;\n"
	"layout(location=1) out vec4 g1;\n"
	"layout(location=2) out vec4 g2;\n"
	"uniform sampler2D uWorld;\n"
	"uniform sampler2D uFloat;\n"
	"uniform sampler2D uTiles;\n"
	"uniform sampler2D uPal;\n"
	"uniform vec2 uScreen;\n"
	"uniform vec2 uScroll;\n"
	"uniform float uFloorGloss;\n"
	"uniform float uDesat;\n"
	"vec3 pal(float v){ return texelFetch(uPal, ivec2(int(clamp(v, 0.0, 1.0)*255.0+0.5), 0), 0).rgb; }\n"
	"float wv(ivec2 p){ return texelFetch(uWorld, clamp(p, ivec2(0), ivec2(uScreen) - 1), 0).r; }\n"
	"float tv(float tile, vec2 uv){ return texelFetch(uTiles, ivec2(int(tile)*32 + int(clamp(uv.x, 0.0, 31.0)), int(clamp(uv.y, 0.0, 31.0))), 0).r; }\n"
	"void main(){\n"
	"  int kind = int(vI.x + 0.5);\n"
	"  int flags = kind / 8; kind -= flags * 8;\n"
	"  vec3 N = normalize(vN);\n"
	"  vec3 alb; float mat = 0.0, emis = 0.0, gloss = 0.0;\n"
	"  if (kind == 0) {\n"
	"    ivec2 ip = ivec2(floor(vW.xy - uScroll));\n"
	"    float v = wv(ip);\n"
	"    float hl = wv(ip+ivec2(-1,0)), hr = wv(ip+ivec2(1,0)), hu = wv(ip+ivec2(0,-1)), hd = wv(ip+ivec2(0,1));\n"
	"    N = normalize(vec3((hl-hr)*2.5, (hu-hd)*2.5, 1.0));\n"
	"    alb = pal(v); mat = 0.0; gloss = uFloorGloss;\n"
	"  } else if (kind == 1) {\n"
	"    float fog = (flags & 1) != 0 ? 1.0 : 0.0;\n"
	"    float v = tv(vI.y, vI.zw);\n"
	"    float hl = tv(vI.y, vI.zw+vec2(-1,0)), hr = tv(vI.y, vI.zw+vec2(1,0)), hu = tv(vI.y, vI.zw+vec2(0,-1)), hd = tv(vI.y, vI.zw+vec2(0,1));\n"
	"    N = normalize(vec3((hl-hr)*2.0, (hu-hd)*2.0, 1.0));\n"
	"    if (fog > 0.5) v = v * 0.5 + 0.5;\n"
	"    alb = pal(v); mat = 1.0; gloss = uFloorGloss * 0.5;\n"
	"  } else if (kind == 2) {\n"
	"    float base = vI.y;\n"
	"    if ((flags & 2) != 0) base = 0.0; else if ((flags & 1) != 0) base = base * 0.5 + 0.5;\n"
	"    float u = vI.z, z = vI.w;\n"
	"    float row = floor(z / 7.5);\n"
	"    float uu = u + mod(row, 2.0) * 7.0;\n"
	"    float bi = floor(uu / 14.0);\n"
	"    float fu = uu - bi * 14.0, fz = z - row * 7.5;\n"
	"    float mortar = (fu < 1.0 || fz < 1.0) ? 1.0 : 0.0;\n"
	"    float hb = h21(vec2(bi, row) + floor(vW.xy / 32.0) * 3.7);\n"
	"    float grain = vnoise(vec2(u, z) * 0.6) * 0.12;\n"
	"    alb = pal(base) * (mix(0.78, 1.08, hb) - grain) * (mortar > 0.5 ? 0.5 : 1.0);\n"
	"    vec3 T = vec3(-N.y, N.x, 0.0);\n"
	"    if (fu < 1.8) N -= T * 0.5; else if (fu > 12.2) N += T * 0.5;\n"
	"    if (fz < 1.8) N.z -= 0.5; else if (fz > 5.7) N.z += 0.5;\n"
	"    N = normalize(N);\n"
	"    mat = 2.0; gloss = 0.12;\n"
	"  } else {\n"
	"    ivec2 ip = ivec2(floor(vW.xy - uScroll));\n"
	"    if (ip.x < 0 || ip.y < 0 || ip.x >= int(uScreen.x) || ip.y >= int(uScreen.y)) discard;\n"
	"    vec2 v = texelFetch(uFloat, ip, 0).rg;\n"
	"    int m = int(v.g * 255.0 + 0.5);\n"
	"    if (m == 0) discard;\n"
	"    alb = pal(v.r); N = normalize(vec3(0.0, 0.5, 0.86));\n"
	"    mat = m == 2 ? 5.0 : 4.0; emis = m == 2 ? 1.0 : 0.0;\n"
	"  }\n"
	"  alb = pow(alb, vec3(2.2));\n"
	"  if (mat < 4.5) alb = mix(alb, vec3(dot(alb, vec3(0.3, 0.59, 0.11))), uDesat);\n"
	"  if (kind == 1 && (flags & 2) != 0) mat = 6.0;\n"   /* unexplored */
	"  g0 = vec4(alb, mat);\n"
	"  g1 = vec4(N * 0.5 + 0.5, emis);\n"
	"  g2 = vec4(vW.z, gloss, 0.0, 0.0);\n"
	"}\n";

/* --- G-buffer: instanced model parts (also used for the height field) --- */
static const char *vs_ginst =
	"#version 330 core\n"
	GLSL_PROJ
	"layout(location=0) in vec3 aPos;\n"
	"layout(location=1) in vec3 aNrm;\n"
	"layout(location=2) in vec4 aR0;\n"
	"layout(location=3) in vec4 aR1;\n"
	"layout(location=4) in vec4 aR2;\n"
	"layout(location=5) in vec4 aA;\n"
	"layout(location=6) in vec4 aB;\n"
	"uniform int uHF;\n"
	"uniform vec2 uHFSize;\n"
	"out vec3 vW; out vec3 vN; out vec4 vA; out vec4 vB;\n"
	"void main(){\n"
	"  vec3 w = vec3(dot(aR0.xyz, aPos) + aR0.w, dot(aR1.xyz, aPos) + aR1.w, dot(aR2.xyz, aPos) + aR2.w);\n"
	"  mat3 At = mat3(aR0.xyz, aR1.xyz, aR2.xyz);\n"
	"  vN = normalize(inverse(At) * aNrm);\n"
	"  vW = w; vA = aA; vB = aB;\n"
	"  if (uHF == 1) {\n"
	"    if (aB.w > 0.5) { gl_Position = vec4(2.0, 2.0, 2.0, 1.0); return; }\n"   /* casts no shadow */
	"    vec2 f = w.xy - uScroll + vec2(" "64.0" ");\n"
	"    gl_Position = vec4(f / uHFSize * 2.0 - 1.0, 0.5 - w.z / 256.0, 1.0);\n"
	"  } else gl_Position = proj(w);\n"
	"}\n";

static const char *fs_ginst =
	"#version 330 core\n"
	"in vec3 vW; in vec3 vN; in vec4 vA; in vec4 vB;\n"
	"layout(location=0) out vec4 g0;\n"
	"layout(location=1) out vec4 g1;\n"
	"layout(location=2) out vec4 g2;\n"
	"uniform sampler2D uPal;\n"
	"uniform float uDesat;\n"
	"void main(){\n"
	"  vec3 N = normalize(gl_FrontFacing ? vN : -vN);\n"
	"  vec3 alb = pow(texelFetch(uPal, ivec2(int(clamp(vA.w, 0.0, 1.0)*255.0+0.5), 0), 0).rgb, vec3(2.2)) * vA.rgb;\n"
	"  if (vB.x < 0.05) alb = mix(alb, vec3(dot(alb, vec3(0.3, 0.59, 0.11))), uDesat);\n"
	"  g0 = vec4(alb, 3.0);\n"
	"  g1 = vec4(N * 0.5 + 0.5, vB.x);\n"
	"  g2 = vec4(vW.z, vB.y, vB.z, 0.0);\n"
	"}\n";

static const char *fs_hf =
	"#version 330 core\n"
	"in vec3 vW; in vec3 vN; in vec4 vA; in vec4 vB;\n"
	"out vec4 o;\n"
	"void main(){ o = vec4(max(vW.z, 0.0), 0.0, 0.0, 1.0); }\n";

/* shared by the lighting / GI / combine passes */
#define GLSL_SCENE \
	"uniform sampler2D uHgt;\n" \
	"uniform int uFlat;\n" \
	"uniform vec2 uGridOrigin;\n" \
	"uniform ivec2 uGridSize;\n" \
	"uniform sampler2D uHF;\n" \
	"uniform vec2 uHFSize;\n" \
	"uniform vec2 uScreen;\n" \
	"uniform vec2 uScroll;\n" \
	"uniform vec2 uProj;\n" \
	"float hgtAt(ivec2 c){\n" \
	"  if (c.x < 0 || c.y < 0 || c.x >= uGridSize.x || c.y >= uGridSize.y) return 0.0;\n" \
	"  return texelFetch(uHgt, c, 0).r * 255.0;\n" \
	"}\n" \
	"float hgtW(vec2 w){ return hgtAt(ivec2(floor((w - uGridOrigin) / 32.0))); }\n" \
	"float hfAt(vec2 w){ vec2 uv = (w - uScroll + 64.0) / uHFSize;\n" \
	"  if (uv.x < 0.0 || uv.y < 0.0 || uv.x > 1.0 || uv.y > 1.0) return 0.0; return texture(uHF, uv).r; }\n" \
	"vec3 worldAt(vec2 sp, float z){\n" \
	"  float W = 1.0 - z / uProj.y; vec2 c = uScreen * 0.5;\n" \
	"  return vec3(c + (sp - c) * W + vec2(0.0, uProj.x * z) + uScroll, z);\n" \
	"}\n" \
	"vec2 screenOf(vec3 w){\n" \
	"  float W = 1.0 - w.z / uProj.y; vec2 c = uScreen * 0.5;\n" \
	"  return c + (w.xy - uScroll - vec2(0.0, uProj.x * w.z) - c) / W;\n" \
	"}\n" \
	"float trace3(vec3 a, vec3 b, int skipFirst){\n" \
	"  vec2 pa = (a.xy - uGridOrigin) / 32.0, pb = (b.xy - uGridOrigin) / 32.0;\n" \
	"  ivec2 cell = ivec2(floor(pa)), endc = ivec2(floor(pb));\n" \
	"  vec2 d = pb - pa;\n" \
	"  ivec2 stp = ivec2(d.x >= 0.0 ? 1 : -1, d.y >= 0.0 ? 1 : -1);\n" \
	"  vec2 inv = 1.0 / max(abs(d), vec2(1e-6));\n" \
	"  vec2 tMax = vec2((d.x >= 0.0 ? (float(cell.x) + 1.0 - pa.x) : (pa.x - float(cell.x))) * inv.x,\n" \
	"                   (d.y >= 0.0 ? (float(cell.y) + 1.0 - pa.y) : (pa.y - float(cell.y))) * inv.y);\n" \
	"  float t0 = 0.0;\n" \
	"  for (int i = 0; i < 48; i++) {\n" \
	"    float t1 = min(min(tMax.x, tMax.y), 1.0);\n" \
	"    if (i > 0 || skipFirst == 0) {\n" \
	"      float zmin = min(mix(a.z, b.z, t0), mix(a.z, b.z, t1));\n" \
	"      if (hgtAt(cell) > zmin + 0.5) return 0.0;\n" \
	"    }\n" \
	"    if (cell == endc || t1 >= 1.0) return 1.0;\n" \
	"    if (tMax.x < tMax.y) { cell.x += stp.x; t0 = tMax.x; tMax.x += inv.x; }\n" \
	"    else { cell.y += stp.y; t0 = tMax.y; tMax.y += inv.y; }\n" \
	"  }\n" \
	"  return 1.0;\n" \
	"}\n" \
	"float hfShadow(vec3 a, vec3 b, float start, float jit){\n" \
	"  vec3 d = b - a; float len = length(d.xy);\n" \
	"  float tmax = min(len, 160.0);\n" \
	"  if (tmax <= start) return 1.0;\n" \
	"  float occ = 0.0;\n" \
	"  for (int k = 0; k < 16; k++) {\n" \
	"    float t = start + (tmax - start) * (float(k) + jit) / 16.0;\n" \
	"    vec3 q = a + d * (t / len);\n" \
	"    float hz = hfAt(q.xy);\n" \
	"    occ += smoothstep(0.5, 3.0, hz - q.z) * 0.4;\n" \
	"  }\n" \
	"  return clamp(1.0 - occ, 0.0, 1.0);\n" \
	"}\n"

/* --- deferred lighting --- */
static const char *fs_l3d =
	"#version 330 core\n"
	GLSL_NOISE
	GLSL_SCENE
	"out vec4 oCol;\n"
	"uniform sampler2D uG0;\n"
	"uniform sampler2D uG1;\n"
	"uniform sampler2D uG2;\n"
	"uniform sampler2D uFloat;\n"
	"uniform sampler2D uLights;\n"
	"uniform int uNumLights;\n"
	"uniform float uScale;\n"
	"uniform vec3 uAmb;\n"
	"uniform vec3 uSun;\n"
	"uniform vec3 uSunCol;\n"
	"uniform vec4 uAura;\n"
	"uniform vec4 uWallGlow;\n"
	"uniform int uFloorFx;\n"
	"uniform float uFloorK;\n"
	"uniform float uEmisK;\n"
	"uniform float uTime;\n"
	"uniform float uFrame;\n"
	"uniform int uRT;\n"
	"float floatMask(vec2 w){\n"
	"  ivec2 ip = ivec2(floor(w - uScroll));\n"
	"  if (ip.x < 0 || ip.y < 0 || ip.x >= int(uScreen.x) || ip.y >= int(uScreen.y)) return 0.0;\n"
	"  return abs(texelFetch(uFloat, ip, 0).g * 255.0 - 1.0) < 0.5 ? 1.0 : 0.0;\n"
	"}\n"
	"vec3 surfFx(vec3 P, int mat, vec3 alb, vec3 L){\n"
	"  vec2 wp = P.xy;\n"
	"  if (uFloorFx == 1 && mat == 0) {\n"
	"    float n1 = vnoise(wp*0.028), n2 = vnoise(wp*0.071 + 7.0);\n"
	"    float c = smoothstep(0.92, 0.99, 1.0 - abs(n1*2.0 - 1.0)) + 0.6*smoothstep(0.94, 0.995, 1.0 - abs(n2*2.0 - 1.0));\n"
	"    return vec3(1.0, 0.33, 0.05) * c * (0.65 + 0.35*sin(uTime*1.4 + n1*9.0 + wp.x*0.01)) * 1.4;\n"
	"  }\n"
	"  if (uFloorFx == 2 && (mat == 0 || mat == 1)) {\n"
	"    float h = h21(floor(wp/3.0));\n"
	"    if (h > 0.965) return vec3(0.8, 0.9, 1.0) * pow(max(sin(uTime*2.5 + h*311.0), 0.0), 18.0) * (dot(L, vec3(0.33)) + 0.25) * 2.2;\n"
	"    return vec3(0.0);\n"
	"  }\n"
	"  if (uFloorFx == 3 && mat == 0) {\n"
	"    float nw = 0.0;\n"
	"    for (int k = 0; k < 4; k++) { float a = float(k)*1.5708; nw += hgtW(wp + vec2(cos(a), sin(a))*12.0) > 0.0 ? 1.0 : 0.0; }\n"
	"    nw = clamp(nw, 0.0, 1.0);\n"
	"    vec2 g = wp/5.0; vec2 cell = floor(g);\n"
	"    float h = h21(cell);\n"
	"    vec2 c = vec2(h21(cell+3.1), h21(cell+7.7))*0.6 + 0.2;\n"
	"    float spot = (h > 1.0 - 0.6*nw) ? smoothstep(0.38, 0.05, length(fract(g) - c)) : 0.0;\n"
	"    return mix(vec3(0.1, 1.0, 0.6), vec3(0.3, 0.7, 1.0), fract(h*13.0)) * spot * (0.6 + 0.4*sin(uTime*1.1 + h*40.0)) * 1.3;\n"
	"  }\n"
	"  if (uFloorFx == 4 && (mat == 1 || mat == 2) && dot(alb, vec3(1.0)) > 0.01) {\n"
	"    vec2 q = mat == 2 ? vec2(wp.x + wp.y, P.z * 2.0) : wp;\n"
	"    float v = 1.0 - abs(vnoise(q*0.055)*2.0 - 1.0);\n"
	"    float v2 = 1.0 - abs(vnoise(q*0.13 + 3.0)*2.0 - 1.0);\n"
	"    float vein = smoothstep(0.86, 0.985, v) + 0.5*smoothstep(0.9, 0.99, v2);\n"
	"    float flow = 0.5 + 0.5*sin(dot(wp, vec2(0.045, 0.032)) + P.z*0.1 - uTime*3.2);\n"
	"    return vec3(0.25, 0.7, 1.0) * vein * (0.35 + 1.8*flow*flow);\n"
	"  }\n"
	"  return vec3(0.0);\n"
	"}\n"
	"void main(){\n"
	"  ivec2 gc = ivec2(gl_FragCoord.xy);\n"
	"  vec4 A = texelFetch(uG0, gc, 0);\n"
	"  int mat = int(A.a + 0.5);\n"
	"  if (mat > 7) { oCol = vec4(0.0, 0.0, 0.0, 1.0); return; }\n"
	"  vec4 B = texelFetch(uG1, gc, 0);\n"
	"  vec4 C = texelFetch(uG2, gc, 0);\n"
	"  vec3 alb = A.rgb;\n"
	"  if (mat == 5) { oCol = vec4(alb * 1.5 * uEmisK, 1.0); return; }\n"
	"  float lightK = 1.0;\n"
	"  if (mat == 6) { mat = 1; lightK = uFlat == 1 ? 0.0 : 0.3; }\n"   /* unexplored: barely lit, no moon */
	"  vec2 sp = gl_FragCoord.xy / uScale;\n"
	"  vec3 P = worldAt(sp, C.x);\n"
	"  vec3 N = normalize(B.xyz * 2.0 - 1.0);\n"
	"  vec3 Vt = normalize(vec3(0.0, uProj.x, 1.0));\n"
	"  float gloss = C.y;\n"
	"  float n = ign(gl_FragCoord.xy + vec2(uFrame*5.588238, uFrame*3.1));\n"
	"  float wrap = (mat <= 1) ? 0.5 : 0.25;\n"
	"  int nsh = uRT == 1 ? 3 : 1;\n"
	"  vec3 diff = vec3(0.0), spec = vec3(0.0);\n"
	"  vec3 P0 = P + N * 0.8;\n"
	"  for (int i = 0; i < uNumLights; i++) {\n"
	"    vec4 LP = texelFetch(uLights, ivec2(i, 0), 0);\n"
	"    vec4 LC = texelFetch(uLights, ivec2(i, 1), 0);\n"
	"    float lz = texelFetch(uLights, ivec2(i, 2), 0).r;\n"
	"    vec3 Lp = vec3(LP.xy, mat == 1 ? max(lz, P.z + 16.0) : lz);\n"
	"    vec3 L = Lp - P;\n"
	"    float r = LP.z;\n"
	"    float d2 = dot(L.xy, L.xy) + L.z * L.z * 0.25;\n"
	"    if (d2 >= r*r) continue;\n"
	"    float att = 1.0 - d2/(r*r); att *= att;\n"
	"    vec3 l = normalize(L);\n"
	"    float ndl = max((dot(N, l) + wrap) / (1.0 + wrap), 0.0);\n"
	"    if (ndl <= 0.0) continue;\n"
	"    float vis = 1.0;\n"
	"    if (LP.w > 0.5) {\n"
	"      vis = 0.0;\n"
	"      for (int k = 0; k < nsh; k++) {\n"
	"        float ang = (n + float(k) / float(nsh)) * 6.2831853;\n"
	"        float rr = uRT == 1 ? sqrt(fract(n * 7.31 + float(k) * 0.618)) : 0.7;\n"
	"        vec3 j = vec3(cos(ang), sin(ang), 0.0) * LC.a * rr;\n"
	"        vis += trace3(P0, Lp + j, mat == 1 ? 1 : 0);\n"
	"      }\n"
	"      vis /= float(nsh);\n"
	"      if (vis > 0.0 && (mat != 3 || uRT == 1)) vis *= hfShadow(P0, Lp, mat == 3 ? 7.0 : 2.0, fract(n * 3.7 + float(i) * 0.37));\n"
	"    }\n"
	"    diff += LC.rgb * att * ndl * vis * lightK;\n"
	"    vec3 H = normalize(l + Vt);\n"
	"    spec += LC.rgb * att * vis * pow(max(dot(N, H), 0.0), 6.0 + 60.0 * gloss) * gloss * 1.6;\n"
	"  }\n"
	"  if (uSun.z > 0.0 && lightK > 0.5) {\n"
	"    vec3 sd = normalize(vec3(uSun.xy, 0.55));\n"
	"    float ang = n * 6.2831853;\n"
	"    vec3 j = vec3(cos(ang), sin(ang), 0.0) * 10.0;\n"
	"    float sv = trace3(P0, P0 + sd * 300.0 + j, mat == 1 ? 1 : 0);\n"
	"    if (sv > 0.0) sv *= hfShadow(P0, P0 + sd * 300.0, mat == 3 ? 7.0 : 2.0, n);\n"
	"    diff += uSunCol * uSun.z * max((dot(N, sd) + 0.3) / 1.3, 0.0) * sv;\n"
	"  }\n"
	"  float ao = 1.0;\n"
	"  if (mat == 0) {\n"
	"    float occ = 0.0, occ2 = 0.0;\n"
	"    for (int k = 0; k < 8; k++) {\n"
	"      float a = float(k) * 0.785398 + n * 0.7;\n"
	"      vec2 o = vec2(cos(a), sin(a));\n"
	"      occ += hgtW(P.xy + o * 13.0) > 0.0 ? 1.0 : 0.0;\n"
	"      occ2 += clamp((hfAt(P.xy + o * (4.0 + 5.0 * fract(n + float(k) * 0.37))) - P.z) / 12.0, 0.0, 1.0);\n"
	"    }\n"
	"    ao = (1.0 - smoothstep(0.02, 0.55, occ / 8.0) * 0.55) * (1.0 - 0.6 * occ2 / 8.0);\n"
	"  } else if (mat == 2) ao = mix(0.5, 1.0, clamp(P.z / 26.0, 0.0, 1.0));\n"
	"  else if (mat == 3) ao = mix(0.62, 1.0, clamp(P.z / 18.0, 0.0, 1.0));\n"
	"  if (mat <= 1) {\n"
	"    float fm = floatMask(P.xy) * 0.5 + floatMask(P.xy + vec2(2.0, 1.0)) * 0.25 + floatMask(P.xy - vec2(2.0, 1.0)) * 0.25;\n"
	"    ao *= 1.0 - 0.45 * fm;\n"
	"  }\n"
	"  vec3 amb = uAmb * ao;\n"
	"  if (uWallGlow.a > 0.0 && mat == 0) {\n"
	"    float g = 0.0;\n"
	"    for (int k = 0; k < 6; k++) { float a = float(k) * 1.0472 + n; g += hgtW(P.xy + vec2(cos(a), sin(a)) * 18.0) > 0.0 ? 1.0 : 0.0; }\n"
	"    float pulse = uFloorFx == 4 ? 0.6 + 0.4 * sin(dot(P.xy, vec2(0.021, 0.017)) - uTime * 2.6) : 0.85 + 0.15 * sin(uTime * 0.7 + P.x * 0.01);\n"
	"    diff += uWallGlow.rgb * uWallGlow.a * (g / 6.0) * 1.1 * pulse;\n"
	"  }\n"
	"  vec3 col = alb * (amb + diff) + spec;\n"
	"  if (C.z > 0.0) col += uAura.rgb * uAura.a * C.z * pow(1.0 - max(dot(N, Vt), 0.0), 2.2) * 2.0;\n"
	"  col += alb * B.a * uEmisK * 1.3;\n"
	"  if (uFloorFx > 0) col += surfFx(P, mat, alb, diff) * uFloorK;\n"
	"  oCol = vec4(col, 1.0);\n"
	"}\n";

/* --- ray traced one-bounce indirect light (half the 3D resolution) --- */
static const char *fs_gi3d =
	"#version 330 core\n"
	GLSL_NOISE
	GLSL_SCENE
	"out vec4 oCol;\n"
	"uniform sampler2D uG0;\n"
	"uniform sampler2D uG1;\n"
	"uniform sampler2D uG2;\n"
	"uniform sampler2D uDirect;\n"
	"uniform sampler2D uPrev;\n"
	"uniform vec2 uShift;\n"
	"uniform int uReset;\n"
	"uniform float uScale;\n"
	"uniform vec3 uAmb;\n"
	"uniform float uFrame;\n"
	"void main(){\n"
	"  vec2 sp = gl_FragCoord.xy;\n"
	"  ivec2 gc = ivec2(sp * uScale);\n"
	"  vec4 A = texelFetch(uG0, gc, 0);\n"
	"  int mat = int(A.a + 0.5);\n"
	"  if (mat > 4 && mat != 6) { oCol = vec4(0.0); return; }\n"
	"  if (mat == 6) mat = 1;\n"
	"  vec3 N = normalize(texelFetch(uG1, gc, 0).xyz * 2.0 - 1.0);\n"
	"  vec3 P = worldAt(sp, texelFetch(uG2, gc, 0).x) + N * 1.0;\n"
	"  vec3 T = normalize(abs(N.z) < 0.9 ? cross(N, vec3(0.0, 0.0, 1.0)) : cross(N, vec3(1.0, 0.0, 0.0)));\n"
	"  vec3 Bt = cross(N, T);\n"
	"  float n = ign(sp + vec2(uFrame * 5.588238, uFrame * 3.1));\n"
	"  vec3 rad = vec3(0.0);\n"
	"  for (int k = 0; k < 4; k++) {\n"
	"    float r1 = fract(n + float(k) * 0.618034);\n"
	"    float r2 = fract(n * 1.7 + float(k) * 0.381966 + uFrame * 0.1309);\n"
	"    float phi = r2 * 6.2831853;\n"
	"    vec3 dir = T * cos(phi) * sqrt(r1) + Bt * sin(phi) * sqrt(r1) + N * sqrt(1.0 - r1);\n"
	"    float t = 2.5;\n"
	"    vec3 got = uAmb * 0.5;\n"
	"    for (int s = 0; s < 14; s++) {\n"
	"      t *= 1.33;\n"
	"      vec3 Q = P + dir * t;\n"
	"      bool hit = Q.z < 0.0 || hgtW(Q.xy) > Q.z;\n"
	"      if (!hit) { float hz = hfAt(Q.xy); hit = hz > Q.z + 1.0 && hz - Q.z < 24.0; }\n"
	"      if (hit) {\n"
	"        Q.z = max(Q.z, 0.0);\n"
	"        vec2 uv = screenOf(Q) / uScreen;\n"
	"        if (uv.x >= 0.0 && uv.y >= 0.0 && uv.x <= 1.0 && uv.y <= 1.0) got = texture(uDirect, uv).rgb;\n"
	"        else got = uAmb;\n"
	"        break;\n"
	"      }\n"
	"    }\n"
	"    rad += got;\n"
	"  }\n"
	"  rad *= 0.25;\n"
	"  vec2 puv = (sp + uShift) / uScreen;\n"
	"  if (uReset == 0 && puv.x >= 0.0 && puv.y >= 0.0 && puv.x <= 1.0 && puv.y <= 1.0)\n"
	"    rad = mix(texture(uPrev, puv).rgb, rad, 0.18);\n"
	"  oCol = vec4(rad, 1.0);\n"
	"}\n";

/* --- combine: direct + indirect + reflections, shockwave distortion --- */
static const char *fs_c3d =
	"#version 330 core\n"
	GLSL_NOISE
	GLSL_SCENE
	"out vec4 oCol;\n"
	"uniform sampler2D uG0;\n"
	"uniform sampler2D uG1;\n"
	"uniform sampler2D uG2;\n"
	"uniform sampler2D uDirect;\n"
	"uniform sampler2D uGI;\n"
	"uniform int uRT;\n"
	"uniform float uGIk;\n"
	"uniform float uReflK;\n"
	"uniform float uScale;\n"
	"uniform float uDim;\n"
	"uniform int uNumWaves;\n"
	"uniform vec4 uWave[6];\n"
	"uniform vec4 uWave2[6];\n"
	"uniform float uFrame;\n"
	"void main(){\n"
	"  vec2 sp = gl_FragCoord.xy / uScale;\n"
	"  vec2 disp = vec2(0.0);\n"
	"  for (int i = 0; i < uNumWaves; i++) {\n"
	"    vec2 dv = sp - uWave[i].xy;\n"
	"    float d = length(dv);\n"
	"    float k = (d - uWave[i].z) / uWave2[i].x;\n"
	"    disp -= dv / max(d, 1.0) * exp(-k*k) * uWave[i].w;\n"
	"  }\n"
	"  sp += disp;\n"
	"  ivec2 gc = clamp(ivec2(sp * uScale), ivec2(0), ivec2(uScreen * uScale) - 1);\n"
	"  vec3 col = texelFetch(uDirect, gc, 0).rgb;\n"
	"  if (uRT == 1) {\n"
	"    vec4 A = texelFetch(uG0, gc, 0);\n"
	"    int mat = int(A.a + 0.5);\n"
	"    if (mat <= 4) {\n"
	"      vec4 C = texelFetch(uG2, gc, 0);\n"
	"      col += A.rgb * texture(uGI, sp / uScreen).rgb * uGIk;\n"
	"      float gloss = C.y;\n"
	"      if (gloss > 0.02) {\n"
	"        vec3 N = normalize(texelFetch(uG1, gc, 0).xyz * 2.0 - 1.0);\n"
	"        vec3 P = worldAt(sp, C.x);\n"
	"        vec2 c = uScreen * 0.5;\n"
	"        vec3 V = normalize(vec3((sp.x - c.x) / uProj.y, (sp.y - c.y) / uProj.y - uProj.x, -1.0));\n"
	"        vec3 R = reflect(V, N);\n"
	"        if (R.z > 0.02) {\n"
	"          float t = 1.5 + ign(gl_FragCoord.xy + uFrame) * 1.5;\n"
	"          float tp = 0.0;\n"
	"          for (int s = 0; s < 26; s++) {\n"
	"            t *= 1.2;\n"
	"            vec3 Q = P + R * t;\n"
	"            vec2 sq = screenOf(Q);\n"
	"            if (sq.x < 0.0 || sq.y < 0.0 || sq.x >= uScreen.x || sq.y >= uScreen.y) break;\n"
	"            float zs = texelFetch(uG2, ivec2(sq * uScale), 0).x;\n"
	"            float mz = texelFetch(uG0, ivec2(sq * uScale), 0).a;\n"
	"            if (mz < 7.5 && zs > Q.z && zs - Q.z < 10.0 + t * 0.08) {\n"
	"              float lo = tp, hi = t;\n"
	"              for (int b = 0; b < 5; b++) {\n"
	"                float mi = 0.5 * (lo + hi);\n"
	"                vec3 Qm = P + R * mi;\n"
	"                if (texelFetch(uG2, ivec2(screenOf(Qm) * uScale), 0).x > Qm.z) hi = mi; else lo = mi;\n"
	"              }\n"
	"              vec2 sh = screenOf(P + R * hi);\n"
	"              vec3 rc = texelFetch(uDirect, ivec2(sh * uScale), 0).rgb;\n"
	"              vec2 e = min(sh, uScreen - sh) / 40.0;\n"
	"              float fade = clamp(min(e.x, e.y), 0.0, 1.0) * (1.0 - clamp(hi / 260.0, 0.0, 1.0));\n"
	"              float fres = 0.04 + 0.96 * pow(1.0 - max(dot(-V, N), 0.0), 5.0);\n"
	"              col += rc * gloss * (0.45 + fres) * fade * uReflK;\n"
	"              break;\n"
	"            }\n"
	"            tp = t;\n"
	"          }\n"
	"        }\n"
	"      }\n"
	"    }\n"
	"  }\n"
	"  oCol = vec4(col * (1.0 - uDim), 1.0);\n"
	"}\n";

static GLuint p_gwall, p_ginst, p_hf, p_l3d, p_gi3d, p_c3d;
static int gl3d_ok = -1;           /* -1 not tried, 0 failed, 1 ready */
static GLuint vao_wall, vbo_wall, vao_inst, vbo_mesh, vbo_inst;
static GLuint t_tiles, t_hgt, t_lights;
static float tile_mean[64];
static GLuint gb_fbo, gb_tex[3], gb_depth;
static int gb_w = 0, gb_h = 0;
static GLuint hf_depth;
static Target tg_hf, tg_direct, tg_gi[2];
static int gi_cur = 0, gi_valid = 0;
static float gi_prev_sx = 0, gi_prev_sy = 0;
static int t_hgt_w = 0, t_hgt_h = 0;

/* unit meshes: pos(3) + normal(3) */
static float *mesh_buf = NULL;
static int mesh_n = 0, mesh_cap = 0;
static int prim_first[PRIM_COUNT], prim_count[PRIM_COUNT];

/* instances: 3x4 matrix + (tint rgb, palette value) + (emissive, gloss, rim, 0) */
#define INST_F 20
#define MAX_INST 6000
static float inst_buf[PRIM_COUNT][MAX_INST * INST_F];
static int n_inst[PRIM_COUNT];
static float *inst_upload = NULL;

static float *wall_buf = NULL;
static int wall_cap = 0;

static void MeshV(float x, float y, float z, float nx, float ny, float nz)
{
	float *v;
	if (mesh_n >= mesh_cap) {
		mesh_cap = mesh_cap ? mesh_cap * 2 : 4096;
		mesh_buf = realloc(mesh_buf, mesh_cap * 6 * sizeof(float));
	}
	v = mesh_buf + mesh_n * 6;
	v[0] = x; v[1] = y; v[2] = z; v[3] = nx; v[4] = ny; v[5] = nz;
	mesh_n++;
}

static void MeshTriFlat(const float *a, const float *b, const float *c)
{
	float u[3], w[3], n[3], l;
	int i;
	for (i = 0; i < 3; i++) { u[i] = b[i] - a[i]; w[i] = c[i] - a[i]; }
	n[0] = u[1] * w[2] - u[2] * w[1];
	n[1] = u[2] * w[0] - u[0] * w[2];
	n[2] = u[0] * w[1] - u[1] * w[0];
	l = sqrtf(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
	if (l < 1e-9f) l = 1;
	for (i = 0; i < 3; i++) n[i] /= l;
	MeshV(a[0], a[1], a[2], n[0], n[1], n[2]);
	MeshV(b[0], b[1], b[2], n[0], n[1], n[2]);
	MeshV(c[0], c[1], c[2], n[0], n[1], n[2]);
}

static void BuildMeshes()
{
	int i, j, p;
	const float PI = 3.14159265f;
	mesh_n = 0;
	for (p = 0; p < PRIM_COUNT; p++) {
		prim_first[p] = mesh_n;
		switch (p) {
		case PRIM_SPHERE: {
			int la = 8, lo = 12;
			for (i = 0; i < la; i++) {
				float t0 = PI * i / la - PI / 2, t1 = PI * (i + 1) / la - PI / 2;
				for (j = 0; j < lo; j++) {
					float p0 = 2 * PI * j / lo, p1 = 2 * PI * (j + 1) / lo;
					float a[3] = { cosf(t0) * cosf(p0), cosf(t0) * sinf(p0), sinf(t0) };
					float b[3] = { cosf(t0) * cosf(p1), cosf(t0) * sinf(p1), sinf(t0) };
					float c[3] = { cosf(t1) * cosf(p1), cosf(t1) * sinf(p1), sinf(t1) };
					float d[3] = { cosf(t1) * cosf(p0), cosf(t1) * sinf(p0), sinf(t1) };
					MeshV(a[0], a[1], a[2], a[0], a[1], a[2]);
					MeshV(b[0], b[1], b[2], b[0], b[1], b[2]);
					MeshV(c[0], c[1], c[2], c[0], c[1], c[2]);
					MeshV(a[0], a[1], a[2], a[0], a[1], a[2]);
					MeshV(c[0], c[1], c[2], c[0], c[1], c[2]);
					MeshV(d[0], d[1], d[2], d[0], d[1], d[2]);
				}
			}
			break;
		}
		case PRIM_BOX: {
			static const float f[6][3] = { {1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}, {0,0,1}, {0,0,-1} };
			for (i = 0; i < 6; i++) {
				float n[3] = { f[i][0], f[i][1], f[i][2] };
				float u[3] = { n[1], n[2], n[0] }, v[3];
				float c[4][3];
				int k;
				v[0] = n[1] * u[2] - n[2] * u[1];
				v[1] = n[2] * u[0] - n[0] * u[2];
				v[2] = n[0] * u[1] - n[1] * u[0];
				for (k = 0; k < 3; k++) {
					c[0][k] = n[k] - u[k] - v[k];
					c[1][k] = n[k] + u[k] - v[k];
					c[2][k] = n[k] + u[k] + v[k];
					c[3][k] = n[k] - u[k] + v[k];
				}
				MeshV(c[0][0], c[0][1], c[0][2], n[0], n[1], n[2]);
				MeshV(c[1][0], c[1][1], c[1][2], n[0], n[1], n[2]);
				MeshV(c[2][0], c[2][1], c[2][2], n[0], n[1], n[2]);
				MeshV(c[0][0], c[0][1], c[0][2], n[0], n[1], n[2]);
				MeshV(c[2][0], c[2][1], c[2][2], n[0], n[1], n[2]);
				MeshV(c[3][0], c[3][1], c[3][2], n[0], n[1], n[2]);
			}
			break;
		}
		case PRIM_CYL: case PRIM_CONE: {
			int seg = 12;
			for (j = 0; j < seg; j++) {
				float a0 = 2 * PI * j / seg, a1 = 2 * PI * (j + 1) / seg;
				float c0 = cosf(a0), s0 = sinf(a0), c1 = cosf(a1), s1 = sinf(a1);
				if (p == PRIM_CYL) {
					MeshV(c0, s0, -1, c0, s0, 0); MeshV(c1, s1, -1, c1, s1, 0); MeshV(c1, s1, 1, c1, s1, 0);
					MeshV(c0, s0, -1, c0, s0, 0); MeshV(c1, s1, 1, c1, s1, 0); MeshV(c0, s0, 1, c0, s0, 0);
					MeshV(0, 0, 1, 0, 0, 1); MeshV(c0, s0, 1, 0, 0, 1); MeshV(c1, s1, 1, 0, 0, 1);
				} else {
					float k = 0.4472f, m = 0.8944f;
					float cm = cosf((a0 + a1) / 2), sm = sinf((a0 + a1) / 2);
					MeshV(c0, s0, -1, c0 * m, s0 * m, k); MeshV(c1, s1, -1, c1 * m, s1 * m, k); MeshV(0, 0, 1, cm * m, sm * m, k);
				}
				MeshV(0, 0, -1, 0, 0, -1); MeshV(c1, s1, -1, 0, 0, -1); MeshV(c0, s0, -1, 0, 0, -1);
			}
			break;
		}
		case PRIM_TORUS: {
			int ma = 16, mi = 8;
			float R = 1.0f, r = 0.28f;
			for (i = 0; i < ma; i++) {
				float u0 = 2 * PI * i / ma, u1 = 2 * PI * (i + 1) / ma;
				for (j = 0; j < mi; j++) {
					float v0 = 2 * PI * j / mi, v1 = 2 * PI * (j + 1) / mi;
					float uu[4] = { u0, u1, u1, u0 }, vv[4] = { v0, v0, v1, v1 };
					float P[4][3], Nn[4][3];
					int k, idx[6] = { 0, 1, 2, 0, 2, 3 };
					for (k = 0; k < 4; k++) {
						Nn[k][0] = cosf(vv[k]) * cosf(uu[k]);
						Nn[k][1] = cosf(vv[k]) * sinf(uu[k]);
						Nn[k][2] = sinf(vv[k]);
						P[k][0] = (R + r * cosf(vv[k])) * cosf(uu[k]);
						P[k][1] = (R + r * cosf(vv[k])) * sinf(uu[k]);
						P[k][2] = r * sinf(vv[k]);
					}
					for (k = 0; k < 6; k++) MeshV(P[idx[k]][0], P[idx[k]][1], P[idx[k]][2], Nn[idx[k]][0], Nn[idx[k]][1], Nn[idx[k]][2]);
				}
			}
			break;
		}
		case PRIM_OCTA: {
			static const float V[6][3] = { {1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}, {0,0,1}, {0,0,-1} };
			static const int F[8][3] = { {0,2,4}, {2,1,4}, {1,3,4}, {3,0,4}, {2,0,5}, {1,2,5}, {3,1,5}, {0,3,5} };
			for (i = 0; i < 8; i++) MeshTriFlat(V[F[i][0]], V[F[i][1]], V[F[i][2]]);
			break;
		}
		case PRIM_PYR3: {
			float b[3][3], apex[3] = { 0, 0, 1 };
			for (i = 0; i < 3; i++) {
				b[i][0] = cosf(2 * PI * i / 3 + PI / 2);
				b[i][1] = sinf(2 * PI * i / 3 + PI / 2);
				b[i][2] = -1;
			}
			for (i = 0; i < 3; i++) MeshTriFlat(b[i], b[(i + 1) % 3], apex);
			MeshTriFlat(b[0], b[2], b[1]);
			break;
		}
		}
		prim_count[p] = mesh_n - prim_first[p];
	}
}

static int part_noshadow = 0;
void GFX_PartNoShadow(int on) { part_noshadow = on; }

void GFX_PushPart(int prim, const float *m, float palv, float tr, float tg, float tb,
                  float emis, float gloss, float rim)
{
	float *d;
	if (prim < 0 || prim >= PRIM_COUNT || n_inst[prim] >= MAX_INST) return;
	d = inst_buf[prim] + n_inst[prim] * INST_F;
	memcpy(d, m, 12 * sizeof(float));
	d[12] = tr; d[13] = tg; d[14] = tb; d[15] = palv;
	d[16] = emis; d[17] = gloss; d[18] = rim; d[19] = part_noshadow ? 1.0f : 0.0f;
	n_inst[prim]++;
}

static void Inst_Clear()
{
	int p;
	for (p = 0; p < PRIM_COUNT; p++) n_inst[p] = 0;
}

static void LoadTileTexture()
{
	SDL_Surface *ts = Compat_IMG_Load("dat/i/tileset.png");
	static Uint8 img[2048 * 32];
	int x, y, t;
	if (!ts) return;
	for (y = 0; y < 32 && y < ts->h; y++)
		for (x = 0; x < 2048 && x < ts->w; x++)
			img[y * 2048 + x] = ((Uint8 *)ts->pixels)[y * ts->pitch + x];
	for (t = 0; t < 64; t++) {
		long sum = 0;
		for (y = 0; y < 32; y++) for (x = 0; x < 32; x++) sum += img[y * 2048 + t * 32 + x];
		tile_mean[t] = sum / (1024.0f * 255.0f);
	}
	SDL_FreeSurface(ts);
	qGenTextures(1, &t_tiles);
	qActiveTexture(GL_TEXTURE7);
	qBindTexture(GL_TEXTURE_2D, t_tiles);
	qTexImage2D(GL_TEXTURE_2D, 0, GL_R8, 2048, 32, 0, GL_RED, GL_UNSIGNED_BYTE, img);
	TexParams(GL_NEAREST);
}

static int GL3D_Setup()
{
	char fs_hf_vs[8];
	(void)fs_hf_vs;
	p_gwall = MakeProgram(vs_gwall, fs_gwall, "gbuffer-walls");
	p_ginst = MakeProgram(vs_ginst, fs_ginst, "gbuffer-models");
	p_hf = MakeProgram(vs_ginst, fs_hf, "heightfield");
	p_l3d = MakeProgram(vs_full, fs_l3d, "light3d");
	p_gi3d = MakeProgram(vs_full, fs_gi3d, "gi3d");
	p_c3d = MakeProgram(vs_full, fs_c3d, "combine3d");
	if (!p_gwall || !p_ginst || !p_hf || !p_l3d || !p_gi3d || !p_c3d) return 0;

	BuildMeshes();
	qGenVertexArrays(1, &vao_wall);
	qGenBuffers(1, &vbo_wall);
	qBindVertexArray(vao_wall);
	qBindBuffer(GL_ARRAY_BUFFER, vbo_wall);
	qEnableVertexAttribArray(0);
	qVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 10 * sizeof(float), (void *)0);
	qEnableVertexAttribArray(1);
	qVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 10 * sizeof(float), (void *)(3 * sizeof(float)));
	qEnableVertexAttribArray(2);
	qVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, 10 * sizeof(float), (void *)(6 * sizeof(float)));

	qGenVertexArrays(1, &vao_inst);
	qGenBuffers(1, &vbo_mesh);
	qGenBuffers(1, &vbo_inst);
	qBindVertexArray(vao_inst);
	qBindBuffer(GL_ARRAY_BUFFER, vbo_mesh);
	qBufferData(GL_ARRAY_BUFFER, mesh_n * 6 * sizeof(float), mesh_buf, GL_STATIC_DRAW);
	qEnableVertexAttribArray(0);
	qVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void *)0);
	qEnableVertexAttribArray(1);
	qVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6 * sizeof(float), (void *)(3 * sizeof(float)));
	{
		int a;
		qBindBuffer(GL_ARRAY_BUFFER, vbo_inst);
		for (a = 2; a <= 6; a++) {
			qEnableVertexAttribArray(a);
			qVertexAttribDivisor(a, 1);
		}
	}
	qBindVertexArray(0);
	inst_upload = malloc(MAX_INST * INST_F * sizeof(float));

	qGenTextures(1, &t_hgt);
	LoadTileTexture();
	return 1;
}

static void Lights_Upload()
{
	static float buf[MAX_LIGHTS * 4 * 3];
	if (!t_lights) {
		qGenTextures(1, &t_lights);
		qActiveTexture(GL_TEXTURE7);
		qBindTexture(GL_TEXTURE_2D, t_lights);
		qTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA32F, MAX_LIGHTS, 3, 0, GL_RGBA, GL_FLOAT, NULL);
		TexParams(GL_NEAREST);
	}
	memcpy(buf, light_pos, sizeof(float) * 4 * MAX_LIGHTS);
	memcpy(buf + MAX_LIGHTS * 4, light_col, sizeof(float) * 4 * MAX_LIGHTS);
	memcpy(buf + MAX_LIGHTS * 8, light_z, sizeof(float) * 4 * MAX_LIGHTS);
	qActiveTexture(GL_TEXTURE7);
	qBindTexture(GL_TEXTURE_2D, t_lights);
	qTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, MAX_LIGHTS, 3, GL_RGBA, GL_FLOAT, buf);
}

static void EnsureGBuffer(int w, int h)
{
	static const GLenum bufs[3] = { GL_COLOR_ATTACHMENT0, GL_COLOR_ATTACHMENT1, GL_COLOR_ATTACHMENT2 };
	int i;
	if (gb_fbo && gb_w == w && gb_h == h) return;
	if (!gb_fbo) {
		qGenFramebuffers(1, &gb_fbo);
		qGenTextures(3, gb_tex);
		qGenTextures(1, &gb_depth);
	}
	qActiveTexture(GL_TEXTURE7);
	for (i = 0; i < 3; i++) {
		qBindTexture(GL_TEXTURE_2D, gb_tex[i]);
		qTexImage2D(GL_TEXTURE_2D, 0, tgt_ifmt, w, h, 0, GL_RGBA, tgt_type, NULL);
		TexParams(GL_NEAREST);
	}
	qBindTexture(GL_TEXTURE_2D, gb_depth);
	qTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, w, h, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, NULL);
	TexParams(GL_NEAREST);
	qBindFramebuffer(GL_FRAMEBUFFER, gb_fbo);
	for (i = 0; i < 3; i++) qFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0 + i, GL_TEXTURE_2D, gb_tex[i], 0);
	qFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, gb_depth, 0);
	qDrawBuffers(3, bufs);
	if (qCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
		fprintf(stderr, "meritous: incomplete G-buffer (%dx%d)\n", w, h);
	qBindFramebuffer(GL_FRAMEBUFFER, 0);
	gb_w = w;
	gb_h = h;
}

static void EnsureHF(int w, int h)
{
	int had = tg_hf.tex != 0, ow = tg_hf.w, oh = tg_hf.h;
	EnsureTarget(&tg_hf, w, h);
	if (had && ow == w && oh == h) return;
	if (!hf_depth) qGenTextures(1, &hf_depth);
	qActiveTexture(GL_TEXTURE7);
	qBindTexture(GL_TEXTURE_2D, hf_depth);
	qTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, w, h, 0, GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, NULL);
	TexParams(GL_NEAREST);
	qBindTexture(GL_TEXTURE_2D, tg_hf.tex);
	TexParams(GL_LINEAR);
	qBindFramebuffer(GL_FRAMEBUFFER, tg_hf.fbo);
	qFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, hf_depth, 0);
	qBindFramebuffer(GL_FRAMEBUFFER, 0);
}

static float *WallQuad(float *v, const float p[4][3], float nx, float ny, float nz, const float info[4][4])
{
	static const int idx[6] = { 0, 1, 2, 0, 2, 3 };
	int k;
	for (k = 0; k < 6; k++) {
		const float *a = p[idx[k]], *in = info[idx[k]];
		v[0] = a[0]; v[1] = a[1]; v[2] = a[2];
		v[3] = nx; v[4] = ny; v[5] = nz;
		v[6] = in[0]; v[7] = in[1]; v[8] = in[2]; v[9] = in[3];
		v += 10;
	}
	return v;
}

/* Floor, float layer and the walls around the view. Returns vertex count. */
static int BuildWalls(int sw, int sh)
{
	int x, y, need;
	float *v;
	float sx = (float)view_sx, sy = (float)view_sy;
	/* 3D walls off: walls are flat tiles on the floor (their heights still
	   block light, so they keep casting shadows) */
	int flat = (gfx_cfg.models_off & M3D_WALLS) != 0;
	need = (grid_w * grid_h * 5 + 2) * 6 * 10;
	if (need > wall_cap) {
		wall_cap = need;
		wall_buf = realloc(wall_buf, wall_cap * sizeof(float));
	}
	v = wall_buf;
	{
		/* floor and float layer: the screen rectangle (a little margin for shake) */
		float x0 = sx - 16, y0 = sy - 16, x1 = sx + sw + 16, y1 = sy + sh + 16;
		float fp[4][3] = { {x0, y0, 0}, {x1, y0, 0}, {x1, y1, 0}, {x0, y1, 0} };
		float fi[4][4] = { {0,0,0,0}, {0,0,0,0}, {0,0,0,0}, {0,0,0,0} };
		v = WallQuad(v, fp, 0, 0, 1, fi);
		{
			int k;
			for (k = 0; k < 4; k++) { fp[k][2] = Z_FLOAT; fi[k][0] = 3; }
			v = WallQuad(v, fp, 0, 0, 1, fi);
		}
	}
	for (y = 0; y < grid_h; y++) {
		for (x = 0; x < grid_w; x++) {
			int i = y * grid_w + x;
			float h = hgt_grid[i];
			float wx0 = (grid_tx0 + x) * 32.0f, wy0 = (grid_ty0 + y) * 32.0f;
			float wx1 = wx0 + 32, wy1 = wy0 + 32;
			int t = tile_grid[i], fl = tile_flags[i];
			int d;
			if (h <= 0) continue;
			if (wx1 < sx - 96 || wx0 > sx + sw + 96 || wy1 < sy - 64 || wy0 > sy + sh + 96) continue;
			if (flat) h = 0.3f;
			{
				float p[4][3] = { {wx0, wy0, h}, {wx1, wy0, h}, {wx1, wy1, h}, {wx0, wy1, h} };
				float in[4][4] = { {1 + fl * 8, t, 0, 0}, {1 + fl * 8, t, 32, 0}, {1 + fl * 8, t, 32, 32}, {1 + fl * 8, t, 0, 32} };
				v = WallQuad(v, p, 0, 0, 1, in);
			}
			if (flat) continue;
			for (d = 0; d < 4; d++) {
				static const int dx[4] = { 1, -1, 0, 0 }, dy[4] = { 0, 0, 1, -1 };
				int nx = x + dx[d], ny = y + dy[d];
				float nh = (nx >= 0 && ny >= 0 && nx < grid_w && ny < grid_h) ? hgt_grid[ny * grid_w + nx] : h;
				float p[4][3], in[4][4], mean = tile_mean[t & 63];
				float k = 1 + fl * 8 + 1;  /* kind 2 */
				float u0, u1;
				if (nh >= h) continue;
				if (d == 0) { /* +x face */
					float q[4][3] = { {wx1, wy1, nh}, {wx1, wy0, nh}, {wx1, wy0, h}, {wx1, wy1, h} };
					memcpy(p, q, sizeof(q)); u0 = wy1; u1 = wy0;
				} else if (d == 1) {
					float q[4][3] = { {wx0, wy0, nh}, {wx0, wy1, nh}, {wx0, wy1, h}, {wx0, wy0, h} };
					memcpy(p, q, sizeof(q)); u0 = wy0; u1 = wy1;
				} else if (d == 2) { /* +y (south, facing the camera) */
					float q[4][3] = { {wx0, wy1, nh}, {wx1, wy1, nh}, {wx1, wy1, h}, {wx0, wy1, h} };
					memcpy(p, q, sizeof(q)); u0 = wx0; u1 = wx1;
				} else {
					float q[4][3] = { {wx1, wy0, nh}, {wx0, wy0, nh}, {wx0, wy0, h}, {wx1, wy0, h} };
					memcpy(p, q, sizeof(q)); u0 = wx1; u1 = wx0;
				}
				in[0][0] = in[1][0] = in[2][0] = in[3][0] = k;
				in[0][1] = in[1][1] = in[2][1] = in[3][1] = mean;
				in[0][2] = u0; in[1][2] = u1; in[2][2] = u1; in[3][2] = u0;
				in[0][3] = nh; in[1][3] = nh; in[2][3] = h; in[3][3] = h;
				v = WallQuad(v, p, (float)dx[d], (float)dy[d], 0, in);
			}
		}
	}
	return (int)((v - wall_buf) / 10);
}

static void SetProjUniforms(GLuint p, int sw, int sh, float scx, float scy)
{
	qUniform2f(U(p, "uScreen"), (float)sw, (float)sh);
	qUniform2f(U(p, "uScroll"), scx, scy);
	qUniform2f(U(p, "uProj"), PROJ_K, PROJ_D);
}

static void SetSceneUniforms(GLuint p, int sw, int sh, float scx, float scy)
{
	SetProjUniforms(p, sw, sh, scx, scy);
	qUniform2f(U(p, "uGridOrigin"), (float)(grid_tx0 * 32), (float)(grid_ty0 * 32));
	qUniform2i(U(p, "uGridSize"), grid_w, grid_h);
	qUniform2f(U(p, "uHFSize"), (float)tg_hf.w, (float)tg_hf.h);
}

static void DrawInstances(GLuint prog)
{
	int p;
	qBindVertexArray(vao_inst);
	for (p = 0; p < PRIM_COUNT; p++) {
		int a;
		if (n_inst[p] == 0) continue;
		qBindBuffer(GL_ARRAY_BUFFER, vbo_inst);
		qBufferData(GL_ARRAY_BUFFER, n_inst[p] * INST_F * sizeof(float), inst_buf[p], GL_STREAM_DRAW);
		for (a = 0; a < 5; a++)
			qVertexAttribPointer(2 + a, 4, GL_FLOAT, GL_FALSE, INST_F * sizeof(float), (void *)(a * 4 * sizeof(float)));
		qDrawArraysInstanced(GL_TRIANGLES, prim_first[p], prim_count[p], n_inst[p]);
	}
	(void)prog;
	qBindVertexArray(vao_empty);
}

/* Renders the 3D scene into tg_scene (S3 x the game resolution).
   Returns 0 if the 3D renderer isn't available (caller falls back to 2D). */
static int Present3D(int sw, int sh, float t)
{
	const Theme *th = Theme_Current();
	int W3, H3;
	if (zoom_cur > 1.6f) S3 = 3.0f;
	else if (sw > SCREEN_W) S3 = (float)((int)(2.0f * SCREEN_W / sw * 4.0f + 0.5f)) / 4.0f;   /* quarter steps */
	else S3 = 2.0f;
	if (S3 < 1.0f) S3 = 1.0f;
	W3 = (int)(sw * S3 + 0.5f);
	H3 = (int)(sh * S3 + 0.5f);
	float scx = (float)view_sx + (gfx_cfg.effects ? shake_x : 0);
	float scy = (float)view_sy + (gfx_cfg.effects ? shake_y : 0);
	int nverts, rt = GFX_RaytraceActive();

	if (gl3d_ok < 0) {
		gl3d_ok = GL3D_Setup();
		if (!gl3d_ok) fprintf(stderr, "meritous: 3D renderer unavailable, using 2D\n");
	}
	if (!gl3d_ok || !tile_grid_ok || grid_w <= 0) return 0;

	/* --- uploads --- */
	qActiveTexture(GL_TEXTURE7);
	UploadRG(t_float, &t_float_w, &t_float_h, sw, sh, s_float, m_float);
	qBindTexture(GL_TEXTURE_2D, t_hgt);
	if (t_hgt_w != grid_w || t_hgt_h != grid_h) {
		qTexImage2D(GL_TEXTURE_2D, 0, GL_R8, grid_w, grid_h, 0, GL_RED, GL_UNSIGNED_BYTE, hgt_grid);
		TexParams(GL_NEAREST);
		t_hgt_w = grid_w;
		t_hgt_h = grid_h;
	} else {
		qTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, grid_w, grid_h, GL_RED, GL_UNSIGNED_BYTE, hgt_grid);
	}
	nverts = BuildWalls(sw, sh);
	qBindBuffer(GL_ARRAY_BUFFER, vbo_wall);
	qBufferData(GL_ARRAY_BUFFER, nverts * 10 * sizeof(float), wall_buf, GL_STREAM_DRAW);

	EnsureGBuffer(W3, H3);
	EnsureHF(sw + HF_PAD * 2, sh + HF_PAD * 2);
	EnsureTarget(&tg_direct, W3, H3);
	EnsureTarget(&tg_scene, W3, H3);

	/* --- height field of the models (from above) --- */
	qBindFramebuffer(GL_FRAMEBUFFER, tg_hf.fbo);
	qViewport(0, 0, tg_hf.w, tg_hf.h);
	qClearColor(0, 0, 0, 0);
	qDepthMask(GL_TRUE);
	qClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
	qEnable(GL_DEPTH_TEST);
	qDepthFunc(GL_LESS);
	qUseProgram(p_hf);
	SetProjUniforms(p_hf, sw, sh, scx, scy);
	qUniform1i(U(p_hf, "uHF"), 1);
	qUniform2f(U(p_hf, "uHFSize"), (float)tg_hf.w, (float)tg_hf.h);
	DrawInstances(p_hf);

	/* --- G-buffer --- */
	qBindFramebuffer(GL_FRAMEBUFFER, gb_fbo);
	qViewport(0, 0, W3, H3);
	{
		static const float c0[4] = { 0, 0, 0, 9 };
		static const float c1[4] = { 0.5f, 0.5f, 1, 0 };
		static const float c2[4] = { 0, 0, 0, 0 };
		qClearColor(c0[0], c0[1], c0[2], c0[3]);
		qClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
		(void)c1; (void)c2;
	}
	qUseProgram(p_gwall);
	SetProjUniforms(p_gwall, sw, sh, scx, scy);
	BindTex(0, t_world);
	BindTex(1, t_float);
	BindTex(2, t_tiles);
	BindTex(3, t_pal);
	qUniform1i(U(p_gwall, "uWorld"), 0);
	qUniform1i(U(p_gwall, "uFloat"), 1);
	qUniform1i(U(p_gwall, "uTiles"), 2);
	qUniform1i(U(p_gwall, "uPal"), 3);
	qUniform1f(U(p_gwall, "uFloorGloss"), th->floor_gloss);
	qUniform1f(U(p_gwall, "uDesat"), th->desat);
	qBindVertexArray(vao_wall);
	qDrawArrays(GL_TRIANGLES, 0, nverts);

	qUseProgram(p_ginst);
	SetProjUniforms(p_ginst, sw, sh, scx, scy);
	qUniform1i(U(p_ginst, "uHF"), 0);
	qUniform1i(U(p_ginst, "uPal"), 3);
	qUniform1f(U(p_ginst, "uDesat"), th->desat);
	DrawInstances(p_ginst);
	qDisable(GL_DEPTH_TEST);
	qBindVertexArray(vao_empty);

	/* --- lighting --- */
	BindTarget(&tg_direct);
	qUseProgram(p_l3d);
	SetSceneUniforms(p_l3d, sw, sh, scx, scy);
	BindTex(0, gb_tex[0]);
	BindTex(1, gb_tex[1]);
	BindTex(2, gb_tex[2]);
	BindTex(3, t_hgt);
	BindTex(4, tg_hf.tex);
	BindTex(5, t_float);
	BindTex(6, t_lights);
	qUniform1i(U(p_l3d, "uG0"), 0);
	qUniform1i(U(p_l3d, "uG1"), 1);
	qUniform1i(U(p_l3d, "uG2"), 2);
	qUniform1i(U(p_l3d, "uHgt"), 3);
	qUniform1i(U(p_l3d, "uHF"), 4);
	qUniform1i(U(p_l3d, "uFloat"), 5);
	qUniform1i(U(p_l3d, "uLights"), 6);
	qUniform1i(U(p_l3d, "uNumLights"), n_lights);
	qUniform1f(U(p_l3d, "uScale"), (float)S3);
	qUniform3f(U(p_l3d, "uAmb"), ambient[0] * (rt ? 0.55f : 1.0f), ambient[1] * (rt ? 0.55f : 1.0f), ambient[2] * (rt ? 0.55f : 1.0f));
	qUniform3f(U(p_l3d, "uSun"), th->sun_dir[0], th->sun_dir[1], th->sun_k);
	qUniform3f(U(p_l3d, "uSunCol"), th->sun_col[0], th->sun_col[1], th->sun_col[2]);
	qUniform4f(U(p_l3d, "uAura"), th->aura_col[0], th->aura_col[1], th->aura_col[2], th->aura_k > 0 ? 1.0f : 0.35f);
	qUniform4f(U(p_l3d, "uWallGlow"), th->wall_glow_col[0], th->wall_glow_col[1], th->wall_glow_col[2], th->wall_glow);
	qUniform1i(U(p_l3d, "uFloorFx"), th->floor_fx);
	qUniform1f(U(p_l3d, "uFloorK"), th->floor_fx_k);
	qUniform1f(U(p_l3d, "uEmisK"), th->emissive_k);
	qUniform1f(U(p_l3d, "uTime"), t);
	qUniform1f(U(p_l3d, "uFrame"), (float)(frame_counter % 64));
	qUniform1i(U(p_l3d, "uRT"), rt);
	qUniform1i(U(p_l3d, "uFlat"), (gfx_cfg.models_off & M3D_WALLS) ? 1 : 0);
	qDrawArrays(GL_TRIANGLES, 0, 3);

	/* --- ray traced indirect light --- */
	if (rt) {
		Target *cur, *prev;
		float dsx = (float)view_sx - gi_prev_sx, dsy = (float)view_sy - gi_prev_sy;
		EnsureTarget(&tg_gi[0], sw, sh);
		EnsureTarget(&tg_gi[1], sw, sh);
		cur = &tg_gi[gi_cur];
		prev = &tg_gi[gi_cur ^ 1];
		BindTarget(cur);
		qUseProgram(p_gi3d);
		SetSceneUniforms(p_gi3d, sw, sh, scx, scy);
		BindTex(0, gb_tex[0]);
		BindTex(1, gb_tex[1]);
		BindTex(2, gb_tex[2]);
		BindTex(3, t_hgt);
		BindTex(4, tg_hf.tex);
		BindTex(5, tg_direct.tex);
		BindTex(6, prev->tex);
		qUniform1i(U(p_gi3d, "uG0"), 0);
		qUniform1i(U(p_gi3d, "uG1"), 1);
		qUniform1i(U(p_gi3d, "uG2"), 2);
		qUniform1i(U(p_gi3d, "uHgt"), 3);
		qUniform1i(U(p_gi3d, "uHF"), 4);
		qUniform1i(U(p_gi3d, "uDirect"), 5);
		qUniform1i(U(p_gi3d, "uPrev"), 6);
		qUniform2f(U(p_gi3d, "uShift"), dsx, dsy);
		qUniform1i(U(p_gi3d, "uReset"), (!gi_valid || fabsf(dsx) > 200 || fabsf(dsy) > 200) ? 1 : 0);
		qUniform1f(U(p_gi3d, "uScale"), (float)S3);
		qUniform3f(U(p_gi3d, "uAmb"), ambient[0], ambient[1], ambient[2]);
		qUniform1f(U(p_gi3d, "uFrame"), (float)(frame_counter % 256));
		qDrawArrays(GL_TRIANGLES, 0, 3);
		gi_prev_sx = (float)view_sx;
		gi_prev_sy = (float)view_sy;
		gi_valid = 1;
	} else {
		gi_valid = 0;
	}

	/* --- combine --- */
	BindTarget(&tg_scene);
	qUseProgram(p_c3d);
	SetSceneUniforms(p_c3d, sw, sh, scx, scy);
	BindTex(0, gb_tex[0]);
	BindTex(1, gb_tex[1]);
	BindTex(2, gb_tex[2]);
	BindTex(3, t_hgt);
	BindTex(4, tg_hf.tex);
	BindTex(5, tg_direct.tex);
	BindTex(6, rt ? tg_gi[gi_cur].tex : 0);
	qUniform1i(U(p_c3d, "uG0"), 0);
	qUniform1i(U(p_c3d, "uG1"), 1);
	qUniform1i(U(p_c3d, "uG2"), 2);
	qUniform1i(U(p_c3d, "uHgt"), 3);
	qUniform1i(U(p_c3d, "uHF"), 4);
	qUniform1i(U(p_c3d, "uDirect"), 5);
	qUniform1i(U(p_c3d, "uGI"), 6);
	qUniform1i(U(p_c3d, "uRT"), rt);
	qUniform1f(U(p_c3d, "uGIk"), 1.15f);
	qUniform1f(U(p_c3d, "uReflK"), 1.0f);
	qUniform1f(U(p_c3d, "uScale"), (float)S3);
	qUniform1f(U(p_c3d, "uDim"), view_dim);
	qUniform1f(U(p_c3d, "uFrame"), (float)(frame_counter % 64));
	{
		int nw = 0, i;
		float wv[24], wv2[24];
		if (gfx_cfg.effects) {
			nw = n_waves;
			for (i = 0; i < nw; i++) {
				wv[i*4+0] = wave_data[i*5+0] - view_sx;
				wv[i*4+1] = wave_data[i*5+1] - view_sy;
				wv[i*4+2] = wave_data[i*5+2];
				wv[i*4+3] = wave_data[i*5+3];
				wv2[i*4+0] = wave_data[i*5+4];
				wv2[i*4+1] = wv2[i*4+2] = wv2[i*4+3] = 0;
			}
		}
		qUniform1i(U(p_c3d, "uNumWaves"), nw);
		if (nw > 0) {
			qUniform4fv(U(p_c3d, "uWave"), nw, wv);
			qUniform4fv(U(p_c3d, "uWave2"), nw, wv2);
		}
	}
	qDrawArrays(GL_TRIANGLES, 0, 3);
	if (rt) gi_cur ^= 1;
	return 1;
}
