// Lugaru 3DS - Etappe 1: Gelaende aus der Original-Hoehenkarte (GPLv2+)
#include <3ds.h>
#include <citro3d.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <errno.h>
#include "vshader_shbin.h"
#include "map.h"
static const Level* L = &levels[0];
#define SIZE (L->size)
#define RADIUS (L->size / 2.0f - 50.0f)
#define ACTORS (L->players)

#define TRANSFER_FLAGS (GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | \
	GX_TRANSFER_RAW_COPY(0) | GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | \
	GX_TRANSFER_OUT_FORMAT(GX_TRANSFER_FMT_RGB8) | GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO))

typedef struct { float x, y, z, r, g, b, u, v; } Vertex;

#define DIR_ "sdmc:/3ds/lugaru3ds3"
#define LOGO_MAX 2600
#define MAP 26
enum { MAIN, SLOTS, SETTINGS, GAME, PAUSE };
typedef struct { u32 magic, sum; int level, unlocked, hp, hostile; u32 talked, dead; float x, z, yaw; } Save;
#define SAVE_MAGIC 0x3352474Cu
static struct { int speed, invert, map; } cfg = { 2, 0, 1 };
static int screen = MAIN, sel = 0, slot = 0, dirty = 1;
static const char* message = "Story";

static void slotPath(char* p, int i) { sprintf(p, DIR_ "/slot%d.sav", i + 1); }
static int slotUsed(int i);
static int fileIO(const char* p, void* data, size_t size, int write)
{
	FILE* f = fopen(p, write ? "wb" : "rb");
	if (!f) return 0;
	int ok = (write ? fwrite(data, size, 1, f) : fread(data, size, 1, f)) == 1;
	if (fclose(f) != 0) ok = 0;
	return ok;
}
static u32 saveSum(Save s)
{
	const u8* p = (const u8*)&s;
	u32 h = 2166136261u;
	s.sum = 0;
	for (size_t i = 0; i < sizeof(s); i++) h = (h ^ p[i]) * 16777619u;
	return h;
}
static int readSave(const char* p, Save* out)
{
	Save s;
	if (!fileIO(p, &s, sizeof(s), 0) || s.magic != SAVE_MAGIC || s.sum != saveSum(s)) return 0;
	*out = s;
	return 1;
}
static int loadSave(int i, Save* s)
{
	char p[64], t[72];
	slotPath(p, i);
	sprintf(t, "%s.tmp", p);
	return readSave(p, s) || readSave(t, s);
}
static int writeSave(int i, Save s)
{
	char p[64], t[72];
	Save check;
	slotPath(p, i);
	sprintf(t, "%s.tmp", p);
	mkdir("sdmc:/3ds", 0777);
	mkdir(DIR_, 0777);
	s.magic = SAVE_MAGIC;
	s.sum = saveSum(s);
	errno = 0;
	if (!fileIO(t, &s, sizeof(s), 1) || !readSave(t, &check)) return 0;
	remove(p);
	if (rename(t, p) != 0) return 0;
	return readSave(p, &check) && check.sum == s.sum;
}
static int slotUsed(int i) { Save s; return loadSave(i, &s); }
static void go(int s) { screen = s; sel = 0; dirty = 1; message = ""; }
static int items(void) { return screen == MAIN ? 3 : 4; }

static void label(int i, char* out)
{
	static const char* speeds[] = { "", "langsam", "mittel", "schnell" };
	if (screen == MAIN) strcpy(out, i == 0 ? "Spielen" : i == 1 ? "Einstellungen" : "Beenden");
	else if (screen == PAUSE) strcpy(out, i == 0 ? "Weiter" : i == 1 ? "Speichern" : i == 2 ? "Kapitel wechseln" : "Hauptmenue");
	else if (i == 3) strcpy(out, "Zurueck");
	else if (screen == SLOTS) sprintf(out, "Spielstand %d: %s", i + 1, slotUsed(i) ? "laden" : "neu");
	else if (i == 0) sprintf(out, "Drehtempo: %s", speeds[cfg.speed]);
	else if (i == 1) sprintf(out, "Blick umkehren: %s", cfg.invert ? "ja" : "nein");
	else sprintf(out, "Karte: %s", cfg.map ? "an" : "aus");
}

// --- Unterer Bildschirm: selbst gezeichnet ---
#define RGB(r,g,b) ((u16)((((r) >> 3) << 11) | (((g) >> 2) << 5) | ((b) >> 3)))
#define BG RGB(34,24,18)
#define PANEL RGB(70,48,30)
#define GOLD RGB(222,178,80)
#define CREAM RGB(245,232,200)
static u16 back[320 * 240];
static const u8* font;
static int fontFirst;

static void box(int x, int y, int w, int h, u16 c)
{
	for (int j = y; j < y + h; j++)
		for (int i = x; i < x + w; i++)
			if (i >= 0 && i < 320 && j >= 0 && j < 240) back[i * 240 + 239 - j] = c;
}
static void frameBox(int x, int y, int w, int h, u16 fill)
{
	box(x, y, w, h, GOLD);
	box(x + 2, y + 2, w - 4, h - 4, BG);
	box(x + 3, y + 3, w - 6, h - 6, fill);
}
static void glyph(int x, int y, char ch, u16 c)
{
	const u8* g = font + ((u8)ch - fontFirst) * 8;
	for (int j = 0; j < 8; j++)
		for (int i = 0; i < 8; i++)
			if (g[j] & (0x80 >> i)) box(x + i, y + j, 1, 1, c);
}
// Text mit Schatten und Wortumbruch nach 'cols' Zeichen
static int text(int x, int y, int cols, u16 c, const char* t)
{
	int col = 0;
	while (*t) {
		int len = 0;
		while (t[len] && t[len] != ' ' && t[len] != '\n') len++;
		if (col && col + len > cols) { col = 0; y += 12; }
		for (int i = 0; i < len; i++) {
			if (col >= cols) { col = 0; y += 12; }
			glyph(x + col * 8 + 1, y + 1, t[i], 0);
			glyph(x + col * 8, y, t[i], c);
			col++;
		}
		t += len;
		if (*t == ' ') col++;
		if (*t == '\n') { col = 0; y += 12; }
		if (*t) t++;
	}
	return y + 12;
}
static void clearScreen(void)
{
	box(0, 0, 320, 240, BG);
	box(3, 3, 314, 1, GOLD); box(3, 236, 314, 1, GOLD);
	box(3, 3, 1, 234, GOLD); box(316, 3, 1, 234, GOLD);
}
static void present(void)
{
	memcpy(gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, NULL, NULL), back, sizeof(back));
	GSPGPU_FlushDataCache(gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, NULL, NULL), sizeof(back));
}

static void drawMenu(void)
{
	char t[40];
	const char* head = screen == PAUSE ? "~ PAUSE ~" : screen == SLOTS ? "~ SPIELSTAND ~" : screen == SETTINGS ? "~ EINSTELLUNGEN ~" : "~ HAUPTMENUE ~";
	clearScreen();
	text(160 - strlen(head) * 4, 16, 38, GOLD, head);
	for (int i = 0; i < items(); i++) {
		int y = (5 + i * 5) * 8;
		label(i, t);
		frameBox(40, y - 2, 240, 28, i == sel ? RGB(150,90,30) : PANEL);
		text(160 - strlen(t) * 4, y + 8, 30, CREAM, t);
		if (i == sel) { text(48, y + 8, 2, GOLD, ">"); text(264, y + 8, 2, GOLD, "<"); }
	}
	if (screen == SLOTS) text(70, 222, 30, GOLD, "X: Spielstand loeschen");
	else text(24, 222, 34, CREAM, message);
	present();
}

// Schriftzug: ein Rechteck mit der Logo-Textur (512x256, Mitte auf 200/90)
static int addLogo(Vertex* v)
{
	const float x0 = 200 - 180, x1 = 200 + 180, y0 = 90 - 62, y1 = 90 + 62;
	const float u0 = (256 - 180) / 512.0f, u1 = (256 + 180) / 512.0f, t0 = (128 - 62) / 256.0f, t1 = (128 + 62) / 256.0f;
	const float c[6][4] = { {x0,y0,u0,t0}, {x0,y1,u0,t1}, {x1,y0,u1,t0}, {x1,y0,u1,t0}, {x0,y1,u0,t1}, {x1,y1,u1,t1} };
	for (int i = 0; i < 6; i++) {
		Vertex q = { c[i][0], c[i][1], 0.5f, 1, 1, 1, c[i][2], c[i][3] };
		v[i] = q;
	}
	return 6;
}

static void textured(int on)
{
	C3D_TexEnv* env = C3D_GetTexEnv(0);
	C3D_TexEnvInit(env);
	C3D_TexEnvSrc(env, C3D_Both, GPU_PRIMARY_COLOR, on ? GPU_TEXTURE0 : GPU_PRIMARY_COLOR, 0);
	C3D_TexEnvFunc(env, C3D_Both, on ? GPU_MODULATE : GPU_REPLACE);
}

static short* clip[3];
static const int clipLen[3] = { sndJump_LEN, sndKick_LEN, sndHurt_LEN };
static int audio = 0;

static void play(int i)
{
	if (!audio || !clip[i] || !clipLen[i]) return;
	csndPlaySound(8 + i, SOUND_ONE_SHOT | SOUND_FORMAT_16BIT, 22050, 1.0f, 0.0f, clip[i], clip[i], clipLen[i] * 2);
	csndExecCmds(true);
}


typedef struct { float x, z, y, vy, dir, t; int anim, hp, cool, wolf, wind, pose; } Actor;
enum { IDLE, RUN, JUMP, KICK, DEAD, FIGHT, SPIN, SIT, SLEEP };

static float heightAt(float x, float z)
{
	float u = x / SIZE * N, w = z / SIZE * N;
	if (u < 0) u = 0;
	if (w < 0) w = 0;
	if (u > N - 0.001f) u = N - 0.001f;
	if (w > N - 0.001f) w = N - 0.001f;
	int i = (int)u, k = (int)w;
	float a = u - i, b = w - k;
	const float* h = L->hmap + k * (N + 1) + i;
	return (h[0] * (1 - a) + h[1] * a) * (1 - b) + (h[N + 1] * (1 - a) + h[N + 2] * a) * b;
}

// Boden inklusive Felsen: hoechster Punkt unter (x, z)
static float dt = 1.0f; // 1 = ein Bild bei 60 fps

#define CELLS 24
#define PER_CELL 96
static short cellTri[CELLS * CELLS][PER_CELL];
static short cellCount[CELLS * CELLS];
static void buildGrid(void)
{
	float c = SIZE / CELLS;
	memset(cellCount, 0, sizeof(cellCount));
	for (int i = 0; i < L->rocktris; i++) {
		const float* t = L->rock + i * 9;
		int x0 = (int)(fminf(t[0], fminf(t[3], t[6])) / c), x1 = (int)(fmaxf(t[0], fmaxf(t[3], t[6])) / c);
		int z0 = (int)(fminf(t[2], fminf(t[5], t[8])) / c), z1 = (int)(fmaxf(t[2], fmaxf(t[5], t[8])) / c);
		for (int z = z0 < 0 ? 0 : z0; z <= z1 && z < CELLS; z++)
			for (int x = x0 < 0 ? 0 : x0; x <= x1 && x < CELLS; x++) {
				int k = z * CELLS + x;
				if (cellCount[k] < PER_CELL) cellTri[k][cellCount[k]++] = i;
			}
	}
}

// ref: aktuelle Fusshoehe. Bloecke zaehlen nur als Boden, wenn man schon oben ist
static float floorAt(float x, float z, float ref)
{
	float best = heightAt(x, z);
	for (int i = 0; i < L->nbox; i++) {
		const float* b = L->boxes + i * 7;
		float dx = x - b[0], dz = z - b[1], c = cosf(b[6]), sn = sinf(b[6]);
		if (fabsf(c * dx - sn * dz) <= b[2] + 0.3f && fabsf(sn * dx + c * dz) <= b[3] + 0.3f && b[5] <= ref + 0.9f && b[5] > best) best = b[5];
	}
	int cx = (int)(x / SIZE * CELLS), cz = (int)(z / SIZE * CELLS);
	if (cx < 0 || cz < 0 || cx >= CELLS || cz >= CELLS) return best;
	int k = cz * CELLS + cx;
	for (int n = 0; n < cellCount[k]; n++) {
		const float* t = L->rock + cellTri[k][n] * 9;
		float ax = t[3] - t[0], az = t[5] - t[2], bx = t[6] - t[0], bz = t[8] - t[2];
		float px = x - t[0], pz = z - t[2], d = ax * bz - bx * az;
		if (fabsf(d) < 0.0001f) continue;
		float u = (px * bz - bx * pz) / d, v = (ax * pz - px * az) / d;
		if (u < 0 || v < 0 || u + v > 1) continue;
		float y = t[1] + u * (t[4] - t[1]) + v * (t[7] - t[1]);
		if (y > best) best = y;
	}
	return best;
}

// In einem Felsen steckende Figur zum naechsten Randpunkt herausschieben,
// damit man an steilen Kanten nicht haengen bleibt oder hineingleitet
static void pushOutOfRocks(Actor* a)
{
	int cx = (int)(a->x / SIZE * CELLS), cz = (int)(a->z / SIZE * CELLS);
	if (cx < 0 || cz < 0 || cx >= CELLS || cz >= CELLS) return;
	int k = cz * CELLS + cx;
	for (int n = 0; n < cellCount[k]; n++) {
		const float* t = L->rock + cellTri[k][n] * 9;
		float ax = t[3] - t[0], az = t[5] - t[2], bx = t[6] - t[0], bz = t[8] - t[2];
		float px = a->x - t[0], pz = a->z - t[2], d = ax * bz - bx * az;
		if (fabsf(d) < 0.0001f) continue;
		float u = (px * bz - bx * pz) / d, v = (ax * pz - px * az) / d;
		if (u < 0 || v < 0 || u + v > 1) continue;
		float y = t[1] + u * (t[4] - t[1]) + v * (t[7] - t[1]);
		if (y <= a->y + 0.5f) continue; // niedrige Kanten sind begehbar
		const float vx[3] = {t[0], t[3], t[6]}, vz[3] = {t[2], t[5], t[8]};
		float outX = a->x, outZ = a->z, best = 1e9f;
		for (int e = 0; e < 3; e++) {
			float x1 = vx[e], z1 = vz[e], ex = vx[(e + 1) % 3] - x1, ez = vz[(e + 1) % 3] - z1;
			float len2 = ex * ex + ez * ez;
			float s = len2 > 0.000001f ? ((a->x - x1) * ex + (a->z - z1) * ez) / len2 : 0.0f;
			if (s < 0) s = 0;
			if (s > 1) s = 1;
			float qx = x1 + ex * s, qz = z1 + ez * s;
			float dd = (a->x - qx) * (a->x - qx) + (a->z - qz) * (a->z - qz);
			if (dd < best) { best = dd; outX = qx; outZ = qz; }
		}
		// nicht in steiles Terrain hineinschieben
		if (heightAt(outX, outZ) > a->y + 0.5f + 0.7f * dt) continue;
		if (best < 1e8f) { a->x = outX; a->z = outZ; }
	}
}

// Steile Felswaende und Baumstaemme halten auf, an ihnen wird entlanggeglitten
static void collide(Actor* a, float oldX, float oldZ)
{
	// Felsen: zu steil -> an der Wand entlanggleiten statt festkleben
	float limit = a->y + 0.5f + 0.7f * dt;
	if (floorAt(a->x, a->z, a->y) > limit) {
		if (floorAt(a->x, oldZ, a->y) <= limit) a->z = oldZ;
		else if (floorAt(oldX, a->z, a->y) <= limit) a->x = oldX;
		else { a->x = oldX; a->z = oldZ; }
	}
	// Bloecke: seitlich auf kuerzestem Weg hinausschieben
	for (int i = 0; i < L->nbox; i++) {
		const float* b = L->boxes + i * 7;
		if (a->y > b[5] - 0.9f || a->y + 1.8f < b[4]) continue;
		float dx = a->x - b[0], dz = a->z - b[1], c = cosf(b[6]), sn = sinf(b[6]);
		float lx = c * dx - sn * dz, lz = sn * dx + c * dz;
		float px = b[2] + 0.55f - fabsf(lx), pz = b[3] + 0.55f - fabsf(lz);
		if (px <= 0 || pz <= 0) continue;
		if (px < pz) lx += lx > 0 ? px : -px;
		else lz += lz > 0 ? pz : -pz;
		a->x = b[0] + c * lx + sn * lz;
		a->z = b[1] - sn * lx + c * lz;
	}
	for (int i = 0; i < L->ntrunks; i++) {
		const float* t = L->trunks + i * 3;
		float dx = a->x - t[0], dz = a->z - t[1], d = sqrtf(dx * dx + dz * dz), r = t[2] + 0.4f;
		if (d < r && d > 0.001f) { a->x = t[0] + dx * r / d; a->z = t[1] + dz * r / d; }
	}
}

static void buildTerrain(Vertex* vbo);

static float jumpSpeed(const Actor* a, int high)
{
	float best = 1e9f;
	for (int i = 0; i < L->nbox; i++) {
		const float* b = L->boxes + i * 7;
		float dx = a->x - b[0], dz = a->z - b[1], c = cosf(b[6]), sn = sinf(b[6]);
		float ox = fabsf(c * dx - sn * dz) - b[2], oz = fabsf(sn * dx + c * dz) - b[3];
		if (ox < 7.0f && oz < 7.0f && b[5] > a->y + 1.0f && b[5] < a->y + 15.0f && b[5] < best) best = b[5];
	}
	if (best < 1e9f) return sqrtf(2.0f * 0.014f * (best - a->y + 2.5f));
	return high ? 0.58f : 0.32f;
}

static Vertex ground(int x, int z)
{
	float px = x * SIZE / N, pz = z * SIZE / N, h = heightAt(px, pz);
	float c = 0.85f + (heightAt(px - 3, pz) - heightAt(px + 3, pz)) * 0.06f;
	if (c < 0.45f) c = 0.45f;
	if (c > 1.0f) c = 1.0f;
	Vertex v = { px, h, pz, c, c, c, px / 12.0f, pz / 12.0f };
	return v;
}

static void setAnim(Actor* a, int anim)
{
	if (a->anim != anim) { a->anim = anim; a->t = 0; }
}

// Frames der Originalanimation ueberblenden (Hase oder Wolf)

static void animate(Actor* a, Vertex* out)
{
	const short* fp = a->wolf ? W_framePos : R_framePos;
	const short* idx = a->wolf ? W_bodyIdx : R_bodyIdx;
	const float* uv = a->wolf ? W_bodyUV : R_bodyUV;
	const float* sp = a->wolf ? W_frameSpeed : R_frameSpeed;
	int nv = a->wolf ? W_NV : R_NV, count = 3 * (a->wolf ? W_NT : R_NT);
	int len = (a->wolf ? W_animLen : R_animLen)[a->anim], first = (a->wolf ? W_animStart : R_animStart)[a->anim];
	int once = a->anim == JUMP || a->anim == KICK || a->anim == DEAD || a->anim == SPIN;
	a->t += sp[first + (int)a->t % len] * 2.0f / 60.0f * dt;
	if (once && a->t > len - 1) a->t = len - 1;
	if (!once && a->t >= len) a->t -= len;
	int f = (int)a->t;
	float m = a->t - f;
	const short* p = fp + (first + f) * nv * 3;
	const short* q = fp + (first + (f + 1 < len ? f + 1 : once ? f : 0)) * nv * 3;
	for (int i = 0; i < CVERTS; i++) {
		if (i >= count) { memset(&out[i], 0, sizeof(Vertex)); continue; }
		int k = idx[i] * 3;
		out[i].x = (p[k] + (q[k] - p[k]) * m) * 0.001f;
		out[i].y = (p[k + 1] + (q[k + 1] - p[k + 1]) * m) * 0.001f;
		out[i].z = (p[k + 2] + (q[k + 2] - p[k + 2]) * m) * 0.001f;
		out[i].r = out[i].g = out[i].b = 1.0f;
		out[i].u = uv[i * 2];
		out[i].v = uv[i * 2 + 1];
	}
}

static int level = 0;
static int recover = 0, parryLock = 0, calm = 0, heal = 0;
static void resetLevel(Actor* a)
{
	for (int i = 0; i < ACTORS; i++) {
		Actor n0 = { L->start[i * 4], L->start[i * 4 + 2], 0, 0, L->start[i * 4 + 3] * 0.0174533f, 0, IDLE, i ? 4 + level / 4 : 8, 0, (int)(L->wolves >> i & 1), 0 };
		if (i && n0.wolf) n0.hp = 8 + level / 3;
		if (i) n0.pose = n0.anim = L->poses[i];
		n0.y = floorAt(n0.x, n0.z, L->start[i * 4 + 1] + 1.0f);
		a[i] = n0;
	}
}

static void buildTerrain(Vertex* vbo)
{
	int n = 0;
	for (int z = 0; z < N; z++)
		for (int x = 0; x < N; x++) {
			vbo[n++] = ground(x, z); vbo[n++] = ground(x, z + 1); vbo[n++] = ground(x + 1, z);
			vbo[n++] = ground(x + 1, z); vbo[n++] = ground(x, z + 1); vbo[n++] = ground(x + 1, z + 1);
		}
	GSPGPU_FlushDataCache(vbo, n * sizeof(Vertex));
}

static int talk = -1, line = 0, newTerrain = 0, finished = 0;
static unsigned talked = 0;
static int hostile = 0, won = 0, unlocked = 0;
static char saveNote[48] = "";

static void showLine(void);

static void loadLevel(int n, Actor* a)
{
	level = n; L = &levels[n]; talk = -1; talked = 0; newTerrain = 1; finished = 0; hostile = L->hostile; won = 0;
	if (n > unlocked) unlocked = n;
	buildGrid();
	resetLevel(a);
}


static void clampArea(Actor* a)
{
	float dx = a->x - SIZE / 2, dz = a->z - SIZE / 2, d = sqrtf(dx * dx + dz * dz), r = RADIUS;
	if (d > r) { a->x = SIZE / 2 + dx * r / d; a->z = SIZE / 2 + dz * r / d; }
}

static const char* speaker(int i)
{
	const Dlg* d = &L->dlg[i];
	for (int k = d->first; k < d->first + d->count; k++)
		if (strncmp(L->lines[k][0], "Turner", 6)) return L->lines[k][0];
	return "deinem Begleiter";
}

static void dot(int x, int y, int rad, u16 c)
{
	for (int j = -rad; j <= rad; j++)
		for (int i = -rad; i <= rad; i++)
			if (i * i + j * j <= rad * rad + 1) box(x + i, y + j, 1, 1, c);
}

// Level 1: April auf den Ruinen zeigt auf den Fremden (Figur 6)
static int aprilTalked(unsigned done)
{
	for (int i = 0; i < L->ndlg; i++)
		if (L->dlg[i].who == 1) return (done >> i) & 1;
	return 0;
}

static int goalActor(const Actor* a, int fight, unsigned done)
{
	if (level == 0) return aprilTalked(done) ? 6 : 1;
	if (fight) {
		int best = 0; float bd = 1e9f;
		for (int i = 1; i < ACTORS; i++) {
			float dx = a[i].x - a[0].x, dz = a[i].z - a[0].z, d = dx * dx + dz * dz;
			if (a[i].hp > 0 && d < bd) { bd = d; best = i; }
		}
		if (best) return best;
	}
	for (int i = 0; i < L->ndlg; i++)
		if (L->dlg[i].count && !((done >> i) & 1)) return L->dlg[i].who;
	return 0;
}

static void drawGame(const Actor* a, float yaw, unsigned done, int alive)
{
	char t[96];
	int target = -1;
	for (int i = 0; i < L->ndlg && target < 0; i++)
		if (L->dlg[i].count && !((done >> i) & 1)) target = i;
	clearScreen();
	if (cfg.map) { // Karte dreht sich mit: oben = Blickrichtung
		float fx = sinf(yaw), fz = -cosf(yaw), rx = cosf(yaw), rz = sinf(yaw);
		const float k = 0.55f, limit = RADIUS;
		dot(86, 120, 80, GOLD);
		for (int y = -76; y <= 76; y += 2)
			for (int x = -76; x <= 76; x += 2) {
				if (x * x + y * y > 76 * 76) continue;
				float wx = a[0].x + (rx * x - fx * y) * k, wz = a[0].z + (rz * x - fz * y) * k;
				float ex = wx - SIZE / 2, ez = wz - SIZE / 2;
				u16 c = RGB(60,52,48);
				if (ex * ex + ez * ez < limit * limit) {
					int h = L->shade[(int)(wz / SIZE * N) * (N + 1) + (int)(wx / SIZE * N)];
					c = L->envtex[0] == levels[0].envtex[0] ? RGB(70 + h / 4, 110 + h / 4, 55 + h / 6)
						: RGB(150 + h / 3, 150 + h / 3, 150 + h / 3);
				}
				box(86 + x, 120 + y, 2, 2, c);
			}
		for (int i = 1; i < ACTORS; i++) {
			if (a[i].hp <= 0) continue;
			float px = a[i].x - a[0].x, pz = a[i].z - a[0].z;
			float sx = (px * rx + pz * rz) / k, sy = -(px * fx + pz * fz) / k, d = sqrtf(sx * sx + sy * sy);
			if (d > 70) { sx *= 70 / d; sy *= 70 / d; }
			int isTarget = !hostile && target >= 0 && L->dlg[target].who == i;
			if (isTarget) dot(86 + (int)sx, 120 + (int)sy, 7, GOLD);
			dot(86 + (int)sx, 120 + (int)sy, 4, hostile ? RGB(220,40,40) : RGB(60,110,230));
		}
		int g = goalActor(a, hostile, done);
		if (g) { // goldener Wegweiser am Kartenrand und Entfernung
			float px = a[g].x - a[0].x, pz = a[g].z - a[0].z, len = sqrtf(px * px + pz * pz) + 0.01f;
			float gx = (px * rx + pz * rz) / len, gy = -(px * fx + pz * fz) / len;
			for (int i = 0; i <= 14; i++)
				for (int j = -(14 - i) / 2; j <= (14 - i) / 2; j++)
					box(86 + (int)(gx * (62 + i) - gy * j), 120 + (int)(gy * (62 + i) + gx * j), 2, 2, GOLD);
			sprintf(t, "Ziel: %d m  X: ansehen", (int)len);
			text(10, 214, 22, GOLD, t);
		}
		// Pfeil: Turners Blickrichtung
		float dx = sinf(a[0].dir), dz = cosf(a[0].dir);
		float ux = dx * rx + dz * rz, uy = -(dx * fx + dz * fz);
		for (int i = 0; i <= 16; i++) {
			int w = (16 - i) / 2;
			for (int j = -w; j <= w; j++)
				box(86 + (int)(ux * (i - 6) - uy * j), 120 + (int)(uy * (i - 6) + ux * j), 2, 2, RGB(255,255,255));
		}
	}
	sprintf(t, "Level %d", level + 1);
	text(184, 14, 16, GOLD, t);
	frameBox(174, 30, 140, 110, PANEL);
	text(182, 38, 15, GOLD, "DEIN ZIEL");
	if (a[0].hp <= 0) strcpy(t, "K.O.! Druecke A zum Neustart");
	else if (hostile && alive) sprintf(t, "Besiege die Gegner (noch %d). Y: Tritt B: Konter", alive);
	else if (level == 0) strcpy(t, aprilTalked(done) ? "Geh zum Fremden, den April gesehen hat" : "Klettere zu April (mit A hochspringen)");
	else if (target >= 0) sprintf(t, "%s %.40s", L->dlg[target].type >= 10 ? "Gehe zu" : "Sprich (A) mit", speaker(target));
	else strcpy(t, level + 1 == LEVELS ? "ENDE. Die Kampagne ist geschafft!" : "Geschafft!");
	text(182, 56, 15, CREAM, t);
	text(182, 148, 15, CREAM, "Leben");
	text(182, 184, 16, GOLD, saveNote);
	for (int i = 0; i < 8; i++) frameBox(182 + i * 16, 162, 15, 14, i < a[0].hp ? RGB(190,40,40) : BG);
	frameBox(182, 200, 128, 30, RGB(150,90,30));
	text(226, 211, 8, CREAM, "PAUSE");
	present();
}

static void showLine(void)
{
	const Dlg* d = &L->dlg[talk];
	clearScreen();
	frameBox(14, 26, 160, 24, RGB(150,90,30));
	text(22, 34, 18, CREAM, L->lines[d->first + line][0]);
	frameBox(14, 54, 292, 150, PANEL);
	text(26, 68, 33, CREAM, L->lines[d->first + line][1]);
	text(200, 216, 14, GOLD, "A: weiter >>");
	present();
}

static void autosave(const Actor* a, float yaw)
{
	if (a[0].hp <= 0) return;
	Save s;
	memset(&s, 0, sizeof(s));
	s.level = level; s.unlocked = unlocked; s.hp = a[0].hp; s.hostile = hostile; s.talked = talked;
	for (int i = 1; i < ACTORS; i++) if (a[i].hp <= 0) s.dead |= 1u << i;
	s.x = a[0].x; s.z = a[0].z; s.yaw = yaw;
	if (writeSave(slot, s)) strcpy(saveNote, "Gespeichert");
	else sprintf(saveNote, "Speicherfehler %d", errno);
}

int main(void)
{
	gfxInitDefault();
	audio = R_SUCCEEDED(csndInit());
	const short* src[3] = { sndJump, sndKick, sndHurt };
	for (int i = 0; i < 3; i++) {
		clip[i] = (short*)linearAlloc(clipLen[i] * 2 + 2);
		if (clip[i]) {
			memcpy(clip[i], src[i], clipLen[i] * 2);
			GSPGPU_FlushDataCache(clip[i], clipLen[i] * 2 + 2);
		}
	}
	irrstInit();
	PrintConsole* con = consoleInit(GFX_BOTTOM, NULL);
	font = (const u8*)con->font.gfx;
	fontFirst = con->font.asciiOffset;
	C3D_Init(C3D_DEFAULT_CMDBUF_SIZE * 2);
	C3D_RenderTarget* target = C3D_RenderTargetCreate(240, 400, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
	C3D_RenderTargetSetOutput(target, GFX_TOP, GFX_LEFT, TRANSFER_FLAGS);

	DVLB_s* dvlb = DVLB_ParseFile((u32*)vshader_shbin, vshader_shbin_size);
	shaderProgram_s program;
	shaderProgramInit(&program);
	shaderProgramSetVsh(&program, &dvlb->DVLE[0]);
	C3D_BindProgram(&program);
	int uProj = shaderInstanceGetUniformLocation(program.vertexShader, "projection");
	int uView = shaderInstanceGetUniformLocation(program.vertexShader, "modelView");
	C3D_AttrInfo* attr = C3D_GetAttrInfo();
	AttrInfo_Init(attr);
	AttrInfo_AddLoader(attr, 0, GPU_FLOAT, 3);
	AttrInfo_AddLoader(attr, 1, GPU_FLOAT, 3);
	AttrInfo_AddLoader(attr, 2, GPU_FLOAT, 2);

	static C3D_Tex tex[TEXTURES];
	for (int i = 0; i < TEXTURES; i++) {
		C3D_TexInit(&tex[i], 128, 128, GPU_RGBA5551);
		C3D_TexUpload(&tex[i], texData + i * 16384);
		C3D_TexSetFilter(&tex[i], GPU_LINEAR, GPU_LINEAR);
		C3D_TexSetWrap(&tex[i], GPU_REPEAT, GPU_REPEAT);
	}

	static C3D_Tex logo;
	C3D_TexInit(&logo, 512, 256, GPU_RGBA8);
	C3D_TexUpload(&logo, logoTex);
	C3D_TexSetFilter(&logo, GPU_LINEAR, GPU_LINEAR);
	const int terrainCount = N * N * 6;
	const int logoAt = terrainCount, objAt = logoAt + LOGO_MAX, charAt = objAt + OBJ_VERTS;
	const int total = charAt + MAXACTORS * CVERTS;
	Vertex* vbo = (Vertex*)linearAlloc(total * sizeof(Vertex));
	if (!vbo) {
		printf("Zu wenig Speicher.\nSTART: Beenden\n");
		while (aptMainLoop()) { hidScanInput(); if (hidKeysDown() & KEY_START) break; gspWaitForVBlank(); }
		C3D_Fini(); gfxExit();
		return 0;
	}
	buildTerrain(vbo);
	int logoCount = addLogo(vbo + logoAt);
	memcpy(vbo + objAt, objVerts, OBJ_VERTS * sizeof(Vertex));
	static Actor actor[MAXACTORS];
	buildGrid();
	resetLevel(actor);
	u64 lastTime = osGetTime();
	for (int i = 0; i < ACTORS; i++) animate(&actor[i], vbo + charAt + i * CVERTS);
	GSPGPU_FlushDataCache(vbo, total * sizeof(Vertex));
	C3D_BufInfo* buf = C3D_GetBufInfo();
	BufInfo_Init(buf);
	BufInfo_Add(buf, vbo, sizeof(Vertex), 3, 0x210);
	C3D_CullFace(GPU_CULL_NONE);
	C3D_AlphaTest(true, GPU_GREATER, 0x60);

	mkdir("sdmc:/3ds", 0777);
	mkdir(DIR_, 0777);
	fileIO(DIR_ "/settings.sav", &cfg, sizeof(cfg), 0);
	if (cfg.speed < 1 || cfg.speed > 3) cfg.speed = 2;

	Save p;
	float camYaw = 0, pitch = 0.2f, spin = 0;
	touchPosition lastTouch = {0};
	static C3D_FogLut fog;
	int quit = 0, hud = -1, frame = 0;

	while (aptMainLoop() && !quit) {
		u64 now = osGetTime();
		dt = (now - lastTime) * 0.06f;
		if (dt > 3.0f) dt = 3.0f;
		lastTime = now;
		hidScanInput();
		u32 keys = hidKeysHeld(), down = hidKeysDown();
		touchPosition touch = {0};
		if (keys & KEY_TOUCH) hidTouchRead(&touch);
		Actor* me = &actor[0];
		int enter = 0;

		if (screen != GAME) {
			int choice = -1;
			lastTouch = touch;
			if (down & KEY_DDOWN) { sel = (sel + 1) % items(); dirty = 1; }
			if (down & KEY_DUP) { sel = (sel + items() - 1) % items(); dirty = 1; }
			if (down & KEY_A) choice = sel;
			if (down & KEY_TOUCH)
				for (int i = 0; i < items(); i++) {
					int y = (5 + i * 5) * 8;
					if (touch.px >= 40 && touch.px < 280 && touch.py >= y && touch.py < y + 24) choice = i;
				}
			if ((down & KEY_X) && screen == SLOTS && sel < 3) {
				char path[64]; slotPath(path, sel); remove(path);
				char tmp[72]; sprintf(tmp, "%s.tmp", path); remove(tmp); dirty = 1;
			}
			if (down & KEY_B) {
				if (screen == PAUSE) enter = 1;
				else if (screen != MAIN) go(MAIN);
			} else if (choice >= 0) {
				sel = choice; dirty = 1;
				if (screen == MAIN) {
					if (choice == 0) go(SLOTS);
					else if (choice == 1) go(SETTINGS);
					else quit = 1;
				} else if (screen == SLOTS) {
					if (choice == 3) go(MAIN);
					else {
						slot = choice;
						int saved = loadSave(slot, &p) && p.level >= 0 && p.level < LEVELS;
						unlocked = saved && p.unlocked >= 0 && p.unlocked < LEVELS ? p.unlocked : 0;
						saveNote[0] = 0;
						loadLevel(saved ? p.level : 0, actor);
						camYaw = 3.14159f - me->dir;
						if (saved) {
							talked = p.talked; hostile = p.hostile;
							if (p.hp > 0 && p.hp <= 8) me->hp = p.hp;
							for (int i = 1; i < ACTORS; i++)
								if (p.dead >> i & 1) { actor[i].hp = 0; setAnim(&actor[i], DEAD); }
							if (p.x > 0 && p.x < SIZE && p.z > 0 && p.z < SIZE) {
								me->x = p.x; me->z = p.z; camYaw = p.yaw;
								clampArea(me);
								me->y = floorAt(me->x, me->z, 10000.0f);
							}
							for (int i = 0; i < L->ndlg; i++)
								if (talked >> i & 1 && L->dlg[i].type / 10 == 3) won = 1;
						} else autosave(actor, camYaw);
						enter = 1;
					}
				} else if (screen == SETTINGS) {
					if (choice == 0) cfg.speed = cfg.speed % 3 + 1;
					else if (choice == 1) cfg.invert = !cfg.invert;
					else if (choice == 2) cfg.map = !cfg.map;
					else go(MAIN);
					fileIO(DIR_ "/settings.sav", &cfg, sizeof(cfg), 1);
				} else {
					if (choice == 0) enter = 1;
					else if (choice == 1) {
						autosave(actor, camYaw);
						message = saveNote;
					} else if (choice == 2) {
						loadLevel((level + 1) % (unlocked + 1), actor);
						camYaw = 3.14159f - me->dir;
					} else { autosave(actor, camYaw); go(MAIN); }
				}
			}
			if (enter) { go(GAME); hud = -1; if (talk >= 0) showLine(); }
			else if (screen != GAME && dirty) { drawMenu(); dirty = 0; }
		} else if ((down & (KEY_START | KEY_SELECT)) || ((down & KEY_TOUCH) && touch.py >= 198 && touch.px >= 178)) {
			autosave(actor, camYaw);
			go(PAUSE);
		} else if (talk >= 0) {
			static int wait = 0;
			if (++wait > 20 && (down & (KEY_A | KEY_TOUCH))) {
				wait = 0;
				if (++line < L->dlg[talk].count) showLine();
				else { talked |= 1u << talk;
					int kind = L->dlg[talk].type / 10;
					if (kind == 2 || kind == 5) hostile = 1;
					if (kind == 3) won = 1;
					talk = -1; hud = -1; autosave(actor, camYaw); }
			}
		} else {
			circlePosition pad;
			// Gespraeche: automatisch oder mit A in der Naehe
			for (int i = 0; i < L->ndlg && talk < 0; i++) {
				const Dlg* d = &L->dlg[i];
				if ((talked >> i) & 1 || !d->count) continue;
				Actor* o = &actor[d->who];
				float dx = o->x - me->x, dz = o->z - me->z, dist = d->who ? sqrtf(dx * dx + dz * dz) : 0;
				if ((d->type >= 10 && dist < 7.0f) || (dist < 3.5f && fabsf(o->y - me->y) < 4.0f && (down & KEY_A))) {
					talk = i; line = 0; down &= ~KEY_A;
					setAnim(me, IDLE);
					// Teilnehmer an die Originalplaetze stellen
					for (int k = 0; k < ACTORS; k++) {
						const float* q = L->parts + i * 40 + k * 4;
						if (q[0] == 0 && q[2] == 0) continue;
						actor[k].x = q[0]; actor[k].z = q[2]; actor[k].dir = q[3];
						actor[k].y = floorAt(q[0], q[2], q[1] + 1.0f);
					}
					showLine();
				}
			}
			if (talk >= 0) goto draw;
			hidCircleRead(&pad);
			float turn = 0.028f * cfg.speed * dt, look = (cfg.invert ? -0.012f : 0.012f) * cfg.speed;
			if (keys & (KEY_L | KEY_DLEFT | KEY_CSTICK_LEFT)) camYaw -= turn;
			if (keys & (KEY_R | KEY_DRIGHT | KEY_CSTICK_RIGHT)) camYaw += turn;
			if (keys & (KEY_CSTICK_UP | KEY_DUP)) pitch -= look;
			int goal = goalActor(actor, hostile, talked);
			if ((keys & KEY_X) && goal) {
				float want = atan2f(actor[goal].x - me->x, me->z - actor[goal].z);
				float diff = atan2f(sinf(want - camYaw), cosf(want - camYaw));
				camYaw += diff * 0.15f * dt;
			}
			if (keys & (KEY_CSTICK_DOWN | KEY_DDOWN)) pitch += look;
			if (keys & KEY_TOUCH) {
				if (!(down & KEY_TOUCH)) {
					camYaw += (touch.px - lastTouch.px) * 0.006f * cfg.speed;
					pitch += (touch.py - lastTouch.py) * 0.3f * look;
				}
				lastTouch = touch;
			}
			if (pitch < -0.2f) pitch = -0.2f;
			if (pitch > 1.0f) pitch = 1.0f;

			float px = abs(pad.dx) > 20 ? pad.dx / 156.0f : 0, py = abs(pad.dy) > 20 ? pad.dy / 156.0f : 0;
			float mx = sinf(camYaw) * py + cosf(camYaw) * px, mz = -cosf(camYaw) * py + sinf(camYaw) * px;
			int moving = px != 0 || py != 0, air = me->y > floorAt(me->x, me->z, me->y) + 0.05f;
			float oldX = me->x, oldZ = me->z;
			int kicking = (me->anim == KICK && me->t < R_animLen[KICK] - 1.05f) || (me->anim == SPIN && me->t < R_animLen[SPIN] - 1.05f);
			if (me->hp > 0) {
				if (moving) { me->x += mx * 0.24f * dt; me->z += mz * 0.24f * dt; me->dir = atan2f(mx, mz); }
				if ((down & KEY_A) && !air) { me->vy = jumpSpeed(me, keys & KEY_B); me->y += 0.06f; air = 1; setAnim(me, JUMP); play(0); }
								if (recover > 0) recover--;
				if (parryLock > 0) parryLock--;
				if ((down & KEY_Y) && !kicking && !recover) {
					recover = 34;
					me->anim = -1; setAnim(me, moving ? KICK : SPIN); kicking = 1;
					float reach = moving ? 2.8f : 2.2f;
					for (int i = 1; i < ACTORS; i++) {
						Actor* e = &actor[i];
						float dx = e->x - me->x, dz = e->z - me->z, d = sqrtf(dx * dx + dz * dz);
						if (hostile && e->hp > 0 && d < reach) {
							// Block: haeufiger in spaeteren Leveln, fast immer direkt nach einem Treffer
							int chance = e->cool > 25 && e->wind == 0 ? 75 : 15 + level * 2;
							if (rand() % 100 < chance) {
								e->wind = 22; e->anim = -1; setAnim(e, KICK); play(0);
								continue;
							}
							e->hp -= moving && e->hp > 1 ? 2 : 1; e->cool = 50; e->wind = 0; play(1);
							e->x += dx / (d + 0.01f) * 2.0f; e->z += dz / (d + 0.01f) * 2.0f;
							if (e->hp <= 0) { e->hp = 0; setAnim(e, DEAD); autosave(actor, camYaw); }
						}
					}
				}
				if (!kicking) setAnim(me, air ? JUMP : moving ? RUN : IDLE);
			}
			int alive = 0;
			for (int i = 1; i < ACTORS; i++) {
				Actor* e = &actor[i];
				if (e->hp <= 0) continue;
				alive++;
				float ex0 = e->x, ez0 = e->z;
				float dx = me->x - e->x, dz = me->z - e->z, d = sqrtf(dx * dx + dz * dz) + 0.01f;
				if (e->cool > 0) e->cool--;
				if (hostile && d < 40.0f && me->hp > 0) {
					e->dir = atan2f(dx, dz);
					if (d > 2.0f) { float sp = (0.13f + level * 0.0035f) * dt; e->x += dx / d * sp; e->z += dz / d * sp; setAnim(e, RUN); }
					else {
						if (!e->wind) {
							setAnim(e, FIGHT);
							if (!e->cool) { e->wind = 38 - level / 2; e->anim = -1; setAnim(e, KICK); }
						}
					}
				} else setAnim(e, hostile ? IDLE : e->pose);
				if (e->wind > 0) {
					e->wind--;
					if ((down & KEY_B) && !parryLock && e->wind > 20) parryLock = 40; // zu frueh
					if ((down & KEY_B) && !parryLock && e->wind <= 20 && d < 2.8f) { // Konter wie im Original
						e->wind = 0; e->cool = 90; play(1);
						e->x -= dx / d * 3.0f; e->z -= dz / d * 3.0f;
						me->anim = -1; setAnim(me, SPIN);
						if (--e->hp <= 0) { e->hp = 0; setAnim(e, DEAD); autosave(actor, camYaw); }
					} else if (e->wind == 8) {
						e->wind = 0; e->cool = (e->wolf ? 55 : 75) - level * 3 / 2;
						if (d < 2.4f && !air) {
							play(2);
							me->hp -= (e->wolf ? 2 : 1) + (level >= 18);
							calm = 0;
							if (me->hp <= 0) { me->hp = 0; setAnim(me, DEAD); }
						}
					}
				}
				clampArea(e);
				collide(e, ex0, ez0);
			}
			clampArea(me);
			if (moving && me->y > heightAt(me->x, me->z) + 0.5f && me->vy < 0.1f)
				for (int i = 0; i < L->nbox; i++) {
					const float* b = L->boxes + i * 7;
					float dx = me->x - b[0], dz = me->z - b[1], c = cosf(b[6]), sn = sinf(b[6]);
					if (fabsf(c * dx - sn * dz) <= b[2] + 0.8f && fabsf(sn * dx + c * dz) <= b[3] + 0.8f && me->y < b[5] && me->y > b[5] - 2.2f) {
						me->y = b[5]; me->vy = 0;
						break;
					}
				}
			collide(me, oldX, oldZ);
			float prevY = me->y;
			me->vy -= 0.014f * dt;
			me->y += me->vy * dt;
			float floorY = floorAt(me->x, me->z, prevY);
			// Das Terrain haelt immer, damit niemand durch den Berg faellt. Felsen
			// und Bloecke tragen nur, wenn man sie von oben erreicht oder sie im
			// Schritttempo ueberkletterbar sind (kein Aufpoppen auf hohe Kanten)
			float terrainY = heightAt(me->x, me->z);
			float standY = floorY > terrainY && floorY - me->y <= 0.5f ? floorY : terrainY;
			if (me->y <= standY + 0.05f) { me->y = standY; me->vy = 0; }
			else if (me->y <= floorY || (!air && me->vy < 0 && me->y - floorY < 1.0f)) { me->y = floorY; me->vy = 0; }
			for (int i = 1; i < ACTORS; i++) actor[i].y = floorAt(actor[i].x, actor[i].z, actor[i].y);
			// langsame Erholung ausserhalb des Kampfes
			if (me->hp > 0 && me->hp < 8 && ++calm > 360 && ++heal > 90) { me->hp++; heal = 0; }
			if (me->hp <= 0 && (down & KEY_A)) loadLevel(level, actor);
			int left = 0;
			for (int i = 0; i < L->ndlg; i++) if (L->dlg[i].count && !((talked >> i) & 1)) left++;
			int done = me->hp > 0 && (won || (hostile ? !alive : !left));
			if (level == 0) {
				float sx = actor[6].x - me->x, sz = actor[6].z - me->z;
				done = me->hp > 0 && aprilTalked(talked) && sx * sx + sz * sz < 64.0f;
			}
			if (done && ++finished > 120 && level + 1 < LEVELS) {
				loadLevel(level + 1, actor);
				camYaw = 3.14159f - me->dir;
				autosave(actor, camYaw);
				hud = -1;
			}
			if (done && level + 1 == LEVELS && finished == 1) autosave(actor, camYaw);
			if (++frame % 6 == 0 || hud < 0) { hud = 0; drawGame(actor, camYaw, talked, alive); }
		}

draw:;
		int playing = screen == GAME || screen == PAUSE;
		spin += 0.002f;
		float yaw = playing ? camYaw : -spin, tilt = playing ? pitch : 0.3f;
		float camX = playing ? me->x - sinf(yaw) * 4.6f : SIZE / 2 + sinf(spin) * 45.0f;
		float camZ = playing ? me->z + cosf(yaw) * 4.6f : SIZE / 2 + cosf(spin) * 45.0f;
		float camY = playing ? me->y + 1.6f + tilt * 4.5f : heightAt(camX, camZ) + 18.0f;
		if (camY < heightAt(camX, camZ) + 0.8f) camY = heightAt(camX, camZ) + 0.8f;

		// Gespraeche: Kamerafahrt zu den Originaleinstellungen jeder Zeile
		static float sx, sy, sz, sa, st;
		static int moving_cam = 0;
		const float* k = talk >= 0 ? L->cams + (L->dlg[talk].first + line) * 5 : NULL;
		if (k && (k[0] != 0 || k[2] != 0)) {
			if (!moving_cam) { sx = camX; sy = camY; sz = camZ; sa = yaw; st = tilt; moving_cam = 1; }
			float f = 0.07f * dt;
			sx += (k[0] - sx) * f; sy += (k[1] - sy) * f; sz += (k[2] - sz) * f;
			sa += atan2f(sinf(k[3] - sa), cosf(k[3] - sa)) * f;
			st += (k[4] - st) * f;
			camX = sx; camY = sy; camZ = sz; yaw = sa; tilt = st;
		} else moving_cam = 0;
		C3D_Mtx proj, view, m;
		Mtx_PerspTilt(&proj, C3D_AngleFromDegrees(60.0f), C3D_AspectRatioTop, 0.5f, 400.0f, false);
		Mtx_Identity(&view);
		Mtx_RotateX(&view, tilt, true);
		Mtx_RotateY(&view, yaw, true);
		Mtx_Translate(&view, -camX, -camY, -camZ, true);

		C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
		if (screen != PAUSE || newTerrain) {
			for (int i = 0; i < ACTORS; i++) animate(&actor[i], vbo + charAt + i * CVERTS);
			GSPGPU_FlushDataCache(vbo + charAt, ACTORS * CVERTS * sizeof(Vertex));
		}
		if (newTerrain) { buildTerrain(vbo); newTerrain = 0; }
		u32 sky = L->sky; // RGBA -> Nebelfarbe BGR
		C3D_FogGasMode(GPU_FOG, GPU_PLAIN_DENSITY, false);
		C3D_FogColor((sky >> 24) | ((sky >> 8) & 0xFF00) | ((sky << 8) & 0xFF0000));
		// Nebel wird zum Levelrand hin dichter
		float ex = me->x - SIZE / 2, ez = me->z - SIZE / 2;
		float edge = (sqrtf(ex * ex + ez * ez) - (RADIUS - 45.0f)) / 45.0f;
		if (edge < 0) edge = 0;
		if (edge > 1) edge = 1;
		FogLut_Exp(&fog, talk >= 0 ? 0.006f : playing ? 0.012f + 0.045f * edge : 0.006f, 2.0f, 0.5f, 400.0f);
		C3D_FogLutBind(&fog);
		C3D_RenderTargetClear(target, C3D_CLEAR_ALL, L->sky, 0);
		C3D_FrameDrawOn(target);
		C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
		C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uProj, &proj);
		C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &view);
		textured(1);
		C3D_TexBind(0, &tex[L->envtex[0]]);
		C3D_DrawArrays(GPU_TRIANGLES, 0, terrainCount);
		for (int i = 0; i < L->nobj; i++) {
			const float* o = L->objects + i * 6;
			int k = L->kind[i];
			float dx = o[0] - camX, dz = o[2] - camZ;
			if (dx * dx + dz * dz > 130.0f * 130.0f) continue;
			m = view;
			Mtx_Translate(&m, o[0], o[1], o[2], true);
			Mtx_RotateY(&m, o[3] * 0.0174533f, true);
			Mtx_RotateX(&m, o[4] * 0.0174533f, true);
			Mtx_Scale(&m, o[5], o[5], o[5]);
			C3D_TexBind(0, &tex[L->envtex[1 + k]]);
			C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &m);
			C3D_DrawArrays(GPU_TRIANGLES, objAt + objRange[k * 2], objRange[k * 2 + 1]);
		}
		for (int i = 0; i < ACTORS; i++) {
			m = view;
			Mtx_Translate(&m, actor[i].x, actor[i].y, actor[i].z, true);
			Mtx_RotateY(&m, actor[i].dir, true);
			Mtx_Scale(&m, L->scales[i], L->scales[i], L->scales[i]);
			C3D_TexBind(0, &tex[L->skin[i]]);
			C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &m);
			C3D_DrawArrays(GPU_TRIANGLES, charAt + i * CVERTS, CVERTS);
		}
		if (!playing) {
			C3D_Mtx flat, none;
			Mtx_OrthoTilt(&flat, 0.0f, 400.0f, 240.0f, 0.0f, 0.0f, 1.0f, true);
			Mtx_Identity(&none);
			textured(1);
			C3D_TexBind(0, &logo);
			C3D_AlphaTest(true, GPU_GREATER, 0);
			C3D_FogGasMode(GPU_NO_FOG, GPU_PLAIN_DENSITY, false);
			C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uProj, &flat);
			C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uView, &none);
			C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
			C3D_DrawArrays(GPU_TRIANGLES, logoAt, logoCount);
			C3D_AlphaTest(true, GPU_GREATER, 0x60);
		}
		C3D_FrameEnd(0);
	}

	if (screen == GAME || screen == PAUSE) autosave(actor, camYaw);
	linearFree(vbo);
	for (int i = 0; i < TEXTURES; i++) C3D_TexDelete(&tex[i]);
	C3D_TexDelete(&logo);
	for (int i = 0; i < 3; i++) if (clip[i]) linearFree(clip[i]);
	shaderProgramFree(&program);
	DVLB_Free(dvlb);
	C3D_Fini();
	irrstExit();
	if (audio) csndExit();
	gfxExit();
	return 0;
}
